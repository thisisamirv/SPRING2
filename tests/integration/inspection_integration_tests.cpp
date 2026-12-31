#include "archive/archive_index.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "archive/inspection/assay_atac.h"
#include "archive/inspection/assay_detector.h"
#include "archive/inspection/sra_metadata.h"
#include "archive/tar_utils.h"
#include "archive_fixtures.h"
#include "command_line.h"
#include "common/bounded_access.h"
#include "common/params.h"
#include "common/version.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "filesystem_helpers.h"
#include "test_file_io.h"
#include "test_paths.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using spring::SpringReader;
using test_support::check_bytes_equal;
using test_support::create_atac_like_fastq;
using test_support::create_custom_fastq;
using test_support::create_dummy_fastq;
using test_support::memory_tar_sources;
using test_support::read_file_binary;
using test_support::run_spring;
using test_support::ScopedDirectoryCleanup;
using test_support::spring_binary;
using test_support::system_status;
using test_support::tar_create;

namespace {

TEST_CASE("Direct commands preserve arguments and capture paths") {
  const fs::path dir = "direct process & paths tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto input = (dir / "input & reads.fastq").string();
  const auto archive = (dir / "archive & reads.sp").string();
  const auto output = (dir / "output & reads.fastq").string();
  const auto log = dir / "preview & output.txt";
  const std::string note = "literal $(not-a-command) & quoted value";
  create_dummy_fastq(input, 4);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      input,
      "-o",
      archive,
      "-n",
      note,
      "-t",
      "1",
  });
  REQUIRE(system_status({spring_binary(), "--preview", archive}, log, false) ==
          0);
  CHECK(read_file_binary(log.string()).find(note) != std::string::npos);
  run_spring({spring_binary(), "-d", "-i", archive, "-o", output, "-t", "1"});
  check_bytes_equal(read_file_binary(output), read_file_binary(input),
                    "direct argument round-trip");
}

TEST_CASE(
    "Direct commands capture or inherit stderr and report launch errors") {
  const fs::path dir = "direct process capture tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto stdout_log = dir / "stdout.txt";
  const auto combined_log = dir / "combined.txt";
  const std::vector<std::string> command{
      spring_binary(),
      "--preview",
      "--json",
      "-i",
      (dir / "missing archive.sp").string(),
  };

  CHECK(system_status(command, stdout_log, false) != 0);
  CHECK(system_status(command, combined_log) != 0);
  const auto stdout_output = read_file_binary(stdout_log.string());
  const auto combined_output = read_file_binary(combined_log.string());
  CHECK(stdout_output.find("\"status\": \"error\"") != std::string::npos);
  CHECK(combined_output.size() > stdout_output.size());
  CHECK_THROWS_AS(system_status({(dir / "missing executable").string()}),
                  std::runtime_error);
}

TEST_CASE("Direct tar creation preserves filenames with shell metacharacters") {
  const fs::path dir = "direct tar & paths tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto source = dir / "source & files";
  const auto extracted = dir / "extract & files";
  const auto archive = dir / "archive & files.tar";
  REQUIRE(fs::create_directory(source));
  {
    std::ofstream output(source / "file & value.txt", std::ios::binary);
    output << "test data";
    REQUIRE(output.good());
  }
  REQUIRE(tar_create({.directory = source, .archive = archive}) == 0);
  REQUIRE(fs::create_directory(extracted));
  REQUIRE(system_status(
              {"tar", "-xf", archive.string(), "-C", extracted.string()}) == 0);
  CHECK(read_file_binary((extracted / "file & value.txt").string()) ==
        "test data");
}

