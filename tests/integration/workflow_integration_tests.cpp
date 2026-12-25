// Merged workflow / storage-path / reader integration tests.
#include "app/command_api.h"
#include "app/command_internal.h"
#include "archive/archive_integrity.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_preview.h"
#include "archive/integrity_utils.h"
#include "common/params.h"
#include "common/progress.h"
#include "common/stream_modes.h"
#include "compression_storage_types.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "integration_test_support.h"
#include "upgrade/workflow/upgrade_verification.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

// --- from storage_path_integration_tests.cpp ---

namespace fs = std::filesystem;
using integration_test_support::check_bytes_equal;
using integration_test_support::create_custom_fastq;
using integration_test_support::create_custom_paired_fastqs;
using integration_test_support::create_delayed_crlf_fastq;
using integration_test_support::create_dummy_fastq;
using integration_test_support::create_gzip_copy;
using integration_test_support::create_late_long_fastq;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::read_gzip_file_binary;
using integration_test_support::run_spring;
using integration_test_support::ScopedEnvVar;
using integration_test_support::spring_exe;
using integration_test_support::system_status;
using integration_test_support::write_fastq_record;

TEST_CASE("Previously binned quality is recorded without rebinning") {
  const fs::path dir = "upgrade_quality_provenance_test_tmp";
  fs::create_directories(dir);
  const std::string input = (dir / "input.fastq").string();
  const std::string archive = (dir / "output.sp").string();
  const std::string restored = (dir / "restored.fastq").string();
  const std::string records = "@read\nACGT\n+\n++++\n";
  std::ofstream(input, std::ios::binary) << records;
  spring::CompressionSourceMetadata source;
  source.quality.bin_thr_flag = true;
  source.quality.bin_thr_thr = 10;
  source.quality.bin_thr_low = 10;
  source.quality.bin_thr_high = 20;
  source.input_filename_1 = "original.fastq";
  spring::CompressOptions options;
  options.input_paths = {input};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  options.source_metadata = source;
  spring::compress(options);
  spring::decompress({archive}, {restored}, 1, spring::log_level::quiet);
  CHECK(read_file_binary(restored) == records);
  const auto members = spring::read_files_from_tar_memory(archive, {"cp.bin"});
  std::istringstream input_params(members.at("cp.bin"), std::ios::binary);
  spring::compression_params cp{};
  spring::read_compression_params(input_params, cp);
  CHECK(cp.quality.bin_thr_flag);
  CHECK(cp.quality.bin_thr_thr == 10);
  CHECK(cp.read_info.input_filename_1 == "original.fastq");
  fs::remove_all(dir);
}

TEST_CASE("Upgrade verification compares complete grouped tuples") {
  const fs::path dir = "upgrade_verify_tuples_test_tmp";
  fs::create_directories(dir);
  const auto path = [&](const char *name) { return (dir / name).string(); };
  const auto write = [&](const char *name, const std::string &text) {
    std::ofstream(path(name), std::ios::binary) << text;
  };
  const std::string a1 = "@a\nAC\n+\n!!\n";
  const std::string b1 = "@b\nTG\n+\n##\n";
  const std::string a2 = "@a\nGT\n+\n$$\n";
  const std::string b2 = "@b\nCA\n+\n%%\n";
  write("s1", a1 + b1 + a1);
  write("s2", a2 + b2 + a2);
  write("c1", b1 + a1 + a1);
  write("c2", b2 + a2 + a2);
  const std::vector<spring::UpgradeVerificationLane> lanes{
      {path("s1"), path("c1"), false, true, true},
      {path("s2"), path("c2"), false, true, true},
  };
  CHECK_NOTHROW(spring::verify_upgrade_records(lanes, false, dir));
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, true, dir),
                  std::runtime_error);
  write("c2", a2 + b2 + a2);
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, false, dir),
                  std::runtime_error);
  write("c1", b1 + b1 + a1);
  write("c2", b2 + b2 + a2);
  CHECK_THROWS_AS(spring::verify_upgrade_records(lanes, false, dir),
                  std::runtime_error);
  fs::remove_all(dir);
}

TEST_CASE("Upgrade verification merges unordered runs") {
  const fs::path dir = "upgrade_verify_runs_test_tmp";
  fs::create_directories(dir);
  const std::string source = (dir / "source.fastq").string();
  const std::string candidate = (dir / "candidate.fastq").string();
  {
    std::ofstream original(source, std::ios::binary);
    std::ofstream reversed(candidate, std::ios::binary);
    REQUIRE(original.is_open());
    REQUIRE(reversed.is_open());
    const std::string body =
        "\n" + std::string(200, 'A') + "\n+\n" + std::string(200, 'I') + "\n";
    constexpr int records = 23000;
    for (int i = 0; i < records; ++i) {
      original << '@' << i << body;
      reversed << '@' << (records - i - 1) << body;
    }
    REQUIRE(static_cast<bool>(original));
    REQUIRE(static_cast<bool>(reversed));
  }
  CHECK_NOTHROW(spring::verify_upgrade_records(
      {{source, candidate, false, true, true}}, false, dir));
  fs::remove_all(dir);
}

