// Declares the C++ application entry points for compression and decompression.

#ifndef SPRING_COMMAND_API_H_
#define SPRING_COMMAND_API_H_

#include "params.h"
#include "progress.h"
#include "sra_accessions.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace spring {

using string_list = std::vector<std::string>;
using read_range = std::vector<uint64_t>;
inline constexpr std::size_t kMaxGroupedLaneCount = 5;

// Advanced override for adaptive memory vs disk compression routing.
// automatic keeps the default planner decision; memory/disk force a route.
enum class CompressionStorageRoute : uint8_t {
  automatic = 0,
  memory = 1,
  disk = 2,
};

struct CompressionSourceMetadata {
  compression_params::QualityConfig quality{};
  compression_params::GzipMetadata gzip{};
  bool preserve_id = true;
  bool preserve_quality = true;
  uint32_t minimum_archive_format = 0;
  std::string input_filename_1;
  std::string input_filename_2;
  std::string note;
  sra_accession_set sra_accessions;
  bool collect_sra_accessions = true;
};

// Named options for compress(). Prefer setting fields by name (or C++20
// designated initializers) so strip/audit arguments cannot be swapped.
struct CompressOptions {
  string_list input_paths;
  string_list output_paths;
  int num_threads = 1;
  bool strip_order = false;
  bool strip_quality = false;
  bool strip_ids = false;
  string_list quality_options;
  int compression_level = DEFAULT_COMPRESSION_LEVEL;
  std::string note;
  log_level verbosity = log_level::info;
  bool audit = false;
  std::string r3_path;
  std::string i1_path;
  std::string i2_path;
  double memory_cap_gb = 0.0;
  CompressionStorageRoute compression_route =
      CompressionStorageRoute::automatic;
  // When non-empty, disk-path workspaces (.work-tmp / .grouped-tmp) are placed
  // under this directory instead of next to the output archive (e.g. /dev/shm).
  std::string temp_dir;
  // Used for upgrades after decoding source data without further transforms.
  std::optional<CompressionSourceMetadata> source_metadata = std::nullopt;
  std::optional<CompressionSourceMetadata> source_read3_metadata = std::nullopt;
  std::optional<CompressionSourceMetadata> source_index_metadata = std::nullopt;
  std::array<std::string, kMaxGroupedLaneCount> source_lane_names{};
};

void compress(const CompressOptions &options);

struct UpgradeOptions {
  std::string input_path;
  std::string output_path;
  int num_threads = 1;
  double memory_cap_gb = 0.0;
  CompressionStorageRoute compression_route =
      CompressionStorageRoute::automatic;
  int compression_level = DEFAULT_COMPRESSION_LEVEL;
  std::string temp_dir;
  log_level verbosity = log_level::info;
};

void upgrade(const UpgradeOptions &options);

struct UpdateOptions : UpgradeOptions {
  bool format = false;
  bool accession_number = false;
  bool audit = false;
  bool level_explicit = false;
  bool route_explicit = false;
  bool strip_order = false;
  bool strip_quality = false;
  bool strip_ids = false;
  string_list quality_options;
  std::optional<std::string> note;
};

void update(const UpdateOptions &options);

void decompress(const string_list &input_paths, const string_list &output_paths,
                int num_thr = 1, log_level verbosity_level = log_level::info,
                bool unzip_flag = false, bool require_aligned_lanes = false);

} // namespace spring

#endif // SPRING_COMMAND_API_H_
