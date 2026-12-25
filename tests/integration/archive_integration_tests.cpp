// Merged archive / compat / grouped integration tests.
#include "app/command_api.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "common/io_utils.h"
#include "common/params.h"
#include "common/progress.h"
#include "common/version.h"
#include "compression/bgzf.h"
#include "compression/workflow/grouped_lanes/grouped_lane_order.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "decompression/workflow/grouped_lane_recovery.h"
#include "integration_test_support.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

// --- from archive_integration_tests.cpp ---

namespace fs = std::filesystem;
using integration_test_support::check_bytes_equal;
using integration_test_support::create_atac_like_fastq;
using integration_test_support::create_custom_fastq;
using integration_test_support::create_custom_paired_fastqs;
using integration_test_support::create_dummy_fastq;
using integration_test_support::create_grouped_sc_rna_like_fastqs;
using integration_test_support::create_tar_with_entry;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::read_gzip_file_binary;
using integration_test_support::read_manifest_value;
using integration_test_support::replace_exact_in_file;
using integration_test_support::run_spring;
using integration_test_support::ScopedCurrentPath;
using integration_test_support::ScopedEnvVar;
using integration_test_support::spring_exe;
using integration_test_support::system_status;
using spring::ArchiveAuditStatus;
using spring::decompress;
using spring::extract_gzip_detailed_info;
using spring::extract_tar_archive;
using spring::log_level;
using spring::Logger;
using spring::preview;
using spring::ReadRecord;
using spring::report_archive_audit;
using spring::SpringReader;

namespace {

constexpr int kIntegrityRecords = 100;
constexpr std::string_view kCompatDecompressRoot{"compat_decompress_tmp"};

auto asset_path(const std::string &relative) -> std::string;

struct ScopedDirectoryCleanup {
  explicit ScopedDirectoryCleanup(fs::path cleanup_path)
      : path(std::move(cleanup_path)) {}

  ScopedDirectoryCleanup(const ScopedDirectoryCleanup &) = delete;
  auto operator=(const ScopedDirectoryCleanup &)
      -> ScopedDirectoryCleanup & = delete;
  ScopedDirectoryCleanup(ScopedDirectoryCleanup &&) = delete;
  auto operator=(ScopedDirectoryCleanup &&)
      -> ScopedDirectoryCleanup & = delete;

  ~ScopedDirectoryCleanup() noexcept {
    std::error_code error;
    try {
      fs::remove_all(path, error);
    } catch (const std::bad_alloc &) {
      static_cast<void>(std::fputs(
          "Failed to clean up compatibility test directory.\n", stderr));
      return;
    }
    if (error) {
      static_cast<void>(std::fputs(
          "Failed to clean up compatibility test directory.\n", stderr));
    }
  }

  fs::path path;
};

void corrupt_sequence_digest(
    std::unordered_map<std::string, std::string> &members) {
  REQUIRE(members.contains("cp.bin"));
  spring::compression_params cp{};
  std::istringstream cp_input(members.at("cp.bin"), std::ios::binary);
  spring::read_compression_params(cp_input, cp);
  REQUIRE(cp.read_info.digests_present);
  cp.read_info.sequence_crc[0] ^= 1U;
  std::ostringstream cp_output(std::ios::binary);
  spring::write_compression_params(cp_output, cp);
  members.at("cp.bin") = cp_output.str();
  members.erase("integrity.meta");
}

auto memory_tar_sources(
    const std::unordered_map<std::string, std::string> &members)
    -> std::vector<spring::tar_archive_source> {
  std::vector<spring::tar_archive_source> sources;
  sources.reserve(members.size());
  for (const auto &[name, contents] : members) {
    sources.push_back({
        .archive_path = name,
        .disk_path = {},
        .contents = contents,
        .from_memory = true,
    });
  }
  return sources;
}

TEST_CASE(
    "Upgrade preserves historical archives and does not replace outputs") {
  const fs::path dir = "upgrade_historical_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  struct Fixture {
    const char *path;
    std::size_t lanes;
  };
  for (const Fixture fixture : {
           Fixture{"compat/legacy/pe_fastq.spring", 2},
           Fixture{"compat/1.4.0/dna_se_fasta.sp", 1},
           Fixture{"compat/1.4.0/sc_atac.sp", 4},
       }) {
    const std::string source = asset_path(fixture.path);
    const auto source_bytes = read_file_binary(source);
    const fs::path case_dir = dir / std::to_string(fixture.lanes);
    fs::create_directories(case_dir);
    const std::string upgraded = (case_dir / "upgraded.sp").string();
    spring::UpgradeOptions options;
    options.input_path = source;
    options.output_path = upgraded;
    options.num_threads = 1;
    options.memory_cap_gb = 2;
    options.verbosity = log_level::quiet;
    spring::upgrade(options);
    CHECK(read_file_binary(source) == source_bytes);
    std::vector<std::string> before;
    std::vector<std::string> after;
    for (std::size_t lane = 0; lane < fixture.lanes; ++lane) {
      before.push_back((case_dir / ("before" + std::to_string(lane))).string());
      after.push_back((case_dir / ("after" + std::to_string(lane))).string());
    }
    decompress({source}, before, 1, log_level::quiet, true);
    decompress({upgraded}, after, 1, log_level::quiet, true);
    for (std::size_t lane = 0; lane < fixture.lanes; ++lane) {
      CHECK(read_file_binary(before.at(lane)) ==
            read_file_binary(after.at(lane)));
    }
    const auto existing = read_file_binary(upgraded);
    CHECK_THROWS_AS(spring::upgrade(options), std::runtime_error);
    CHECK(read_file_binary(upgraded) == existing);
    options.output_path = source;
    CHECK_THROWS_AS(spring::upgrade(options), std::runtime_error);
    CHECK(read_file_binary(source) == source_bytes);
  }
}

TEST_CASE(
    "Upgrade retains binned quality and uses compression resource options") {
  const fs::path dir = "upgrade_binned_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string source = (dir / "source.sp").string();
  const std::string output = (dir / "upgraded.sp").string();
  const std::string before = (dir / "before.fastq").string();
  const std::string after = (dir / "after.fastq").string();
  const std::string log = (dir / "upgrade.log").string();
  {
    std::ofstream file(input, std::ios::binary);
    file << "@a\r\nACGT\r\n+description\r\n!!!!\r\n@b\nTGCA\n+\n5555";
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(source) +
             " -t 1 -q binary 10 20 10");
  REQUIRE(system_status(spring_exe() + " --upgrade -i " + q(source) + " -o " +
                        q(output) + " -t 2 -m 1 > " + q(log) + " 2>&1") == 0);
  CHECK(read_file_binary(log).find(
            "reducing requested thread count from 2 to 1") !=
        std::string::npos);
  decompress({source}, {before}, 1, log_level::quiet, true);
  decompress({output}, {after}, 1, log_level::quiet, true);
  CHECK(read_file_binary(before) == read_file_binary(after));
  SpringReader reader(output, 1);
  CHECK(reader.params().quality.bin_thr_flag);
  CHECK(reader.params().quality.bin_thr_thr == 10);
  CHECK(reader.params().quality.bin_thr_low == 10);
  CHECK(reader.params().quality.bin_thr_high == 20);
  const std::string too_small = (dir / "insufficient-memory.sp").string();
  const std::string source_bytes = read_file_binary(source);
  CHECK(system_status(spring_exe() + " --upgrade -i " + q(source) + " -o " +
                      q(too_small) + " -t 2 -m 0.00001 > " + q(log) +
                      " 2>&1") != 0);
  CHECK_FALSE(fs::exists(too_small));
  CHECK(read_file_binary(source) == source_bytes);
}

TEST_CASE("Upgrade keeps stripped grouped records together") {
  const fs::path dir = "upgrade_grouped_stripped_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string r1 = (dir / "r1.fastq").string();
  const std::string r2 = (dir / "r2.fastq").string();
  const std::string i1 = (dir / "i1.fastq").string();
  const std::string i2 = (dir / "i2.fastq").string();
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = i1,
      .i2_path = i2,
      .num_records = 200,
  });
  const std::string source = (dir / "source.sp").string();
  const std::string output = (dir / "upgraded.sp").string();
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --I1 " +
             q(i1) + " --I2 " + q(i2) + " -o " + q(source) + " -t 1 -s io");
  spring::UpgradeOptions options;
  options.input_path = source;
  options.output_path = output;
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  options.compression_route = spring::CompressionStorageRoute::disk;
  options.temp_dir = (dir / "workspace").string();
  spring::upgrade(options);
  CHECK(fs::is_empty(options.temp_dir));
  const std::vector<std::string> before{
      (dir / "b1").string(), (dir / "b2").string(), (dir / "b3").string(),
      (dir / "b4").string()};
  const std::vector<std::string> after{
      (dir / "a1").string(), (dir / "a2").string(), (dir / "a3").string(),
      (dir / "a4").string()};
  decompress({source}, before, 1, log_level::quiet, true);
  decompress({output}, after, 1, log_level::quiet, true);
  const auto tuples = [](const std::vector<std::string> &paths) {
    std::vector<std::ifstream> inputs;
    for (const auto &path : paths) {
      inputs.emplace_back(path, std::ios::binary);
      REQUIRE(inputs.back().is_open());
    }
    std::vector<std::string> result;
    for (;;) {
      std::string tuple;
      std::size_t count = 0;
      for (auto &file : inputs) {
        std::string header;
        if (!std::getline(file, header)) {
          continue;
        }
        ++count;
        std::string seq;
        std::string plus;
        std::string quality;
        REQUIRE(static_cast<bool>(std::getline(file, seq)));
        REQUIRE(static_cast<bool>(std::getline(file, plus)));
        REQUIRE(static_cast<bool>(std::getline(file, quality)));
        tuple += std::to_string(seq.size()) + ":" + seq +
                 std::to_string(quality.size()) + ":" + quality;
      }
      if (count == 0) {
        break;
      }
      REQUIRE(count == inputs.size());
      result.push_back(std::move(tuple));
    }
    std::sort(result.begin(), result.end());
    return result;
  };
  CHECK(tuples(before) == tuples(after));
  SpringReader reader(output, 1);
  CHECK_FALSE(reader.params().encoding.preserve_order);
  CHECK_FALSE(reader.params().encoding.preserve_id);
}

TEST_CASE("Upgrade rejects corrupt archives before publishing") {
  const fs::path dir = "upgrade_corrupt_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "source.sp").string();
  const std::string corrupt = (dir / "corrupt.sp").string();
  const std::string output = (dir / "output.sp").string();
  create_dummy_fastq(input, 20);
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1");
  auto members = spring::read_all_files_from_tar_memory(archive);
  corrupt_sequence_digest(members);
  spring::create_tar_archive_from_sources(corrupt, memory_tar_sources(members));
  const std::string original = read_file_binary(corrupt);
  spring::UpgradeOptions options;
  options.input_path = corrupt;
  options.output_path = output;
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  CHECK_THROWS_AS(spring::upgrade(options), std::runtime_error);
  CHECK_FALSE(fs::exists(output));
  CHECK(read_file_binary(corrupt) == original);
}

TEST_CASE("Upgrade reports unavailable historical alias binding") {
  const fs::path dir = "upgrade_alias_without_digest_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string r1 = (dir / "r1.fastq").string();
  const std::string r2 = (dir / "r2.fastq").string();
  create_custom_paired_fastqs(
      {.r1_path = r1, .r2_path = r2, .num_records = 20});
  const std::string original = (dir / "original.sp").string();
  const std::string source = (dir / "source.sp").string();
  const std::string output = (dir / "upgraded.sp").string();
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --R3 " +
             q(r1) + " -o " + q(original) + " -t 1");
  auto members = spring::read_all_files_from_tar_memory(original);
  auto manifest =
      spring::read_bundle_manifest_from_string(members.at("bundle.meta"));
  REQUIRE_FALSE(manifest.read3_alias_source.empty());
  manifest.read3_alias_digests_present = false;
  members.at("bundle.meta") = spring::serialize_bundle_manifest(manifest);
  members.erase("integrity.meta");
  spring::create_tar_archive_from_sources(source, memory_tar_sources(members));
  spring::UpgradeOptions options;
  options.input_path = source;
  options.output_path = output;
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  CHECK_NOTHROW(spring::upgrade(options));
  CHECK(fs::exists(output));
}

TEST_CASE("Assay-like reads use generic compression without transforms") {
  const fs::path dir = "generic_assay_reads_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  const std::string output = (dir / "restored.fastq").string();
  {
    std::ofstream file(input, std::ios::binary);
    REQUIRE(file.is_open());
    const std::array<std::string, 3> sequences{
        "CGTCGTACGTACGTACGTACGTACGAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
        "ACGTACGTACGTACGTACGTACGTACGTCTGTCTCTTATACACATCT",
        "TTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTT"};
    for (int i = 0; i < 300; ++i) {
      const auto &sequence =
          sequences.at(static_cast<size_t>(i) % sequences.size());
      file << "@read" << i << '\n'
           << sequence << "\n+\n"
           << std::string(sequence.size(), 'I') << '\n';
    }
    REQUIRE(file.good());
  }
  for (const std::string route : {"memory", "disk"}) {
    run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
               " -t 1 --compression-route " + route);
    const auto members = spring::read_all_files_from_tar_memory(archive);
    spring::compression_params cp{};
    std::istringstream input_params(members.at("cp.bin"), std::ios::binary);
    spring::read_compression_params(input_params, cp);
    CHECK(cp.read_info.compressor_version == spring::VERSION);
    CHECK(cp.read_info.assay.empty());
    CHECK(cp.read_info.assay_confidence.empty());
    CHECK_FALSE(cp.encoding.poly_at_stripped);
    CHECK_FALSE(cp.encoding.atac_adapter_stripped);
    CHECK_FALSE(cp.encoding.cb_prefix_stripped);
    CHECK_FALSE(cp.encoding.bisulfite_ternary);
    CHECK_FALSE(cp.encoding.index_id_suffix_reconstructed);
    for (const auto &[name, unused] : members) {
      static_cast<void>(unused);
      CHECK(name.find("rna_") == std::string::npos);
      CHECK(name.find("atac_adapter_") == std::string::npos);
      CHECK(name.find("cb_prefix.") == std::string::npos);
      CHECK(name.find("tail_sparse_") == std::string::npos);
    }
    run_spring(spring_exe() + " -d -u -i " + q(archive) + " -o " + q(output) +
               " -t 1");
    check_bytes_equal(read_file_binary(output), read_file_binary(input),
                      "generic assay-like input round-trip");
  }
}

