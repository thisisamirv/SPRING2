// pipeline TUs enable-all remainder Implements the top-level compression
// workflows, including grouped bundle orchestration on top of the shared
// workflow helpers.

#include "app/command_api.h"
#include "app/command_internal.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_audit_internal.h"
#include "archive_integrity.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "common/sra_accessions.h"
#include "common/test_failure_injection.h"
#include "compression/workflow/compression_dispatch.h"
#include "compression/workflow/grouped_lanes/grouped_lane_order.h"
#include "compression/workflow/storage/compression_storage_disk_space.h"
#include "compression/workflow/storage/compression_storage_estimator.h"
#include "compression_storage_types.h"
#include "fs_utils.h"
#include "input_preparation.h"
#include "interrupt.h"
#include "io_utils.h"
#include "paired_end_mate_ordering.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "quality_id_reordering.h"
#include "read_reordering.h"
#include "resource/memory_budget.h"
#include "resource/memory_manager.h"
#include "startup_input_sampling.h"
#include "stream_reordering.h"
#include "text_format.h"
#include "thread_pool.h"
#include "version.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

namespace {

constexpr uint64_t kExternalMphfBytesPerKey = 40;
constexpr uint64_t kInMemoryMphfBytesPerKey = 40;

constexpr float kStagePreprocessEnd = 0.25F;
constexpr float kStageReorderEnd = 0.50F;
constexpr float kStageEncodeEnd = 0.85F;
constexpr float kStageStreamsEnd = 0.95F;
constexpr int kMaxCompressionLevel = 9;

auto has_memory_compression_stage(const compression_stage_storage_plan &stages)
    -> bool {
  return stages.preprocessing == compression_storage_path::memory_path ||
         stages.reordering == compression_storage_path::memory_path ||
         stages.encoding == compression_storage_path::memory_path ||
         stages.quality_id == compression_storage_path::memory_path ||
         stages.stream_compression == compression_storage_path::memory_path ||
         stages.archive_staging == compression_storage_path::memory_path;
}

[[nodiscard]] auto parse_meta_u64(const std::string &text,
                                  const char *field_name) -> uint64_t {
  constexpr uint64_t kDecimalBase = 10;
  const auto fail = [field_name]() -> void {
    throw std::runtime_error(std::string("Corrupt intermediate metadata for ") +
                             field_name + ".");
  };
  if (text.empty()) {
    fail();
  }
  uint64_t value = 0;
  for (const char digit : text) {
    if (digit < '0' || digit > '9') {
      fail();
    }
    const auto digit_value = static_cast<unsigned>(digit - '0');
    if (value >
        (std::numeric_limits<uint64_t>::max() - digit_value) / kDecimalBase) {
      fail();
    }
    value = (value * kDecimalBase) + digit_value;
  }
  return value;
}

[[nodiscard]] auto parse_meta_u32(const std::string &text,
                                  const char *field_name) -> uint32_t {
  const uint64_t value = parse_meta_u64(text, field_name);
  if (value > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error(std::string("Intermediate metadata for ") +
                             field_name + " exceeds uint32 range.");
  }
  return static_cast<uint32_t>(value);
}

[[nodiscard]] auto file_size_or_throw(const std::filesystem::path &path,
                                      const char *label) -> uint64_t {
  std::error_code file_ec;
  const uint64_t size = std::filesystem::file_size(path, file_ec);
  if (file_ec) {
    throw std::runtime_error(std::string("Failed to stat ") + label + " '" +
                             path.string() + "': " + file_ec.message());
  }
  return size;
}

[[nodiscard]] auto saturated_byte_sum(const uint64_t left, const uint64_t right)
    -> uint64_t {
  return right > std::numeric_limits<uint64_t>::max() - left
             ? std::numeric_limits<uint64_t>::max()
             : left + right;
}

[[nodiscard]] auto saturated_byte_product(const uint64_t count,
                                          const uint64_t element_size)
    -> uint64_t {
  return count != 0 &&
                 element_size > std::numeric_limits<uint64_t>::max() / count
             ? std::numeric_limits<uint64_t>::max()
             : count * element_size;
}

[[nodiscard]] auto directory_size_or_throw(const std::filesystem::path &root,
                                           const char *label) -> uint64_t {
  std::error_code iterator_ec;
  std::filesystem::recursive_directory_iterator current(root, iterator_ec);
  if (iterator_ec) {
    throw std::runtime_error(std::string("Failed to inspect ") + label + " '" +
                             root.string() + "': " + iterator_ec.message());
  }

  uint64_t bytes = 0;
  const std::filesystem::recursive_directory_iterator end;
  while (current != end) {
    std::error_code type_ec;
    const bool is_regular_file = current->is_regular_file(type_ec);
    if (type_ec) {
      throw std::runtime_error(std::string("Failed to inspect ") + label +
                               " '" + current->path().string() +
                               "': " + type_ec.message());
    }
    if (is_regular_file) {
      bytes =
          saturated_byte_sum(bytes, file_size_or_throw(current->path(), label));
    }
    current.increment(iterator_ec);
    if (iterator_ec) {
      throw std::runtime_error(std::string("Failed to inspect ") + label +
                               " '" + root.string() +
                               "': " + iterator_ec.message());
    }
  }
  return bytes;
}

[[nodiscard]] auto string_or_file_size(const std::string &contents,
                                       const std::string &path,
                                       const char *label) -> uint64_t {
  if (!contents.empty() || path.empty()) {
    return static_cast<uint64_t>(contents.size());
  }
  return file_size_or_throw(path, label);
}

[[nodiscard]] auto
measure_preprocess_inputs(const prepared_compression_inputs &prepared_inputs,
                          const std::vector<std::string> *memory_inputs)
    -> uint64_t {
  if (memory_inputs != nullptr) {
    return std::accumulate(
        memory_inputs->begin(), memory_inputs->end(), uint64_t{0},
        [](uint64_t bytes, const std::string &input) {
          return saturated_byte_sum(bytes, static_cast<uint64_t>(input.size()));
        });
  }

  uint64_t bytes = estimate_input_file_size_bytes(prepared_inputs.input_path_1);
  if (!prepared_inputs.input_path_2.empty()) {
    bytes = saturated_byte_sum(
        bytes, estimate_input_file_size_bytes(prepared_inputs.input_path_2));
  }
  return bytes;
}

[[nodiscard]] auto
measure_reorder_inputs(const reorder_input_artifact &artifact) -> uint64_t {
  uint64_t bytes = 0;
  for (std::size_t stream = 0; stream < artifact.clean_read_streams.size();
       ++stream) {
    bytes = saturated_byte_sum(
        bytes, string_or_file_size(artifact.clean_read_streams.at(stream),
                                   artifact.clean_read_files.at(stream),
                                   "reordering input"));
  }
  bytes = saturated_byte_sum(bytes, string_or_file_size(artifact.n_read_bytes,
                                                        artifact.n_read_file,
                                                        "reordering input"));
  return saturated_byte_sum(bytes,
                            string_or_file_size(artifact.n_read_order_bytes,
                                                artifact.n_read_order_file,
                                                "reordering input"));
}

[[nodiscard]] auto
measure_reorder_encoder_inputs(const reorder_encoder_artifact &artifact)
    -> uint64_t {
  uint64_t bytes = 0;
  for (const reorder_encoder_shard &shard : artifact.aligned_shards) {
    bytes = saturated_byte_sum(bytes, string_or_file_size(shard.read_bytes,
                                                          shard.read_file,
                                                          "encoding input"));
    bytes = saturated_byte_sum(
        bytes, string_or_file_size(shard.orientation_bytes,
                                   shard.orientation_file, "encoding input"));
    bytes = saturated_byte_sum(bytes, string_or_file_size(shard.flag_bytes,
                                                          shard.flag_file,
                                                          "encoding input"));
    bytes = saturated_byte_sum(bytes, string_or_file_size(shard.position_bytes,
                                                          shard.position_file,
                                                          "encoding input"));
    bytes = saturated_byte_sum(bytes, string_or_file_size(shard.order_bytes,
                                                          shard.order_file,
                                                          "encoding input"));
    bytes = saturated_byte_sum(
        bytes, string_or_file_size(shard.read_length_bytes,
                                   shard.read_length_file, "encoding input"));
  }
  bytes = saturated_byte_sum(bytes,
                             string_or_file_size(artifact.singleton_read_bytes,
                                                 artifact.singleton_read_file,
                                                 "encoding input"));
  bytes = saturated_byte_sum(bytes,
                             string_or_file_size(artifact.singleton_order_bytes,
                                                 artifact.singleton_order_file,
                                                 "encoding input"));
  bytes = saturated_byte_sum(bytes, string_or_file_size(artifact.n_read_bytes,
                                                        artifact.n_read_file,
                                                        "encoding input"));
  return saturated_byte_sum(
      bytes, string_or_file_size(artifact.n_read_order_bytes,
                                 artifact.n_read_order_file, "encoding input"));
}

[[nodiscard]] auto measure_post_encode_side_streams(
    const post_encode_side_stream_artifact &artifact,
    const std::filesystem::path &artifact_root) -> uint64_t {
  const auto add_stream = [](uint64_t bytes, const std::string &stream) {
    return saturated_byte_sum(bytes, stream.size());
  };
  const uint64_t id_bytes =
      std::accumulate(artifact.raw_id_streams.begin(),
                      artifact.raw_id_streams.end(), uint64_t{0}, add_stream);
  const uint64_t memory_bytes =
      std::accumulate(artifact.raw_quality_streams.begin(),
                      artifact.raw_quality_streams.end(), id_bytes, add_stream);
  if (memory_bytes != 0 || artifact_root.empty()) {
    return memory_bytes;
  }
  std::error_code exists_ec;
  const bool root_exists = std::filesystem::exists(artifact_root, exists_ec);
  if (exists_ec) {
    throw std::runtime_error("Failed to inspect quality/id input '" +
                             artifact_root.string() +
                             "': " + exists_ec.message());
  }
  if (!root_exists) {
    return 0;
  }
  return directory_size_or_throw(artifact_root, "quality/id input");
}

[[nodiscard]] auto measure_reordered_streams(
    const reordered_stream_artifact &artifact, const bool streams_on_disk,
    const std::filesystem::path &artifact_root) -> uint64_t {
  if (streams_on_disk) {
    return directory_size_or_throw(artifact_root, "stream-compression input");
  }

  uint64_t bytes = artifact.orientation_entries.size();
  bytes = saturated_byte_sum(
      bytes, saturated_byte_product(artifact.position_entries.size(),
                                    sizeof(uint64_t)));
  bytes = saturated_byte_sum(
      bytes, saturated_byte_product(artifact.read_length_entries.size(),
                                    sizeof(uint16_t)));
  bytes = saturated_byte_sum(
      bytes, saturated_byte_product(artifact.read_order_entries.size(),
                                    sizeof(uint32_t)));
  bytes = saturated_byte_sum(bytes, artifact.noise_serialized.size());
  bytes = saturated_byte_sum(
      bytes, saturated_byte_product(artifact.noise_positions.size(),
                                    sizeof(uint16_t)));
  bytes = saturated_byte_sum(bytes, artifact.unaligned_serialized.size());
  for (const auto &[name, contents] : artifact.archive_members) {
    (void)name;
    bytes = saturated_byte_sum(bytes, contents.size());
  }
  return bytes;
}

struct archive_staging_inputs {
  std::reference_wrapper<const std::unordered_map<std::string, std::string>>
      archive_members;
  std::reference_wrapper<const std::unordered_map<std::string, std::string>>
      staged_paths;
};

[[nodiscard]] auto
measure_archive_staging_inputs(const archive_staging_inputs &inputs)
    -> uint64_t {
  uint64_t bytes = 0;
  for (const auto &[name, contents] : inputs.archive_members.get()) {
    (void)name;
    bytes = saturated_byte_sum(bytes, contents.size());
  }
  for (const auto &[name, path] : inputs.staged_paths.get()) {
    (void)name;
    bytes = saturated_byte_sum(
        bytes, file_size_or_throw(path, "archive-staging input"));
  }
  return bytes;
}

[[nodiscard]] auto stage_input_estimate(const compression_storage_plan &plan,
                                        const compression_stage stage)
    -> uint64_t {
  switch (stage) {
  case compression_stage::preprocessing:
    return plan.stage_input_estimates.preprocessing_bytes;
  case compression_stage::reordering:
    return plan.stage_input_estimates.reordering_bytes;
  case compression_stage::encoding:
    return plan.stage_input_estimates.encoding_bytes;
  case compression_stage::quality_id:
    return plan.stage_input_estimates.quality_id_bytes;
  case compression_stage::stream_compression:
    return plan.stage_input_estimates.stream_compression_bytes;
  case compression_stage::archive_staging:
    return plan.stage_input_estimates.archive_staging_bytes;
  }
  return 0;
}

[[nodiscard]] auto stage_memory_estimate(const compression_storage_plan &plan,
                                         const compression_stage stage)
    -> uint64_t {
  switch (stage) {
  case compression_stage::preprocessing:
    return plan.stage_memory_estimates.preprocessing_bytes;
  case compression_stage::reordering:
    return plan.stage_memory_estimates.reordering_bytes;
  case compression_stage::encoding:
    return plan.stage_memory_estimates.encoding_bytes;
  case compression_stage::quality_id:
    return plan.stage_memory_estimates.quality_id_bytes;
  case compression_stage::stream_compression:
    return plan.stage_memory_estimates.stream_compression_bytes;
  case compression_stage::archive_staging:
    return plan.stage_memory_estimates.archive_staging_bytes;
  }
  return 0;
}

[[nodiscard]] auto stage_name(const compression_stage stage) -> const char * {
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

template <typename Measure, typename DiskCheck>
auto recheck_stage_if_needed(compression_storage_plan &plan,
                             const compression_stage stage,
                             const Measure &measure,
                             const DiskCheck &check_disk_space) -> bool {
  if (!plan.automatic) {
    return false;
  }
  if (plan.refresh_detected_memory) {
    const auto detection = detect_memory_report();
    plan.available_memory_bytes =
        std::min(detection.available_bytes, memory_budget_available_bytes());
    for (const auto &warning : detection.warnings) {
      if (std::ranges::find(plan.memory_detection_warnings, warning) ==
          plan.memory_detection_warnings.end()) {
        Logger::log_warning(warning);
        plan.memory_detection_warnings.push_back(warning);
      }
    }
  }
  const uint64_t observed_input_bytes = measure();
  const bool input_exceeded_estimate =
      observed_input_bytes > stage_input_estimate(plan, stage);
  const bool changed =
      recheck_auto_compression_stage_memory(plan, stage, observed_input_bytes);
  if (input_exceeded_estimate || changed) {
    check_disk_space(&stage);
  }
  if (changed) {
    Logger::log_warning(std::string("Automatic route changed stage '") +
                        stage_name(stage) + "' to disk: observed_input_bytes=" +
                        std::to_string(observed_input_bytes) +
                        ", initial_input_estimate_bytes=" +
                        std::to_string(stage_input_estimate(plan, stage)) +
                        ", reestimated_memory_bytes=" +
                        std::to_string(stage_memory_estimate(plan, stage)) +
                        ", available_memory_bytes=" +
                        std::to_string(plan.available_memory_bytes));
  }
  return changed;
}

void create_directories_or_throw(const std::filesystem::path &path,
                                 const char *label) {
  std::error_code create_ec;
  std::filesystem::create_directories(path, create_ec);
  if (create_ec) {
    throw std::runtime_error(std::string("Failed to create ") + label + " '" +
                             path.string() + "': " + create_ec.message());
  }
}

void release_string(std::string &value) { std::string().swap(value); }

template <typename T> void release_vector(std::vector<T> &value) {
  std::vector<T>().swap(value);
}

void release_post_encode_side_stream_artifact(
    post_encode_side_stream_artifact &artifact) {
  for (std::string &stream : artifact.raw_id_streams) {
    release_string(stream);
  }
  for (std::string &stream : artifact.raw_quality_streams) {
    release_string(stream);
  }
}

void release_reorder_encoder_artifact(reorder_encoder_artifact &artifact) {
  for (reorder_encoder_shard &shard : artifact.aligned_shards) {
    release_string(shard.read_bytes);
    release_string(shard.orientation_bytes);
    release_string(shard.flag_bytes);
    release_string(shard.position_bytes);
    release_string(shard.order_bytes);
    release_string(shard.read_length_bytes);
  }
  std::vector<reorder_encoder_shard>().swap(artifact.aligned_shards);
  release_string(artifact.singleton_read_bytes);
  release_string(artifact.singleton_order_bytes);
  release_string(artifact.n_read_bytes);
  release_string(artifact.n_read_order_bytes);
  artifact.singleton_count = 0;
}

void release_reordered_stream_artifact(reordered_stream_artifact &artifact) {
  release_vector(artifact.orientation_entries);
  release_vector(artifact.position_entries);
  release_vector(artifact.read_length_entries);
  release_vector(artifact.read_order_entries);
  release_vector(artifact.noise_serialized);
  release_vector(artifact.noise_positions);
  release_vector(artifact.unaligned_serialized);
  std::unordered_map<std::string, std::string>().swap(artifact.archive_members);
  artifact.unaligned_char_count = 0;
}

auto read_binary_file(const std::string &path) -> std::string {
  std::ifstream const input(path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open intermediate file '" + path +
                             "'.");
  }

  std::ostringstream contents(std::ios::binary);
  contents << input.rdbuf();
  if (input.bad()) {
    throw std::runtime_error("Failed to read intermediate file '" + path +
                             "'.");
  }
  return contents.str();
}

template <typename T>
auto vector_to_bytes(const std::vector<T> &values) -> std::string {
  if (values.empty()) {
    return {};
  }

  std::string bytes(values.size() * sizeof(T), '\0');
  std::memcpy(bytes.data(), values.data(), bytes.size());
  return bytes;
}

template <typename T>
auto bytes_to_vector(const std::string &bytes, const char *field_name)
    -> std::vector<T> {
  if ((bytes.size() % sizeof(T)) != 0) {
    throw std::runtime_error(std::string("Corrupt intermediate artifact for ") +
                             field_name + ".");
  }

  std::vector<T> values(bytes.size() / sizeof(T));
  if (!bytes.empty()) {
    std::memcpy(values.data(), bytes.data(), bytes.size());
  }
  return values;
}

void reset_directory(const std::filesystem::path &path) {
  std::error_code remove_ec;
  std::filesystem::remove_all(path, remove_ec);
  if (remove_ec) {
    throw std::runtime_error("Failed to clear intermediate directory '" +
                             path.string() + "': " + remove_ec.message());
  }

  std::error_code create_ec;
  std::filesystem::create_directories(path, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create intermediate directory '" +
                             path.string() + "': " + create_ec.message());
  }
}

