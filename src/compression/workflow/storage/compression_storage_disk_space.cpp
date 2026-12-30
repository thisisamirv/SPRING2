// Estimates archive/workspace disk requirements and warns when space looks low.

#include "compression/workflow/storage/compression_storage_disk_space.h"
#include "app/command_api.h"

#include "compression/workflow/storage/compression_storage_estimator.h"
#include "compression_storage_types.h"
#include "fs_utils.h"
#include "progress.h"
#include "resource/disk_budget.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <system_error>

namespace spring {

namespace {

constexpr uint64_t kWorkspaceSafetyMarginBytes = 64ULL * 1024ULL * 1024ULL;

auto saturated_add(const uint64_t left, const uint64_t right) -> uint64_t {
  if (right > std::numeric_limits<uint64_t>::max() - left) {
    return std::numeric_limits<uint64_t>::max();
  }
  return left + right;
}

auto resolve_existing_directory(const std::filesystem::path &requested_path,
                                std::error_code &error)
    -> std::filesystem::path {
  std::filesystem::path candidate = requested_path;
  if (candidate.empty()) {
    candidate = std::filesystem::current_path(error);
    if (error) {
      return {};
    }
  } else {
    candidate = std::filesystem::absolute(candidate, error);
    if (error) {
      return {};
    }
  }
  candidate = candidate.lexically_normal();

  while (!candidate.empty()) {
    const bool exists = std::filesystem::exists(candidate, error);
    if (error) {
      return {};
    }
    if (exists) {
      if (std::filesystem::is_directory(candidate, error)) {
        if (error) {
          return {};
        }
        return candidate;
      }
      if (error) {
        return {};
      }
    }

    const std::filesystem::path parent = candidate.parent_path();
    if (parent == candidate) {
      break;
    }
    candidate = parent;
  }

  error = std::make_error_code(std::errc::no_such_file_or_directory);
  return {};
}

auto available_space_at(const std::filesystem::path &requested_path,
                        std::filesystem::path &resolved_path,
                        std::error_code &error)
    -> std::optional<std::filesystem::space_info> {
  resolved_path = resolve_existing_directory(requested_path, error);
  if (error) {
    return std::nullopt;
  }
  const std::filesystem::space_info space =
      std::filesystem::space(resolved_path, error);
  if (error) {
    return std::nullopt;
  }
  return space;
}

auto same_filesystem(const std::filesystem::path &left_path,
                     const std::filesystem::space_info &left_space,
                     const std::filesystem::path &right_path,
                     const std::filesystem::space_info &right_space) -> bool {
  std::error_code left_ec;
  std::error_code right_ec;
  const std::filesystem::path left_canonical =
      std::filesystem::weakly_canonical(left_path, left_ec);
  const std::filesystem::path right_canonical =
      std::filesystem::weakly_canonical(right_path, right_ec);
  if (!left_ec && !right_ec && left_canonical == right_canonical) {
    return true;
  }
  return left_space.capacity == right_space.capacity &&
         left_path.root_name() == right_path.root_name();
}

auto stage_storage_path(const compression_stage_storage_plan &stages,
                        const compression_stage stage)
    -> compression_storage_path {
  switch (stage) {
  case compression_stage::preprocessing:
    return stages.preprocessing;
  case compression_stage::reordering:
    return stages.reordering;
  case compression_stage::encoding:
    return stages.encoding;
  case compression_stage::quality_id:
    return stages.quality_id;
  case compression_stage::stream_compression:
    return stages.stream_compression;
  case compression_stage::archive_staging:
    return stages.archive_staging;
  }
  return compression_storage_path::memory_path;
}

auto stage_disk_estimate(const compression_stage_disk_estimates &estimates,
                         const compression_stage stage) -> uint64_t {
  switch (stage) {
  case compression_stage::preprocessing:
    return estimates.preprocessing_bytes;
  case compression_stage::reordering:
    return estimates.reordering_bytes;
  case compression_stage::encoding:
    return estimates.encoding_bytes;
  case compression_stage::quality_id:
    return estimates.quality_id_bytes;
  case compression_stage::stream_compression:
    return estimates.stream_compression_bytes;
  case compression_stage::archive_staging:
    return estimates.archive_staging_bytes;
  }
  return 0;
}

auto stage_name(const compression_stage stage) -> const char * {
  switch (stage) {
  case compression_stage::preprocessing:
    return "preprocessing";
  case compression_stage::reordering:
    return "reordering";
  case compression_stage::encoding:
    return "encoding";
  case compression_stage::quality_id:
    return "quality/id";
  case compression_stage::stream_compression:
    return "stream compression";
  case compression_stage::archive_staging:
    return "archive staging";
  }
  return "unknown";
}

auto has_disk_stage(const compression_storage_plan &plan,
                    const compression_stage *candidate_disk_stage) -> bool {
  constexpr std::array stages{
      compression_stage::preprocessing,      compression_stage::reordering,
      compression_stage::encoding,           compression_stage::quality_id,
      compression_stage::stream_compression, compression_stage::archive_staging,
  };
  return std::ranges::any_of(stages, [&](const compression_stage stage) {
    return stage_storage_path(plan.stages, stage) ==
               compression_storage_path::disk_path ||
           (candidate_disk_stage != nullptr && *candidate_disk_stage == stage);
  });
}

auto estimate_workspace_bytes(const compression_storage_plan &plan,
                              const compression_stage *candidate_disk_stage)
    -> uint64_t {
  uint64_t bytes = 0;
  constexpr std::array stages{
      compression_stage::preprocessing,      compression_stage::reordering,
      compression_stage::encoding,           compression_stage::quality_id,
      compression_stage::stream_compression, compression_stage::archive_staging,
  };
  for (const compression_stage stage : stages) {
    if (stage_storage_path(plan.stages, stage) ==
            compression_storage_path::disk_path ||
        (candidate_disk_stage != nullptr && *candidate_disk_stage == stage)) {
      bytes = saturated_add(
          bytes, stage_disk_estimate(plan.stage_disk_estimates, stage));
    }
  }
  if (!has_disk_stage(plan, candidate_disk_stage)) {
    return 0;
  }
  bytes = saturated_add(bytes, plan.estimated_grouped_disk_bytes);
  return saturated_add(bytes, kWorkspaceSafetyMarginBytes);
}

auto output_directory(const std::filesystem::path &archive_path)
    -> std::filesystem::path {
  const std::filesystem::path parent = archive_path.parent_path();
  return parent.empty() ? std::filesystem::path(".") : parent;
}

void log_space_query_warning(const char *label,
                             const std::filesystem::path &path,
                             const std::error_code &error) {
  Logger::log_warning(std::string("Unable to assess ") + label +
                      " disk space at '" + path.string() +
                      "': " + error.message());
}

} // namespace

void initialize_compression_disk_space_estimates(
    compression_storage_plan &plan, const string_list &input_paths,
    const grouped_compression_inputs *grouped) {
  if (plan.disk_space_estimates_initialized) {
    return;
  }

  uint64_t input_bytes = plan.estimated_input_bytes;
  if (!plan.automatic || input_bytes == 0) {
    input_bytes = estimate_total_input_size_bytes(input_paths);
    if (grouped != nullptr) {
      input_bytes = saturated_add(input_bytes, estimate_total_input_size_bytes(
                                                   grouped->secondary_paths));
    }
  }

  plan.estimated_input_bytes = input_bytes;
  if (plan.estimated_archive_size_bytes == 0) {
    const compression_archive_input_sizes archive_input_sizes =
        estimate_compression_archive_input_sizes(input_paths, grouped);
    plan.estimated_archive_size_bytes = estimate_archive_output_size_bytes(
        input_bytes, archive_input_sizes.gzip_compressed_bytes,
        archive_input_sizes.plain_bytes);
  }
  if (!plan.automatic) {
    plan.stage_input_estimates = {
        .preprocessing_bytes = input_bytes,
        .reordering_bytes = input_bytes,
        .encoding_bytes = input_bytes,
        .quality_id_bytes = input_bytes,
        .stream_compression_bytes = input_bytes,
        .archive_staging_bytes = input_bytes,
    };
  }

  const std::array<uint64_t, 6> disk_estimates = {
      plan.stage_disk_estimates.preprocessing_bytes,
      plan.stage_disk_estimates.reordering_bytes,
      plan.stage_disk_estimates.encoding_bytes,
      plan.stage_disk_estimates.quality_id_bytes,
      plan.stage_disk_estimates.stream_compression_bytes,
      plan.stage_disk_estimates.archive_staging_bytes,
  };
  const bool estimates_uninitialized = std::ranges::all_of(
      disk_estimates, [](const uint64_t value) { return value == 0; });
  if (estimates_uninitialized) {
    plan.stage_disk_estimates = {
        .preprocessing_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::preprocessing, input_bytes,
            plan.estimated_archive_size_bytes),
        .reordering_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::reordering, input_bytes,
            plan.estimated_archive_size_bytes),
        .encoding_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::encoding, input_bytes,
            plan.estimated_archive_size_bytes),
        .quality_id_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::quality_id, input_bytes,
            plan.estimated_archive_size_bytes),
        .stream_compression_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::stream_compression, input_bytes,
            plan.estimated_archive_size_bytes),
        .archive_staging_bytes = estimate_compression_stage_disk_bytes(
            compression_stage::archive_staging, input_bytes,
            plan.estimated_archive_size_bytes),
    };
  }
  if (grouped != nullptr && plan.estimated_grouped_disk_bytes == 0) {
    plan.estimated_grouped_disk_bytes = input_bytes;
  }
  plan.disk_space_estimates_initialized = true;
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Disk-space estimates: archive_bytes=" +
            std::to_string(plan.estimated_archive_size_bytes) +
            ", planned_workspace_bytes=" +
            std::to_string(estimate_workspace_bytes(plan, nullptr)));
  });
}

