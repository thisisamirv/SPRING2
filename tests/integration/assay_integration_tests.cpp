#include "archive/fs_utils.h"
#include "archive/tar_utils.h"
#include "common/io_utils.h"
#include "common/params.h"
#include "decompression/archive_stream_reader.h"
#include "integration_test_support.h"
#include "rna_stream_codecs.h"
#include "stream_reordering.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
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

enum class MatrixFormat { fastq, fasta };
enum class MatrixQualityMode {
  lossless,
  ill_bin,
  binary,
  strip_quality,
  strip_order
};
enum class MatrixLayout { single, paired, grouped };

struct PairwiseMatrixCase {
  const char *name;
  MatrixFormat format;
  MatrixQualityMode quality_mode;
  const char *route;
  bool long_reads;
  MatrixLayout layout;
};

void create_matrix_lane(const std::string &path, MatrixFormat format, int lane,
                        int read_length) {
  std::ofstream output(path, std::ios::binary);
  REQUIRE(output.is_open());
  static constexpr std::string_view kBases = "ACGT";
  for (int record = 0; record < 4; ++record) {
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_length));
    for (int position = 0; position < read_length; ++position) {
      const auto base_index =
          static_cast<std::size_t>(record * 7 + lane * 3 + position * 5);
      sequence.push_back(kBases.at(base_index % kBases.size()));
    }

    if (format == MatrixFormat::fasta) {
      output << ">pairwise_" << record << '\n' << sequence << '\n';
    } else {
      output << "@pairwise_" << record << '\n'
             << sequence << "\n+\n"
             << std::string(static_cast<std::size_t>(read_length), 'I') << '\n';
    }
  }
}

auto matrix_records(const std::string &path, MatrixFormat format,
                    bool ignore_quality) -> std::vector<std::string> {
  std::ifstream input(path, std::ios::binary);
  REQUIRE(input.is_open());
  std::vector<std::string> records;
  if (format == MatrixFormat::fasta) {
    std::string line;
    std::string record;
    while (std::getline(input, line)) {
      if (!line.empty() && line.front() == '>') {
        if (!record.empty()) {
          records.push_back(std::move(record));
        }
        record = line;
      } else {
        record += '\n';
        record += line;
      }
    }
    if (!record.empty()) {
      records.push_back(std::move(record));
    }
    return records;
  }

  std::string id;
  std::string sequence;
  std::string separator;
  std::string quality;
  while (std::getline(input, id)) {
    REQUIRE(static_cast<bool>(std::getline(input, sequence)));
    REQUIRE(static_cast<bool>(std::getline(input, separator)));
    REQUIRE(static_cast<bool>(std::getline(input, quality)));
    std::string record = id + '\n' + sequence;
    if (!ignore_quality) {
      record += '\n';
      record += quality;
    }
    records.push_back(std::move(record));
  }
  return records;
}

auto paired_fastq_records(const std::array<std::string, 2> &paths,
                          bool binary_binned = false)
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
    if (binary_binned) {
      for (std::string *quality : {&first.at(3), &second.at(3)}) {
        std::ranges::replace(*quality, '5', '+');
        std::ranges::replace(*quality, 'D', 'I');
      }
    }
    records.push_back(first.at(0) + "\n" + first.at(1) + "\n" + first.at(3) +
                      "\n" + second.at(0) + "\n" + second.at(1) + "\n" +
                      second.at(3));
  }
  CHECK_FALSE(static_cast<bool>(std::getline(r2, second.at(0))));
  std::ranges::sort(records);
  return records;
}

auto paired_fasta_records(const std::array<std::string, 2> &paths)
    -> std::vector<std::string> {
  auto first = matrix_records(paths.at(0), MatrixFormat::fasta, true);
  auto second = matrix_records(paths.at(1), MatrixFormat::fasta, true);
  REQUIRE(first.size() == second.size());
  std::vector<std::string> records;
  for (size_t i = 0; i < first.size(); ++i) {
    for (std::string *record : {&first.at(i), &second.at(i)}) {
      record->erase(std::remove(record->begin(), record->end(), '\r'),
                    record->end());
      const auto header_end = record->find('\n');
      REQUIRE(header_end != std::string::npos);
      record->erase(std::remove(record->begin() +
                                    static_cast<std::ptrdiff_t>(header_end + 1),
                                record->end(), '\n'),
                    record->end());
    }
    records.push_back(first.at(i) + "\n" + second.at(i));
  }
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

TEST_CASE("Grouped RNA tails preserve all lane associations") {
  struct Case {
    bool fasta;
    bool long_reads;
    bool ordered;
    bool binary_quality;
    bool automatic_assay;
    unsigned secondary_mask;
    const char *route;
  };
  constexpr std::array cases{
      Case{false, false, true, false, false, 7, "memory"},
      Case{false, false, false, true, false, 7, "disk"},
      Case{true, true, true, false, false, 7, "disk"},
      Case{false, true, false, false, false, 7, "memory"},
      Case{false, false, true, false, false, 1, "memory"},
      Case{false, false, true, false, false, 6, "memory"},
      Case{false, false, true, false, false, 0, "memory"},
      Case{false, false, true, false, true, 7, "memory"},
  };
  constexpr std::array<const char *, 5> lane_options{"--R1", "--R2", "--R3",
                                                     "--I1", "--I2"};
  constexpr int record_count = 60;
  const std::string root = "grouped_rna_tail_test_tmp";
  fs::create_directories(root);
  for (size_t case_index = 0; case_index < cases.size(); ++case_index) {
    CAPTURE(case_index);
    const auto &test = cases.at(case_index);
    const std::string prefix = root + "/" + std::to_string(case_index);
    const std::string ext = test.fasta ? ".fasta" : ".fastq";
    std::array<std::string, 5> inputs;
    std::array<std::string, 5> outputs;
    std::string compress_command = spring_exe() + " -c";
    for (size_t lane = 0; lane < inputs.size(); ++lane) {
      inputs.at(lane) = prefix + "_in" + std::to_string(lane) + ext;
      outputs.at(lane) = prefix + "_out" + std::to_string(lane) + ext;
      std::ofstream out(inputs.at(lane), std::ios::binary);
      REQUIRE(out.is_open());
      for (int record = 0; record < record_count; ++record) {
        std::string sequence = "GCTC";
        for (int shift = 0; shift < 6; ++shift) {
          sequence += "ACGT"[(record >> (2 * shift)) & 3];
        }
        for (int i = 0; i < (test.long_reads ? 150 : 20); ++i) {
          sequence += lane % 2 == 0 ? "GCTC" : "CGAG";
        }
        if ((lane >= 2 && (test.secondary_mask & (1U << (lane - 2))) != 0) ||
            test.automatic_assay) {
          sequence += std::string(25 + lane, lane % 2 == 0 ? 'A' : 'T');
        }
        if (record == 1) {
          sequence.at(2) = 'N';
        }
        if (test.fasta) {
          out << ">duplicate\n" << sequence << '\n';
        } else {
          std::string quality(sequence.size(), 'D');
          for (size_t i = 0; i < quality.size(); i += 2) {
            quality.at(i) = '5';
          }
          out << "@duplicate\n" << sequence << "\n+\n" << quality << '\n';
        }
      }
      out.close();
      compress_command +=
          " " + std::string(lane_options.at(lane)) + " " + q(inputs.at(lane));
    }
    const std::string archive = prefix + ".sp";
    compress_command += " -o " + q(archive) + " -t 2 -y " +
                        (test.automatic_assay ? "auto" : "rna") +
                        " --compression-route " + test.route;
    if (!test.ordered) {
      compress_command += " --strip oi";
    }
    if (test.binary_quality) {
      compress_command += " -q binary 30 40 10";
    }
    run_spring(compress_command);
    const std::string preview = prefix + "_preview.json";
    REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                          q(preview) + " 2>&1") == 0);
    const std::string preview_text = read_file_binary(preview);
    CHECK((preview_text.find("\"poly_at_stripped\": true") !=
           std::string::npos) ==
          (test.automatic_assay || test.secondary_mask != 0));
    if (test.automatic_assay) {
      CHECK(preview_text.find("\"type\": \"sc-rna\"") != std::string::npos);
    }

    const std::string tail1 =
        test.long_reads ? "rna_tail_1.0.bsc" : "tail_inferred_1.bin.bsc";
    const std::string tail2 =
        test.long_reads ? "rna_tail_2.0.bsc" : "tail_inferred_2.bin.bsc";
    const auto members = spring::read_files_from_nested_tars(
        archive, {},
        {{"reads_group.sp", {tail1}},
         {"read3_group.sp", {tail1}},
         {"index_group.sp", {tail1, tail2}}});
    CHECK(members.contains("read3_group.sp/" + tail1) ==
          (!test.automatic_assay && (test.secondary_mask & 1U) != 0));
    CHECK(members.contains("index_group.sp/" + tail1) ==
          (!test.automatic_assay && (test.secondary_mask & 6U) != 0));
    CHECK(members.contains("index_group.sp/" + tail2) ==
          (!test.automatic_assay && (test.secondary_mask & 6U) != 0));
    CHECK(members.contains("reads_group.sp/" + tail1) == test.automatic_assay);

    std::string decompress_command =
        spring_exe() + " -d -i " + q(archive) + " -o";
    for (const auto &output : outputs) {
      decompress_command += " " + q(output);
    }
    run_spring(decompress_command + " -t 2");
    std::array<std::vector<std::string>, 5> expected;
    std::array<std::vector<std::string>, 5> actual;
    for (size_t lane = 0; lane < inputs.size(); ++lane) {
      expected.at(lane) = matrix_records(
          inputs.at(lane),
          test.fasta ? MatrixFormat::fasta : MatrixFormat::fastq, false);
      actual.at(lane) = matrix_records(
          outputs.at(lane),
          test.fasta ? MatrixFormat::fasta : MatrixFormat::fastq, false);
      REQUIRE(expected.at(lane).size() == record_count);
      REQUIRE(actual.at(lane).size() == record_count);
      for (auto *records : {&expected.at(lane), &actual.at(lane)}) {
        for (auto &record : *records) {
          record.erase(0, record.find('\n') + 1);
        }
      }
      if (test.binary_quality) {
        for (auto &record : expected.at(lane)) {
          const auto quality_start = record.find('\n');
          REQUIRE(quality_start != std::string::npos);
          std::replace(record.begin() +
                           static_cast<std::ptrdiff_t>(quality_start + 1),
                       record.end(), '5', '+');
          std::replace(record.begin() +
                           static_cast<std::ptrdiff_t>(quality_start + 1),
                       record.end(), 'D', 'I');
        }
      }
      if (test.ordered && !test.binary_quality) {
        check_bytes_equal(read_file_binary(outputs.at(lane)),
                          read_file_binary(inputs.at(lane)), "RNA lane");
      }
    }
    std::vector<std::string> expected_groups;
    std::vector<std::string> actual_groups;
    for (int record = 0; record < record_count; ++record) {
      std::string expected_group;
      std::string actual_group;
      for (size_t lane = 0; lane < inputs.size(); ++lane) {
        expected_group += expected.at(lane).at(record) + '\n';
        actual_group += actual.at(lane).at(record) + '\n';
      }
      expected_groups.push_back(std::move(expected_group));
      actual_groups.push_back(std::move(actual_group));
    }
    if (!test.ordered) {
      std::ranges::sort(expected_groups);
      std::ranges::sort(actual_groups);
    }
    CHECK(actual_groups == expected_groups);
  }
  fs::remove_all(root);
}

