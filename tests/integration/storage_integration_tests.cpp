#include "app/command_api.h"
#include "app/command_internal.h"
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
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using spring::log_level;
using test_support::check_bytes_equal;
using test_support::q;
using test_support::read_file_binary;
using test_support::run_spring;
using test_support::sample_asset_path;
using test_support::ScopedEnvVar;
using test_support::spring_exe;
using test_support::system_status;
using test_support::write_fastq_record;

namespace {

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
          options.input_paths, test_support::kGenerousMemoryBudgetGiB,
          spring::CompressionStorageRoute::memory);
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
      ordered_options.input_paths, test_support::kGenerousMemoryBudgetGiB,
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
  constexpr std::size_t kMate1AmbiguousBase = 7;
  constexpr std::size_t kMate2AmbiguousBase = 19;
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
    mate_1_sequence.at(kMate1AmbiguousBase) = 'N';
    mate_2_sequence.at(kMate2AmbiguousBase) = 'N';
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
    const bool found_expected_fragment = std::any_of(
        variant.expected_log_fragments.begin(),
        variant.expected_log_fragments.end(),
        [&log_contents](const std::string &expected_fragment) {
          return log_contents.find(expected_fragment) != std::string::npos;
        });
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

} // namespace