TEST_CASE("Assay inspection uses recorded metadata without decoding") {
  const fs::path dir = "recorded_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto original = spring::read_all_files_from_tar_memory(
      asset_path("compat/1.4.0/bisulfite_pe_fastq.sp"));
  const std::string archive = (dir / "metadata-only.sp").string();
  spring::create_tar_archive_from_sources(
      archive, memory_tar_sources({{"cp.bin", original.at("cp.bin")}}));
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "bisulfite");
  CHECK(result.recorded);
}

TEST_CASE("Preview reports archive format for historical and grouped archives") {
  const fs::path dir = "preview_archive_format_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string log = (dir / "preview.txt").string();
  const auto check_format = [&](const std::string &archive,
                                const std::string &format) {
    REQUIRE(system_status(spring_exe() + " --preview " + q(archive) + " > " +
                          q(log)) == 0);
    std::string output = read_file_binary(log);
    std::erase(output, '\r');
    CHECK(output.find("Archive Format:    " + format + "\n") !=
          std::string::npos);
  };
  const auto v1 = asset_path("compat/1.0.0/dna_se_fastq.sp");
  check_format(v1, "1");
  check_format(asset_path("compat/1.4.0/dna_se_fastq.sp"), "2");
  check_format(asset_path("compat/1.4.0/sc_atac.sp"), "2");
  check_format(asset_path("compat/legacy/se_fastq.spring"), "legacy");

  const auto members = spring::read_all_files_from_tar_memory(v1);
  const std::string &versioned_params = members.at("cp.bin");
  REQUIRE(versioned_params.size() > 8);
  const std::string headerless = (dir / "headerless.sp").string();
  spring::create_tar_archive_from_sources(
      headerless, memory_tar_sources({{"cp.bin", versioned_params.substr(8)}}));
  check_format(headerless, "0");
}

TEST_CASE("Assay preview detects a sample and can run a full audit") {
  const fs::path dir = "detected_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  const std::string log = (dir / "audit.json").string();
  const auto inspect = [&](const std::string &options,
                           const std::string &path) {
    REQUIRE(system_status(spring_exe() + " --preview " + options + " " +
                          q(path) + " -t 1 > " + q(log)) == 0);
    return read_file_binary(log);
  };
  create_atac_like_fastq(input, 300);
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1");
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "atac");
  CHECK_FALSE(result.recorded);
  CHECK_FALSE(result.confidence.empty());
  CHECK(inspect("", archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect("--json", archive).find("\"assay\"") == std::string::npos);
  CHECK(inspect("--assay", archive).find("Assay Type:        atac (detected") !=
        std::string::npos);
  CHECK(inspect("--assay --json", archive).find("\"source\": \"detected\"") !=
        std::string::npos);
  CHECK(inspect("--audit --json", archive).find("\"assay\"") ==
        std::string::npos);
  auto modern_members = spring::read_all_files_from_tar_memory(archive);
  spring::compression_params modern_params{};
  std::istringstream modern_input(modern_members.at("cp.bin"),
                                  std::ios::binary);
  spring::read_compression_params(modern_input, modern_params);
  modern_params.read_info.assay = "dna";
  modern_params.read_info.assay_confidence = "high";
  std::ostringstream modern_output(std::ios::binary);
  spring::write_compression_params(modern_output, modern_params);
  modern_members.at("cp.bin") = modern_output.str();
  modern_members.erase("integrity.meta");
  const std::string modern_archive = (dir / "modern-metadata.sp").string();
  spring::create_tar_archive_from_sources(modern_archive,
                                          memory_tar_sources(modern_members));
  const auto modern = spring::inspect_archive_assay(modern_archive, 1);
  CHECK(modern.type == "atac");
  CHECK_FALSE(modern.recorded);
  REQUIRE(system_status(spring_exe() + " --preview --audit --assay --json " +
                        q(archive) + " -t 1 > " + q(log)) == 0);
  const std::string output = read_file_binary(log);
  CHECK(output.find("\"command\": \"audit\"") != std::string::npos);
  CHECK(output.find("\"status\": \"verified\"") != std::string::npos);
  CHECK(output.find("\"type\": \"atac\"") != std::string::npos);
  CHECK(output.find("\"source\": \"detected\"") != std::string::npos);

  const std::string read2 = (dir / "read2.fastq").string();
  const std::string read3 = (dir / "read3.fastq").string();
  const std::string index = (dir / "index.fastq").string();
  create_atac_like_fastq(read2, 300);
  create_atac_like_fastq(read3, 300);
  create_dummy_fastq(index, 300);
  run_spring(spring_exe() + " -c --R1 " + q(input) + " --R2 " + q(read2) +
             " --R3 " + q(read3) + " --I1 " + q(index) + " -o " + q(archive) +
             " -t 1");
  const auto grouped = spring::inspect_archive_assay(archive, 1);
  CHECK(grouped.type == "sc-atac");
  CHECK_FALSE(grouped.recorded);
  CHECK(inspect("", archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect("--json", archive).find("\"assay\"") == std::string::npos);
  CHECK(inspect("--assay", archive)
            .find("Assay Type:        sc-atac (detected") != std::string::npos);

  for (const std::string fixture : {"bisulfite_pe_fastq.sp", "sc_atac.sp"}) {
    const auto historical = asset_path("compat/1.4.0/" + fixture);
    const std::string expected =
        fixture == "sc_atac.sp" ? "sc-atac" : "bisulfite";
    CHECK(inspect("", historical).find("Assay Type:") == std::string::npos);
    CHECK(inspect("--json", historical).find("\"assay\"") == std::string::npos);
    CHECK(inspect("--assay", historical)
              .find("Assay Type:        " + expected + " (recorded") !=
          std::string::npos);
    const std::string json = inspect("--assay --json", historical);
    CHECK(json.find("\"type\": \"" + expected + "\"") != std::string::npos);
    CHECK(json.find("\"source\": \"recorded\"") != std::string::npos);
  }
}

TEST_CASE("First-block reader stops after one encoded block") {
  const fs::path dir = "first_block_reader_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  for (const auto &[read_length, records, expected] :
       std::array{std::array{36, spring::NUM_READS_PER_BLOCK + 1,
                             spring::NUM_READS_PER_BLOCK},
                  std::array{600, spring::NUM_READS_PER_BLOCK_LONG + 1,
                             spring::NUM_READS_PER_BLOCK_LONG}}) {
    create_custom_fastq(input, records, false, false, read_length);
    run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
               " -t 2");
    SpringReader reader(archive, spring::SpringReaderLane::Reads, 1,
                        spring::SpringReaderScope::FirstBlock);
    spring::ReadRecord record;
    int count = 0;
    bool lengths_match = true;
    while (reader.next(record)) {
      lengths_match &=
          record.sequence.size() == static_cast<size_t>(read_length);
      ++count;
    }
    CHECK(count == expected);
    CHECK(lengths_match);
    CHECK_THROWS_AS(static_cast<void>(reader.verify_digests()),
                    std::runtime_error);
  }
}

TEST_CASE("Malformed text-format metadata fails audit and decompression") {
  const std::string dir = "malformed_text_format_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  const std::string archive = dir + "/archive.sp";
  const std::string corrupt = dir + "/corrupt.sp";
  const std::string output = dir + "/output.fastq";
  {
    std::ofstream file(input, std::ios::binary);
    file << "@a\nACGT\n+comment\nIIII\n@b\nTGCA\n+\nIIII\n";
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1");

  auto members = spring::read_all_files_from_tar_memory(archive);
  REQUIRE(members.contains("format_1.bsc"));
  const std::string &compressed = members.at("format_1.bsc");
  auto format = spring::bsc_decompress_bytes(
      std::vector<char>(compressed.begin(), compressed.end()));
  REQUIRE(format.size() > 1);
  format.at(1) =
      static_cast<char>(static_cast<unsigned char>(format.at(1)) | 4U);
  const auto invalid = spring::bsc_compress_bytes(format);
  members.at("format_1.bsc") = std::string(invalid.begin(), invalid.end());
  members.erase("integrity.meta");
  spring::create_tar_archive_from_sources(corrupt, memory_tar_sources(members));

  std::ostringstream audit;
  CHECK(report_archive_audit(corrupt, audit, false) ==
        ArchiveAuditStatus::failed);
  CHECK(audit.str().find("invalid text format record") != std::string::npos);
  std::ofstream(output, std::ios::binary) << "sentinel";
  CHECK_THROWS_AS(decompress({corrupt}, {output}, 1), std::runtime_error);
  CHECK(read_file_binary(output) == "sentinel");
  fs::remove_all(dir);
}

void check_invalid_short_stream(
    const std::unordered_map<std::string, std::string> &original,
    const std::string &corrupt,
    const std::pair<const char *, const char *> &test_case) {
  const auto &[member, error] = test_case;
  CAPTURE(member);
  auto members = original;
  REQUIRE(members.contains(member));
  const std::string &compressed = members.at(member);
  REQUIRE_FALSE(compressed.empty());
  auto bytes = spring::bsc_decompress_bytes(
      std::vector<char>(compressed.begin(), compressed.end()));
  REQUIRE_FALSE(bytes.empty());
  if (std::string_view(member) == "read_noise.txt.0.bsc") {
    REQUIRE(bytes.back() == '\n');
    bytes.pop_back();
  } else {
    bytes.front() = '?';
  }
  const auto invalid = spring::bsc_compress_bytes(bytes);
  members.at(member) = std::string(invalid.begin(), invalid.end());
  members.erase("integrity.meta");
  spring::create_tar_archive_from_sources(corrupt, memory_tar_sources(members));
  std::ostringstream audit;
  CHECK(report_archive_audit(corrupt, audit, false) ==
        ArchiveAuditStatus::failed);
  CHECK_MESSAGE(audit.str().find(error) != std::string::npos, audit.str());
}

TEST_CASE("Invalid short-read control streams fail audit") {
  const std::string dir = "invalid_short_streams_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string archive = dir + "/archive.sp";
  const std::string corrupt = dir + "/corrupt.sp";
  constexpr int record_count = 500;
  create_custom_paired_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .num_records = record_count,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = false,
      .r1_use_crlf = false,
      .r2_use_crlf = false,
  });
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(archive) + " -t 1");
  const auto original = spring::read_all_files_from_tar_memory(archive);
  for (const auto &[member, error] : std::array{
           std::pair{"read_flag.txt.0.bsc", "invalid read flag"},
           std::pair{"read_rev.txt.0.bsc", "invalid read orientation"},
           std::pair{"read_rev_pair.txt.0.bsc",
                     "invalid relative mate orientation"},
           std::pair{"read_noise.txt.0.bsc", "noise code stream"},
       }) {
    check_invalid_short_stream(original, corrupt, {member, error});
  }
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " -o " + q(archive) +
             " -t 1");
  auto single_members = spring::read_all_files_from_tar_memory(archive);
  const std::string &single_flags = single_members.at("read_flag.txt.0.bsc");
  auto flag_bytes = spring::bsc_decompress_bytes(
      std::vector<char>(single_flags.begin(), single_flags.end()));
  REQUIRE_FALSE(flag_bytes.empty());
  flag_bytes.front() = '1';
  const auto invalid_flags = spring::bsc_compress_bytes(flag_bytes);
  single_members.at("read_flag.txt.0.bsc") =
      std::string(invalid_flags.begin(), invalid_flags.end());
  single_members.erase("integrity.meta");
  spring::create_tar_archive_from_sources(corrupt,
                                          memory_tar_sources(single_members));
  std::ostringstream audit;
  CHECK(report_archive_audit(corrupt, audit, false) ==
        ArchiveAuditStatus::failed);
  CHECK(audit.str().find("invalid read flag") != std::string::npos);
  fs::remove_all(dir);
}

void check_successful_replacement(const std::string &archive,
                                  const std::array<std::string, 4> &paths) {
  const auto &out1 = paths.at(0);
  const auto &out2 = paths.at(1);
  REQUIRE(fs::remove(out2));
  {
    std::ofstream second(out2, std::ios::binary);
    second << "second sentinel";
  }
  CHECK_NOTHROW(decompress({archive}, {out1, out2}, 1));
  check_bytes_equal(read_file_binary(out1), read_file_binary(paths.at(2)),
                    "replacement R1");
  check_bytes_equal(read_file_binary(out2), read_file_binary(paths.at(3)),
                    "replacement R2");
  for (const auto &entry :
       fs::directory_iterator(fs::path(out1).parent_path())) {
    CHECK_FALSE(
        entry.path().filename().string().starts_with(".spring2-output-"));
  }
}

void check_no_output_staging_dirs(const std::string &directory) {
  for (const auto &entry : fs::directory_iterator(directory)) {
    CHECK_FALSE(
        entry.path().filename().string().starts_with(".spring2-output-"));
  }
}

