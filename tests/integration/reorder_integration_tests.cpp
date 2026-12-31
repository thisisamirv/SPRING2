#include "app/command_api.h"
#include "app/command_internal.h"
#include "archive/fs_utils.h"
#include "command_line.h"
#include "common/progress.h"
#include "compression_storage_types.h"
#include "doctest/doctest.h"
#include "fastq_fixtures.h"
#include "filesystem_helpers.h"
#include "test_environment.h"
#include "test_file_io.h"
#include "test_resources.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
using test_support::check_bytes_equal;
using test_support::create_custom_fastq;
using test_support::create_gzip_copy;
using test_support::create_late_long_fastq;
using test_support::read_file_binary;
using test_support::run_spring;
using test_support::sample_asset_path;
using test_support::ScopedCoutCapture;
using test_support::ScopedEnvVar;
using test_support::spring_binary;
using test_support::system_status;
using test_support::write_fastq_record;

namespace {

enum class ChunkOrderFixture : uint8_t { Random, Aligned, UnevenN };

constexpr uint32_t kChunkOrderSeed = 9382U;
constexpr uint32_t kAlignedTemplateSeed = 751U;
constexpr int kChunkOrderReadLength = 150;
constexpr int kChunkOrderRecords = 200;
constexpr std::size_t kAlignedTagBases = 8;
constexpr std::size_t kUnevenNIndex = 37;
constexpr int kQualityBias = 53;
constexpr int kFirstMateAmbiguousBasePeriod = 13;
constexpr int kSecondMateAmbiguousBasePeriod = 7;
constexpr int kQualityMateMultiplier = 5;
constexpr int kQualityRange = 21;

void create_chunk_order_fastq(const std::string &path, const int mate,
                              const ChunkOrderFixture fixture,
                              const int num_records = kChunkOrderRecords,
                              const bool complex_ids = false) {
  static constexpr std::array<char, 4> kBases{'A', 'C', 'G', 'T'};
  std::mt19937 rng(kChunkOrderSeed + static_cast<uint32_t>(mate));
  // Both mates must share one deterministic aligned template.
  // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
  std::mt19937 template_rng(kAlignedTemplateSeed);
  std::uniform_int_distribution<int> base_distribution(0, 3);
  const auto random_base = [&](std::mt19937 &generator) -> char {
    return kBases.at(static_cast<std::size_t>(base_distribution(generator)));
  };

  std::string aligned_template(kChunkOrderReadLength, 'A');
  std::ranges::generate(aligned_template,
                        [&] { return random_base(template_rng); });

  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < num_records; ++record) {
    std::string sequence(kChunkOrderReadLength, 'A');
    std::ranges::generate(sequence, [&] { return random_base(rng); });

    if (fixture == ChunkOrderFixture::Aligned) {
      sequence = aligned_template;
      const auto tag =
          static_cast<uint32_t>(record + ((mate - 1) * num_records));
      for (std::size_t base_index = 0; base_index < kAlignedTagBases;
           ++base_index) {
        const auto base_selector =
            static_cast<std::size_t>((tag >> (2U * base_index)) & 3U);
        sequence.at(base_index) = kBases.at(base_selector);
      }
    }
    if (fixture == ChunkOrderFixture::UnevenN &&
        record % (mate == 1 ? kFirstMateAmbiguousBasePeriod
                            : kSecondMateAmbiguousBasePeriod) ==
            0) {
      sequence.at(kUnevenNIndex) = 'N';
    }

    std::string quality(kChunkOrderReadLength, '!');
    for (int base_index = 0; base_index < kChunkOrderReadLength; ++base_index) {
      const int quality_offset =
          (((record * 3) + base_index + (mate * kQualityMateMultiplier)) %
           kQualityRange);
      quality.at(static_cast<std::size_t>(base_index)) =
          static_cast<char>(kQualityBias + quality_offset);
    }
    const std::string id =
        complex_ids
            ? "@A00123:42:HGLX:1:1101:1234:" + std::to_string(record + 1) +
                  " " + std::to_string(mate) + ":N:0:ACGT+TGCA"
            : "@pair" + std::to_string(record + 1) + "/" + std::to_string(mate);
    write_fastq_record(output, id, sequence, quality, false, false);
  }
}