TEST_CASE("Preview includes requested SRA metadata in text and JSON") {
  constexpr std::size_t kExperimentTitleField = 5;
  const auto archive = test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  spring::sra_metadata metadata(2);
  metadata.at(0).at(0) = "SRR390728";
  metadata.at(0).at(kExperimentTitleField) = "A \"quoted\" title";
  metadata.at(1).at(0) = "SRR123";
  std::ostringstream json;
  spring::preview_json(archive, json, nullptr, &metadata);
  CHECK(json.str().find("\"sra_metadata\": [") != std::string::npos);
  CHECK(json.str().find("\"run_accession\": \"SRR390728\"") !=
        std::string::npos);
  CHECK(json.str().find("\"run_accession\": \"SRR123\"") != std::string::npos);
  CHECK(json.str().find("A \\\"quoted\\\" title") != std::string::npos);

  const std::ostringstream output;
  auto *original = std::cout.rdbuf(output.rdbuf());
  try {
    spring::preview(archive, nullptr, &metadata);
  } catch (...) {
    std::cout.rdbuf(original);
    throw;
  }
  std::cout.rdbuf(original);
  CHECK(output.str().find("--------------------------------\nRun Accession:  "
                          "      SRR390728\n") != std::string::npos);
  CHECK(output.str().find("Experiment Title:     A \"quoted\" title\n") !=
        std::string::npos);
  CHECK(output.str().find("Species:\n") != std::string::npos);

  std::ostringstream ordinary;
  spring::preview_json(archive, ordinary);
  CHECK(ordinary.str().find("\"sra_metadata\"") == std::string::npos);
}

TEST_CASE("Metadata fetching requires preview and a recorded accession") {
  const fs::path dir = "preview_fetch_metadata_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string log = (dir / "error.txt").string();
  const auto archive = test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  for (const std::string flag : {"--fetch-metadata", "-fm"}) {
    CHECK(system_status({spring_binary(), "--preview", flag, archive}, log) !=
          0);
    CHECK(read_file_binary(log).find("requires an SRA number") !=
          std::string::npos);
    CHECK(system_status({spring_binary(), "--decompress", flag, "-i", archive},
                        log) != 0);
    CHECK(read_file_binary(log).find("requires preview mode") !=
          std::string::npos);
    CHECK(
        system_status({spring_binary(), "--preview", "--audit", flag, archive},
                      log) != 0);
    CHECK(read_file_binary(log).find("without --audit") != std::string::npos);
  }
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
        "TTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTT",
    };
    constexpr int kRecordCount = 300;
    for (int i = 0; i < kRecordCount; ++i) {
      const auto &sequence =
          sequences.at(static_cast<size_t>(i) % sequences.size());
      file << "@read" << i << '\n'
           << sequence << "\n+\n"
           << std::string(sequence.size(), 'I') << '\n';
    }
    REQUIRE(file.good());
  }
  for (const std::string route : {"memory", "disk"}) {
    run_spring({
        spring_binary(),
        "-c",
        "--R1",
        input,
        "-o",
        archive,
        "-t",
        "1",
        "--compression-route",
        route,
    });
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
    run_spring(
        {spring_binary(), "-d", "-uz", "-i", archive, "-o", output, "-t", "1"});
    check_bytes_equal(read_file_binary(output), read_file_binary(input),
                      "generic assay-like input round-trip");
  }
}

TEST_CASE("Assay inspection uses recorded metadata without decoding") {
  const fs::path dir = "recorded_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto original = spring::read_all_files_from_tar_memory(
      test_support::mint_asset_path("1.4.0/bisulfite_pe_fastq.sp"));
  const std::string archive = (dir / "metadata-only.sp").string();
  spring::create_tar_archive_from_sources(
      archive, memory_tar_sources({{"cp.bin", original.at("cp.bin")}}));
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "bisulfite");
  CHECK(result.recorded);
}

TEST_CASE(
    "Preview reports archive format for historical and grouped archives") {
  const fs::path dir = "preview_archive_format_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string log = (dir / "preview.txt").string();
  const auto check_format = [&](const std::string &archive,
                                const std::string &format) {
    REQUIRE(system_status({spring_binary(), "--preview", archive}, log,
                          false) == 0);
    std::string output = read_file_binary(log);
    std::erase(output, '\r');
    CHECK(output.find("Archive Format:    " + format + "\n") !=
          std::string::npos);
  };
  const auto v1 = test_support::mint_asset_path("1.0.0/dna_se_fastq.sp");
  check_format(v1, "1");
  check_format(test_support::mint_asset_path("1.4.0/dna_se_fastq.sp"), "2");
  check_format(test_support::mint_asset_path("1.4.0/sc_atac.sp"), "2");
  check_format(test_support::mint_asset_path("legacy/se_fastq.spring"),
               "legacy");

  const auto members = spring::read_all_files_from_tar_memory(v1);
  const std::string &versioned_params = members.at("cp.bin");
  constexpr std::size_t kMetadataHeaderBytes = 2 * sizeof(std::uint32_t);
  REQUIRE(versioned_params.size() > kMetadataHeaderBytes);
  const std::string headerless = (dir / "headerless.sp").string();
  spring::create_tar_archive_from_sources(
      headerless,
      memory_tar_sources(
          {{"cp.bin", versioned_params.substr(kMetadataHeaderBytes)}}));
  check_format(headerless, "0");
}