void spill_reorder_encoder_artifact(const reorder_encoder_artifact &artifact,
                                    const std::string &root_dir) {
  reset_directory(root_dir);
  write_archive_member_file(root_dir, "meta/shard_count.txt",
                            std::to_string(artifact.aligned_shards.size()));
  write_archive_member_file(root_dir, "meta/singleton_count.txt",
                            std::to_string(artifact.singleton_count));
  write_archive_member_file(root_dir, "singleton_read_bytes.bin",
                            artifact.singleton_read_bytes);
  write_archive_member_file(root_dir, "singleton_order_bytes.bin",
                            artifact.singleton_order_bytes);
  write_archive_member_file(root_dir, "n_read_bytes.bin",
                            artifact.n_read_bytes);
  write_archive_member_file(root_dir, "n_read_order_bytes.bin",
                            artifact.n_read_order_bytes);

  for (size_t index = 0; index < artifact.aligned_shards.size(); ++index) {
    const std::string prefix = "aligned_shards/" + std::to_string(index) + "/";
    const reorder_encoder_shard &shard = artifact.aligned_shards.at(index);
    write_archive_member_file(root_dir, prefix + "read_bytes.bin",
                              shard.read_bytes);
    write_archive_member_file(root_dir, prefix + "orientation_bytes.bin",
                              shard.orientation_bytes);
    write_archive_member_file(root_dir, prefix + "flag_bytes.bin",
                              shard.flag_bytes);
    write_archive_member_file(root_dir, prefix + "position_bytes.bin",
                              shard.position_bytes);
    write_archive_member_file(root_dir, prefix + "order_bytes.bin",
                              shard.order_bytes);
    write_archive_member_file(root_dir, prefix + "read_length_bytes.bin",
                              shard.read_length_bytes);
  }
}

auto load_reorder_encoder_artifact(const std::string &root_dir,
                                   bool stream_from_disk = false)
    -> reorder_encoder_artifact {
  reorder_encoder_artifact artifact;
  artifact.singleton_count =
      parse_meta_u32(read_binary_file(resolve_archive_entry_disk_path(
                         root_dir, "meta/singleton_count.txt")),
                     "meta/singleton_count.txt");
  const size_t shard_count = static_cast<size_t>(
      parse_meta_u64(read_binary_file(resolve_archive_entry_disk_path(
                         root_dir, "meta/shard_count.txt")),
                     "meta/shard_count.txt"));
  if (stream_from_disk) {
    // Record file paths so readsingletons() can stream directly — avoids
    // loading the full raw singleton bytes into RAM.
    artifact.singleton_read_file =
        resolve_archive_entry_disk_path(root_dir, "singleton_read_bytes.bin");
    artifact.singleton_order_file =
        resolve_archive_entry_disk_path(root_dir, "singleton_order_bytes.bin");
    artifact.n_read_file =
        resolve_archive_entry_disk_path(root_dir, "n_read_bytes.bin");
    artifact.n_read_order_file =
        resolve_archive_entry_disk_path(root_dir, "n_read_order_bytes.bin");
    // Record shard file paths so the encoder can stream directly from disk —
    // avoids loading all aligned shard bytes into RAM simultaneously.
    artifact.aligned_shards.resize(shard_count);
    for (size_t index = 0; index < shard_count; ++index) {
      const std::string prefix =
          "aligned_shards/" + std::to_string(index) + "/";
      reorder_encoder_shard &shard = artifact.aligned_shards.at(index);
      shard.flag_file =
          resolve_archive_entry_disk_path(root_dir, prefix + "flag_bytes.bin");
      shard.read_file =
          resolve_archive_entry_disk_path(root_dir, prefix + "read_bytes.bin");
      shard.orientation_file = resolve_archive_entry_disk_path(
          root_dir, prefix + "orientation_bytes.bin");
      shard.position_file = resolve_archive_entry_disk_path(
          root_dir, prefix + "position_bytes.bin");
      shard.order_file =
          resolve_archive_entry_disk_path(root_dir, prefix + "order_bytes.bin");
      shard.read_length_file = resolve_archive_entry_disk_path(
          root_dir, prefix + "read_length_bytes.bin");
    }
  } else {
    artifact.singleton_read_bytes = read_binary_file(
        resolve_archive_entry_disk_path(root_dir, "singleton_read_bytes.bin"));
    artifact.singleton_order_bytes = read_binary_file(
        resolve_archive_entry_disk_path(root_dir, "singleton_order_bytes.bin"));
    artifact.n_read_bytes = read_binary_file(
        resolve_archive_entry_disk_path(root_dir, "n_read_bytes.bin"));
    artifact.n_read_order_bytes = read_binary_file(
        resolve_archive_entry_disk_path(root_dir, "n_read_order_bytes.bin"));
    artifact.aligned_shards.resize(shard_count);
    for (size_t index = 0; index < shard_count; ++index) {
      const std::string prefix =
          "aligned_shards/" + std::to_string(index) + "/";
      reorder_encoder_shard &shard = artifact.aligned_shards.at(index);
      shard.read_bytes = read_binary_file(
          resolve_archive_entry_disk_path(root_dir, prefix + "read_bytes.bin"));
      shard.orientation_bytes =
          read_binary_file(resolve_archive_entry_disk_path(
              root_dir, prefix + "orientation_bytes.bin"));
      shard.flag_bytes = read_binary_file(
          resolve_archive_entry_disk_path(root_dir, prefix + "flag_bytes.bin"));
      shard.position_bytes = read_binary_file(resolve_archive_entry_disk_path(
          root_dir, prefix + "position_bytes.bin"));
      shard.order_bytes = read_binary_file(resolve_archive_entry_disk_path(
          root_dir, prefix + "order_bytes.bin"));
      shard.read_length_bytes =
          read_binary_file(resolve_archive_entry_disk_path(
              root_dir, prefix + "read_length_bytes.bin"));
    }
  }
  return artifact;
}

void spill_post_encode_side_stream_artifact(
    const post_encode_side_stream_artifact &artifact,
    const std::string &root_dir) {
  reset_directory(root_dir);
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    write_archive_member_file(
        root_dir, "quality_" + std::to_string(stream_index + 1) + ".raw",
        artifact.raw_quality_streams.at(stream_index));
    write_archive_member_file(root_dir,
                              "id_" + std::to_string(stream_index + 1) + ".raw",
                              artifact.raw_id_streams.at(stream_index));
  }
}

auto load_post_encode_side_stream_artifact(const std::string &root_dir)
    -> post_encode_side_stream_artifact {
  post_encode_side_stream_artifact artifact;
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    const std::string stream_suffix = std::to_string(stream_index + 1);
    artifact.raw_quality_streams.at(stream_index) =
        read_binary_file(resolve_archive_entry_disk_path(
            root_dir, "quality_" + stream_suffix + ".raw"));
    artifact.raw_id_streams.at(stream_index) =
        read_binary_file(resolve_archive_entry_disk_path(
            root_dir, "id_" + stream_suffix + ".raw"));
  }
  return artifact;
}

auto load_reordered_stream_artifact(const std::string &root_dir)
    -> reordered_stream_artifact {
  reordered_stream_artifact artifact;
  artifact.unaligned_char_count =
      parse_meta_u64(read_binary_file(resolve_archive_entry_disk_path(
                         root_dir, "meta/unaligned_char_count.txt")),
                     "meta/unaligned_char_count.txt");
  artifact.orientation_entries =
      bytes_to_vector<char>(read_binary_file(resolve_archive_entry_disk_path(
                                root_dir, "orientation_entries.bin")),
                            "orientation_entries");
  artifact.position_entries = bytes_to_vector<uint64_t>(
      read_binary_file(
          resolve_archive_entry_disk_path(root_dir, "position_entries.bin")),
      "position_entries");
  artifact.read_length_entries = bytes_to_vector<uint16_t>(
      read_binary_file(
          resolve_archive_entry_disk_path(root_dir, "read_length_entries.bin")),
      "read_length_entries");
  artifact.read_order_entries = bytes_to_vector<uint32_t>(
      read_binary_file(
          resolve_archive_entry_disk_path(root_dir, "read_order_entries.bin")),
      "read_order_entries");
  artifact.noise_serialized =
      bytes_to_vector<char>(read_binary_file(resolve_archive_entry_disk_path(
                                root_dir, "noise_serialized.bin")),
                            "noise_serialized");
  artifact.noise_positions = bytes_to_vector<uint16_t>(
      read_binary_file(
          resolve_archive_entry_disk_path(root_dir, "noise_positions.bin")),
      "noise_positions");
  artifact.unaligned_serialized =
      bytes_to_vector<char>(read_binary_file(resolve_archive_entry_disk_path(
                                root_dir, "unaligned_serialized.bin")),
                            "unaligned_serialized");

  const std::filesystem::path archive_root =
      std::filesystem::path(root_dir) / "archive_members";
  if (std::filesystem::exists(archive_root)) {
    std::vector<std::filesystem::path> member_paths;
    for (const std::filesystem::directory_entry &entry :
         std::filesystem::recursive_directory_iterator(archive_root)) {
      if (entry.is_regular_file()) {
        member_paths.push_back(entry.path());
      }
    }
    std::ranges::sort(member_paths);
    for (const std::filesystem::path &member_path : member_paths) {
      const std::string archive_path =
          std::filesystem::relative(member_path, archive_root).generic_string();
      artifact.archive_members.insert_or_assign(
          archive_path, read_binary_file(member_path.string()));
    }
  }

  return artifact;
}