TEST_CASE("Upgrade preserves format-three text and gzip metadata") {
  const fs::path dir = "upgrade_format_three_test_tmp";
  fs::create_directories(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string gzip = (dir / "reads.fastq.gz").string();
  const std::string source = (dir / "source.sp").string();
  const std::string candidate = (dir / "candidate.sp").string();
  const std::string output = (dir / "output.fastq").string();
  const std::string text = "@first\r\nACGT\r\n+description\r\n!!!!\r\n"
                           "@second\nTGCA\n+\n####";
  std::ofstream(input, std::ios::binary) << text;
  create_gzip_copy({.input_path = input, .output_path = gzip, .level = 9});
  run_spring(spring_exe() + " -c --R1 " + q(gzip) + " -o " + q(source) +
             " -t 1 -n original-note");
  spring::UpgradeOptions options;
  options.input_path = source;
  options.output_path = candidate;
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  spring::upgrade(options);
  spring::decompress({candidate}, {output}, 1, spring::log_level::quiet, true);
  CHECK(read_file_binary(output) == text);
  {
    spring::SpringReader old_reader(source, 1);
    spring::SpringReader new_reader(candidate, 1);
    CHECK(new_reader.params().read_info.archive_format_version ==
          spring::ARCHIVE_FORMAT_VERSION_V3);
    CHECK(new_reader.params().read_info.note == "original-note");
    CHECK(new_reader.params().gzip.streams[0].was_gzipped);
    CHECK(new_reader.params().gzip.streams[0].compressed_size ==
          old_reader.params().gzip.streams[0].compressed_size);
  }
  fs::remove_all(dir);
}

namespace {

class ScopedCoutCapture {
public:
  explicit ScopedCoutCapture(std::ostream &output)
      : previous_(std::cout.rdbuf(output.rdbuf())) {}
  ~ScopedCoutCapture() noexcept {
    try {
      std::cout.rdbuf(previous_);
    } catch (...) {
      std::terminate();
    }
  }
  ScopedCoutCapture(const ScopedCoutCapture &) = delete;
  auto operator=(const ScopedCoutCapture &) -> ScopedCoutCapture & = delete;
  ScopedCoutCapture(ScopedCoutCapture &&) = delete;
  auto operator=(ScopedCoutCapture &&) -> ScopedCoutCapture & = delete;

private:
  std::streambuf *previous_;
};

auto sample_asset_path(const std::string &name) -> std::string {
#ifdef INTEGRATION_TEST_ASSET_DIR
  return (fs::path(INTEGRATION_TEST_ASSET_DIR) / name).generic_string();
#else
  return (fs::path("..") / ".." / "data" / "samples" / name).generic_string();
#endif
}

enum class ChunkOrderFixture : uint8_t { Random, Aligned, UnevenN };

constexpr uint32_t kChunkOrderSeed = 9382U;
constexpr uint32_t kAlignedTemplateSeed = 751U;
constexpr int kChunkOrderReadLength = 150;
constexpr int kChunkOrderRecords = 200;
constexpr std::size_t kAlignedTagBases = 8;
constexpr std::size_t kUnevenNIndex = 37;
constexpr int kQualityBias = 53;

auto random_base(std::mt19937 &generator,
                 std::uniform_int_distribution<int> &base_distribution,
                 const std::array<char, 4> &bases) -> char {
  return bases.at(static_cast<std::size_t>(base_distribution(generator)));
}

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

  std::string aligned_template(kChunkOrderReadLength, 'A');
  for (char &base : aligned_template) {
    base = random_base(template_rng, base_distribution, kBases);
  }

  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < num_records; ++record) {
    std::string sequence(kChunkOrderReadLength, 'A');
    for (char &base : sequence) {
      base = random_base(rng, base_distribution, kBases);
    }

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
        record % (mate == 1 ? 13 : 7) == 0) {
      sequence.at(kUnevenNIndex) = 'N';
    }

    std::string quality(kChunkOrderReadLength, '!');
    for (int base_index = 0; base_index < kChunkOrderReadLength; ++base_index) {
      const int quality_offset =
          (((record * 3) + base_index + (mate * 5)) % 21);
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
  create_chunk_order_fastq(r1, 1, ChunkOrderFixture::Aligned, kRecords, true);
  create_chunk_order_fastq(r2, 2, ChunkOrderFixture::Aligned, kRecords, true);
  create_gzip_copy({.input_path = r1, .output_path = gz1, .level = 1});
  create_gzip_copy({.input_path = r2, .output_path = gz2, .level = 9});

  run_spring(spring_exe() + " -c --R1 " + q(gz1) + " --R2 " + q(gz2) + " -o " +
             q(archive) + " -t 4 -r memory -q lossless --audit");
  run_spring(spring_exe() + " -d -u -i " + q(archive) + " -o " + q(out1) + " " +
             q(out2) + " -t 4 --audit");
  check_bytes_equal(read_file_binary(out1), read_file_binary(r1),
                    "complex gzip R1 round-trip");
  check_bytes_equal(read_file_binary(out2), read_file_binary(r2),
                    "complex gzip R2 round-trip");
  fs::remove_all(test_dir);
}

TEST_CASE("Single-end sample matches for memory_path and disk_path") {
  const std::string test_dir = "storage_path_single_test_tmp";
  const std::string input_fastq = sample_asset_path("fixture_4.fastq");
  const std::string memory_archive = test_dir + "/memory.sp";
  const std::string disk_archive = test_dir + "/disk.sp";
  const std::string memory_output = test_dir + "/memory.fastq";
  const std::string disk_output = test_dir + "/disk.fastq";
  const std::string memory_log = test_dir + "/memory.log";
  const std::string disk_log = test_dir + "/disk.log";

  REQUIRE(fs::exists(input_fastq));
  fs::create_directories(test_dir);

  const std::string memory_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(memory_archive) +
      " -t 1 -m 1024 > " + q(memory_log) + " 2>&1";
  const std::string disk_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(disk_archive) +
      " -t 1 -m 1 -r disk > " + q(disk_log) + " 2>&1";
  const std::string memory_decompress_cmd = spring_exe() + " -d -i " +
                                            q(memory_archive) + " -o " +
                                            q(memory_output) + " -t 1";
  const std::string disk_decompress_cmd = spring_exe() + " -d -i " +
                                          q(disk_archive) + " -o " +
                                          q(disk_output) + " -t 1";

  REQUIRE(system_status(memory_compress_cmd) == 0);
  REQUIRE(system_status(disk_compress_cmd) == 0);
  run_spring(memory_decompress_cmd);
  run_spring(disk_decompress_cmd);

  const std::string original_bytes = read_file_binary(input_fastq);
  check_bytes_equal(read_file_binary(memory_output), original_bytes,
                    "memory-path output");
  check_bytes_equal(read_file_binary(disk_output), original_bytes,
                    "disk-path output");
  check_bytes_equal(read_file_binary(memory_output),
                    read_file_binary(disk_output), "memory vs disk output");

  const std::string memory_log_output = read_file_binary(memory_log);
  const std::string disk_log_output = read_file_binary(disk_log);
  CHECK(memory_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") == std::string::npos);
  CHECK(disk_log_output.find("Disk-backed compression path selected "
                             "(--compression-route disk).") !=
        std::string::npos);
  CHECK_FALSE(fs::exists(disk_archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Each compression stage can independently use disk-backed storage") {
  const std::string test_dir = "independent_stage_storage_test_tmp";
  const std::string input = sample_asset_path("fixture_4.fastq");
  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  spring::CompressOptions options;
  options.input_paths = {input};
  options.output_paths = {test_dir + "/memory.sp"};
  options.num_threads = 1;
  options.strip_order = true;
  options.verbosity = spring::log_level::quiet;
  options.temp_dir = test_dir;
  spring::compression_storage_plan plan =
      spring::build_compression_storage_plan(
          options.input_paths, 1024.0, spring::CompressionStorageRoute::memory);
  plan.stages = spring::make_uniform_compression_stage_storage_plan(
      spring::compression_storage_path::memory_path);

  spring::compress_standard_with_storage_plan(options, plan);
  const std::string baseline_output = test_dir + "/memory.fastq";
  spring::decompress({options.output_paths.at(0)}, {baseline_output}, 1,
                     spring::log_level::quiet);
  const std::string baseline_bytes = read_file_binary(baseline_output);

  struct stage_route_case {
    const char *name;
    spring::compression_storage_path spring::compression_stage_storage_plan::*
        stage;
  };
  const std::array<stage_route_case, 6> cases = {
      {
          {
              .name = "preprocessing",
              .stage = &spring::compression_stage_storage_plan::preprocessing,
          },
          {
              .name = "reordering",
              .stage = &spring::compression_stage_storage_plan::reordering,
          },
          {
              .name = "encoding",
              .stage = &spring::compression_stage_storage_plan::encoding,
          },
          {
              .name = "quality-id",
              .stage = &spring::compression_stage_storage_plan::quality_id,
          },
          {
              .name = "stream-compression",
              .stage =
                  &spring::compression_stage_storage_plan::stream_compression,
          },
          {
              .name = "archive-staging",
              .stage = &spring::compression_stage_storage_plan::archive_staging,
          },
      },
  };

  for (const stage_route_case &route_case : cases) {
    const std::string case_name = route_case.name;
    std::string case_path = test_dir + "/";
    case_path += case_name;
    options.output_paths = {case_path + ".sp"};
    auto stage_plan = plan;
    stage_plan.stages.*route_case.stage =
        spring::compression_storage_path::disk_path;
    CHECK(stage_plan.stages.requires_disk_workspace());

    spring::compress_standard_with_storage_plan(options, stage_plan);
    const std::string output_path = case_path + ".fastq";
    spring::decompress({options.output_paths.at(0)}, {output_path}, 1,
                       spring::log_level::quiet);
    check_bytes_equal(read_file_binary(output_path), baseline_bytes,
                      (case_name + " disk-backed output").c_str());
    CHECK_FALSE(fs::exists(options.output_paths.at(0) + ".work-tmp"));
  }

  spring::CompressOptions ordered_options = options;
  ordered_options.strip_order = false;
  ordered_options.output_paths = {test_dir + "/ordered_memory.sp"};
  const auto ordered_plan = spring::build_compression_storage_plan(
      ordered_options.input_paths, 1024.0,
      spring::CompressionStorageRoute::memory);
  spring::compress_standard_with_storage_plan(ordered_options, ordered_plan);
  const std::string ordered_baseline_path = test_dir + "/ordered_memory.fastq";
  spring::decompress({ordered_options.output_paths.at(0)},
                     {ordered_baseline_path}, 1, spring::log_level::quiet);
  const std::string ordered_baseline_bytes =
      read_file_binary(ordered_baseline_path);

  auto ordered_disk_plan = ordered_plan;
  ordered_disk_plan.stages.preprocessing =
      spring::compression_storage_path::disk_path;
  ordered_options.output_paths = {test_dir + "/ordered_preprocessing_disk.sp"};
  spring::compress_standard_with_storage_plan(ordered_options,
                                              ordered_disk_plan);
  const std::string ordered_disk_path =
      test_dir + "/ordered_preprocessing_disk.fastq";
  spring::decompress({ordered_options.output_paths.at(0)}, {ordered_disk_path},
                     1, spring::log_level::quiet);
  check_bytes_equal(read_file_binary(ordered_disk_path), ordered_baseline_bytes,
                    "ordered preprocessing disk-backed output");
  CHECK_FALSE(fs::exists(ordered_options.output_paths.at(0) + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Paired sample matches for memory_path and disk_path") {
  const std::string test_dir = "storage_path_paired_test_tmp";
  const std::string input_r1 = sample_asset_path("fixture_4.fastq");
  const std::string input_r2 = sample_asset_path("fixture_8.fastq");
  const std::string memory_archive = test_dir + "/memory_paired.sp";
  const std::string disk_archive = test_dir + "/disk_paired.sp";
  const std::string memory_r1 = test_dir + "/memory_R1.fastq";
  const std::string memory_r2 = test_dir + "/memory_R2.fastq";
  const std::string disk_r1 = test_dir + "/disk_R1.fastq";
  const std::string disk_r2 = test_dir + "/disk_R2.fastq";
  const std::string memory_log = test_dir + "/memory_paired.log";
  const std::string disk_log = test_dir + "/disk_paired.log";

  REQUIRE(fs::exists(input_r1));
  REQUIRE(fs::exists(input_r2));
  fs::create_directories(test_dir);

  const std::string memory_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
      " -o " + q(memory_archive) + " -t 1 -m 1024 > " + q(memory_log) + " 2>&1";
  const std::string disk_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
      " -o " + q(disk_archive) + " -t 1 -m 1 -r disk > " + q(disk_log) +
      " 2>&1";
  const std::string memory_decompress_cmd =
      spring_exe() + " -d -i " + q(memory_archive) + " -o " + memory_r1 + " " +
      memory_r2 + " -t 1";
  const std::string disk_decompress_cmd = spring_exe() + " -d -i " +
                                          q(disk_archive) + " -o " + disk_r1 +
                                          " " + disk_r2 + " -t 1";

  REQUIRE(system_status(memory_compress_cmd) == 0);
  REQUIRE(system_status(disk_compress_cmd) == 0);
  run_spring(memory_decompress_cmd);
  run_spring(disk_decompress_cmd);

  const std::string original_r1 = read_file_binary(input_r1);
  const std::string original_r2 = read_file_binary(input_r2);
  check_bytes_equal(read_file_binary(memory_r1), original_r1, "memory-path R1");
  check_bytes_equal(read_file_binary(memory_r2), original_r2, "memory-path R2");
  check_bytes_equal(read_file_binary(disk_r1), original_r1, "disk-path R1");
  check_bytes_equal(read_file_binary(disk_r2), original_r2, "disk-path R2");

  const std::string memory_log_output = read_file_binary(memory_log);
  const std::string disk_log_output = read_file_binary(disk_log);
  CHECK(memory_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") == std::string::npos);
  CHECK(disk_log_output.find("Disk-backed compression path selected "
                             "(--compression-route disk).") !=
        std::string::npos);
  CHECK_FALSE(fs::exists(disk_archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Paired disk preprocessing batches mate N-read order writes") {
  const std::string test_dir = "paired_disk_n_order_test_tmp";
  const std::string input_r1 = test_dir + "/input_R1.fastq";
  const std::string input_r2 = test_dir + "/input_R2.fastq";
  const std::string archive = test_dir + "/disk.sp";
  const std::string output_r1 = test_dir + "/output_R1.fastq";
  const std::string output_r2 = test_dir + "/output_R2.fastq";
  constexpr int kRecords = 10000;
  constexpr std::size_t kReadLength = 80;
  constexpr std::array<char, 4> kBases{'A', 'C', 'G', 'T'};

  fs::create_directories(test_dir);
  std::ofstream r1(input_r1, std::ios::binary);
  std::ofstream r2(input_r2, std::ios::binary);
  REQUIRE(r1.is_open());
  REQUIRE(r2.is_open());
  for (int record = 0; record < kRecords; ++record) {
    std::string sequence(kReadLength, 'A');
    for (std::size_t base = 0; base < kReadLength; ++base) {
      sequence.at(base) = kBases.at(static_cast<std::size_t>(
          (record + static_cast<int>(base)) % kBases.size()));
    }
    std::string mate_1_sequence = sequence;
    std::string mate_2_sequence = sequence;
    mate_1_sequence.at(7) = 'N';
    mate_2_sequence.at(19) = 'N';
    const std::string quality(kReadLength, 'I');
    write_fastq_record(r1, "@n_read_" + std::to_string(record) + "/1",
                       mate_1_sequence, quality, false, false);
    write_fastq_record(r2, "@n_read_" + std::to_string(record) + "/2",
                       mate_2_sequence, quality, false, false);
  }
  r1.close();
  r2.close();

  run_spring(spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
             " -o " + q(archive) + " -t 1 --compression-route disk");
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output_r1) +
             " " + q(output_r2) + " -t 1");

  check_bytes_equal(read_file_binary(output_r1), read_file_binary(input_r1),
                    "disk-backed paired N-read R1");
  check_bytes_equal(read_file_binary(output_r2), read_file_binary(input_r2),
                    "disk-backed paired N-read R2");
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));
  fs::remove_all(test_dir);
}

TEST_CASE(
    "Disk-backed compression survives workspace write and cleanup failures") {
  const std::string test_dir = "compression_workspace_failure_test_tmp";
  const std::string input_fastq = sample_asset_path("fixture_4.fastq");
  const std::string archive = test_dir + "/output.sp";
  REQUIRE(fs::exists(input_fastq));
  fs::create_directories(test_dir);
  {
    std::ofstream existing_archive(archive, std::ios::binary);
    existing_archive << "existing archive sentinel";
  }

  spring::CompressOptions options;
  options.input_paths = {input_fastq};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  options.memory_cap_gb = 1;
  options.compression_route = spring::CompressionStorageRoute::disk;
  {
    const ScopedEnvVar failure_point({
        .name = "SPRING_TEST_FAILURE_POINT",
        .value = "compression-stage-write",
    });
    CHECK_THROWS(spring::compress(options));
  }
  CHECK(read_file_binary(archive) == "existing archive sentinel");
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));

  {
    const ScopedEnvVar failure_point({
        .name = "SPRING_TEST_FAILURE_POINT",
        .value = "compression-workdir-cleanup",
    });
    CHECK_NOTHROW(spring::compress(options));
  }
  CHECK(fs::file_size(archive) > 0);
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));
  fs::remove_all(test_dir);
}

TEST_CASE("Automatic compression retries on tracked memory-budget denial") {
  const std::string test_dir = "compression_memory_fallback_test_tmp";
  const std::string input_fastq = sample_asset_path("fixture_4.fastq");
  const std::string archive = test_dir + "/output.sp";
  const std::string restored = test_dir + "/restored.fastq";
  REQUIRE(fs::exists(input_fastq));
  fs::create_directories(test_dir);

  spring::CompressOptions options;
  options.input_paths = {input_fastq};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::quiet;
  options.memory_cap_gb = 1;
  {
    const ScopedEnvVar failure_point({
        .name = "SPRING_TEST_FAILURE_POINT",
        .value = "compression-memory-budget",
    });
    CHECK_NOTHROW(spring::compress(options));
  }
  CHECK(fs::file_size(archive) > 0);
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));
  spring::decompress({archive}, {restored}, 1, spring::log_level::quiet);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input_fastq),
                    "automatic disk fallback output");

  options.output_paths = {test_dir + "/forced-memory.sp"};
  options.compression_route = spring::CompressionStorageRoute::memory;
  {
    const ScopedEnvVar failure_point({
        .name = "SPRING_TEST_FAILURE_POINT",
        .value = "compression-memory-budget",
    });
    CHECK_THROWS_AS(spring::compress(options), std::runtime_error);
  }
  CHECK_FALSE(fs::exists(options.output_paths.at(0)));
  fs::remove_all(test_dir);
}

