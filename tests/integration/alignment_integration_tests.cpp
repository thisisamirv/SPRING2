#include "app/command_api.h"
#include "archive/archive_index.h"
#include "archive/bundle_manifest.h"
#include "archive/fs_utils.h"
#include "archive_fixtures.h"
#include "command_line.h"
#include "common/io_utils.h"
#include "common/params.h"
#include "common/progress.h"
#include "compression/bgzf.h"
#include "compression/workflow/grouped_lanes/grouped_lane_order.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "test_environment.h"
#include "test_file_io.h"
#include <array>
#include <cstddef>
#include <cstdint>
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
using spring::ReadRecord;
using spring::SpringReader;
using test_support::check_bytes_equal;
using test_support::create_custom_paired_fastqs;
using test_support::create_dummy_fastq;
using test_support::create_grouped_sc_rna_like_fastqs;
using test_support::kIntegrityRecords;
using test_support::memory_tar_sources;
using test_support::read_file_binary;
using test_support::read_gzip_file_binary;
using test_support::run_spring;
using test_support::ScopedEnvVar;
using test_support::spring_binary;
using test_support::system_status;

namespace {

constexpr std::size_t kGroupedLaneCount = 5;

TEST_CASE("Legacy unordered grouped archives warn about lane alignment") {
  const std::string dir = "legacy_grouped_order_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string i1 = dir + "/i1.fastq";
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
  const std::string reads = dir + "/reads.sp";
  const std::string index = dir + "/index.sp";
  const std::string grouped = dir + "/grouped.sp";
  const std::string log = dir + "/decode.log";
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_index = true;
  manifest.index_archive_name = "index.sp";
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.i1_name = "i1.fastq";
  for (const bool unordered : {false, true}) {
    std::vector<std::string> reads_command{
        spring_binary(), "-c", "--R1", r1, "--R2", r2, "-o", reads, "-t", "1",
    };
    std::vector<std::string> index_command{
        spring_binary(), "-c", "--R1", i1, "-o", index, "-t", "1",
    };
    if (unordered) {
      reads_command.insert(reads_command.end(), {"--strip", "o"});
      index_command.insert(index_command.end(), {"--strip", "o"});
    }
    run_spring(reads_command);
    run_spring(index_command);
    const std::string index_original = dir + "/index-original.fastq";
    run_spring(
        {spring_binary(), "-d", "-i", index, "-o", index_original, "-t", "1"});
    for (const auto &[version, legacy] : std::array{
             std::pair{"1.3.0", true},
             std::pair{"1.4.0-rc.1", true},
             std::pair{"1.4.0", true},
             std::pair{"1.4.1", false},
             std::pair{"1.5.0-rc.1", false},
             std::pair{"1.5.0", false},
         }) {
      const auto with_version = [&](const std::string &path) {
        auto members = spring::read_all_files_from_tar_memory(path);
        std::istringstream input(members.at("cp.bin"), std::ios::binary);
        spring::compression_params cp{};
        spring::read_compression_params(input, cp);
        cp.read_info.compressor_version = version;
        std::ostringstream output(std::ios::binary);
        spring::write_compression_params(output, cp);
        members.at("cp.bin") = output.str();
        members.erase("integrity.meta");
        members.erase(std::string(spring::kArchiveIndexName));
        return spring::create_tar_archive_from_sources_bytes(
            memory_tar_sources(members));
      };
      for (const bool alias_only : {false, true}) {
        manifest.has_index = !alias_only;
        manifest.has_r3 = alias_only;
        manifest.read3_alias_source = alias_only ? "R1" : "";
        manifest.r3_name = alias_only ? "r3.fastq" : "";
        spring::create_tar_archive_from_sources(
            grouped,
            memory_tar_sources({
                {"reads.sp", with_version(reads)},
                {"index.sp", with_version(index)},
                {"bundle.meta", spring::serialize_bundle_manifest(manifest)},
            }));
        REQUIRE(system_status({spring_binary(), "-d", "-i", grouped, "-o",
                               dir + "/out1.fastq", dir + "/out2.fastq",
                               dir + "/out3.fastq", "-t", "1"},
                              log) == 0);
        const bool warned =
            read_file_binary(log).find(
                "restored records may not align across") != std::string::npos;
        CHECK_MESSAGE(warned == (unordered && legacy),
                      (std::string(version) + " " + read_file_binary(log)));
        if (unordered && !legacy && !alias_only) {
          check_bytes_equal(read_file_binary(dir + "/out3.fastq"),
                            read_file_binary(index_original),
                            "newer index lane order");
        }
      }
    }
  }
  fs::remove_all(dir);
}

auto fastq_records(const std::string &content)
    -> std::vector<std::pair<std::string, std::string>> {
  std::istringstream input(content);
  std::vector<std::pair<std::string, std::string>> result;
  std::string id;
  std::string sequence;
  std::string plus;
  std::string quality;
  while (std::getline(input, id)) {
    REQUIRE(static_cast<bool>(std::getline(input, sequence)));
    REQUIRE(static_cast<bool>(std::getline(input, plus)));
    REQUIRE(static_cast<bool>(std::getline(input, quality)));
    const auto space = id.find(' ');
    std::string record = id;
    record += '\n';
    record += sequence;
    record += '\n';
    record += plus;
    record += '\n';
    record += quality;
    result.emplace_back(id.substr(0, space), record);
  }
  return result;
}

void check_recovered_lane(const std::array<std::string, 2> &paths, bool gzip,
                          size_t lane, std::vector<std::string> &ordered_keys) {
  const auto decoded = fastq_records(gzip ? read_gzip_file_binary(paths.at(0))
                                          : read_file_binary(paths.at(0)));
  const auto original = fastq_records(read_file_binary(paths.at(1)));
  std::unordered_map<std::string, std::string> expected;
  for (const auto &[key, value] : original) {
    REQUIRE(expected.emplace(key, value).second);
  }
  REQUIRE(decoded.size() == original.size());
  for (size_t i = 0; i < decoded.size(); ++i) {
    const auto &[key, value] = decoded.at(i);
    REQUIRE(expected.contains(key));
    CHECK(expected.at(key) == value);
    if (lane == 0) {
      ordered_keys.push_back(key);
    } else {
      CHECK(ordered_keys.at(i) == key);
    }
  }
}

void check_recovered_lanes(
    const std::array<std::string, 2> &paths,
    const std::array<std::string, kGroupedLaneCount> &originals) {
  const auto &dir = paths.at(0);
  const auto &grouped = paths.at(1);
  for (const bool gzip : {false, true}) {
    std::array<std::string, kGroupedLaneCount> outputs;
    for (size_t i = 0; i < outputs.size(); ++i) {
      outputs.at(i) =
          dir + "/out" + std::to_string(i) + (gzip ? ".fastq.gz" : ".fastq");
    }
    const std::string log = dir + "/recovery.log";
    std::vector<std::string> command{
        spring_binary(), "-d", "-i", grouped, "-o",
    };
    command.insert(command.end(), outputs.begin(), outputs.end());
    command.insert(command.end(), {"-t", "1"});
    REQUIRE(system_status(command, log) == 0);
    CHECK(read_file_binary(log).find("Grouped lane alignment restored") !=
          std::string::npos);
    std::vector<std::string> ordered_keys;
    for (size_t lane = 0; lane < outputs.size(); ++lane) {
      check_recovered_lane({outputs.at(lane), originals.at(lane)}, gzip, lane,
                           ordered_keys);
    }
  }
}

TEST_CASE("Legacy unordered grouped lanes are realigned by preserved IDs") {
  const std::string dir = "legacy_grouped_recovery_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fastq";
  const std::string r2 = dir + "/r2.fastq";
  const std::string i1 = dir + "/i1.fastq";
  const std::string i2 = dir + "/i2.fastq";
  constexpr int record_count = 1000;
  create_grouped_sc_rna_like_fastqs({
      .r1_path = r1,
      .r2_path = r2,
      .i1_path = i1,
      .i2_path = i2,
      .num_records = record_count,
  });
  const std::string reads = dir + "/reads.sp";
  const std::string read3 = dir + "/read3.sp";
  const std::string index = dir + "/index.sp";
  const std::string grouped = dir + "/grouped.sp";
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "--R2",
      r2,
      "-o",
      reads,
      "-t",
      "1",
      "--strip",
      "o",
  });
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "-o",
      read3,
      "-t",
      "1",
      "--strip",
      "o",
  });
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      i1,
      "--R2",
      i2,
      "-o",
      index,
      "-t",
      "1",
      "--strip",
      "o",
  });
  const auto legacy_bytes = [&](const std::string &path) {
    auto members = spring::read_all_files_from_tar_memory(path);
    std::istringstream input(members.at("cp.bin"), std::ios::binary);
    spring::compression_params cp{};
    spring::read_compression_params(input, cp);
    cp.read_info.compressor_version = "1.4.0";
    std::ostringstream output(std::ios::binary);
    spring::write_compression_params(output, cp);
    members.at("cp.bin") = output.str();
    members.erase("integrity.meta");
    members.erase(std::string(spring::kArchiveIndexName));
    return spring::create_tar_archive_from_sources_bytes(
        memory_tar_sources(members));
  };
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_r3 = true;
  manifest.read3_archive_name = "read3.sp";
  manifest.has_index = true;
  manifest.index_archive_name = "index.sp";
  manifest.has_i2 = true;
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.r3_name = "r3.fastq";
  manifest.i1_name = "i1.fastq";
  manifest.i2_name = "i2.fastq";
  const auto create_bundle = [&] {
    spring::create_tar_archive_from_sources(
        grouped,
        memory_tar_sources({
            {"reads.sp", legacy_bytes(reads)},
            {"read3.sp", legacy_bytes(read3)},
            {"index.sp", legacy_bytes(index)},
            {"bundle.meta", spring::serialize_bundle_manifest(manifest)},
        }));
  };
  create_bundle();
  const std::array<std::string, kGroupedLaneCount> originals{
      r1, r2, r1, i1, i2,
  };
  check_recovered_lanes({dir, grouped}, originals);
  run_spring({spring_binary(), "-c", "--R1", r1, "-o", read3, "-t", "1"});
  create_bundle();
  spring::UpgradeOptions mixed_order;
  mixed_order.input_path = grouped;
  mixed_order.output_path = dir + "/mixed-order-upgrade.sp";
  mixed_order.num_threads = 1;
  CHECK_THROWS_WITH_AS(
      spring::upgrade(mixed_order),
      "Cannot upgrade grouped archive without losing independently "
      "preserved secondary lane order.",
      std::runtime_error);
  CHECK_FALSE(fs::exists(mixed_order.output_path));
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "-o",
      read3,
      "-t",
      "1",
      "--strip",
      "o",
  });
  const auto check_fallback = [&](const std::string &reason) {
    create_bundle();
    const std::string log = dir + "/fallback.log";
    const std::array<std::string, kGroupedLaneCount> outputs{
        dir + "/fallback1.fastq",  dir + "/fallback2.fastq",
        dir + "/fallback3.fastq",  dir + "/fallbacki1.fastq",
        dir + "/fallbacki2.fastq",
    };
    std::vector<std::string> command{
        spring_binary(), "-d", "-i", grouped, "-o",
    };
    command.insert(command.end(), outputs.begin(), outputs.end());
    command.insert(command.end(), {"-t", "1"});
    REQUIRE(system_status(command, log) == 0);
    CHECK(read_file_binary(log).find(reason) != std::string::npos);
    CHECK(read_file_binary(log).find("Grouped lane alignment restored") ==
          std::string::npos);
    const std::string previous = read_file_binary(outputs.at(0));
    CHECK_THROWS_AS(decompress({grouped}, {outputs.begin(), outputs.end()}, 1,
                               log_level::quiet, false, true),
                    std::runtime_error);
    CHECK(read_file_binary(outputs.at(0)) == previous);
    const std::string upgrade_output = dir + "/must-not-upgrade.sp";
    spring::UpgradeOptions upgrade_options;
    upgrade_options.input_path = grouped;
    upgrade_options.output_path = upgrade_output;
    upgrade_options.num_threads = 1;
    upgrade_options.verbosity = log_level::quiet;
    CHECK_THROWS_AS(spring::upgrade(upgrade_options), std::runtime_error);
    CHECK_FALSE(fs::exists(upgrade_output));
    const std::string standalone3 = dir + "/standalone3.fastq";
    const std::string standalone1 = dir + "/standalone1.fastq";
    const std::string standalone2 = dir + "/standalone2.fastq";
    decompress({read3}, {standalone3}, 1, log_level::quiet);
    decompress({index}, {standalone1, standalone2}, 1, log_level::quiet);
    check_bytes_equal(read_file_binary(outputs.at(2)),
                      read_file_binary(standalone3), "unaligned R3");
    check_bytes_equal(read_file_binary(outputs.at(3)),
                      read_file_binary(standalone1), "unaligned I1");
    check_bytes_equal(read_file_binary(outputs.at(4)),
                      read_file_binary(standalone2), "unaligned I2");
  };
  {
    auto duplicate = fastq_records(read_file_binary(r1));
    const std::string first_header =
        duplicate.at(0).second.substr(0, duplicate.at(0).second.find('\n'));
    duplicate.at(1).second.replace(0, duplicate.at(1).second.find('\n'),
                                   first_header);
    std::ofstream out(dir + "/duplicate.fastq", std::ios::binary);
    REQUIRE(out.is_open());
    for (const auto &[key, value] : duplicate) {
      (void)key;
      out << value << "\n";
    }
    REQUIRE(static_cast<bool>(out));
  }
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      dir + "/duplicate.fastq",
      "-o",
      read3,
      "-t",
      "1",
      "--strip",
      "o",
  });
  check_fallback("duplicate read IDs");
  {
    auto mismatch = fastq_records(read_file_binary(i1));
    mismatch.at(0).second.replace(0, mismatch.at(0).second.find('\n'),
                                  "@unmatched");
    std::ofstream out(dir + "/mismatch.fastq", std::ios::binary);
    REQUIRE(out.is_open());
    for (const auto &[key, value] : mismatch) {
      (void)key;
      out << value << "\n";
    }
    REQUIRE(static_cast<bool>(out));
  }
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "-o",
      read3,
      "-t",
      "1",
      "--strip",
      "o",
  });
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      dir + "/mismatch.fastq",
      "--R2",
      i2,
      "-o",
      index,
      "-t",
      "1",
      "--strip",
      "o",
  });
  check_fallback("read IDs differ");
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      i1,
      "--R2",
      i2,
      "-o",
      index,
      "-t",
      "1",
      "--strip",
      "io",
  });
  check_fallback("read IDs were stripped");
  fs::remove_all(dir);
}

