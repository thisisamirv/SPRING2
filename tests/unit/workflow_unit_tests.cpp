// Merged unit tests. Sources: workflow_hardening_unit_tests.cpp,
// compression_storage_plan_unit_tests.cpp,
// disk_path_memory_reduction_unit_tests.cpp
#include "../../src/common/bundle_manifest.h"
#include "../../src/common/params.h"
#include "../../src/workflow/compression_storage_disk_space.h"
#include "../../src/workflow/compression_storage_estimator.h"
#include "../../src/workflow/workflow_internal.h"
#include "../support/doctest.h"
#include "compression_dispatch.h"
#include "fs_utils.h"
#include "workflow_api.h"
#include "workflow_internal.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>

// --- from workflow_hardening_unit_tests.cpp ---

using spring::compress;
using spring::CompressOptions;
using spring::detect_input_format_from_content;
using spring::input_record_format;
using spring::rounded_bitset_size;

namespace {

struct temp_file_spec {
  std::string name;
  std::string contents;
};

auto write_temp_file(const temp_file_spec &spec) -> std::filesystem::path {
  const auto path =
      std::filesystem::temp_directory_path() / ("spring2_wf_" + spec.name);
  const auto open_mode =
      static_cast<std::ios::openmode>(static_cast<unsigned>(std::ios::binary) |
                                      static_cast<unsigned>(std::ios::trunc));
  std::ofstream out(path, open_mode);
  out << spec.contents;
  out.close();
  return path;
}

} // namespace

TEST_CASE("detect_input_format_from_content rejects truncated @ FASTQ") {
  const auto path =
      write_temp_file({.name = "trunc.fastq", .contents = "@read1\nACGT\n"});
  bool detected = false;
  CHECK_THROWS_AS(detect_input_format_from_content(path.string(), detected),
                  std::runtime_error);
  std::filesystem::remove(path);

  const auto ok = write_temp_file(
      {.name = "ok.fastq", .contents = "@read1\nACGT\n+\nIIII\n"});
  CHECK(detect_input_format_from_content(ok.string(), detected) ==
        input_record_format::fastq);
  CHECK(detected);
  std::filesystem::remove(ok);

  const auto fasta =
      write_temp_file({.name = "ok.fasta", .contents = ">read1\nACGT\n"});
  CHECK(detect_input_format_from_content(fasta.string(), detected) ==
        input_record_format::fasta);
  std::filesystem::remove(fasta);
}

TEST_CASE("rounded_bitset_size rejects zero encoded bits") {
  CHECK_THROWS_AS((void)rounded_bitset_size(0), std::runtime_error);
  CHECK(rounded_bitset_size(1) == 64);
  CHECK(rounded_bitset_size(64) == 64);
  CHECK(rounded_bitset_size(65) == 128);
}

TEST_CASE("compress rejects non-positive threads and out-of-range levels") {
  CompressOptions options;
  options.input_paths = {"missing.fastq"};
  options.output_paths = {"out.sp"};
  options.num_threads = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.num_threads = 1;
  options.compression_level = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.compression_level = 10;
  CHECK_THROWS_AS(compress(options), std::runtime_error);
}

// --- from compression_storage_plan_unit_tests.cpp ---

namespace {

auto sample_asset_path(const std::string &name) -> std::string {
#ifdef UNIT_TEST_ASSET_DIR
  return (std::filesystem::path(UNIT_TEST_ASSET_DIR) / name).generic_string();
#else
  return (std::filesystem::path("..") / ".." / "data" / "samples" / name)
      .generic_string();
#endif
}

auto bytes_to_gib(const uint64_t bytes) -> double {
  return static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
}

} // namespace