TEST_CASE("RNA FASTA tails round-trip with layout and mate associations") {
  const std::string dir = "rna_fasta_tail_test_tmp";
  fs::create_directories(dir);
  const std::array<std::string, 2> inputs{dir + "/r1.fasta", dir + "/r2.fasta"};
  for (size_t lane = 0; lane < inputs.size(); ++lane) {
    std::ofstream out(inputs.at(lane), std::ios::binary);
    REQUIRE(out.is_open());
    for (int i = 0; i < 100; ++i) {
      std::string sequence = "GCTAGCTAGCTAGCTAGCTAGCTAGCTAGC";
      sequence.at(static_cast<size_t>(i % 20)) =
          std::string_view("CGT").at(static_cast<size_t>((i / 20) % 3));
      sequence += std::string(25 + i % 5, lane == 0 ? 'A' : 'T');
      if (i == 1) {
        sequence.at(4) = 'N';
      } else if (i == 2) {
        sequence = std::string(40, 'A');
      } else if (i == 3) {
        sequence = "GCTAGC" + std::string(20, 'T');
      }
      out << ">read" << i << '\n';
      if (i % 2 == 0) {
        out << sequence.substr(0, 10) << '\n'
            << sequence.substr(10, 15) << '\n'
            << sequence.substr(25) << '\n';
      } else {
        out << sequence << '\n';
      }
    }
  }

  const auto expected = paired_fasta_records(inputs);
  for (const bool ordered : {true, false}) {
    for (const std::string route : {"memory", "disk"}) {
      CAPTURE(ordered);
      CAPTURE(route);
      const std::string prefix =
          dir + "/" + route + (ordered ? "_ordered" : "_unordered");
      const std::string archive = prefix + ".sp";
      const std::string preview = prefix + ".json";
      const std::array<std::string, 2> outputs{prefix + "_r1.fasta",
                                               prefix + "_r2.fasta"};
      run_spring(spring_exe() + " -c --R1 " + q(inputs.at(0)) + " --R2 " +
                 q(inputs.at(1)) + " -o " + q(archive) +
                 " -t 2 -y rna --compression-route " + route +
                 (ordered ? "" : " --strip o"));
      REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                            q(preview) + " 2>&1") == 0);
      CHECK(read_file_binary(preview).find("\"poly_at_stripped\": true") !=
            std::string::npos);
      if (ordered) {
        const auto tails = spring::read_files_from_tar_memory(
            archive, {"tail_sparse_1.bin.bsc", "tail_sparse_2.bin.bsc"});
        for (size_t lane = 0; lane < inputs.size(); ++lane) {
          const std::string name =
              "tail_sparse_" + std::to_string(lane + 1) + ".bin.bsc";
          REQUIRE(tails.contains(name));
          const auto &compressed = tails.at(name);
          const auto decoded = spring::bsc_decompress_bytes(
              std::vector<char>(compressed.begin(), compressed.end()));
          const std::string bytes(decoded.begin(), decoded.end());
          size_t cursor = 0;
          auto read_uint = [&](unsigned count) {
            REQUIRE(cursor + count <= bytes.size());
            uint32_t value = 0;
            for (unsigned j = 0; j < count; ++j) {
              value |= static_cast<uint32_t>(
                           static_cast<unsigned char>(bytes.at(cursor++)))
                       << (8U * j);
            }
            return value;
          };
          CHECK(read_uint(4) == 5);
          std::array<bool, 100> seen{};
          for (unsigned group = 0; group < 5; ++group) {
            const uint32_t info = read_uint(2);
            const uint32_t count = read_uint(4);
            CHECK((info & 1U) == lane);
            for (uint32_t j = 0; j < count; ++j) {
              const uint32_t index = read_uint(4);
              REQUIRE(index < seen.size());
              CHECK_FALSE(seen.at(index));
              seen.at(index) = true;
              CHECK((info >> 1U) == 25U + index % 5U);
            }
          }
          for (size_t i = 0; i < seen.size(); ++i) {
            CHECK(seen.at(i) == !(i >= 1 && i <= 3));
          }
          CHECK(cursor == bytes.size());
        }
      }
      run_spring(spring_exe() + " -d -i " + q(archive) + " -o " +
                 q(outputs.at(0)) + " " + q(outputs.at(1)) + " -t 1");
      CHECK(paired_fasta_records(outputs) == expected);
      if (ordered) {
        for (size_t lane = 0; lane < inputs.size(); ++lane) {
          check_bytes_equal(read_file_binary(outputs.at(lane)),
                            read_file_binary(inputs.at(lane)), "FASTA lane");
        }
      }
    }
  }

  const std::string archive = dir + "/auto.sp";
  const std::string preview = dir + "/auto.json";
  const std::string output = dir + "/auto.fasta";
  run_spring(spring_exe() + " -c --R1 " + q(inputs.at(0)) + " -o " +
             q(archive) + " -t 1 --compression-route memory");
  REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                        q(preview) + " 2>&1") == 0);
  const std::string preview_text = read_file_binary(preview);
  CHECK(preview_text.find("\"type\": \"rna\"") != std::string::npos);
  CHECK(preview_text.find("\"poly_at_stripped\": true") != std::string::npos);
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output) +
             " -t 1");
  check_bytes_equal(read_file_binary(output), read_file_binary(inputs.at(0)),
                    "auto RNA FASTA");
  fs::remove_all(dir);
}

