#include "app/command_internal.h"
#include "command_api.h"
#include "compression/workflow/storage/compression_storage_estimator.h"
#include "compression_storage_types.h"
#include "progress.h"
#include "resource/memory_budget.h"
#include "resource/memory_manager.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ios>
#include <limits>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace spring {
auto make_uniform_compression_stage_storage_plan(
    const compression_storage_path path) -> compression_stage_storage_plan {
  return {
      .preprocessing = path,
      .reordering = path,
      .encoding = path,
      .quality_id = path,
      .stream_compression = path,
      .archive_staging = path,
  };
}

auto resolve_compression_memory_budget_bytes(const double memory_cap_gb,
                                             memory_detection_report *report)
    -> uint64_t {
  const bool strict_budget_active = memory_budget_is_active();
  const memory_detection_report detection = detect_memory_report();
  if (!strict_budget_active) {
    for (const auto &source : detection.sources) {
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("Memory detection: " + source.name + " (scope=" + source.scope +
                ", confidence=" + source.confidence +
                ", available_bytes=" + std::to_string(source.available_bytes) +
                (source.limit_bytes
                     ? ", limit_bytes=" + std::to_string(*source.limit_bytes)
                     : "") +
                ")");
      });
    }
    for (const auto &warning : detection.warnings) {
      Logger::log_warning(warning);
    }
  }
  if (report != nullptr) {
    *report = detection;
  }
  if (strict_budget_active) {
    return memory_budget_available_bytes();
  }
  if (memory_cap_gb > 0.0) {
    const double bytes = memory_cap_gb * 1024.0 * 1024.0 * 1024.0;
    constexpr double kUint64Limit = 18446744073709551616.0;
    uint64_t budget = 0;
    if (!(bytes < kUint64Limit)) {
      budget = std::numeric_limits<uint64_t>::max();
    } else if (bytes > 0.0) {
      budget = static_cast<uint64_t>(bytes);
    }
    for (const auto &source : detection.sources) {
      if (source.enforced && source.limit_bytes &&
          budget > *source.limit_bytes) {
        Logger::log_warning("Explicit --memory exceeds the detected " +
                            source.name +
                            " limit; the requested budget remains in effect.");
      }
    }
    return budget;
  }
  return detection.available_bytes;
}

auto build_compression_storage_plan_from_resources(
    const compression_storage_resources &resources,
    const CompressionStorageRoute compression_route)
    -> compression_storage_plan {
  if (compression_route == CompressionStorageRoute::automatic) {
    return estimate_auto_compression_storage_plan_from_resources(resources);
  }

  compression_storage_plan plan;
  plan.estimated_input_bytes = resources.estimated_input_bytes;
  plan.available_memory_bytes = resources.available_memory_bytes;
  plan.selected_path = compression_route == CompressionStorageRoute::memory
                           ? compression_storage_path::memory_path
                           : compression_storage_path::disk_path;
  plan.stages = make_uniform_compression_stage_storage_plan(plan.selected_path);
  return plan;
}

auto build_compression_storage_plan(
    const string_list &input_paths, const double memory_cap_gb,
    const CompressionStorageRoute compression_route,
    const grouped_compression_inputs *grouped) -> compression_storage_plan {
  memory_detection_report detection;
  const uint64_t available_memory_bytes =
      resolve_compression_memory_budget_bytes(memory_cap_gb, &detection);
  if (compression_route == CompressionStorageRoute::automatic) {
    auto plan = estimate_auto_compression_storage_plan(
        input_paths, available_memory_bytes, grouped);
    plan.refresh_detected_memory = memory_cap_gb <= 0.0;
    plan.memory_detection_warnings = std::move(detection.warnings);
    return plan;
  }

  compression_storage_plan plan;
  plan.available_memory_bytes = available_memory_bytes;
  plan.selected_path = compression_route == CompressionStorageRoute::memory
                           ? compression_storage_path::memory_path
                           : compression_storage_path::disk_path;
  plan.stages = make_uniform_compression_stage_storage_plan(plan.selected_path);
  return plan;
}

auto resolve_compression_workspace_dir(
    const std::filesystem::path &archive_path, const std::string &temp_dir,
    const char *suffix) -> std::filesystem::path {
  const std::string work_name = archive_path.filename().string() + suffix;
  if (!temp_dir.empty()) {
    // A shared --tmp-dir may host runs that write archives with the same file
    // name in different directories; key the workspace by the full target path
    // so they cannot clobber each other.
    std::error_code error;
    const std::filesystem::path absolute_archive =
        std::filesystem::absolute(archive_path, error).lexically_normal();
    constexpr std::size_t kWorkspaceHashMask = 0xffffffffU;
    const std::size_t path_hash = std::hash<std::string>{}(
        error ? archive_path.string() : absolute_archive.string());
    std::ostringstream unique_name;
    unique_name << archive_path.filename().string() << '.' << std::hex
                << (path_hash & kWorkspaceHashMask) << suffix;
    return std::filesystem::path(temp_dir) / unique_name.str();
  }
  return archive_path.parent_path() / work_name;
}

} // namespace spring