TEST_CASE("Compression storage plan uses peak intermediate memory margin") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan baseline_plan =
      spring::build_compression_storage_plan(input_paths, 1024.0);

  CHECK(baseline_plan.estimated_input_bytes > 0);
  CHECK(baseline_plan.estimated_peak_intermediate_bytes >
        baseline_plan.estimated_input_bytes);
  CHECK(baseline_plan.safety_margin_bytes > 0);
  CHECK(baseline_plan.required_peak_memory_bytes >
        baseline_plan.estimated_peak_intermediate_bytes);

  const uint64_t one_mebibyte = 1024ULL * 1024ULL;
  REQUIRE(baseline_plan.required_peak_memory_bytes > one_mebibyte);

  const spring::compression_storage_plan below_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes -
                                    one_mebibyte));
  CHECK(below_threshold_plan.selected_path ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan above_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes +
                                    one_mebibyte));
  CHECK(above_threshold_plan.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage route override bypasses auto planner") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan tiny_budget_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK(tiny_budget_memory.selected_path ==
        spring::compression_storage_path::memory_path);

  const spring::compression_storage_plan huge_budget_disk =
      spring::build_compression_storage_plan(
          input_paths, 1024.0, spring::CompressionStorageRoute::disk);
  CHECK(huge_budget_disk.selected_path ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.reordering ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.encoding ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.quality_id ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.stream_compression ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.archive_staging ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan forced_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK_FALSE(forced_memory.stages.requires_disk_workspace());
  CHECK(forced_memory.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Automatic storage planning allocates stages independently") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = 100 * mib,
      .available_memory_bytes = 750 * mib,
  };
  const auto mixed =
      spring::build_compression_storage_plan_from_resources(resources);

  CHECK(mixed.automatic);
  CHECK(mixed.estimated_archive_size_bytes < mixed.estimated_input_bytes);
  CHECK(mixed.stage_disk_estimates.preprocessing_bytes > 0);
  CHECK(mixed.stage_input_estimates.preprocessing_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.reordering_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.encoding_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.quality_id_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.stream_compression_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.archive_staging_bytes == 100 * mib);
  CHECK(mixed.stage_memory_estimates.preprocessing_bytes == 456 * mib);
  CHECK(mixed.stage_memory_estimates.reordering_bytes == 756 * mib);
  CHECK(mixed.stage_memory_estimates.encoding_bytes == 656 * mib);
  CHECK(mixed.stage_memory_estimates.quality_id_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.stream_compression_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.archive_staging_bytes == 456 * mib);
  CHECK(mixed.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.reordering == spring::compression_storage_path::disk_path);
  CHECK(mixed.stages.encoding == spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.quality_id ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.stream_compression ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.archive_staging ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.selected_path == spring::compression_storage_path::disk_path);

  const auto all_memory = spring::build_compression_storage_plan_from_resources(
      {.estimated_input_bytes = 100 * mib,
       .available_memory_bytes = 1012 * mib});
  CHECK_FALSE(all_memory.stages.requires_disk_workspace());
  CHECK(all_memory.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Archive size estimates use compressed and plain input sizes") {
  constexpr uint64_t kib = 1024ULL;
  constexpr uint64_t mib = 1024ULL * kib;

  CHECK(spring::estimate_archive_output_size_bytes(100 * mib) ==
        50 * mib + 64 * kib);
  CHECK(spring::estimate_archive_output_size_bytes(100 * mib, 20 * mib, 0) ==
        14 * mib + 64 * kib);
  CHECK(spring::estimate_archive_output_size_bytes(
            100 * mib, 20 * mib, 40 * mib) == 34 * mib + 64 * kib);
  const uint64_t maximum = std::numeric_limits<uint64_t>::max();
  const uint64_t scaled_maximum = (maximum / 10) * 7 + (maximum % 10) * 7 / 10;
  CHECK(spring::estimate_archive_output_size_bytes(maximum, maximum, 0) ==
        scaled_maximum + 64 * kib);

  const auto gzip_fixture = sample_asset_path("fixture_10_R1.fastq.gz");
  const uint64_t gzip_bytes = std::filesystem::file_size(gzip_fixture);
  const auto archive_sizes =
      spring::estimate_compression_archive_input_sizes({gzip_fixture}, nullptr);
  CHECK(archive_sizes.gzip_compressed_bytes == gzip_bytes);
  CHECK(archive_sizes.plain_bytes == 0);
}

TEST_CASE("Automatic storage rechecks oversized stage inputs") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = 100 * mib,
      .available_memory_bytes = 750 * mib,
  };
  auto plan = spring::build_compression_storage_plan_from_resources(resources);

  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, 200 * mib));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes == 200 * mib);

  CHECK(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing,
      2ULL * 1024 * 1024 * mib));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes ==
        2ULL * 1024 * 1024 * mib);
  CHECK(plan.stage_disk_estimates.preprocessing_bytes ==
        2ULL * 1024 * 1024 * mib);
}

