#include "app/command_api.h"
#include "archive/archive_integrity.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_preview.h"
#include "archive_fixtures.h"
#include "command_line.h"
#include "common/params.h"
#include "common/progress.h"
#include "common/sra_accessions.h"
#include "compression/update/update_verification.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "filesystem_helpers.h"
#include "test_environment.h"
#include "test_file_io.h"
#include "test_paths.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using spring::decompress;
using spring::log_level;
using spring::SpringReader;
using test_support::asset_path;
using test_support::corrupt_sequence_digest;
using test_support::create_custom_paired_fastqs;
using test_support::create_dummy_fastq;
using test_support::create_grouped_sc_rna_like_fastqs;
using test_support::create_gzip_copy;
using test_support::memory_tar_sources;
using test_support::q;
using test_support::read_file_binary;
using test_support::run_spring;
using test_support::ScopedDirectoryCleanup;
using test_support::ScopedEnvVar;
using test_support::spring_exe;
using test_support::system_status;

namespace {

auto without_accessions(const std::string &bytes) -> std::string {
  auto members = spring::read_all_files_from_tar_bytes(bytes);
  members.erase(std::string(spring::kSraAccessionsMember));
  auto sources = memory_tar_sources(members);
  spring::append_integrity_manifest_to_sources(sources);
  return spring::create_tar_archive_from_sources_bytes(sources);
}

TEST_CASE("Update samples accession IDs only when requested") {
  constexpr int kUpdateAccessionSampleReads = 1000;
  const fs::path dir = "update_accession_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto input = (dir / "reads.fastq").string();
  const auto original = (dir / "original.sp").string();
  const auto source = (dir / "source.sp").string();
  const auto sampled = (dir / "sampled.sp").string();
  const auto merge_source = (dir / "merge-source.sp").string();
  const auto merged = (dir / "merged.sp").string();
  const auto no_flag = (dir / "no-flag.sp").string();
  const auto stripped = (dir / "stripped.sp").string();
  const auto log = (dir / "update.log").string();
  {
    std::ofstream out(input, std::ios::binary);
    out << "@SRR390728.1\nACGTACGT\n+\nIIIIIIII\n";
    for (int i = 1; i < kUpdateAccessionSampleReads; ++i) {
      out << "@read" << i << "\nACGTACGT\n+\nIIIIIIII\n";
    }
    out << "@SRR42.1001\nACGTACGT\n+\nIIIIIIII\n";
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(original) +
             " -t 1");
  std::ofstream(source, std::ios::binary)
      << without_accessions(read_file_binary(original));

  REQUIRE(system_status(spring_exe() + " --update --format -an -i " +
                        q(source) + " -o " + q(sampled) + " -t 1 > " + q(log) +
                        " 2>&1") == 0);
  const auto messages = read_file_binary(log);
  CHECK(messages.find("Detected SRA accession: SRR390728") !=
        std::string::npos);
  CHECK(messages.find("its format will not be updated") != std::string::npos);
  auto members = spring::read_files_from_tar_memory(
      sampled, {std::string(spring::kSraAccessionsMember)});
  REQUIRE(members.contains(std::string(spring::kSraAccessionsMember)));
  CHECK(spring::parse_sra_accessions(
            members.at(std::string(spring::kSraAccessionsMember))) ==
        spring::sra_accession_set{"SRR390728"});
  REQUIRE(system_status(spring_exe() + " --preview -i " + q(sampled) + " > " +
                        q(log) + " 2>&1") == 0);
  CHECK(read_file_binary(log).find("SRR390728") != std::string::npos);
  CHECK(read_file_binary(log).find("SRR42") == std::string::npos);
  const auto decoded = (dir / "sampled.fastq").string();
  decompress({sampled}, {decoded}, 1, log_level::quiet, true);
  CHECK(read_file_binary(decoded) == read_file_binary(input));

  auto existing = spring::read_all_files_from_tar_memory(original);
  existing[std::string(spring::kSraAccessionsMember)] =
      spring::serialize_sra_accessions({"SRR42"});
  auto merge_sources = memory_tar_sources(existing);
  spring::append_integrity_manifest_to_sources(merge_sources);
  spring::create_tar_archive_from_sources(merge_source, merge_sources);
  run_spring(spring_exe() + " --update -an -i " + q(merge_source) + " -o " +
             q(merged) + " -t 1");
  members = spring::read_files_from_tar_memory(
      merged, {std::string(spring::kSraAccessionsMember)});
  REQUIRE(members.contains(std::string(spring::kSraAccessionsMember)));
  const spring::sra_accession_set expected_merged{"SRR390728", "SRR42"};
  CHECK(spring::parse_sra_accessions(members.at(
            std::string(spring::kSraAccessionsMember))) == expected_merged);
  CHECK(spring::read_preview_sra_accessions(merged) == expected_merged);

  run_spring(spring_exe() + " --update -i " + q(source) + " -o " + q(no_flag) +
             " --level 3 -t 1");
  CHECK(spring::read_files_from_tar_memory(
            no_flag, {std::string(spring::kSraAccessionsMember)})
            .empty());
  run_spring(spring_exe() + " --update --accession-number -i " + q(source) +
             " -o " + q(stripped) + " --strip i -t 1");
  members = spring::read_files_from_tar_memory(
      stripped, {std::string(spring::kSraAccessionsMember)});
  REQUIRE(members.contains(std::string(spring::kSraAccessionsMember)));
  CHECK(spring::parse_sra_accessions(
            members.at(std::string(spring::kSraAccessionsMember))) ==
        spring::sra_accession_set{"SRR390728"});
  const SpringReader reader(stripped, 1);
  CHECK_FALSE(reader.params().encoding.preserve_id);
}

TEST_CASE("Update records sampled accessions in grouped archive members") {
  const fs::path dir = "update_grouped_accession_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto r1 = (dir / "r1.fastq").string();
  const auto r2 = (dir / "r2.fastq").string();
  const auto r3 = (dir / "r3.fastq").string();
  const auto i1 = (dir / "i1.fastq").string();
  const auto original = (dir / "original.sp").string();
  const auto source = (dir / "source.sp").string();
  const auto output = (dir / "output.sp").string();
  const auto repacked = (dir / "repacked.sp").string();
  const auto log = (dir / "audit.log").string();
  for (const auto &[path, accession] :
       std::vector<std::pair<std::string, std::string>>{
           {r1, "SRR1"},
           {r2, "SRR2"},
           {r3, "SRR3"},
           {i1, "SRR4"},
       }) {
    std::ofstream out(path, std::ios::binary);
    out << '@' << accession << ".1\nACGTACGT\n+\nIIIIIIII\n";
  }
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --R3 " +
             q(r3) + " --I1 " + q(i1) + " -o " + q(original) + " -t 1");
  auto outer = spring::read_all_files_from_tar_memory(original);
  const auto manifest = spring::read_bundle_manifest_from_string(
      outer.at(spring::kBundleManifestName));
  for (const auto &name : {
           manifest.read_archive_name,
           manifest.read3_archive_name,
           manifest.index_archive_name,
       }) {
    outer.at(name) = without_accessions(outer.at(name));
  }
  auto sources = memory_tar_sources(outer);
  spring::append_integrity_manifest_to_sources(sources);
  spring::create_tar_archive_from_sources(source, sources);
  run_spring(spring_exe() + " --update -an -i " + q(source) + " -o " +
             q(output) + " -t 1");
  outer = spring::read_all_files_from_tar_memory(output);
  for (const auto &[name, expected] :
       std::vector<std::pair<std::string, spring::sra_accession_set>>{
           {manifest.read_archive_name, {"SRR1", "SRR2"}},
           {manifest.read3_archive_name, {"SRR3"}},
           {manifest.index_archive_name, {"SRR4"}},
       }) {
    const auto nested = spring::read_files_from_tar_bytes(
        outer.at(name), {std::string(spring::kSraAccessionsMember)});
    REQUIRE(nested.contains(std::string(spring::kSraAccessionsMember)));
    CHECK(spring::parse_sra_accessions(nested.at(
              std::string(spring::kSraAccessionsMember))) == expected);
  }
  const spring::sra_accession_set expected_accessions{
      "SRR1",
      "SRR2",
      "SRR3",
      "SRR4",
  };
  CHECK(spring::read_preview_sra_accessions(output) == expected_accessions);
  CHECK(system_status(spring_exe() + " --preview --audit -i " + q(output) +
                      " -t 1 > " + q(log) + " 2>&1") == 0);
  CHECK(read_file_binary(log).find("VERIFIED") != std::string::npos);
  run_spring(spring_exe() + " --update -an --level 3 -i " + q(source) + " -o " +
             q(repacked) + " -t 1");
  const auto repacked_outer = spring::read_all_files_from_tar_memory(repacked);
  for (const auto &name : {
           manifest.read_archive_name,
           manifest.read3_archive_name,
           manifest.index_archive_name,
       }) {
    const auto expected = spring::read_files_from_tar_bytes(
        outer.at(name), {std::string(spring::kSraAccessionsMember)});
    const auto actual = spring::read_files_from_tar_bytes(
        repacked_outer.at(name), {std::string(spring::kSraAccessionsMember)});
    CHECK(actual == expected);
  }
}