void spill_reordered_stream_artifact(const reordered_stream_artifact &artifact,
                                     const std::string &root_dir) {
  reset_directory(root_dir);
  write_archive_member_file(root_dir, "meta/unaligned_char_count.txt",
                            std::to_string(artifact.unaligned_char_count));
  write_archive_member_file(root_dir, "orientation_entries.bin",
                            vector_to_bytes(artifact.orientation_entries));
  write_archive_member_file(root_dir, "position_entries.bin",
                            vector_to_bytes(artifact.position_entries));
  write_archive_member_file(root_dir, "read_length_entries.bin",
                            vector_to_bytes(artifact.read_length_entries));
  write_archive_member_file(root_dir, "read_order_entries.bin",
                            vector_to_bytes(artifact.read_order_entries));
  write_archive_member_file(root_dir, "noise_serialized.bin",
                            vector_to_bytes(artifact.noise_serialized));
  write_archive_member_file(root_dir, "noise_positions.bin",
                            vector_to_bytes(artifact.noise_positions));
  write_archive_member_file(root_dir, "unaligned_serialized.bin",
                            vector_to_bytes(artifact.unaligned_serialized));
  for (const auto &[archive_path, contents] : artifact.archive_members) {
    write_archive_member_file(
        (std::filesystem::path(root_dir) / "archive_members").string(),
        archive_path, contents);
  }
}

void configure_disk_backed_mphf(compression_params &cp,
                                const std::filesystem::path &standard_work_dir,
                                const uint64_t available_memory_bytes) {
  constexpr unsigned kMebibyteShift = 20U;
  const uint64_t total_clean_reads =
      static_cast<uint64_t>(cp.read_info.num_reads_clean.at(0)) +
      static_cast<uint64_t>(cp.read_info.num_reads_clean.at(1));
  // Conservative disk-space estimate for pthash external builder:
  // peak ≈ num_keys × (sizeof(bucket_payload_pair)=16 +
  // sizeof(uint64_t)=8) plus bucket-count overhead (~10 bytes/key).  Use
  // 40 bytes/key overall.
  const uint64_t external_mphf_disk_needed =
      total_clean_reads * kExternalMphfBytesPerKey;
  // Conservative in-memory estimate for the in-core MPHF builder path.
  // Keep headroom for the rest of the pipeline by requiring at least
  // ~2x this estimate before preferring in-memory mode.
  const uint64_t in_memory_mphf_needed =
      total_clean_reads * kInMemoryMphfBytesPerKey;
  const bool can_afford_in_memory_mphf =
      available_memory_bytes > 0 &&
      available_memory_bytes >= (in_memory_mphf_needed * 2);
  std::error_code space_ec;
  const auto disk_info = std::filesystem::space(standard_work_dir, space_ec);
  const bool disk_ok =
      !space_ec && disk_info.available >= external_mphf_disk_needed;
  if (can_afford_in_memory_mphf) {
    cp.encoding.use_external_mphf = false;
    cp.encoding.mphf_tmp_dir.clear();
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("disk_path: RAM budget sufficient for in-memory MPHF "
              "(available_memory=" +
              std::to_string(available_memory_bytes >> kMebibyteShift) +
              " MiB, estimated_needed=" +
              std::to_string(in_memory_mphf_needed >> kMebibyteShift) +
              " MiB); using in-memory builder to avoid temp-disk latency.");
    });
  } else if (disk_ok) {
    // External-memory MPHF: off-load MPHF key data to disk temp files
    // so the in-memory sort/search structures never materialise
    // simultaneously.
    cp.encoding.use_external_mphf = true;
    cp.encoding.mphf_tmp_dir = standard_work_dir.string();
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("disk_path: using external-memory MPHF builder (available=" +
              std::to_string(disk_info.available >> kMebibyteShift) +
              " MiB, needed=" +
              std::to_string(external_mphf_disk_needed >> kMebibyteShift) +
              " MiB)");
    });
  } else {
    // Thread capping: insufficient temp-disk for external MPHF — reduce
    // thread count to keep per-thread encoder buffers within budget.
    // Assume half the available memory is available for thread buffers;
    // allow ~4 GiB per thread.
    constexpr uint64_t kBytesPerThread = 4ULL << 30U;
    const uint64_t thread_budget =
        available_memory_bytes > 0 ? available_memory_bytes / 2 : 0;
    // No measured RAM budget: fall back to a single encoder thread so
    // per-thread buffers cannot balloon unbounded.
    const int safe_threads =
        thread_budget > 0 ? static_cast<int>(std::max(
                                uint64_t{1}, thread_budget / kBytesPerThread))
                          : 1;
    if (safe_threads < cp.encoding.num_thr) {
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("disk_path: insufficient temp-disk for external MPHF "
                "(available=" +
                std::to_string(
                    space_ec ? 0U : disk_info.available >> kMebibyteShift) +
                " MiB, needed=" +
                std::to_string(external_mphf_disk_needed >> kMebibyteShift) +
                " MiB); reducing encoding threads " +
                std::to_string(cp.encoding.num_thr) + " -> " +
                std::to_string(safe_threads));
      });
      cp.encoding.num_thr = safe_threads;
    }
  }
}

template <typename StageMembers, typename StageFromDir,
          typename EnsureWorkspace, typename DiskCheck>
struct short_read_encode_state {
  short_read_encode_state(
      compression_params &cp_ref, preprocess_artifact &preprocess_ref,
      std::unordered_map<std::string, std::string> &archive_members_ref,
      const compression_io_config &io_config_ref, ProgressBar &progress_ref,
      compression_storage_plan &storage_plan_ref,
      const StageMembers &stage_members, const StageFromDir &stage_from_dir,
      const EnsureWorkspace &ensure_workspace, const DiskCheck &disk_check)
      : cp(cp_ref), preprocess_output(preprocess_ref),
        archive_members(archive_members_ref), io_config(io_config_ref),
        progress(progress_ref), storage_plan(storage_plan_ref),
        stage_archive_members(stage_members),
        stage_archive_members_from_dir(stage_from_dir),
        ensure_disk_workspace(ensure_workspace), check_disk_space(disk_check),
        reorder_artifact{}, post_encode_side_streams{},
        reordered_streams_artifact{} {}

  std::reference_wrapper<compression_params> cp;
  std::reference_wrapper<preprocess_artifact> preprocess_output;
  std::reference_wrapper<std::unordered_map<std::string, std::string>>
      archive_members;
  std::reference_wrapper<const compression_io_config> io_config;
  std::reference_wrapper<ProgressBar> progress;
  bool preserve_order = false;
  std::filesystem::path standard_work_dir;
  bool preserve_quality = false;
  std::filesystem::path reorder_artifact_dir;
  bool preserve_id = false;
  std::filesystem::path encoder_artifact_dir;
  std::reference_wrapper<compression_storage_plan> storage_plan;
  std::filesystem::path side_stream_artifact_dir;
  StageMembers stage_archive_members;
  StageFromDir stage_archive_members_from_dir;
  std::filesystem::path grouped_order_output;
  std::vector<uint32_t> *memory_grouped_order = nullptr;
  EnsureWorkspace ensure_disk_workspace;
  DiskCheck check_disk_space;

  reorder_encoder_artifact reorder_artifact;
  post_encode_side_stream_artifact post_encode_side_streams;
  reordered_stream_artifact reordered_streams_artifact;
  std::filesystem::path quality_id_artifact_root;
  bool reordered_streams_loaded = false;
  bool reordered_streams_on_disk = false;
  bool reorder_artifact_on_disk = false;
  bool reorder_on_disk = false;
  bool encoder_on_disk = false;
  bool quality_id_on_disk = false;
  bool stream_compression_on_disk = false;
  bool needs_post_encode_side_streams = false;
};

template <typename State> void recheck_short_read_reordering(State &state) {
  auto &storage_plan = state.storage_plan.get();
  if (recheck_stage_if_needed(
          storage_plan, compression_stage::reordering,
          [&] {
            return measure_reorder_inputs(
                state.preprocess_output.get().reorder_inputs);
          },
          state.check_disk_space)) {
    state.ensure_disk_workspace();
  }
  state.cp.get().encoding.available_memory_bytes =
      storage_plan.available_memory_bytes;
  state.reorder_on_disk =
      storage_plan.stages.reordering == compression_storage_path::disk_path;
}

template <typename State> void prepare_short_read_encode(State &state) {
  auto &cp = state.cp.get();
  auto &preprocess_output = state.preprocess_output.get();
  const auto &stage_storage = state.storage_plan.get().stages;
  state.encoder_on_disk =
      stage_storage.encoding == compression_storage_path::disk_path;
  state.quality_id_on_disk =
      stage_storage.quality_id == compression_storage_path::disk_path;
  state.stream_compression_on_disk =
      stage_storage.stream_compression == compression_storage_path::disk_path;
  state.needs_post_encode_side_streams =
      !state.preserve_order && (state.preserve_quality || state.preserve_id);
  state.quality_id_artifact_root = state.side_stream_artifact_dir;

  if (!state.needs_post_encode_side_streams) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return "Skipping post-encode quality/id reordering stage "
             "(preserve_order=true or streams stripped). ";
    });
  } else {
    state.post_encode_side_streams =
        std::move(preprocess_output.post_encode_side_streams);
    if (!preprocess_output.side_stream_artifact_root.empty()) {
      state.quality_id_artifact_root =
          preprocess_output.side_stream_artifact_root;
    } else if (state.quality_id_on_disk) {
      spill_post_encode_side_stream_artifact(
          state.post_encode_side_streams,
          state.side_stream_artifact_dir.string());
      release_post_encode_side_stream_artifact(state.post_encode_side_streams);
    }
  }

  if (state.reorder_on_disk) {
    cp.encoding.reorder_spill_dir = state.reorder_artifact_dir.string();
  }
  if (preprocess_output.disk_artifact_root.empty() || state.reorder_on_disk) {
    return;
  }

  for (std::size_t stream_index = 0; stream_index < 2; ++stream_index) {
    if (stream_index == 1 && !cp.encoding.paired_end) {
      continue;
    }
    preprocess_output.reorder_inputs.clean_read_streams.at(stream_index) =
        read_binary_file(
            preprocess_output.reorder_inputs.clean_read_files.at(stream_index));
  }
  preprocess_output.reorder_inputs.n_read_bytes =
      read_binary_file(preprocess_output.reorder_inputs.n_read_file);
  preprocess_output.reorder_inputs.n_read_order_bytes =
      read_binary_file(preprocess_output.reorder_inputs.n_read_order_file);
}

template <typename State> void run_short_read_reordering(State &state) {
  const auto &cp = state.cp.get();
  auto &preprocess_output = state.preprocess_output.get();
  run_timed_step("Reordering ...", "Reordering", [&] {
    state.progress.get().set_stage(
        "Reordering",
        {.start_pct = kStagePreprocessEnd, .end_pct = kStageReorderEnd});
    state.reorder_artifact =
        call_reorder(std::move(preprocess_output.reorder_inputs), cp);
    if (!state.reorder_on_disk) {
      return;
    }
    // Chunked reorder may already have spilled singleton reads; resetting the
    // artifact directory here would otherwise delete those files.
    if (state.reorder_artifact.singleton_read_file.empty()) {
      spill_reorder_encoder_artifact(state.reorder_artifact,
                                     state.reorder_artifact_dir.string());
    }
    release_reorder_encoder_artifact(state.reorder_artifact);
    state.reorder_artifact_on_disk = true;
  });
}

template <typename State> void ensure_reordered_streams_loaded(State &state) {
  if (state.reordered_streams_loaded || !state.reordered_streams_on_disk) {
    return;
  }
  state.reordered_streams_artifact =
      load_reordered_stream_artifact(state.encoder_artifact_dir.string());
  state.reordered_streams_loaded = true;
}

template <typename State> void release_reordered_streams(State &state) {
  if (!state.reordered_streams_loaded) {
    return;
  }
  release_reordered_stream_artifact(state.reordered_streams_artifact);
  state.reordered_streams_loaded = false;
}

