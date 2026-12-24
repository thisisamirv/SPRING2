// Declares the compression stage storage plan and estimate data structures.

#ifndef SPRING_COMPRESSION_STORAGE_TYPES_H_
#define SPRING_COMPRESSION_STORAGE_TYPES_H_

#include "app/command_api.h"
#include <cstdint>
#include <string>
#include <vector>

namespace spring {

enum class compression_storage_path : uint8_t { memory_path, disk_path };
enum class compression_stage : uint8_t {
  preprocessing,
  reordering,
  encoding,
  quality_id,
  stream_compression,
  archive_staging
};

struct compression_stage_storage_plan {
  compression_storage_path preprocessing =
      compression_storage_path::memory_path;
  compression_storage_path reordering = compression_storage_path::memory_path;
  compression_storage_path encoding = compression_storage_path::memory_path;
  compression_storage_path quality_id = compression_storage_path::memory_path;
  compression_storage_path stream_compression =
      compression_storage_path::memory_path;
  compression_storage_path archive_staging =
      compression_storage_path::memory_path;

  [[nodiscard]] auto requires_disk_workspace() const -> bool {
    return preprocessing == compression_storage_path::disk_path ||
           reordering == compression_storage_path::disk_path ||
           encoding == compression_storage_path::disk_path ||
           quality_id == compression_storage_path::disk_path ||
           stream_compression == compression_storage_path::disk_path ||
           archive_staging == compression_storage_path::disk_path;
  }
};

struct compression_archive_input_sizes {
  uint64_t gzip_compressed_bytes = 0;
  uint64_t plain_bytes = 0;
};

struct compression_storage_resources {
  uint64_t estimated_input_bytes = 0;
  compression_archive_input_sizes archive_input_sizes{};
  uint64_t available_memory_bytes = 0;
  uint64_t grouped_primary_bytes = 0;
  uint64_t grouped_secondary_bytes = 0;
  bool grouped = false;
  bool shared_order = false;
};

struct compression_stage_memory_estimates {
  uint64_t preprocessing_bytes = 0;
  uint64_t reordering_bytes = 0;
  uint64_t encoding_bytes = 0;
  uint64_t quality_id_bytes = 0;
  uint64_t stream_compression_bytes = 0;
  uint64_t archive_staging_bytes = 0;
};

struct compression_stage_input_estimates {
  uint64_t preprocessing_bytes = 0;
  uint64_t reordering_bytes = 0;
  uint64_t encoding_bytes = 0;
  uint64_t quality_id_bytes = 0;
  uint64_t stream_compression_bytes = 0;
  uint64_t archive_staging_bytes = 0;
};

struct compression_stage_disk_estimates {
  uint64_t preprocessing_bytes = 0;
  uint64_t reordering_bytes = 0;
  uint64_t encoding_bytes = 0;
  uint64_t quality_id_bytes = 0;
  uint64_t stream_compression_bytes = 0;
  uint64_t archive_staging_bytes = 0;
};

struct compression_storage_plan {
  bool automatic = false;
  bool refresh_detected_memory = false;
  std::vector<std::string> memory_detection_warnings;
  bool disk_space_estimates_initialized = false;
  uint64_t estimated_input_bytes = 0;
  uint64_t estimated_archive_size_bytes = 0;
  uint64_t estimated_peak_intermediate_bytes = 0;
  uint64_t estimated_grouped_memory_bytes = 0;
  uint64_t estimated_grouped_disk_bytes = 0;
  uint64_t safety_margin_bytes = 0;
  uint64_t required_peak_memory_bytes = 0;
  uint64_t available_memory_bytes = 0;
  compression_stage_input_estimates stage_input_estimates{};
  compression_stage_input_estimates observed_stage_input_bytes{};
  compression_stage_memory_estimates stage_memory_estimates{};
  compression_stage_disk_estimates stage_disk_estimates{};
  compression_storage_path selected_path = compression_storage_path::disk_path;
  compression_stage_storage_plan stages{};
};

struct grouped_compression_inputs {
  string_list secondary_paths;
  bool shared_order = false;
};

} // namespace spring

#endif // SPRING_COMPRESSION_STORAGE_TYPES_H_
