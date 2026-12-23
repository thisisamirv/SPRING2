// Implements shared workflow helpers used by the top-level compression,
// decompression, and audit entrypoints.

#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "fs_utils.h"
#include "io_utils.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "workflow_api.h"
#include "workflow_internal.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <istream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace spring {

namespace {

constexpr std::string_view kRc1ArchiveVersion = "1.0.0-rc.1";
constexpr std::string_view kLegacySpringVersion = "legacy spring";
constexpr size_t kLegacySpringCompressionParamsSize = 64;
constexpr size_t kLegacyPairedIdCodeOffset = 44;
constexpr size_t kLegacyPairedIdMatchOffset = 45;
constexpr size_t kLegacyReadsPerBlockLongOffset = 52;
constexpr unsigned kMaxQualityScore = 94;

constexpr uint64_t kPeakIntermediateMultiplier = 4;
constexpr uint64_t kSafetyMarginDivisor = 2;
constexpr uint64_t kMinimumSafetyMarginBytes = 512ULL * 1024ULL * 1024ULL;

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
  const uint64_t peak_based_margin =
      estimated_peak_intermediate_bytes / kSafetyMarginDivisor;
  return std::max(kMinimumSafetyMarginBytes, peak_based_margin);
}

auto parse_archive_semantic_version(const std::string &version_text)
    -> archive_semantic_version {
  archive_semantic_version version;
  size_t offset = 0;

  auto const parse_component = [&](int &value) -> bool {
    if (offset >= version_text.size() ||
        !std::isdigit(static_cast<unsigned char>(version_text.at(offset)))) {
      return false;
    }

    value = 0;
    constexpr int kMaxComponent = 1000000;
    while (offset < version_text.size() &&
           std::isdigit(static_cast<unsigned char>(version_text.at(offset)))) {
      value = (value * 10) + (version_text.at(offset) - '0');
      if (value > kMaxComponent) {
        return false;
      }
      ++offset;
    }
    return true;
  };

  if (!parse_component(version.major)) {
    return version;
  }
  if (offset >= version_text.size() || version_text.at(offset) != '.') {
    return version;
  }
  ++offset;

  if (!parse_component(version.minor)) {
    return version;
  }

  version.patch = 0;
  if (offset < version_text.size() && version_text.at(offset) == '.') {
    ++offset;
    if (!parse_component(version.patch)) {
      return version;
    }
  }

  version.valid = true;
  return version;
}

auto is_supported_archive_decompression_version(
    const archive_semantic_version &version) -> bool {
  return version.valid && version.major == 1 &&
         (version.minor == 0 || version.minor == 1 || version.minor == 2 ||
          version.minor == 3 || version.minor == 4 || version.minor == 5);
}

auto looks_like_legacy_spring_archive(
    const decompression_archive_artifact &artifact) -> bool {
  if (artifact.contains("read_1.0") ||
      artifact.contains("read_seq.bin.0.bsc") ||
      artifact.contains("read_seq.bin.0.tail")) {
    return true;
  }
  // When only cp.bin was selectively loaded (e.g. for --preview), detect
  // legacy archives by the fixed-size legacy cp.bin format.
  const auto it = artifact.files.find("cp.bin");
  return it != artifact.files.end() &&
         it->second.size() == kLegacySpringCompressionParamsSize;
}

auto read_legacy_bool_byte(const std::string &bytes, size_t offset,
                           const char *label) -> uint8_t {
  if (offset >= bytes.size()) {
    throw std::runtime_error(
        std::string("Legacy SPRING metadata is truncated while reading ") +
        label + ".");
  }
  return static_cast<uint8_t>(bytes.at(offset));
}

template <typename T>
auto read_legacy_trivial(const std::string &bytes, size_t offset,
                         const char *label) -> T {
  if (offset + sizeof(T) > bytes.size()) {
    throw std::runtime_error(
        std::string("Legacy SPRING metadata is truncated while reading ") +
        label + ".");
  }
  T value{};
  std::array<char, sizeof(T)> raw{};
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    raw.at(index) = bytes.at(offset + index);
  }
  std::memcpy(&value, raw.data(), raw.size());
  return value;
}

