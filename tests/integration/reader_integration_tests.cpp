#include "archive/archive_index.h"
#include "archive/archive_integrity.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive/integrity_utils.h"
#include "archive_fixtures.h"
#include "command_line.h"
#include "common/params.h"
#include "common/progress.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "filesystem_helpers.h"
#include "test_paths.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <ios>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using spring::compression_params;
using spring::lossless_digest_check;
using spring::read_compression_params;
using spring::read_files_from_tar_memory;
using spring::ReadRecord;
using spring::SpringReader;
using spring::SpringReaderLane;
using test_support::create_dummy_fastq;
using test_support::memory_tar_sources;
using test_support::run_spring;
using test_support::spring_binary;

namespace {

void expect_digests_unavailable(SpringReader &reader) {
  CHECK_THROWS_WITH(
      [&]() -> lossless_digest_check { return reader.verify_digests(); }(),
      "SpringReader digests are only available after the archive has "
      "been fully consumed.");
}

void expect_single_end_ids(SpringReader &reader, int num_records) {
  ReadRecord record;
  int count = 0;
  while (reader.next(record)) {
    CHECK(record.id == std::string("@read_") + std::to_string(count));
    count++;
  }
  CHECK(count == num_records);
}

void expect_single_end_digests(SpringReader &reader,
                               const std::string &archive_spring) {
  auto contents = read_files_from_tar_memory(archive_spring, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());

  std::array<uint32_t, 2> seq_crc{};
  std::array<uint32_t, 2> qual_crc{};
  std::array<uint32_t, 2> id_crc{};
  reader.get_digests({.sequence = seq_crc, .quality = qual_crc, .id = id_crc});
  CHECK(seq_crc.at(0) == cp.read_info.sequence_crc.at(0));
  CHECK(qual_crc.at(0) == cp.read_info.quality_crc.at(0));
  CHECK(id_crc.at(0) == cp.read_info.id_crc.at(0));

  const lossless_digest_check check = reader.verify_digests();
  CHECK_FALSE(check.mismatch);
  CHECK(check.stream_count == 1);
}

void check_single_end_reader(const std::string &archive_spring,
                             int num_records) {
  SpringReader reader(archive_spring, 1);
  expect_digests_unavailable(reader);
  expect_single_end_ids(reader, num_records);
  expect_single_end_digests(reader, archive_spring);
}

TEST_CASE("SpringReader Integration Test") {
  const std::string test_dir = "reader_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_spring = test_dir + "/test.spring";

  const int num_records = 100;
  create_dummy_fastq(input_fastq, num_records);

  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      input_fastq,
      "-o",
      archive_spring,
      "-t",
      "1",
  });

  SUBCASE("Stream decompression (Single End)") {
    check_single_end_reader(archive_spring, num_records);
  }

  fs::remove_all(test_dir);
}

void expect_read_ids(SpringReader &reader, int expected_count) {
  ReadRecord record;
  int count = 0;
  while (reader.next(record)) {
    CHECK(record.id == std::string("@read_") + std::to_string(count));
    count++;
  }
  CHECK(count == expected_count);
}

void expect_paired_read_ids(SpringReader &reader, int expected_count) {
  ReadRecord mate1;
  ReadRecord mate2;
  int count = 0;
  while (reader.next(mate1, mate2)) {
    CHECK(mate1.id == std::string("@read_") + std::to_string(count));
    CHECK(mate2.id == std::string("@read_") + std::to_string(count));
    count++;
  }
  CHECK(count == expected_count);
}

TEST_CASE("SpringReader streams grouped archives via primary read member") {
  const std::string test_dir = "reader_grouped_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string r3_fastq = test_dir + "/input_R3.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string archive_path = test_dir + "/grouped_reader.sp";

  constexpr int kGroupedReaderRecords = 120;
  create_dummy_fastq(r1_fastq, kGroupedReaderRecords);
  create_dummy_fastq(r2_fastq, kGroupedReaderRecords);
  create_dummy_fastq(r3_fastq, kGroupedReaderRecords);
  create_dummy_fastq(i1_fastq, kGroupedReaderRecords);

  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1_fastq,
      "--R2",
      r2_fastq,
      "--R3",
      r3_fastq,
      "--I1",
      i1_fastq,
      "-o",
      archive_path,
      "-t",
      "1",
  });

  SpringReader reader(archive_path, 1);
  CHECK(reader.lane() == SpringReaderLane::Reads);
  expect_paired_read_ids(reader, kGroupedReaderRecords);

  SpringReader r3_reader(archive_path, SpringReaderLane::Read3, 1);
  CHECK(r3_reader.lane() == SpringReaderLane::Read3);
  expect_read_ids(r3_reader, kGroupedReaderRecords);

  SpringReader i1_reader(archive_path, SpringReaderLane::Index, 1);
  CHECK(i1_reader.lane() == SpringReaderLane::Index);
  expect_read_ids(i1_reader, kGroupedReaderRecords);
  ReadRecord mate1;
  ReadRecord mate2;
  CHECK_THROWS_AS(i1_reader.next(mate1, mate2), std::runtime_error);

  SpringReader first_reads(archive_path, SpringReaderLane::Reads, 1,
                           spring::SpringReaderScope::FirstBlock);
  expect_paired_read_ids(first_reads, kGroupedReaderRecords);
  SpringReader first_r3(archive_path, SpringReaderLane::Read3, 1,
                        spring::SpringReaderScope::FirstBlock);
  expect_read_ids(first_r3, kGroupedReaderRecords);
  SpringReader first_index(archive_path, SpringReaderLane::Index, 1,
                           spring::SpringReaderScope::FirstBlock);
  expect_read_ids(first_index, kGroupedReaderRecords);

  fs::remove_all(test_dir);
}