TEST_CASE(
    "Paired gzip reads with varied qualities and complex IDs round-trip") {
  const std::string test_dir = "paired_complex_gzip_test_tmp";
  const std::string r1 = test_dir + "/input_R1.fastq";
  const std::string r2 = test_dir + "/input_R2.fastq";
  const std::string gz1 = r1 + ".gz";
  const std::string gz2 = r2 + ".gz";
  const std::string archive = test_dir + "/archive.sp";
  const std::string out1 = test_dir + "/output_R1.fastq";
  const std::string out2 = test_dir + "/output_R2.fastq";

  fs::create_directories(test_dir);
  constexpr int kRecords = 512;
  constexpr int kHighestGzipLevel = 9;
  create_chunk_order_fastq(r1, 1, ChunkOrderFixture::Aligned, kRecords, true);
  create_chunk_order_fastq(r2, 2, ChunkOrderFixture::Aligned, kRecords, true);
  create_gzip_copy({.input_path = r1, .output_path = gz1, .level = 1});
  create_gzip_copy(
      {.input_path = r2, .output_path = gz2, .level = kHighestGzipLevel});

  run_spring({
      spring_binary(),
      "-c",
      "--R1",
      gz1,
      "--R2",
      gz2,
      "-o",
      archive,
      "-t",
      "4",
      "-r",
      "memory",
      "-q",
      "lossless",
      "--audit",
  });
  run_spring({
      spring_binary(),
      "-d",
      "-uz",
      "-i",
      archive,
      "-o",
      out1,
      out2,
      "-t",
      "4",
      "--audit",
  });
  check_bytes_equal(read_file_binary(out1), read_file_binary(r1),
                    "complex gzip R1 round-trip");
  check_bytes_equal(read_file_binary(out2), read_file_binary(r2),
                    "complex gzip R2 round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Reorder stage info logs appear in verbose compression") {
  const std::string test_dir = "reorder_log_test_tmp";
  const std::string input = sample_asset_path("fixture_4.fastq");
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-t", "1", "-m", "1024", "-v", "info"},
                        log) == 0);

  const std::string log_contents = read_file_binary(log);
  // "Reordering reads" fires before the parallel region; "Reorder pass time:"
  // fires after it.  Both must appear to prove the log path is active.
  CHECK(log_contents.find("Reordering reads") != std::string::npos);
  CHECK(log_contents.find("Reorder pass time:") != std::string::npos);
  CHECK(log_contents.find("Reorder dictionary stage time:") !=
        std::string::npos);

  fs::remove_all(test_dir);
}

TEST_CASE("Maxshift cap log fires for reads longer than 100 bp") {
  const std::string test_dir = "maxshift_cap_log_test_tmp";
  const std::string input = test_dir + "/long_reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  fs::create_directories(test_dir);
  // 120 bp + --level < 6 selects coarse search: maxshift=min(60,50)=50,
  // shift_step=2. Default level 6 keeps Illumina-scale reads in dense mode.
  constexpr int kMaxshiftRecords = 200;
  constexpr int kMaxshiftReadLength = 120;
  create_custom_fastq(input, kMaxshiftRecords, false, false,
                      kMaxshiftReadLength);

  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-t", "1", "-l", "5", "-m", "1024", "-v", "info"},
                        log) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(
      log_contents.find("Reorder shift search: coarse (step=2, maxshift=50") !=
      std::string::npos);

  fs::remove_all(test_dir);
}

