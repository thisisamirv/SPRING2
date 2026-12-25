#include "integration_test_support.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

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

constexpr int kAtacLikeRecords = 10000;
constexpr int kGroupedAtacRecords = 2000;
constexpr int kGroupedRnaTransformRecords = 1000;
constexpr int kGroupedRnaAlignmentRecords = 5000;

auto paired_fastq_records(const std::array<std::string, 2> &paths)
    -> std::vector<std::string> {
  std::ifstream r1(paths.at(0), std::ios::binary);
  std::ifstream r2(paths.at(1), std::ios::binary);
  REQUIRE(r1.is_open());
  REQUIRE(r2.is_open());
  std::vector<std::string> records;
  std::array<std::string, 4> first;
  std::array<std::string, 4> second;
  while (std::getline(r1, first.at(0))) {
    REQUIRE(static_cast<bool>(std::getline(r2, second.at(0))));
    for (size_t i = 1; i < first.size(); ++i) {
      REQUIRE(static_cast<bool>(std::getline(r1, first.at(i))));
      REQUIRE(static_cast<bool>(std::getline(r2, second.at(i))));
    }
    records.push_back(first.at(0) + "\n" + first.at(1) + "\n" + first.at(3) +
                      "\n" + second.at(0) + "\n" + second.at(1) + "\n" +
                      second.at(3));
  }
  CHECK_FALSE(static_cast<bool>(std::getline(r2, second.at(0))));
  std::ranges::sort(records);
  return records;
}

void check_rna_transform(const std::array<std::string, 3> &paths,
                         const std::vector<std::string> &expected,
                         const std::string &assay, bool preserve_order,
                         bool disk_route) {
  const auto &dir = paths.at(0);
  const auto &r1 = paths.at(1);
  const auto &r2 = paths.at(2);
  const std::string case_name = assay +
                                (preserve_order ? "_ordered" : "_reordered") +
                                (disk_route ? "_disk" : "_memory");
  std::string prefix = dir + "/";
  prefix += case_name;
  const std::string archive = prefix + ".sp";
  const std::string out1 = prefix + "_out1.fastq";
  const std::string out2 = prefix + "_out2.fastq";
  const std::string preview = prefix + "_preview.json";
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(archive) + " -t 2 -y " + assay +
             (preserve_order ? "" : " --strip o") +
             (disk_route ? " --compression-route disk" : ""));
  REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                        q(preview) + " 2>&1") == 0);
  CHECK(read_file_binary(preview).find("\"poly_at_stripped\": true") !=
        std::string::npos);
  if (assay == "sc-rna") {
    CHECK(read_file_binary(preview).find("\"extracted\": true") !=
          std::string::npos);
  }
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(out1) + " " +
             q(out2) + " -t 1");
  CHECK(paired_fastq_records({out1, out2}) == expected);
  if (preserve_order) {
    check_bytes_equal(read_file_binary(out1), read_file_binary(r1), "R1");
    check_bytes_equal(read_file_binary(out2), read_file_binary(r2), "R2");
  }
}

TEST_CASE("RNA and sc-RNA transforms preserve paired records in both orders") {
  const std::string dir = "rna_activation_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = dir + "/i1.fastq",
      .i2_path = dir + "/i2.fastq",
      .num_records = kGroupedRnaTransformRecords,
  });
  const auto expected = paired_fastq_records({r1, r2});
  for (const std::string assay : {"rna", "sc-rna"}) {
    for (const bool preserve_order : {true, false}) {
      for (const bool disk_route : {false, true}) {
        check_rna_transform({dir, r1, r2}, expected, assay, preserve_order,
                            disk_route);
      }
    }
  }
  fs::remove_all(dir);
}