struct grouped_order_expectations {
  std::array<std::unordered_map<std::string, std::string>, kGroupedLaneCount>
      sequences;
  std::unordered_map<std::string, int> original_indexes;
  std::vector<std::string> original_order;
};

constexpr int kGroupedOrderReadLength = 80;
constexpr int kGroupedOrderReadCount = 1000;
constexpr int kGroupedDuplicateIdStride = 5;
constexpr int kGroupedQualityRange = 40;
constexpr std::size_t kGroupedKeyLength = 8;
constexpr int kGroupedFastaReadCount = 32;
constexpr std::size_t kGroupedFastaLineSplit = 8;

void check_grouped_order_record(const ReadRecord &record,
                                const grouped_order_expectations &expected,
                                const std::string &key, size_t lane,
                                bool check_id_and_quality) {
  REQUIRE(expected.sequences.at(lane).contains(key));
  CHECK(record.sequence == expected.sequences.at(lane).at(key));
  if (check_id_and_quality) {
    const int original = expected.original_indexes.at(key);
    CHECK(record.id ==
          "@read" +
              std::to_string(
                  original % kGroupedDuplicateIdStride == 0 ? 0 : original) +
              " " + std::to_string(lane + 1) + ":N:0:ACGT");
    CHECK(record.quality ==
          std::string(
              kGroupedOrderReadLength,
              static_cast<char>('!' + (original % kGroupedQualityRange))));
  }
}