TEST_CASE(
    "Disk-path staging log appears when preprocessing members are staged") {
  const std::string test_dir = "staging_log_test_tmp";
  const std::string input = sample_asset_path("fixture_4.fastq");
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-t", "1", "-m", "1", "-r", "disk", "-v", "info"},
                        log) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("preprocess archive members to work directory") !=
        std::string::npos);
  CHECK(log_contents.find("Staging done.") != std::string::npos);
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Disk preprocessing removes only redundant paired ID blocks") {
  constexpr int kRecords = 32;
  for (const bool long_reads : {false, true}) {
    for (const bool matching_ids : {false, true}) {
      CAPTURE(long_reads);
      CAPTURE(matching_ids);
      const std::string test_dir =
          std::string("disk_paired_ids_") + (long_reads ? "long_" : "short_") +
          (matching_ids ? "matching" : "different") + "_tmp";
      const std::string r1 = test_dir + "/input_R1.fastq";
      const std::string r2 = test_dir + "/input_R2.fastq";
      const std::string archive = test_dir + "/archive.sp";
      const std::string out1 = test_dir + "/output_R1.fastq";
      const std::string out2 = test_dir + "/output_R2.fastq";
      fs::create_directories(test_dir);
      {
        std::ofstream mate1(r1, std::ios::binary);
        std::ofstream mate2(r2, std::ios::binary);
        const std::size_t length = long_reads ? 600 : 150;
        const std::string sequence(length, 'A');
        const std::string quality(length, 'I');
        for (int record = 0; record < kRecords; ++record) {
          const std::string id = "@pair" + std::to_string(record);
          write_fastq_record(mate1, id + "/1", sequence, quality, false, false);
          const std::string mate2_id = !matching_ids && record == kRecords - 1
                                           ? "@different/2"
                                           : id + "/2";
          write_fastq_record(mate2, mate2_id, sequence, quality, false, false);
        }
      }

      run_spring({
          spring_binary(),
          "-c",
          "--R1",
          r1,
          "--R2",
          r2,
          "-o",
          archive,
          "-t",
          "1",
          "-m",
          "1",
          "-r",
          "disk",
          "-q",
          "lossless",
      });
      const auto members = spring::read_all_files_from_tar_memory(archive);
      bool has_mate2_ids = false;
      for (const auto &[name, contents] : members) {
        if (name.starts_with("id_2.")) {
          has_mate2_ids = true;
        }
      }
      CHECK(has_mate2_ids == !matching_ids);
      run_spring(
          {spring_binary(), "-d", "-i", archive, "-o", out1, out2, "-t", "1"});
      check_bytes_equal(read_file_binary(out1), read_file_binary(r1),
                        "disk paired ID R1 round-trip");
      check_bytes_equal(read_file_binary(out2), read_file_binary(r2),
                        "disk paired ID R2 round-trip");
      fs::remove_all(test_dir);
    }
  }
}