auto try_read_legacy_spring_compression_params(const std::string &cp_bytes,
                                               compression_params &cp) -> bool {
  if (cp_bytes.size() != kLegacySpringCompressionParamsSize) {
    return false;
  }

  compression_params parsed{};
  parsed.encoding.paired_end =
      read_legacy_bool_byte(cp_bytes, 0, "paired_end") != 0;
  parsed.encoding.preserve_order =
      read_legacy_bool_byte(cp_bytes, 1, "preserve_order") != 0;
  parsed.encoding.preserve_quality =
      read_legacy_bool_byte(cp_bytes, 2, "preserve_quality") != 0;
  parsed.encoding.preserve_id =
      read_legacy_bool_byte(cp_bytes, 3, "preserve_id") != 0;
  parsed.encoding.long_flag =
      read_legacy_bool_byte(cp_bytes, 4, "long_flag") != 0;
  parsed.quality.ill_bin_flag =
      read_legacy_bool_byte(cp_bytes, 6, "ill_bin_flag") != 0;
  parsed.quality.bin_thr_flag =
      read_legacy_bool_byte(cp_bytes, 7, "bin_thr_flag") != 0;
  // Byte 8-15 was qvz_ratio (removed); skip.
  parsed.quality.bin_thr_thr =
      read_legacy_trivial<unsigned int>(cp_bytes, 16, "bin_thr_thr");
  parsed.quality.bin_thr_high =
      read_legacy_trivial<unsigned int>(cp_bytes, 20, "bin_thr_high");
  parsed.quality.bin_thr_low =
      read_legacy_trivial<unsigned int>(cp_bytes, 24, "bin_thr_low");
  parsed.read_info.num_reads =
      read_legacy_trivial<uint32_t>(cp_bytes, 28, "num_reads");
  parsed.read_info.num_reads_clean[0] =
      read_legacy_trivial<uint32_t>(cp_bytes, 32, "num_reads_clean[0]");
  parsed.read_info.num_reads_clean[1] =
      read_legacy_trivial<uint32_t>(cp_bytes, 36, "num_reads_clean[1]");
  parsed.read_info.max_readlen =
      read_legacy_trivial<uint32_t>(cp_bytes, 40, "max_readlen");
  parsed.read_info.paired_id_code = read_legacy_trivial<uint8_t>(
      cp_bytes, kLegacyPairedIdCodeOffset, "paired_id_code");
  parsed.read_info.paired_id_match =
      read_legacy_bool_byte(cp_bytes, kLegacyPairedIdMatchOffset,
                            "paired_id_match") != 0;
  parsed.encoding.num_reads_per_block =
      read_legacy_trivial<int>(cp_bytes, 48, "num_reads_per_block");
  parsed.encoding.num_reads_per_block_long = read_legacy_trivial<int>(
      cp_bytes, kLegacyReadsPerBlockLongOffset, "num_reads_per_block_long");
  parsed.encoding.num_thr = read_legacy_trivial<int>(cp_bytes, 56, "num_thr");

  parsed.encoding.compression_level = DEFAULT_COMPRESSION_LEVEL;
  parsed.encoding.fasta_mode = !parsed.encoding.preserve_quality;
  parsed.read_info.assay = "auto";
  parsed.read_info.assay_confidence = "N/A";
  parsed.read_info.compressor_version = std::string(kLegacySpringVersion);
  parsed.read_info.archive_format_version = LEGACY_ARCHIVE_FORMAT_VERSION;
  parsed.read_info.legacy_spring = true;

  cp = std::move(parsed);
  return true;
}

void validate_supported_archive_decompression_version(
    const compression_params &cp, const archive_semantic_version &version) {
  if (cp.read_info.legacy_spring) {
    return;
  }

  if (cp.read_info.archive_format_version == LEGACY_ARCHIVE_FORMAT_VERSION) {
    return;
  }

  if (!version.valid) {
    throw std::runtime_error(
        "Archive compressor version is missing or invalid for format version " +
        std::to_string(cp.read_info.archive_format_version) + ".");
  }

  if (is_supported_archive_decompression_version(version)) {
    return;
  }

  throw std::runtime_error("Unsupported archive compressor version: " +
                           cp.read_info.compressor_version);
}

} // namespace

void read_archive_compression_params(
    const decompression_archive_artifact &artifact, compression_params &cp) {
  const std::string &cp_bytes = artifact.require("cp.bin");

  try {
    compression_params parsed{};
    std::istringstream input(cp_bytes, std::ios::binary);
    read_compression_params(input, parsed);
    // Format v1 trailers end by peeking EOF, which sets eofbit. Treat that as
    // success; only failbit/badbit mean a truncated or corrupt parse.
    if (input.bad() || (input.fail() && !input.eof())) {
      throw std::runtime_error("Can't read compression parameters.");
    }
    cp = std::move(parsed);
    return;
  } catch (const std::exception &) {
    compression_params legacy_cp{};
    if (looks_like_legacy_spring_archive(artifact) &&
        try_read_legacy_spring_compression_params(cp_bytes, legacy_cp)) {
      cp = std::move(legacy_cp);
      return;
    }
    throw;
  }
}

void ensure_archive_decompression_plan_supported(
    const archive_decompression_plan &decompression_plan) {
  if (decompression_plan.is_legacy_spring || decompression_plan.is_v1_0_0_rc1 ||
      is_supported_archive_decompression_version(
          decompression_plan.archive_version)) {
    return;
  }

  throw std::runtime_error(
      "Unsupported archive decompression route: " +
      archive_decompression_route_name(decompression_plan));
}

auto default_archive_name_from_input(const std::string &input_path)
    -> std::string {
  std::filesystem::path input_name =
      std::filesystem::path(input_path).filename();
  bool changed = true;
  bool stripped_known_extension = false;
  while (changed) {
    changed = false;
    const std::string ext = input_name.extension().string();
    for (const std::string_view value : {
             ".gz",
             ".fastq",
             ".fq",
             ".fasta",
             ".fa",
             ".FASTQ",
             ".FQ",
             ".FASTA",
             ".FA",
         }) {
      if (ext == value) {
        input_name.replace_extension("");
        changed = true;
        stripped_known_extension = true;
        break;
      }
    }
  }
  if (stripped_known_extension) {
    // Keep dotted sample names such as "run.A.fq" intact ("run.A.sp").
    return input_name.string() + ".sp";
  }
  input_name.replace_extension(".sp");
  return input_name.string();
}

auto paths_refer_to_same_file(const std::string &left, std::string_view right)
    -> bool {
  std::error_code ec;
  const std::filesystem::path left_path(left);
  const std::filesystem::path right_path(right);
  if (!std::filesystem::exists(left_path, ec) || ec) {
    return false;
  }
  ec.clear();
  if (!std::filesystem::exists(right_path, ec) || ec) {
    return false;
  }
  ec.clear();
  return std::filesystem::equivalent(left_path, right_path, ec) && !ec;
}