TEST_CASE("Archive Integrity Verification Test") {
  const std::string test_dir = "integrity_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_sp = test_dir + "/test.sp";

  create_dummy_fastq(input_fastq, kIntegrityRecords);

  const std::string compress_cmd = spring_exe() + " -c -a --R1 " +
                                   q(input_fastq) + " -o " + q(archive_sp) +
                                   " -t 1";
  run_spring(compress_cmd);

  const std::string spring2_path = spring_exe();
  const std::string audit_cmd = spring2_path + " -p -a " + q(archive_sp);
  run_spring(audit_cmd);

  const std::string corrupt_dir = test_dir + "/corrupt_work";
  fs::create_directories(corrupt_dir);
  REQUIRE(system_status("tar -xf " + q(archive_sp) + " -C " + q(corrupt_dir)) ==
          0);

  const fs::path cp_path = fs::path(corrupt_dir) / "cp.bin";
  REQUIRE(fs::exists(cp_path));
  const auto cp_size = fs::file_size(cp_path);
  REQUIRE(cp_size > 16);
  fs::resize_file(cp_path, cp_size / 2);

  const std::string corrupted_sp = test_dir + "/corrupted.sp";
  // Relative archive path: GNU tar treats "D:/..." as a remote host on Windows.
  const std::string retar_cmd =
      "cd " + q(corrupt_dir) + " && tar -cf " + q("../corrupted.sp") + " *";
  REQUIRE(system_status(retar_cmd) == 0);

  const std::string audit_log = test_dir + "/corrupt_audit.log";
  const std::string audit_corrupt_cmd = spring2_path + " -p -a " +
                                        q(corrupted_sp) + " > " + q(audit_log) +
                                        " 2>&1";
  const int ret = system_status(audit_corrupt_cmd);

  bool audit_detected_corruption = (ret != 0);
  if (!audit_detected_corruption) {
    REQUIRE(fs::exists(audit_log));
    std::ifstream ifs(audit_log, std::ios::binary);
    REQUIRE(ifs.is_open());
    const std::string output((std::istreambuf_iterator<char>(ifs)),
                             std::istreambuf_iterator<char>());
    REQUIRE(!output.empty());
    audit_detected_corruption =
        output.find("Original Input 1:  input.fastq") == std::string::npos;
  }
  CHECK(audit_detected_corruption);

  fs::remove_all(test_dir);
}

TEST_CASE("Failed decompression preserves existing output files") {
  const std::string test_dir = "decompression_output_safety_test_tmp";
  fs::create_directories(test_dir);
  const std::string r1 = test_dir + "/input_R1.fastq";
  const std::string r2 = test_dir + "/input_R2.fastq";
  const std::string archive = test_dir + "/paired.sp";
  const std::string corrupted = test_dir + "/corrupted.sp";
  const std::string out1 = test_dir + "/output_R1.fastq";
  const std::string out2 = test_dir + "/output_R2.fastq";
  create_custom_paired_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .num_records = kIntegrityRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = false,
      .r1_use_crlf = false,
      .r2_use_crlf = false,
  });
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(archive) + " -t 1");

  auto members = spring::read_all_files_from_tar_memory(archive);
  corrupt_sequence_digest(members);
  spring::create_tar_archive_from_sources(corrupted,
                                          memory_tar_sources(members));

  {
    std::ofstream first(out1, std::ios::binary);
    first << "first sentinel";
    std::ofstream second(out2, std::ios::binary);
    second << "second sentinel";
  }
  CHECK_THROWS_AS(decompress({corrupted}, {out1, out2}, 1), std::runtime_error);
  CHECK(read_file_binary(out1) == "first sentinel");
  CHECK(read_file_binary(out2) == "second sentinel");
  check_no_output_staging_dirs(test_dir);

  {
    const ScopedEnvVar failure_point(
        {.name = "SPRING_TEST_FAILURE_POINT", .value = "decompression-write"});
    CHECK_THROWS_AS(decompress({archive}, {out1, out2}, 1), std::runtime_error);
  }
  CHECK(read_file_binary(out1) == "first sentinel");
  CHECK(read_file_binary(out2) == "second sentinel");
  check_no_output_staging_dirs(test_dir);

  {
    const ScopedEnvVar failure_point({
        .name = "SPRING_TEST_FAILURE_POINT",
        .value = "decompression-install-2",
    });
    CHECK_THROWS_AS(decompress({archive}, {out1, out2}, 1), std::runtime_error);
  }
  CHECK(read_file_binary(out1) == "first sentinel");
  CHECK(read_file_binary(out2) == "second sentinel");
  check_no_output_staging_dirs(test_dir);

  fs::remove(out1);
  fs::remove(out2);
  CHECK_THROWS_AS(decompress({corrupted}, {out1, out2}, 1), std::runtime_error);
  CHECK_FALSE(fs::exists(out1));
  CHECK_FALSE(fs::exists(out2));

  {
    std::ofstream first(out1, std::ios::binary);
    first << "first sentinel";
  }
  fs::create_directory(out2);
  CHECK_THROWS_AS(decompress({archive}, {out1, out2}, 1), std::runtime_error);
  CHECK(read_file_binary(out1) == "first sentinel");
  CHECK(fs::is_directory(out2));
  check_successful_replacement(archive, {out1, out2, r1, r2});
  fs::remove_all(test_dir);
}

TEST_CASE("Grouped decompression preserves all outputs on later failure") {
  const std::string test_dir = "grouped_output_safety_test_tmp";
  fs::create_directories(test_dir);
  const std::string r1 = test_dir + "/input_R1.fastq";
  const std::string r2 = test_dir + "/input_R2.fastq";
  const std::string i1 = test_dir + "/input_I1.fastq";
  const std::string archive = test_dir + "/grouped.sp";
  const std::string corrupted = test_dir + "/corrupted.sp";
  const std::array<std::string, 3> outputs{
      test_dir + "/out_R1.fastq",
      test_dir + "/out_R2.fastq",
      test_dir + "/out_I1.fastq",
  };
  create_custom_paired_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .num_records = kIntegrityRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = false,
      .r1_use_crlf = false,
      .r2_use_crlf = false,
  });
  create_dummy_fastq(i1, kIntegrityRecords);
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --I1 " +
             q(i1) + " -o " + q(archive) + " -t 1");
  auto outer = spring::read_all_files_from_tar_memory(archive);
  REQUIRE(outer.contains("bundle.meta"));
  const auto manifest =
      spring::read_bundle_manifest_from_string(outer.at("bundle.meta"));
  REQUIRE(manifest.has_index);
  REQUIRE(outer.contains(manifest.index_archive_name));
  auto index_members = spring::read_all_files_from_tar_bytes(
      outer.at(manifest.index_archive_name));
  corrupt_sequence_digest(index_members);
  outer.at(manifest.index_archive_name) =
      spring::create_tar_archive_from_sources_bytes(
          memory_tar_sources(index_members));
  outer.erase("integrity.meta");
  spring::create_tar_archive_from_sources(corrupted, memory_tar_sources(outer));
  for (const auto &output : outputs) {
    std::ofstream file(output, std::ios::binary);
    file << "sentinel";
  }
  CHECK_THROWS_AS(
      decompress({corrupted}, {outputs.at(0), outputs.at(1), outputs.at(2)}, 1),
      std::runtime_error);
  for (const auto &output : outputs) {
    CHECK(read_file_binary(output) == "sentinel");
  }
  fs::remove_all(test_dir);
}

TEST_CASE("Legacy unordered grouped archives warn about lane alignment") {
  const std::string dir = "legacy_grouped_order_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string i1 = dir + "/i1.fastq";
  create_custom_paired_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .num_records = kIntegrityRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = false,
      .r1_use_crlf = false,
      .r2_use_crlf = false,
  });
  create_dummy_fastq(i1, kIntegrityRecords);
  const std::string reads = dir + "/reads.sp";
  const std::string index = dir + "/index.sp";
  const std::string grouped = dir + "/grouped.sp";
  const std::string log = dir + "/decode.log";
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_index = true;
  manifest.index_archive_name = "index.sp";
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.i1_name = "i1.fastq";
  for (const bool unordered : {false, true}) {
    const std::string strip = unordered ? " --strip o" : "";
    run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
               q(reads) + " -t 1" + strip);
    run_spring(spring_exe() + " -c --R1 " + q(i1) + " -o " + q(index) +
               " -t 1" + strip);
    const std::string index_original = dir + "/index-original.fastq";
    run_spring(spring_exe() + " -d -i " + q(index) + " -o " +
               q(index_original) + " -t 1");
    for (const auto &[version, legacy] : std::array{
             std::pair{"1.3.0", true},
             std::pair{"1.4.0-rc.1", true},
             std::pair{"1.4.0", true},
             std::pair{"1.4.1", false},
             std::pair{"1.5.0-rc.1", false},
             std::pair{"1.5.0", false},
         }) {
      const auto with_version = [&](const std::string &path) {
        auto members = spring::read_all_files_from_tar_memory(path);
        std::istringstream input(members.at("cp.bin"), std::ios::binary);
        spring::compression_params cp{};
        spring::read_compression_params(input, cp);
        cp.read_info.compressor_version = version;
        std::ostringstream output(std::ios::binary);
        spring::write_compression_params(output, cp);
        members.at("cp.bin") = output.str();
        members.erase("integrity.meta");
        return spring::create_tar_archive_from_sources_bytes(
            memory_tar_sources(members));
      };
      for (const bool alias_only : {false, true}) {
        manifest.has_index = !alias_only;
        manifest.has_r3 = alias_only;
        manifest.read3_alias_source = alias_only ? "R1" : "";
        manifest.r3_name = alias_only ? "r3.fastq" : "";
        spring::create_tar_archive_from_sources(
            grouped,
            memory_tar_sources({
                {"reads.sp", with_version(reads)},
                {"index.sp", with_version(index)},
                {"bundle.meta", spring::serialize_bundle_manifest(manifest)},
            }));
        REQUIRE(system_status(spring_exe() + " -d -i " + q(grouped) + " -o " +
                              q(dir + "/out1.fastq") + " " +
                              q(dir + "/out2.fastq") + " " +
                              q(dir + "/out3.fastq") + " -t 1 > " + q(log) +
                              " 2>&1") == 0);
        const bool warned =
            read_file_binary(log).find(
                "restored records may not align across") != std::string::npos;
        CHECK_MESSAGE(warned == (unordered && legacy), version, " ",
                      read_file_binary(log));
        if (unordered && !legacy && !alias_only) {
          check_bytes_equal(read_file_binary(dir + "/out3.fastq"),
                            read_file_binary(index_original),
                            "newer index lane order");
        }
      }
    }
  }
  fs::remove_all(dir);
}

auto fastq_records(const std::string &content)
    -> std::vector<std::pair<std::string, std::string>> {
  std::istringstream input(content);
  std::vector<std::pair<std::string, std::string>> result;
  std::string id;
  std::string sequence;
  std::string plus;
  std::string quality;
  while (std::getline(input, id)) {
    REQUIRE(static_cast<bool>(std::getline(input, sequence)));
    REQUIRE(static_cast<bool>(std::getline(input, plus)));
    REQUIRE(static_cast<bool>(std::getline(input, quality)));
    const auto space = id.find(' ');
    std::string record = id;
    record += '\n';
    record += sequence;
    record += '\n';
    record += plus;
    record += '\n';
    record += quality;
    result.emplace_back(id.substr(0, space), record);
  }
  return result;
}

void check_recovered_lane(const std::array<std::string, 2> &paths, bool gzip,
                          size_t lane, std::vector<std::string> &ordered_keys) {
  const auto decoded = fastq_records(gzip ? read_gzip_file_binary(paths.at(0))
                                          : read_file_binary(paths.at(0)));
  const auto original = fastq_records(read_file_binary(paths.at(1)));
  std::unordered_map<std::string, std::string> expected;
  for (const auto &[key, value] : original) {
    REQUIRE(expected.emplace(key, value).second);
  }
  REQUIRE(decoded.size() == original.size());
  for (size_t i = 0; i < decoded.size(); ++i) {
    const auto &[key, value] = decoded.at(i);
    REQUIRE(expected.contains(key));
    CHECK(expected.at(key) == value);
    if (lane == 0) {
      ordered_keys.push_back(key);
    } else {
      CHECK(ordered_keys.at(i) == key);
    }
  }
}

void check_recovered_lanes(const std::array<std::string, 2> &paths,
                           const std::array<std::string, 5> &originals) {
  const auto &dir = paths.at(0);
  const auto &grouped = paths.at(1);
  for (const bool gzip : {false, true}) {
    std::array<std::string, 5> outputs;
    for (size_t i = 0; i < outputs.size(); ++i) {
      outputs.at(i) =
          dir + "/out" + std::to_string(i) + (gzip ? ".fastq.gz" : ".fastq");
    }
    const std::string log = dir + "/recovery.log";
    std::string cmd = spring_exe() + " -d -i " + q(grouped) + " -o";
    for (const auto &output : outputs) {
      cmd.push_back(' ');
      cmd += q(output);
    }
    REQUIRE(system_status(cmd + " -t 1 > " + q(log) + " 2>&1") == 0);
    CHECK(read_file_binary(log).find("Grouped lane alignment restored") !=
          std::string::npos);
    std::vector<std::string> ordered_keys;
    for (size_t lane = 0; lane < outputs.size(); ++lane) {
      check_recovered_lane({outputs.at(lane), originals.at(lane)}, gzip, lane,
                           ordered_keys);
    }
  }
}