TEST_CASE("Chunked reorder log fires when chunk size threshold is exceeded") {
  const std::string test_dir = "chunked_reorder_log_test_tmp";
  const std::string input = test_dir + "/reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";
  const std::string restored = test_dir + "/decomp/out.fastq";

  fs::create_directories(test_dir);
  // 200 reads, 75 bp — comfortably above the forced chunk size of 10.
  constexpr int kChunkedReorderRecords = 200;
  constexpr int kChunkedReorderReadLength = 75;
  create_custom_fastq(input, kChunkedReorderRecords, false, false,
                      kChunkedReorderReadLength);

  // Force chunk size to 10 so a 200-read FASTQ triggers multi-chunk reorder.
  const test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "10"});

  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-t", "1", "-m", "1024", "-v", "info"},
                        log) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("splitting") != std::string::npos);
  CHECK(log_contents.find("chunks of up to 10 reads") != std::string::npos);
  CHECK(log_contents.find("Reorder chunk 1") != std::string::npos);

  // Verify the archive decompresses correctly even after chunked reorder.
  fs::create_directories(test_dir + "/decomp");
  REQUIRE(system_status({spring_binary(), "-d", "-i", archive, "-o", restored},
                        log) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "chunked reorder round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Chunked reorder handles chunks without eligible dictionary reads") {
  const std::string test_dir = "chunked_short_dictionary_test_tmp";
  const std::string input = test_dir + "/reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string restored = test_dir + "/restored.fastq";
  const std::string log = test_dir + "/out.log";
  fs::create_directories(test_dir);
  constexpr int kShortRecords = 100;
  constexpr int kShortLength = 20;
  constexpr int kLongLength = 100;
  create_late_long_fastq({
      .path = input,
      .short_records = kShortRecords,
      .total_records = kShortRecords + 1,
      .short_len = kShortLength,
      .long_len = kLongLength,
  });
  const test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "100"});
  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-t", "1", "-v", "info"},
                        log) == 0);
  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("chunks of up to 100 reads") != std::string::npos);
  CHECK(log_contents.find("Reorder chunk 1") != std::string::npos);
  REQUIRE(system_status(
              {spring_binary(), "-d", "-i", archive, "-o", restored, "-t", "1"},
              log) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "mixed-length chunk round-trip");
  const std::string disk_archive = test_dir + "/disk.sp";
  const std::string disk_restored = test_dir + "/disk_restored.fastq";
  REQUIRE(
      system_status({spring_binary(), "-c", "--R1", input, "-o", disk_archive,
                     "-r", "disk", "-m", "4", "-t", "1", "-v", "info"},
                    log) == 0);
  CHECK(read_file_binary(log).find(
            "Matching spilled singletons across reorder chunks") !=
        std::string::npos);
  run_spring({
      spring_binary(),
      "-d",
      "-i",
      disk_archive,
      "-o",
      disk_restored,
      "-t",
      "1",
  });
  check_bytes_equal(read_file_binary(disk_restored), read_file_binary(input),
                    "mixed-length disk chunk round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Paired multi-chunk reorder preserves mate record associations") {
  struct Variant {
    const char *name;
    ChunkOrderFixture fixture;
    const char *memory;
    int threads;
    bool expect_disk_path;
  };

  const std::vector<Variant> variants = {
      {
          .name = "singleton_memory",
          .fixture = ChunkOrderFixture::Random,
          .memory = "1024",
          .threads = 1,
          .expect_disk_path = false,
      },
      {
          .name = "aligned_disk",
          .fixture = ChunkOrderFixture::Aligned,
          .memory = "4",
          .threads = 4,
          .expect_disk_path = true,
      },
      {
          .name = "uneven_n_memory",
          .fixture = ChunkOrderFixture::UnevenN,
          .memory = "1024",
          .threads = 1,
          .expect_disk_path = false,
      },
      {
          .name = "uneven_n_disk",
          .fixture = ChunkOrderFixture::UnevenN,
          .memory = "4",
          .threads = 4,
          .expect_disk_path = true,
      },
  };

  for (const Variant &variant : variants) {
    CAPTURE(variant.name);
    const std::string test_dir =
        std::string("paired_chunk_order_") + variant.name + "_tmp";
    const std::string input_r1 = test_dir + "/input_R1.fastq";
    const std::string input_r2 = test_dir + "/input_R2.fastq";
    const std::string archive = test_dir + "/archive.sp";
    const std::string output_r1 = test_dir + "/output_R1.fastq";
    const std::string output_r2 = test_dir + "/output_R2.fastq";
    const std::string log = test_dir + "/compress.log";

    fs::remove_all(test_dir);
    fs::create_directories(test_dir);
    create_chunk_order_fastq(input_r1, 1, variant.fixture);
    create_chunk_order_fastq(input_r2, 2, variant.fixture);

    const test_support::ScopedEnvVar chunk_size(
        {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "100"});

    std::vector<std::string> compress_cmd{
        spring_binary(),
        "-c",
        "--R1",
        input_r1,
        "--R2",
        input_r2,
        "-o",
        archive,
        "-t",
        std::to_string(variant.threads),
        "-m",
        variant.memory,
    };
    if (variant.expect_disk_path) {
      compress_cmd.insert(compress_cmd.end(), {"-r", "disk"});
    }
    compress_cmd.insert(compress_cmd.end(),
                        {"-q", "lossless", "--audit", "-v", "info"});
    const int compress_status = system_status(compress_cmd, log);

    REQUIRE(compress_status == 0);
    const std::string log_contents = read_file_binary(log);
    CHECK(log_contents.find("Reorder chunk 2") != std::string::npos);
    CHECK(log_contents.find("Audit verified digests:") != std::string::npos);
    const bool used_disk_path =
        log_contents.find("Disk-backed compression path selected") !=
        std::string::npos;
    CHECK(used_disk_path == variant.expect_disk_path);

    run_spring({
        spring_binary(),
        "-d",
        "-uz",
        "-i",
        archive,
        "-o",
        output_r1,
        output_r2,
        "-t",
        std::to_string(variant.threads),
    });
    check_bytes_equal(read_file_binary(output_r1), read_file_binary(input_r1),
                      "paired multi-chunk R1 round-trip");
    check_bytes_equal(read_file_binary(output_r2), read_file_binary(input_r2),
                      "paired multi-chunk R2 round-trip");

    fs::remove_all(test_dir);
  }
}

