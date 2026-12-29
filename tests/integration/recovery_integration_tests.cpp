#include "common/params.h"
#include "compression/bgzf.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/workflow/grouped_lane_recovery.h"
#include "integration_test_support.h"
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using integration_test_support::check_bytes_equal;
using integration_test_support::read_file_binary;
using integration_test_support::read_gzip_file_binary;

namespace {

TEST_CASE("Grouped recovery partitions large ID indexes on disk") {
  const std::string dir = "grouped_recovery_partition_test_tmp";
  fs::create_directories(dir);
  const std::string primary = dir + "/primary.fastq";
  const std::string lane_path = dir + "/lane.fastq";
  constexpr int record_count = 2150;
  constexpr std::size_t kIdPrefixLength = 16000;
  const std::string prefix(kIdPrefixLength, 'A');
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
  constexpr std::size_t kBgzfHeaderSize = 18;
  REQUIRE(compressed.size() >= kBgzfHeaderSize);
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
  const auto write_record = [](const std::string &path,
                               const std::string &read_id) {
    std::ofstream out(path, std::ios::binary);
    out << "@" << read_id << "\nA\n+\nI\n";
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

} // namespace