TEST_CASE("Legacy unordered grouped lanes are realigned by preserved IDs") {
  const std::string dir = "legacy_grouped_recovery_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string i1 = dir + "/i1.fastq";
  const std::string i2 = dir + "/i2.fastq";
  constexpr int record_count = 1000;
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = i1,
      .i2_path = i2,
      .num_records = record_count,
  });
  const std::string reads = dir + "/reads.sp";
  const std::string read3 = dir + "/read3.sp";
  const std::string index = dir + "/index.sp";
  const std::string grouped = dir + "/grouped.sp";
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(reads) + " -t 1 --strip o");
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " -o " + q(read3) +
             " -t 1 --strip o");
  run_spring(spring_exe() + " -c --R1 " + q(i1) + " --R2 " + q(i2) + " -o " +
             q(index) + " -t 1 --strip o");
  const auto legacy_bytes = [&](const std::string &path) {
    auto members = spring::read_all_files_from_tar_memory(path);
    std::istringstream input(members.at("cp.bin"), std::ios::binary);
    spring::compression_params cp{};
    spring::read_compression_params(input, cp);
    cp.read_info.compressor_version = "1.4.0";
    std::ostringstream output(std::ios::binary);
    spring::write_compression_params(output, cp);
    members.at("cp.bin") = output.str();
    members.erase("integrity.meta");
    return spring::create_tar_archive_from_sources_bytes(
        memory_tar_sources(members));
  };
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_r3 = true;
  manifest.read3_archive_name = "read3.sp";
  manifest.has_index = true;
  manifest.index_archive_name = "index.sp";
  manifest.has_i2 = true;
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.r3_name = "r3.fastq";
  manifest.i1_name = "i1.fastq";
  manifest.i2_name = "i2.fastq";
  const auto create_bundle = [&] {
    spring::create_tar_archive_from_sources(
        grouped,
        memory_tar_sources({
            {"reads.sp", legacy_bytes(reads)},
            {"read3.sp", legacy_bytes(read3)},
            {"index.sp", legacy_bytes(index)},
            {"bundle.meta", spring::serialize_bundle_manifest(manifest)},
        }));
  };
  create_bundle();
  const std::array<std::string, 5> originals{r1, r2, r1, i1, i2};
  check_recovered_lanes({dir, grouped}, originals);
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " -o " + q(read3) +
             " -t 1");
  create_bundle();
  spring::UpgradeOptions mixed_order;
  mixed_order.input_path = grouped;
  mixed_order.output_path = dir + "/mixed-order-upgrade.sp";
  mixed_order.num_threads = 1;
  CHECK_THROWS_WITH_AS(
      spring::upgrade(mixed_order),
      "Cannot upgrade grouped archive without losing independently "
      "preserved secondary lane order.",
      std::runtime_error);
  CHECK_FALSE(fs::exists(mixed_order.output_path));
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " -o " + q(read3) +
             " -t 1 --strip o");
  const auto check_fallback = [&](const std::string &reason) {
    create_bundle();
    const std::string log = dir + "/fallback.log";
    const std::array<std::string, 5> outputs{
        dir + "/fallback1.fastq",  dir + "/fallback2.fastq",
        dir + "/fallback3.fastq",  dir + "/fallbacki1.fastq",
        dir + "/fallbacki2.fastq",
    };
    std::string cmd = spring_exe() + " -d -i " + q(grouped) + " -o";
    for (const auto &output : outputs) {
      cmd.push_back(' ');
      cmd += q(output);
    }
    REQUIRE(system_status(cmd + " -t 1 > " + q(log) + " 2>&1") == 0);
    CHECK(read_file_binary(log).find(reason) != std::string::npos);
    CHECK(read_file_binary(log).find("Grouped lane alignment restored") ==
          std::string::npos);
    const std::string previous = read_file_binary(outputs.at(0));
    CHECK_THROWS_AS(decompress({grouped}, {outputs.begin(), outputs.end()}, 1,
                               log_level::quiet, false, true),
                    std::runtime_error);
    CHECK(read_file_binary(outputs.at(0)) == previous);
    const std::string upgrade_output = dir + "/must-not-upgrade.sp";
    spring::UpgradeOptions upgrade_options;
    upgrade_options.input_path = grouped;
    upgrade_options.output_path = upgrade_output;
    upgrade_options.num_threads = 1;
    upgrade_options.verbosity = log_level::quiet;
    CHECK_THROWS_AS(spring::upgrade(upgrade_options), std::runtime_error);
    CHECK_FALSE(fs::exists(upgrade_output));
    const std::string standalone3 = dir + "/standalone3.fastq";
    const std::string standalone1 = dir + "/standalone1.fastq";
    const std::string standalone2 = dir + "/standalone2.fastq";
    decompress({read3}, {standalone3}, 1, log_level::quiet);
    decompress({index}, {standalone1, standalone2}, 1, log_level::quiet);
    check_bytes_equal(read_file_binary(outputs.at(2)),
                      read_file_binary(standalone3), "unaligned R3");
    check_bytes_equal(read_file_binary(outputs.at(3)),
                      read_file_binary(standalone1), "unaligned I1");
    check_bytes_equal(read_file_binary(outputs.at(4)),
                      read_file_binary(standalone2), "unaligned I2");
  };
  {
    auto duplicate = fastq_records(read_file_binary(r1));
    const std::string first_header =
        duplicate.at(0).second.substr(0, duplicate.at(0).second.find('\n'));
    duplicate.at(1).second.replace(0, duplicate.at(1).second.find('\n'),
                                   first_header);
    std::ofstream out(dir + "/duplicate.fastq", std::ios::binary);
    REQUIRE(out.is_open());
    for (const auto &[key, value] : duplicate) {
      (void)key;
      out << value << "\n";
    }
    REQUIRE(static_cast<bool>(out));
  }
  run_spring(spring_exe() + " -c --R1 " + q(dir + "/duplicate.fastq") + " -o " +
             q(read3) + " -t 1 --strip o");
  check_fallback("duplicate read IDs");
  {
    auto mismatch = fastq_records(read_file_binary(i1));
    mismatch.at(0).second.replace(0, mismatch.at(0).second.find('\n'),
                                  "@unmatched");
    std::ofstream out(dir + "/mismatch.fastq", std::ios::binary);
    REQUIRE(out.is_open());
    for (const auto &[key, value] : mismatch) {
      (void)key;
      out << value << "\n";
    }
    REQUIRE(static_cast<bool>(out));
  }
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " -o " + q(read3) +
             " -t 1 --strip o");
  run_spring(spring_exe() + " -c --R1 " + q(dir + "/mismatch.fastq") +
             " --R2 " + q(i2) + " -o " + q(index) + " -t 1 --strip o");
  check_fallback("read IDs differ");
  run_spring(spring_exe() + " -c --R1 " + q(i1) + " --R2 " + q(i2) + " -o " +
             q(index) + " -t 1 --strip io");
  check_fallback("read IDs were stripped");
  fs::remove_all(dir);
}

// Assertion macros contribute most of this end-to-end test's complexity.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
TEST_CASE("New unordered grouped archives share one order without IDs") {
  const std::string dir = "grouped_shared_order_test_tmp";
  fs::create_directories(dir);
  const std::array<std::string, 5> paths{
      dir + "/r1.fastq", dir + "/r2.fastq", dir + "/r3.fastq",
      dir + "/i1.fastq", dir + "/i2.fastq",
  };
  constexpr int count = 1000;
  constexpr int key_stride = 73;
  constexpr int sequence_suffix_length = 72;
  constexpr int read_length = 80;
  std::array<std::unordered_map<std::string, std::string>, 5> expected;
  std::unordered_map<std::string, int> original_indexes;
  std::vector<std::string> original_order;
  {
    std::array<std::ofstream, 5> outputs;
    for (size_t lane = 0; lane < paths.size(); ++lane) {
      outputs.at(lane).open(paths.at(lane), std::ios::binary);
      REQUIRE(outputs.at(lane).is_open());
    }
    constexpr std::array bases{'A', 'C', 'G', 'T'};
    for (int i = 0; i < count; ++i) {
      auto value = static_cast<unsigned>((i * key_stride) % 4096);
      std::string key(8, 'A');
      for (char &base : key) {
        base = bases.at(value % 4);
        value /= 4;
      }
      original_order.push_back(key);
      REQUIRE(original_indexes.emplace(key, i).second);
      for (size_t lane = 0; lane < paths.size(); ++lane) {
        std::string sequence = key;
        for (int j = 0; j < sequence_suffix_length; ++j) {
          sequence += bases.at((static_cast<unsigned>(i / 4) +
                                static_cast<unsigned>(j / 9) +
                                static_cast<unsigned>(lane)) %
                               4);
        }
        if (i % 7 == 0) {
          sequence.at(35) = 'N';
        }
        REQUIRE(expected.at(lane).emplace(key, sequence).second);
        outputs.at(lane) << "@read" << (i % 5 == 0 ? 0 : i) << " " << (lane + 1)
                         << ":N:0:ACGT\n"
                         << sequence << "\n+\n"
                         << std::string(read_length,
                                        static_cast<char>('!' + (i % 40)))
                         << "\n";
      }
    }
  }
  const std::string archive = dir + "/shared.sp";
  const std::string blocked_workspace = dir + "/not-a-directory";
  const std::string disk_workspace = dir + "/disk-work";
  const std::array<std::string, 5> ordered_outputs{
      dir + "/ordered1.fastq",  dir + "/ordered2.fastq",
      dir + "/ordered3.fastq",  dir + "/orderedi1.fastq",
      dir + "/orderedi2.fastq",
  };
  fs::create_directories(disk_workspace);
  {
    std::ofstream blocker(blocked_workspace, std::ios::binary);
    blocker << "unchanged";
    REQUIRE(static_cast<bool>(blocker));
  }
  struct route_case {
    const char *route;
    const char *strip;
    bool disk;
  };
  for (const auto &[route, strip, chunked] : {
           route_case{.route = "memory", .strip = "", .disk = false},
           route_case{.route = "disk", .strip = "ioq", .disk = true},
           route_case{.route = "auto", .strip = "o", .disk = false},
           route_case{.route = "auto", .strip = "io", .disk = true},
       }) {
    const std::string strip_value = strip;
    const ScopedEnvVar chunk_size({
        .name = "SPRING2_REORDER_CHUNK_SIZE",
        .value = chunked ? "500" : "50000000",
    });
    const std::string log = dir + "/compress.log";
    const std::string memory_options =
        chunked ? " --tmp-dir " + q(disk_workspace) +
                      (std::string(route) == "auto" ? " -m 0.2" : " -m 2")
                : " --tmp-dir " + q(blocked_workspace) + " -m 8";
    const std::string strip_option =
        strip_value.empty() ? "" : " --strip " + strip_value;
    std::string compress_command =
        spring_exe() + " -c --R1 " + q(paths.at(0)) + " --R2 " +
        q(paths.at(1)) + " --R3 " + q(paths.at(2)) + " --I1 " + q(paths.at(3)) +
        " --I2 " + q(paths.at(4)) + " -o " + q(archive) + " -t 2" +
        strip_option + " --compression-route ";
    compress_command += route;
    compress_command += memory_options;
    compress_command += " -v info > " + q(log) + " 2>&1";
    REQUIRE(system_status(compress_command) == 0);
    if (std::string(route) == "auto") {
      CHECK(read_file_binary(log).find("Automatic per-stage storage plan") !=
            std::string::npos);
    } else {
      CHECK(read_file_binary(log).find("Automatic per-stage storage plan") ==
            std::string::npos);
    }
    if (chunked) {
      CHECK(read_file_binary(log).find("chunks of up to 500 reads") !=
            std::string::npos);
      CHECK(read_file_binary(log).find("Compression storage path: disk_path") !=
            std::string::npos);
      CHECK(fs::is_empty(disk_workspace));
    } else {
      CHECK(read_file_binary(log).find(
                "Compression storage path: memory_path") != std::string::npos);
      CHECK(read_file_binary(blocked_workspace) == "unchanged");
    }
    SpringReader reads(archive, spring::SpringReaderLane::Reads, 2);
    SpringReader read3(archive, spring::SpringReaderLane::Read3, 2);
    SpringReader indexes(archive, spring::SpringReaderLane::Index, 2);
    ReadRecord r1;
    ReadRecord r2;
    ReadRecord r3;
    ReadRecord i1;
    ReadRecord i2;
    bool reordered = false;
    for (int i = 0; i < count; ++i) {
      REQUIRE(reads.next(r1, r2));
      REQUIRE(read3.next(r3));
      REQUIRE(indexes.next(i1, i2));
      const auto key = r1.sequence.substr(0, 8);
      reordered = reordered || key != original_order.at(static_cast<size_t>(i));
      const std::array<const ReadRecord *, 5> records{&r1, &r2, &r3, &i1, &i2};
      for (size_t lane = 0; lane < records.size(); ++lane) {
        REQUIRE(expected.at(lane).contains(key));
        CHECK(records.at(lane)->sequence == expected.at(lane).at(key));
        if (strip_value.empty() || strip_value == "o") {
          const int original = original_indexes.at(key);
          CHECK(records.at(lane)->id ==
                "@read" + std::to_string(original % 5 == 0 ? 0 : original) +
                    " " + std::to_string(lane + 1) + ":N:0:ACGT");
          CHECK(records.at(lane)->quality ==
                std::string(read_length,
                            static_cast<char>('!' + (original % 40))));
        }
      }
    }
    const bool should_reorder = !strip_value.empty();
    CHECK(reordered == should_reorder);
    CHECK_FALSE(reads.next(r1, r2));
    CHECK_FALSE(read3.next(r3));
    CHECK_FALSE(indexes.next(i1, i2));
    if (std::string(route) == "memory") {
      std::string decompress_cmd =
          spring_exe() + " -d -i " + q(archive) + " -o";
      for (const auto &path : ordered_outputs) {
        decompress_cmd += " " + q(path);
      }
      run_spring(decompress_cmd + " -t 2");
      for (size_t i = 0; i < paths.size(); ++i) {
        check_bytes_equal(read_file_binary(ordered_outputs.at(i)),
                          read_file_binary(paths.at(i)),
                          "ordered grouped memory");
      }
    }
  }
  CHECK(read_file_binary(blocked_workspace) == "unchanged");
  run_spring(spring_exe() + " -c --R1 " + q(paths.at(0)) + " --R2 " +
             q(paths.at(1)) + " --R3 " + q(paths.at(1)) + " --I1 " +
             q(paths.at(3)) + " -o " + q(archive) + " -t 2 --strip io --audit");
  {
    SpringReader reads(archive, spring::SpringReaderLane::Reads, 2);
    SpringReader read3(archive, spring::SpringReaderLane::Read3, 2);
    SpringReader index(archive, spring::SpringReaderLane::Index, 2);
    ReadRecord r1;
    ReadRecord r2;
    ReadRecord r3;
    ReadRecord i1;
    for (int i = 0; i < count; ++i) {
      REQUIRE(reads.next(r1, r2));
      REQUIRE(read3.next(r3));
      REQUIRE(index.next(i1));
      CHECK(r3.sequence == r2.sequence);
      CHECK(i1.sequence.substr(0, 8) == r1.sequence.substr(0, 8));
    }
    CHECK_FALSE(reads.next(r1, r2));
    CHECK_FALSE(read3.next(r3));
    CHECK_FALSE(index.next(i1));
  }
  run_spring(spring_exe() + " -c --R1 " + q(paths.at(0)) + " --R2 " +
             q(paths.at(1)) + " --R3 " + q(paths.at(0)) + " -o " + q(archive) +
             " -t 2 --strip o");
  const std::string alias1 = dir + "/alias1.fastq";
  const std::string alias2 = dir + "/alias2.fastq";
  const std::string alias3 = dir + "/alias3.fastq";
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(alias1) + " " +
             q(alias2) + " " + q(alias3) + " -t 1");
  check_bytes_equal(read_file_binary(alias1), read_file_binary(alias3),
                    "unordered R1 alias");
  const std::string short_index = dir + "/short.fastq";
  {
    std::ofstream out(short_index, std::ios::binary);
    out << "@one\nACGT\n+\nIIII\n";
    REQUIRE(static_cast<bool>(out));
  }
  const std::string existing = dir + "/existing.sp";
  {
    std::ofstream out(existing, std::ios::binary);
    out << "existing archive";
  }
  const std::string log = dir + "/failure.log";
  CHECK(system_status(spring_exe() + " -c --R1 " + q(paths.at(0)) + " --R2 " +
                      q(paths.at(1)) + " --I1 " + q(short_index) +
                      " --strip o -o " + q(existing) + " -t 1 > " + q(log) +
                      " 2>&1") != 0);
  CHECK(read_file_binary(log).find("different read counts") !=
        std::string::npos);
  CHECK(read_file_binary(existing) == "existing archive");
  fs::remove_all(dir);
}

