// Estimates archive size and per-stage memory/disk requirements for automatic
// compression routing.

#include "compression_storage_estimator.h"
#include "fs_utils.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace spring {

namespace {

constexpr uint64_t kPeakIntermediateMultiplier = 4;
constexpr uint64_t kSafetyMarginDivisor = 2;
constexpr uint64_t kMinimumSafetyMarginBytes = 512ULL * 1024ULL * 1024ULL;
constexpr uint64_t kMinimumArchiveOverheadBytes = 16ULL * 1024ULL * 1024ULL;
constexpr uint64_t kArchiveOverheadDivisor = 10;
constexpr uint64_t kPreprocessingIntermediateMultiplier = 1;
constexpr uint64_t kReorderingIntermediateMultiplier = 4;
constexpr uint64_t kEncodingIntermediateMultiplier = 3;
constexpr uint64_t kQualityIdIntermediateMultiplier = 2;
constexpr uint64_t kStreamCompressionIntermediateMultiplier = 2;
constexpr uint64_t kArchiveStagingIntermediateMultiplier = 1;

auto saturating_add(const uint64_t left, const uint64_t right) -> uint64_t {
  if (left > std::numeric_limits<uint64_t>::max() - right) {
    return std::numeric_limits<uint64_t>::max();
  }
  return left + right;
}

auto saturating_multiply(const uint64_t value, const uint64_t multiplier)
    -> uint64_t {
  if (value == 0 || multiplier == 0) {
    return 0;
  }
  if (value > std::numeric_limits<uint64_t>::max() / multiplier) {
    return std::numeric_limits<uint64_t>::max();
  }
  return value * multiplier;
}

auto estimate_peak_intermediate_memory_bytes(
    const uint64_t estimated_input_bytes) -> uint64_t {
  return saturating_multiply(estimated_input_bytes,
                             kPeakIntermediateMultiplier);
}

auto estimate_memory_path_safety_margin_bytes(
    const uint64_t estimated_peak_intermediate_bytes) -> uint64_t {
  return std::max(estimated_peak_intermediate_bytes / kSafetyMarginDivisor,
                  kMinimumSafetyMarginBytes);
}

auto estimate_stage_memory_bytes(const uint64_t input_bytes,
                                 const uint64_t intermediate_multiplier,
                                 const uint64_t additional_working_bytes)
    -> uint64_t {
  const uint64_t intermediate_bytes =
      saturating_add(saturating_multiply(input_bytes, intermediate_multiplier),
                     additional_working_bytes);
  const uint64_t safety_margin_bytes =
      estimate_memory_path_safety_margin_bytes(intermediate_bytes);
  return saturating_add(
      input_bytes, saturating_add(intermediate_bytes, safety_margin_bytes));
}

auto estimate_stage_disk_bytes(const compression_stage stage,
                               const uint64_t input_bytes,
                               const uint64_t archive_bytes) -> uint64_t {
  switch (stage) {
  case compression_stage::preprocessing:
  case compression_stage::encoding:
  case compression_stage::quality_id:
    return input_bytes;
  case compression_stage::reordering:
  case compression_stage::stream_compression:
    return saturating_multiply(input_bytes, 2);
  case compression_stage::archive_staging:
    return archive_bytes;
  }
  return 0;
}

auto select_stage_path(const uint64_t estimated_required_bytes,
                       const uint64_t available_memory_bytes)
    -> compression_storage_path {
  return estimated_required_bytes <= available_memory_bytes
             ? compression_storage_path::memory_path
             : compression_storage_path::disk_path;
}

} // namespace