TEST_CASE("Update changes notes without converting historical formats") {
  const fs::path dir = "update_historical_note_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string source =
      test_support::mint_asset_path("1.4.0/dna_se_fasta.sp");
  const auto original = read_file_binary(source);
  const std::string output = (dir / "updated.sp").string();
  spring::UpdateOptions options;
  options.input_path = source;
  options.output_path = output;
  options.note = "updated note";
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  spring::update(options);
  const SpringReader before(source, 1);
  const SpringReader after(output, 1);
  CHECK(after.params().read_info.archive_format_version ==
        before.params().read_info.archive_format_version);
  CHECK(after.params().read_info.compressor_version ==
        before.params().read_info.compressor_version);
  CHECK(after.params().read_info.note == "updated note");
  CHECK(read_file_binary(source) == original);
  const auto before_path = (dir / "before.fasta").string();
  const auto after_path = (dir / "after.fasta").string();
  decompress({source}, {before_path}, 1, log_level::quiet, true);
  decompress({output}, {after_path}, 1, log_level::quiet, true);
  CHECK(read_file_binary(before_path) == read_file_binary(after_path));

  options.output_path = (dir / "recompressed.sp").string();
  options.strip_order = true;
  CHECK_THROWS_AS(spring::update(options), std::runtime_error);
  CHECK_FALSE(fs::exists(options.output_path));
  options.strip_order = false;
  options.input_path = test_support::mint_asset_path("legacy/pe_fastq.spring");
  options.output_path = (dir / "legacy.sp").string();
  CHECK_THROWS_AS(spring::update(options), std::runtime_error);
  CHECK_FALSE(fs::exists(options.output_path));
}