TEST_CASE("First-block reader streams unused members and verifies them") {
  constexpr int kRecordCount = 100;
  const fs::path dir = "reader_first_block_streaming_tmp";
  fs::create_directories(dir);
  const test_support::ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "input.fastq").string();
  const std::string original = (dir / "original.sp").string();
  const std::string archive = (dir / "large.sp").string();
  const std::string corrupt = (dir / "corrupt.sp").string();
  const std::string missing = (dir / "missing.sp").string();
  const std::string extra = (dir / "extra.sp").string();
  create_dummy_fastq(input, kRecordCount);
  run_spring({spring_binary(), "-c", "--R1", input, "-o", original, "-t", "1"});
  auto members = spring::read_all_files_from_tar_memory(original);
  constexpr std::size_t unused_bytes = std::size_t{16} * 1024U * 1024U;
  members["quality_1.99"] = std::string(unused_bytes, 'x');
  members.erase(std::string(spring::kArchiveIndexName));
  auto sources = memory_tar_sources(members);
  std::ranges::sort(sources, {}, &spring::tar_archive_source::archive_path);
  spring::append_integrity_manifest_to_sources(sources);
  spring::create_tar_archive_from_sources(archive, sources, true);
  members = spring::read_all_files_from_tar_memory(archive);

  std::ostringstream logs;
  struct CaptureDebug {
    test_support::ScopedCoutCapture capture;
    explicit CaptureDebug(std::ostringstream &output) : capture(output) {
      spring::Logger::set_level(spring::log_level::debug);
    }
    CaptureDebug(const CaptureDebug &) = delete;
    auto operator=(const CaptureDebug &) -> CaptureDebug & = delete;
    CaptureDebug(CaptureDebug &&) = delete;
    auto operator=(CaptureDebug &&) -> CaptureDebug & = delete;
    ~CaptureDebug() noexcept {
      spring::Logger::set_level(spring::log_level::quiet);
    }
  };
  {
    const CaptureDebug capture(logs);
    SpringReader reader(archive, SpringReaderLane::Reads, 1,
                        spring::SpringReaderScope::FirstBlock);
    expect_single_end_ids(reader, kRecordCount);
  }
  const std::string message = "First-block archive members retained: ";
  const auto pos = logs.str().find(message);
  REQUIRE(pos != std::string::npos);
  CHECK(std::stoull(logs.str().substr(pos + message.size())) <
        unused_bytes / 4);

  members.at("quality_1.99").at(0) = 'y';
  spring::create_tar_archive_from_sources(corrupt, memory_tar_sources(members));
  CHECK_THROWS_AS(SpringReader(corrupt, SpringReaderLane::Reads, 1,
                               spring::SpringReaderScope::FirstBlock),
                  std::runtime_error);
  members.at("quality_1.99").at(0) = 'x';
  auto unused = members.extract("quality_1.99");
  spring::create_tar_archive_from_sources(missing, memory_tar_sources(members));
  CHECK_THROWS_AS(SpringReader(missing, SpringReaderLane::Reads, 1,
                               spring::SpringReaderScope::FirstBlock),
                  std::runtime_error);
  members.insert(std::move(unused));
  members["unexpected"] = "extra";
  spring::create_tar_archive_from_sources(extra, memory_tar_sources(members));
  CHECK_THROWS_AS(SpringReader(extra, SpringReaderLane::Reads, 1,
                               spring::SpringReaderScope::FirstBlock),
                  std::runtime_error);
}