void check_grouped_order_archive(const std::string &archive,
                                 const grouped_order_expectations &expected,
                                 const std::string &strip_value) {
  SpringReader reads(archive, spring::SpringReaderLane::Reads, 2);
  SpringReader read3(archive, spring::SpringReaderLane::Read3, 2);
  SpringReader indexes(archive, spring::SpringReaderLane::Index, 2);
  ReadRecord r1;
  ReadRecord r2;
  ReadRecord r3;
  ReadRecord i1;
  ReadRecord i2;
  bool reordered = false;
  for (size_t i = 0; i < expected.original_order.size(); ++i) {
    REQUIRE(reads.next(r1, r2));
    REQUIRE(read3.next(r3));
    REQUIRE(indexes.next(i1, i2));
    const auto key = r1.sequence.substr(0, kGroupedKeyLength);
    reordered = reordered || key != expected.original_order.at(i);
    const std::array<const ReadRecord *, kGroupedLaneCount> records{
        &r1, &r2, &r3, &i1, &i2,
    };
    for (size_t lane = 0; lane < records.size(); ++lane) {
      check_grouped_order_record(*records.at(lane), expected, key, lane,
                                 strip_value.empty() || strip_value == "o");
    }
  }
  CHECK(reordered == !strip_value.empty());
  CHECK_FALSE(reads.next(r1, r2));
  CHECK_FALSE(read3.next(r3));
  CHECK_FALSE(indexes.next(i1, i2));
}