TEST_CASE("Update restores in-place source if publication fails") {
  const fs::path dir = "update_restore_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string source = (dir / "source.sp").string();
  run_spring(spring_exe() + " -c --R1 " + q(asset_path("fixture_1.fastq")) +
             " -o " + q(source) + " -t 1");
  const auto original = read_file_binary(source);
  spring::UpdateOptions options;
  options.input_path = source;
  options.note = "new note";
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  {
    const ScopedEnvVar failure(
        {.name = "SPRING_TEST_FAILURE_POINT", .value = "update-install"});
    CHECK_THROWS_AS(spring::update(options), std::runtime_error);
  }
  CHECK(read_file_binary(source) == original);
  spring::update(options);
  const SpringReader updated(source, 1);
  CHECK(updated.params().read_info.note == "new note");

  const auto with_note = read_file_binary(source);
  options.note.reset();
  options.level_explicit = true;
  options.compression_level = updated.params().encoding.compression_level;
  spring::update(options);
  CHECK(read_file_binary(source) == with_note);
  options.audit = true;
  spring::update(options);
  CHECK(read_file_binary(source) == with_note);
  options.audit = false;
  options.level_explicit = false;
  options.note = "";
  spring::update(options);
  const SpringReader cleared(source, 1);
  CHECK(cleared.params().read_info.note.empty());

  const std::string alias = (dir / "alias.sp").string();
  fs::create_hard_link(source, alias);
  const auto cleared_bytes = read_file_binary(source);
  options.output_path = alias;
  options.note = "must not publish";
  CHECK_THROWS_AS(spring::update(options), std::runtime_error);
  CHECK(read_file_binary(source) == cleared_bytes);
  CHECK(read_file_binary(alias) == cleared_bytes);
}