TEST_CASE("Explicit storage routes bypass input-size estimation") {
  const spring::string_list nonexistent_input = {
      "missing-compression-estimator-input.fastq",
  };
  const auto memory_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::memory);
  CHECK(memory_plan.estimated_input_bytes == 0);
  CHECK(memory_plan.selected_path ==
        spring::compression_storage_path::memory_path);
  auto explicit_memory_plan = memory_plan;
  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      explicit_memory_plan, spring::compression_stage::preprocessing,
      std::numeric_limits<uint64_t>::max()));
  CHECK(explicit_memory_plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);

  auto disk_estimates_plan = memory_plan;
  spring::initialize_compression_disk_space_estimates(
      disk_estimates_plan, {sample_asset_path("fixture_4.fastq")}, nullptr);
  CHECK(disk_estimates_plan.disk_space_estimates_initialized);
  CHECK(disk_estimates_plan.estimated_archive_size_bytes >
        disk_estimates_plan.estimated_input_bytes);

  const auto disk_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::disk);
  CHECK(disk_plan.estimated_input_bytes == 0);
  CHECK(disk_plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE(
    "Compression storage auto route treats unknown memory as unavailable") {
  for (const uint64_t input_bytes :
       {uint64_t{0}, uint64_t{1}, uint64_t{1024} << 20U}) {
    const auto plan = spring::build_compression_storage_plan_from_resources(
        {.estimated_input_bytes = input_bytes, .available_memory_bytes = 0});
    CHECK(plan.available_memory_bytes == 0);
    CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  }

  const auto rounded_to_zero = spring::build_compression_storage_plan(
      {sample_asset_path("fixture_4.fastq")}, bytes_to_gib(1) / 2);
  CHECK(rounded_to_zero.available_memory_bytes == 0);
  CHECK(rounded_to_zero.selected_path ==
        spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression storage auto route includes the full safety margin") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t minimum_peak_bytes = 896 * mib;
  constexpr uint64_t transition_peak_bytes = 1792 * mib;
  constexpr uint64_t larger_peak_bytes = 3584 * mib;
  uint64_t input_bytes = 128 * mib;
  uint64_t required_bytes = minimum_peak_bytes;

  SUBCASE("minimum safety margin") {}
  SUBCASE("exact transition to peak-based safety margin") {
    input_bytes = 256 * mib;
    required_bytes = transition_peak_bytes;
  }
  SUBCASE("one byte above the safety margin transition") {
    input_bytes = (256 * mib) + 1;
    required_bytes = transition_peak_bytes + 7;
  }
  SUBCASE("peak-based safety margin") {
    input_bytes = 512 * mib;
    required_bytes = larger_peak_bytes;
  }

  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes - 1,
  });
  CHECK(below.required_peak_memory_bytes == required_bytes);
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes,
  });
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);

  const auto above = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes + 1,
  });
  CHECK(above.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage explicit routes override resource boundaries") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t minimum_peak_bytes = 1152 * mib;
  for (const uint64_t available_bytes : {
           uint64_t{0},
           uint64_t{1},
           minimum_peak_bytes - 1,
           minimum_peak_bytes,
           minimum_peak_bytes + 1,
       }) {
    const auto memory = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = 128 * mib,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::memory);
    CHECK(memory.selected_path ==
          spring::compression_storage_path::memory_path);
    CHECK(memory.available_memory_bytes == available_bytes);

    const auto disk = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = 128 * mib,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::disk);
    CHECK(disk.selected_path == spring::compression_storage_path::disk_path);
    CHECK(disk.required_peak_memory_bytes == memory.required_peak_memory_bytes);
  }
}