TEST_CASE("Shared ordering preserves FASTQ end-of-file formatting") {
  const std::string dir = "grouped_shared_format_test_tmp";
  fs::create_directories(dir);
  const auto order = fs::path(dir) / "order";
  spring::write_grouped_shared_order({2, 3, 0, 4, 1, 5}, {}, 6, order);
  const std::string input = dir + "/input.fastq";
  const auto output = fs::path(dir) / "ordered.fastq";
  const std::string first = "@a\r\nA\r\n+\r\nI\r\n";
  const std::string second = "@b\r\nC\r\n+\r\nI\r\n";
  const std::string third = "@c\r\nG\r\n+\r\nI";
  {
    std::ofstream out(input, std::ios::binary);
    out << first << second << third;
    REQUIRE(static_cast<bool>(out));
  }
  spring::stage_grouped_lane_in_shared_order({
      .input = input,
      .order = order,
      .output = output,
      .scratch = fs::path(dir) / "scratch",
  });
  std::string expected = third;
  expected += "\r\n";
  expected += first;
  expected += second.substr(0, second.size() - 2);
  CHECK(read_file_binary(output.string()) == expected);
  CHECK(spring::reorder_grouped_lane_in_memory(input, {2, 0, 1}) ==
        read_file_binary(output.string()));
  {
    std::ofstream out(input, std::ios::binary);
    out << first << second << third << "\r\n\r\n";
    REQUIRE(static_cast<bool>(out));
  }
  spring::stage_grouped_lane_in_shared_order({
      .input = input,
      .order = order,
      .output = output,
      .scratch = fs::path(dir) / "scratch",
  });
  expected = third;
  expected += "\r\n";
  expected += first;
  expected += second;
  expected += "\r\n";
  CHECK(read_file_binary(output.string()) == expected);
  CHECK(spring::reorder_grouped_lane_in_memory(input, {2, 0, 1}) ==
        read_file_binary(output.string()));
  fs::remove_all(dir);
}

// Assertion macros contribute most of this end-to-end test's complexity.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
TEST_CASE("Shared grouped ordering supports long FASTA and BGZF input") {
  const std::string dir = "grouped_shared_fasta_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fa";
  const std::string r2 = dir + "/r2.fa";
  const std::string r3 = dir + "/r3.fa.gz";
  const std::string i1 = dir + "/i1.fa.gz";
  const std::string archive = dir + "/test.sp";
  std::string first;
  std::string second;
  for (int i = 0; i < 32; ++i) {
    const std::string header = ">read" + std::to_string(i) + "\r\n";
    const std::string sequence =
        std::string(static_cast<size_t>(i + 1), 'A') + "cGTACGTACGTACGT";
    first += header;
    first += sequence.substr(0, 8);
    first += "\r\n";
    first += sequence.substr(8);
    first += "\r\n";
    second += header + sequence + "\r\n";
  }
  {
    std::ofstream out1(r1, std::ios::binary);
    std::ofstream out2(r2, std::ios::binary);
    std::ofstream out3(r3, std::ios::binary);
    std::ofstream outi(i1, std::ios::binary);
    out1 << first;
    out2 << second;
    out3 << spring::gzip_compress_string(first, 1);
    for (const auto &block : spring::bgzf_compress_buffer(second, 1)) {
      outi << block;
    }
    outi << spring::bgzf_eof_block();
    REQUIRE(static_cast<bool>(out1));
    REQUIRE(static_cast<bool>(out2));
    REQUIRE(static_cast<bool>(out3));
    REQUIRE(static_cast<bool>(outi));
  }
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --R3 " +
             q(r3) + " --I1 " + q(i1) + " -o " + q(archive) +
             " -t 1 --strip io --compression-route memory");
  {
    SpringReader reads(archive, spring::SpringReaderLane::Reads, 1);
    SpringReader read3(archive, spring::SpringReaderLane::Read3, 1);
    SpringReader index(archive, spring::SpringReaderLane::Index, 1);
    CHECK(reads.params().encoding.long_flag);
    CHECK(read3.params().gzip.streams[0].was_gzipped);
    CHECK(read3.params().read_info.input_filename_1 == "r3.fa.gz");
    CHECK(index.params().gzip.streams[0].is_bgzf);
    ReadRecord first_read;
    ReadRecord second_read;
    ReadRecord third_read;
    ReadRecord index_read;
    for (int i = 0; i < 32; ++i) {
      REQUIRE(reads.next(first_read, second_read));
      REQUIRE(read3.next(third_read));
      REQUIRE(index.next(index_read));
      CHECK(first_read.sequence == second_read.sequence);
      CHECK(first_read.sequence == third_read.sequence);
      CHECK(first_read.sequence == index_read.sequence);
    }
    CHECK_FALSE(reads.next(first_read, second_read));
    CHECK_FALSE(read3.next(third_read));
    CHECK_FALSE(index.next(index_read));
  }
  const std::string out1 = dir + "/out1.fa";
  const std::string out2 = dir + "/out2.fa";
  const std::string out3 = dir + "/out3.fa.gz";
  const std::string outi = dir + "/outi.fa.gz";
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(out1) + " " +
             q(out2) + " " + q(out3) + " " + q(outi) + " -t 1");
  CHECK_FALSE(read_gzip_file_binary(out3).empty());
  CHECK_FALSE(read_gzip_file_binary(outi).empty());
  const std::string bgzf = read_file_binary(outi);
  REQUIRE(bgzf.size() > 14);
  CHECK(bgzf.at(12) == 'B');
  CHECK(bgzf.at(13) == 'C');
  fs::remove_all(dir);
}

TEST_CASE("Grouped recovery partitions large ID indexes on disk") {
  const std::string dir = "grouped_recovery_partition_test_tmp";
  fs::create_directories(dir);
  const std::string primary = dir + "/primary.fastq";
  const std::string lane_path = dir + "/lane.fastq";
  constexpr int record_count = 2150;
  const std::string prefix(16000, 'A');
  {
    std::ofstream first(primary, std::ios::binary);
    std::ofstream second(lane_path, std::ios::binary);
    REQUIRE(first.is_open());
    REQUIRE(second.is_open());
    for (int i = 0; i < record_count; ++i) {
      first << "@" << prefix << i << "\nACGT\n+\nIIII\n";
      second << "@" << prefix << (record_count - i - 1) << "\nACGT\n+\nIIII\n";
    }
    REQUIRE(static_cast<bool>(first));
    REQUIRE(static_cast<bool>(second));
  }
  spring::grouped_recovery_lane reads{};
  reads.paths.at(0) = primary;
  spring::grouped_recovery_lane lane{};
  lane.paths.at(0) = lane_path;
  CHECK(spring::recover_grouped_lane_order(reads, {lane},
                                           fs::path(dir) / "scratch", false)
            .empty());
  check_bytes_equal(read_file_binary(lane_path), read_file_binary(primary),
                    "partitioned lane recovery");
  CHECK_FALSE(fs::exists(fs::path(dir) / "scratch"));
  fs::remove_all(dir);
}

void write_bgzf_file(const fs::path &path, const std::string &data) {
  std::ofstream out(path, std::ios::binary);
  REQUIRE(out.is_open());
  for (const auto &block : spring::bgzf_compress_buffer(data)) {
    out.write(block.data(), static_cast<std::streamsize>(block.size()));
  }
  out << spring::bgzf_eof_block();
  REQUIRE(static_cast<bool>(out));
}

TEST_CASE("Grouped recovery preserves BGZF FASTA layout") {
  const std::string dir = "grouped_recovery_bgzf_test_tmp";
  fs::create_directories(dir);
  const std::string primary = dir + "/primary.fasta.gz";
  const std::string lane_path = dir + "/lane.fasta.gz";
  const std::string reference =
      ">read1/1 1:N:0:X\r\nAC\r\nGT\r\n>read2/1 1:N:0:X\r\nTG\r\n";
  const std::string reverse =
      ">read2/3 3:N:0:X\r\nTT\r\n\r\n>read1/3 3:N:0:X\r\nAA\r\nCC\r\n";
  const std::string expected =
      ">read1/3 3:N:0:X\r\nAA\r\nCC\r\n>read2/3 3:N:0:X\r\nTT\r\n\r\n";
  write_bgzf_file(primary, reference);
  write_bgzf_file(lane_path, reverse);
  spring::grouped_recovery_lane reads{};
  reads.paths.at(0) = primary;
  reads.params.encoding.fasta_mode = true;
  spring::grouped_recovery_lane lane{};
  lane.paths.at(0) = lane_path;
  lane.params.encoding.fasta_mode = true;
  lane.params.gzip.streams[0].is_bgzf = true;
  CHECK(spring::recover_grouped_lane_order(reads, {lane},
                                           fs::path(dir) / "scratch", false)
            .empty());
  check_bytes_equal(read_gzip_file_binary(lane_path), expected,
                    "BGZF FASTA lane recovery");
  const std::string compressed = read_file_binary(lane_path);
  REQUIRE(compressed.size() >= 18);
  CHECK(compressed.at(12) == 'B');
  CHECK(compressed.at(13) == 'C');
  CHECK(compressed.ends_with(spring::bgzf_eof_block()));
  CHECK_FALSE(fs::exists(fs::path(dir) / "scratch"));
  {
    std::ofstream out_primary(primary, std::ios::binary);
    std::ofstream out_lane(lane_path, std::ios::binary);
    out_primary << reference;
    out_lane << reverse;
    REQUIRE(static_cast<bool>(out_primary));
    REQUIRE(static_cast<bool>(out_lane));
  }
  CHECK(spring::recover_grouped_lane_order(reads, {lane},
                                           fs::path(dir) / "scratch", true)
            .empty());
  check_bytes_equal(read_file_binary(lane_path), expected,
                    "uncompressed FASTA lane recovery");
  fs::remove_all(dir);
}

TEST_CASE("Grouped recovery rejects ambiguous normalized primary IDs") {
  const std::string dir = "grouped_recovery_duplicate_test_tmp";
  fs::create_directories(dir);
  const std::string primary = dir + "/primary.fastq";
  const std::string lane_path = dir + "/lane.fastq";
  {
    std::ofstream out(primary, std::ios::binary);
    out << "@read/1 1:N:0:X\nA\n+\nI\n"
           "@read/2 2:N:0:X\nC\n+\nI\n";
    REQUIRE(static_cast<bool>(out));
  }
  const std::string original =
      "@read/3 3:N:0:X\nG\n+\nI\n@other/3 3:N:0:X\nT\n+\nI\n";
  {
    std::ofstream out(lane_path, std::ios::binary);
    out << original;
    REQUIRE(static_cast<bool>(out));
  }
  spring::grouped_recovery_lane reads{};
  reads.paths.at(0) = primary;
  spring::grouped_recovery_lane lane{};
  lane.paths.at(0) = lane_path;
  CHECK(spring::recover_grouped_lane_order(reads, {lane},
                                           fs::path(dir) / "scratch", false)
            .find("duplicate read IDs in the primary lane") !=
        std::string::npos);
  CHECK(read_file_binary(lane_path) == original);
  CHECK_FALSE(fs::exists(fs::path(dir) / "scratch"));
  fs::remove_all(dir);
}