template <typename State> void run_short_read_encoding(State &state) {
  auto &cp = state.cp.get();
  auto &storage_plan = state.storage_plan.get();
  const auto &stage_storage = storage_plan.stages;
  if (recheck_stage_if_needed(
          storage_plan, compression_stage::encoding,
          [&] {
            return measure_reorder_encoder_inputs(state.reorder_artifact);
          },
          state.check_disk_space)) {
    state.ensure_disk_workspace();
  }
  state.encoder_on_disk =
      stage_storage.encoding == compression_storage_path::disk_path;
  cp.encoding.available_memory_bytes = storage_plan.available_memory_bytes;
  if (state.encoder_on_disk) {
    configure_disk_backed_mphf(cp, state.standard_work_dir,
                               storage_plan.available_memory_bytes);
  }
  if (state.encoder_on_disk && !state.reorder_artifact_on_disk) {
    spill_reorder_encoder_artifact(state.reorder_artifact,
                                   state.reorder_artifact_dir.string());
    release_reorder_encoder_artifact(state.reorder_artifact);
    state.reorder_artifact_on_disk = true;
  }

  run_timed_step("Encoding ...", "Encoding", [&] {
    state.progress.get().set_stage("Encoding",
                                   {
                                       .start_pct = kStageReorderEnd,
                                       .end_pct = kStageEncodeEnd,
                                   });
    if (!state.encoder_on_disk) {
      if (state.reorder_artifact_on_disk) {
        reorder_encoder_artifact encoder_input =
            load_reorder_encoder_artifact(state.reorder_artifact_dir.string());
        state.reordered_streams_artifact = call_encoder(encoder_input, cp);
        release_reorder_encoder_artifact(encoder_input);
      } else {
        state.reordered_streams_artifact =
            call_encoder(state.reorder_artifact, cp);
      }
      state.reordered_streams_loaded = true;
      return;
    }

    // Keep large streams and per-thread encoder metadata disk-backed instead
    // of holding their intermediate buffers in memory.
    cp.encoding.encoder_metadata_spill_dir =
        state.encoder_artifact_dir.string();
    reorder_encoder_artifact encoder_input = load_reorder_encoder_artifact(
        state.reorder_artifact_dir.string(), /*stream_from_disk=*/true);
    state.reordered_streams_artifact = call_encoder(encoder_input, cp);
    release_reorder_encoder_artifact(encoder_input);
    std::error_code cleanup_ec;
    std::filesystem::remove_all(state.reorder_artifact_dir, cleanup_ec);
    release_reordered_stream_artifact(state.reordered_streams_artifact);
    state.reordered_streams_loaded = false;
    state.reordered_streams_on_disk = true;
  });
  release_reorder_encoder_artifact(state.reorder_artifact);

  const bool downstream_requires_disk_artifact =
      state.quality_id_on_disk || state.stream_compression_on_disk;
  if (!state.encoder_on_disk && downstream_requires_disk_artifact) {
    spill_reordered_stream_artifact(state.reordered_streams_artifact,
                                    state.encoder_artifact_dir.string());
    release_reordered_stream_artifact(state.reordered_streams_artifact);
    state.reordered_streams_loaded = false;
    state.reordered_streams_on_disk = true;
  }
  if (state.memory_grouped_order != nullptr) {
    ensure_reordered_streams_loaded(state);
    *state.memory_grouped_order = make_grouped_shared_order(
        state.reordered_streams_artifact.read_order_entries,
        cp.read_info.num_reads);
  } else if (!state.grouped_order_output.empty()) {
    write_grouped_shared_order(
        state.reordered_streams_artifact.read_order_entries,
        state.reordered_streams_on_disk
            ? std::filesystem::path(resolve_archive_entry_disk_path(
                  state.encoder_artifact_dir.string(),
                  "read_order_entries.bin"))
            : std::filesystem::path(),
        cp.read_info.num_reads, state.grouped_order_output);
  }
}

template <typename State> void run_short_read_quality_id(State &state) {
  auto &cp = state.cp.get();
  auto &storage_plan = state.storage_plan.get();
  const auto &stage_storage = storage_plan.stages;
  auto &archive_members = state.archive_members.get();
  if (state.needs_post_encode_side_streams &&
      recheck_stage_if_needed(
          storage_plan, compression_stage::quality_id,
          [&] {
            const uint64_t bytes = measure_post_encode_side_streams(
                state.post_encode_side_streams, state.quality_id_artifact_root);
            const uint64_t order_bytes =
                state.reordered_streams_on_disk
                    ? file_size_or_throw(
                          resolve_archive_entry_disk_path(
                              state.encoder_artifact_dir.string(),
                              "read_order_entries.bin"),
                          "quality/id input")
                    : saturated_byte_product(state.reordered_streams_artifact
                                                 .read_order_entries.size(),
                                             sizeof(uint32_t));
            return saturated_byte_sum(bytes, order_bytes);
          },
          state.check_disk_space)) {
    state.ensure_disk_workspace();
    state.quality_id_on_disk = true;
    std::error_code root_ec;
    const bool side_streams_exist =
        std::filesystem::exists(state.quality_id_artifact_root, root_ec);
    if (root_ec) {
      throw std::runtime_error("Failed to inspect quality/id input '" +
                               state.quality_id_artifact_root.string() +
                               "': " + root_ec.message());
    }
    if (!side_streams_exist) {
      spill_post_encode_side_stream_artifact(
          state.post_encode_side_streams,
          state.side_stream_artifact_dir.string());
      release_post_encode_side_stream_artifact(state.post_encode_side_streams);
      state.quality_id_artifact_root = state.side_stream_artifact_dir;
    }
    if (!state.reordered_streams_on_disk) {
      spill_reordered_stream_artifact(state.reordered_streams_artifact,
                                      state.encoder_artifact_dir.string());
      release_reordered_stream_artifact(state.reordered_streams_artifact);
      state.reordered_streams_loaded = false;
      state.reordered_streams_on_disk = true;
    }
  }

  if (state.needs_post_encode_side_streams) {
    run_timed_step(
        "Reordering and compressing quality and/or ids ...",
        "Reordering and compressing quality and/or ids", [&] {
          if (stage_storage.preprocessing ==
                  compression_storage_path::disk_path &&
              !state.quality_id_on_disk) {
            state.post_encode_side_streams =
                load_post_encode_side_stream_artifact(
                    state.quality_id_artifact_root.string());
          }
          ensure_reordered_streams_loaded(state);
          auto quality_id_members =
              state.quality_id_on_disk
                  ? reorder_compress_quality_id(
                        state.quality_id_artifact_root,
                        resolve_archive_entry_disk_path(
                            state.encoder_artifact_dir.string(),
                            "read_order_entries.bin"),
                        cp, state.quality_id_artifact_root.string(),
                        storage_plan.available_memory_bytes)
                  : reorder_compress_quality_id(
                        state.post_encode_side_streams,
                        state.reordered_streams_artifact.read_order_entries,
                        cp);
          if (state.quality_id_on_disk) {
            state.stage_archive_members(quality_id_members);
          } else {
            merge_archive_members(archive_members,
                                  std::move(quality_id_members));
          }
        });
    if (stage_storage.preprocessing == compression_storage_path::disk_path ||
        state.quality_id_on_disk) {
      std::error_code cleanup_ec;
      std::filesystem::remove_all(state.quality_id_artifact_root, cleanup_ec);
    }
  }

  if (!state.preserve_order && state.io_config.get().paired_end) {
    run_timed_step(
        "Encoding pairing information ...", "Encoding pairing information",
        [&] {
          ensure_reordered_streams_loaded(state);
          pe_encode(state.reordered_streams_artifact.read_order_entries, cp);
          if (state.reordered_streams_on_disk) {
            write_archive_member_file(
                state.encoder_artifact_dir.string(), "read_order_entries.bin",
                vector_to_bytes(
                    state.reordered_streams_artifact.read_order_entries));
          }
        });
  }
}

template <typename State> void run_short_read_stream_compression(State &state) {
  auto &storage_plan = state.storage_plan.get();
  if (recheck_stage_if_needed(
          storage_plan, compression_stage::stream_compression,
          [&] {
            return measure_reordered_streams(state.reordered_streams_artifact,
                                             state.reordered_streams_on_disk,
                                             state.encoder_artifact_dir);
          },
          state.check_disk_space)) {
    state.ensure_disk_workspace();
  }
  state.stream_compression_on_disk = storage_plan.stages.stream_compression ==
                                     compression_storage_path::disk_path;

  run_timed_step(
      "Reordering and compressing streams ...",
      "Reordering and compressing streams", [&] {
        state.progress.get().set_stage(
            "Compressing streams",
            {.start_pct = kStageEncodeEnd, .end_pct = kStageStreamsEnd});
        if (state.stream_compression_on_disk) {
          if (!state.reordered_streams_on_disk) {
            spill_reordered_stream_artifact(
                state.reordered_streams_artifact,
                state.encoder_artifact_dir.string());
            state.reordered_streams_on_disk = true;
          }
          const auto stream_members = reorder_compress_streams(
              state.cp.get(), state.encoder_artifact_dir.string(),
              resolve_archive_entry_disk_path(
                  state.encoder_artifact_dir.string(),
                  "read_order_entries.bin"),
              storage_plan.available_memory_bytes);
          state.stage_archive_members_from_dir(state.encoder_artifact_dir /
                                               "archive_members");
          state.stage_archive_members(stream_members);
          return;
        }
        ensure_reordered_streams_loaded(state);
        auto &archive_members = state.archive_members.get();
        auto stream_members = reorder_compress_streams(
            state.cp.get(), state.reordered_streams_artifact,
            &state.reordered_streams_artifact.read_order_entries);
        merge_archive_members(
            archive_members,
            std::move(state.reordered_streams_artifact.archive_members));
        merge_archive_members(archive_members, std::move(stream_members));
      });

  release_reordered_streams(state);
  if (state.reordered_streams_on_disk) {
    std::error_code cleanup_ec;
    std::filesystem::remove_all(state.encoder_artifact_dir, cleanup_ec);
  }
}

template <typename StageMembers, typename StageFromDir,
          typename EnsureWorkspace, typename DiskCheck>
void encode_short_read_members(
    compression_params &cp, preprocess_artifact &preprocess_output,
    std::unordered_map<std::string, std::string> &archive_members,
    const compression_io_config &io_config, ProgressBar &progress,
    const bool preserve_order, const std::filesystem::path &standard_work_dir,
    const bool preserve_quality,
    const std::filesystem::path &reorder_artifact_dir, const bool preserve_id,
    const std::filesystem::path &encoder_artifact_dir,
    compression_storage_plan &storage_plan,
    const std::filesystem::path &side_stream_artifact_dir,
    const StageMembers &stage_archive_members,
    const StageFromDir &stage_archive_members_from_dir,
    const std::filesystem::path &grouped_order_output,
    std::vector<uint32_t> *memory_grouped_order,
    const EnsureWorkspace &ensure_disk_workspace,
    const DiskCheck &check_disk_space) {
  short_read_encode_state<StageMembers, StageFromDir, EnsureWorkspace,
                          DiskCheck>
      state(cp, preprocess_output, archive_members, io_config, progress,
            storage_plan, stage_archive_members, stage_archive_members_from_dir,
            ensure_disk_workspace, check_disk_space);
  state.preserve_order = preserve_order;
  state.standard_work_dir = standard_work_dir;
  state.preserve_quality = preserve_quality;
  state.reorder_artifact_dir = reorder_artifact_dir;
  state.preserve_id = preserve_id;
  state.encoder_artifact_dir = encoder_artifact_dir;
  state.side_stream_artifact_dir = side_stream_artifact_dir;
  state.grouped_order_output = grouped_order_output;
  state.memory_grouped_order = memory_grouped_order;
  recheck_short_read_reordering(state);
  prepare_short_read_encode(state);
  run_short_read_reordering(state);
  run_short_read_encoding(state);
  run_short_read_quality_id(state);
  run_short_read_stream_compression(state);
}

void run_standard_preprocess_attempts(
    compression_params &cp, bool &long_flag,
    preprocess_artifact &preprocess_output,
    prepared_compression_inputs &prepared_inputs,
    input_detection_summary &preprocess_seed_summary,
    const compression_params &preprocess_seed_cp,
    const compression_io_config &io_config, ProgressBar &progress,
    const bool fasta_input, const bool validate_sample_during_preprocess,
    const bool pairing_only_flag, const int num_thr,
    const string_list &staged_inputs,
    const std::vector<std::string> *memory_inputs,
    const std::filesystem::path &disk_artifact_dir) {
  for (int preprocess_attempt = 0;; ++preprocess_attempt) {
    compression_params attempt_cp = preprocess_seed_cp;
    attempt_cp.encoding.long_flag =
        preprocess_seed_summary.requires_long_mode();

    try {
      run_timed_step("Preprocessing ...", "Preprocessing", [&] {
        progress.set_stage("Preprocessing",
                           {.start_pct = 0.0F, .end_pct = kStagePreprocessEnd});
        preprocess_output = preprocess(
            prepared_inputs.input_path_1, prepared_inputs.input_path_2,
            attempt_cp, fasta_input, &progress,
            validate_sample_during_preprocess ? &preprocess_seed_summary
                                              : nullptr,
            memory_inputs, disk_artifact_dir);
      });
      cp = std::move(attempt_cp);
      long_flag = cp.encoding.long_flag;
      break;
    } catch (const preprocess_retry_exception &retry) {
      if (preprocess_attempt >= 1) {
        throw;
      }

      preprocess_seed_summary = retry.updated_summary();
      if (preprocess_seed_summary.requires_long_mode()) {
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return "Preprocessing found long-read properties outside the startup "
                 "sample; running full input pre-scan before retry.";
        });
      } else {
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return "Preprocessing found startup metadata outside the "
                 "startup sample; "
                 "retrying with updated properties.";
        });
      }

      cleanup_prepared_compression_inputs(prepared_inputs, pairing_only_flag);
      prepared_inputs = prepare_compression_inputs(io_config, num_thr);
      if (!staged_inputs.empty()) {
        prepared_inputs.input_path_1 = staged_inputs.at(0);
        if (io_config.paired_end) {
          prepared_inputs.input_path_2 = staged_inputs.at(1);
        }
      }

      if (preprocess_seed_summary.requires_long_mode()) {
        preprocess_seed_summary = detect_input_properties(
            prepared_inputs.input_path_1, prepared_inputs.input_path_2,
            io_config.paired_end, fasta_input);
      }
    }
  }
}