TEST_CASE("Update recompresses changed settings without converting format") {
  constexpr int kQualityThreshold = 20;
  constexpr int kHighQuality = 30;
  constexpr int kLowQuality = 5;
  const fs::path dir = "update_recompress_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string source = (dir / "source.sp").string();
  const std::string output = (dir / "updated.sp").string();
  {
    std::ofstream file(input, std::ios::binary);
    file << "@a\nACGT\n+\n!I!I\n@b\nTGCA\n+\nI!I!\n";
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(source) +
             " -t 1");
  const SpringReader before(source, 1);
  spring::UpdateOptions options;
  options.input_path = source;
  options.output_path = output;
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  options.strip_order = true;
  options.quality_options = {"binary", "20", "30", "5"};
  spring::update(options);
  const SpringReader after(output, 1);
  CHECK(after.params().read_info.archive_format_version ==
        before.params().read_info.archive_format_version);
  CHECK_FALSE(after.params().encoding.preserve_order);
  CHECK(after.params().quality.bin_thr_flag);
  CHECK(after.params().quality.bin_thr_thr == kQualityThreshold);
  CHECK(after.params().quality.bin_thr_high == kHighQuality);
  CHECK(after.params().quality.bin_thr_low == kLowQuality);
  const std::string decoded = (dir / "decoded.fastq").string();
  decompress({output}, {decoded}, 1, log_level::quiet, true);
  const auto records = read_file_binary(decoded);
  CHECK(records.find("&?&?") != std::string::npos);
  CHECK(records.find("?&?&") != std::string::npos);
}