void evaluate_compression_disk_space(
    const compression_storage_plan &plan,
    const std::filesystem::path &output_archive_path,
    const std::string &temp_dir,
    const compression_stage *candidate_disk_stage) {
  const uint64_t workspace_bytes =
      estimate_workspace_bytes(plan, candidate_disk_stage);
  const std::filesystem::path output_dir =
      output_directory(output_archive_path);
  const std::filesystem::path workspace_dir =
      temp_dir.empty() ? output_dir : std::filesystem::path(temp_dir);

  std::filesystem::path resolved_output_dir;
  std::error_code output_ec;
  const auto output_space =
      available_space_at(output_dir, resolved_output_dir, output_ec);
  if (!output_space) {
    log_space_query_warning("output", output_dir, output_ec);
  }

  std::filesystem::path resolved_workspace_dir;
  std::error_code workspace_ec;
  std::optional<std::filesystem::space_info> workspace_space;
  if (workspace_bytes > 0) {
    workspace_space =
        available_space_at(workspace_dir, resolved_workspace_dir, workspace_ec);
    if (!workspace_space) {
      log_space_query_warning("temporary workspace", workspace_dir,
                              workspace_ec);
    }
  }

  if (output_space && workspace_space &&
      same_filesystem(resolved_output_dir, *output_space,
                      resolved_workspace_dir, *workspace_space)) {
    const uint64_t estimated_bytes =
        saturated_add(plan.estimated_archive_size_bytes, workspace_bytes);
    const uint64_t combined_required =
        saturated_add(estimated_bytes,
                      disk_space_safety_reserve_bytes(output_space->capacity));
    if (output_space->available < combined_required) {
      Logger::log_warning(
          "Disk space may be insufficient on the output/workspace "
          "filesystem: " +
          std::to_string(output_space->available) +
          " bytes are available; estimated archive plus workspace need is " +
          std::to_string(estimated_bytes) +
          " bytes, plus a filesystem safety reserve of " +
          std::to_string(combined_required - estimated_bytes) + " bytes.");
    }
    return;
  }

  if (output_space &&
      output_space->available < saturated_add(plan.estimated_archive_size_bytes,
                                              disk_space_safety_reserve_bytes(
                                                  output_space->capacity))) {
    const uint64_t required =
        saturated_add(plan.estimated_archive_size_bytes,
                      disk_space_safety_reserve_bytes(output_space->capacity));
    Logger::log_warning(
        "Disk space may be insufficient for the output archive: " +
        std::to_string(output_space->available) +
        " bytes are available; estimated archive size is " +
        std::to_string(plan.estimated_archive_size_bytes) +
        " bytes, plus a filesystem safety reserve of " +
        std::to_string(required - plan.estimated_archive_size_bytes) +
        " bytes.");
  }
  if (workspace_space &&
      workspace_space->available <
          saturated_add(workspace_bytes, disk_space_safety_reserve_bytes(
                                             workspace_space->capacity))) {
    const uint64_t required = saturated_add(
        workspace_bytes,
        disk_space_safety_reserve_bytes(workspace_space->capacity));
    std::string message =
        "Disk space may be insufficient for disk-backed compression stages: " +
        std::to_string(workspace_space->available) +
        " bytes are available; estimated workspace requirement is " +
        std::to_string(workspace_bytes) +
        " bytes, plus a filesystem safety reserve of " +
        std::to_string(required - workspace_bytes) + " bytes.";
    if (candidate_disk_stage != nullptr &&
        stage_storage_path(plan.stages, *candidate_disk_stage) ==
            compression_storage_path::memory_path) {
      message += std::string(" The estimate includes a possible disk fallback "
                             "for stage '") +
                 stage_name(*candidate_disk_stage) + "'.";
    }
    Logger::log_warning(message);
  }
}

} // namespace spring