TEST_CASE("Long-read RNA tails round-trip in version 3 archives") {
  const std::string dir = "rna_long_tail_test_tmp";
  fs::create_directories(dir);
  struct Case {
    bool fasta;
    bool ordered;
    const char *route;
    const char *quality_option;
  };
  constexpr std::array cases{
      Case{false, true, "memory", ""},
      Case{false, false, "disk", "-q binary 30 40 10"},
      Case{false, true, "disk", "--strip q"},
      Case{true, true, "disk", ""},
      Case{true, false, "memory", ""},
  };
  for (size_t case_index = 0; case_index < cases.size(); ++case_index) {
    const auto &test = cases.at(case_index);
    CAPTURE(case_index);
    const std::string prefix = dir + "/" + std::to_string(case_index);
    const std::string ext = test.fasta ? ".fasta" : ".fastq";
    const std::array<std::string, 2> inputs{prefix + "_in1" + ext,
                                            prefix + "_in2" + ext};
    const std::array<std::string, 2> outputs{prefix + "_out1" + ext,
                                             prefix + "_out2" + ext};
    for (size_t lane = 0; lane < inputs.size(); ++lane) {
      std::ofstream out(inputs.at(lane), std::ios::binary);
      REQUIRE(out.is_open());
      for (int i = 0; i < 6; ++i) {
        std::string sequence;
        for (int j = 0; j < 150; ++j) {
          sequence += lane == 0 ? "GCTC" : "CGAG";
        }
        if (i == 0) {
          sequence += std::string(40000, lane == 0 ? 'A' : 'T');
        } else if (i == 1) {
          sequence += std::string(35, lane == 0 ? 'a' : 't');
        } else if (i == 2) {
          sequence.at(4) = 'N';
          sequence += std::string(30, 'A');
        } else if (i == 3) {
          sequence = std::string(600, 'A');
        } else if (i == 4) {
          sequence += std::string(20, 'T');
        } else {
          sequence += std::string(25, 'T');
        }
        if (test.fasta) {
          const std::string_view eol = i % 2 == 0 ? "\r\n" : "\n";
          out << ">read" << i << eol << sequence.substr(0, 100) << eol
              << sequence.substr(100);
          if (i != 5) {
            out << eol;
          }
        } else {
          out << "@read" << i << '\n';
          const bool binary_binned =
              std::string_view(test.quality_option) == "-q binary 30 40 10";
          std::string quality(sequence.size(), binary_binned ? 'D' : 'I');
          for (size_t j = 0; j < quality.size(); j += 2) {
            quality.at(j) = binary_binned ? '5' : '+';
          }
          out << sequence << "\n+\n" << quality << '\n';
        }
      }
    }

    const std::string archive = prefix + ".sp";
    const std::string preview = prefix + ".json";
    run_spring(spring_exe() + " -c --R1 " + q(inputs.at(0)) + " --R2 " +
               q(inputs.at(1)) + " -o " + q(archive) +
               " -t 2 -y rna --compression-route " + test.route + " " +
               test.quality_option + (test.ordered ? "" : " --strip o"));
    REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                          q(preview) + " 2>&1") == 0);
    const std::string preview_text = read_file_binary(preview);
    CHECK(preview_text.find("\"archive_format_version\": 3") !=
          std::string::npos);
    CHECK(preview_text.find("\"poly_at_stripped\": true") != std::string::npos);
    const auto members = spring::read_files_from_tar_memory(
        archive, {"rna_tail_1.0.bsc", "rna_tail_2.0.bsc"});
    CHECK(members.contains("rna_tail_1.0.bsc"));
    CHECK(members.contains("rna_tail_2.0.bsc"));
    if (case_index == 0) {
      for (size_t lane = 0; lane < inputs.size(); ++lane) {
        const auto &compressed =
            members.at("rna_tail_" + std::to_string(lane + 1) + ".0.bsc");
        const auto raw = spring::bsc_decompress_bytes(
            std::vector<char>(compressed.begin(), compressed.end()));
        size_t cursor = 0;
        const std::array<uint32_t, 6> lengths{40000, 35, 0, 0, 0, 25};
        for (size_t i = 0; i < lengths.size(); ++i) {
          REQUIRE(cursor + 4 <= raw.size());
          uint32_t length = 0;
          for (unsigned shift = 0; shift < 32; shift += 8) {
            length |=
                static_cast<uint32_t>(static_cast<uint8_t>(raw.at(cursor++)))
                << shift;
          }
          CHECK(length == lengths.at(i));
          if (length == 0) {
            continue;
          }
          REQUIRE(cursor + 1 + length <= raw.size());
          const char expected_base =
              i == 0 ? (lane == 0 ? 'A' : 'T')
                     : (i == 1 ? (lane == 0 ? 'a' : 't') : 'T');
          CHECK(raw.at(cursor++) == expected_base);
          std::string expected_quality(length, 'I');
          for (size_t j = 0; j < expected_quality.size(); j += 2) {
            expected_quality.at(j) = '+';
          }
          CHECK(std::string_view(raw.data() + cursor, length) ==
                expected_quality);
          cursor += length;
        }
        CHECK(cursor == raw.size());
      }
    }
    if (test.ordered) {
      REQUIRE(system_status(spring_exe() + " -p " + q(archive) +
                            " --audit --json > " + q(preview) + " 2>&1") == 0);
    }
    run_spring(spring_exe() + " -d -i " + q(archive) + " -o " +
               q(outputs.at(0)) + " " + q(outputs.at(1)) + " -t 1");
    const bool stripped_quality =
        std::string_view(test.quality_option) == "--strip q";
    if (test.fasta) {
      CHECK(paired_fasta_records(outputs) == paired_fasta_records(inputs));
    } else if (!stripped_quality) {
      const bool binary_binned =
          std::string_view(test.quality_option) == "-q binary 30 40 10";
      CHECK(paired_fastq_records(outputs) ==
            paired_fastq_records(inputs, binary_binned));
    } else {
      for (size_t lane = 0; lane < inputs.size(); ++lane) {
        auto expected =
            matrix_records(inputs.at(lane), MatrixFormat::fastq, true);
        auto actual =
            matrix_records(outputs.at(lane), MatrixFormat::fastq, true);
        std::ranges::sort(expected);
        std::ranges::sort(actual);
        CHECK(actual == expected);
      }
    }
    if (test.ordered && !stripped_quality) {
      for (size_t lane = 0; lane < inputs.size(); ++lane) {
        check_bytes_equal(read_file_binary(outputs.at(lane)),
                          read_file_binary(inputs.at(lane)), "long RNA lane");
      }
    }
  }
  fs::remove_all(dir);
}

