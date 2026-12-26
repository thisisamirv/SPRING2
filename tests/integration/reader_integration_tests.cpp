#include "archive/fs_utils.h"
#include "archive/integrity_utils.h"
#include "common/params.h"
#include "common/progress.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "integration_test_support.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <ios>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using integration_test_support::create_dummy_fastq;
using integration_test_support::q;
using integration_test_support::run_spring;
using integration_test_support::spring_exe;
using spring::compression_params;
using spring::lossless_digest_check;
using spring::read_compression_params;
using spring::read_files_from_tar_memory;
using spring::ReadRecord;
using spring::SpringReader;
using spring::SpringReaderLane;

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
  reader.get_digests(seq_crc.data(), qual_crc.data(), id_crc.data());
  CHECK(seq_crc.at(0) == cp.read_info.sequence_crc[0]);
  CHECK(qual_crc.at(0) == cp.read_info.quality_crc[0]);
  CHECK(id_crc.at(0) == cp.read_info.id_crc[0]);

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

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(input_fastq) << " -o "
               << q(archive_spring) << " -t 1";
  run_spring(compress_cmd.str());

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

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(r1_fastq) << " --R2 "
               << q(r2_fastq) << " --R3 " << q(r3_fastq) << " --I1 "
               << q(i1_fastq) << " -o " << q(archive_path) << " -t 1";
  run_spring(compress_cmd.str());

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

  fs::remove_all(test_dir);
}

TEST_CASE("SpringReader rejects missing grouped lanes") {
  const std::string test_dir = "reader_grouped_missing_lane_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_only.sp";

  create_dummy_fastq(r1_fastq, 40);
  create_dummy_fastq(r2_fastq, 40);

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(r1_fastq) << " --R2 "
               << q(r2_fastq) << " -o " << q(archive_path) << " -t 1";
  run_spring(compress_cmd.str());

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
  const std::string test_dir = "reader_progress_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/progress.sp";
  create_dummy_fastq(input_fastq, 100);
  run_spring(spring_exe() + " -c --R1 " + q(input_fastq) + " -o " +
             q(archive_path) + " -t 1");

  spring::Logger::set_level(spring::log_level::quiet);
  std::ostringstream rendered;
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
  CHECK(records_read == 100);
  CHECK(rendered.str().empty());

  fs::remove_all(test_dir);
}

} // namespace