TEST_CASE("First-block reader verifies grouped R3 alias binding") {
  constexpr int kRecordCount = 100;
  const fs::path dir = "reader_first_block_alias_tmp";
  fs::create_directories(dir);
  const test_support::ScopedDirectoryCleanup cleanup(dir);
  const std::string r1 = (dir / "r1.fastq").string();
  const std::string r2 = (dir / "r2.fastq").string();
  const std::string archive = (dir / "alias.sp").string();
  const std::string corrupt = (dir / "bad-alias.sp").string();
  create_dummy_fastq(r1, kRecordCount);
  create_dummy_fastq(r2, kRecordCount);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "--R2",
      r2,
      "--R3",
      r2,
      "-o",
      archive,
      "-t",
      "1",
  });
  auto members = spring::read_all_files_from_tar_memory(archive);
  auto manifest = spring::read_bundle_manifest_from_string(
      members.at(spring::kBundleManifestName));
  REQUIRE(manifest.read3_alias_source == "R2");
  {
    SpringReader reader(archive, SpringReaderLane::Read3, 1,
                        spring::SpringReaderScope::FirstBlock);
    CHECK_FALSE(reader.paired_end());
    expect_read_ids(reader, kRecordCount);
  }
  ++manifest.read3_alias_sequence_crc;
  members.at(spring::kBundleManifestName) =
      spring::serialize_bundle_manifest(manifest);
  spring::create_tar_archive_from_sources(corrupt, memory_tar_sources(members));
  CHECK_THROWS_AS(SpringReader(corrupt, SpringReaderLane::Read3, 1,
                               spring::SpringReaderScope::FirstBlock),
                  std::runtime_error);
}

void expect_matching_records(const ReadRecord &actual,
                             const ReadRecord &expected) {
  CHECK(actual.id == expected.id);
  CHECK(actual.sequence == expected.sequence);
  CHECK(actual.quality == expected.quality);
}

void expect_first_block_matches(const std::string &archive,
                                SpringReaderLane lane) {
  constexpr int kMaxComparedRecords = 20;
  SpringReader full(archive, lane, 1);
  SpringReader first(archive, lane, 1, spring::SpringReaderScope::FirstBlock);
  REQUIRE(full.paired_end() == first.paired_end());
  ReadRecord actual;
  ReadRecord actual_mate;
  ReadRecord expected;
  ReadRecord expected_mate;
  int count = 0;
  while (count < kMaxComparedRecords &&
         (first.paired_end() ? first.next(actual, actual_mate)
                             : first.next(actual))) {
    const bool got_expected = full.paired_end()
                                  ? full.next(expected, expected_mate)
                                  : full.next(expected);
    REQUIRE(got_expected);
    expect_matching_records(actual, expected);
    if (first.paired_end()) {
      expect_matching_records(actual_mate, expected_mate);
    }
    ++count;
  }
  CHECK(count > 0);
}

TEST_CASE("First-block reader matches historical archive records") {
  for (const std::string version : {"1.0.0", "1.4.0"}) {
    for (const auto &[fixture, lane] : std::array{
             std::pair{"dna_se_fastq.sp", SpringReaderLane::Reads},
             std::pair{"dna_se_fasta.sp", SpringReaderLane::Reads},
             std::pair{"dna_pe_fastq.sp", SpringReaderLane::Reads},
             std::pair{"sc_atac.sp", SpringReaderLane::Read3},
             std::pair{"sc_atac.sp", SpringReaderLane::Index},
         }) {
      const auto archive =
          test_support::mint_asset_path((fs::path(version) / fixture).string());
      expect_first_block_matches(archive, lane);
    }
  }
}

TEST_CASE("SpringReader rejects missing grouped lanes") {
  constexpr int kRecordCount = 40;
  const std::string test_dir = "reader_grouped_missing_lane_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_only.sp";

  create_dummy_fastq(r1_fastq, kRecordCount);
  create_dummy_fastq(r2_fastq, kRecordCount);

  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1_fastq,
      "--R2",
      r2_fastq,
      "-o",
      archive_path,
      "-t",
      "1",
  });

  // Non-grouped paired archive: Read3/Index are unavailable.
  CHECK_THROWS_AS(SpringReader(archive_path, SpringReaderLane::Read3, 1),
                  std::runtime_error);
  CHECK_THROWS_AS(SpringReader(archive_path, SpringReaderLane::Index, 1),
                  std::runtime_error);

  fs::remove_all(test_dir);
}

// A global progress bar belongs to the workflow that created it and may be
// destroyed while the reader's decode thread is still running.
TEST_CASE("SpringReader leaves the global progress bar alone") {
  constexpr int kRecordCount = 100;
  const std::string test_dir = "reader_progress_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/progress.sp";
  create_dummy_fastq(input_fastq, kRecordCount);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      input_fastq,
      "-o",
      archive_path,
      "-t",
      "1",
  });

  spring::Logger::set_level(spring::log_level::quiet);
  const std::ostringstream rendered;
  int records_read = 0;
  {
    spring::ProgressBar bar(true);
    bar.set_stage("Other work", {.start_pct = 0.0F, .end_pct = 1.0F});
    spring::ProgressBar::SetGlobalInstance(&bar);
    auto *const console = std::cout.rdbuf(rendered.rdbuf());
    {
      SpringReader reader(archive_path, 1);
      ReadRecord record;
      while (reader.next(record)) {
        ++records_read;
      }
    }
    std::cout.rdbuf(console);
    spring::ProgressBar::SetGlobalInstance(nullptr);
  }
  CHECK(records_read == kRecordCount);
  CHECK(rendered.str().empty());

  fs::remove_all(test_dir);
}

} // namespace