TEST_CASE("Long RNA tail streams handle blocks without transformed reads") {
  const std::string dir = "rna_long_tail_blocks_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fasta";
  const std::string archive = dir + "/out.sp";
  const std::string output = dir + "/output.fasta";
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    for (int i = 0; i <= spring::NUM_READS_PER_BLOCK_LONG; ++i) {
      out << ">read" << i << '\n'
          << (i == spring::NUM_READS_PER_BLOCK_LONG
                  ? std::string(500, 'C') + std::string(30, 'A')
                  : std::string(530, 'C'))
          << '\n';
    }
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 -y rna --compression-route disk");
  const auto members = spring::read_files_from_tar_memory(
      archive, {"rna_tail_1.0.bsc", "rna_tail_1.1.bsc"});
  CHECK_FALSE(members.contains("rna_tail_1.0.bsc"));
  CHECK(members.contains("rna_tail_1.1.bsc"));
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output) +
             " -t 1");
  check_bytes_equal(read_file_binary(output), read_file_binary(input),
                    "long RNA multiple blocks");

  const std::string plain_input = dir + "/unstripped.fasta";
  const std::string plain_archive = dir + "/unstripped.sp";
  const std::string plain_preview = dir + "/unstripped.json";
  const std::string plain_output = dir + "/unstripped_output.fasta";
  {
    std::ofstream out(plain_input, std::ios::binary);
    REQUIRE(out.is_open());
    out << ">read\n" << std::string(520, 'C') << std::string(20, 'A') << '\n';
  }
  run_spring(spring_exe() + " -c --R1 " + q(plain_input) + " -o " +
             q(plain_archive) + " -t 1 -y rna --compression-route memory");
  REQUIRE(system_status(spring_exe() + " -p " + q(plain_archive) +
                        " --json > " + q(plain_preview) + " 2>&1") == 0);
  const auto plain_metadata = read_file_binary(plain_preview);
  CHECK(plain_metadata.find("\"archive_format_version\": 2") !=
        std::string::npos);
  CHECK(plain_metadata.find("\"poly_at_stripped\": false") !=
        std::string::npos);
  CHECK(spring::read_files_from_tar_memory(plain_archive, {"rna_tail_1.0.bsc"})
            .empty());
  run_spring(spring_exe() + " -d -i " + q(plain_archive) + " -o " +
             q(plain_output) + " -t 1");
  check_bytes_equal(read_file_binary(plain_output),
                    read_file_binary(plain_input),
                    "long RNA without stripped tails");
  fs::remove_all(dir);
}

TEST_CASE("Automatic RNA detection recognizes very long tails") {
  const std::string dir = "rna_long_tail_auto_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fasta";
  const std::string archive = dir + "/out.sp";
  const std::string output = dir + "/output.fasta";
  const std::string preview = dir + "/preview.json";
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    std::string prefix;
    for (int i = 0; i < 14000; ++i) {
      prefix += "GCT";
    }
    for (int i = 0; i < 60; ++i) {
      out << ">read" << i << '\n' << prefix << std::string(40000, 'A') << '\n';
    }
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 --compression-route memory");
  REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                        q(preview) + " 2>&1") == 0);
  const std::string metadata = read_file_binary(preview);
  CHECK(metadata.find("\"type\": \"rna\"") != std::string::npos);
  CHECK(metadata.find("\"poly_at_stripped\": true") != std::string::npos);
  CHECK(metadata.find("\"archive_format_version\": 3") != std::string::npos);
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output) +
             " -t 1");
  check_bytes_equal(read_file_binary(output), read_file_binary(input),
                    "auto-detected long RNA");
  fs::remove_all(dir);
}

TEST_CASE("Corrupt long RNA tail blocks are rejected") {
  const std::string dir = "rna_long_tail_corrupt_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fasta";
  const std::string archive = dir + "/out.sp";
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << ">read\n" << std::string(520, 'C') << std::string(30, 'A') << '\n';
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 -y rna --compression-route memory");
  for (const bool truncate : {false, true}) {
    CAPTURE(truncate);
    const std::string corrupt = dir + (truncate ? "/truncated.sp" : "/base.sp");
    const std::string output = dir + "/output.fasta";
    const std::string log = dir + "/error.log";
    spring::tar::Reader reader{spring::tar::FromFile(archive)};
    spring::tar::Writer writer{spring::tar::FromFile(corrupt)};
    spring::tar::Entry entry;
    bool modified = false;
    while (reader.next(entry)) {
      if (entry.type != spring::tar::EntryType::Regular) {
        continue;
      }
      std::string bytes = reader.read_payload();
      if (entry.path == "integrity.meta") {
        continue;
      }
      if (entry.path == "rna_tail_1.0.bsc") {
        auto raw = spring::bsc_decompress_bytes(
            std::vector<char>(bytes.begin(), bytes.end()));
        REQUIRE(raw.size() >= 5);
        if (truncate) {
          raw.resize(3);
        } else {
          raw.at(4) = 'X';
        }
        const auto compressed = spring::bsc_compress_bytes(raw);
        bytes.assign(compressed.begin(), compressed.end());
        modified = true;
      }
      writer.add_file_bytes(entry.path, bytes);
    }
    writer.finish();
    REQUIRE(modified);
    CHECK(system_status(spring_exe() + " -d -i " + q(corrupt) + " -o " +
                        q(output) + " > " + q(log) + " 2>&1") != 0);
    CHECK(read_file_binary(log).find(truncate ? "truncated RNA tail length"
                                              : "invalid long-read RNA tail") !=
          std::string::npos);
  }
  fs::remove_all(dir);
}