void log_effective_encoding_options(const compression_params &cp) {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Effective encoding options: paired_end=" +
            std::string(cp.encoding.paired_end ? "true" : "false") +
            ", preserve_order=" +
            std::string(cp.encoding.preserve_order ? "true" : "false") +
            ", preserve_id=" +
            std::string(cp.encoding.preserve_id ? "true" : "false") +
            ", preserve_quality=" +
            std::string(cp.encoding.preserve_quality ? "true" : "false") +
            ", fasta_mode=" +
            std::string(cp.encoding.fasta_mode ? "true" : "false"));
  });
}

auto detect_compression_input_format(
    const prepared_compression_inputs &prepared_inputs,
    const compression_io_config &io_config, const bool pairing_only_flag)
    -> input_record_format {
  const input_record_format input_format_1 =
      detect_input_format(prepared_inputs.input_path_1);
  if (!io_config.paired_end) {
    return input_format_1;
  }

  const input_record_format input_format_2 =
      detect_input_format(prepared_inputs.input_path_2);
  if (input_format_1 != input_format_2) {
    cleanup_prepared_compression_inputs(prepared_inputs, pairing_only_flag);
    throw std::runtime_error(
        "Paired-end inputs must both be FASTQ or both be FASTA.");
  }
  return input_format_2;
}

struct standard_setup_inputs {
  compression_io_config io_config;
  int num_thr = 1;
  bool pairing_only_flag = false;
  bool no_quality_flag = false;
  bool no_ids_flag = false;
  string_list quality_options;
  int compression_level = 1;
  std::string note;
  uint64_t available_memory_bytes = 0;
};

struct standard_compression_setup {
  prepared_compression_inputs prepared_inputs;
  compression_params cp{};
  bool long_flag = false;
  bool fasta_input = false;
  bool preserve_order = false;
  bool preserve_quality = false;
  bool preserve_id = false;
  input_detection_summary detected_input{};
  input_detection_summary startup_sample{};
};

auto configure_standard_compression(const standard_setup_inputs &inputs)
    -> standard_compression_setup {
  const compression_io_config &io_config = inputs.io_config;
  const int num_thr = inputs.num_thr;
  const bool pairing_only_flag = inputs.pairing_only_flag;
  const bool no_quality_flag = inputs.no_quality_flag;
  const bool no_ids_flag = inputs.no_ids_flag;
  const string_list &quality_options = inputs.quality_options;
  const int compression_level = inputs.compression_level;
  const std::string &note = inputs.note;
  const uint64_t available_memory_bytes = inputs.available_memory_bytes;
  prepared_compression_inputs prepared_inputs =
      prepare_compression_inputs(io_config, num_thr);
  const input_record_format input_format = detect_compression_input_format(
      prepared_inputs, io_config, pairing_only_flag);
  const bool fasta_input = input_format == input_record_format::fasta;
  const bool preserve_order = !pairing_only_flag;
  const bool preserve_id = !no_ids_flag;
  const bool preserve_quality = !no_quality_flag && !fasta_input;

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return "Analyzing startup fragments for input properties...";
  });
  const input_detection_summary startup_sample = sample_startup_input(
      prepared_inputs.input_path_1,
      io_config.paired_end ? prepared_inputs.input_path_2 : "",
      io_config.paired_end, fasta_input);

  input_detection_summary detected_input = startup_sample;
  if (detected_input.requires_long_mode()) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "Startup sample indicates long-read mode; running full "
             "input pre-scan.";
    });
    detected_input = detect_input_properties(prepared_inputs.input_path_1,
                                             prepared_inputs.input_path_2,
                                             io_config.paired_end, fasta_input);
  }

  const bool use_crlf = detected_input.use_crlf();
  const bool long_flag = detected_input.requires_long_mode();
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Detected maximum read length=" +
            std::to_string(detected_input.max_read_length) + ", use_crlf=" +
            std::string(use_crlf ? "true" : "false") + ", non_acgtn_symbols=" +
            std::string(detected_input.contains_non_acgtn_symbols ? "true"
                                                                  : "false") +
            ", long_mode=" + std::string(long_flag ? "true" : "false"));
  });

  if (detected_input.contains_non_acgtn_symbols) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "Detected non-ACGTN symbols in read sequences; "
             "switching to long-read mode to preserve sequence "
             "alphabet losslessly.";
    });
  }

  if (long_flag) {
    spring::Logger::log_info_lazy(
        [&]() -> decltype(auto) { return "Auto-detected long-read mode."; });
  } else {
    spring::Logger::log_info_lazy(
        [&]() -> decltype(auto) { return "Auto-detected short-read mode."; });
  }

  compression_params cp{};
  cp.encoding.paired_end = io_config.paired_end;
  cp.encoding.preserve_order = preserve_order;
  cp.encoding.preserve_quality = preserve_quality;
  cp.encoding.preserve_id = preserve_id;
  cp.encoding.long_flag = long_flag;
  cp.encoding.use_crlf = use_crlf;
  for (std::size_t stream = 0; stream < 2; ++stream) {
    const bool used = stream == 0 || io_config.paired_end;
    const line_form_counts &forms = startup_sample.sampled_forms.at(stream);
    // Order-preserving archives restore exceptions to the sampled majority;
    // otherwise any CRLF makes the whole stream CRLF.
    spring::at(cp.encoding.use_crlf_by_stream, stream) =
        used && (preserve_order ? forms.prefers_crlf()
                                : detected_input.use_crlf_by_stream.at(stream));
    spring::at(cp.read_info.quality_header_has_id_by_stream, stream) =
        used && forms.prefers_repeated_plus();
  }
  cp.encoding.num_reads_per_block = NUM_READS_PER_BLOCK;
  cp.encoding.num_reads_per_block_long = NUM_READS_PER_BLOCK_LONG;
  cp.encoding.num_thr = num_thr;
  cp.encoding.compression_level = compression_level;
  cp.encoding.available_memory_bytes = available_memory_bytes;
  cp.read_info.note = note;

  cp.read_info.compressor_version.assign(spring::VERSION.begin(),
                                         spring::VERSION.end());

  cp.encoding.fasta_mode = fasta_input;
  cp.read_info.input_filename_1 =
      std::filesystem::path(io_config.input_path_1).filename().string();
  if (io_config.paired_end) {
    cp.read_info.input_filename_2 =
        std::filesystem::path(io_config.input_path_2).filename().string();
  }

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Archive metadata inputs: name1='" + cp.read_info.input_filename_1 +
            "'" +
            (cp.encoding.paired_end
                 ? (", name2='" + cp.read_info.input_filename_2 + "'")
                 : std::string()));
  });

  extract_gzip_detailed_info(
      io_config.input_path_1, cp.gzip.streams.at(0).was_gzipped,
      cp.gzip.streams.at(0).flg, cp.gzip.streams.at(0).mtime,
      cp.gzip.streams.at(0).xfl, cp.gzip.streams.at(0).os,
      cp.gzip.streams.at(0).name, cp.gzip.streams.at(0).is_bgzf,
      cp.gzip.streams.at(0).bgzf_block_size,
      cp.gzip.streams.at(0).uncompressed_size,
      cp.gzip.streams.at(0).compressed_size,
      cp.gzip.streams.at(0).member_count);
  if (io_config.paired_end) {
    extract_gzip_detailed_info(
        io_config.input_path_2, cp.gzip.streams.at(1).was_gzipped,
        cp.gzip.streams.at(1).flg, cp.gzip.streams.at(1).mtime,
        cp.gzip.streams.at(1).xfl, cp.gzip.streams.at(1).os,
        cp.gzip.streams.at(1).name, cp.gzip.streams.at(1).is_bgzf,
        cp.gzip.streams.at(1).bgzf_block_size,
        cp.gzip.streams.at(1).uncompressed_size,
        cp.gzip.streams.at(1).compressed_size,
        cp.gzip.streams.at(1).member_count);
  }

  if (preserve_quality) {
    configure_quality_options(cp, quality_options);
  }

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return (std::string("Detected input format: ") +
            input_format_name(input_format));
  });
  if (fasta_input) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "FASTA input detected; quality values will not be stored.";
    });
  }

  if (prepared_inputs.input_1_was_gzipped ||
      prepared_inputs.input_2_was_gzipped) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "Detected gzipped input; streaming decompression directly "
             "into compression without staging full plain FASTQ files.";
    });
  }

  log_effective_encoding_options(cp);

  return standard_compression_setup{
      .prepared_inputs = std::move(prepared_inputs),
      .cp = std::move(cp),
      .long_flag = long_flag,
      .fasta_input = fasta_input,
      .preserve_order = preserve_order,
      .preserve_quality = preserve_quality,
      .preserve_id = preserve_id,
      .detected_input = detected_input,
      .startup_sample = startup_sample,
  };
}

void remove_standard_work_dir(
    const bool use_disk_workspace,
    const std::filesystem::path &standard_work_dir) noexcept {
  if (!use_disk_workspace) {
    return;
  }

  try {
    std::error_code cleanup_ec;
    if (std::filesystem::exists(standard_work_dir) &&
        spring::test_hooks::failure_requested("compression-workdir-cleanup")) {
      cleanup_ec = std::make_error_code(std::errc::permission_denied);
    } else {
      std::filesystem::remove_all(standard_work_dir, cleanup_ec);
    }
    if (cleanup_ec) {
      Logger::log_warning("Failed to remove work directory '" +
                          standard_work_dir.string() +
                          "': " + cleanup_ec.message());
      cleanup_ec.clear();
      std::filesystem::remove_all(standard_work_dir, cleanup_ec);
      if (cleanup_ec) {
        Logger::log_warning("Retry failed to remove work directory '" +
                            standard_work_dir.string() +
                            "': " + cleanup_ec.message());
      }
    }
  } catch (const std::exception &cleanup_error) {
    static_cast<void>(cleanup_error);
    static_cast<void>(std::fputs(
        "Warning: failed to remove work directory after an exception.\n",
        stderr));
  }
}

void stage_named_archive_member(
    std::unordered_map<std::string, std::string> &staged_paths,
    const std::string &archive_path,
    const std::filesystem::path &standard_work_dir,
    const std::string &contents) {
  write_archive_member_file(standard_work_dir.string(), archive_path, contents);
  staged_paths.insert_or_assign(
      archive_path, resolve_archive_entry_disk_path(standard_work_dir.string(),
                                                    archive_path));
}

void stage_named_archive_members(
    std::unordered_map<std::string, std::string> &staged_paths,
    const std::filesystem::path &standard_work_dir,
    const std::unordered_map<std::string, std::string> &archive_members) {
  for (const auto &[archive_path, contents] : archive_members) {
    stage_named_archive_member(staged_paths, archive_path, standard_work_dir,
                               contents);
  }
}

void stage_archive_members_from_directory(
    const std::filesystem::path &standard_work_dir,
    std::unordered_map<std::string, std::string> &staged_paths,
    const std::filesystem::path &archive_root_dir) {
  if (!std::filesystem::exists(archive_root_dir)) {
    return;
  }

  std::vector<std::filesystem::path> member_paths;
  for (const std::filesystem::directory_entry &entry :
       std::filesystem::recursive_directory_iterator(archive_root_dir)) {
    if (entry.is_regular_file()) {
      member_paths.push_back(entry.path());
    }
  }
  std::ranges::sort(member_paths);
  for (const std::filesystem::path &member_path : member_paths) {
    const std::string archive_path =
        std::filesystem::relative(member_path, archive_root_dir)
            .generic_string();
    const std::filesystem::path staged_path =
        resolve_archive_entry_disk_path(standard_work_dir, archive_path);
    std::error_code create_ec;
    std::filesystem::create_directories(staged_path.parent_path(), create_ec);
    if (create_ec) {
      throw std::runtime_error(
          "Failed to create archive member directory for '" +
          staged_path.string() + "': " + create_ec.message());
    }

    std::error_code size_ec;
    const uintmax_t member_size =
        std::filesystem::file_size(member_path, size_ec);
    if (size_ec) {
      throw std::runtime_error("Failed to inspect archive member '" +
                               member_path.string() +
                               "': " + size_ec.message());
    }
    if (member_size > 0 &&
        spring::test_hooks::failure_requested("compression-stage-write")) {
      throw std::runtime_error("Injected compression workspace write failure.");
    }

    std::error_code rename_ec;
    std::filesystem::rename(member_path, staged_path, rename_ec);
    if (rename_ec) {
      throw std::runtime_error(
          "Failed to stage archive member '" + member_path.string() + "' as '" +
          staged_path.string() + "': " + rename_ec.message());
    }
    staged_paths.insert_or_assign(archive_path, staged_path.string());
  }
}

auto load_staged_archive_members(
    const std::unordered_map<std::string, std::string> &staged_paths)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> archive_members;
  for (const auto &[archive_path, disk_path] : staged_paths) {
    archive_members.insert_or_assign(archive_path, read_binary_file(disk_path));
  }
  return archive_members;
}