TEST_CASE("Grouped recovery verifies paired IDs before realignment") {
  const std::string dir = "grouped_recovery_pairs_test_tmp";
  fs::create_directories(dir);
  const std::array<std::string, 4> paths{
      dir + "/r1.fastq",
      dir + "/r2.fastq",
      dir + "/i1.fastq",
      dir + "/i2.fastq",
  };
  const auto write_record = [](const std::string &path, const std::string &id) {
    std::ofstream out(path, std::ios::binary);
    out << "@" << id << "\nA\n+\nI\n";
    REQUIRE(static_cast<bool>(out));
  };
  write_record(paths.at(0), "read/1");
  write_record(paths.at(1), "different/2");
  write_record(paths.at(2), "read/3");
  write_record(paths.at(3), "read/4");
  spring::grouped_recovery_lane reads{};
  reads.paths = {paths.at(0), paths.at(1)};
  reads.paired = true;
  spring::grouped_recovery_lane lane{};
  lane.paths = {paths.at(2), paths.at(3)};
  lane.paired = true;
  const auto scratch = fs::path(dir) / "scratch";
  CHECK(spring::recover_grouped_lane_order(reads, {lane}, scratch, false)
            .find("read IDs differ between primary mates") !=
        std::string::npos);
  CHECK(read_file_binary(paths.at(2)) == "@read/3\nA\n+\nI\n");
  write_record(paths.at(1), "read/2");
  write_record(paths.at(3), "different/4");
  CHECK(spring::recover_grouped_lane_order(reads, {lane}, scratch, false)
            .find("read IDs differ between paired grouped lanes") !=
        std::string::npos);
  CHECK(read_file_binary(paths.at(2)) == "@read/3\nA\n+\nI\n");
  CHECK(read_file_binary(paths.at(3)) == "@different/4\nA\n+\nI\n");
  CHECK_FALSE(fs::exists(scratch));
  fs::remove_all(dir);
}

TEST_CASE("Grouped recovery preserves records without a final newline") {
  const std::string dir = "grouped_recovery_newline_test_tmp";
  fs::create_directories(dir);
  const std::string primary = dir + "/primary.fastq";
  const std::string lane_path = dir + "/lane.fastq";
  const std::string original = "@second\nC\n+\nI\n@first\nA\n+\nI";
  {
    std::ofstream out_primary(primary, std::ios::binary);
    std::ofstream out_lane(lane_path, std::ios::binary);
    out_primary << "@first\nA\n+\nI\n@second\nC\n+\nI\n";
    out_lane << original;
    REQUIRE(static_cast<bool>(out_primary));
    REQUIRE(static_cast<bool>(out_lane));
  }
  spring::grouped_recovery_lane reads{};
  reads.paths.at(0) = primary;
  spring::grouped_recovery_lane lane{};
  lane.paths.at(0) = lane_path;
  CHECK(spring::recover_grouped_lane_order(reads, {lane},
                                           fs::path(dir) / "scratch", false)
            .find("no terminating newline") != std::string::npos);
  CHECK(read_file_binary(lane_path) == original);
  CHECK_FALSE(fs::exists(fs::path(dir) / "scratch"));
  fs::remove_all(dir);
}

TEST_CASE(
    "Public decompression thread count is independent of archive layout") {
  const std::string test_dir = "decompression_thread_count_test_tmp";
  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/archive.sp";
  const std::string output_one_thread = test_dir + "/output_t1.fastq";
  const std::string output_two_threads = test_dir + "/output_t2.fastq.gz";
  const std::string long_input_fastq = test_dir + "/long_input.fastq";
  const std::string long_archive_path = test_dir + "/long_archive.sp";
  const std::string long_output_three_threads =
      test_dir + "/long_output_t3.fastq";

  fs::remove_all(test_dir);
  fs::create_directories(test_dir);
  constexpr int kLayoutRecords = 1000;
  constexpr int kLayoutReadLength = 150;
  create_custom_fastq(input_fastq, kLayoutRecords, false, false,
                      kLayoutReadLength);
  run_spring(spring_exe() + " -c --R1 " + q(input_fastq) + " -o " +
             q(archive_path) + " -t 4 -q lossless");
  constexpr int kLongReadLength = 700;
  create_custom_fastq(long_input_fastq, 128, false, false, kLongReadLength);
  run_spring(spring_exe() + " -c --R1 " + q(long_input_fastq) + " -o " +
             long_archive_path + " -t 4 -q lossless");

  CHECK_NOTHROW(decompress({archive_path}, {output_one_thread}, 1));
  CHECK_NOTHROW(decompress({archive_path}, {output_two_threads}, 2));
  CHECK_NOTHROW(
      decompress({long_archive_path}, {long_output_three_threads}, 3));
  CHECK_THROWS_WITH(decompress({archive_path}, {output_two_threads}, 0),
                    "Number of decompression threads must be positive.");
  check_bytes_equal(read_file_binary(output_one_thread),
                    read_file_binary(input_fastq), "one-thread decompression");
  check_bytes_equal(read_gzip_file_binary(output_two_threads),
                    read_file_binary(input_fastq), "two-thread decompression");
  check_bytes_equal(read_file_binary(long_output_three_threads),
                    read_file_binary(long_input_fastq),
                    "three-thread long-read decompression");

  fs::remove_all(test_dir);
}

TEST_CASE("Archive extraction rejects absolute paths") {
  const std::string test_dir = "archive_path_escape_test_tmp";
  fs::create_directories(test_dir);

  const std::string archive_path = test_dir + "/malicious.tar";
  const std::string target_dir = test_dir + "/extract";
  const std::string outside_path =
      fs::absolute(fs::path(test_dir) / "outside.txt").generic_string();

  create_tar_with_entry({
      .archive_path = archive_path,
      .entry_path = outside_path,
      .contents = "blocked",
  });

  CHECK_THROWS_AS(extract_tar_archive(archive_path, target_dir),
                  std::runtime_error);
  CHECK_FALSE(fs::exists(outside_path));

  fs::remove_all(test_dir);
}

TEST_CASE("Corrupt long-read archive reports a normal decompression error") {
  const std::string test_dir = "long_read_error_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/long_reads.sp";

  const std::string corrupt_dir = test_dir + "/corrupt_extract";
  const std::string corrupted_archive = test_dir + "/corrupted.sp";
  const std::string output_fastq = test_dir + "/restored.fastq";
  const std::string decompress_log = test_dir + "/decompress.log";

  constexpr int kCorruptLongReadLength = 700;
  create_custom_fastq(input_fastq, 128, false, false, kCorruptLongReadLength);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  fs::create_directories(corrupt_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(corrupt_dir)) == 0);

  const fs::path read_length_block =
      fs::path(corrupt_dir) / "readlength_1.0.bsc";
  REQUIRE(fs::exists(read_length_block));
  const auto block_size = fs::file_size(read_length_block);
  REQUIRE(block_size > 8);
  fs::resize_file(read_length_block, block_size / 2);

  fs::remove(fs::path(corrupt_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(corrupt_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(corrupt_dir) / "_repack_tmp.tar", corrupted_archive);

  const std::string decompress_cmd =
      spring_exe() + " -d -i " + q(corrupted_archive) + " -o " +
      q(output_fastq) + " > " + q(decompress_log) + " 2>&1";
  CHECK(system_status(decompress_cmd) != 0);

  const std::string output = read_file_binary(decompress_log);
  CHECK(output.find("Program terminated unexpectedly") != std::string::npos);

  fs::remove_all(test_dir);
}

TEST_CASE("Preview and SpringReader reject truncated metadata") {
  const std::string test_dir = "truncated_metadata_preview_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/test.sp";
  const std::string corrupt_dir = test_dir + "/extract";
  const std::string corrupted_archive = test_dir + "/corrupted.sp";
  const std::string preview_log = test_dir + "/preview.log";

  constexpr int kTruncatedMetadataRecords = 200;
  create_dummy_fastq(input_fastq, kTruncatedMetadataRecords);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  fs::create_directories(corrupt_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(corrupt_dir)) == 0);

  const fs::path cp_path = fs::path(corrupt_dir) / "cp.bin";
  REQUIRE(fs::exists(cp_path));
  const auto cp_size = fs::file_size(cp_path);
  REQUIRE(cp_size > 16);
  fs::resize_file(cp_path, cp_size / 2);

  fs::remove(fs::path(corrupt_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(corrupt_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(corrupt_dir) / "_repack_tmp.tar", corrupted_archive);

  const std::string preview_cmd = spring_exe() + " -p " + q(corrupted_archive) +
                                  " > " + q(preview_log) + " 2>&1";
  CHECK(system_status(preview_cmd) != 0);
  CHECK_THROWS_AS(SpringReader(corrupted_archive, 1), std::runtime_error);

  fs::remove_all(test_dir);
}

TEST_CASE("Decompression rejects colliding output paths") {
  const std::string test_dir = "decompress_output_collision_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string paired_archive = test_dir + "/paired.sp";
  const std::string single_archive = test_dir + "/single.sp";
  const std::string duplicate_output = test_dir + "/duplicate.fastq";
  const std::string duplicate_log = test_dir + "/duplicate.log";
  const std::string overwrite_log = test_dir + "/overwrite.log";

  constexpr int kCollisionRecords = 180;
  create_dummy_fastq(r1_fastq, kCollisionRecords);
  create_dummy_fastq(r2_fastq, kCollisionRecords);

  run_spring(spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
             " -o " + q(paired_archive) + " -t 1");
  run_spring(spring_exe() + " -c --R1 " + q(r1_fastq) + " -o " +
             q(single_archive) + " -t 1");

  const std::string duplicate_cmd =
      spring_exe() + " -d -i " + q(paired_archive) + " -o " + duplicate_output +
      " " + duplicate_output + " -t 1 > " + duplicate_log + " 2>&1";
  const std::string overwrite_cmd =
      spring_exe() + " -d -i " + q(single_archive) + " -o " +
      q(single_archive) + " -t 1 > " + overwrite_log + " 2>&1";

  CHECK(system_status(duplicate_cmd) != 0);
  CHECK(system_status(overwrite_cmd) != 0);

  fs::remove_all(test_dir);
}

TEST_CASE("Compression rejects archive paths that overwrite inputs") {
  const std::string test_dir = "compression_output_collision_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string collision_log = test_dir + "/collision.log";

  constexpr int kOverwriteRecords = 160;
  create_dummy_fastq(input_fastq, kOverwriteRecords);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(input_fastq) + " -t 1 > " +
                                   collision_log + " 2>&1";
  CHECK(system_status(compress_cmd) != 0);

  const std::string log_output = read_file_binary(collision_log);
  CHECK(log_output.find("must not overwrite an input file") !=
        std::string::npos);

  fs::remove_all(test_dir);
}

} // namespace

// --- from compat_archive_integration_tests.cpp ---

namespace fs = std::filesystem;

namespace {

class CoutCapture {
public:
  explicit CoutCapture(std::ostream &sink)
      : previous_(std::cout.rdbuf(sink.rdbuf())) {}
  ~CoutCapture() noexcept {
    try {
      std::cout.rdbuf(previous_);
    } catch (...) {
      previous_ = nullptr;
    }
  }
  CoutCapture(const CoutCapture &) = delete;
  auto operator=(const CoutCapture &) -> CoutCapture & = delete;
  CoutCapture(CoutCapture &&) = delete;
  auto operator=(CoutCapture &&) -> CoutCapture & = delete;

private:
  std::streambuf *previous_;
};

struct CompatFixture {
  std::string id;
  std::string kind;
  std::string archive;
  std::string expected_version;
  std::string ref_r1;
  std::string ref_r2;
  std::string ref_r3;
  std::string ref_i1;
  std::string ref_i2;
  bool refs_gzipped = false;
  std::vector<std::string> checks;
  std::string expected_assay;
};

auto data_root() -> std::string {
#ifdef INTEGRATION_TEST_ASSET_DIR
  return fs::path(INTEGRATION_TEST_ASSET_DIR).generic_string();
#else
  return (fs::path("..") / ".." / "data").generic_string();
#endif
}

auto asset_path(const std::string &relative) -> std::string {
  return (fs::path(data_root()) / relative).generic_string();
}

auto normalize_newlines(std::string text) -> std::string {
  std::erase(text, '\r');
  return text;
}

auto normalize_record_id(std::string_view text) -> std::string_view {
  if (!text.empty() && (text.front() == '@' || text.front() == '>')) {
    text.remove_prefix(1);
  }
  return text;
}

auto trim(std::string value) -> std::string {
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.front())) != 0) {
    value.erase(value.begin());
  }
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.back())) != 0) {
    value.pop_back();
  }
  return value;
}

auto split(const std::string &value, char delim) -> std::vector<std::string> {
  std::vector<std::string> parts;
  std::string current;
  for (const char ch : value) {
    if (ch == delim) {
      parts.push_back(current);
      current.clear();
      continue;
    }
    current.push_back(ch);
  }
  parts.push_back(current);
  return parts;
}

auto has_check(const CompatFixture &fixture, const char *name) -> bool {
  return std::ranges::find(fixture.checks, name) != fixture.checks.end();
}

