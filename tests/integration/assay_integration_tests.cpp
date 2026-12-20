#include "integration_test_support.h"
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using integration_test_support::check_bytes_equal;
using integration_test_support::create_atac_like_fastq;
using integration_test_support::create_dummy_fastq;
using integration_test_support::create_grouped_sc_rna_like_fastqs;
using integration_test_support::create_sparse_atac_like_fastq;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::run_spring;
using integration_test_support::spring_exe;
using integration_test_support::system_status;

namespace {

constexpr int kAtacLikeRecords = 50000;
constexpr int kGroupedAtacRecords = 2000;
constexpr int kGroupedRnaRecords = 5000;

TEST_CASE("ATAC adapter stripping round-trips and is recorded") {
  const std::string test_dir = "atac_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_atac = test_dir + "/test_atac.sp";
  const std::string output_fastq = test_dir + "/roundtrip.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_atac_like_fastq(input_fastq, kAtacLikeRecords);

  const std::string compress_atac_cmd = spring_exe() + " -c --R1 " +
                                        q(input_fastq) + " -o " +
                                        q(archive_atac) + " -t 1 -y atac";
  const std::string decompress_atac_cmd = spring_exe() + " -d -i " +
                                          q(archive_atac) + " -o " +
                                          q(output_fastq) + " -t 1";
  const std::string preview_cmd = spring_exe() + " -p " + q(archive_atac) +
                                  " > " + q(preview_log) + " 2>&1";

  run_spring(compress_atac_cmd);
  run_spring(decompress_atac_cmd);
  REQUIRE(system_status(preview_cmd) == 0);

  {
    std::ifstream preview_in(preview_log, std::ios::binary);
    REQUIRE(preview_in.is_open());
    const std::string preview_output(
        (std::istreambuf_iterator<char>(preview_in)),
        std::istreambuf_iterator<char>());
    CHECK(
        preview_output.find(
            "ATAC Adapters:     Stripped terminal Tn5/Nextera read-through") !=
        std::string::npos);
  }
  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "ATAC round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Sparse ATAC read-through keeps adapter stripping disabled") {
  const std::string test_dir = "sparse_atac_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_atac = test_dir + "/test_atac.sp";
  const std::string output_fastq = test_dir + "/roundtrip.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_sparse_atac_like_fastq(input_fastq, kAtacLikeRecords);

  const std::string compress_atac_cmd = spring_exe() + " -c --R1 " +
                                        q(input_fastq) + " -o " +
                                        q(archive_atac) + " -t 1 -y atac";
  const std::string decompress_atac_cmd = spring_exe() + " -d -i " +
                                          q(archive_atac) + " -o " +
                                          q(output_fastq) + " -t 1";
  const std::string preview_cmd = spring_exe() + " -p " + q(archive_atac) +
                                  " > " + q(preview_log) + " 2>&1";

  run_spring(compress_atac_cmd);
  run_spring(decompress_atac_cmd);
  REQUIRE(system_status(preview_cmd) == 0);

  {
    std::ifstream preview_in(preview_log, std::ios::binary);
    REQUIRE(preview_in.is_open());
    const std::string preview_output(
        (std::istreambuf_iterator<char>(preview_in)),
        std::istreambuf_iterator<char>());
    CHECK(
        preview_output.find(
            "ATAC Adapters:     Stripped terminal Tn5/Nextera read-through") ==
        std::string::npos);
  }

  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "sparse ATAC round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Grouped sc-ATAC auto mode round-trips with N-containing reads") {
  const std::string test_dir = "grouped_sc_atac_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string r3_fastq = test_dir + "/input_R3.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string archive_path = test_dir + "/grouped_auto.sp";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq";
  const std::string out_r3 = test_dir + "/roundtrip_R3.fastq";
  const std::string out_i1 = test_dir + "/roundtrip_I1.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_atac_like_fastq(r1_fastq, kGroupedAtacRecords);
  create_atac_like_fastq(r2_fastq, kGroupedAtacRecords);
  create_dummy_fastq(r3_fastq, kGroupedAtacRecords);
  create_dummy_fastq(i1_fastq, kGroupedAtacRecords);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " --R3 " +
                                   q(r3_fastq) + " --I1 " + q(i1_fastq) +
                                   " -o " + q(archive_path) + " -t 1 -y auto";
  const std::string decompress_cmd =
      spring_exe() + " -d -i " + q(archive_path) + " -o " + out_r1 + " " +
      out_r2 + " " + out_r3 + " " + out_i1 + " -t 1";
  const std::string preview_cmd = spring_exe() + " -p " + q(archive_path) +
                                  " > " + q(preview_log) + " 2>&1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);
  REQUIRE(system_status(preview_cmd) == 0);

  {
    std::ifstream preview_in(preview_log, std::ios::binary);
    REQUIRE(preview_in.is_open());
    const std::string preview_output(
        (std::istreambuf_iterator<char>(preview_in)),
        std::istreambuf_iterator<char>());
    CHECK(preview_output.find("Assay Type:        sc-atac") !=
          std::string::npos);
    CHECK(
        preview_output.find(
            "ATAC Adapters:     Stripped terminal Tn5/Nextera read-through") !=
        std::string::npos);
  }

  for (const auto &[original_path, restored_path] : {
           std::pair{r1_fastq, out_r1},
           std::pair{r2_fastq, out_r2},
           std::pair{r3_fastq, out_r3},
           std::pair{i1_fastq, out_i1},
       }) {
    check_bytes_equal(read_file_binary(restored_path),
                      read_file_binary(original_path),
                      "sc-ATAC lane round-trip");
  }

  fs::remove_all(test_dir);
}

TEST_CASE("Grouped sc-RNA index IDs are reconstructed from I1/I2 reads") {
  const std::string test_dir = "grouped_sc_rna_index_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string i2_fastq = test_dir + "/input_I2.fastq";
  const std::string archive_auto = test_dir + "/grouped_sc_rna_auto.sp";
  const std::string archive_dna = test_dir + "/grouped_sc_rna_dna.sp";
  const std::string auto_extract_dir = test_dir + "/auto_extract";
  const std::string dna_extract_dir = test_dir + "/dna_extract";
  const std::string auto_index_extract_dir = test_dir + "/auto_index_extract";
  const std::string dna_index_extract_dir = test_dir + "/dna_index_extract";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq";
  const std::string out_i1 = test_dir + "/roundtrip_I1.fastq";
  const std::string out_i2 = test_dir + "/roundtrip_I2.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1_fastq,
      .r2_path = r2_fastq,
      .i1_path = i1_fastq,
      .i2_path = i2_fastq,
      .num_records = kGroupedRnaRecords,
  });

  const std::string compress_auto_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --I1 " + q(i1_fastq) + " --I2 " + q(i2_fastq) + " -o " +
      q(archive_auto) + " -t 1 -y sc-rna";
  const std::string compress_dna_cmd =
      spring_exe() + " -c --R1 " + q(r1_fastq) + " --R2 " + q(r2_fastq) +
      " --I1 " + q(i1_fastq) + " --I2 " + q(i2_fastq) + " -o " +
      q(archive_dna) + " -t 1 -y dna";
  const std::string decompress_auto_cmd =
      spring_exe() + " -d -i " + q(archive_auto) + " -o " + out_r1 + " " +
      out_r2 + " " + out_i1 + " " + out_i2 + " -t 1";
  const std::string preview_cmd = spring_exe() + " -p " + q(archive_auto) +
                                  " > " + q(preview_log) + " 2>&1";

  run_spring(compress_auto_cmd);
  run_spring(compress_dna_cmd);
  run_spring(decompress_auto_cmd);
  REQUIRE(system_status(preview_cmd) == 0);

  fs::create_directories(auto_extract_dir);
  fs::create_directories(dna_extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_auto) + " -C " +
                        q(auto_extract_dir)) == 0);
  REQUIRE(system_status("tar -xf " + q(archive_dna) + " -C " +
                        q(dna_extract_dir)) == 0);
  fs::create_directories(auto_index_extract_dir);
  fs::create_directories(dna_index_extract_dir);
  REQUIRE(system_status("tar -xf " + q(auto_extract_dir + "/index_group.sp") +
                        " -C " + q(auto_index_extract_dir)) == 0);
  REQUIRE(system_status("tar -xf " + q(dna_extract_dir + "/index_group.sp") +
                        " -C " + q(dna_index_extract_dir)) == 0);

  CHECK(fs::file_size(auto_index_extract_dir + "/id_1.0") <
        fs::file_size(dna_index_extract_dir + "/id_1.0"));

  {
    std::ifstream preview_in(preview_log, std::ios::binary);
    REQUIRE(preview_in.is_open());
    const std::string preview_output(
        (std::istreambuf_iterator<char>(preview_in)),
        std::istreambuf_iterator<char>());
    CHECK(preview_output.find("Index IDs:         Reconstructed trailing I1/I2 "
                              "token from index reads") != std::string::npos);
  }

  for (const auto &[original_path, restored_path] : {
           std::pair{r1_fastq, out_r1},
           std::pair{r2_fastq, out_r2},
           std::pair{i1_fastq, out_i1},
           std::pair{i2_fastq, out_i2},
       }) {
    check_bytes_equal(read_file_binary(restored_path),
                      read_file_binary(original_path),
                      "sc-RNA lane round-trip");
  }

  fs::remove_all(test_dir);
}

} // namespace