TEST_CASE("Update changes grouped notes and quality values") {
  constexpr int kRecordCount = 50;
  constexpr int kQualityThreshold = 20;
  constexpr int kHighQuality = 30;
  constexpr int kLowQuality = 5;
  constexpr int kFastqQualityOffset = 33;
  constexpr std::size_t kFastqLinesPerRecord = 4;
  constexpr std::size_t kFastqQualityLine = 3;
  const fs::path dir = "update_grouped_tmp";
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
      .num_records = kRecordCount,
  });
  const std::string source = (dir / "source.sp").string();
  const std::string noted = (dir / "noted.sp").string();
  const std::string output = (dir / "updated.sp").string();
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " --I1 " +
             q(i1) + " --I2 " + q(i2) + " -o " + q(source) + " -t 1");
  spring::UpdateOptions options;
  options.input_path = source;
  options.output_path = noted;
  options.note = "group note";
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  spring::update(options);
  const SpringReader noted_reader(noted, 1);
  CHECK(noted_reader.params().read_info.note == "group note");
  options.input_path = noted;
  options.output_path = output;
  options.note.reset();
  options.quality_options = {"binary", "20", "30", "5"};
  spring::update(options);
  const std::vector<std::string> before{
      (dir / "b1").string(),
      (dir / "b2").string(),
      (dir / "b3").string(),
      (dir / "b4").string(),
  };
  const std::vector<std::string> after{
      (dir / "a1").string(),
      (dir / "a2").string(),
      (dir / "a3").string(),
      (dir / "a4").string(),
  };
  decompress({noted}, before, 1, log_level::quiet, true);
  decompress({output}, after, 1, log_level::quiet, true);
  for (std::size_t i = 0; i < before.size(); ++i) {
    std::ifstream original(before.at(i), std::ios::binary);
    std::ifstream updated(after.at(i), std::ios::binary);
    std::string left;
    std::string right;
    std::size_t line = 0;
    while (std::getline(original, left)) {
      REQUIRE(static_cast<bool>(std::getline(updated, right)));
      if (line % kFastqLinesPerRecord == kFastqQualityLine) {
        std::ranges::transform(left, left.begin(), [](char value) {
          return static_cast<char>(
              (static_cast<unsigned char>(value) - kFastqQualityOffset >=
                       kQualityThreshold
                   ? kHighQuality
                   : kLowQuality) +
              kFastqQualityOffset);
        });
      }
      CHECK(left == right);
      ++line;
    }
    CHECK_FALSE(static_cast<bool>(std::getline(updated, right)));
  }

  for (const auto &path : {r1, r2}) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream rewritten;
    std::string line;
    std::size_t line_index = 0;
    while (std::getline(input, line)) {
      if (line_index % kFastqLinesPerRecord == kFastqQualityLine) {
        line.assign(line.size(), '+');
      }
      rewritten << line << '\n';
      ++line_index;
    }
    input.close();
    std::ofstream(path, std::ios::binary) << rewritten.str();
  }
  constexpr int kSourceQualityThreshold = 10;
  constexpr int kSourceHighQuality = 20;
  constexpr int kSourceLowQuality = 10;
  spring::CompressionSourceMetadata primary_metadata;
  primary_metadata.quality.bin_thr_flag = true;
  primary_metadata.quality.bin_thr_thr = kSourceQualityThreshold;
  primary_metadata.quality.bin_thr_high = kSourceHighQuality;
  primary_metadata.quality.bin_thr_low = kSourceLowQuality;
  primary_metadata.input_filename_1 = "r1.fastq";
  primary_metadata.input_filename_2 = "r2.fastq";
  spring::CompressOptions mixed;
  mixed.input_paths = {r1, r2};
  mixed.i1_path = i1;
  mixed.i2_path = i2;
  mixed.output_paths = {(dir / "mixed.sp").string()};
  mixed.num_threads = 1;
  mixed.verbosity = log_level::quiet;
  mixed.source_metadata = primary_metadata;
  spring::compress(mixed);
  options.input_path = mixed.output_paths.front();
  options.output_path = (dir / "mixed-updated.sp").string();
  options.quality_options = {
      "binary",
      std::to_string(kSourceQualityThreshold),
      std::to_string(kSourceHighQuality),
      std::to_string(kSourceLowQuality),
  };
  spring::update(options);
  const std::vector<std::string> mixed_after{
      (dir / "m1").string(),
      (dir / "m2").string(),
      (dir / "m3").string(),
      (dir / "m4").string(),
  };
  decompress({options.output_path}, mixed_after, 1, log_level::quiet, true);
  CHECK(read_file_binary(mixed_after.at(0)) == read_file_binary(r1));
  CHECK(read_file_binary(mixed_after.at(1)) == read_file_binary(r2));
}