auto estimate_auto_compression_storage_plan_from_resources(
    const compression_storage_resources &resources)
    -> compression_storage_plan {
  compression_storage_plan plan;
  plan.automatic = true;
  plan.estimated_input_bytes = resources.estimated_input_bytes;
  plan.estimated_archive_size_bytes =
      estimate_archive_output_size_bytes(plan.estimated_input_bytes);
  plan.available_memory_bytes = resources.available_memory_bytes;
  plan.stage_input_estimates = {
      .preprocessing_bytes = plan.estimated_input_bytes,
      .reordering_bytes = plan.estimated_input_bytes,
      .encoding_bytes = plan.estimated_input_bytes,
      .quality_id_bytes = plan.estimated_input_bytes,
      .stream_compression_bytes = plan.estimated_input_bytes,
      .archive_staging_bytes = plan.estimated_input_bytes,
  };
  plan.stage_disk_estimates = {
      .preprocessing_bytes = estimate_stage_disk_bytes(
          compression_stage::preprocessing,
          plan.stage_input_estimates.preprocessing_bytes,
          plan.estimated_archive_size_bytes),
      .reordering_bytes =
          estimate_stage_disk_bytes(compression_stage::reordering,
                                    plan.stage_input_estimates.reordering_bytes,
                                    plan.estimated_archive_size_bytes),
      .encoding_bytes =
          estimate_stage_disk_bytes(compression_stage::encoding,
                                    plan.stage_input_estimates.encoding_bytes,
                                    plan.estimated_archive_size_bytes),
      .quality_id_bytes =
          estimate_stage_disk_bytes(compression_stage::quality_id,
                                    plan.stage_input_estimates.quality_id_bytes,
                                    plan.estimated_archive_size_bytes),
      .stream_compression_bytes = estimate_stage_disk_bytes(
          compression_stage::stream_compression,
          plan.stage_input_estimates.stream_compression_bytes,
          plan.estimated_archive_size_bytes),
      .archive_staging_bytes = estimate_stage_disk_bytes(
          compression_stage::archive_staging,
          plan.stage_input_estimates.archive_staging_bytes,
          plan.estimated_archive_size_bytes),
  };

  plan.estimated_peak_intermediate_bytes =
      estimate_peak_intermediate_memory_bytes(plan.estimated_input_bytes);
  if (resources.grouped) {
    // The grouped bundle can retain member archives until packaging finishes.
    plan.estimated_grouped_memory_bytes =
        saturating_multiply(plan.estimated_input_bytes, 2);
    plan.estimated_grouped_disk_bytes = plan.estimated_input_bytes;
    if (resources.shared_order) {
      const uint64_t max_spots =
          saturating_add(resources.grouped_primary_bytes / 4, 1);
      plan.estimated_grouped_memory_bytes = saturating_add(
          plan.estimated_grouped_memory_bytes,
          saturating_add(
              saturating_multiply(resources.grouped_secondary_bytes, 3),
              saturating_multiply(max_spots, 12)));
      plan.estimated_grouped_disk_bytes = saturating_add(
          plan.estimated_grouped_disk_bytes,
          saturating_add(
              saturating_multiply(resources.grouped_secondary_bytes, 2),
              saturating_multiply(max_spots, 20)));
    }
  }

  const uint64_t grouped_memory_bytes =
      resources.grouped ? plan.estimated_grouped_memory_bytes : 0;
  plan.safety_margin_bytes =
      estimate_memory_path_safety_margin_bytes(saturating_add(
          plan.estimated_peak_intermediate_bytes, grouped_memory_bytes));
  plan.required_peak_memory_bytes = saturating_add(
      saturating_add(plan.estimated_input_bytes,
                     plan.estimated_peak_intermediate_bytes),
      saturating_add(grouped_memory_bytes, plan.safety_margin_bytes));

  // These conservative input-size multipliers model stage-specific working
  // sets. The reordering factor retains the previous whole-pipeline estimate.
  plan.stage_memory_estimates = {
      .preprocessing_bytes = estimate_stage_memory_bytes(
          plan.stage_input_estimates.preprocessing_bytes,
          kPreprocessingIntermediateMultiplier, 0),
      .reordering_bytes = estimate_stage_memory_bytes(
          plan.stage_input_estimates.reordering_bytes,
          kReorderingIntermediateMultiplier, grouped_memory_bytes),
      .encoding_bytes =
          estimate_stage_memory_bytes(plan.stage_input_estimates.encoding_bytes,
                                      kEncodingIntermediateMultiplier, 0),
      .quality_id_bytes = estimate_stage_memory_bytes(
          plan.stage_input_estimates.quality_id_bytes,
          kQualityIdIntermediateMultiplier, 0),
      .stream_compression_bytes = estimate_stage_memory_bytes(
          plan.stage_input_estimates.stream_compression_bytes,
          kStreamCompressionIntermediateMultiplier, 0),
      .archive_staging_bytes = estimate_stage_memory_bytes(
          plan.stage_input_estimates.archive_staging_bytes,
          kArchiveStagingIntermediateMultiplier, grouped_memory_bytes),
  };

  plan.stages = {
      .preprocessing =
          select_stage_path(plan.stage_memory_estimates.preprocessing_bytes,
                            plan.available_memory_bytes),
      .reordering =
          select_stage_path(plan.stage_memory_estimates.reordering_bytes,
                            plan.available_memory_bytes),
      .encoding = select_stage_path(plan.stage_memory_estimates.encoding_bytes,
                                    plan.available_memory_bytes),
      .quality_id =
          select_stage_path(plan.stage_memory_estimates.quality_id_bytes,
                            plan.available_memory_bytes),
      .stream_compression = select_stage_path(
          plan.stage_memory_estimates.stream_compression_bytes,
          plan.available_memory_bytes),
      .archive_staging =
          select_stage_path(plan.stage_memory_estimates.archive_staging_bytes,
                            plan.available_memory_bytes),
  };
  plan.selected_path = plan.stages.requires_disk_workspace()
                           ? compression_storage_path::disk_path
                           : compression_storage_path::memory_path;
  return plan;
}