TEST_CASE("Assay preview detects a sample and can run a full audit") {
  constexpr int kLaneRecords = 300;
  const fs::path dir = "detected_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  const std::string log = (dir / "audit.json").string();
  const auto inspect = [&](const std::vector<std::string> &options,
                           const std::string &path) {
    std::vector<std::string> command{spring_binary(), "--preview"};
    command.insert(command.end(), options.begin(), options.end());
    command.insert(command.end(), {path, "-t", "1"});
    REQUIRE(system_status(command, log, false) == 0);
    return read_file_binary(log);
  };
  create_atac_like_fastq(input, kLaneRecords);
  run_spring({spring_binary(), "-c", "--R1", input, "-o", archive, "-t", "1"});
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "atac");
  CHECK_FALSE(result.recorded);
  CHECK_FALSE(result.confidence.empty());
  CHECK(inspect({}, archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect({"--json"}, archive).find("\"assay\"") == std::string::npos);
  CHECK(
      inspect({"--assay"}, archive).find("Assay Type:        atac (detected") !=
      std::string::npos);
  CHECK(inspect({"--assay", "--json"}, archive)
            .find("\"source\": \"detected\"") != std::string::npos);
  CHECK(inspect({"--audit", "--json"}, archive).find("\"assay\"") ==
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
  modern_members.erase(std::string(spring::kArchiveIndexName));
  const std::string modern_archive = (dir / "modern-metadata.sp").string();
  spring::create_tar_archive_from_sources(modern_archive,
                                          memory_tar_sources(modern_members));
  const auto modern = spring::inspect_archive_assay(modern_archive, 1);
  CHECK(modern.type == "atac");
  CHECK_FALSE(modern.recorded);
  REQUIRE(system_status({spring_binary(), "--preview", "--audit", "--assay",
                         "--json", archive, "-t", "1"},
                        log, false) == 0);
  const std::string output = read_file_binary(log);
  CHECK(output.find("\"command\": \"audit\"") != std::string::npos);
  CHECK(output.find("\"status\": \"verified\"") != std::string::npos);
  CHECK(output.find("\"type\": \"atac\"") != std::string::npos);
  CHECK(output.find("\"source\": \"detected\"") != std::string::npos);

  const std::string read2 = (dir / "read2.fastq").string();
  const std::string read3 = (dir / "read3.fastq").string();
  const std::string index = (dir / "index.fastq").string();
  create_atac_like_fastq(read2, kLaneRecords);
  create_atac_like_fastq(read3, kLaneRecords);
  create_dummy_fastq(index, kLaneRecords);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      input,
      "--R2",
      read2,
      "--R3",
      read3,
      "--I1",
      index,
      "-o",
      archive,
      "-t",
      "1",
  });
  const auto grouped = spring::inspect_archive_assay(archive, 1);
  CHECK(grouped.type == "sc-atac");
  CHECK_FALSE(grouped.recorded);
  CHECK(inspect({}, archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect({"--json"}, archive).find("\"assay\"") == std::string::npos);
  CHECK(inspect({"--assay"}, archive)
            .find("Assay Type:        sc-atac (detected") != std::string::npos);

  for (const std::string fixture : {"bisulfite_pe_fastq.sp", "sc_atac.sp"}) {
    const auto historical = test_support::mint_asset_path("1.4.0/" + fixture);
    const std::string expected =
        fixture == "sc_atac.sp" ? "sc-atac" : "bisulfite";
    CHECK(inspect({}, historical).find("Assay Type:") == std::string::npos);
    CHECK(inspect({"--json"}, historical).find("\"assay\"") ==
          std::string::npos);
    CHECK(inspect({"--assay"}, historical)
              .find("Assay Type:        " + expected + " (recorded") !=
          std::string::npos);
    const std::string json = inspect({"--assay", "--json"}, historical);
    CHECK(json.find("\"type\": \"" + expected + "\"") != std::string::npos);
    CHECK(json.find("\"source\": \"recorded\"") != std::string::npos);
  }
}