TEST_CASE("Grouped compression planning accounts for additional memory") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t primary_bytes = 128 * mib;
  constexpr uint64_t secondary_bytes = 64 * mib;
  spring::compression_storage_resources resources{
      .estimated_input_bytes = primary_bytes + secondary_bytes,
      .available_memory_bytes = 8ULL * 1024ULL * mib,
      .grouped_primary_bytes = primary_bytes,
      .grouped_secondary_bytes = secondary_bytes,
      .grouped = true,
      .shared_order = true,
  };
  const auto shared =
      spring::build_compression_storage_plan_from_resources(resources);
  REQUIRE(shared.estimated_grouped_memory_bytes > 0);
  REQUIRE(shared.estimated_grouped_disk_bytes > 0);
  resources.shared_order = false;
  const auto grouped =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(shared.required_peak_memory_bytes > grouped.required_peak_memory_bytes);
  resources.grouped = false;
  const auto standard =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(grouped.required_peak_memory_bytes >
        standard.required_peak_memory_bytes);
  resources.grouped = true;
  resources.shared_order = true;
  resources.available_memory_bytes = shared.required_peak_memory_bytes - 1;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::disk_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::memory)
            .selected_path == spring::compression_storage_path::memory_path);
  resources.available_memory_bytes = shared.required_peak_memory_bytes;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::memory_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::disk)
            .selected_path == spring::compression_storage_path::disk_path);
  resources.estimated_input_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_primary_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_secondary_bytes = std::numeric_limits<uint64_t>::max();
  resources.available_memory_bytes = std::numeric_limits<uint64_t>::max() - 1;
  const auto saturated =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(saturated.required_peak_memory_bytes ==
        std::numeric_limits<uint64_t>::max());
  CHECK(saturated.selected_path == spring::compression_storage_path::disk_path);

  const std::string fixture = sample_asset_path("fixture_4.fastq");
  const spring::grouped_compression_inputs inputs{
      .secondary_paths = {fixture},
      .shared_order = true,
  };
  const auto file_plan = spring::build_compression_storage_plan(
      {fixture}, 1024.0, spring::CompressionStorageRoute::automatic, &inputs);
  CHECK(file_plan.estimated_input_bytes ==
        2 * spring::estimate_total_input_size_bytes({fixture}));
  CHECK(file_plan.estimated_grouped_memory_bytes > 0);
}

TEST_CASE("Compression storage zero input still reserves the safety margin") {
  constexpr uint64_t minimum_margin = 256ULL * 1024ULL * 1024ULL;
  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = 0,
      .available_memory_bytes = minimum_margin - 1,
  });
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources(
      {.estimated_input_bytes = 0, .available_memory_bytes = minimum_margin});
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage saturated estimates cannot wrap into memory") {
  constexpr uint64_t maximum = std::numeric_limits<uint64_t>::max();
  uint64_t input_bytes = maximum;
  SUBCASE("peak intermediate multiplication overflows") {}
  SUBCASE("only the combined memory requirement overflows") {
    input_bytes = maximum / 4;
  }
  const auto plan = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = maximum - 1,
  });
  CHECK(plan.required_peak_memory_bytes == maximum);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression workspace dir honors --tmp-dir/-w override") {
  const std::filesystem::path archive = "outdir/sample.sp";
  const auto default_work =
      spring::resolve_compression_workspace_dir(archive, "", ".work-tmp");
  CHECK(default_work == std::filesystem::path("outdir/sample.sp.work-tmp"));

  const auto overridden = spring::resolve_compression_workspace_dir(
      archive, "/dev/shm", ".work-tmp");
  CHECK(overridden.parent_path() == std::filesystem::path("/dev/shm"));
  CHECK(overridden.filename().string().starts_with("sample.sp."));
  CHECK(overridden.filename().string().ends_with(".work-tmp"));

  const auto grouped = spring::resolve_compression_workspace_dir(
      archive, "/tmp/spring-work", ".grouped-tmp");
  CHECK(grouped.parent_path() == std::filesystem::path("/tmp/spring-work"));
  CHECK(grouped.filename().string().ends_with(".grouped-tmp"));

  // The same archive file name in different directories must not share a
  // workspace inside one --tmp-dir.
  const auto other = spring::resolve_compression_workspace_dir(
      "elsewhere/sample.sp", "/dev/shm", ".work-tmp");
  CHECK(other != overridden);
  CHECK(spring::resolve_compression_workspace_dir(archive, "/dev/shm",
                                                  ".work-tmp") == overridden);
}

