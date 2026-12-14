#include "integration_test_support.h"

#include "common/fs_utils.h"
#include "decompress/archive_stream_reader.h"
#include "workflow/workflow_api.h"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace spring;
using namespace integration_test_support;

namespace {

TEST_CASE("Archive Integrity Verification Test") {
  std::string test_dir = "integrity_test_tmp";
  fs::create_directories(test_dir);

  std::string input_fastq = test_dir + "/input.fastq";
  std::string archive_sp = test_dir + "/test.sp";

  create_dummy_fastq(input_fastq, 100);

  std::string compress_cmd = spring_exe() + " -c -a --R1 " + q(input_fastq) +
                             " -o " + q(archive_sp) + " -t 1";
  run_spring(compress_cmd);

  const std::string spring2_path = spring_exe();
  std::string audit_cmd = spring2_path + " -p -a " + q(archive_sp);
  run_spring(audit_cmd);

  std::string corrupt_dir = test_dir + "/corrupt_work";
  fs::create_directories(corrupt_dir);
  REQUIRE(system_status("tar -xf " + q(archive_sp) + " -C " + q(corrupt_dir)) ==
          0);

  const fs::path cp_path = fs::path(corrupt_dir) / "cp.bin";
  REQUIRE(fs::exists(cp_path));
  const auto cp_size = fs::file_size(cp_path);
  REQUIRE(cp_size > 16);
  fs::resize_file(cp_path, cp_size / 2);

  std::string corrupted_sp = test_dir + "/corrupted.sp";
  std::string retar_cmd = "cd " + q(corrupt_dir) + " && tar -cf " +
                          q(fs::absolute(corrupted_sp).string()) + " *";
  REQUIRE(system_status(retar_cmd) == 0);

  std::string audit_log = test_dir + "/corrupt_audit.log";
  std::string audit_corrupt_cmd = spring2_path + " -p -a " + q(corrupted_sp) +
                                  " > " + q(audit_log) + " 2>&1";
  int ret = system_status(audit_corrupt_cmd);

  bool audit_detected_corruption = (ret != 0);
  if (!audit_detected_corruption) {
    REQUIRE(fs::exists(audit_log));
    std::ifstream ifs(audit_log, std::ios::binary);
    REQUIRE(ifs.is_open());
    std::string output((std::istreambuf_iterator<char>(ifs)),
                       std::istreambuf_iterator<char>());
    REQUIRE(!output.empty());
    audit_detected_corruption =
        output.find("Original Input 1:  input.fastq") == std::string::npos;
  }
  CHECK(audit_detected_corruption);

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
  create_custom_fastq(input_fastq, 1000, false, false, 150);
  run_spring(spring_exe() + " -c --R1 " + q(input_fastq) + " -o " +
             q(archive_path) + " -t 4 --assay dna -q lossless");
  create_custom_fastq(long_input_fastq, 128, false, false, 700);
  run_spring(spring_exe() + " -c --R1 " + q(long_input_fastq) + " -o " +
             long_archive_path + " -t 4 --assay dna -q lossless");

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

  create_tar_with_entry(archive_path, outside_path, "blocked");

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

  create_custom_fastq(input_fastq, 128, false, false, 700);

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

  create_dummy_fastq(input_fastq, 200);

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

  create_dummy_fastq(r1_fastq, 180);
  create_dummy_fastq(r2_fastq, 180);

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

  create_dummy_fastq(input_fastq, 160);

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