// ---------------------------------------------------------------------------
// Five-path correctness test
//
// Runs a full compress→decompress round-trip through each of the five
// compression paths and confirms that the decompressed output is bit-for-bit
// identical to the original input (or line-count-equal when order is stripped).
//
//   memory_path           : compression fully in RAM (-m 1024); baseline.
//
//   disk_path_external_mphf
//                         : disk-backed path that exercises MPHF selection
//                           policy (-r disk -m 1 -v debug). With RAM-first
//                           selection enabled, this can choose either the
//                           in-memory MPHF route or the external-memory route
//                           depending on available memory and dataset size.
//                           The debug log is checked for either valid policy
//                           banner.
//
//   disk_path_thread_capped
//                         : disk-backed path with CLI thread-count capping,
//                           requested via -t 4 combined with -m 1.
//
//   disk_path_order_stripped
//                         : disk-backed path with read-order discarded
//                           (-r disk -m 1 -s o), exercising the quality/ID
//                           streaming-from-disk path. Decompressed output is
//                           compared by line count only (order is not
//                           preserved by design).
//
//   disk_path_disk_streaming
//                         : disk-backed path where both the aligned shards
//                           and singleton reads are streamed directly from
//                           their spilled files during encoding instead of
//                           being loaded into RAM first (-r disk -m 1 -v info).
//                           The info log is checked for the
//                           "Streaming aligned shard" banner to confirm the
//                           new code path was taken.
// ---------------------------------------------------------------------------
struct DiskPathVariant {
  std::string name;
  std::string compress_extra_flags;
  std::string decompress_extra_flags;
  bool sorted = false;
  std::vector<std::string> expected_log_fragments;
};