TEST_CASE("Disk similarity partitions preserve paired variable-length reads") {
  const std::string test_dir = "similarity_partition_test_tmp";
  const std::string r1 = test_dir + "/input_R1.fastq";
  const std::string r2 = test_dir + "/input_R2.fastq";
  const std::string archive = test_dir + "/archive.sp";
  const std::string out1 = test_dir + "/output_R1.fastq";
  const std::string out2 = test_dir + "/output_R2.fastq";
  const std::string log = test_dir + "/compress.log";
  fs::create_directories(test_dir);

  constexpr std::array<std::string_view, 4> kSequences{
      "ACGTACGT",
      "ACGTACGTACGTACGTACGTACGT",
      "TGCATGCATGCATGCATGCATGCA",
      "ACGTACGTNCGTACGTACGTACGT",
  };
  std::array<std::ofstream, 2> outputs{
      std::ofstream(r1, std::ios::binary),
      std::ofstream(r2, std::ios::binary),
  };
  constexpr int kRecords = 40;
  for (int record = 0; record < kRecords; ++record) {
    for (size_t mate = 0; mate < outputs.size(); ++mate) {
      const auto sequence = kSequences.at((static_cast<size_t>(record) + mate) %
                                          kSequences.size());
      const std::string quality(sequence.size(),
                                static_cast<char>('!' + (record % kRecords)));
      write_fastq_record(outputs.at(mate),
                         "@pair" + std::to_string(record) + "/" +
                             std::to_string(mate + 1),
                         std::string(sequence), quality, false, false);
    }
  }
  for (auto &output : outputs) {
    output.close();
    REQUIRE(output);
  }

  const ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "7"});
  REQUIRE(system_status({spring_binary(), "-c", "--R1", r1, "--R2", r2, "-o",
                         archive, "-r", "disk", "-m", "4", "-t", "1", "-q",
                         "lossless", "--audit", "-v", "info"},
                        log) == 0);
  CHECK(read_file_binary(log).find(
            "Partitioning disk-backed reads by similarity") !=
        std::string::npos);
  run_spring({
      spring_binary(),
      "-d",
      "-uz",
      "-i",
      archive,
      "-o",
      out1,
      out2,
      "-t",
      "1",
      "--audit",
  });
  check_bytes_equal(read_file_binary(out1), read_file_binary(r1),
                    "partitioned paired R1 round-trip");
  check_bytes_equal(read_file_binary(out2), read_file_binary(r2),
                    "partitioned paired R2 round-trip");
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));
  fs::remove_all(test_dir);
}