TEST_CASE("Inferred RNA tails support streaming and reject corruption") {
  const std::string dir = "rna_inferred_tail_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  const std::string archive = dir + "/valid.sp";
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << "@one\nGCTC" << std::string(25, 'A') << "\n+\n"
        << std::string(29, 'I') << '\n';
    out << "@two\n"
        << std::string(29, 'C') << "\n+\n"
        << std::string(29, 'D') << '\n';
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 -y rna --compression-route memory");
  {
    spring::SpringReader reader(archive, 1);
    spring::ReadRecord record;
    REQUIRE(reader.next(record));
    CHECK(record.sequence == "GCTC" + std::string(25, 'A'));
    CHECK(record.quality == std::string(29, 'I'));
    REQUIRE(reader.next(record));
    CHECK(record.sequence == std::string(29, 'C'));
    CHECK(record.quality == std::string(29, 'D'));
    CHECK_FALSE(reader.next(record));
  }
  CHECK(system_status(spring_exe() + " -p " + q(archive) + " --audit > " +
                      q(dir + "/audit.log") + " 2>&1") == 0);
  for (const int corruption : {0, 1, 2}) {
    CAPTURE(corruption);
    const std::string corrupt = dir + "/corrupt.sp";
    spring::tar::Reader reader{spring::tar::FromFile(archive)};
    spring::tar::Writer writer{spring::tar::FromFile(corrupt)};
    spring::tar::Entry entry;
    bool modified = false;
    while (reader.next(entry)) {
      if (entry.type != spring::tar::EntryType::Regular) {
        continue;
      }
      std::string bytes = reader.read_payload();
      if (entry.path == "integrity.meta") {
        continue;
      }
      if (entry.path == "tail_inferred_1.bin.bsc") {
        if (corruption == 0) {
          writer.add_file_bytes("tail_sparse_1.bin", "legacy");
        } else {
          auto decoded = spring::bsc_decompress_bytes(
              std::vector<char>(bytes.begin(), bytes.end()));
          REQUIRE(decoded.size() == 7);
          if (corruption == 1) {
            decoded.at(2) = 3;
          } else {
            decoded.at(6) |= 2;
          }
          const auto compressed = spring::bsc_compress_bytes(decoded);
          bytes.assign(compressed.begin(), compressed.end());
        }
        modified = true;
      }
      writer.add_file_bytes(entry.path, bytes);
    }
    writer.finish();
    REQUIRE(modified);
    CHECK(system_status(spring_exe() + " -d -i " + q(corrupt) + " -o " +
                        q(dir + "/output.fastq") + " > " +
                        q(dir + "/error.log") + " 2>&1") != 0);
  }
  fs::remove_all(dir);
}

TEST_CASE("RNA segment dictionary round-trips unaligned repeated segments") {
  const std::string dir = "rna_segment_dictionary_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input1.fastq";
  const std::string mate = dir + "/input2.fastq";
  const std::string fasta = dir + "/input.fasta";
  const std::array<std::string, 2> segments{"ACGTCGATGCTAGTCGATCGTGACCTAGGCAT",
                                            "ACGTCGATGCTAGTCGTGCATTCGACCGTACC"};
  constexpr std::string_view bases = "ACGT";
  constexpr int read_count = 50000;
  std::mt19937 generator(90817);
  std::string first_sequence;
  std::string first_quality;
  {
    std::ofstream out1(input, std::ios::binary);
    std::ofstream out2(mate, std::ios::binary);
    std::ofstream fasta_out(fasta, std::ios::binary);
    REQUIRE(out1.is_open());
    REQUIRE(out2.is_open());
    REQUIRE(fasta_out.is_open());
    for (int i = 0; i < read_count; ++i) {
      for (int lane = 0; lane < 2; ++lane) {
        std::string sequence;
        const int prefix = 16 + ((i + lane) % 8) * 4;
        for (int j = 0; j < prefix; ++j) {
          sequence.push_back(bases.at(generator() % 4));
        }
        sequence += segments.at(static_cast<std::size_t>((i + lane) % 2));
        while (sequence.size() < 96) {
          sequence.push_back(bases.at(generator() % 4));
        }
        if (lane == 1 && i % 97 == 0) {
          sequence.replace(sequence.size() - 25, 25, 25, 'A');
        }
        if (lane == 0 && i == 11) {
          sequence.at(2) = 'N';
        }
        if (i == 0 && lane == 0) {
          first_sequence = sequence;
        }
        if (lane == 0) {
          fasta_out << ">read" << i << '\n' << sequence << '\n';
        }
        std::string quality(sequence.size(), 'I');
        for (std::size_t qindex = 0; qindex < quality.size(); ++qindex) {
          quality.at(qindex) = "I5D"[(qindex + i + lane) % 3];
        }
        if (i == 0 && lane == 0) {
          first_quality = quality;
        }
        auto &out = lane == 0 ? out1 : out2;
        out << "@read" << i << '/' << lane + 1 << '\n'
            << sequence << "\n+\n"
            << quality << '\n';
      }
    }
  }
  const std::string dna = dir + "/dna.sp";
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(dna) +
             " -t 1 -y dna --compression-route memory");
  struct Case {
    const char *name;
    const char *assay;
    const char *route;
    bool paired;
    bool ordered;
    bool binary_quality;
    bool strip_quality;
  };
  constexpr std::array cases{
      Case{"single", "rna", "memory", false, true, false, false},
      Case{"paired_disk", "rna", "disk", true, false, false, false},
      Case{"paired_sc", "sc-rna", "memory", true, true, false, false},
      Case{"paired_binary", "rna", "memory", true, false, true, false},
      Case{"stripped_quality", "rna", "disk", false, true, false, true},
  };
  const auto expected_pairs = paired_fastq_records({input, mate});
  const auto binned_pairs = paired_fastq_records({input, mate}, true);
  for (const auto &test : cases) {
    CAPTURE(test.name);
    const std::string prefix = dir + "/" + test.name;
    const std::string archive = prefix + ".sp";
    const std::string output1 = prefix + "_1.fastq";
    const std::string output2 = prefix + "_2.fastq";
    run_spring(spring_exe() + " -c --R1 " + q(input) +
               (test.paired ? " --R2 " + q(mate) : "") + " -o " + q(archive) +
               " -t 1 -y " + test.assay + " --compression-route " + test.route +
               (test.ordered ? "" : " --strip o") +
               (test.binary_quality ? " -q binary 30 40 10" : "") +
               (test.strip_quality ? " --strip q" : ""));
    const auto members = spring::read_files_from_tar_memory(
        archive, {"rna_segments.bin", "read_unaligned.txt.rna.0.bsc"});
    REQUIRE(members.contains("rna_segments.bin"));
    REQUIRE(members.contains("read_unaligned.txt.rna.0.bsc"));
    run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output1) +
               (test.paired ? " " + q(output2) : "") + " -t 1");
    if (test.paired) {
      CHECK(paired_fastq_records({output1, output2}) ==
            (test.binary_quality ? binned_pairs : expected_pairs));
    }
    if (test.ordered && !test.strip_quality) {
      check_bytes_equal(read_file_binary(output1), read_file_binary(input),
                        "RNA segment dictionary R1");
      if (test.paired) {
        check_bytes_equal(read_file_binary(output2), read_file_binary(mate),
                          "RNA segment dictionary R2");
      }
    } else if (test.strip_quality) {
      CHECK(matrix_records(output1, MatrixFormat::fastq, true) ==
            matrix_records(input, MatrixFormat::fastq, true));
    }
    CHECK(system_status(spring_exe() + " -p " + q(archive) + " --audit > " +
                        q(prefix + "_audit.log") + " 2>&1") == 0);
    if (!test.paired && !test.strip_quality) {
      CHECK(fs::file_size(archive) < fs::file_size(dna));
      spring::SpringReader reader(archive, 1);
      spring::ReadRecord record;
      REQUIRE(reader.next(record));
      CHECK(record.sequence == first_sequence);
      CHECK(record.quality == first_quality);
    }
  }

  const std::string fasta_archive = dir + "/fasta.sp";
  const std::string fasta_output = dir + "/output.fasta";
  run_spring(spring_exe() + " -c --R1 " + q(fasta) + " -o " + q(fasta_archive) +
             " -t 1 -y rna --compression-route memory");
  const auto fasta_members = spring::read_files_from_tar_memory(
      fasta_archive, {"rna_segments.bin", "read_unaligned.txt.rna.0.bsc"});
  REQUIRE(fasta_members.contains("rna_segments.bin"));
  REQUIRE(fasta_members.contains("read_unaligned.txt.rna.0.bsc"));
  run_spring(spring_exe() + " -d -i " + q(fasta_archive) + " -o " +
             q(fasta_output) + " -t 1");
  check_bytes_equal(read_file_binary(fasta_output), read_file_binary(fasta),
                    "RNA segment dictionary FASTA");

  const std::string read3 = dir + "/input3.fastq";
  fs::copy_file(input, read3, fs::copy_options::overwrite_existing);
  const std::string grouped = dir + "/grouped.sp";
  const std::string grouped1 = dir + "/grouped1.fastq";
  const std::string grouped2 = dir + "/grouped2.fastq";
  const std::string grouped3 = dir + "/grouped3.fastq";
  run_spring(spring_exe() + " -c --R1 " + q(input) + " --R2 " + q(mate) +
             " --R3 " + q(read3) + " -o " + q(grouped) +
             " -t 1 -y rna --strip o --compression-route disk");
  const auto grouped_members = spring::read_files_from_nested_tars(
      grouped, {},
      {{"reads_group.sp", {"rna_segments.bin"}},
       {"read3_group.sp", {"rna_segments.bin"}}});
  CHECK(grouped_members.contains("reads_group.sp/rna_segments.bin"));
  CHECK(grouped_members.contains("read3_group.sp/rna_segments.bin"));
  run_spring(spring_exe() + " -d -i " + q(grouped) + " -o " + q(grouped1) +
             " " + q(grouped2) + " " + q(grouped3) + " -t 1");
  CHECK(paired_fastq_records({grouped1, grouped2}) == expected_pairs);
  CHECK(matrix_records(grouped1, MatrixFormat::fastq, false) ==
        matrix_records(grouped3, MatrixFormat::fastq, false));
  CHECK(system_status(spring_exe() + " -p " + q(grouped) + " --audit > " +
                      q(dir + "/grouped_audit.log") + " 2>&1") == 0);

  const std::string valid = dir + "/single.sp";
  for (const int corruption : {0, 1, 2, 3}) {
    CAPTURE(corruption);
    const std::string corrupt = dir + "/corrupt.sp";
    spring::tar::Reader reader{spring::tar::FromFile(valid)};
    spring::tar::Writer writer{spring::tar::FromFile(corrupt)};
    spring::tar::Entry entry;
    bool modified = false;
    while (reader.next(entry)) {
      if (entry.type != spring::tar::EntryType::Regular) {
        continue;
      }
      std::string bytes = reader.read_payload();
      if (entry.path == "integrity.meta") {
        continue;
      }
      if (entry.path == "rna_segments.bin") {
        if (corruption == 0) {
          modified = true;
          continue;
        }
        if (corruption == 1) {
          REQUIRE(bytes.size() >= 4);
          std::fill_n(bytes.begin(), 4, '\0');
          modified = true;
        }
      }
      if (entry.path == "read_unaligned.txt.rna.0.bsc") {
        if (corruption == 2) {
          writer.add_file_bytes("read_unaligned.txt.0.bsc", "");
          modified = true;
        } else if (corruption == 3) {
          auto decoded = spring::bsc_decompress_bytes(
              std::vector<char>(bytes.begin(), bytes.end()));
          REQUIRE(decoded.size() >= 8);
          std::fill_n(decoded.begin(), 4, '\0');
          const auto compressed = spring::bsc_compress_bytes(decoded);
          bytes.assign(compressed.begin(), compressed.end());
          modified = true;
        }
      }
      writer.add_file_bytes(entry.path, bytes);
    }
    writer.finish();
    REQUIRE(modified);
    CHECK(system_status(spring_exe() + " -d -i " + q(corrupt) + " -o " +
                        q(dir + "/bad.fastq") + " > " + q(dir + "/bad.log") +
                        " 2>&1") != 0);
  }
  fs::remove_all(dir);
}

