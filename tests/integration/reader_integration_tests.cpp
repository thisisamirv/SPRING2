#include "archive/archive_index.h"
#include "archive/archive_integrity.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive/integrity_utils.h"
#include "archive/tar_utils.h"
#include "archive_fixtures.h"
#include "command_line.h"
#include "common/params.h"
#include "common/progress.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "filesystem_helpers.h"
#include "test_file_io.h"
#include "test_paths.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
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
using test_support::read_file_binary;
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

  constexpr int kRangeEnd = 5;
  for (const auto lane : {
           SpringReaderLane::Reads,
           SpringReaderLane::Read3,
           SpringReaderLane::Index,
       }) {
    SpringReader sequential(archive_path, lane, 1);
    SpringReader range(archive_path, lane, 1,
                       spring::SpringReaderRange{.start = 2, .end = kRangeEnd});
    REQUIRE(sequential.paired_end() == range.paired_end());
    ReadRecord expected;
    ReadRecord expected_mate;
    ReadRecord actual;
    ReadRecord actual_mate;
    for (int i = 0; i < kRangeEnd; ++i) {
      REQUIRE((sequential.paired_end()
                   ? sequential.next(expected, expected_mate)
                   : sequential.next(expected)));
      if (i < 2) {
        continue;
      }
      REQUIRE((range.paired_end() ? range.next(actual, actual_mate)
                                  : range.next(actual)));
      CHECK(actual.id == expected.id);
      CHECK(actual.sequence == expected.sequence);
      CHECK(actual.quality == expected.quality);
      if (range.paired_end()) {
        CHECK(actual_mate.id == expected_mate.id);
        CHECK(actual_mate.sequence == expected_mate.sequence);
        CHECK(actual_mate.quality == expected_mate.quality);
      }
    }
    CHECK_FALSE((range.paired_end() ? range.next(actual, actual_mate)
                                    : range.next(actual)));
  }

  fs::remove_all(test_dir);
}