void run_disk_path_variant(const std::string &test_dir,
                           const DiskPathVariant &variant,
                           const std::string &input) {
  CAPTURE(variant.name);

  const std::string archive = test_dir + "/" + variant.name + ".sp";
  const std::string output = test_dir + "/" + variant.name + ".fastq";
  const std::string log_file = test_dir + "/" + variant.name + ".log";

  const std::string compress_cmd =
      spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) + " " +
      variant.compress_extra_flags + " > " + log_file + " 2>&1";
  REQUIRE(system_status(compress_cmd) == 0);

  if (!variant.expected_log_fragments.empty()) {
    const std::string log_contents = read_file_binary(log_file);
    bool found_expected_fragment = false;
    for (const std::string &expected_fragment :
         variant.expected_log_fragments) {
      if (log_contents.find(expected_fragment) != std::string::npos) {
        found_expected_fragment = true;
        break;
      }
    }
    CHECK(found_expected_fragment);
  }

  const std::string decompress_cmd = spring_exe() + " -d -i " + q(archive) +
                                     " -o " + q(output) + " " +
                                     variant.decompress_extra_flags;
  run_spring(decompress_cmd);

  if (variant.sorted) {
    const std::string original = read_file_binary(input);
    const std::string result = read_file_binary(output);
    const auto count_lines = [](const std::string &text) {
      return std::ranges::count(text, '\n');
    };
    CHECK(count_lines(result) == count_lines(original));
    CHECK(result.size() > 0);
  } else {
    check_bytes_equal(read_file_binary(output), read_file_binary(input),
                      (variant.name + " round-trip").c_str());
  }
}