TEST_CASE("Update preserves format three when stripping order") {
  const fs::path dir = "update_format_three_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string source = (dir / "source.sp").string();
  const std::string output = (dir / "updated.sp").string();
  {
    std::ofstream file(input, std::ios::binary);
    file << "@a\r\nACGT\r\n+description\r\n!!!!\r\n"
            "@b\nTGCA\n+\n5555";
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(source) +
             " -t 1");
  const SpringReader before(source, 1);
  REQUIRE(before.params().read_info.archive_format_version ==
          spring::ARCHIVE_FORMAT_VERSION_V3);
  spring::UpdateOptions options;
  options.input_path = source;
  options.output_path = output;
  options.num_threads = 1;
  options.verbosity = log_level::quiet;
  options.strip_order = true;
  spring::update(options);
  const SpringReader after(output, 1);
  CHECK(after.params().read_info.archive_format_version ==
        spring::ARCHIVE_FORMAT_VERSION_V3);
  CHECK_FALSE(after.params().encoding.preserve_order);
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
           Fixture{.path = "legacy/pe_fastq.spring", .lanes = 2},
           Fixture{.path = "1.4.0/dna_se_fasta.sp", .lanes = 1},
           Fixture{.path = "1.4.0/sc_atac.sp", .lanes = 4},
       }) {
    const std::string source = test_support::mint_asset_path(fixture.path);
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
  constexpr int kQualityThreshold = 10;
  constexpr int kHighQuality = 20;
  constexpr int kLowQuality = 10;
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
             " -t 1 -q binary " + std::to_string(kQualityThreshold) + " " +
             std::to_string(kHighQuality) + " " + std::to_string(kLowQuality));
  REQUIRE(system_status(spring_exe() + " --update --format -i " + q(source) +
                        " -o " + q(output) + " --level 3 -t 2 -m 1 > " +
                        q(log) + " 2>&1") == 0);
  CHECK(read_file_binary(log).find(
            "reducing requested thread count from 2 to 1") !=
        std::string::npos);
  decompress({source}, {before}, 1, log_level::quiet, true);
  decompress({output}, {after}, 1, log_level::quiet, true);
  CHECK(read_file_binary(before) == read_file_binary(after));
  const SpringReader reader(output, 1);
  CHECK(reader.params().quality.bin_thr_flag);
  CHECK(reader.params().quality.bin_thr_thr == kQualityThreshold);
  CHECK(reader.params().quality.bin_thr_low == kLowQuality);
  CHECK(reader.params().quality.bin_thr_high == kHighQuality);
  const std::string too_small = (dir / "insufficient-memory.sp").string();
  const std::string source_bytes = read_file_binary(source);
  CHECK(system_status(spring_exe() + " --update --format -i " + q(source) +
                      " -o " + q(too_small) + " --level 3 -t 2 -m 0.00001 > " +
                      q(log) + " 2>&1") != 0);
  CHECK_FALSE(fs::exists(too_small));
  CHECK(read_file_binary(source) == source_bytes);
}

TEST_CASE("Upgrade keeps stripped grouped records together") {
  constexpr int kRecordCount = 200;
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
      .num_records = kRecordCount,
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
      (dir / "b1").string(),
      (dir / "b2").string(),
      (dir / "b3").string(),
      (dir / "b4").string(),
  };
  const std::vector<std::string> after{
      (dir / "a1").string(),
      (dir / "a2").string(),
      (dir / "a3").string(),
      (dir / "a4").string(),
  };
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
        tuple += std::to_string(seq.size());
        tuple += ':';
        tuple += seq;
        tuple += std::to_string(quality.size());
        tuple += ':';
        tuple += quality;
      }
      if (count == 0) {
        break;
      }
      REQUIRE(count == inputs.size());
      result.push_back(std::move(tuple));
    }
    std::ranges::sort(result);
    return result;
  };
  CHECK(tuples(before) == tuples(after));
  const SpringReader reader(output, 1);
  CHECK_FALSE(reader.params().encoding.preserve_order);
  CHECK_FALSE(reader.params().encoding.preserve_id);
}