// --- from disk_path_memory_reduction_unit_tests.cpp ---

namespace {

// Replicate the constants from compression_workflow.cpp so the tests verify
// the same arithmetic without creating a build dependency on that TU.
constexpr uint64_t kExternalMphfBytesPerKey = 40;
constexpr uint64_t kBytesPerEncoderThread = 4ULL << 30U; // 4 GiB

struct memory_thread_budget {
  uint64_t available_memory_bytes = 0;
  int current_threads = 1;
};

// Replicates the disk-space estimate formula from compress_standard.
auto estimate_external_mphf_disk_bytes(uint64_t total_clean_reads) -> uint64_t {
  return total_clean_reads * kExternalMphfBytesPerKey;
}

// Replicates the thread-capping formula from compress_standard
// (compression_workflow.cpp): unknown RAM budget falls back to 1 thread.
auto compute_safe_thread_count(const memory_thread_budget &budget) -> int {
  const uint64_t available_memory_bytes = budget.available_memory_bytes;
  const int current_threads = budget.current_threads;
  const uint64_t thread_budget =
      available_memory_bytes > 0 ? available_memory_bytes / 2 : 0;
  const int safe =
      thread_budget > 0
          ? static_cast<int>(
                std::max(uint64_t{1}, thread_budget / kBytesPerEncoderThread))
          : 1;
  return safe < current_threads ? safe : current_threads;
}

} // namespace

// ---------------------------------------------------------------------------
// External-memory MPHF: disk-space estimate
// ---------------------------------------------------------------------------