struct standard_disk_workspace_state {
  bool initialized = false;
  bool use_disk_workspace = false;
};

void ensure_standard_disk_workspace(
    standard_disk_workspace_state &workspace_state,
    const compression_storage_plan &storage_plan,
    const std::filesystem::path &standard_work_dir) {
  if (workspace_state.initialized ||
      !storage_plan.stages.requires_disk_workspace()) {
    return;
  }
  workspace_state.use_disk_workspace = true;
  remove_standard_work_dir(workspace_state.use_disk_workspace,
                           standard_work_dir);
  create_directories_or_throw(standard_work_dir, "disk-backed work directory");
  workspace_state.initialized = true;
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Using disk-backed work directory: " + standard_work_dir.string());
  });
}

void assign_long_read_grouped_order(
    const bool long_flag, std::vector<uint32_t> *memory_grouped_order,
    const std::filesystem::path &grouped_order_output,
    const uint64_t read_count) {
  if (!long_flag) {
    return;
  }
  if (memory_grouped_order != nullptr || !grouped_order_output.empty()) {
    if (read_count > std::numeric_limits<uint32_t>::max()) {
      throw std::runtime_error(
          "Grouped primary read count exceeds the supported 32-bit limit.");
    }
    const auto grouped_read_count = static_cast<uint32_t>(read_count);
    if (memory_grouped_order != nullptr) {
      *memory_grouped_order = make_identity_grouped_order(grouped_read_count);
    } else if (!grouped_order_output.empty()) {
      write_identity_grouped_order(grouped_read_count, grouped_order_output);
    }
  }
}

// Drops requested quality options that match what the source already stores.
auto options_changing_quality(const string_list &requested_options,
                              const CompressionSourceMetadata *source_metadata)
    -> string_list {
  if (source_metadata == nullptr || requested_options.empty()) {
    return requested_options;
  }
  compression_params requested{};
  configure_quality_options(requested, requested_options);
  if (requested.quality == source_metadata->quality) {
    return {};
  }
  return requested_options;
}

void apply_source_metadata(compression_params &cp,
                           const CompressionSourceMetadata *source_metadata,
                           const bool quality_modified) {
  if (source_metadata == nullptr) {
    return;
  }
  if (source_metadata->preserve_id != cp.encoding.preserve_id ||
      source_metadata->preserve_quality != cp.encoding.preserve_quality ||
      (source_metadata->quality.ill_bin_flag &&
       source_metadata->quality.bin_thr_flag) ||
      (!cp.encoding.preserve_quality &&
       (source_metadata->quality.ill_bin_flag ||
        source_metadata->quality.bin_thr_flag))) {
    throw std::runtime_error(
        "Source quality metadata requires unmodified input.");
  }
  if (!quality_modified && cp.encoding.preserve_quality) {
    cp.quality = source_metadata->quality;
  }
  if (source_metadata->minimum_archive_format == ARCHIVE_FORMAT_VERSION_V3) {
    cp.encoding.has_text_format = true;
  }
  cp.gzip = source_metadata->gzip;
  cp.read_info.input_filename_1 = source_metadata->input_filename_1;
  cp.read_info.input_filename_2 = source_metadata->input_filename_2;
  cp.read_info.note = source_metadata->note;
  cp.read_info.sra_accessions.insert(source_metadata->sra_accessions.begin(),
                                     source_metadata->sra_accessions.end());
}

void apply_staged_compression_inputs(
    prepared_compression_inputs &prepared_inputs,
    const string_list &staged_inputs, const bool paired_end) {
  if (staged_inputs.empty()) {
    return;
  }
  if (staged_inputs.size() != (paired_end ? 2U : 1U)) {
    throw std::runtime_error("Invalid staged grouped input count.");
  }
  prepared_inputs.input_path_1 = staged_inputs.at(0);
  if (paired_end) {
    prepared_inputs.input_path_2 = staged_inputs.at(1);
  }
}

void compress_standard(
    const string_list &input_paths, const string_list &output_paths,
    const int num_thr, const bool pairing_only_flag, const bool no_quality_flag,
    const bool no_ids_flag, const string_list &requested_quality_options,
    const int compression_level, const std::string &note,
    const log_level /*verbosity_level*/, const bool audit_flag,
    compression_storage_plan &storage_plan,
    std::string *archive_bytes_output = nullptr, std::string_view temp_dir = {},
    const std::filesystem::path &grouped_order_output = {},
    const string_list &staged_inputs = {},
    const std::vector<std::string> *memory_inputs = nullptr,
    std::vector<uint32_t> *memory_grouped_order = nullptr,
    compression_params *output_params = nullptr,
    const CompressionSourceMetadata *source_metadata = nullptr) {
  const string_list quality_options =
      options_changing_quality(requested_quality_options, source_metadata);
  const auto compression_start = clock_type::now();
  const auto &stage_storage = storage_plan.stages;
  const uint64_t available_memory_bytes = storage_plan.available_memory_bytes;

  const compression_io_config io_config =
      resolve_compression_io(input_paths, output_paths);
  validate_compression_target(input_paths, io_config.archive_path);
  standard_disk_workspace_state workspace_state;
  const std::filesystem::path standard_work_dir =
      resolve_compression_workspace_dir(io_config.archive_path,
                                        std::string(temp_dir), ".work-tmp");
  const std::filesystem::path reorder_artifact_dir =
      standard_work_dir / "intermediate" / "reorder";
  const std::filesystem::path preprocess_artifact_dir =
      standard_work_dir / "intermediate" / "preprocess";
  const std::filesystem::path encoder_artifact_dir =
      standard_work_dir / "intermediate" / "encoder";
  const std::filesystem::path side_stream_artifact_dir =
      standard_work_dir / "intermediate" / "side-streams";
  std::unordered_map<std::string, std::string> staged_archive_member_paths;
  const auto cleanup_standard_work_dir = [&]() noexcept -> void {
    remove_standard_work_dir(workspace_state.use_disk_workspace,
                             standard_work_dir);
  };
  const auto ensure_disk_workspace = [&] {
    ensure_standard_disk_workspace(workspace_state, storage_plan,
                                   standard_work_dir);
  };
  const auto check_disk_space = [&](const compression_stage *candidate_stage) {
    evaluate_compression_disk_space(storage_plan, io_config.archive_path,
                                    std::string(temp_dir), candidate_stage);
  };
  const auto stage_archive_member = [&](const std::string &archive_path,
                                        const std::string &contents) -> void {
    stage_named_archive_member(staged_archive_member_paths, archive_path,
                               standard_work_dir, contents);
  };
  const auto stage_archive_members =
      [&](const std::unordered_map<std::string, std::string> &archive_members)
      -> void {
    stage_named_archive_members(staged_archive_member_paths, standard_work_dir,
                                archive_members);
  };
  const auto stage_archive_members_from_dir =
      [&](const std::filesystem::path &archive_root_dir) -> void {
    stage_archive_members_from_directory(
        standard_work_dir, staged_archive_member_paths, archive_root_dir);
  };
  try {
    ensure_disk_workspace();
    standard_compression_setup setup = configure_standard_compression({
        .io_config = io_config,
        .num_thr = num_thr,
        .pairing_only_flag = pairing_only_flag,
        .no_quality_flag = no_quality_flag,
        .no_ids_flag = no_ids_flag,
        .quality_options = quality_options,
        .compression_level = compression_level,
        .note = note,
        .available_memory_bytes = available_memory_bytes,
    });
    prepared_compression_inputs prepared_inputs =
        std::move(setup.prepared_inputs);
    apply_staged_compression_inputs(prepared_inputs, staged_inputs,
                                    io_config.paired_end);
    compression_params cp = std::move(setup.cp);
    if (source_metadata != nullptr) {
      cp.encoding.collect_sra_accessions =
          source_metadata->collect_sra_accessions;
    }
    // Order-stripped grouped lanes arrive already rewritten in shared order.
    cp.encoding.record_text_format = setup.preserve_order &&
                                     staged_inputs.empty() &&
                                     memory_inputs == nullptr;
    // Choose the layout encoding before preprocessing starts: blocks can be
    // produced before text-format exceptions or large records are discovered.
    cp.encoding.uses_fasta_layout_v3 =
        setup.fasta_input && setup.preserve_order &&
        (source_metadata == nullptr ||
         source_metadata->minimum_archive_format == 0 ||
         source_metadata->minimum_archive_format >= ARCHIVE_FORMAT_VERSION_V3);
    bool long_flag = setup.long_flag;
    const bool fasta_input = setup.fasta_input;
    const bool preserve_order = setup.preserve_order;
    const bool preserve_quality = setup.preserve_quality;
    const bool preserve_id = setup.preserve_id;
    const input_detection_summary detected_input = setup.detected_input;
    const input_detection_summary startup_sample =
        std::move(setup.startup_sample);
    auto *progress_ptr = ProgressBar::GlobalInstance();
    // Only a stand-in when no global bar exists; otherwise it would draw a
    // second, empty bar and a duplicate 100% line.
    ProgressBar dummy_progress(progress_ptr == nullptr);
    auto &progress = (progress_ptr != nullptr) ? *progress_ptr : dummy_progress;

    const compression_params preprocess_seed_cp = cp;
    input_detection_summary preprocess_seed_summary = detected_input;
    const bool validate_sample_during_preprocess =
        !startup_sample.requires_long_mode();
    preprocess_artifact preprocess_output;

    if (recheck_stage_if_needed(
            storage_plan, compression_stage::preprocessing,
            [&] {
              return measure_preprocess_inputs(prepared_inputs, memory_inputs);
            },
            check_disk_space)) {
      ensure_disk_workspace();
    }

    run_standard_preprocess_attempts(
        cp, long_flag, preprocess_output, prepared_inputs,
        preprocess_seed_summary, preprocess_seed_cp, io_config, progress,
        fasta_input, validate_sample_during_preprocess, pairing_only_flag,
        num_thr, staged_inputs, memory_inputs,
        stage_storage.preprocessing == compression_storage_path::disk_path
            ? preprocess_artifact_dir
            : std::filesystem::path());
    cleanup_prepared_compression_inputs(prepared_inputs, pairing_only_flag);

    std::unordered_map<std::string, std::string> archive_members;
    if (stage_storage.preprocessing == compression_storage_path::disk_path) {
      const auto stage_start = clock_type::now();
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return "Staging preprocess archive members to work directory...";
      });
      if (!preprocess_output.archive_members_disk_dir.empty()) {
        stage_archive_members_from_dir(
            preprocess_output.archive_members_disk_dir);
      }
      stage_archive_members(preprocess_output.archive_members);
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("Staging done. Time: " +
                std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                   clock_type::now() - stage_start)
                                   .count()) +
                " s");
      });
    } else {
      archive_members = std::move(preprocess_output.archive_members);
    }

    if (!long_flag) {
      encode_short_read_members(
          cp, preprocess_output, archive_members, io_config, progress,
          preserve_order, standard_work_dir, preserve_quality,
          reorder_artifact_dir, preserve_id, encoder_artifact_dir, storage_plan,
          side_stream_artifact_dir, stage_archive_members,
          stage_archive_members_from_dir, grouped_order_output,
          memory_grouped_order, ensure_disk_workspace, check_disk_space);
    }
    assign_long_read_grouped_order(long_flag, memory_grouped_order,
                                   grouped_order_output,
                                   cp.read_info.num_reads);

    apply_source_metadata(cp, source_metadata, !quality_options.empty());

    if (!cp.read_info.sra_accessions.empty()) {
      archive_members.insert_or_assign(
          std::string(kSraAccessionsMember),
          serialize_sra_accessions(cp.read_info.sra_accessions));
    }

    if (output_params != nullptr) {
      *output_params = cp;
    }

    const std::string serialized_params = serialize_compression_params(cp);
    const auto build_archive_sources_for_compression =
        [&]() -> std::vector<tar_archive_source> {
      if (recheck_stage_if_needed(
              storage_plan, compression_stage::archive_staging,
              [&] {
                return saturated_byte_sum(
                    measure_archive_staging_inputs({
                        .archive_members = std::cref(archive_members),
                        .staged_paths = std::cref(staged_archive_member_paths),
                    }),
                    serialized_params.size());
              },
              check_disk_space)) {
        ensure_disk_workspace();
      }
      std::vector<tar_archive_source> archive_sources;
      if (stage_storage.archive_staging ==
          compression_storage_path::disk_path) {
        stage_archive_members(archive_members);
        stage_archive_member("cp.bin", serialized_params);
        print_compressed_stream_sizes_from_disk(staged_archive_member_paths);
        archive_sources =
            build_archive_sources_from_disk(staged_archive_member_paths);
      } else {
        if (!staged_archive_member_paths.empty()) {
          auto staged_members =
              load_staged_archive_members(staged_archive_member_paths);
          merge_archive_members(archive_members, std::move(staged_members));
        }
        archive_members.insert_or_assign("cp.bin", serialized_params);
        print_compressed_stream_sizes(archive_members);
        archive_sources = build_archive_sources(archive_members);
      }
      append_integrity_manifest_to_sources(archive_sources);
      return archive_sources;
    };
    std::vector<tar_archive_source> archive_sources =
        build_archive_sources_for_compression();

    run_timed_step("Creating tar archive ...", "Tar archive", [&] {
      progress.set_stage("Creating archive",
                         {.start_pct = kStageStreamsEnd, .end_pct = 1.0F});
      if (archive_bytes_output != nullptr) {
        *archive_bytes_output =
            create_tar_archive_from_sources_bytes(archive_sources);
      } else {
        create_tar_archive_from_sources(io_config.archive_path,
                                        archive_sources);
      }
    });
    if (archive_bytes_output != nullptr) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("Archive created in memory: bytes=" +
                format_uint_with_commas(archive_bytes_output->size()));
      });
    } else {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("Archive created at: " + io_config.archive_path);
      });
    }

    const auto compression_end = clock_type::now();
    if (Logger::is_info_enabled()) {
      std::cout << "Compression done!\n";
      std::cout << "Total time for compression: "
                << std::chrono::duration_cast<std::chrono::seconds>(
                       compression_end - compression_start)
                       .count()
                << " s\n";
    } else {
      progress.finalize();
    }
    if (cp.encoding.collect_sra_accessions) {
      for (const auto &accession : cp.read_info.sra_accessions) {
        std::cout << "Detected SRA accession: " << accession << "\n";
      }
    }

    if (Logger::is_info_enabled()) {
      namespace fs = std::filesystem;
      std::cout << "\n";
      if (archive_bytes_output != nullptr) {
        std::cout << "Total size:    "
                  << format_uint_with_commas(archive_bytes_output->size())
                  << " bytes\n";
      } else {
        fs::path const archive_file_path{io_config.archive_path};
        std::cout << "Total size:    "
                  << format_uint_with_commas(
                         file_size_or_throw(archive_file_path, "archive"))
                  << " bytes\n";
      }
    }

    if (audit_flag && archive_bytes_output == nullptr) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return "Running post-compression audit.";
      });
      perform_audit_standard(io_config.archive_path, num_thr);
    }

    cleanup_standard_work_dir();
  } catch (...) {
    cleanup_standard_work_dir();
    throw;
  }
}