TEST_CASE("RNA segment dictionary falls back when there is no useful reuse") {
  const std::string dir = "rna_segment_fallback_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  const std::string archive = dir + "/output.sp";
  const std::string output = dir + "/output.fastq";
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    const std::string sequence = "ACGTCGATGCTAGTCGATCGTGACCTAGGCAT";
    for (int i = 0; i < 1000; ++i) {
      out << "@read" << i << '\n'
          << sequence << "\n+\n"
          << std::string(sequence.size(), 'I') << '\n';
    }
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 -y rna --compression-route memory");
  const auto members = spring::read_files_from_tar_memory(
      archive, {"rna_segments.bin", "read_unaligned.txt.0.bsc",
                "read_unaligned.txt.rna.0.bsc"});
  CHECK_FALSE(members.contains("rna_segments.bin"));
  CHECK(members.contains("read_unaligned.txt.0.bsc"));
  CHECK_FALSE(members.contains("read_unaligned.txt.rna.0.bsc"));
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output) +
             " -t 1");
  check_bytes_equal(read_file_binary(output), read_file_binary(input),
                    "RNA segment fallback");
  fs::remove_all(dir);
}

TEST_CASE("RNA split reference blocks reconstruct repeated junction segments") {
  const std::string dir = "rna_split_reference_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  const std::string mate = dir + "/mate.fastq";
  std::mt19937 random(24197);
  std::mt19937 mate_random(8973);
  constexpr std::string_view bases = "ACGT";
  std::string reference(100000, 'A');
  for (auto &base : reference) {
    base = bases.at(random() % bases.size());
  }
  {
    std::ofstream out(input, std::ios::binary);
    std::ofstream mate_out(mate, std::ios::binary);
    REQUIRE(out.is_open());
    REQUIRE(mate_out.is_open());
    for (int i = 0; i < 50000; ++i) {
      std::string sequence;
      if (i < 25000) {
        sequence = reference.substr(random() % (reference.size() - 100), 100);
      } else {
        const auto first = random() % (reference.size() - 50);
        const auto second = random() % (reference.size() - 50);
        sequence = reference.substr(first, 50) + reference.substr(second, 50);
      }
      out << "@read" << i << '\n'
          << sequence << "\n+\n"
          << std::string(sequence.size(), 'I') << '\n';
      const auto mate_sequence =
          reference.substr(mate_random() % (reference.size() - 100), 100);
      mate_out << "@read" << i << '\n'
               << mate_sequence << "\n+\n"
               << std::string(mate_sequence.size(), 'I') << '\n';
    }
  }
  struct Case {
    const char *name;
    const char *route;
    bool paired;
  };
  constexpr std::array cases{Case{"memory", "memory", false},
                             Case{"disk", "disk", false},
                             Case{"paired_disk", "disk", true}};
  for (const auto &test : cases) {
    CAPTURE(test.name);
    const auto archive = dir + "/" + test.name + ".sp";
    const auto output = dir + "/" + test.name + ".fastq";
    const auto mate_output = dir + "/" + test.name + "_mate.fastq";
    run_spring(spring_exe() + " -c --R1 " + q(input) +
               (test.paired ? " --R2 " + q(mate) : "") + " -o " + q(archive) +
               " -t 1 -y rna --compression-route " + test.route);
    const auto members = spring::read_files_from_tar_memory(
        archive,
        {"read_unaligned.txt.rna_split.0.bsc", "read_unaligned.txt.0.bsc"});
    REQUIRE(members.contains("read_unaligned.txt.rna_split.0.bsc"));
    CHECK_FALSE(members.contains("read_unaligned.txt.0.bsc"));
    const auto preview = dir + "/" + test.name + ".json";
    REQUIRE(system_status(spring_exe() + " -p " + q(archive) + " --json > " +
                          q(preview) + " 2>&1") == 0);
    CHECK(read_file_binary(preview).find("\"archive_format_version\": 3") !=
          std::string::npos);
    run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output) +
               (test.paired ? " " + q(mate_output) : "") + " -t 1");
    check_bytes_equal(read_file_binary(output), read_file_binary(input),
                      "RNA split reference");
    if (test.paired) {
      check_bytes_equal(read_file_binary(mate_output), read_file_binary(mate),
                        "RNA split reference mate");
    }
    CHECK(system_status(spring_exe() + " -p " + q(archive) + " --audit > " +
                        q(dir + "/" + test.name + "_audit.log") + " 2>&1") ==
          0);
  }

  for (const bool mixed : {false, true}) {
    const auto rewritten = dir + (mixed ? "/mixed.sp" : "/compact.sp");
    spring::tar::Reader reader{spring::tar::FromFile(dir + "/memory.sp")};
    spring::tar::Writer writer{spring::tar::FromFile(rewritten)};
    spring::tar::Entry entry;
    bool wrote_lengths = false;
    bool wrote_positions = false;
    while (reader.next(entry)) {
      if (entry.type != spring::tar::EntryType::Regular) {
        continue;
      }
      const auto bytes = reader.read_payload();
      if (entry.path == "integrity.meta") {
        continue;
      }
      const bool normal_lengths = entry.path == "read_lengths.bin.0.bsc";
      const bool compact_lengths =
          entry.path == "read_lengths.bin.rna_len.0.bsc";
      const bool normal_positions = entry.path == "read_pos.bin.0.bsc";
      const bool compact_positions = entry.path == "read_pos.bin.rna_pos.0.bsc";
      if (normal_lengths || compact_lengths || normal_positions ||
          compact_positions) {
        auto decoded = spring::bsc_decompress_bytes(
            std::vector<char>(bytes.begin(), bytes.end()));
        if (compact_lengths) {
          decoded = spring::decode_rna_lengths(decoded, 50000, false);
        } else if (compact_positions) {
          decoded = spring::decode_rna_positions(decoded, 50000);
        }
        const auto encoded = (normal_lengths || compact_lengths)
                                 ? spring::encode_rna_lengths(decoded, false)
                                 : spring::encode_rna_positions(decoded);
        const auto compressed = spring::bsc_compress_bytes(encoded);
        const std::string name = (normal_lengths || compact_lengths)
                                     ? "read_lengths.bin.rna_len.0.bsc"
                                     : "read_pos.bin.rna_pos.0.bsc";
        writer.add_file_bytes(
            name, std::string(compressed.begin(), compressed.end()));
        if (mixed && normal_positions) {
          writer.add_file_bytes(entry.path, bytes);
        } else if (mixed && compact_positions) {
          const auto ordinary = spring::bsc_compress_bytes(decoded);
          writer.add_file_bytes("read_pos.bin.0.bsc",
                                std::string(ordinary.begin(), ordinary.end()));
        }
        wrote_lengths |= normal_lengths || compact_lengths;
        wrote_positions |= normal_positions || compact_positions;
      } else {
        writer.add_file_bytes(entry.path, bytes);
      }
    }
    writer.finish();
    REQUIRE(wrote_lengths);
    REQUIRE(wrote_positions);
    const auto output = dir + "/compact.fastq";
    const auto status = system_status(spring_exe() + " -d -i " + q(rewritten) +
                                      " -o " + q(output) + " -t 1 > " +
                                      q(dir + "/compact.log") + " 2>&1");
    if (mixed) {
      CHECK(status != 0);
    } else {
      REQUIRE(status == 0);
      check_bytes_equal(read_file_binary(output), read_file_binary(input),
                        "RNA compact length and position blocks");
    }
  }
  fs::remove_all(dir);
}