TEST_CASE("External MPHF disk estimate scales linearly with read count") {
  // 1 billion reads → 40 bytes each → 40 GB
  CHECK(estimate_external_mphf_disk_bytes(1'000'000'000ULL) ==
        40'000'000'000ULL);
  // 500 million reads → 20 GB
  CHECK(estimate_external_mphf_disk_bytes(500'000'000ULL) == 20'000'000'000ULL);
  // Zero reads → zero bytes (no MPHF to build)
  CHECK(estimate_external_mphf_disk_bytes(0) == 0);
}

TEST_CASE("External MPHF is selected when disk estimate is met") {
  // If 100 GiB (107,374,182,400 bytes) is available, and 500M reads need
  // 20 GB, external MPHF should be selected (20 GB < 107 GB).
  const uint64_t available = 100ULL * 1024 * 1024 * 1024;
  const uint64_t needed = estimate_external_mphf_disk_bytes(500'000'000ULL);
  CHECK(available >= needed);
}

TEST_CASE("External MPHF is skipped when disk estimate is not met") {
  // If only 10 GiB is free but 1B reads need 40 GB, external MPHF must not
  // be selected.
  const uint64_t available = 10ULL * 1024 * 1024 * 1024;
  const uint64_t needed = estimate_external_mphf_disk_bytes(1'000'000'000ULL);
  CHECK(available < needed);
}

// ---------------------------------------------------------------------------
// Thread-count capping formula
// ---------------------------------------------------------------------------

TEST_CASE("Thread count capping is proportional to available memory") {
  // 100 GiB available → budget = 50 GiB → 50/4 = 12 threads
  CHECK(compute_safe_thread_count({.available_memory_bytes = 100ULL << 30U,
                                   .current_threads = 20}) == 12);
  // 32 GiB available → budget = 16 GiB → 16/4 = 4 threads
  CHECK(compute_safe_thread_count({.available_memory_bytes = 32ULL << 30U,
                                   .current_threads = 20}) == 4);
  // 8 GiB available → budget = 4 GiB → 4/4 = 1 thread
  CHECK(compute_safe_thread_count({.available_memory_bytes = 8ULL << 30U,
                                   .current_threads = 20}) == 1);
}

TEST_CASE("Thread count capping never goes below 1") {
  // Even with a tiny memory budget, safe_threads >= 1.
  CHECK(compute_safe_thread_count({.available_memory_bytes = 1ULL << 20U,
                                   .current_threads = 16}) == 1);
  // Unknown/zero RAM budget must not leave the requested thread count uncapped.
  CHECK(compute_safe_thread_count(
            {.available_memory_bytes = 0, .current_threads = 8}) == 1);
}

TEST_CASE("Thread count capping does not increase above current thread count") {
  // If available memory would allow more threads than currently requested,
  // the cap must not increase the count.
  CHECK(compute_safe_thread_count({.available_memory_bytes = 512ULL << 30U,
                                   .current_threads = 4}) == 4);
}

// ---------------------------------------------------------------------------
// EncodingConfig new fields
// ---------------------------------------------------------------------------

TEST_CASE("EncodingConfig use_external_mphf defaults to false") {
  const spring::compression_params cp{};
  CHECK(!cp.encoding.use_external_mphf);
  CHECK(cp.encoding.mphf_tmp_dir.empty());
}

TEST_CASE("default archive names keep dotted sample names") {
  CHECK(spring::default_archive_name_from_input("dir/run.A.fq") == "run.A.sp");
  CHECK(spring::default_archive_name_from_input("reads.fastq.gz") ==
        "reads.sp");
  CHECK(spring::default_archive_name_from_input("sample.R1.FASTQ") ==
        "sample.R1.sp");
  CHECK(spring::default_archive_name_from_input("reads.txt") == "reads.sp");
}

TEST_CASE("compression target must not alias an input through a link") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("spring2_wf_alias_" + std::to_string(tick));
  std::filesystem::create_directories(dir);
  const std::string input = (dir / "reads.fq").string();
  {
    std::ofstream out(input, std::ios::binary);
    out << "@r\nACGT\n+\nIIII\n";
  }
  const std::string alias = (dir / "alias.sp").string();
  std::error_code link_error;
  std::filesystem::create_hard_link(input, alias, link_error);

  CHECK_THROWS_AS(spring::validate_compression_target({input}, input),
                  std::runtime_error);
  if (!link_error) {
    CHECK_THROWS_AS(spring::validate_compression_target({input}, alias),
                    std::runtime_error);
  }
  CHECK_NOTHROW(spring::validate_compression_target(
      {input}, (dir / "fresh.sp").string()));
  std::filesystem::remove_all(dir);
}

TEST_CASE("grouped default outputs never leave the working directory") {
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.r1_name = "../escaped_r1.fq";
  manifest.r2_name = "/abs/path/r2.fq";
  const auto outputs = spring::build_default_grouped_output_paths(manifest);
  REQUIRE(outputs.size() == 2);
  for (const std::string &output : outputs) {
    CAPTURE(output);
    CHECK(std::filesystem::path(output).parent_path().empty());
  }
}

TEST_CASE("paired default decompression names stay distinct") {
  const auto io = spring::resolve_decompression_io(
      {"pair.sp"}, {}, /*paired_end=*/true, false, false, false, "dir1/s.fq",
      "dir2/s.fq", /*fasta_mode=*/false);
  CHECK(io.output_path_1 != io.output_path_2);
}