struct grouped_audit_records {
  ReadRecord r1;
  ReadRecord r2;
  ReadRecord r3;
  ReadRecord i1;
};

void check_grouped_audit_sequences(const grouped_audit_records &records) {
  CHECK(records.r3.sequence == records.r2.sequence);
  CHECK(records.i1.sequence.substr(0, kGroupedKeyLength) ==
        records.r1.sequence.substr(0, kGroupedKeyLength));
}

void check_grouped_order_audit(const std::string &archive, int count) {
  SpringReader reads(archive, spring::SpringReaderLane::Reads, 2);
  SpringReader read3(archive, spring::SpringReaderLane::Read3, 2);
  SpringReader index(archive, spring::SpringReaderLane::Index, 2);
  grouped_audit_records records;
  for (int i = 0; i < count; ++i) {
    REQUIRE(reads.next(records.r1, records.r2));
    REQUIRE(read3.next(records.r3));
    REQUIRE(index.next(records.i1));
    check_grouped_audit_sequences(records);
  }
  CHECK_FALSE(reads.next(records.r1, records.r2));
  CHECK_FALSE(read3.next(records.r3));
  CHECK_FALSE(index.next(records.i1));
}

void write_grouped_order_inputs(
    const std::array<std::string, kGroupedLaneCount> &paths,
    grouped_order_expectations &expected) {
  constexpr int key_stride = 73;
  constexpr int sequence_suffix_length =
      kGroupedOrderReadLength - static_cast<int>(kGroupedKeyLength);
  constexpr int kKeyValueRange = 4096;
  constexpr int kSequenceRunLength = 9;
  constexpr int kAmbiguousBasePeriod = 7;
  constexpr std::size_t kAmbiguousBaseOffset = 35;
  std::array<std::ofstream, kGroupedLaneCount> outputs;
  for (size_t lane = 0; lane < paths.size(); ++lane) {
    outputs.at(lane).open(paths.at(lane), std::ios::binary);
    REQUIRE(outputs.at(lane).is_open());
  }
  constexpr std::array bases{'A', 'C', 'G', 'T'};
  for (int i = 0; i < kGroupedOrderReadCount; ++i) {
    auto value = static_cast<unsigned>((i * key_stride) % kKeyValueRange);
    std::string key(kGroupedKeyLength, 'A');
    for (char &base : key) {
      base = bases.at(value % 4);
      value /= 4;
    }
    expected.original_order.push_back(key);
    REQUIRE(expected.original_indexes.emplace(key, i).second);
    for (size_t lane = 0; lane < paths.size(); ++lane) {
      std::string sequence = key;
      for (int j = 0; j < sequence_suffix_length; ++j) {
        sequence += bases.at((static_cast<unsigned>(i / 4) +
                              static_cast<unsigned>(j / kSequenceRunLength) +
                              static_cast<unsigned>(lane)) %
                             4);
      }
      if (i % kAmbiguousBasePeriod == 0) {
        sequence.at(kAmbiguousBaseOffset) = 'N';
      }
      REQUIRE(expected.sequences.at(lane).emplace(key, sequence).second);
      outputs.at(lane) << "@read"
                       << (i % kGroupedDuplicateIdStride == 0 ? 0 : i) << " "
                       << (lane + 1) << ":N:0:ACGT\n"
                       << sequence << "\n+\n"
                       << std::string(kGroupedOrderReadLength,
                                      static_cast<char>(
                                          '!' + (i % kGroupedQualityRange)))
                       << "\n";
    }
  }
}