auto load_reference_bytes(const std::string &relative_path, const bool gzipped)
    -> const std::string & {
  static std::unordered_map<std::string, std::string> cache;
  std::string cache_key = relative_path;
  cache_key.push_back('\0');
  cache_key.push_back(gzipped ? '1' : '0');
  if (const auto found = cache.find(cache_key); found != cache.end()) {
    return found->second;
  }

  const std::string path = asset_path(relative_path);
  if (!fs::exists(path)) {
    throw std::runtime_error("Missing compatibility reference: " + path);
  }
  std::string bytes =
      gzipped ? read_gzip_file_binary(path) : read_file_binary(path);
  return cache
      .emplace(std::move(cache_key), normalize_newlines(std::move(bytes)))
      .first->second;
}

constexpr unsigned char kGzipId2 = 0x8B;

auto load_restored_bytes(const fs::path &path) -> std::string {
  if (fs::exists(path)) {
    const std::string bytes = read_file_binary(path.generic_string());
    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes.at(0)) == 0x1F &&
        static_cast<unsigned char>(bytes.at(1)) == kGzipId2) {
      // decompress(..., unzip=false) may still emit gzip when the archive
      // recorded gzipped inputs; compare the inflated payload.
      return normalize_newlines(read_gzip_file_binary(path.generic_string()));
    }
    return normalize_newlines(bytes);
  }
  const fs::path gzip_path = path.generic_string() + ".gz";
  REQUIRE_MESSAGE(fs::exists(gzip_path), "Missing restored output "
                                             << path.generic_string() << " or "
                                             << gzip_path.generic_string());
  return normalize_newlines(read_gzip_file_binary(gzip_path.generic_string()));
}

auto load_compat_manifest() -> std::vector<CompatFixture> {
  const fs::path manifest_path =
      fs::path(data_root()) / "compat" / "manifest.tsv";
  INFO("compat manifest=" << manifest_path.generic_string());
  REQUIRE(fs::exists(manifest_path));

  std::ifstream input(manifest_path);
  REQUIRE(input.is_open());

  std::vector<CompatFixture> fixtures;
  std::string line;
  bool saw_header = false;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty() || line.front() == '#') {
      continue;
    }
    if (!saw_header) {
      saw_header = true;
      if (line.starts_with("id\t")) {
        continue;
      }
    }
    const auto cols = split(line, '\t');
    REQUIRE_MESSAGE(cols.size() >= 12, "Bad manifest row: " << line);
    CompatFixture fixture;
    fixture.id = trim(cols.at(0));
    fixture.kind = trim(cols.at(1));
    fixture.archive = trim(cols.at(2));
    fixture.expected_version = trim(cols.at(3));
    fixture.ref_r1 = trim(cols.at(4));
    fixture.ref_r2 = trim(cols.at(5));
    fixture.ref_r3 = trim(cols.at(6));
    fixture.ref_i1 = trim(cols.at(7));
    fixture.ref_i2 = trim(cols.at(8));
    fixture.refs_gzipped = trim(cols.at(9)) == "1";
    for (std::string check : split(cols.at(10), ',')) {
      check = trim(check);
      if (!check.empty()) {
        fixture.checks.push_back(check);
      }
    }
    fixture.expected_assay = trim(cols.at(11));
    fixtures.push_back(std::move(fixture));
  }
  REQUIRE_FALSE(fixtures.empty());
  return fixtures;
}

void check_lane(const CompatFixture &fixture, const fs::path &output,
                const std::string &ref_rel, const char *lane_label) {
  if (ref_rel.empty()) {
    return;
  }
  check_bytes_equal(load_restored_bytes(output),
                    load_reference_bytes(ref_rel, fixture.refs_gzipped),
                    (fixture.id + " " + lane_label).c_str());
}

void check_decompress(const CompatFixture &fixture) {
  const std::string archive_path = asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));

  const fs::path work = fs::path(kCompatDecompressRoot) / fixture.id;
  fs::remove_all(work);
  fs::create_directories(work);

  const bool multi_lane = !fixture.ref_r2.empty() || !fixture.ref_r3.empty() ||
                          !fixture.ref_i1.empty() || !fixture.ref_i2.empty();

  // Quiet + discard stdout so progress bars / integrity.meta warnings stay out
  // of CTest logs. Capture only wraps decompress so assertion messages remain.
  std::ostringstream discarded;
  if (!multi_lane) {
    const fs::path output = work / "restored";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress({archive_path}, {output.generic_string()}, 1,
                               log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, output, fixture.ref_r1, "R1");
  } else if (!fixture.ref_r3.empty() || !fixture.ref_i1.empty() ||
             !fixture.ref_i2.empty()) {
    // Grouped: single -o prefix writes role suffixes (.R1/.R2/.R3/.I1/.I2).
    const fs::path prefix = work / "restored";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress({archive_path}, {prefix.generic_string()}, 1,
                               log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, work / "restored.R1", fixture.ref_r1, "R1");
    check_lane(fixture, work / "restored.R2", fixture.ref_r2, "R2");
    check_lane(fixture, work / "restored.R3", fixture.ref_r3, "R3");
    check_lane(fixture, work / "restored.I1", fixture.ref_i1, "I1");
    check_lane(fixture, work / "restored.I2", fixture.ref_i2, "I2");
  } else {
    const fs::path out_r1 = work / "restored.R1";
    const fs::path out_r2 = work / "restored.R2";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress(
          {archive_path}, {out_r1.generic_string(), out_r2.generic_string()}, 1,
          log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, out_r1, fixture.ref_r1, "R1");
    check_lane(fixture, out_r2, fixture.ref_r2, "R2");
  }

  fs::remove_all(work);
}

void check_preview(const CompatFixture &fixture) {
  const std::string archive_path = asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));

  std::ostringstream preview_output;
  {
    const CoutCapture capture(preview_output);
    CHECK_NOTHROW(preview(archive_path));
  }

  const std::string output = preview_output.str();
  const std::string needle = "Archive Version:   " + fixture.expected_version;
  CHECK_MESSAGE(output.find(needle) != std::string::npos,
                "Preview missing '" << needle << "' for " << fixture.id
                                    << "\n--- preview ---\n"
                                    << output);
  if (fixture.kind == "legacy_spring") {
    CHECK(output.find(
              "Original Inputs:   Unavailable in legacy spring archives") !=
          std::string::npos);
  }
  CHECK(output.find("Assay Type:") == std::string::npos);
}

void check_audit(const CompatFixture &fixture) {
  const std::string archive_path = asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));
  // Discard the audit report from CTest logs; failures surface as a failed
  // status.
  std::ostringstream discarded;
  Logger::set_level(log_level::quiet);
  const ArchiveAuditStatus status =
      report_archive_audit(archive_path, discarded, false);
  CHECK_MESSAGE(status != ArchiveAuditStatus::failed, "Audit failed for "
                                                          << fixture.id << "\n"
                                                          << discarded.str());
}

struct FastqRecordView {
  std::string_view id;
  std::string_view sequence;
  std::string_view quality;
};

auto next_fastq_line(const std::string_view bytes, std::size_t &offset,
                     std::string_view &line) -> bool {
  if (offset >= bytes.size()) {
    return false;
  }
  const std::size_t newline = bytes.find('\n', offset);
  if (newline == std::string_view::npos) {
    line = bytes.substr(offset);
    offset = bytes.size();
  } else {
    line = bytes.substr(offset, newline - offset);
    offset = newline + 1;
  }
  return true;
}

auto next_fastq_record(const std::string_view bytes, std::size_t &offset,
                       FastqRecordView &record) -> bool {
  std::string_view plus;
  return next_fastq_line(bytes, offset, record.id) &&
         next_fastq_line(bytes, offset, record.sequence) &&
         next_fastq_line(bytes, offset, plus) &&
         next_fastq_line(bytes, offset, record.quality);
}

auto fastq_record_matches(const ReadRecord &actual,
                          const FastqRecordView &expected) -> bool {
  return normalize_record_id(actual.id) == normalize_record_id(expected.id) &&
         actual.sequence == expected.sequence &&
         actual.quality == expected.quality;
}

void check_paired_reader(SpringReader &reader, const CompatFixture &fixture) {
  const std::string &r1_reference =
      load_reference_bytes(fixture.ref_r1, fixture.refs_gzipped);
  const std::string &r2_reference =
      load_reference_bytes(fixture.ref_r2, fixture.refs_gzipped);
  std::size_t r1_offset = 0;
  std::size_t r2_offset = 0;
  ReadRecord actual_r1;
  ReadRecord actual_r2;
  FastqRecordView expected_r1;
  FastqRecordView expected_r2;
  std::size_t count = 0;
  std::string first_mismatch;
  while (reader.next(actual_r1, actual_r2)) {
    const bool have_expected =
        next_fastq_record(r1_reference, r1_offset, expected_r1) &&
        next_fastq_record(r2_reference, r2_offset, expected_r2);
    if (!have_expected) {
      if (first_mismatch.empty()) {
        first_mismatch = "reference ended before pair " + std::to_string(count);
      }
      ++count;
      continue;
    }
    const bool r1_matches = fastq_record_matches(actual_r1, expected_r1);
    const bool r2_matches = fastq_record_matches(actual_r2, expected_r2);
    if ((!r1_matches || !r2_matches) && first_mismatch.empty()) {
      first_mismatch = "reader mismatch at pair " + std::to_string(count) +
                       " (R1 match=" + (r1_matches ? "true" : "false") +
                       ", R2 match=" + (r2_matches ? "true" : "false") + ")";
    }
    ++count;
  }
  const bool references_consumed =
      r1_offset == r1_reference.size() && r2_offset == r2_reference.size();
  const bool reader_matches =
      count > 0 && references_consumed && first_mismatch.empty();
  CHECK_MESSAGE(
      reader_matches,
      "SpringReader mismatch for "
          << fixture.id << ": " << (count == 0 ? "no records" : first_mismatch)
          << (references_consumed ? "" : " reference has extra records"));
}

void check_single_reader(SpringReader &reader, const CompatFixture &fixture) {
  ReadRecord record;
  std::size_t record_count = 0;
  std::string invalid_quality_id;
  while (reader.next(record)) {
    const std::string_view normalized_id = normalize_record_id(record.id);
    if (normalized_id.empty() || record.sequence.empty()) {
      continue;
    }
    if (invalid_quality_id.empty() && !record.quality.empty() &&
        record.quality.size() != record.sequence.size()) {
      invalid_quality_id.assign(normalized_id);
    }
    ++record_count;
  }
  CHECK_MESSAGE(record_count > 0,
                "SpringReader produced no records for " << fixture.id);
  CHECK_MESSAGE(invalid_quality_id.empty(),
                "SpringReader returned a quality length mismatch for "
                    << fixture.id << " at " << invalid_quality_id);
}

void check_reader(const CompatFixture &fixture) {
  const std::string archive_path = asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));
  SpringReader reader(archive_path, 1);

  if (!fixture.ref_r2.empty() && fixture.ref_r3.empty() &&
      fixture.ref_i1.empty() && fixture.ref_i2.empty()) {
    check_paired_reader(reader, fixture);
    return;
  }

  check_single_reader(reader, fixture);
}

} // namespace

TEST_CASE("Compat manifest fixtures decompress under current SPRING2") {
  const fs::path work_root = kCompatDecompressRoot;
  fs::remove_all(work_root);
  const ScopedDirectoryCleanup cleanup(work_root);

  const auto fixtures = load_compat_manifest();
  for (const CompatFixture &fixture : fixtures) {
    INFO("fixture id=" << fixture.id << " archive=" << fixture.archive);
    REQUIRE(fs::exists(asset_path(fixture.archive)));

    if (fixture.expected_version == "1.5.0" &&
        !fixture.expected_assay.empty() && fixture.expected_assay != "dna") {
      const auto archive = q(asset_path(fixture.archive));
      const auto output = q((work_root / (fixture.id + ".out")).string());
      CHECK(system_status(spring_exe() + " -d -i " + archive + " -o " + output +
                          " -t 1") != 0);
      CHECK(system_status(spring_exe() + " -p --audit -i " + archive) != 0);
      continue;
    }

    if (has_check(fixture, "decompress")) {
      check_decompress(fixture);
    }
    if (has_check(fixture, "preview")) {
      check_preview(fixture);
    }
    if (has_check(fixture, "audit")) {
      check_audit(fixture);
    }
    if (has_check(fixture, "reader")) {
      check_reader(fixture);
    }
  }
}

TEST_CASE("Grouped audit skips missing record digests but detects mismatches") {
  const std::string dir = "grouped_audit_missing_digests_test_tmp";
  fs::create_directories(dir);
  const std::string archive = dir + "/grouped.sp";
  const std::string modern = asset_path("compat/1.5.0/dna_se_fastq.sp");
  const std::string legacy = asset_path("compat/legacy/se_fasta.spring");

  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_index = true;
  manifest.index_archive_name = "index.sp";
  manifest.r1_name = "r1.fastq";
  manifest.i1_name = "i1.fasta";

  for (const bool corrupt : {false, true}) {
    auto reads = spring::read_all_files_from_tar_memory(modern);
    if (corrupt) {
      corrupt_sequence_digest(reads);
    }
    spring::create_tar_archive_from_sources(
        archive,
        memory_tar_sources({
            {
                "reads.sp",
                spring::create_tar_archive_from_sources_bytes(
                    memory_tar_sources(reads)),
            },
            {"index.sp", read_file_binary(legacy)},
            {"bundle.meta", spring::serialize_bundle_manifest(manifest)},
        }));

    std::ostringstream json;
    const auto status = report_archive_audit(archive, json, true);
    CHECK(status ==
          (corrupt ? ArchiveAuditStatus::failed : ArchiveAuditStatus::skipped));
    CHECK(json.str().find("\"reason\": \"no_stored_digests\"") !=
          std::string::npos);
  }
  fs::remove_all(dir);
}

// --- from grouped_archive_integration_tests.cpp ---