auto normalized_path_key(const std::string &path) -> std::string {
  std::error_code ec;
  std::filesystem::path normalized =
      std::filesystem::absolute(std::filesystem::path(path), ec);
  if (ec) {
    normalized = std::filesystem::path(path);
  }
  std::string key = normalized.lexically_normal().generic_string();
#ifdef _WIN32
  for (char &character : key) {
    character =
        static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
#endif
  return key;
}

void validate_output_targets(const std::string &archive_path,
                             const std::vector<std::string> &output_paths) {
  std::unordered_set<std::string> seen_outputs;
  std::vector<std::string> checked_outputs;
  const std::string archive_key = normalized_path_key(archive_path);
  for (const std::string &output_path : output_paths) {
    const std::string output_key = normalized_path_key(output_path);
    if (!seen_outputs.insert(output_key).second) {
      throw std::runtime_error("Output paths must be distinct.");
    }
    for (const auto &previous : checked_outputs) {
      if (paths_refer_to_same_file(previous, output_path)) {
        throw std::runtime_error("Output paths must be distinct.");
      }
    }
    checked_outputs.push_back(output_path);
    if (output_key == archive_key ||
        paths_refer_to_same_file(output_path, archive_path)) {
      throw std::runtime_error(
          "Output path must not overwrite the input archive.");
    }
  }
}

void validate_compression_target(const std::vector<std::string> &input_paths,
                                 const std::string &archive_path) {
  const std::string archive_key = normalized_path_key(archive_path);
  for (const std::string &input_path : input_paths) {
    // Textual comparison misses hard links and symlinks to an input, which the
    // archive writer would otherwise truncate.
    if (normalized_path_key(input_path) == archive_key ||
        paths_refer_to_same_file(input_path, archive_path)) {
      throw std::runtime_error(
          "Output archive path must not overwrite an input file.");
    }
  }
}

namespace {

auto compression_params_from_member_bytes(
    const std::string &member_archive_bytes, std::string_view label)
    -> compression_params {
  auto contents = read_files_from_tar_bytes(member_archive_bytes, {"cp.bin"});
  if (!contents.contains("cp.bin")) {
    throw std::runtime_error(std::string("Could not find cp.bin in archive: ") +
                             std::string(label));
  }
  compression_params cp{};
  decompression_archive_artifact artifact;
  artifact.files = std::move(contents);
  artifact.scratch_dir.clear();
  try {
    read_archive_compression_params(artifact, cp);
  } catch (const std::exception &) {
    throw std::runtime_error(
        std::string("Could not parse cp.bin in archive: ") +
        std::string(label));
  }
  return cp;
}

auto read3_alias_stream_index(const std::string &alias_source) -> int {
  if (alias_source == "R2") {
    return 1;
  }
  if (alias_source == "R1") {
    return 0;
  }
  throw std::runtime_error("Invalid read3 alias source (expected R1 or R2): " +
                           alias_source);
}

} // namespace

void populate_read3_alias_digests(bundle_manifest &manifest,
                                  const compression_params &cp) {
  if (manifest.read3_alias_source.empty()) {
    manifest.read3_alias_digests_present = false;
    return;
  }
  const auto stream = static_cast<std::size_t>(
      read3_alias_stream_index(manifest.read3_alias_source));
  if (!cp.encoding.paired_end && stream != 0) {
    throw std::runtime_error(
        "Cannot alias R3 to R2: primary read archive is not paired-end.");
  }
  manifest.read3_alias_digests_present = true;
  manifest.read3_alias_sequence_crc =
      spring::at(cp.read_info.sequence_crc, stream);
  manifest.read3_alias_quality_crc =
      spring::at(cp.read_info.quality_crc, stream);
  manifest.read3_alias_id_crc = spring::at(cp.read_info.id_crc, stream);
}

void verify_read3_alias_binding(const bundle_manifest &manifest,
                                const std::string &read_archive_contents,
                                const bool require_digests) {
  if (!manifest.has_r3 || manifest.read3_alias_source.empty()) {
    return;
  }

  const compression_params cp = compression_params_from_member_bytes(
      read_archive_contents, manifest.read_archive_name);
  const auto stream = static_cast<std::size_t>(
      read3_alias_stream_index(manifest.read3_alias_source));
  if (!cp.encoding.paired_end && stream != 0) {
    throw std::runtime_error(
        "Grouped archive aliases R3 to R2 but the primary read archive is not "
        "paired-end.");
  }

  if (!manifest.read3_alias_digests_present) {
    const std::string message =
        "Grouped archive aliases R3 to " + manifest.read3_alias_source +
        " without stored mate digests; alias binding was not verified.";
    if (require_digests) {
      throw std::runtime_error("Audit failed: " + message);
    }
    Logger::log_warning(message);
    return;
  }

  const uint32_t actual_seq = spring::at(cp.read_info.sequence_crc, stream);
  const uint32_t actual_qual = spring::at(cp.read_info.quality_crc, stream);
  const uint32_t actual_id = spring::at(cp.read_info.id_crc, stream);
  if (actual_seq != manifest.read3_alias_sequence_crc ||
      actual_qual != manifest.read3_alias_quality_crc ||
      actual_id != manifest.read3_alias_id_crc) {
    throw std::runtime_error(
        "Grouped archive read3_alias_source=" + manifest.read3_alias_source +
        " does not match stored mate digests (expected seq/qual/id " +
        std::to_string(manifest.read3_alias_sequence_crc) + "/" +
        std::to_string(manifest.read3_alias_quality_crc) + "/" +
        std::to_string(manifest.read3_alias_id_crc) + ", " +
        manifest.read3_alias_source + " has " + std::to_string(actual_seq) +
        "/" + std::to_string(actual_qual) + "/" + std::to_string(actual_id) +
        ").");
  }
}

auto resolve_compression_memory_budget_bytes(const double memory_cap_gb)
    -> uint64_t {
  if (memory_cap_gb > 0.0) {
    const double bytes = memory_cap_gb * 1024.0 * 1024.0 * 1024.0;
    // 2^64 is the first double above the uint64_t range; saturate instead of
    // converting an out-of-range value (undefined behaviour).
    constexpr double kUint64Limit = 18446744073709551616.0;
    if (!(bytes < kUint64Limit)) {
      return std::numeric_limits<uint64_t>::max();
    }
    return bytes > 0.0 ? static_cast<uint64_t>(bytes) : 0;
  }

  return detect_available_memory_bytes();
}

auto build_compression_storage_plan_from_resources(
    const compression_storage_resources &resources,
    const CompressionStorageRoute compression_route)
    -> compression_storage_plan {
  compression_storage_plan plan;
  plan.estimated_input_bytes = resources.estimated_input_bytes;
  plan.estimated_peak_intermediate_bytes =
      estimate_peak_intermediate_memory_bytes(plan.estimated_input_bytes);
  if (resources.grouped) {
    // Member tar archives remain in memory until the bundle is written.
    plan.estimated_grouped_memory_bytes =
        saturating_multiply(plan.estimated_input_bytes, 2);
    plan.estimated_grouped_disk_bytes = plan.estimated_input_bytes;
    if (resources.shared_order) {
      // Reordering holds secondary bytes and stream copies plus an R1
      // permutation and one lane's offsets. Two paired FASTA records require
      // at least four bytes per spot, apart from a possible final newline.
      const uint64_t max_spots =
          saturating_add(resources.grouped_primary_bytes / 4, 1);
      plan.estimated_grouped_memory_bytes = saturating_add(
          plan.estimated_grouped_memory_bytes,
          saturating_add(
              saturating_multiply(resources.grouped_secondary_bytes, 3),
              saturating_multiply(max_spots, 12)));
      // The disk route keeps member archives, staged secondary records, a
      // spool, offsets, and the shared permutation in its grouped workspace.
      plan.estimated_grouped_disk_bytes = saturating_add(
          plan.estimated_grouped_disk_bytes,
          saturating_add(
              saturating_multiply(resources.grouped_secondary_bytes, 2),
              saturating_multiply(max_spots, 20)));
    }
  }
  plan.safety_margin_bytes = estimate_memory_path_safety_margin_bytes(
      saturating_add(plan.estimated_peak_intermediate_bytes,
                     plan.estimated_grouped_memory_bytes));
  plan.required_peak_memory_bytes =
      saturating_add(saturating_add(plan.estimated_input_bytes,
                                    plan.estimated_peak_intermediate_bytes),
                     saturating_add(plan.estimated_grouped_memory_bytes,
                                    plan.safety_margin_bytes));
  plan.available_memory_bytes = resources.available_memory_bytes;

  if (compression_route == CompressionStorageRoute::memory) {
    plan.selected_path = compression_storage_path::memory_path;
    return plan;
  }
  if (compression_route == CompressionStorageRoute::disk) {
    plan.selected_path = compression_storage_path::disk_path;
    return plan;
  }

  if (plan.available_memory_bytes == 0) {
    plan.selected_path = compression_storage_path::disk_path;
    return plan;
  }

  plan.selected_path =
      plan.required_peak_memory_bytes <= plan.available_memory_bytes
          ? compression_storage_path::memory_path
          : compression_storage_path::disk_path;
  return plan;
}

auto build_compression_storage_plan(
    const string_list &input_paths, const double memory_cap_gb,
    const CompressionStorageRoute compression_route,
    const grouped_compression_inputs *grouped) -> compression_storage_plan {
  const uint64_t primary_input_bytes =
      estimate_total_input_size_bytes(input_paths);
  const uint64_t secondary_input_bytes =
      grouped == nullptr
          ? 0
          : estimate_total_input_size_bytes(grouped->secondary_paths);
  const uint64_t estimated_input_bytes =
      saturating_add(primary_input_bytes, secondary_input_bytes);
  const uint64_t available_memory_bytes =
      resolve_compression_memory_budget_bytes(memory_cap_gb);
  return build_compression_storage_plan_from_resources(
      {
          .estimated_input_bytes = estimated_input_bytes,
          .available_memory_bytes = available_memory_bytes,
          .grouped_primary_bytes = primary_input_bytes,
          .grouped_secondary_bytes = secondary_input_bytes,
          .grouped = grouped != nullptr,
          .shared_order = grouped != nullptr && grouped->shared_order,
      },
      compression_route);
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

auto gzip_output_compression_level(
    const compression_params::GzipMetadata::Stream &stream,
    const int default_level) -> int {
  if (stream.xfl == 2) {
    return 8;
  }
  if (stream.xfl == 4) {
    return 1;
  }
  return default_level;
}

auto append_group_role_suffix(std::string_view path, const std::string &suffix)
    -> std::string {
  std::filesystem::path const file_path(path);
  const std::filesystem::path parent = file_path.parent_path();
  std::string filename = file_path.filename().string();
  std::string trailing_gzip_suffix;
  if (path_has_gzip_suffix(filename)) {
    trailing_gzip_suffix = filename.substr(filename.size() - 3);
    filename.erase(filename.size() - 3);
  }

  const std::string::size_type extension_pos = filename.find('.');
  std::string suffixed_name;
  if (extension_pos == std::string::npos) {
    suffixed_name = filename + "." + suffix + trailing_gzip_suffix;
  } else {
    suffixed_name = filename.substr(0, extension_pos) + "." + suffix +
                    filename.substr(extension_pos) + trailing_gzip_suffix;
  }
  return parent.empty() ? suffixed_name : (parent / suffixed_name).string();
}

namespace {

auto safe_default_output_name(const std::string &name) -> std::string {
  // Default outputs always land next to the archive's working directory, never
  // wherever a manifest name points.
  std::string safe = std::filesystem::path(name).filename().string();
#ifdef _WIN32
  std::ranges::replace(safe, ':', '_');
#endif
  return safe;
}

void load_text_formats(const decompression_archive_artifact &artifact,
                       DecompressionSink &sink, const compression_params &cp) {
  if (!cp.encoding.has_text_format) {
    return;
  }
  for (int stream = 0; stream < (cp.encoding.paired_end ? 2 : 1); ++stream) {
    const std::string member = "format_" + std::to_string(stream + 1) + ".bsc";
    if (!artifact.contains(member)) {
      continue;
    }
    const std::string &compressed = artifact.require(member);
    const std::vector<char> bytes = bsc_decompress_bytes(
        std::vector<char>(compressed.begin(), compressed.end()));
    const auto index = static_cast<std::size_t>(stream);
    const output_text_form form{
        .use_crlf = spring::at(cp.encoding.use_crlf_by_stream, index),
        .fasta_mode = cp.encoding.fasta_mode,
        .quality_header_has_id =
            spring::at(cp.read_info.quality_header_has_id_by_stream, index),
    };
    sink.set_text_format(
        stream, form,
        text_format_restorer(std::string(bytes.begin(), bytes.end()),
                             form.use_crlf, form.quality_header_has_id));
  }
}

} // namespace

auto build_default_grouped_output_paths(const bundle_manifest &manifest)
    -> std::vector<std::string> {
  struct output_role {
    std::string name;
    std::string role;
  };

  std::vector<output_role> requested_outputs = {
      {.name = safe_default_output_name(manifest.r1_name), .role = "R1"},
      {.name = safe_default_output_name(manifest.r2_name), .role = "R2"},
  };
  if (manifest.has_r3) {
    requested_outputs.push_back(
        {.name = safe_default_output_name(manifest.r3_name), .role = "R3"});
  }
  if (manifest.has_index) {
    requested_outputs.push_back(
        {.name = safe_default_output_name(manifest.i1_name), .role = "I1"});
    if (manifest.has_i2) {
      requested_outputs.push_back(
          {.name = safe_default_output_name(manifest.i2_name), .role = "I2"});
    }
  }

  std::unordered_map<std::string, size_t> name_counts;
  for (const output_role &output : requested_outputs) {
    name_counts[normalized_path_key(output.name)]++;
  }

  std::unordered_set<std::string> used_paths;
  std::vector<std::string> resolved_outputs;
  resolved_outputs.reserve(requested_outputs.size());
  for (const output_role &output : requested_outputs) {
    std::string candidate = output.name;
    if (name_counts[normalized_path_key(output.name)] > 1) {
      candidate = append_group_role_suffix(output.name, output.role);
    }

    std::string candidate_key = normalized_path_key(candidate);
    size_t disambiguator = 2;
    while (!used_paths.insert(candidate_key).second) {
      candidate = append_group_role_suffix(
          output.name, output.role + std::to_string(disambiguator));
      candidate_key = normalized_path_key(candidate);
      disambiguator++;
    }
    resolved_outputs.push_back(candidate);
  }

  return resolved_outputs;
}

void print_step_summary(const char *step_name,
                        const clock_type::time_point &step_start,
                        const clock_type::time_point &step_end) {
  SPRING_LOG_INFO(std::string(step_name) + " done!");
  SPRING_LOG_INFO(
      "Time for this step: " +
      std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                         step_end - step_start)
                         .count()) +
      " s");
}