void check_grouped_route_selection(const std::string &log, const char *route) {
  if (std::string(route) == "auto") {
    CHECK(read_file_binary(log).find("Automatic per-stage storage plan") !=
          std::string::npos);
  } else {
    CHECK(read_file_binary(log).find("Automatic per-stage storage plan") ==
          std::string::npos);
  }
}

void check_grouped_route_log(const std::string &dir, const char *route,
                             bool chunked) {
  const std::string log = dir + "/compress.log";
  check_grouped_route_selection(log, route);
  if (chunked) {
    CHECK(read_file_binary(log).find("chunks of up to 500 reads") !=
          std::string::npos);
    CHECK(read_file_binary(log).find("Compression storage path: disk_path") !=
          std::string::npos);
    CHECK(fs::is_empty(dir + "/disk-work"));
  } else {
    CHECK(read_file_binary(log).find("Compression storage path: memory_path") !=
          std::string::npos);
    CHECK(read_file_binary(dir + "/not-a-directory") == "unchanged");
  }
}

void check_ordered_grouped_output(
    const std::string &dir,
    const std::array<std::string, kGroupedLaneCount> &paths) {
  const std::array<std::string, kGroupedLaneCount> ordered_outputs{
      dir + "/ordered1.fastq",  dir + "/ordered2.fastq",
      dir + "/ordered3.fastq",  dir + "/orderedi1.fastq",
      dir + "/orderedi2.fastq",
  };
  std::vector<std::string> decompress_command{
      spring_binary(), "-d", "-i", dir + "/shared.sp", "-o",
  };
  decompress_command.insert(decompress_command.end(), ordered_outputs.begin(),
                            ordered_outputs.end());
  decompress_command.insert(decompress_command.end(), {"-t", "2"});
  run_spring(decompress_command);
  for (size_t i = 0; i < paths.size(); ++i) {
    check_bytes_equal(read_file_binary(ordered_outputs.at(i)),
                      read_file_binary(paths.at(i)), "ordered grouped memory");
  }
}