TEST_CASE("Benchmark assay detection fixtures") {
  struct Fixture {
    const char *name = "";
    const char *expected_base_assay = "";
    const char *r1 = "";
    const char *r2 = "";
    const char *r3 = "";
    const char *i1 = "";
    const char *i2 = "";
  };
  constexpr std::array fixtures{
      Fixture{
          .name = "unclassified genomic-like reads",
          .expected_base_assay = "unknown",
          .r1 = "fixture_5.fastq.gz",
      },
      Fixture{
          .name = "bisulfite",
          .expected_base_assay = "bisulfite",
          .r1 = "fixture_10_R1.fastq.gz",
          .r2 = "fixture_10_R2.fastq.gz",
      },
      Fixture{
          .name = "sc-atac",
          .expected_base_assay = "atac",
          .r1 = "fixture_11_R1.fastq.gz",
          .r2 = "fixture_11_R2.fastq.gz",
          .r3 = "fixture_11_R3.fastq.gz",
          .i1 = "fixture_11_I1.fastq.gz",
      },
      Fixture{
          .name = "sc-rna",
          .expected_base_assay = "rna",
          .r1 = "fixture_12_R1.fastq.gz",
          .r2 = "fixture_12_R2.fastq.gz",
          .i1 = "fixture_12_I1.fastq.gz",
          .i2 = "fixture_12_I2.fastq.gz",
      },
      Fixture{
          .name = "sc-bisulfite",
          .expected_base_assay = "bisulfite",
          .r1 = "fixture_13_R1.fastq.gz",
          .r2 = "fixture_13_R2.fastq.gz",
      },
      Fixture{
          .name = "mixed-bisulfite",
          .expected_base_assay = "bisulfite",
          .r1 = "fixture_14_R1.fastq.gz",
          .r2 = "fixture_14_R2.fastq.gz",
      },
      Fixture{
          .name = "rrbs",
          .expected_base_assay = "bisulfite",
          .r1 = "fixture_15.fastq.gz",
      },
      Fixture{
          .name = "rna",
          .expected_base_assay = "rna",
          .r1 = "fixture_16.fastq.gz",
      },
      Fixture{
          .name = "sn-rna (insufficient current evidence)",
          .expected_base_assay = "unknown",
          .r1 = "fixture_17_R1.fastq.gz",
          .r2 = "fixture_17_R2.fastq.gz",
      },
      Fixture{
          .name = "atac",
          .expected_base_assay = "atac",
          .r1 = "fixture_18_R1.fastq.gz",
          .r2 = "fixture_18_R2.fastq.gz",
      },
  };

  spring::AssayDetector detector;
  for (const auto &fixture : fixtures) {
    const auto result =
        detector.detect(test_support::sample_asset_path(fixture.r1),
                        std::string_view(fixture.r2).empty()
                            ? ""
                            : test_support::sample_asset_path(fixture.r2),
                        std::string_view(fixture.r3).empty()
                            ? ""
                            : test_support::sample_asset_path(fixture.r3),
                        std::string_view(fixture.i1).empty()
                            ? ""
                            : test_support::sample_asset_path(fixture.i1),
                        std::string_view(fixture.i2).empty()
                            ? ""
                            : test_support::sample_asset_path(fixture.i2));
    const auto base_assay =
        result.assay.starts_with("sc-") ? result.assay.substr(3) : result.assay;
    CHECK_MESSAGE(base_assay == fixture.expected_base_assay,
                  std::string(fixture.name)
                      << " expected " << fixture.expected_base_assay
                      << " but was classified as " << result.assay << " ("
                      << result.confidence << ')');
  }
}