auto to_ascii_lowercase(std::string value) -> std::string {
  for (char &character : value) {
    character =
        static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

auto is_gzip_input_path(const std::string &input_path) -> bool {
  return path_has_gzip_suffix(input_path);
}

auto strip_gzip_suffix(const std::string &input_path) -> std::string {
  if (!path_has_gzip_suffix(input_path)) {
    return input_path;
  }
  return input_path.substr(0, input_path.size() - 3);
}

auto prepare_compression_inputs(const compression_io_config &io_config,
                                const int /*num_thr*/)
    -> prepared_compression_inputs {
  SPRING_LOG_DEBUG("Preparing compression inputs for direct streaming.");
  return {
      .input_path_1 = io_config.input_path_1,
      .input_path_2 = io_config.input_path_2,
      .input_1_was_gzipped = is_gzip_input_path(io_config.input_path_1),
      .input_2_was_gzipped =
          io_config.paired_end && is_gzip_input_path(io_config.input_path_2),
  };
}

void cleanup_prepared_compression_inputs(
    const prepared_compression_inputs & /*prepared_inputs*/,
    bool /*pairing_only_flag*/) {}

auto is_fastq_extension(const std::string &path) -> bool {
  const std::string lowercase_path = to_ascii_lowercase(path);
  return has_suffix(lowercase_path, ".fastq") ||
         has_suffix(lowercase_path, ".fq");
}

auto is_fasta_extension(const std::string &path) -> bool {
  const std::string lowercase_path = to_ascii_lowercase(path);
  return has_suffix(lowercase_path, ".fasta") ||
         has_suffix(lowercase_path, ".fa") ||
         has_suffix(lowercase_path, ".fna");
}

auto detect_input_format_from_extension(const std::string &input_path,
                                        bool &detected) -> input_record_format {
  const std::string normalized_path = strip_gzip_suffix(input_path);
  if (is_fastq_extension(normalized_path)) {
    detected = true;
    return input_record_format::fastq;
  }
  if (is_fasta_extension(normalized_path)) {
    detected = true;
    return input_record_format::fasta;
  }

  detected = false;
  return input_record_format::fastq;
}

auto detect_input_format_from_content(const std::string &input_path,
                                      bool &detected) -> input_record_format {
  std::ifstream plain_stream;
  std::istream *input_stream = nullptr;
  std::unique_ptr<gzip_istream> gzip_stream;
  const bool gzip_enabled = is_gzip_input_path(input_path);
  if (gzip_enabled) {
    gzip_stream = std::make_unique<gzip_istream>(input_path);
    input_stream = gzip_stream.get();
  } else {
    plain_stream.open(input_path);
    input_stream = &plain_stream;
  }
  if (input_stream == nullptr || !(*input_stream)) {
    throw std::runtime_error("Error opening input file: " + input_path);
  }

  std::vector<std::string> non_empty_lines;
  std::string line;
  while (non_empty_lines.size() < 3 && std::getline(*input_stream, line)) {
    remove_CR_from_end(line);
    if (!line.empty()) {
      non_empty_lines.push_back(line);
    }
  }

  if (!non_empty_lines.empty()) {
    detected = true;
    const char first_marker = non_empty_lines.at(0).at(0);
    if (first_marker == '>') {
      return input_record_format::fasta;
    }
    if (first_marker != '@') {
      throw std::runtime_error(
          "Unable to detect whether input is FASTA or FASTQ: " + input_path);
    }

    // '@' strongly indicates FASTQ. Fewer than 3 lines is truncated/ambiguous;
    // do not silently classify as FASTA (that would drop qualities).
    if (non_empty_lines.size() < 3) {
      throw std::runtime_error(
          "Unable to detect whether input is FASTA or FASTQ (truncated or "
          "incomplete '@' record): " +
          input_path);
    }

    if (!non_empty_lines.at(2).empty() && non_empty_lines.at(2).at(0) == '+') {
      return input_record_format::fastq;
    }

    return input_record_format::fasta;
  }

  detected = false;
  return input_record_format::fastq;
}

auto input_format_name(const input_record_format format) -> const char * {
  return format == input_record_format::fasta ? "FASTA" : "FASTQ";
}

auto detect_input_format(const std::string &input_path) -> input_record_format {
  bool detected_from_extension = false;
  const input_record_format extension_format =
      detect_input_format_from_extension(input_path, detected_from_extension);
  if (detected_from_extension) {
    return extension_format;
  }

  bool detected_from_content = false;
  const input_record_format content_format =
      detect_input_format_from_content(input_path, detected_from_content);
  if (detected_from_content) {
    return content_format;
  }

  throw std::runtime_error("Unable to detect input format for empty file: " +
                           input_path);
}

auto resolve_compression_io(const string_list &input_paths,
                            const string_list &output_paths)
    -> compression_io_config {
  compression_io_config io_config;

  switch (input_paths.size()) {
  case 0:
    throw std::runtime_error("No input file specified");
  case 1:
    io_config.paired_end = false;
    io_config.input_path_1 = input_paths.at(0);
    break;
  case 2:
    io_config.paired_end = true;
    io_config.input_path_1 = input_paths.at(0);
    io_config.input_path_2 = input_paths.at(1);
    break;
  default:
    throw std::runtime_error("Too many (>2) input files specified");
  }

  if (output_paths.empty()) {
    io_config.archive_path = default_archive_name_from_input(input_paths.at(0));
  } else if (output_paths.size() == 1) {
    io_config.archive_path = output_paths.at(0);
  } else {
    throw std::runtime_error("Number of output files not equal to 1");
  }

  SPRING_LOG_DEBUG("Resolved compression I/O: paired_end=" +
                   std::string(io_config.paired_end ? "true" : "false") +
                   ", input1=" + io_config.input_path_1 +
                   (io_config.paired_end
                        ? (", input2=" + io_config.input_path_2)
                        : std::string()) +
                   ", archive=" + io_config.archive_path);
  return io_config;
}

void configure_quality_options(compression_params &compression_params,
                               const string_list &quality_options) {
  if (quality_options.empty() || quality_options.at(0) == "lossless") {
    if (quality_options.size() > 1) {
      throw std::runtime_error(
          "Quality mode lossless does not take additional arguments.");
    }
    compression_params.quality.ill_bin_flag = false;
    compression_params.quality.bin_thr_flag = false;
    SPRING_LOG_DEBUG("Quality mode set to lossless.");
    return;
  }

  if (quality_options.at(0) == "qvz") {
    throw std::runtime_error(
        "QVZ lossy compression is no longer supported. Use ill_bin or binary "
        "quality modes instead.");
  }

  if (quality_options.at(0) == "ill_bin") {
    if (quality_options.size() > 1) {
      throw std::runtime_error(
          "Quality mode ill_bin does not take additional arguments.");
    }
    compression_params.quality.ill_bin_flag = true;
    compression_params.quality.bin_thr_flag = false;
    SPRING_LOG_DEBUG("Quality mode set to ill_bin.");
    return;
  }

  if (quality_options.at(0) == "binary") {
    if (quality_options.size() != 4) {
      throw std::runtime_error(
          "Quality mode binary requires exactly three integers: thr high low.");
    }

    compression_params.quality.bin_thr_thr = parse_int_or_throw(
        quality_options.at(1), "Invalid binary quality threshold.");
    compression_params.quality.bin_thr_high = parse_int_or_throw(
        quality_options.at(2), "Invalid binary high quality value.");
    compression_params.quality.bin_thr_low = parse_int_or_throw(
        quality_options.at(3), "Invalid binary low quality value.");
    if (compression_params.quality.bin_thr_thr > kMaxQualityScore ||
        compression_params.quality.bin_thr_high > kMaxQualityScore ||
        compression_params.quality.bin_thr_low > kMaxQualityScore) {
      throw std::runtime_error(
          "Binary quality options must be in the range [0, 94].");
    }
    if (compression_params.quality.bin_thr_high <
            compression_params.quality.bin_thr_thr ||
        compression_params.quality.bin_thr_low >
            compression_params.quality.bin_thr_thr ||
        compression_params.quality.bin_thr_high <
            compression_params.quality.bin_thr_low) {
      throw std::runtime_error("Options do not satisfy low <= thr <= high.");
    }

    compression_params.quality.ill_bin_flag = false;
    compression_params.quality.bin_thr_flag = true;
    SPRING_LOG_DEBUG(
        "Quality mode set to binary (thr=" +
        std::to_string(compression_params.quality.bin_thr_thr) +
        ", high=" + std::to_string(compression_params.quality.bin_thr_high) +
        ", low=" + std::to_string(compression_params.quality.bin_thr_low) +
        ").");
    return;
  }

  throw std::runtime_error("Invalid quality options.");
}

void print_compressed_stream_sizes(
    const std::unordered_map<std::string, std::string> &archive_members) {
  uint64_t size_read = 0;
  uint64_t size_quality = 0;
  uint64_t size_id = 0;
  for (const auto &[name, contents] : archive_members) {
    if (name == "cp.bin") {
      continue;
    }
    if (name.starts_with("quality") || name.starts_with("qv")) {
      size_quality += contents.size();
    } else if (name.starts_with("id")) {
      size_id += contents.size();
    } else {
      size_read += contents.size();
    }
  }

  SPRING_LOG_INFO("Compressed read bytes: " +
                  format_uint_with_commas(size_read));
  if (size_quality != 0) {
    SPRING_LOG_INFO("Compressed quality bytes: " +
                    format_uint_with_commas(size_quality));
  }
  if (size_id != 0) {
    SPRING_LOG_INFO("Compressed ID bytes: " + format_uint_with_commas(size_id));
  }
}

void print_compressed_stream_sizes_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths) {
  uint64_t size_read = 0;
  uint64_t size_quality = 0;
  uint64_t size_id = 0;
  for (const auto &[name, disk_path] : archive_member_paths) {
    if (name == "cp.bin") {
      continue;
    }

    std::error_code file_ec;
    const uint64_t member_size = std::filesystem::file_size(disk_path, file_ec);
    if (file_ec) {
      throw std::runtime_error("Failed to stat staged archive member '" +
                               disk_path + "': " + file_ec.message());
    }

    if (name.starts_with("quality") || name.starts_with("qv")) {
      size_quality += member_size;
    } else if (name.starts_with("id")) {
      size_id += member_size;
    } else {
      size_read += member_size;
    }
  }

  SPRING_LOG_INFO("Compressed read bytes: " +
                  format_uint_with_commas(size_read));
  if (size_quality != 0) {
    SPRING_LOG_INFO("Compressed quality bytes: " +
                    format_uint_with_commas(size_quality));
  }
  if (size_id != 0) {
    SPRING_LOG_INFO("Compressed ID bytes: " + format_uint_with_commas(size_id));
  }
}

void merge_archive_members(
    std::unordered_map<std::string, std::string> &archive_members,
    std::unordered_map<std::string, std::string> new_members) {
  for (auto &entry : new_members) {
    archive_members.insert_or_assign(entry.first, std::move(entry.second));
  }
}

auto serialize_compression_params(const compression_params &cp) -> std::string {
  std::ostringstream output(std::ios::binary);
  write_compression_params(output, cp);
  return output.str();
}

auto build_archive_decompression_plan(const compression_params &cp)
    -> archive_decompression_plan {
  archive_decompression_plan plan;
  plan.archive_format_version = cp.read_info.archive_format_version;
  plan.compressor_version = cp.read_info.compressor_version;
  plan.archive_version =
      parse_archive_semantic_version(plan.compressor_version);
  plan.is_legacy_spring = cp.read_info.legacy_spring;
  plan.is_v1_0_0_rc1 =
      cp.read_info.archive_format_version == LEGACY_ARCHIVE_FORMAT_VERSION &&
      !cp.read_info.legacy_spring;
  validate_supported_archive_decompression_version(cp, plan.archive_version);
  return plan;
}

auto archive_decompression_route_name(
    const archive_decompression_plan &decompression_plan) -> std::string {
  if (decompression_plan.is_legacy_spring) {
    return std::string(kLegacySpringVersion);
  }

  if (!decompression_plan.compressor_version.empty()) {
    return decompression_plan.compressor_version;
  }

  if (decompression_plan.is_v1_0_0_rc1) {
    return std::string(kRc1ArchiveVersion);
  }

  return std::string(kRc1ArchiveVersion);
}

void execute_archive_decompression_plan(
    const decompression_archive_artifact &artifact, DecompressionSink &sink,
    const compression_params &cp,
    const archive_decompression_plan &decompression_plan,
    const int decoding_thread_count) {
  ensure_archive_decompression_plan_supported(decompression_plan);
  load_text_formats(artifact, sink, cp);

  if (decompression_plan.is_legacy_spring || decompression_plan.is_v1_0_0_rc1 ||
      is_supported_archive_decompression_version(
          decompression_plan.archive_version)) {
    if (cp.encoding.long_flag) {
      decompress_long(artifact, sink, cp, decoding_thread_count);
    } else {
      decompress_short(artifact, sink, cp, decoding_thread_count);
    }
    return;
  }

  throw std::runtime_error(
      "Unsupported archive decompression route: " +
      archive_decompression_route_name(decompression_plan));
}

auto build_archive_sources(
    const std::unordered_map<std::string, std::string> &archive_members)
    -> std::vector<tar_archive_source> {
  std::vector<tar_archive_source> sources;
  sources.reserve(archive_members.size());
  for (const auto &[archive_path, contents] : archive_members) {
    sources.push_back({
        .archive_path = archive_path,
        .disk_path = std::string(),
        .contents = contents,
        .from_memory = true,
    });
  }
  // unordered_map iteration order is not part of the C++ contract; sort so
  // tar member order is bit-stable across runs and standard libraries.
  std::ranges::sort(sources,
                    [](const tar_archive_source &left,
                       const tar_archive_source &right) -> bool {
                      return left.archive_path < right.archive_path;
                    });
  return sources;
}

auto build_archive_sources_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths)
    -> std::vector<tar_archive_source> {
  std::vector<tar_archive_source> sources;
  sources.reserve(archive_member_paths.size());
  for (const auto &[archive_path, disk_path] : archive_member_paths) {
    sources.push_back({
        .archive_path = archive_path,
        .disk_path = disk_path,
        .contents = std::string(),
        .from_memory = false,
    });
  }
  std::ranges::sort(sources,
                    [](const tar_archive_source &left,
                       const tar_archive_source &right) -> bool {
                      return left.archive_path < right.archive_path;
                    });
  return sources;
}

