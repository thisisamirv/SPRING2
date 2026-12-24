// Declares internal workflow helpers shared by the top-level compression,
// decompression, and audit entrypoint files.

#ifndef SPRING_WORKFLOW_INTERNAL_H_
#define SPRING_WORKFLOW_INTERNAL_H_

#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bundle_manifest.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "interrupt.h"
#include "params.h"
#include "progress.h"
#include "resource/memory_manager.h"
#include "workflow_api.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

using clock_type = std::chrono::steady_clock;

struct compression_io_config {
  std::string input_path_1;
  std::string input_path_2;
  std::string archive_path;
  bool paired_end = false;
};

struct decompression_io_config {
  std::string archive_path;
  std::string output_path_1;
  std::string output_path_2;
};

struct prepared_compression_inputs {
  std::string input_path_1;
  std::string input_path_2;
  bool input_1_was_gzipped = false;
  bool input_2_was_gzipped = false;
};

enum class input_record_format : uint8_t { fastq, fasta };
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

auto make_uniform_compression_stage_storage_plan(compression_storage_path path)
    -> compression_stage_storage_plan;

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

struct archive_semantic_version {
  int major = -1;
  int minor = -1;
  int patch = -1;
  bool valid = false;
};

struct archive_decompression_plan {
  uint32_t archive_format_version = LEGACY_ARCHIVE_FORMAT_VERSION;
  std::string compressor_version;
  archive_semantic_version archive_version;
  bool is_legacy_spring = false;
  bool is_v1_0_0_rc1 = true;
};

void read_archive_compression_params(
    const decompression_archive_artifact &artifact, compression_params &cp);
void ensure_archive_decompression_plan_supported(
    const archive_decompression_plan &decompression_plan);

auto default_archive_name_from_input(const std::string &input_path)
    -> std::string;
auto paths_refer_to_same_file(const std::string &left, std::string_view right)
    -> bool;
auto normalized_path_key(const std::string &path) -> std::string;
void validate_output_targets(const std::string &archive_path,
                             const std::vector<std::string> &output_paths);
void validate_compression_target(const std::vector<std::string> &input_paths,
                                 const std::string &archive_path);
// Bind aliased R3 to the selected mate's CRCs from the primary read archive.
void populate_read3_alias_digests(bundle_manifest &manifest,
                                  const compression_params &cp);
// Verify read3_alias_source against stored mate CRCs (and/or cp.bin).
// require_digests: audit fails when binding digests are absent; decompress
// warns.
void verify_read3_alias_binding(const bundle_manifest &manifest,
                                const std::string &read_archive_contents,
                                bool require_digests);
auto resolve_compression_memory_budget_bytes(
    double memory_cap_gb, memory_detection_report *report = nullptr)
    -> uint64_t;
auto build_compression_storage_plan_from_resources(
    const compression_storage_resources &resources,
    CompressionStorageRoute compression_route =
        CompressionStorageRoute::automatic) -> compression_storage_plan;
auto build_compression_storage_plan(
    const string_list &input_paths, double memory_cap_gb,
    CompressionStorageRoute compression_route =
        CompressionStorageRoute::automatic,
    const grouped_compression_inputs *grouped = nullptr)
    -> compression_storage_plan;
auto recheck_auto_compression_stage_memory(compression_storage_plan &plan,
                                           compression_stage stage,
                                           uint64_t observed_input_bytes)
    -> bool;
void compress_standard_with_storage_plan(
    const CompressOptions &options,
    const compression_storage_plan &storage_plan);
// Resolve <archive-name><suffix> under temp_dir when set, else beside archive.
auto resolve_compression_workspace_dir(
    const std::filesystem::path &archive_path, const std::string &temp_dir,
    const char *suffix) -> std::filesystem::path;
auto gzip_output_compression_level(
    const compression_params::GzipMetadata::Stream &stream, int default_level)
    -> int;
auto append_group_role_suffix(std::string_view path, const std::string &suffix)
    -> std::string;
auto build_default_grouped_output_paths(const bundle_manifest &manifest)
    -> std::vector<std::string>;
void print_step_summary(const char *step_name,
                        const clock_type::time_point &step_start,
                        const clock_type::time_point &step_end);

template <typename Func>
void run_timed_step(std::string_view start_message, const char *step_name,
                    Func &&step) {
  throw_if_interrupted();
  SPRING_LOG_INFO(std::string(start_message));
  const auto step_start = clock_type::now();
  std::forward<Func>(step)();
  throw_if_interrupted();
  const auto step_end = clock_type::now();
  print_step_summary(step_name, step_start, step_end);
}