TEST_CASE("Assay classification abstains on weak or conflicting evidence") {
  constexpr double kWeakScore = 39.0;
  constexpr double kStrongScore = 70.0;
  constexpr double kConflictingScore = 60.0;
  constexpr double kSecondaryScore = 40.0;
  constexpr double kPromoterOnlyScore = 15.0;
  constexpr int kKmerCount = 1000;
  constexpr int kHitCount = 100;
  constexpr int kReadLength = 80;
  CHECK(spring::pick_specialty_assay(kWeakScore, 0.0, 0.0) == nullptr);
  CHECK(spring::pick_specialty_assay(kStrongScore, kStrongScore, 0.0) ==
        nullptr);
  CHECK(spring::pick_specialty_assay(kStrongScore, kConflictingScore, 0.0) ==
        nullptr);
  CHECK(std::string(spring::pick_specialty_assay(kStrongScore, kSecondaryScore,
                                                 0.0)) == "bisulfite");

  spring::AssayDetectionStats stats;
  stats.total_sampled_kmers = kKmerCount;
  stats.atac_hits = kHitCount;
  stats.r1_lengths.assign(kHitCount, kReadLength);
  const auto promoter_only = spring::score_atac_assay(stats, true);
  CHECK(promoter_only.score == kPromoterOnlyScore);
  CHECK(spring::pick_specialty_assay(0.0, promoter_only.score, 0.0) == nullptr);
  CHECK(promoter_only.evidence ==
        std::vector<std::string>{"promoter k-mer hits (supporting only)"});
}

TEST_CASE("No assay markers report unknown instead of genomic DNA") {
  constexpr int kRecordCount = 256;
  constexpr int kReadLength = 80;
  const fs::path dir = "assay_unknown_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  create_custom_fastq(input, kRecordCount, false, false, kReadLength);

  spring::AssayDetector detector;
  const auto result = detector.detect(input, "", "", "", "");
  CHECK(result.assay == "unknown");
  CHECK(result.confidence.find("insufficient discriminating evidence") !=
        std::string::npos);
}

TEST_CASE("First-block reader stops after one encoded block") {
  const fs::path dir = "first_block_reader_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  for (const auto &[read_length, records, expected] : std::array{
           std::array{
               36,
               spring::NUM_READS_PER_BLOCK + 1,
               spring::NUM_READS_PER_BLOCK,
           },
           std::array{
               600,
               spring::NUM_READS_PER_BLOCK_LONG + 1,
               spring::NUM_READS_PER_BLOCK_LONG,
           },
       }) {
    create_custom_fastq(input, records, false, false, read_length);
    run_spring(
        {spring_binary(), "-c", "--R1", input, "-o", archive, "-t", "2"});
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

    SpringReader full(archive, spring::SpringReaderLane::Reads, 1);
    spring::ReadRecord expected_first;
    spring::ReadRecord expected_last;
    std::vector<spring::ReadRecord> boundary;
    int total = 0;
    while (full.next(record)) {
      if (total == 0) {
        expected_first = record;
      }
      if (total >= expected - 1) {
        boundary.push_back(record);
      }
      expected_last = record;
      ++total;
    }
    REQUIRE(total == records);
    REQUIRE(boundary.size() == 2);
    {
      SpringReader range(archive, spring::SpringReaderLane::Reads, 1,
                         spring::SpringReaderRange{
                             .start = static_cast<uint64_t>(expected - 1),
                             .end = static_cast<uint64_t>(records),
                         });
      for (const auto &expected_record : boundary) {
        REQUIRE(range.next(record));
        CHECK(record.id == expected_record.id);
        CHECK(record.sequence == expected_record.sequence);
        CHECK(record.quality == expected_record.quality);
      }
      CHECK_FALSE(range.next(record));
    }
    {
      SpringReader empty_range(archive, spring::SpringReaderLane::Reads, 1,
                               spring::SpringReaderRange{
                                   .start = static_cast<uint64_t>(records),
                                   .end = static_cast<uint64_t>(records),
                               });
      CHECK_FALSE(empty_range.next(record));
    }
    CHECK_THROWS_AS(
        SpringReader(
            archive, spring::SpringReaderLane::Reads, 1,
            spring::SpringReaderRange{
                .start = 0, .end = static_cast<uint64_t>(records) + 1}),
        std::invalid_argument);

    spring::tar::Reader tar{spring::tar::FromFile{archive}};
    auto selected =
        spring::read_indexed_archive_selection(tar, [](std::string_view name) {
          return name.starts_with("read_seq.bin") ||
                 (!name.ends_with(".0") && !name.ends_with(".0.bsc"));
        });
    REQUIRE(selected.selected_integrity_verified);
    spring::decompression_archive_artifact artifact{
        .files = std::move(selected.members),
        .scratch_dir = {},
    };
    spring::compression_params cp{};
    spring::read_archive_compression_params(artifact, cp);
    const auto plan = spring::build_archive_decompression_plan(cp);
    class CollectSink final : public spring::DecompressionSink {
    public:
      void consume_step(std::string *ids, int stream, std::string *reads,
                        uint32_t batch_count,
                        const std::string *qualities) override {
        REQUIRE(stream == 0);
        const std::span<const std::string> id_values(ids, batch_count);
        const std::span<const std::string> read_values(reads, batch_count);
        const std::span<const std::string> quality_values(
            qualities, qualities != nullptr ? batch_count : 0);
        for (uint32_t i = 0; i < batch_count; ++i) {
          spring::ReadRecord decoded{
              .id = spring::at(id_values, i),
              .sequence = spring::at(read_values, i),
              .quality =
                  quality_values.empty() ? "" : spring::at(quality_values, i),
          };
          if (record_count == 0) {
            first = decoded;
          }
          last = std::move(decoded);
          ++record_count;
        }
      }
      uint64_t record_count = 0;
      spring::ReadRecord first;
      spring::ReadRecord last;
    } sink;
    spring::execute_archive_decompression_plan(
        artifact, sink, cp, plan, 1, false,
        spring::decompression_block_range{.first = 1, .end = 2});
    REQUIRE(sink.record_count == 1);
    CHECK(sink.last.id == expected_last.id);
    CHECK(sink.last.sequence == expected_last.sequence);
    CHECK(sink.last.quality == expected_last.quality);

    CollectSink empty;
    spring::execute_archive_decompression_plan(
        artifact, empty, cp, plan, 1, false,
        spring::decompression_block_range{.first = 2, .end = 2});
    CHECK(empty.record_count == 0);
    CHECK_THROWS_AS(
        spring::execute_archive_decompression_plan(
            artifact, empty, cp, plan, 1, false,
            spring::decompression_block_range{.first = 2, .end = 3}),
        std::invalid_argument);
    CHECK_THROWS_AS(
        spring::execute_archive_decompression_plan(
            artifact, empty, cp, plan, 1, false,
            spring::decompression_block_range{.first = 1, .end = 0}),
        std::invalid_argument);

    artifact.files = spring::read_all_files_from_tar_memory(archive);
    CollectSink both;
    spring::execute_archive_decompression_plan(
        artifact, both, cp, plan, 1, false,
        spring::decompression_block_range{.first = 0, .end = 2});
    CHECK(both.record_count == static_cast<uint64_t>(records));
    CHECK(both.first.id == expected_first.id);
    CHECK(both.first.sequence == expected_first.sequence);
    CHECK(both.last.id == expected_last.id);
    CHECK(both.last.sequence == expected_last.sequence);
    CHECK(both.last.quality == expected_last.quality);
  }
}