TEST_CASE(
    "All five disk-path memory-reduction variants produce correct output") {
  const std::string test_dir = "disk_path_variants_tmp";
  const std::string input = sample_asset_path("fixture_4.fastq");

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  const std::vector<DiskPathVariant> variants = {
      {
          .name = "memory_path",
          .compress_extra_flags = "-m 1024",
          .decompress_extra_flags = "",
          .sorted = false,
          .expected_log_fragments = {},
      },
      {
          .name = "disk_path_external_mphf",
          .compress_extra_flags = "-r disk -m 1 -v debug",
          .decompress_extra_flags = "",
          .sorted = false,
          .expected_log_fragments =
              {
                  "disk_path: RAM budget sufficient for in-memory MPHF",
                  "disk_path: using external-memory MPHF builder",
              },
      },
      {
          .name = "disk_path_thread_capped",
          .compress_extra_flags = "-r disk -m 1 -t 4 -v debug",
          .decompress_extra_flags = "",
          .sorted = false,
          // On most machines the external-MPHF path fires instead of thread
          // capping; round-trip correctness is verified regardless.
          .expected_log_fragments = {},
      },
      {
          .name = "disk_path_order_stripped",
          .compress_extra_flags = "-r disk -m 1 -s o",
          .decompress_extra_flags = "",
          .sorted = true,
          .expected_log_fragments = {},
      },
      {
          .name = "disk_path_disk_streaming",
          .compress_extra_flags = "-r disk -m 1 -v info",
          .decompress_extra_flags = "",
          .sorted = false,
          .expected_log_fragments = {"Streaming aligned shard"},
      },
  };

  for (const auto &variant : variants) {
    run_disk_path_variant(test_dir, variant, input);
  }

  // Cross-check: all non-sorted paths must produce identical output.
  const std::string memory_out =
      read_file_binary(test_dir + "/memory_path.fastq");
  const std::string disk_ext_mphf_out =
      read_file_binary(test_dir + "/disk_path_external_mphf.fastq");
  const std::string disk_thread_capped_out =
      read_file_binary(test_dir + "/disk_path_thread_capped.fastq");
  const std::string disk_disk_streaming_out =
      read_file_binary(test_dir + "/disk_path_disk_streaming.fastq");
  check_bytes_equal(disk_ext_mphf_out, memory_out,
                    "disk_external_mphf == memory_path");
  check_bytes_equal(disk_thread_capped_out, memory_out,
                    "disk_thread_capped == memory_path");
  check_bytes_equal(disk_disk_streaming_out, memory_out,
                    "disk_disk_streaming == memory_path");

  fs::remove_all(test_dir);
}