namespace fs = std::filesystem;

namespace {

TEST_CASE(
    "Grouped preview audit detects corruption and preserves archive note") {
  const std::string test_dir = "grouped_preview_audit_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string r3_fastq = test_dir + "/input_R3.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string archive_path = test_dir + "/grouped_note.sp";
  const std::string preview_log = test_dir + "/preview.log";
  const std::string corrupt_dir = test_dir + "/corrupt_extract";
  const std::string nested_read_dir = test_dir + "/nested_read_extract";
  const std::string corrupt_log = test_dir + "/corrupt_audit.log";
  const std::string corrupt_preview_log = test_dir + "/corrupt_preview.log";
  const fs::path corrupted_archive_path =
      fs::absolute(fs::path(test_dir) / "grouped_corrupted.sp");

  constexpr int kGroupedNoteRecords = 500;
  create_dummy_fastq(r1_fastq, kGroupedNoteRecords);
  create_dummy_fastq(r2_fastq, kGroupedNoteRecords);
  create_dummy_fastq(r3_fastq, kGroupedNoteRecords);
  create_dummy_fastq(i1_fastq, kGroupedNoteRecords);

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --R3 " + q(r3_fastq) + " --I1 " + q(i1_fastq) +
      " -n GROUPED_TEST_NOTE -o " + q(archive_path) + " -t 1";
  const std::string preview_cmd = spring_exe() + " -p " + q(archive_path) +
                                  " > " + q(preview_log) + " 2>&1";
  const std::string audit_cmd = spring_exe() + " -p -a " + q(archive_path);

  run_spring(compress_cmd);
  REQUIRE(system_status(preview_cmd) == 0);
  run_spring(audit_cmd);

  {
    std::ifstream preview_in(preview_log, std::ios::binary);
    REQUIRE(preview_in.is_open());
    const std::string preview_output(
        (std::istreambuf_iterator<char>(preview_in)),
        std::istreambuf_iterator<char>());
    CHECK(preview_output.find("Note:              GROUPED_TEST_NOTE") !=
          std::string::npos);
  }

  fs::create_directories(corrupt_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(corrupt_dir)) == 0);

  fs::create_directories(nested_read_dir);
  const std::string read_archive_name = read_manifest_value(
      {.manifest_path = corrupt_dir + "/bundle.meta", .key = "read_archive"});
  REQUIRE(!read_archive_name.empty());
  const fs::path read_archive = fs::path(corrupt_dir) / read_archive_name;
  const std::string corrupted_archive_tar_path =
      corrupted_archive_path.generic_string();
  REQUIRE(fs::exists(read_archive));
  REQUIRE(system_status("tar -xf " + q(read_archive.string()) + " -C " +
                        q(nested_read_dir)) == 0);

  const fs::path cp_path = fs::path(nested_read_dir) / "cp.bin";
  REQUIRE(fs::exists(cp_path));
  const auto cp_size = fs::file_size(cp_path);
  REQUIRE(cp_size > 16);
  fs::resize_file(cp_path, cp_size / 2);

  fs::remove(fs::path(nested_read_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(nested_read_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(nested_read_dir) / "_repack_tmp.tar", read_archive);
  fs::remove(fs::path(corrupt_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(corrupt_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(corrupt_dir) / "_repack_tmp.tar", corrupted_archive_path);

  const std::string corrupt_audit_cmd = spring_exe() + " -p -a " +
                                        q(corrupted_archive_tar_path) + " > " +
                                        q(corrupt_log) + " 2>&1";
  const std::string corrupt_preview_cmd =
      spring_exe() + " -p " + q(corrupted_archive_tar_path) + " > " +
      q(corrupt_preview_log) + " 2>&1";
  CHECK(system_status(corrupt_audit_cmd) != 0);
  CHECK(system_status(corrupt_preview_cmd) != 0);

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped decompression accepts five explicit output files") {
  const std::string test_dir = "grouped_five_output_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string r3_fastq = test_dir + "/input_R3.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string i2_fastq = test_dir + "/input_I2.fastq";
  const std::string archive_path = test_dir + "/grouped_five_out.sp";
  const std::string out_r1 = test_dir + "/out_R1.fastq";
  const std::string out_r2 = test_dir + "/out_R2.fastq";
  const std::string out_r3 = test_dir + "/out_R3.fastq";
  const std::string out_i1 = test_dir + "/out_I1.fastq";
  const std::string out_i2 = test_dir + "/out_I2.fastq";

  constexpr int kFiveOutputRecords = 1000;
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1_fastq,
      .r2_path = r2_fastq,
      .i1_path = i1_fastq,
      .i2_path = i2_fastq,
      .num_records = kFiveOutputRecords,
  });
  create_dummy_fastq(r3_fastq, kFiveOutputRecords);

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --R3 " + q(r3_fastq) + " --I1 " + q(i1_fastq) + " --I2 " + q(i2_fastq) +
      " -o " + q(archive_path) + " -t 1";
  const std::string decompress_cmd =
      spring_exe() + " -d -i " + q(archive_path) + " -o " + out_r1 + " " +
      out_r2 + " " + out_r3 + " " + out_i1 + " " + out_i2 + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);

  for (const auto &[original_path, restored_path] : {
           std::pair{r1_fastq, out_r1},
           std::pair{r2_fastq, out_r2},
           std::pair{r3_fastq, out_r3},
           std::pair{i1_fastq, out_i1},
           std::pair{i2_fastq, out_i2},
       }) {
    check_bytes_equal(read_file_binary(restored_path),
                      read_file_binary(original_path),
                      "grouped lane round-trip");
  }

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped decompression derives unique default output names") {
  const std::string test_dir = "grouped_default_name_test_tmp";
  fs::create_directories(test_dir + "/r1");
  fs::create_directories(test_dir + "/r2");
  fs::create_directories(test_dir + "/r3");
  fs::create_directories(test_dir + "/i1");

  const std::string r1_fastq = test_dir + "/r1/same.fastq";
  const std::string r2_fastq = test_dir + "/r2/same.fastq";
  const std::string r3_fastq = test_dir + "/r3/same.fastq";
  const std::string i1_fastq = test_dir + "/i1/same.fastq";
  const std::string archive_path =
      fs::absolute(fs::path(test_dir) / "grouped.sp").generic_string();

  constexpr int kDefaultNameRecords = 120;
  create_dummy_fastq(r1_fastq, kDefaultNameRecords);
  create_dummy_fastq(r2_fastq, kDefaultNameRecords);
  create_dummy_fastq(r3_fastq, kDefaultNameRecords);
  create_dummy_fastq(i1_fastq, kDefaultNameRecords);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " --R3 " +
                                   q(r3_fastq) + " --I1 " + q(i1_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  {
    const ScopedCurrentPath cwd_guard(test_dir);
    const std::string decompress_cmd =
        spring_exe() + " -d -i " + q(archive_path) + " -t 1";
    run_spring(decompress_cmd);
  }

  check_bytes_equal(read_file_binary(test_dir + "/same.R1.fastq"),
                    read_file_binary(r1_fastq), "R1 default name");
  check_bytes_equal(read_file_binary(test_dir + "/same.R2.fastq"),
                    read_file_binary(r2_fastq), "R2 default name");
  check_bytes_equal(read_file_binary(test_dir + "/same.R3.fastq"),
                    read_file_binary(r3_fastq), "R3 default name");
  check_bytes_equal(read_file_binary(test_dir + "/same.I1.fastq"),
                    read_file_binary(i1_fastq), "I1 default name");

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped aliased R3 output honors requested target format") {
  const std::string test_dir = "grouped_alias_format_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/grouped_alias.sp";
  const std::string out_r1 = test_dir + "/out_R1.fastq";
  const std::string out_r2 = test_dir + "/out_R2.fastq";
  const std::string out_r3 = test_dir + "/out_R3.fastq.gz";

  constexpr int kAliasFormatRecords = 250;
  create_dummy_fastq(r1_fastq, kAliasFormatRecords);
  create_dummy_fastq(r2_fastq, kAliasFormatRecords);

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --R3 " + q(r1_fastq) + " -o " + q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " + out_r1 + " " +
                                     out_r2 + " " + out_r3 + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);

  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  bool is_gzipped = false;
  bool is_bgzf = false;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;
  extract_gzip_detailed_info(out_r3, is_gzipped, flg, mtime, xfl, os, name,
                             is_bgzf, bgzf_block_size, uncompressed_size,
                             compressed_size, member_count);
  CHECK(is_gzipped);
  check_bytes_equal(read_gzip_file_binary(out_r3), read_file_binary(r1_fastq),
                    "R3 alias gzip content");

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped decompression rejects invalid read3 alias metadata") {
  const std::string test_dir = "grouped_invalid_alias_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/grouped_alias.sp";
  const std::string extract_dir = test_dir + "/extract";
  const std::string corrupted_archive = test_dir + "/grouped_alias_corrupt.sp";
  const std::string corrupt_log = test_dir + "/corrupt.log";

  constexpr int kInvalidAliasRecords = 200;
  create_dummy_fastq(r1_fastq, kInvalidAliasRecords);
  create_dummy_fastq(r2_fastq, kInvalidAliasRecords);

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --R3 " + q(r1_fastq) + " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  fs::create_directories(extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(extract_dir)) == 0);
  replace_exact_in_file({
      .path = extract_dir + "/bundle.meta",
      .from = "read3_alias_source=R1",
      .to = "read3_alias_source=BAD",
  });
  fs::remove(fs::path(extract_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(extract_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(extract_dir) / "_repack_tmp.tar", corrupted_archive);

  const std::string decompress_cmd =
      spring_exe() + " -d -i " + q(corrupted_archive) + " -o " + test_dir +
      "/out_R1.fastq " + test_dir + "/out_R2.fastq " + test_dir +
      "/out_R3.fastq -t 1 > " + q(corrupt_log) + " 2>&1";
  CHECK(system_status(decompress_cmd) != 0);

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped audit rejects flipped aliased R3 mate label") {
  const std::string test_dir = "grouped_flipped_alias_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/grouped_alias.sp";
  const std::string extract_dir = test_dir + "/extract";
  const std::string flipped_archive = test_dir + "/grouped_alias_flipped.sp";
  const std::string audit_log = test_dir + "/audit.log";
  const std::string decompress_log = test_dir + "/decompress.log";

  // Distinct mates so flipping the alias label changes the bound digests.
  constexpr int kFlippedAliasRecords = 200;
  create_custom_paired_fastqs({
      .r1_path = r1_fastq,
      .r2_path = r2_fastq,
      .num_records = kFlippedAliasRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = false,
      .r1_use_crlf = false,
      .r2_use_crlf = false,
  });

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --R3 " + q(r1_fastq) + " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  // Confirm a clean aliased archive audits successfully.
  run_spring(spring_exe() + " -p -a -i " + q(archive_path));

  fs::create_directories(extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(extract_dir)) == 0);
  // Flip R1 -> R2 while leaving stored mate digests bound to R1. Drop
  // integrity.meta so the container hash does not fail first.
  replace_exact_in_file({
      .path = extract_dir + "/bundle.meta",
      .from = "read3_alias_source=R1",
      .to = "read3_alias_source=R2",
  });
  fs::remove(fs::path(extract_dir) / "integrity.meta");
  fs::remove(fs::path(extract_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(extract_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(extract_dir) / "_repack_tmp.tar", flipped_archive);

  const std::string audit_cmd = spring_exe() + " -p -a -i " +
                                q(flipped_archive) + " > " + q(audit_log) +
                                " 2>&1";
  CHECK(system_status(audit_cmd) != 0);

  const std::string decompress_cmd =
      spring_exe() + " -d -i " + q(flipped_archive) + " -o " + test_dir +
      "/out_R1.fastq " + test_dir + "/out_R2.fastq " + test_dir +
      "/out_R3.fastq -t 1 > " + q(decompress_log) + " 2>&1";
  CHECK(system_status(decompress_cmd) != 0);

  {
    std::ifstream in(audit_log, std::ios::binary);
    REQUIRE(in.is_open());
    const std::string output((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
    CHECK(output.find("does not match stored mate digests") !=
          std::string::npos);
  }

  fs::remove_all(test_dir);
}

TEST_CASE(
    "Grouped preview and SpringReader reject inconsistent index metadata") {
  const std::string test_dir = "grouped_invalid_index_manifest_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string archive_path = test_dir + "/grouped_index.sp";
  const std::string extract_dir = test_dir + "/extract";
  const std::string corrupted_archive = test_dir + "/grouped_index_corrupt.sp";
  const std::string preview_log = test_dir + "/preview.log";

  constexpr int kIndexManifestRecords = 200;
  create_dummy_fastq(r1_fastq, kIndexManifestRecords);
  create_dummy_fastq(r2_fastq, kIndexManifestRecords);
  create_dummy_fastq(i1_fastq, kIndexManifestRecords);

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --I1 " + q(i1_fastq) + " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  fs::create_directories(extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(extract_dir)) == 0);
  replace_exact_in_file({
      .path = extract_dir + "/bundle.meta",
      .from = "has_index=1",
      .to = "has_index=0",
  });
  replace_exact_in_file({
      .path = extract_dir + "/bundle.meta",
      .from = "has_i2=0",
      .to = "has_i2=1",
  });
  fs::remove(fs::path(extract_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(extract_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(extract_dir) / "_repack_tmp.tar", corrupted_archive);

  const std::string preview_cmd = spring_exe() + " -p " + q(corrupted_archive) +
                                  " > " + q(preview_log) + " 2>&1";
  CHECK(system_status(preview_cmd) != 0);
  CHECK_THROWS_AS(SpringReader(corrupted_archive, 1), std::runtime_error);

  fs::remove_all(test_dir);
}

} // namespace