TEST_CASE("Upgrade rejects corrupt archives before publishing") {
  constexpr int kRecordCount = 20;
  const fs::path dir = "upgrade_corrupt_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "source.sp").string();
  const std::string corrupt = (dir / "corrupt.sp").string();
  const std::string output = (dir / "output.sp").string();
  create_dummy_fastq(input, kRecordCount);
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
  constexpr int kRecordCount = 20;
  const fs::path dir = "upgrade_alias_without_digest_test_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string r1 = (dir / "r1.fastq").string();
  const std::string r2 = (dir / "r2.fastq").string();
  create_custom_paired_fastqs(
      {.r1_path = r1, .r2_path = r2, .num_records = kRecordCount});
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

TEST_CASE("Previously binned quality is recorded without rebinning") {
  constexpr int kQualityThreshold = 10;
  constexpr int kHighQuality = 20;
  constexpr int kLowQuality = 10;
  const fs::path dir = "upgrade_quality_provenance_test_tmp";
  fs::create_directories(dir);
  const std::string input = (dir / "input.fastq").string();
  const std::string archive = (dir / "output.sp").string();
  const std::string restored = (dir / "restored.fastq").string();
  const std::string records = "@read\nACGT\n+\n++++\n";
  std::ofstream(input, std::ios::binary) << records;
  spring::CompressionSourceMetadata source;
  source.quality.bin_thr_flag = true;
  source.quality.bin_thr_thr = kQualityThreshold;
  source.quality.bin_thr_low = kLowQuality;
  source.quality.bin_thr_high = kHighQuality;
  source.input_filename_1 = "original.fastq";
  spring::CompressOptions options;
  options.input_paths = {input};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  options.source_metadata = source;
  spring::compress(options);
  spring::decompress({archive}, {restored}, 1, spring::log_level::quiet);
  CHECK(read_file_binary(restored) == records);
  const auto members = spring::read_files_from_tar_memory(archive, {"cp.bin"});
  std::istringstream input_params(members.at("cp.bin"), std::ios::binary);
  spring::compression_params cp{};
  spring::read_compression_params(input_params, cp);
  CHECK(cp.quality.bin_thr_flag);
  CHECK(cp.quality.bin_thr_thr == kQualityThreshold);
  CHECK(cp.read_info.input_filename_1 == "original.fastq");
  options.output_paths = {(dir / "same-mode.sp").string()};
  options.quality_options = {
      "binary",
      std::to_string(kQualityThreshold),
      std::to_string(kHighQuality),
      std::to_string(kLowQuality),
  };
  spring::compress(options);
  const std::string same_mode_restored = (dir / "same-mode.fastq").string();
  spring::decompress(options.output_paths, {same_mode_restored}, 1,
                     spring::log_level::quiet);
  CHECK(read_file_binary(same_mode_restored) == records);
  fs::remove_all(dir);
}

TEST_CASE("Update verification permits regenerated FASTA headers only") {
  const fs::path dir = "update_fasta_stripped_verification_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto source = dir / "source.fasta";
  const auto candidate = dir / "candidate.fasta";
  std::ofstream(source, std::ios::binary) << ">read1\r\nACGT\n";
  std::ofstream(candidate, std::ios::binary) << "@1/1\r\nACGT\n";
  spring::UpgradeVerificationLane lane{
      .source_path = source.string(),
      .candidate_path = candidate.string(),
      .fasta = true,
      .preserve_id = false,
  };
  CHECK_NOTHROW(spring::verify_upgrade_records({lane}, true, dir));
  lane.preserve_id = true;
  CHECK_THROWS_AS(spring::verify_upgrade_records({lane}, true, dir),
                  std::runtime_error);
  lane.preserve_id = false;
  std::ofstream(candidate, std::ios::binary) << "@1/1\r\nAC\nGT\n";
  CHECK_THROWS_AS(spring::verify_upgrade_records({lane}, true, dir),
                  std::runtime_error);
}

TEST_CASE("Upgrade verification compares complete grouped tuples") {
  const fs::path dir = "upgrade_verify_tuples_test_tmp";
  fs::create_directories(dir);
  const auto path = [&](const char *name) { return (dir / name).string(); };
  const auto write = [&](const char *name, const std::string &text) {
    std::ofstream(path(name), std::ios::binary) << text;
  };
  const std::string a1 = "@a\nAC\n+\n!!\n";
  const std::string b1 = "@b\nTG\n+\n##\n";
  const std::string a2 = "@a\nGT\n+\n$$\n";
  const std::string b2 = "@b\nCA\n+\n%%\n";
  write("s1", a1 + b1 + a1);
  write("s2", a2 + b2 + a2);
  write("c1", b1 + a1 + a1);
  write("c2", b2 + a2 + a2);
  const std::vector<spring::UpgradeVerificationLane> lanes{
      {
          .source_path = path("s1"),
          .candidate_path = path("c1"),
          .fasta = false,
          .preserve_id = true,
          .preserve_quality = true,
      },
      {
          .source_path = path("s2"),
          .candidate_path = path("c2"),
          .fasta = false,
          .preserve_id = true,
          .preserve_quality = true,
      },
  };
  CHECK_NOTHROW(spring::verify_upgrade_records(lanes, false, dir));
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, true, dir),
                  std::runtime_error);
  write("c2", a2 + b2 + a2);
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, false, dir),
                  std::runtime_error);
  write("c1", b1 + b1 + a1);
  write("c2", b2 + b2 + a2);
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, false, dir),
                  std::runtime_error);
  fs::remove_all(dir);
}