// ---------------------------------------------------------------------------
// Reorder stage logging
//
// Three checks added for V1.3.4:
//   1. The INFO logs that bracket the parallel region ("Reordering reads"
//      and "Reorder pass time:") appear in verbose output — proving the log
//      infrastructure is not silent.
//   2. The maxshift-cap INFO log fires for reads longer than 100 bp.
//   3. The preprocess archive-member staging log fires on disk-path runs.
// ---------------------------------------------------------------------------

TEST_CASE("Reorder stage info logs appear in verbose compression") {
  const std::string test_dir = "reorder_log_test_tmp";
  const std::string input = sample_asset_path("fixture_4.fastq");
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 1024 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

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

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -l 5 -m 1024 -v info > " +
                          q(log) + " 2>&1";
  REQUIRE(system_status(cmd) == 0);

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

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 1 -r disk -v info > " +
                          q(log) + " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("preprocess archive members to work directory") !=
        std::string::npos);
  CHECK(log_contents.find("Staging done.") != std::string::npos);
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));

  fs::remove_all(test_dir);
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
  const integration_test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "10"});

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 1024 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("splitting") != std::string::npos);
  CHECK(log_contents.find("chunks of up to 10 reads") != std::string::npos);
  CHECK(log_contents.find("Reorder chunk 1") != std::string::npos);

  // Verify the archive decompresses correctly even after chunked reorder.
  fs::create_directories(test_dir + "/decomp");
  const std::string decomp_cmd = spring_exe() + " -d -i " + q(archive) +
                                 " -o " + q(restored) + " > " + q(log) +
                                 " 2>&1";
  REQUIRE(system_status(decomp_cmd) == 0);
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
  const integration_test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "100"});
  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input) +
                                   " -o " + q(archive) + " -t 1 -v info > " +
                                   q(log) + " 2>&1";
  REQUIRE(system_status(compress_cmd) == 0);
  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("chunks of up to 100 reads") != std::string::npos);
  CHECK(log_contents.find("Reorder chunk 1") != std::string::npos);
  const std::string decompress_cmd = spring_exe() + " -d -i " + q(archive) +
                                     " -o " + q(restored) + " -t 1 > " +
                                     q(log) + " 2>&1";
  REQUIRE(system_status(decompress_cmd) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "mixed-length chunk round-trip");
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

    const integration_test_support::ScopedEnvVar chunk_size(
        {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "100"});

    const std::string compress_cmd =
        spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
        " -o " + q(archive) + " -t " + std::to_string(variant.threads) +
        " -m " + variant.memory + (variant.expect_disk_path ? " -r disk" : "") +
        " -q lossless --audit -v info > " + q(log) + " 2>&1";
    const int compress_status = system_status(compress_cmd);

    REQUIRE(compress_status == 0);
    const std::string log_contents = read_file_binary(log);
    CHECK(log_contents.find("Reorder chunk 2") != std::string::npos);
    CHECK(log_contents.find("Audit verified digests:") != std::string::npos);
    const bool used_disk_path =
        log_contents.find("Disk-backed compression path selected") !=
        std::string::npos;
    CHECK(used_disk_path == variant.expect_disk_path);

    run_spring(spring_exe() + " -d -u -i " + q(archive) + " -o " +
               q(output_r1) + " " + q(output_r2) + " -t " +
               std::to_string(variant.threads));
    check_bytes_equal(read_file_binary(output_r1), read_file_binary(input_r1),
                      "paired multi-chunk R1 round-trip");
    check_bytes_equal(read_file_binary(output_r2), read_file_binary(input_r2),
                      "paired multi-chunk R2 round-trip");

    fs::remove_all(test_dir);
  }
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
  const integration_test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "10"});

  spring::CompressOptions options;
  options.input_paths = {input};
  options.output_paths = {archive};
  options.num_threads = 1;
  options.verbosity = spring::log_level::info;
  auto plan = spring::build_compression_storage_plan(
      options.input_paths, 1024.0, spring::CompressionStorageRoute::memory);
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
  const std::string decomp_cmd =
      spring_exe() + " -d -i " + q(archive) + " -o " + q(restored);
  REQUIRE(system_status(decomp_cmd) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "chunked spill reorder round-trip");

  fs::remove_all(test_dir);
}

} // namespace

// --- from workflow_metadata_integration_tests.cpp ---

namespace fs = std::filesystem;
using spring::archive_integrity_manifest;
using spring::build_integrity_manifest_from_memory;
using spring::compression_params;
using spring::kIntegrityManifestName;
using spring::lossless_digest_check;
using spring::read_compression_params;
using spring::read_files_from_tar_memory;
using spring::ReadRecord;
using spring::serialize_integrity_manifest;
using spring::SpringReader;
using spring::SpringReaderLane;
using spring::write_compression_params;