TEST_CASE("New unordered grouped archives share one order without IDs") {
  const std::string dir = "grouped_shared_order_test_tmp";
  fs::create_directories(dir);
  const std::array<std::string, kGroupedLaneCount> paths{
      dir + "/r1.fastq", dir + "/r2.fastq", dir + "/r3.fastq",
      dir + "/i1.fastq", dir + "/i2.fastq",
  };
  grouped_order_expectations expected;
  write_grouped_order_inputs(paths, expected);
  const std::string archive = dir + "/shared.sp";
  const std::string blocked_workspace = dir + "/not-a-directory";
  const std::string disk_workspace = dir + "/disk-work";
  fs::create_directories(disk_workspace);
  {
    std::ofstream blocker(blocked_workspace, std::ios::binary);
    blocker << "unchanged";
    REQUIRE(static_cast<bool>(blocker));
  }
  struct route_case {
    const char *route;
    const char *strip;
    bool disk;
  };
  for (const auto &[route, strip, chunked] : {
           route_case{.route = "memory", .strip = "", .disk = false},
           route_case{.route = "disk", .strip = "ioq", .disk = true},
           route_case{.route = "auto", .strip = "o", .disk = false},
           route_case{.route = "auto", .strip = "io", .disk = true},
       }) {
    const std::string strip_value = strip;
    const ScopedEnvVar chunk_size({
        .name = "SPRING2_REORDER_CHUNK_SIZE",
        .value = chunked ? "500" : "50000000",
    });
    const std::string log = dir + "/compress.log";
    std::vector<std::string> compress_command{
        spring_binary(),
        "-c",
        "--R1",
        paths.at(0),
        "--R2",
        paths.at(1),
        "--R3",
        paths.at(2),
        "--I1",
        paths.at(3),
        "--I2",
        paths.at(4),
        "-o",
        archive,
        "-t",
        "2",
    };
    if (!strip_value.empty()) {
      compress_command.insert(compress_command.end(), {"--strip", strip_value});
    }
    compress_command.insert(compress_command.end(),
                            {"--compression-route", route});
    if (chunked) {
      compress_command.insert(compress_command.end(),
                              {
                                  "--tmp-dir",
                                  disk_workspace,
                                  "-m",
                                  std::string(route) == "auto" ? "0.2" : "2",
                              });
    } else {
      compress_command.insert(compress_command.end(),
                              {"--tmp-dir", blocked_workspace, "-m", "8"});
    }
    compress_command.insert(compress_command.end(), {"-v", "info"});
    REQUIRE(system_status(compress_command, log) == 0);
    check_grouped_route_log(dir, route, chunked);
    check_grouped_order_archive(archive, expected, strip_value);
    if (std::string(route) == "memory") {
      check_ordered_grouped_output(dir, paths);
    }
  }
  CHECK(read_file_binary(blocked_workspace) == "unchanged");
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      paths.at(0),
      "--R2",
      paths.at(1),
      "--R3",
      paths.at(1),
      "--I1",
      paths.at(3),
      "-o",
      archive,
      "-t",
      "2",
      "--strip",
      "io",
      "--audit",
  });
  check_grouped_order_audit(archive, kGroupedOrderReadCount);
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      paths.at(0),
      "--R2",
      paths.at(1),
      "--R3",
      paths.at(0),
      "-o",
      archive,
      "-t",
      "2",
      "--strip",
      "o",
  });
  const std::string alias1 = dir + "/alias1.fastq";
  const std::string alias2 = dir + "/alias2.fastq";
  const std::string alias3 = dir + "/alias3.fastq";
  run_spring({
      spring_binary(),
      "-d",
      "-i",
      archive,
      "-o",
      alias1,
      alias2,
      alias3,
      "-t",
      "1",
  });
  check_bytes_equal(read_file_binary(alias1), read_file_binary(alias3),
                    "unordered R1 alias");
  const std::string short_index = dir + "/short.fastq";
  {
    std::ofstream out(short_index, std::ios::binary);
    out << "@one\nACGT\n+\nIIII\n";
    REQUIRE(static_cast<bool>(out));
  }
  const std::string existing = dir + "/existing.sp";
  {
    std::ofstream out(existing, std::ios::binary);
    out << "existing archive";
  }
  const std::string log = dir + "/failure.log";
  CHECK(system_status({spring_binary(), "-c", "--R1", paths.at(0), "--R2",
                       paths.at(1), "--I1", short_index, "--strip", "o", "-o",
                       existing, "-t", "1"},
                      log) != 0);
  CHECK(read_file_binary(log).find("different read counts") !=
        std::string::npos);
  CHECK(read_file_binary(existing) == "existing archive");
  fs::remove_all(dir);
}