TEST_CASE("RNA position blocks select frequent bins when beneficial") {
  spring::compression_params cp{};
  cp.read_info.assay = "rna";
  cp.read_info.num_reads = 100000;
  cp.encoding.preserve_order = true;
  cp.encoding.num_reads_per_block = 100000;
  cp.encoding.num_thr = 1;
  spring::reordered_stream_artifact artifact;
  artifact.orientation_entries.assign(cp.read_info.num_reads, 'd');
  artifact.noise_serialized.assign(cp.read_info.num_reads, '\n');
  artifact.read_length_entries.assign(cp.read_info.num_reads, 75);
  std::mt19937_64 random(92143);
  std::array<uint64_t, 64> bins{};
  for (auto &bin : bins) {
    bin = random() & ((1ULL << 48U) - 1);
  }
  for (uint32_t i = 0; i < cp.read_info.num_reads; ++i) {
    artifact.read_order_entries.push_back(i);
    artifact.position_entries.push_back(
        (bins.at(random() % bins.size()) << 12U) | (random() % 4096));
  }
  const auto members = spring::reorder_compress_streams(cp, artifact);
  REQUIRE(members.contains("read_pos.bin.rna_pos.0.bsc"));
  CHECK_FALSE(members.contains("read_pos.bin.0.bsc"));
  const auto &bytes = members.at("read_pos.bin.rna_pos.0.bsc");
  const auto encoded = spring::bsc_decompress_bytes(
      std::vector<char>(bytes.begin(), bytes.end()));
  const auto positions =
      spring::decode_rna_positions(encoded, cp.read_info.num_reads);
  CHECK(positions.size() ==
        artifact.position_entries.size() * sizeof(uint64_t));
  CHECK(std::memcmp(positions.data(), artifact.position_entries.data(),
                    positions.size()) == 0);
}

