#include "app/command_api.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_audit.h"
#include "common/io_utils.h"
#include "decompression/archive_stream_reader.h"
#include "integration_test_support.h"
#include "test_environment.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using integration_test_support::asset_path;
using integration_test_support::check_bytes_equal;
using integration_test_support::corrupt_sequence_digest;
using integration_test_support::create_custom_fastq;
using integration_test_support::create_custom_paired_fastqs;
using integration_test_support::create_dummy_fastq;
using integration_test_support::create_tar_with_entry;
using integration_test_support::kIntegrityRecords;
using integration_test_support::memory_tar_sources;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::read_gzip_file_binary;
using integration_test_support::run_spring;
using integration_test_support::ScopedEnvVar;
using integration_test_support::spring_exe;
using integration_test_support::system_status;
using spring::ArchiveAuditStatus;
using spring::decompress;
using spring::extract_tar_archive;
using spring::report_archive_audit;
using spring::SpringReader;

namespace {

constexpr std::uintmax_t kMinimumMetadataBytesForTruncation = 16;
constexpr int kLongReadFixtureRecords = 128;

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
  REQUIRE(cp_size > kMinimumMetadataBytesForTruncation);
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
  create_custom_fastq(long_input_fastq, kLongReadFixtureRecords, false, false,
                      kLongReadLength);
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
  create_custom_fastq(input_fastq, kLongReadFixtureRecords, false, false,
                      kCorruptLongReadLength);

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
  REQUIRE(cp_size > kMinimumMetadataBytesForTruncation);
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

TEST_CASE("Grouped audit skips missing record digests but detects mismatches") {
  const std::string dir = "grouped_audit_missing_digests_test_tmp";
  fs::create_directories(dir);
  const std::string archive = dir + "/grouped.sp";
  const std::string modern =
      test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  const std::string legacy =
      test_support::mint_asset_path("legacy/se_fasta.spring");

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

} // namespace