TEST_CASE("Disk reorder matches singleton reads across original chunks") {
  const std::string test_dir = "cross_chunk_singleton_test_tmp";
  const std::string r1 = test_dir + "/input_R1.fastq";
  const std::string r2 = test_dir + "/input_R2.fastq";
  const std::string archive = test_dir + "/archive.sp";
  const std::string out1 = test_dir + "/output_R1.fastq";
  const std::string out2 = test_dir + "/output_R2.fastq";
  const std::string log = test_dir + "/compress.log";
  fs::create_directories(test_dir);

  constexpr int kUniquePerMate = 64;
  constexpr int kLength = 150;
  constexpr std::array<char, 4> kBases{'A', 'C', 'G', 'T'};
  // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
  std::mt19937 rng(kChunkOrderSeed);
  std::uniform_int_distribution<int> base(0, 3);
  std::array<std::vector<std::string>, 2> sequences;
  for (auto &mate : sequences) {
    for (int index = 0; index < kUniquePerMate; ++index) {
      std::string sequence(kLength, 'A');
      std::ranges::generate(
          sequence, [&] { return kBases.at(static_cast<size_t>(base(rng))); });
      mate.push_back(sequence);
    }
  }
  std::array<std::ofstream, 2> outputs{
      std::ofstream(r1, std::ios::binary),
      std::ofstream(r2, std::ios::binary),
  };
  for (int record = 0; record < 2 * kUniquePerMate; ++record) {
    for (size_t mate = 0; mate < outputs.size(); ++mate) {
      const auto &sequence =
          sequences.at(mate).at(static_cast<size_t>(record % kUniquePerMate));
      const std::string quality(kLength,
                                static_cast<char>('!' + (record % 40)));
      write_fastq_record(outputs.at(mate),
                         "@pair" + std::to_string(record) + "/" +
                             std::to_string(mate + 1),
                         sequence, quality, false, false);
    }
  }
  for (auto &output : outputs) {
    output.close();
    REQUIRE(output);
  }

  const ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "128"});
  REQUIRE(system_status({spring_binary(), "-c", "--R1", r1, "--R2", r2, "-o",
                         archive, "-r", "disk", "-m", "4", "-t", "1", "-q",
                         "lossless", "--audit", "-v", "info"},
                        log) == 0);
  const std::string contents = read_file_binary(log);
  const std::string marker = "Cross-chunk reorder incorporated ";
  const auto pos = contents.find(marker);
  REQUIRE(pos != std::string::npos);
  CHECK(std::stoul(contents.substr(pos + marker.size())) > 0);
  run_spring({
      spring_binary(),
      "-d",
      "-uz",
      "-i",
      archive,
      "-o",
      out1,
      out2,
      "-t",
      "1",
      "--audit",
  });
  check_bytes_equal(read_file_binary(out1), read_file_binary(r1),
                    "cross-chunk paired R1 round-trip");
  check_bytes_equal(read_file_binary(out2), read_file_binary(r2),
                    "cross-chunk paired R2 round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Disk reorder skips cross-chunk matching for a one-read cap") {
  const std::string test_dir = "cross_chunk_one_read_test_tmp";
  const std::string input = test_dir + "/input.fastq";
  const std::string archive = test_dir + "/archive.sp";
  const std::string output = test_dir + "/output.fastq";
  const std::string log = test_dir + "/compress.log";
  fs::create_directories(test_dir);
  constexpr int kReadLength = 75;
  create_custom_fastq(input, 4, false, false, kReadLength);
  const ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "1"});
  REQUIRE(system_status({spring_binary(), "-c", "--R1", input, "-o", archive,
                         "-r", "disk", "-m", "4", "-t", "1", "-v", "info"},
                        log) == 0);
  const std::string contents = read_file_binary(log);
  CHECK(contents.find("Reorder chunk 2") != std::string::npos);
  CHECK(contents.find("Matching spilled singletons across reorder chunks") ==
        std::string::npos);
  run_spring({spring_binary(), "-d", "-i", archive, "-o", output});
  check_bytes_equal(read_file_binary(output), read_file_binary(input),
                    "one-read chunk round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Chunked reorder spills streams and singletons to disk (disk_path)") {
  const std::string test_dir = "chunked_reorder_spill_test_tmp";
  const std::string input = test_dir + "/reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string restored = test_dir + "/decomp/out.fastq";

  fs::create_directories(test_dir);
  // 300 reads, 75 bp (all distinct so most will be singletons).
  constexpr int kSpillRecords = 300;
  constexpr int kSpillReadLength = 75;
  create_custom_fastq(input, kSpillRecords, false, false, kSpillReadLength);

  // Keep preprocessing in memory while forcing reordering to disk; this
  // exercises spilling the in-memory read streams at the reorder boundary.
  const test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "10"});

  spring::CompressOptions options;
  options.input_paths = {input};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::info;
  auto plan = spring::build_compression_storage_plan(
      options.input_paths, test_support::kGenerousMemoryBudgetGiB,
      spring::CompressionStorageRoute::memory);
  plan.stages.reordering = spring::compression_storage_path::disk_path;
  std::ostringstream captured_output;
  {
    const ScopedCoutCapture capture(captured_output);
    spring::compress_standard_with_storage_plan(options, plan);
  }
  const std::string log_contents = captured_output.str();
  CHECK(log_contents.find("Spilled read stream 0") != std::string::npos);
  CHECK(log_contents.find("freed from RAM") != std::string::npos);
  CHECK(log_contents.find("pre-spilled to") != std::string::npos);

  // Verify round-trip correctness after chunked spill reorder.
  fs::create_directories(test_dir + "/decomp");
  REQUIRE(system_status(
              {spring_binary(), "-d", "-i", archive, "-o", restored}) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "chunked spill reorder round-trip");

  fs::remove_all(test_dir);
}

} // namespace