TEST_CASE("Corrupt sparse RNA tail archives are rejected") {
  const std::string dir = "rna_sparse_tail_corrupt_test_tmp";
  fs::create_directories(dir);
  const std::string input = dir + "/input.fastq";
  const std::string archive = dir + "/valid.sp";
  const std::string original_quality = "GHIJ" + std::string(25, '5');
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    const std::string sequence = "GCTC" + std::string(25, 'A');
    out << "@read\n" << sequence << "\n+\n" << original_quality << '\n';
    out << "@other\n"
        << std::string(28, 'C') << "\n+\n"
        << std::string(28, 'I') << '\n';
  }
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1 -y rna --compression-route memory");
  {
    spring::SpringReader reader(archive, 1);
    spring::ReadRecord record;
    REQUIRE(reader.next(record));
    CHECK(record.sequence == "GCTC" + std::string(25, 'A'));
    CHECK(record.quality == original_quality);
    REQUIRE(reader.next(record));
    CHECK(record.sequence == std::string(28, 'C'));
    CHECK(record.quality == std::string(28, 'I'));
    CHECK_FALSE(reader.next(record));
  }
  CHECK(system_status(spring_exe() + " -p " + q(archive) + " --audit > " +
                      q(dir + "/audit.log") + " 2>&1") == 0);
  {
    const auto members = spring::read_files_from_tar_memory(
        archive, {"quality_1.0", "tail_sparse_1.bin.bsc"});
    REQUIRE(members.contains("quality_1.0"));
    REQUIRE(members.contains("tail_sparse_1.bin.bsc"));
    const auto &compressed_tail = members.at("tail_sparse_1.bin.bsc");
    const auto tail = spring::bsc_decompress_bytes(
        std::vector<char>(compressed_tail.begin(), compressed_tail.end()));
    CHECK(tail.size() == 14);
    std::array<std::string, 2> quality;
    std::array<uint32_t, 2> lengths{29, 28};
    spring::safe_bsc_str_array_decompress_bytes(members.at("quality_1.0"),
                                                "quality_1.0", quality.data(),
                                                2, lengths.data());
    CHECK(quality.at(0) == original_quality);
    CHECK(quality.at(1) == std::string(28, 'I'));
  }
  for (const int corruption : {0, 1, 2, 3, 4}) {
    CAPTURE(corruption);
    const std::string corrupt = dir + "/corrupt.sp";
    const std::string log = dir + "/error.log";
    spring::tar::Reader reader{spring::tar::FromFile(archive)};
    spring::tar::Writer writer{spring::tar::FromFile(corrupt)};
    spring::tar::Entry entry;
    bool modified = false;
    while (reader.next(entry)) {
      if (entry.type != spring::tar::EntryType::Regular) {
        continue;
      }
      std::string bytes = reader.read_payload();
      if (entry.path == "integrity.meta") {
        continue;
      }
      if (entry.path == "tail_sparse_1.bin.bsc") {
        if (corruption == 3) {
          writer.add_file_bytes("tail_sparse_1.bin", "legacy");
        } else if (corruption == 4) {
          bytes.resize(3);
        } else {
          const auto decoded = spring::bsc_decompress_bytes(
              std::vector<char>(bytes.begin(), bytes.end()));
          bytes.assign(decoded.begin(), decoded.end());
          REQUIRE(bytes.size() >= 14);
          if (corruption == 0) {
            bytes.resize(3);
          } else if (corruption == 1) {
            bytes.at(10) = 2;
          } else {
            bytes.push_back('x');
          }
          const auto compressed = spring::bsc_compress_bytes(
              std::vector<char>(bytes.begin(), bytes.end()));
          bytes.assign(compressed.begin(), compressed.end());
        }
        modified = true;
      }
      writer.add_file_bytes(entry.path, bytes);
    }
    writer.finish();
    REQUIRE(modified);
    CHECK(system_status(spring_exe() + " -d -i " + q(corrupt) + " -o " +
                        q(dir + "/output.fastq") + " > " + q(log) + " 2>&1") !=
          0);
    CHECK(read_file_binary(log).find(corruption == 4 ? "BSC"
                                                     : "sparse RNA tail") !=
          std::string::npos);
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

TEST_CASE("Supported input dimensions have pairwise round-trip coverage") {
  static constexpr PairwiseMatrixCase kCases[] = {
      {"fasta_lossless_disk_short_single", MatrixFormat::fasta,
       MatrixQualityMode::lossless, "disk", false, MatrixLayout::single},
      {"fastq_strip_order_disk_long_paired", MatrixFormat::fastq,
       MatrixQualityMode::strip_order, "disk", true, MatrixLayout::paired},
      {"fastq_binary_memory_short_grouped", MatrixFormat::fastq,
       MatrixQualityMode::binary, "memory", false, MatrixLayout::grouped},
      {"fasta_lossless_auto_long_grouped", MatrixFormat::fasta,
       MatrixQualityMode::lossless, "auto", true, MatrixLayout::grouped},
      {"fastq_ill_bin_auto_long_single", MatrixFormat::fastq,
       MatrixQualityMode::ill_bin, "auto", true, MatrixLayout::single},
      {"fastq_strip_quality_auto_short_paired", MatrixFormat::fastq,
       MatrixQualityMode::strip_quality, "auto", false, MatrixLayout::paired},
      {"fasta_lossless_memory_long_paired", MatrixFormat::fasta,
       MatrixQualityMode::lossless, "memory", true, MatrixLayout::paired},
      {"fastq_strip_quality_memory_long_single", MatrixFormat::fastq,
       MatrixQualityMode::strip_quality, "memory", true, MatrixLayout::single},
      {"fastq_ill_bin_disk_short_grouped", MatrixFormat::fastq,
       MatrixQualityMode::ill_bin, "disk", false, MatrixLayout::grouped},
      {"fastq_binary_auto_long_paired", MatrixFormat::fastq,
       MatrixQualityMode::binary, "auto", true, MatrixLayout::paired},
      {"fastq_strip_order_auto_short_single", MatrixFormat::fastq,
       MatrixQualityMode::strip_order, "auto", false, MatrixLayout::single},
      {"fastq_ill_bin_memory_long_paired", MatrixFormat::fastq,
       MatrixQualityMode::ill_bin, "memory", true, MatrixLayout::paired},
      {"fastq_strip_order_memory_short_grouped", MatrixFormat::fastq,
       MatrixQualityMode::strip_order, "memory", false, MatrixLayout::grouped},
      {"fastq_strip_quality_disk_long_grouped", MatrixFormat::fastq,
       MatrixQualityMode::strip_quality, "disk", true, MatrixLayout::grouped},
      {"fastq_binary_disk_long_single", MatrixFormat::fastq,
       MatrixQualityMode::binary, "disk", true, MatrixLayout::single},
      {"fastq_lossless_memory_short_grouped", MatrixFormat::fastq,
       MatrixQualityMode::lossless, "memory", false, MatrixLayout::grouped},
  };
  static constexpr std::array<const char *, 5> kLaneOptions{
      "--R1", "--R2", "--R3", "--I1", "--I2"};

  const std::string root = "pairwise_roundtrip_matrix_tmp";
  fs::create_directories(root);
  for (const auto &test_case : kCases) {
    CAPTURE(test_case.name);
    const std::string dir = root + "/" + test_case.name;
    fs::create_directories(dir);
    const bool fasta = test_case.format == MatrixFormat::fasta;
    const std::string extension = fasta ? ".fasta" : ".fastq";
    const int read_length =
        test_case.long_reads ? static_cast<int>(spring::MAX_READ_LEN) + 1 : 100;
    const size_t lane_count =
        test_case.layout == MatrixLayout::single
            ? 1
            : (test_case.layout == MatrixLayout::paired ? 2 : 5);
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    for (size_t lane = 0; lane < lane_count; ++lane) {
      inputs.push_back(dir + "/input" + std::to_string(lane) + extension);
      outputs.push_back(dir + "/output" + std::to_string(lane) + extension);
      create_matrix_lane(inputs.back(), test_case.format,
                         static_cast<int>(lane), read_length);
    }

    std::string compress_command = spring_exe() + " -c";
    for (size_t lane = 0; lane < lane_count; ++lane) {
      compress_command += " ";
      compress_command += kLaneOptions.at(lane);
      compress_command += " ";
      compress_command += q(inputs.at(lane));
    }
    const std::string archive = dir + "/matrix.sp";
    compress_command +=
        " -o " + q(archive) + " -t 1 -y dna --compression-route ";
    compress_command += test_case.route;
    if (test_case.quality_mode == MatrixQualityMode::ill_bin) {
      compress_command += " -q ill_bin";
    } else if (test_case.quality_mode == MatrixQualityMode::binary) {
      compress_command += " -q binary 30 40 10";
    } else if (test_case.quality_mode == MatrixQualityMode::strip_quality) {
      compress_command += " --strip q";
    } else if (test_case.quality_mode == MatrixQualityMode::strip_order) {
      compress_command += " --strip o";
    }
    run_spring(compress_command);

    std::string decompress_command =
        spring_exe() + " -d -i " + q(archive) + " -o";
    for (const auto &output : outputs) {
      decompress_command += " " + q(output);
    }
    decompress_command += " -t 1";
    run_spring(decompress_command);

    const bool ignore_quality =
        test_case.quality_mode == MatrixQualityMode::ill_bin ||
        test_case.quality_mode == MatrixQualityMode::binary ||
        test_case.quality_mode == MatrixQualityMode::strip_quality;
    for (size_t lane = 0; lane < lane_count; ++lane) {
      auto expected =
          matrix_records(inputs.at(lane), test_case.format, ignore_quality);
      auto actual =
          matrix_records(outputs.at(lane), test_case.format, ignore_quality);
      if (test_case.quality_mode == MatrixQualityMode::strip_order) {
        std::ranges::sort(expected);
        std::ranges::sort(actual);
      }
      CHECK(actual == expected);
    }
  }
  fs::remove_all(root);
}

} // namespace