auto to_ascii_lowercase(std::string value) -> std::string;
auto is_gzip_input_path(const std::string &input_path) -> bool;
auto strip_gzip_suffix(const std::string &input_path) -> std::string;
auto prepare_compression_inputs(const compression_io_config &io_config,
                                int num_thr) -> prepared_compression_inputs;
void cleanup_prepared_compression_inputs(
    const prepared_compression_inputs &prepared_inputs, bool pairing_only_flag);
auto is_fastq_extension(const std::string &path) -> bool;
auto is_fasta_extension(const std::string &path) -> bool;
auto detect_input_format_from_extension(const std::string &input_path,
                                        bool &detected) -> input_record_format;
auto detect_input_format_from_content(const std::string &input_path,
                                      bool &detected) -> input_record_format;
auto input_format_name(input_record_format format) -> const char *;
auto detect_input_format(const std::string &input_path) -> input_record_format;
auto resolve_compression_io(const string_list &input_paths,
                            const string_list &output_paths)
    -> compression_io_config;
void configure_quality_options(compression_params &compression_params,
                               const string_list &quality_options);
void print_compressed_stream_sizes(
    const std::unordered_map<std::string, std::string> &archive_members);
void print_compressed_stream_sizes_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths);
void merge_archive_members(
    std::unordered_map<std::string, std::string> &archive_members,
    std::unordered_map<std::string, std::string> new_members);
auto serialize_compression_params(const compression_params &cp) -> std::string;
auto build_archive_decompression_plan(const compression_params &cp)
    -> archive_decompression_plan;
auto archive_decompression_route_name(
    const archive_decompression_plan &decompression_plan) -> std::string;
void execute_archive_decompression_plan(
    const decompression_archive_artifact &artifact, DecompressionSink &sink,
    const compression_params &cp,
    const archive_decompression_plan &decompression_plan,
    int decoding_thread_count = 0);
auto build_archive_sources(
    const std::unordered_map<std::string, std::string> &archive_members)
    -> std::vector<tar_archive_source>;
auto build_archive_sources_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths)
    -> std::vector<tar_archive_source>;
// Resolves decompression output paths. When outputs are generated (no -o, or a
// single paired-end prefix), restores .gz from archive gzip metadata unless
// unzip_flag is set. Explicit full output paths keep the caller's suffix.
auto resolve_decompression_io(const string_list &input_paths,
                              const string_list &output_paths, bool paired_end,
                              bool stream1_was_gzipped,
                              bool stream2_was_gzipped, bool unzip_flag,
                              const std::string &original_filename_1,
                              const std::string &original_filename_2,
                              bool fasta_mode) -> decompression_io_config;

// For generated decompress names: strip .gz when unzipping; otherwise append
// .gz when the original stream was gzipped and the path lacks a gzip suffix.
auto apply_generated_decompress_output_name(std::string path, bool was_gzipped,
                                            bool unzip_flag) -> std::string;

void perform_audit_standard(const std::string &archive_path);

// Actual per-stream record CRCs reconstructed while auditing one archive.
struct reconstructed_stream_digests {
  std::array<std::uint32_t, 2> sequence{};
  std::array<std::uint32_t, 2> quality{};
  std::array<std::uint32_t, 2> id{};
};

// Outcome of auditing one standard archive, or the aliased R3 lane binding of
// a grouped archive (is_alias_binding).
struct audit_member_report {
  std::string label;
  archive_integrity_result container;
  // False when a container mismatch prevented decoding (non-throwing policy).
  bool decoded = false;
  bool is_alias_binding = false;
  std::string alias_source;
  compression_params cp{};
  reconstructed_stream_digests actual_digests{};
  digest_verification_result verification{};
  // True when the original text formatting could not be reproduced.
  bool text_format_mismatch = false;
};

struct audit_policy {
  bool warn_if_absent = true;
  // When false, a container mismatch is reported through the events and the
  // audit stops, instead of throwing.
  bool throw_on_container_mismatch = true;
};

struct audit_events {
  // Called once with the outer container's integrity state, before members.
  std::function<void(const archive_integrity_result &, bool grouped)>
      on_container;
  // Called after each member is audited, in archive order. May throw to stop.
  std::function<void(const audit_member_report &)> on_member;
};

// Shared audit core behind --audit (decompress/compress) and the
// `--preview --audit` report.
void audit_archive(const std::string &archive_path, const audit_policy &policy,
                   const audit_events &events);

} // namespace spring

#endif // SPRING_WORKFLOW_INTERNAL_H_