TEST_CASE(
    "Range readers match sequential output for FASTA and stripped reads") {
  constexpr int kRecordCount = 20;
  constexpr int kFirstEnd = 5;
  constexpr int kSecondEnd = 8;
  constexpr int kEmptyPosition = 10;
  const fs::path dir = "reader_range_variants_tmp";
  fs::create_directories(dir);
  const test_support::ScopedDirectoryCleanup cleanup(dir);
  const auto fastq = (dir / "reads.fastq").string();
  const auto fasta = (dir / "reads.fasta").string();
  const auto archive = (dir / "reads.sp").string();
  create_dummy_fastq(fastq, kRecordCount);
  {
    std::ofstream output(fasta, std::ios::binary);
    REQUIRE(output.is_open());
    for (int i = 0; i < kRecordCount; ++i) {
      output << ">read_" << i << "\nACGTACGTACGTACGTACGTACGTACGTACGT\n";
    }
    REQUIRE(output.good());
  }
  struct Variant {
    const std::string *input;
    const char *strip;
  };
  for (const auto &variant : {
           Variant{.input = &fasta, .strip = ""},
           Variant{.input = &fastq, .strip = "o"},
           Variant{.input = &fastq, .strip = "i"},
           Variant{.input = &fastq, .strip = "q"},
           Variant{.input = &fastq, .strip = "ioq"},
       }) {
    std::vector<std::string> command{
        spring_binary(), "-c", "--R1", *variant.input, "-o", archive, "-t", "1",
    };
    if (*variant.strip != '\0') {
      command.insert(command.end(), {"--strip", variant.strip});
    }
    run_spring(command);

    SpringReader sequential(archive, SpringReaderLane::Reads, 1);
    SpringReader first(archive, SpringReaderLane::Reads, 1,
                       spring::SpringReaderRange{.start = 2, .end = kFirstEnd});
    SpringReader second(
        archive, SpringReaderLane::Reads, 1,
        spring::SpringReaderRange{.start = 4, .end = kSecondEnd});
    ReadRecord expected;
    ReadRecord actual;
    for (int i = 0; i < kSecondEnd; ++i) {
      REQUIRE(sequential.next(expected));
      for (auto *range : {
               i >= 2 && i < kFirstEnd ? &first : nullptr,
               i >= 4 ? &second : nullptr,
           }) {
        if (range == nullptr) {
          continue;
        }
        REQUIRE(range->next(actual));
        CHECK(actual.id == expected.id);
        CHECK(actual.sequence == expected.sequence);
        CHECK(actual.quality == expected.quality);
      }
    }
    CHECK_FALSE(first.next(actual));
    CHECK_FALSE(second.next(actual));
    SpringReader empty(archive, SpringReaderLane::Reads, 1,
                       spring::SpringReaderRange{
                           .start = kEmptyPosition,
                           .end = kEmptyPosition,
                       });
    CHECK_FALSE(empty.next(actual));
  }

  SpringReader sequential(archive, SpringReaderLane::Reads, 1);
  std::vector<ReadRecord> expected;
  ReadRecord record;
  while (sequential.next(record)) {
    expected.push_back(record);
  }
  REQUIRE(expected.size() == kRecordCount);
  const auto read_range = [&archive](uint64_t start, uint64_t end) {
    SpringReader reader(archive, SpringReaderLane::Reads, 1,
                        spring::SpringReaderRange{.start = start, .end = end});
    std::vector<ReadRecord> records;
    ReadRecord item;
    while (reader.next(item)) {
      records.push_back(item);
    }
    return records;
  };
  auto first = std::async(std::launch::async, read_range, 2, kFirstEnd);
  auto second = std::async(std::launch::async, read_range, 4, kSecondEnd);
  const auto first_records = first.get();
  const auto second_records = second.get();
  REQUIRE(first_records.size() == 3);
  REQUIRE(second_records.size() == 4);
  for (size_t i = 0; i < first_records.size(); ++i) {
    CHECK(first_records.at(i).id == expected.at(i + 2).id);
    CHECK(first_records.at(i).sequence == expected.at(i + 2).sequence);
    CHECK(first_records.at(i).quality == expected.at(i + 2).quality);
  }
  for (size_t i = 0; i < second_records.size(); ++i) {
    CHECK(second_records.at(i).id == expected.at(i + 4).id);
    CHECK(second_records.at(i).sequence == expected.at(i + 4).sequence);
    CHECK(second_records.at(i).quality == expected.at(i + 4).quality);
  }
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
  const std::string range_corrupt = (dir / "range-corrupt.sp").string();
  const std::string range_unselected = (dir / "range-unselected.sp").string();
  const std::string unindexed = (dir / "unindexed.sp").string();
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
  const auto entries = spring::parse_archive_index(
      members.at(std::string(spring::kArchiveIndexName)));
  const auto write_corrupt_member = [&](const std::string &name,
                                        const std::string &output_path) {
    const auto member =
        std::ranges::find(entries, name, &spring::tar::Entry::path);
    REQUIRE(member != entries.end());
    REQUIRE(member->size > 0);
    auto bytes = read_file_binary(archive);
    auto &byte = bytes.at(static_cast<size_t>(member->payload_offset));
    byte = byte == 'x' ? 'y' : 'x';
    std::ofstream output(output_path, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(output.good());
  };
  write_corrupt_member("quality_1.0", range_corrupt);
  write_corrupt_member("quality_1.99", range_unselected);
  CHECK_THROWS_AS(SpringReader(range_corrupt, SpringReaderLane::Reads, 1,
                               spring::SpringReaderRange{.start = 0, .end = 1}),
                  std::runtime_error);
  {
    SpringReader range(range_unselected, SpringReaderLane::Reads, 1,
                       spring::SpringReaderRange{.start = 0, .end = 1});
    ReadRecord record;
    CHECK(range.next(record));
    CHECK_FALSE(range.next(record));
  }
  auto unindexed_members = members;
  unindexed_members.erase(std::string(spring::kArchiveIndexName));
  auto unindexed_sources = memory_tar_sources(unindexed_members);
  spring::append_integrity_manifest_to_sources(unindexed_sources);
  spring::create_tar_archive_from_sources(unindexed, unindexed_sources);
  CHECK_THROWS_AS(SpringReader(unindexed, SpringReaderLane::Reads, 1,
                               spring::SpringReaderRange{.start = 0, .end = 1}),
                  std::runtime_error);
  {
    SpringReader sequential(unindexed, 1);
    ReadRecord record;
    CHECK(sequential.next(record));
  }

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
  {
    SpringReader full(archive, SpringReaderLane::Read3, 1);
    SpringReader range(archive, SpringReaderLane::Read3, 1,
                       spring::SpringReaderRange{.start = 2, .end = 4});
    ReadRecord expected;
    ReadRecord actual;
    for (int i = 0; i < 4; ++i) {
      REQUIRE(full.next(expected));
      if (i >= 2) {
        REQUIRE(range.next(actual));
        CHECK(actual.id == expected.id);
        CHECK(actual.sequence == expected.sequence);
        CHECK(actual.quality == expected.quality);
      }
    }
    CHECK_FALSE(range.next(actual));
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