struct grouped_secondary_context {
  std::reference_wrapper<const CompressOptions> options;
  std::reference_wrapper<compression_storage_plan> storage_plan;
  bool memory_route = false;
  std::filesystem::path temp_dir;
  std::reference_wrapper<const std::vector<uint32_t>> memory_order;
};

void compress_grouped_secondary(const grouped_secondary_context &context,
                                const string_list &inputs,
                                const std::filesystem::path &archive_path,
                                std::string_view group_name,
                                std::string &archive_bytes) {
  const auto &options = context.options.get();
  auto &storage_plan = context.storage_plan.get();
  const bool memory_route = context.memory_route;
  string_list staged_inputs;
  std::vector<std::string> memory_inputs;
  if (options.strip_order) {
    for (size_t i = 0; i < inputs.size(); ++i) {
      if (memory_route) {
        memory_inputs.push_back(reorder_grouped_lane_in_memory(
            inputs.at(i), context.memory_order.get()));
      } else {
        const std::string staging_name =
            std::string(group_name) + "-" + std::to_string(i);
        const auto staged = context.temp_dir / ("ordered-" + staging_name);
        stage_grouped_lane_in_shared_order({
            .input = inputs.at(i),
            .order = context.temp_dir / "shared-order.bin",
            .output = staged,
            .scratch = context.temp_dir / ("stage-" + staging_name),
        });
        staged_inputs.push_back(staged.string());
      }
    }
  }
  std::string note = options.note;
  if (!note.empty()) {
    note += " | ";
  }
  note += group_name;
  const auto &source_metadata = group_name == "read3-group"
                                    ? options.source_read3_metadata
                                    : options.source_index_metadata;
  compress_standard(
      inputs, {archive_path.string()}, options.num_threads, false,
      source_metadata ? !source_metadata->preserve_quality
                      : options.strip_quality,
      source_metadata ? !source_metadata->preserve_id : options.strip_ids,
      options.quality_options, options.compression_level, note,
      options.verbosity, false, storage_plan,
      memory_route ? &archive_bytes : nullptr, {}, {}, staged_inputs,
      memory_inputs.empty() ? nullptr : &memory_inputs, nullptr, nullptr,
      source_metadata ? &*source_metadata : nullptr);
  for (const auto &path : staged_inputs) {
    std::filesystem::remove(path);
  }
}

auto resolve_grouped_read3_alias(const CompressOptions &options)
    -> std::string_view {
  if (paths_refer_to_same_file(options.r3_path, options.input_paths.at(0))) {
    return "R1";
  }
  if (paths_refer_to_same_file(options.r3_path, options.input_paths.at(1))) {
    return "R2";
  }
  return {};
}

void validate_grouped_compression_inputs(const CompressOptions &options) {
  if (!options.i2_path.empty() && options.i1_path.empty()) {
    throw std::runtime_error(
        "Grouped compression: I2 requires I1 (set i1_path with i2_path).");
  }
  if (options.input_paths.size() < 2) {
    throw std::runtime_error(
        "Grouped compression requires at least R1 and R2.");
  }
  if (options.output_paths.size() > 1) {
    throw std::runtime_error(
        "Number of output files not equal to 1 for grouped compression.");
  }
}

void compress_grouped_bundle(const CompressOptions &options,
                             compression_storage_plan &storage_plan,
                             ProgressBar &progress, const bool has_r3,
                             const bool has_i1, const bool has_i2) {
  validate_grouped_compression_inputs(options);
  const std::string output_archive_path =
      options.output_paths.empty()
          ? default_archive_name_from_input(options.input_paths.at(0))
          : options.output_paths.at(0);
  validate_compression_target(options.input_paths, output_archive_path);
  const std::string read_archive_name = "reads_group.sp";
  const std::string read3_archive_name = "read3_group.sp";
  const std::string index_archive_name = "index_group.sp";

  const string_list read_inputs = {
      options.input_paths.at(0),
      options.input_paths.at(1),
  };
  string_list read3_inputs;
  string_list index_inputs;
  if (has_r3) {
    read3_inputs.push_back(options.r3_path);
  }
  if (has_i1) {
    index_inputs.push_back(options.i1_path);
    if (has_i2) {
      index_inputs.push_back(options.i2_path);
    }
  }

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return "Detected grouped lanes; compressing as grouped bundle "
           "(read pair + optional read3 + optional index pair).";
  });

  const std::filesystem::path output_archive_fs_path(output_archive_path);
  const std::filesystem::path grouped_temp_dir =
      resolve_compression_workspace_dir(output_archive_fs_path,
                                        options.temp_dir, ".grouped-tmp");
  std::error_code grouped_temp_exists_ec;
  const bool grouped_temp_preexisted =
      std::filesystem::exists(grouped_temp_dir, grouped_temp_exists_ec);
  if (grouped_temp_exists_ec) {
    throw std::runtime_error("Failed to inspect grouped temp directory '" +
                             grouped_temp_dir.string() +
                             "': " + grouped_temp_exists_ec.message());
  }
  const bool memory_route =
      storage_plan.selected_path == compression_storage_path::memory_path;
  if (!memory_route) {
    create_directories_or_throw(grouped_temp_dir, "grouped temp directory");
  }

  const std::string read_archive_path =
      (grouped_temp_dir / read_archive_name).string();
  const std::string read3_archive_path =
      (grouped_temp_dir / read3_archive_name).string();
  const std::string index_archive_path =
      (grouped_temp_dir / index_archive_name).string();
  const std::filesystem::path shared_order =
      options.strip_order && !memory_route
          ? grouped_temp_dir / "shared-order.bin"
          : std::filesystem::path();
  std::vector<uint32_t> memory_order;
  std::string read_archive_bytes;
  compression_params primary_params{};

  auto const cleanup_grouped_temp = [&]() noexcept -> void {
    if (memory_route && grouped_temp_preexisted) {
      return;
    }
    try {
      std::error_code cleanup_ec;
      std::filesystem::remove_all(grouped_temp_dir, cleanup_ec);
      if (cleanup_ec) {
        Logger::log_warning("Failed to remove grouped temp directory '" +
                            grouped_temp_dir.string() +
                            "': " + cleanup_ec.message());
      }
    } catch (const std::exception &cleanup_error) {
      (void)cleanup_error;
    }
  };

  try {
    std::string read3_archive_bytes;
    std::string index_archive_bytes;
    compress_standard(
        read_inputs, {read_archive_path}, options.num_threads,
        options.strip_order, options.strip_quality, options.strip_ids,
        options.quality_options, options.compression_level, options.note,
        options.verbosity, false, storage_plan,
        memory_route ? &read_archive_bytes : nullptr, {}, shared_order, {},
        nullptr, memory_route && options.strip_order ? &memory_order : nullptr,
        &primary_params,
        options.source_metadata ? &*options.source_metadata : nullptr);

    const grouped_secondary_context secondary_context{
        .options = std::cref(options),
        .storage_plan = std::ref(storage_plan),
        .memory_route = memory_route,
        .temp_dir = grouped_temp_dir,
        .memory_order = std::cref(memory_order),
    };
    const std::string read3_alias_source(
        has_r3 ? resolve_grouped_read3_alias(options) : std::string_view());
    if (has_r3 && read3_alias_source.empty()) {
      compress_grouped_secondary(secondary_context, read3_inputs,
                                 read3_archive_path, "read3-group",
                                 read3_archive_bytes);
    }

    if (has_i1) {
      compress_grouped_secondary(secondary_context, index_inputs,
                                 index_archive_path, "index-group",
                                 index_archive_bytes);
    }

    bundle_manifest manifest{
        .version = kBundleVersion,
        .read_archive_name = read_archive_name,
        .has_r3 = has_r3,
        .read3_archive_name = has_r3 && read3_alias_source.empty()
                                  ? read3_archive_name
                                  : std::string(),
        .read3_alias_source = read3_alias_source,
        .has_index = has_i1,
        .index_archive_name = has_i1 ? index_archive_name : std::string(),
        .has_i2 = has_i2,
        .r1_name = std::filesystem::path(options.input_paths.at(0))
                       .filename()
                       .string(),
        .r2_name = std::filesystem::path(options.input_paths.at(1))
                       .filename()
                       .string(),
        .r3_name =
            has_r3 ? std::filesystem::path(options.r3_path).filename().string()
                   : std::string(),
        .i1_name =
            has_i1 ? std::filesystem::path(options.i1_path).filename().string()
                   : std::string(),
        .i2_name =
            has_i2 ? std::filesystem::path(options.i2_path).filename().string()
                   : std::string(),
    };
    if (!options.source_lane_names.at(0).empty()) {
      manifest.r1_name = options.source_lane_names.at(0);
      manifest.r2_name = options.source_lane_names.at(1);
      manifest.r3_name = options.source_lane_names.at(2);
      manifest.i1_name = options.source_lane_names.at(3);
      manifest.i2_name = options.source_lane_names.at(4);
    }
    if (!read3_alias_source.empty()) {
      populate_read3_alias_digests(manifest, primary_params);
    }
    std::vector<tar_archive_source> bundle_sources;
    bundle_sources.emplace_back(tar_archive_source{
        .archive_path = read_archive_name,
        .disk_path = memory_route ? std::string() : read_archive_path,
        .contents = {},
        .from_memory = memory_route,
    });
    bundle_sources.back().contents.swap(read_archive_bytes);
    if (has_r3 && read3_alias_source.empty()) {
      bundle_sources.emplace_back(tar_archive_source{
          .archive_path = read3_archive_name,
          .disk_path = memory_route ? std::string() : read3_archive_path,
          .contents = {},
          .from_memory = memory_route,
      });
      bundle_sources.back().contents.swap(read3_archive_bytes);
    }
    if (has_i1) {
      bundle_sources.emplace_back(tar_archive_source{
          .archive_path = index_archive_name,
          .disk_path = memory_route ? std::string() : index_archive_path,
          .contents = {},
          .from_memory = memory_route,
      });
      bundle_sources.back().contents.swap(index_archive_bytes);
    }
    bundle_sources.push_back({
        .archive_path = kBundleManifestName,
        .disk_path = std::string(),
        .contents = serialize_bundle_manifest(manifest),
        .from_memory = true,
    });
    append_integrity_manifest_to_sources(bundle_sources);

    run_timed_step("Creating grouped bundle archive ...", "Tar archive", [&] {
      progress.set_stage("Creating archive",
                         {.start_pct = kStageStreamsEnd, .end_pct = 1.0F});
      create_tar_archive_from_sources(output_archive_path, bundle_sources);
    });
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("Grouped archive created at: " + output_archive_path);
    });

    if (options.audit) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return "Running post-compression audit for grouped archive.";
      });
      perform_audit(output_archive_path, options.num_threads);
    }

    cleanup_grouped_temp();
  } catch (...) {
    cleanup_grouped_temp();
    throw;
  }

  ProgressBar::SetGlobalInstance(nullptr);
}

} // namespace

void compress_standard_with_storage_plan(
    const CompressOptions &options,
    const compression_storage_plan &storage_plan) {
  compression_storage_plan runtime_storage_plan = storage_plan;
  Logger::set_level(options.verbosity);
  if (options.num_threads <= 0) {
    throw std::runtime_error("Number of compression threads must be positive.");
  }
  if (options.compression_level < 1 ||
      options.compression_level > kMaxCompressionLevel) {
    throw std::runtime_error(
        "Compression level must be between 1 and 9 (inclusive).");
  }

  const ScopedParallelThreadBudget parallel_budget(options.num_threads);
  const compression_io_config io_config =
      resolve_compression_io(options.input_paths, options.output_paths);
  initialize_compression_disk_space_estimates(runtime_storage_plan,
                                              options.input_paths, nullptr);
  evaluate_compression_disk_space(runtime_storage_plan, io_config.archive_path,
                                  options.temp_dir);
  compress_standard(
      options.input_paths, options.output_paths, options.num_threads,
      options.strip_order, options.strip_quality, options.strip_ids,
      options.quality_options, options.compression_level, options.note,
      options.verbosity, options.audit, runtime_storage_plan, nullptr,
      options.temp_dir, {}, {}, nullptr, nullptr, nullptr,
      options.source_metadata ? &*options.source_metadata : nullptr);
}