TEST_CASE("ATAC adapter stripping round-trips and is recorded") {
  const std::string test_dir = "atac_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_atac = test_dir + "/test_atac.sp";
  const std::string output_fastq = test_dir + "/roundtrip.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_atac_like_fastq(input_fastq, kAtacLikeRecords);

  const std::string compress_atac_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(archive_atac) +
      " -t 1 -y atac --compression-route disk";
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

TEST_CASE("Sparse ATAC read-through is stripped losslessly") {
  const std::string test_dir = "sparse_atac_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_atac = test_dir + "/test_atac.sp";
  const std::string output_fastq = test_dir + "/roundtrip.fastq";
  const std::string preview_log = test_dir + "/preview.log";

  create_sparse_atac_like_fastq(input_fastq, kAtacLikeRecords);

  const std::string compress_atac_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(archive_atac) +
      " -t 1 -y atac --compression-route disk";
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
      .num_records = kGroupedRnaTransformRecords,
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

// Assertion macros contribute most of this end-to-end test's complexity.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
TEST_CASE("Grouped sc-RNA compression keeps lanes aligned without order") {
  const std::string dir = "grouped_sc_rna_unordered_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string i1 = dir + "/i1.fastq";
  const std::string i2 = dir + "/i2.fastq";
  const std::string archive = dir + "/test.sp";
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = i1,
      .i2_path = i2,
      .num_records = kGroupedRnaAlignmentRecords,
  });
  const std::array<std::string, 4> outputs{
      dir + "/out1.fastq",
      dir + "/out2.fastq",
      dir + "/outi1.fastq",
      dir + "/outi2.fastq",
  };
  for (const std::string route : {"memory", "disk"}) {
    run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) +
               " --I1 " + q(i1) + " --I2 " + q(i2) + " --strip o -o " +
               q(archive) + " -t 2 -y sc-rna --compression-route " + route +
               (route == "memory" ? " --audit" : ""));
    std::string cmd = spring_exe() + " -d -i " + q(archive) + " -o";
    for (const auto &output : outputs) {
      cmd.push_back(' ');
      cmd += q(output);
    }
    run_spring(cmd + " -t 2");
    std::array<std::ifstream, 4> streams;
    for (size_t i = 0; i < outputs.size(); ++i) {
      streams.at(i).open(outputs.at(i), std::ios::binary);
      REQUIRE(streams.at(i).is_open());
    }
    for (int i = 0; i < kGroupedRnaAlignmentRecords; ++i) {
      std::string expected;
      for (auto &stream : streams) {
        std::string header;
        std::string line;
        REQUIRE(static_cast<bool>(std::getline(stream, header)));
        const auto key = header.substr(0, header.find(' '));
        if (expected.empty()) {
          expected = key;
        } else {
          CHECK(key == expected);
        }
        for (int j = 0; j < 3; ++j) {
          REQUIRE(static_cast<bool>(std::getline(stream, line)));
        }
      }
    }
  }
  fs::remove_all(dir);
}

void write_bisulfite_reads(const std::array<std::string, 2> &paths,
                           bool prefer_c) {
  std::ofstream out1(paths.at(0));
  std::ofstream out2(paths.at(1));
  REQUIRE(out1.is_open());
  REQUIRE(out2.is_open());
  constexpr int record_count = 1000;
  for (int i = 0; i < record_count; ++i) {
    std::string seq1 = prefer_c ? "TTTTTTTTTTTTTTTG" : "AAAAAAAAAAAAAAAC";
    std::string seq2 = prefer_c ? "AAAAAAAGCCCCTTTT" : "TTTTTTTCGGGGAAAA";
    if (i % 7 == 0) {
      seq1.at(3) = 'N';
      seq2.at(4) = 'N';
    }
    out1 << "@read" << i << "/1\n"
         << seq1 << "\n+\n"
         << std::string(seq1.size(), 'I') << "\n";
    out2 << "@read" << i << "/2\n"
         << seq2 << "\n+\n"
         << std::string(seq2.size(), 'J') << "\n";
  }
}