auto estimate_archive_output_size_bytes(const uint64_t input_bytes)
    -> uint64_t {
  const uint64_t proportional_overhead = input_bytes / kArchiveOverheadDivisor;
  const uint64_t overhead =
      std::max(kMinimumArchiveOverheadBytes, proportional_overhead);
  return saturating_add(input_bytes, overhead);
}

auto estimate_compression_stage_disk_bytes(const compression_stage stage,
                                           const uint64_t input_bytes,
                                           const uint64_t archive_bytes)
    -> uint64_t {
  return estimate_stage_disk_bytes(stage, input_bytes, archive_bytes);
}

auto recheck_auto_compression_stage_memory(compression_storage_plan &plan,
                                           const compression_stage stage,
                                           const uint64_t observed_input_bytes)
    -> bool {
  uint64_t *initial_input_bytes = nullptr;
  uint64_t *observed_input_bytes_slot = nullptr;
  uint64_t *estimated_memory_bytes = nullptr;
  uint64_t *estimated_disk_bytes = nullptr;
  compression_storage_path *stage_path = nullptr;
  uint64_t intermediate_multiplier = 0;
  uint64_t additional_working_bytes = 0;

  switch (stage) {
  case compression_stage::preprocessing:
    initial_input_bytes = &plan.stage_input_estimates.preprocessing_bytes;
    observed_input_bytes_slot =
        &plan.observed_stage_input_bytes.preprocessing_bytes;
    estimated_memory_bytes = &plan.stage_memory_estimates.preprocessing_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.preprocessing_bytes;
    stage_path = &plan.stages.preprocessing;
    intermediate_multiplier = kPreprocessingIntermediateMultiplier;
    break;
  case compression_stage::reordering:
    initial_input_bytes = &plan.stage_input_estimates.reordering_bytes;
    observed_input_bytes_slot =
        &plan.observed_stage_input_bytes.reordering_bytes;
    estimated_memory_bytes = &plan.stage_memory_estimates.reordering_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.reordering_bytes;
    stage_path = &plan.stages.reordering;
    intermediate_multiplier = kReorderingIntermediateMultiplier;
    additional_working_bytes = plan.estimated_grouped_memory_bytes;
    break;
  case compression_stage::encoding:
    initial_input_bytes = &plan.stage_input_estimates.encoding_bytes;
    observed_input_bytes_slot = &plan.observed_stage_input_bytes.encoding_bytes;
    estimated_memory_bytes = &plan.stage_memory_estimates.encoding_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.encoding_bytes;
    stage_path = &plan.stages.encoding;
    intermediate_multiplier = kEncodingIntermediateMultiplier;
    break;
  case compression_stage::quality_id:
    initial_input_bytes = &plan.stage_input_estimates.quality_id_bytes;
    observed_input_bytes_slot =
        &plan.observed_stage_input_bytes.quality_id_bytes;
    estimated_memory_bytes = &plan.stage_memory_estimates.quality_id_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.quality_id_bytes;
    stage_path = &plan.stages.quality_id;
    intermediate_multiplier = kQualityIdIntermediateMultiplier;
    break;
  case compression_stage::stream_compression:
    initial_input_bytes = &plan.stage_input_estimates.stream_compression_bytes;
    observed_input_bytes_slot =
        &plan.observed_stage_input_bytes.stream_compression_bytes;
    estimated_memory_bytes =
        &plan.stage_memory_estimates.stream_compression_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.stream_compression_bytes;
    stage_path = &plan.stages.stream_compression;
    intermediate_multiplier = kStreamCompressionIntermediateMultiplier;
    break;
  case compression_stage::archive_staging:
    initial_input_bytes = &plan.stage_input_estimates.archive_staging_bytes;
    observed_input_bytes_slot =
        &plan.observed_stage_input_bytes.archive_staging_bytes;
    estimated_memory_bytes = &plan.stage_memory_estimates.archive_staging_bytes;
    estimated_disk_bytes = &plan.stage_disk_estimates.archive_staging_bytes;
    stage_path = &plan.stages.archive_staging;
    intermediate_multiplier = kArchiveStagingIntermediateMultiplier;
    additional_working_bytes = plan.estimated_grouped_memory_bytes;
    break;
  }

  *observed_input_bytes_slot = observed_input_bytes;
  if (!plan.automatic || observed_input_bytes <= *initial_input_bytes) {
    return false;
  }

  *estimated_disk_bytes = estimate_stage_disk_bytes(
      stage, observed_input_bytes, plan.estimated_archive_size_bytes);
  if (*stage_path != compression_storage_path::memory_path) {
    return false;
  }

  *estimated_memory_bytes = estimate_stage_memory_bytes(
      observed_input_bytes, intermediate_multiplier, additional_working_bytes);
  if (*estimated_memory_bytes <= plan.available_memory_bytes) {
    return false;
  }

  *stage_path = compression_storage_path::disk_path;
  plan.selected_path = compression_storage_path::disk_path;
  return true;
}

auto estimate_auto_compression_storage_plan(
    const string_list &input_paths, const uint64_t available_memory_bytes,
    const grouped_compression_inputs *grouped) -> compression_storage_plan {
  const uint64_t primary_input_bytes =
      estimate_total_input_size_bytes(input_paths);
  const uint64_t secondary_input_bytes =
      grouped == nullptr
          ? 0
          : estimate_total_input_size_bytes(grouped->secondary_paths);
  uint64_t estimated_input_bytes = primary_input_bytes;
  if (secondary_input_bytes >
      std::numeric_limits<uint64_t>::max() - estimated_input_bytes) {
    estimated_input_bytes = std::numeric_limits<uint64_t>::max();
  } else {
    estimated_input_bytes += secondary_input_bytes;
  }

  return estimate_auto_compression_storage_plan_from_resources({
      .estimated_input_bytes = estimated_input_bytes,
      .available_memory_bytes = available_memory_bytes,
      .grouped_primary_bytes = primary_input_bytes,
      .grouped_secondary_bytes = secondary_input_bytes,
      .grouped = grouped != nullptr,
      .shared_order = grouped != nullptr && grouped->shared_order,
  });
}

} // namespace spring