namespace {

TEST_CASE("Multi-thread compression compatibility") {
  const std::string test_dir = "thread_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  constexpr int kThreadCompatRecords = 1000;
  create_dummy_fastq(input_fastq, kThreadCompatRecords);

  for (const int compress_threads : {1, 4, 8}) {
    const std::string archive_sp =
        test_dir + "/test_t" + std::to_string(compress_threads) + ".sp";
    const std::string output_fastq =
        test_dir + "/output_t" + std::to_string(compress_threads) + ".fastq";

    const std::string compress_cmd = spring_exe() + " -c --R1 " +
                                     q(input_fastq) + " -o " + q(archive_sp) +
                                     " -t " + std::to_string(compress_threads);
    run_spring(compress_cmd);

    const std::string decompress_cmd = spring_exe() + " -d -i " +
                                       q(archive_sp) + " -o " +
                                       q(output_fastq) + " -t 1";
    run_spring(decompress_cmd);
  }

  fs::remove_all(test_dir);
}

TEST_CASE("Paired FASTQ preserves per-stream plus lines and line endings") {
  const std::string test_dir = "paired_fastq_metadata_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_metadata.sp";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq";

  constexpr int kPairedMetadataRecords = 1500;
  create_custom_paired_fastqs({
      .r1_path = r1_fastq,
      .r2_path = r2_fastq,
      .num_records = kPairedMetadataRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = true,
      .r1_use_crlf = false,
      .r2_use_crlf = true,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " -o " +
                                   q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " + out_r1 + " " +
                                     out_r2 + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);

  check_bytes_equal(read_file_binary(out_r1), read_file_binary(r1_fastq),
                    "R1 round-trip");
  check_bytes_equal(read_file_binary(out_r2), read_file_binary(r2_fastq),
                    "R2 round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Late overlength read escalates sampled short input into long mode") {
  const std::string test_dir = "late_long_retry_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/late_long.sp";
  const std::string output_fastq = test_dir + "/restored.fastq";

  constexpr int kLateShortRecords = 10000;
  constexpr int kLateTotalRecords = 10032;
  constexpr int kLateShortLength = 80;
  constexpr int kLateLongLength = 700;
  create_late_long_fastq({
      .path = input_fastq,
      .short_records = kLateShortRecords,
      .total_records = kLateTotalRecords,
      .short_len = kLateShortLength,
      .long_len = kLateLongLength,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " +
                                     q(output_fastq) + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);
  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "long-mode round-trip");

  auto contents = read_files_from_tar_memory(archive_path, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());
  CHECK(cp.encoding.long_flag);
  CHECK(cp.read_info.max_readlen == kLateLongLength);

  fs::remove_all(test_dir);
}

TEST_CASE("Late CRLF is restored without changing the sampled default") {
  const std::string test_dir = "late_crlf_retry_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/late_crlf.sp";
  const std::string output_fastq = test_dir + "/restored.fastq";

  constexpr int kLateCrlfRecords = 10040;
  constexpr int kLateCrlfLfRecords = 10000;
  create_delayed_crlf_fastq({
      .path = input_fastq,
      .total_records = kLateCrlfRecords,
      .lf_records = kLateCrlfLfRecords,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);
  run_spring(spring_exe() + " -d -i " + q(archive_path) + " -o " +
             q(output_fastq) + " -t 1");

  auto contents = read_files_from_tar_memory(archive_path, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());
  CHECK_FALSE(cp.encoding.use_crlf_by_stream[0]);
  CHECK(cp.encoding.has_text_format);
  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "late CRLF round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Irregular text formatting is restored byte for byte") {
  const std::string test_dir = "irregular_format_test_tmp";
  fs::create_directories(test_dir);

  // R1: mostly LF with bare '+'; R2: mostly CRLF with '+ID'. Both carry
  // exceptions, and each ends differently.
  const auto irregular_fastq = [](const bool crlf_majority) -> std::string {
    std::string text;
    int line = 0;
    constexpr int record_count = 200;
    constexpr int read_length = 60;
    for (int record = 0; record < record_count; ++record) {
      const std::string name = "pair" + std::to_string(record);
      std::string plus = crlf_majority ? "+" + name : "+";
      if (record % 9 == 4) {
        plus = crlf_majority ? "+" : "+" + name;
      } else if (record % 17 == 5) {
        plus = "+comment " + std::to_string(record);
      }
      std::string sequence;
      for (int base = 0; base < read_length; ++base) {
        sequence.push_back(
            "ACGT"[((record * 7) + (base * 3) + (base / 5)) % 4]);
      }
      for (const std::string &content :
           {"@" + name, sequence, plus, std::string(read_length, 'I')}) {
        const bool minority = ++line % 11 == 0;
        text += content + (crlf_majority != minority ? "\r\n" : "\n");
      }
    }
    return text;
  };
  const std::string r1 = test_dir + "/r1.fastq";
  const std::string r2 = test_dir + "/r2.fastq";
  std::string r1_text = irregular_fastq(false);
  r1_text.pop_back(); // missing final newline
  const std::string r2_text = irregular_fastq(true) + "\r\n"; // blank line
  std::ofstream(r1, std::ios::binary) << r1_text;
  std::ofstream(r2, std::ios::binary) << r2_text;

  const std::string archive = test_dir + "/irregular.sp";
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(archive) + " -t 2 -a");
  const auto members = spring::read_all_files_from_tar_memory(archive);
  spring::compression_params cp{};
  std::istringstream cp_input(members.at("cp.bin"), std::ios::binary);
  spring::read_compression_params(cp_input, cp);
  CHECK(cp.read_info.archive_format_version ==
        spring::ARCHIVE_FORMAT_VERSION_V3);
  std::ostringstream preview_output;
  {
    const ScopedCoutCapture capture(preview_output);
    spring::preview(archive);
  }
  CHECK(preview_output.str().find("Archive Format:    3\n") !=
        std::string::npos);
  CHECK(cp.read_info.assay.empty());
  CHECK(cp.read_info.assay_confidence.empty());
  CHECK_FALSE(cp.encoding.poly_at_stripped);
  CHECK_FALSE(cp.encoding.atac_adapter_stripped);
  CHECK_FALSE(cp.encoding.cb_prefix_stripped);
  CHECK_FALSE(cp.encoding.bisulfite_ternary);
  CHECK_FALSE(cp.encoding.index_id_suffix_reconstructed);
  for (const auto &[name, contents] : members) {
    static_cast<void>(contents);
    CHECK_FALSE(name.starts_with("rna_"));
    CHECK_FALSE(name.starts_with("tail_"));
    CHECK_FALSE(name.starts_with("cb_prefix."));
    CHECK_FALSE(name.starts_with("atac_adapter_"));
    CHECK(name.find(".rna") == std::string::npos);
  }
  const std::string out_r1 = test_dir + "/out_r1.fastq";
  const std::string out_r2 = test_dir + "/out_r2.fastq";
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + out_r1 + " " +
             out_r2);
  check_bytes_equal(read_file_binary(out_r1), r1_text, "R1 round-trip");
  check_bytes_equal(read_file_binary(out_r2), r2_text, "R2 round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Stripping IDs keeps wrapped FASTA line structure") {
  const std::string test_dir = "stripped_fasta_layout_test_tmp";
  fs::create_directories(test_dir);

  std::string input_text;
  std::string expected_text;
  for (int record = 0; record < 20; ++record) {
    const std::string body = "ACGTACGTAC\r\nGGTTAACC\nTTGG\n";
    input_text += ">r" + std::to_string(record) + "\n" + body;
    expected_text += body;
  }
  const std::string input = test_dir + "/input.fasta";
  const std::string archive = test_dir + "/stripped.sp";
  const std::string output = test_dir + "/output.fasta";
  std::ofstream(input, std::ios::binary) << input_text;
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -s i -o " + q(archive));
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output));

  std::istringstream restored(read_file_binary(output));
  std::string sequence_lines;
  for (std::string line; std::getline(restored, line);) {
    // Stripped IDs are replaced by generated '@' headers.
    if (line.empty() || (line.front() != '>' && line.front() != '@')) {
      sequence_lines += line + "\n";
    }
  }
  CHECK(sequence_lines == expected_text);

  fs::remove_all(test_dir);
}

void rewrite_integrity_manifest(const std::string &extract_dir) {
  std::unordered_map<std::string, std::string> members;
  for (const auto &entry : fs::directory_iterator(extract_dir)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const std::string name = entry.path().filename().string();
    if (name == kIntegrityManifestName || name == "_repack_tmp.tar") {
      continue;
    }
    members.emplace(name, read_file_binary(entry.path().string()));
  }
  const archive_integrity_manifest manifest =
      build_integrity_manifest_from_memory(members);
  std::ofstream meta_output(extract_dir + "/" + kIntegrityManifestName,
                            spring::binary_open_mode());
  REQUIRE(meta_output.is_open());
  meta_output << serialize_integrity_manifest(manifest);
  REQUIRE(meta_output.good());
}

TEST_CASE("Paired gzip outputs preserve per-stream compression profile") {
  const std::string test_dir = "paired_gzip_profile_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_gzip_profile.sp";
  const std::string extract_dir = test_dir + "/archive_extract";
  const std::string baseline_r1 = test_dir + "/baseline_R1.fastq.gz";
  const std::string baseline_r2 = test_dir + "/baseline_R2.fastq.gz";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq.gz";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq.gz";

  constexpr int kGzipProfileRecords = 600;
  create_dummy_fastq(r1_fastq, kGzipProfileRecords);
  create_dummy_fastq(r2_fastq, kGzipProfileRecords);
  create_gzip_copy(
      {.input_path = r1_fastq, .output_path = baseline_r1, .level = 1});
  create_gzip_copy(
      {.input_path = r2_fastq, .output_path = baseline_r2, .level = 9});

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " -o " +
                                   q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " + out_r1 + " " +
                                     out_r2 + " -t 1";

  run_spring(compress_cmd);

  fs::create_directories(extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(extract_dir)) == 0);