TEST_CASE("Upgrade verification merges unordered runs") {
  constexpr std::size_t kReadLength = 200;
  const fs::path dir = "upgrade_verify_runs_test_tmp";
  fs::create_directories(dir);
  const std::string source = (dir / "source.fastq").string();
  const std::string candidate = (dir / "candidate.fastq").string();
  {
    std::ofstream original(source, std::ios::binary);
    std::ofstream reversed(candidate, std::ios::binary);
    REQUIRE(original.is_open());
    REQUIRE(reversed.is_open());
    const std::string body = "\n" + std::string(kReadLength, 'A') + "\n+\n" +
                             std::string(kReadLength, 'I') + "\n";
    constexpr int records = 23000;
    for (int i = 0; i < records; ++i) {
      original << '@' << i << body;
      reversed << '@' << (records - i - 1) << body;
    }
    REQUIRE(static_cast<bool>(original));
    REQUIRE(static_cast<bool>(reversed));
  }
  CHECK_NOTHROW(spring::verify_upgrade_records(
      {{source, candidate, false, true, true}}, false, dir));
  fs::remove_all(dir);
}

TEST_CASE("Upgrade preserves format-three text and gzip metadata") {
  constexpr int kGzipCompressionLevel = 9;
  const fs::path dir = "upgrade_format_three_test_tmp";
  fs::create_directories(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string gzip = (dir / "reads.fastq.gz").string();
  const std::string source = (dir / "source.sp").string();
  const std::string candidate = (dir / "candidate.sp").string();
  const std::string output = (dir / "output.fastq").string();
  const std::string text = "@first\r\nACGT\r\n+description\r\n!!!!\r\n"
                           "@second\nTGCA\n+\n####";
  std::ofstream(input, std::ios::binary) << text;
  create_gzip_copy({
      .input_path = input,
      .output_path = gzip,
      .level = kGzipCompressionLevel,
  });
  run_spring(spring_exe() + " -c --R1 " + q(gzip) + " -o " + q(source) +
             " -t 1 -n original-note");
  spring::UpgradeOptions options;
  options.input_path = source;
  options.output_path = candidate;
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  spring::upgrade(options);
  spring::decompress({candidate}, {output}, 1, spring::log_level::quiet, true);
  CHECK(read_file_binary(output) == text);
  {
    const spring::SpringReader old_reader(source, 1);
    const spring::SpringReader new_reader(candidate, 1);
    CHECK(new_reader.params().read_info.archive_format_version ==
          spring::ARCHIVE_FORMAT_VERSION_V3);
    CHECK(new_reader.params().read_info.note == "original-note");
    CHECK(new_reader.params().gzip.streams[0].was_gzipped);
    CHECK(new_reader.params().gzip.streams[0].compressed_size ==
          old_reader.params().gzip.streams[0].compressed_size);
  }
  fs::remove_all(dir);
}

} // namespace