TEST_CASE("Shared ordering preserves FASTQ end-of-file formatting") {
  const std::string dir = "grouped_shared_format_test_tmp";
  fs::create_directories(dir);
  const auto order = fs::path(dir) / "order";
  constexpr uint32_t kSharedOrderEntries = 6;
  spring::write_grouped_shared_order({2, 3, 0, 4, 1, kSharedOrderEntries - 1},
                                     {}, kSharedOrderEntries, order);
  const std::string input = dir + "/input.fastq";
  const auto output = fs::path(dir) / "ordered.fastq";
  const std::string first = "@a\r\nA\r\n+\r\nI\r\n";
  const std::string second = "@b\r\nC\r\n+\r\nI\r\n";
  const std::string third = "@c\r\nG\r\n+\r\nI";
  {
    std::ofstream out(input, std::ios::binary);
    out << first << second << third;
    REQUIRE(static_cast<bool>(out));
  }
  spring::stage_grouped_lane_in_shared_order({
      .input = input,
      .order = order,
      .output = output,
      .scratch = fs::path(dir) / "scratch",
  });
  std::string expected = third;
  expected += "\r\n";
  expected += first;
  expected += second.substr(0, second.size() - 2);
  CHECK(read_file_binary(output.string()) == expected);
  CHECK(spring::reorder_grouped_lane_in_memory(input, {2, 0, 1}) ==
        read_file_binary(output.string()));
  {
    std::ofstream out(input, std::ios::binary);
    out << first << second << third << "\r\n\r\n";
    REQUIRE(static_cast<bool>(out));
  }
  spring::stage_grouped_lane_in_shared_order({
      .input = input,
      .order = order,
      .output = output,
      .scratch = fs::path(dir) / "scratch",
  });
  expected = third;
  expected += "\r\n";
  expected += first;
  expected += second;
  expected += "\r\n";
  CHECK(read_file_binary(output.string()) == expected);
  CHECK(spring::reorder_grouped_lane_in_memory(input, {2, 0, 1}) ==
        read_file_binary(output.string()));
  fs::remove_all(dir);
}

struct grouped_fasta_records {
  ReadRecord first_read;
  ReadRecord second_read;
  ReadRecord third_read;
  ReadRecord index_read;
};

void check_grouped_fasta_sequences(const grouped_fasta_records &records) {
  CHECK(records.first_read.sequence == records.second_read.sequence);
  CHECK(records.first_read.sequence == records.third_read.sequence);
  CHECK(records.first_read.sequence == records.index_read.sequence);
}