TEST_CASE("Block-range decoding preserves paired long reads") {
  constexpr int kReadLength = 600;
  const fs::path dir = "paired_block_decode_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string r1 = (dir / "r1.fastq").string();
  const std::string r2 = (dir / "r2.fastq").string();
  const std::string archive = (dir / "paired.sp").string();
  {
    std::ofstream first(r1, std::ios::binary);
    std::ofstream second(r2, std::ios::binary);
    REQUIRE(first.is_open());
    REQUIRE(second.is_open());
    for (int i = 0; i <= spring::NUM_READS_PER_BLOCK_LONG; ++i) {
      const auto id = "@pair_" + std::to_string(i);
      test_support::write_fastq_record(
          first, id + "/1", std::string(kReadLength, 'A'),
          std::string(kReadLength, 'I'), false, false);
      test_support::write_fastq_record(
          second, id + "/2", std::string(kReadLength, 'C'),
          std::string(kReadLength, 'J'), false, false);
    }
    REQUIRE(first.good());
    REQUIRE(second.good());
  }
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "--R2",
      r2,
      "-o",
      archive,
      "-t",
      "2",
  });
  SpringReader full(archive, spring::SpringReaderLane::Reads, 1);
  spring::ReadRecord first;
  spring::ReadRecord second;
  spring::ReadRecord expected_first;
  spring::ReadRecord expected_second;
  std::vector<std::array<spring::ReadRecord, 2>> boundary;
  int index = 0;
  while (full.next(first, second)) {
    if (index >= spring::NUM_READS_PER_BLOCK_LONG - 1) {
      boundary.push_back({first, second});
    }
    expected_first = std::move(first);
    expected_second = std::move(second);
    ++index;
  }
  REQUIRE(boundary.size() == 2);
  {
    SpringReader range(archive, spring::SpringReaderLane::Reads, 1,
                       spring::SpringReaderRange{
                           .start = spring::NUM_READS_PER_BLOCK_LONG - 1,
                           .end = spring::NUM_READS_PER_BLOCK_LONG + 1,
                       });
    for (const auto &expected : boundary) {
      REQUIRE(range.next(first, second));
      CHECK(first.id == expected.at(0).id);
      CHECK(first.sequence == expected.at(0).sequence);
      CHECK(first.quality == expected.at(0).quality);
      CHECK(second.id == expected.at(1).id);
      CHECK(second.sequence == expected.at(1).sequence);
      CHECK(second.quality == expected.at(1).quality);
    }
    CHECK_FALSE(range.next(first, second));
  }
  spring::tar::Reader tar{spring::tar::FromFile{archive}};
  auto selected =
      spring::read_indexed_archive_selection(tar, [](std::string_view name) {
        return !name.ends_with(".0") && !name.ends_with(".0.bsc");
      });
  const spring::decompression_archive_artifact artifact{
      .files = std::move(selected.members),
      .scratch_dir = {},
  };
  spring::compression_params cp{};
  spring::read_archive_compression_params(artifact, cp);
  const auto plan = spring::build_archive_decompression_plan(cp);
  class PairSink final : public spring::DecompressionSink {
  public:
    void consume_step(std::string *ids, int stream, std::string *reads,
                      uint32_t count, const std::string *qualities) override {
      REQUIRE(count == 1);
      REQUIRE(qualities != nullptr);
      records.at(static_cast<size_t>(stream)) = {
          .id = *ids,
          .sequence = *reads,
          .quality = *qualities,
      };
      ++calls;
    }
    std::array<spring::ReadRecord, 2> records;
    int calls = 0;
  } sink;
  spring::execute_archive_decompression_plan(
      artifact, sink, cp, plan, 1, false,
      spring::decompression_block_range{.first = 1, .end = 2});
  REQUIRE(sink.calls == 2);
  CHECK(sink.records.at(0).id == expected_first.id);
  CHECK(sink.records.at(0).sequence == expected_first.sequence);
  CHECK(sink.records.at(0).quality == expected_first.quality);
  CHECK(sink.records.at(1).id == expected_second.id);
  CHECK(sink.records.at(1).sequence == expected_second.sequence);
  CHECK(sink.records.at(1).quality == expected_second.quality);
}