  compression_params cp{};
  {
    std::ifstream cp_input(extract_dir + "/cp.bin", std::ios::binary);
    REQUIRE(cp_input.is_open());
    read_compression_params(cp_input, cp);
  }
  cp.gzip.streams[0].xfl = 4;
  cp.gzip.streams[1].xfl = 2;
  {
    std::ofstream cp_output(extract_dir + "/cp.bin",
                            spring::binary_open_mode());
    REQUIRE(cp_output.is_open());
    write_compression_params(cp_output, cp);
  }

  // Mutating cp.bin invalidates the stored member digest; rebuild
  // integrity.meta so decompress still passes container SHA-256 checks.
  rewrite_integrity_manifest(extract_dir);

  fs::remove(fs::path(extract_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(extract_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(extract_dir) / "_repack_tmp.tar", archive_path);

  run_spring(decompress_cmd);

  CHECK(fs::file_size(baseline_r2) < fs::file_size(baseline_r1));
  CHECK(fs::file_size(out_r2) < fs::file_size(out_r1));

  const std::string restored_r1 = read_gzip_file_binary(out_r1);
  const std::string restored_r2 = read_gzip_file_binary(out_r2);
  CHECK(restored_r1 == read_file_binary(r1_fastq));
  CHECK(restored_r2 == read_file_binary(r2_fastq));

  fs::remove_all(test_dir);
}

} // namespace

// --- from reader_integration_tests.cpp ---

namespace fs = std::filesystem;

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

} // namespace