void check_grouped_fasta_records(SpringReader &reads, SpringReader &read3,
                                 SpringReader &index) {
  grouped_fasta_records records;
  for (int i = 0; i < kGroupedFastaReadCount; ++i) {
    REQUIRE(reads.next(records.first_read, records.second_read));
    REQUIRE(read3.next(records.third_read));
    REQUIRE(index.next(records.index_read));
    check_grouped_fasta_sequences(records);
  }
  CHECK_FALSE(reads.next(records.first_read, records.second_read));
  CHECK_FALSE(read3.next(records.third_read));
  CHECK_FALSE(index.next(records.index_read));
}

void check_grouped_fasta_archive(const std::string &archive) {
  SpringReader reads(archive, spring::SpringReaderLane::Reads, 1);
  SpringReader read3(archive, spring::SpringReaderLane::Read3, 1);
  SpringReader index(archive, spring::SpringReaderLane::Index, 1);
  CHECK(reads.params().encoding.long_flag);
  CHECK(read3.params().gzip.streams.at(0).was_gzipped);
  CHECK(read3.params().read_info.input_filename_1 == "r3.fa.gz");
  CHECK(index.params().gzip.streams.at(0).is_bgzf);
  check_grouped_fasta_records(reads, read3, index);
}

TEST_CASE("Shared grouped ordering supports long FASTA and BGZF input") {
  const std::string dir = "grouped_shared_fasta_test_tmp";
  fs::create_directories(dir);
  const std::string r1 = dir + "/r1.fa";
  const std::string r2 = dir + "/r2.fa";
  const std::string r3 = dir + "/r3.fa.gz";
  const std::string i1 = dir + "/i1.fa.gz";
  const std::string archive = dir + "/test.sp";
  std::string first;
  std::string second;
  for (int i = 0; i < kGroupedFastaReadCount; ++i) {
    const std::string header = ">read" + std::to_string(i) + "\r\n";
    const std::string sequence =
        std::string(static_cast<size_t>(i + 1), 'A') + "cGTACGTACGTACGT";
    first += header;
    first += sequence.substr(0, kGroupedFastaLineSplit);
    first += "\r\n";
    first += sequence.substr(kGroupedFastaLineSplit);
    first += "\r\n";
    second += header + sequence + "\r\n";
  }
  {
    std::ofstream out1(r1, std::ios::binary);
    std::ofstream out2(r2, std::ios::binary);
    std::ofstream out3(r3, std::ios::binary);
    std::ofstream outi(i1, std::ios::binary);
    out1 << first;
    out2 << second;
    out3 << spring::gzip_compress_string(first, 1);
    for (const auto &block : spring::bgzf_compress_buffer(second, 1)) {
      outi << block;
    }
    outi << spring::bgzf_eof_block();
    REQUIRE(static_cast<bool>(out1));
    REQUIRE(static_cast<bool>(out2));
    REQUIRE(static_cast<bool>(out3));
    REQUIRE(static_cast<bool>(outi));
  }
  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      r1,
      "--R2",
      r2,
      "--R3",
      r3,
      "--I1",
      i1,
      "-o",
      archive,
      "-t",
      "1",
      "--strip",
      "io",
      "--compression-route",
      "memory",
  });
  check_grouped_fasta_archive(archive);
  const std::string out1 = dir + "/out1.fa";
  const std::string out2 = dir + "/out2.fa";
  const std::string out3 = dir + "/out3.fa.gz";
  const std::string outi = dir + "/outi.fa.gz";
  run_spring({
      spring_binary(),
      "-d",
      "-i",
      archive,
      "-o",
      out1,
      out2,
      out3,
      outi,
      "-t",
      "1",
  });
  CHECK_FALSE(read_gzip_file_binary(out3).empty());
  CHECK_FALSE(read_gzip_file_binary(outi).empty());
  const std::string bgzf = read_file_binary(outi);
  constexpr std::size_t kBgzfExtraIdOffset = 12;
  REQUIRE(bgzf.size() > kBgzfExtraIdOffset + 2);
  CHECK(bgzf.at(kBgzfExtraIdOffset) == 'B');
  CHECK(bgzf.at(kBgzfExtraIdOffset + 1) == 'C');
  fs::remove_all(dir);
}

} // namespace