TEST_CASE(
    "Range reader preserves paired short reads across blocks without order") {
  constexpr int kReadLength = 36;
  const fs::path dir = "paired_short_range_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto r1 = (dir / "r1.fastq").string();
  const auto r2 = (dir / "r2.fastq").string();
  const auto archive = (dir / "paired.sp").string();
  const int count = spring::NUM_READS_PER_BLOCK + 1;
  create_custom_fastq(r1, count, false, false, kReadLength);
  create_custom_fastq(r2, count, false, false, kReadLength);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "--R2",
      r2,
      "--strip",
      "o",
      "-o",
      archive,
      "-t",
      "2",
  });

  SpringReader full(archive, spring::SpringReaderLane::Reads, 1);
  spring::ReadRecord first;
  spring::ReadRecord second;
  std::vector<std::array<spring::ReadRecord, 2>> boundary;
  int index = 0;
  while (full.next(first, second)) {
    if (index >= spring::NUM_READS_PER_BLOCK - 1) {
      boundary.push_back({first, second});
    }
    ++index;
  }
  REQUIRE(index == count);
  REQUIRE(boundary.size() == 2);
  SpringReader range(archive, spring::SpringReaderLane::Reads, 1,
                     spring::SpringReaderRange{
                         .start = spring::NUM_READS_PER_BLOCK - 1,
                         .end = spring::NUM_READS_PER_BLOCK + 1,
                     });
  for (const auto &expected : boundary) {
    REQUIRE(range.next(first, second));
    CHECK(first.id == expected.at(0).id);
    CHECK(first.sequence == expected.at(0).sequence);
    CHECK(first.quality == expected.at(0).quality);
    CHECK(second.id == expected.at(1).id);
    CHECK(second.sequence == expected.at(1).sequence);
    CHECK(second.quality == expected.at(1).quality);
  }
  CHECK_FALSE(range.next(first, second));
}

} // namespace