auto apply_generated_decompress_output_name(std::string path,
                                            const bool was_gzipped,
                                            const bool unzip_flag)
    -> std::string {
  if (unzip_flag) {
    return strip_gzip_suffix(path);
  }
  if (was_gzipped && !path_has_gzip_suffix(path)) {
    path += ".gz";
  }
  return path;
}

auto resolve_decompression_io(
    const string_list &input_paths, const string_list &output_paths,
    const bool paired_end, const bool stream1_was_gzipped,
    const bool stream2_was_gzipped, const bool unzip_flag,
    const std::string &original_filename_1,
    const std::string &original_filename_2, const bool fasta_mode)
    -> decompression_io_config {
  if (input_paths.size() != 1) {
    throw std::runtime_error("Number of input files not equal to 1");
  }

  decompression_io_config io_config;
  io_config.archive_path = input_paths.at(0);

  std::filesystem::path base =
      std::filesystem::path(input_paths.at(0)).filename();
  if (base.extension() == ".sp") {
    base.replace_extension("");
  }
  const std::string base_name = base.string();
  const std::string default_ext = fasta_mode ? ".fasta" : ".fastq";

  auto const stored_basename = [](const std::string &stored) -> std::string {
    if (stored.empty()) {
      return {};
    }
    return std::filesystem::path(stored).filename().string();
  };

  // Generated names (no -o, or a single paired prefix) restore gzip suffixes
  // from archive metadata. Fully explicit paths keep the caller's spelling.
  const bool generated_names =
      output_paths.empty() || (paired_end && output_paths.size() == 1);

  if (output_paths.empty()) {
    const std::string orig1 = stored_basename(original_filename_1);
    const std::string orig2 = stored_basename(original_filename_2);
    if (paired_end) {
      io_config.output_path_1 = !orig1.empty() ? orig1 : (base_name + ".R1");
      io_config.output_path_2 = !orig2.empty() ? orig2 : (base_name + ".R2");
      // Mates that were compressed from same-named files in different
      // directories would otherwise collide; give them role suffixes.
      if (normalized_path_key(io_config.output_path_1) ==
          normalized_path_key(io_config.output_path_2)) {
        io_config.output_path_1 =
            append_group_role_suffix(io_config.output_path_1, "R1");
        io_config.output_path_2 =
            append_group_role_suffix(io_config.output_path_2, "R2");
      }
    } else {
      io_config.output_path_1 =
          !orig1.empty() ? orig1 : (base_name + default_ext);
    }
  } else if (output_paths.size() == 1) {
    if (paired_end) {
      io_config.output_path_1 = output_paths.at(0) + ".R1";
      io_config.output_path_2 = output_paths.at(0) + ".R2";
    } else {
      io_config.output_path_1 = output_paths.at(0);
    }
  } else if (paired_end && output_paths.size() == 2) {
    io_config.output_path_1 = output_paths.at(0);
    io_config.output_path_2 = output_paths.at(1);
  } else {
    throw std::runtime_error("Invalid number of decompression output files.");
  }

  if (generated_names) {
    io_config.output_path_1 = apply_generated_decompress_output_name(
        io_config.output_path_1, stream1_was_gzipped, unzip_flag);
    if (paired_end) {
      io_config.output_path_2 = apply_generated_decompress_output_name(
          io_config.output_path_2, stream2_was_gzipped, unzip_flag);
    }
  }

  SPRING_LOG_DEBUG(
      "Resolved decompression I/O: archive=" + io_config.archive_path +
      ", output1=" + io_config.output_path_1 +
      (paired_end ? (", output2=" + io_config.output_path_2) : std::string()) +
      ", unzip=" + std::string(unzip_flag ? "true" : "false"));
  return io_config;
}

} // namespace spring