TEST_CASE("Bisulfite transforms preserve mixed paired reads") {
  const std::string dir = "bisulfite_activation_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  for (const bool prefer_c : {true, false}) {
    write_bisulfite_reads({r1, r2}, prefer_c);
    const auto expected = paired_fastq_records({r1, r2});
    for (const std::string assay : {"bisulfite", "sc-bisulfite"}) {
      for (const bool preserve_order : {true, false}) {
        const std::string archive = dir + "/test.sp";
        const std::string out1 = dir + "/out1.fastq";
        const std::string out2 = dir + "/out2.fastq";
        run_spring(
            spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
            q(archive) + " -t 1 -y " + assay +
            (preserve_order ? "" : " --strip o --compression-route disk"));
        run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(out1) +
                   " " + q(out2) + " -t 1");
        CHECK(paired_fastq_records({out1, out2}) == expected);
        if (preserve_order) {
          check_bytes_equal(read_file_binary(out1), read_file_binary(r1), "R1");
          check_bytes_equal(read_file_binary(out2), read_file_binary(r2), "R2");
        }
      }
    }
  }
  fs::remove_all(dir);
}

TEST_CASE("sc-RNA rejects reads no longer than the barcode prefix") {
  const std::string dir = "scrna_short_cb_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  {
    std::ofstream out(input);
    REQUIRE(out.is_open());
    constexpr int record_count = 1000;
    for (int i = 0; i < record_count; ++i) {
      out << "@read" << i << "\nACGTACGTACGTACGT\n+\nIIIIIIIIIIIIIIII\n";
    }
  }
  const std::string log = dir + "/error.log";
  CHECK(system_status(spring_exe() + " -c --R1 " + q(input) + " -o " +
                      q(dir + "/test.sp") + " -t 1 -y sc-rna > " + q(log) +
                      " 2>&1") != 0);
  CHECK(read_file_binary(log).find(
            "CB prefix stripping requires all R1 reads to be longer than 16") !=
        std::string::npos);
  fs::remove_all(dir);
}

TEST_CASE("RNA transforms respect lossy and stripped quality modes") {
  const std::string dir = "rna_quality_activation_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = dir + "/i1.fastq",
      .i2_path = dir + "/i2.fastq",
      .num_records = kGroupedRnaTransformRecords,
  });
  for (const std::string quality :
       {"-q ill_bin", "-q binary 30 40 10", "--strip q"}) {
    std::string baseline1;
    std::string baseline2;
    for (const std::string assay : {"dna", "rna", "sc-rna"}) {
      const std::string archive = dir + "/test.sp";
      const std::string out1 = dir + "/out1.fastq";
      const std::string out2 = dir + "/out2.fastq";
      std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1) + " --R2 " +
                                 q(r2) + " -o " + q(archive) + " -t 1 -y " +
                                 assay;
      compress_cmd += ' ';
      compress_cmd += quality;
      run_spring(compress_cmd);
      run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(out1) +
                 " " + q(out2) + " -t 1");
      if (assay == "dna") {
        baseline1 = read_file_binary(out1);
        baseline2 = read_file_binary(out2);
      } else {
        check_bytes_equal(read_file_binary(out1), baseline1, "R1 quality mode");
        check_bytes_equal(read_file_binary(out2), baseline2, "R2 quality mode");
      }
    }
    std::vector<std::string> without_quality;
    for (const std::string assay : {"dna", "sc-rna"}) {
      const std::string archive = dir + "/test.sp";
      const std::string out1 = dir + "/out1.fastq";
      const std::string out2 = dir + "/out2.fastq";
      run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) +
                 " -o " + q(archive) + " -t 1 -y " + assay +
                 " --strip oq --compression-route disk");
      run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(out1) +
                 " " + q(out2) + " -t 1");
      if (assay == "dna") {
        without_quality = paired_fastq_records({out1, out2});
      } else {
        CHECK(paired_fastq_records({out1, out2}) == without_quality);
      }
    }
  }
  fs::remove_all(dir);
}

} // namespace