namespace {

struct compression_memory_runtime_plan {
  uint64_t total_budget_bytes = 0;
  int effective_worker_count = 0;
  uint64_t reserved_stack_bytes = 0;
};

auto resolve_compression_memory_runtime_plan(const CompressOptions &options)
    -> compression_memory_runtime_plan {
  const uint64_t requested_budget_bytes =
      resolve_compression_memory_budget_bytes(options.memory_cap_gb);
  const uint64_t current_heap_bytes = memory_budget_used_bytes();
  const uint64_t current_thread_stacks = memory_budget_thread_stack_bytes();
  const bool has_explicit_budget = options.memory_cap_gb > 0.0;
  if (!has_explicit_budget && requested_budget_bytes == 0) {
    throw std::runtime_error(
        "Cannot enforce --memory 0 because available memory could not be "
        "detected.");
  }
  uint64_t total_budget_bytes = requested_budget_bytes;
  if (!has_explicit_budget) {
    if (requested_budget_bytes >
        std::numeric_limits<uint64_t>::max() - current_heap_bytes) {
      total_budget_bytes = std::numeric_limits<uint64_t>::max();
    } else {
      total_budget_bytes = current_heap_bytes + requested_budget_bytes;
    }
  }
  const uint64_t already_used =
      saturated_byte_sum(current_heap_bytes, current_thread_stacks);
  const uint64_t available_before_stacks =
      total_budget_bytes > already_used ? total_budget_bytes - already_used : 0;
  const int worker_limit =
      std::min(options.num_threads, default_parallel_thread_count());
  int effective_worker_count = worker_limit;
  const bool shared_pool_exists =
      ThreadPool::shared_existing_worker_count() > 0;
  const auto estimated_additional_stacks = [&](const int workers) -> uint64_t {
    const int pool_workers = shared_pool_exists ? 0 : workers;
    const int builders =
        workers > 1
            ? std::min(workers, std::max(NUM_DICT_REORDER, NUM_DICT_ENCODER))
            : 0;
    return estimate_thread_stack_reservation_bytes(
        static_cast<std::size_t>(pool_workers) +
        static_cast<std::size_t>(builders) + 1U);
  };
  while (effective_worker_count > 0 &&
         estimated_additional_stacks(effective_worker_count) >
             available_before_stacks) {
    --effective_worker_count;
  }
  if (effective_worker_count == 0) {
    throw std::runtime_error(
        "The strict memory budget cannot cover the estimated thread stacks.");
  }
  return {
      .total_budget_bytes = total_budget_bytes,
      .effective_worker_count = effective_worker_count,
      .reserved_stack_bytes = estimate_thread_stack_reservation_bytes(0),
  };
}

struct grouped_compression_context {
  grouped_compression_inputs inputs;
  std::string output_archive_path;
  bool has_r3 = false;
  bool has_i1 = false;
  bool has_i2 = false;
  bool bundle = false;
};

auto make_grouped_compression_context(const CompressOptions &options)
    -> grouped_compression_context {
  grouped_compression_context context;
  context.has_r3 = !options.r3_path.empty();
  context.has_i1 = !options.i1_path.empty();
  context.has_i2 = !options.i2_path.empty();
  context.bundle = context.has_r3 || context.has_i1 || context.has_i2;
  context.inputs.shared_order = options.strip_order;
  if (context.has_r3 &&
      (options.input_paths.size() < 2 ||
       (!paths_refer_to_same_file(options.r3_path, options.input_paths.at(0)) &&
        !paths_refer_to_same_file(options.r3_path,
                                  options.input_paths.at(1))))) {
    context.inputs.secondary_paths.push_back(options.r3_path);
  }
  if (context.has_i1) {
    context.inputs.secondary_paths.push_back(options.i1_path);
  }
  if (context.has_i2) {
    context.inputs.secondary_paths.push_back(options.i2_path);
  }
  if (context.bundle) {
    if (options.output_paths.empty()) {
      context.output_archive_path =
          default_archive_name_from_input(options.input_paths.at(0));
    } else {
      context.output_archive_path = options.output_paths.at(0);
    }
  }
  return context;
}

auto build_runtime_compression_storage_plan(
    const CompressOptions &options, const grouped_compression_context &context)
    -> compression_storage_plan {
  auto storage_plan = build_compression_storage_plan(
      options.input_paths, options.memory_cap_gb, options.compression_route,
      context.bundle ? &context.inputs : nullptr);
  if (context.bundle) {
    initialize_compression_disk_space_estimates(
        storage_plan, options.input_paths, &context.inputs);
    evaluate_compression_disk_space(storage_plan, context.output_archive_path,
                                    options.temp_dir);
  }
  return storage_plan;
}

void log_compression_path_selection(
    const CompressOptions &options,
    const compression_storage_plan &storage_plan) {
  if (storage_plan.selected_path == compression_storage_path::disk_path) {
    if (options.compression_route == CompressionStorageRoute::disk) {
      std::cout << "Disk-backed compression path selected "
                   "(--compression-route disk).\n";
    } else {
      std::cout << "Disk-backed compression path selected based on estimated "
                   "peak working memory and available memory.\n";
    }
  } else if (options.compression_route == CompressionStorageRoute::memory) {
    std::cout << "In-memory compression path selected "
                 "(--compression-route memory).\n";
  }
}

void log_compression_storage_plan(
    const CompressOptions &options,
    const compression_storage_plan &storage_plan) {
  const std::string selected_path_name =
      storage_plan.selected_path == compression_storage_path::memory_path
          ? "memory_path"
          : "disk_path";
  if (options.compression_route == CompressionStorageRoute::automatic) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return (
          "Compression storage path: " + selected_path_name +
          " (estimated_input_bytes=" +
          format_uint_with_commas(storage_plan.estimated_input_bytes) +
          ", estimated_archive_size_bytes=" +
          format_uint_with_commas(storage_plan.estimated_archive_size_bytes) +
          ", estimated_peak_intermediate_bytes=" +
          format_uint_with_commas(
              storage_plan.estimated_peak_intermediate_bytes) +
          ", estimated_grouped_memory_bytes=" +
          format_uint_with_commas(storage_plan.estimated_grouped_memory_bytes) +
          ", estimated_grouped_disk_bytes=" +
          format_uint_with_commas(storage_plan.estimated_grouped_disk_bytes) +
          ", safety_margin_bytes=" +
          format_uint_with_commas(storage_plan.safety_margin_bytes) +
          ", required_peak_memory_bytes=" +
          format_uint_with_commas(storage_plan.required_peak_memory_bytes) +
          ", available_memory_bytes=" +
          format_uint_with_commas(storage_plan.available_memory_bytes) + ")");
    });

    const auto stage_storage_name = [](const compression_storage_path path) {
      return path == compression_storage_path::memory_path ? "memory" : "disk";
    };
    const auto stage_estimate_text = [&](const compression_storage_path path,
                                         const uint64_t input_bytes,
                                         const uint64_t memory_bytes) {
      return std::string(stage_storage_name(path)) +
             "(input=" + format_uint_with_commas(input_bytes) +
             ",required=" + format_uint_with_commas(memory_bytes) + ")";
    };
    const compression_stage_input_estimates &inputs =
        storage_plan.stage_input_estimates;
    const compression_stage_memory_estimates &estimates =
        storage_plan.stage_memory_estimates;
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return (
          "Automatic per-stage storage plan (estimated input/required bytes; "
          "available_memory_bytes=" +
          format_uint_with_commas(storage_plan.available_memory_bytes) +
          "): preprocessing=" +
          stage_estimate_text(storage_plan.stages.preprocessing,
                              inputs.preprocessing_bytes,
                              estimates.preprocessing_bytes) +
          ", reordering=" +
          stage_estimate_text(storage_plan.stages.reordering,
                              inputs.reordering_bytes,
                              estimates.reordering_bytes) +
          ", encoding=" +
          stage_estimate_text(storage_plan.stages.encoding,
                              inputs.encoding_bytes, estimates.encoding_bytes) +
          ", quality_id=" +
          stage_estimate_text(storage_plan.stages.quality_id,
                              inputs.quality_id_bytes,
                              estimates.quality_id_bytes) +
          ", stream_compression=" +
          stage_estimate_text(storage_plan.stages.stream_compression,
                              inputs.stream_compression_bytes,
                              estimates.stream_compression_bytes) +
          ", archive_staging=" +
          stage_estimate_text(storage_plan.stages.archive_staging,
                              inputs.archive_staging_bytes,
                              estimates.archive_staging_bytes));
    });
  } else {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Compression storage path: " + selected_path_name +
              " (explicit route; auto estimator bypassed)");
    });
  }
}

void run_compression_attempt(const log_level verbosity,
                             const CompressOptions &runtime_options,
                             compression_storage_plan &attempt_plan,
                             const grouped_compression_context &context) {
  if (has_memory_compression_stage(attempt_plan.stages) &&
      test_hooks::failure_requested("compression-memory-budget")) {
    const uint64_t available = memory_budget_available_bytes();
    if (available < std::numeric_limits<std::size_t>::max()) {
      void *allocation =
          spring_memory_budget_malloc(static_cast<std::size_t>(available + 1));
      spring_memory_budget_free(allocation);
    }
    throw std::runtime_error(
        "Injected tracked memory-budget allocation denial.");
  }
  ProgressBar progress(verbosity == log_level::quiet);
  ProgressBar::SetGlobalInstance(&progress);
  if (context.bundle) {
    compress_grouped_bundle(runtime_options, attempt_plan, progress,
                            context.has_r3, context.has_i1, context.has_i2);
    return;
  }
  compress_standard_with_storage_plan(runtime_options, attempt_plan);
}

void run_compression_with_memory_fallback(
    const CompressOptions &options, const CompressOptions &runtime_options,
    const grouped_compression_context &context,
    compression_storage_plan &storage_plan) {
  const bool initially_has_memory_stage =
      has_memory_compression_stage(storage_plan.stages);
  const uint64_t denied_allocations_before =
      memory_budget_denied_allocation_count();
  try {
    run_compression_attempt(options.verbosity, runtime_options, storage_plan,
                            context);
  } catch (const std::exception &) {
    if (options.compression_route != CompressionStorageRoute::automatic ||
        !initially_has_memory_stage || interrupt_requested() ||
        memory_budget_denied_allocation_count() == denied_allocations_before) {
      throw;
    }

    Logger::log_warning(
        "The strict memory budget denied an allocation during an in-memory "
        "compression stage; restarting the compression with disk-backed "
        "stages.");
    storage_plan.automatic = false;
    storage_plan.selected_path = compression_storage_path::disk_path;
    storage_plan.stages = make_uniform_compression_stage_storage_plan(
        compression_storage_path::disk_path);
    if (context.bundle) {
      initialize_compression_disk_space_estimates(
          storage_plan, options.input_paths, &context.inputs);
      evaluate_compression_disk_space(storage_plan, context.output_archive_path,
                                      options.temp_dir);
    }
    run_compression_attempt(options.verbosity, runtime_options, storage_plan,
                            context);
  }
}

} // namespace

void compress(const CompressOptions &options) {
  Logger::set_level(options.verbosity);
  throw_if_interrupted();
  if (options.num_threads <= 0) {
    throw std::runtime_error("Number of compression threads must be positive.");
  }
  if (options.compression_level < 1 ||
      options.compression_level > kMaxCompressionLevel) {
    throw std::runtime_error(
        "Compression level must be between 1 and 9 (inclusive).");
  }
  const auto memory_plan = resolve_compression_memory_runtime_plan(options);
  const ScopedMemoryBudget memory_budget(memory_plan.total_budget_bytes,
                                         memory_plan.reserved_stack_bytes);
  CompressOptions runtime_options = options;
  runtime_options.num_threads =
      std::min(options.num_threads, memory_plan.effective_worker_count);
  if (runtime_options.num_threads != options.num_threads) {
    Logger::log_warning("Strict memory budget reduced compression threads "
                        "from " +
                        std::to_string(options.num_threads) + " to " +
                        std::to_string(runtime_options.num_threads) +
                        " to reserve thread-stack memory.");
  }
  const ScopedParallelThreadBudget parallel_budget(runtime_options.num_threads);
  const auto context = make_grouped_compression_context(options);
  if (!options.temp_dir.empty() &&
      options.compression_route == CompressionStorageRoute::memory) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "--tmp-dir/-w is ignored when --compression-route/-r memory is "
             "selected (no disk workspace is created).";
    });
  }
  auto storage_plan = build_runtime_compression_storage_plan(options, context);
  log_compression_path_selection(options, storage_plan);
  spring::Logger::log_info_lazy(
      [&]() -> decltype(auto) { return "Starting compression..."; });
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Compression request: num_threads=" +
            std::to_string(runtime_options.num_threads) + ", level=" +
            std::to_string(options.compression_level) + ", strip_order=" +
            std::string(options.strip_order ? "true" : "false") +
            ", strip_quality=" +
            std::string(options.strip_quality ? "true" : "false") +
            ", strip_ids=" + std::string(options.strip_ids ? "true" : "false") +
            ", audit=" + std::string(options.audit ? "true" : "false"));
  });
  log_compression_storage_plan(options, storage_plan);
  run_compression_with_memory_fallback(options, runtime_options, context,
                                       storage_plan);
}

} // namespace spring
