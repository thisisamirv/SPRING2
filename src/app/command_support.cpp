// Implements shared archive and path helpers used by application workflows.

#include "app/command_internal.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "fs_utils.h"
#include "progress.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace spring {

auto default_archive_name_from_input(const std::string &input_path)
    -> std::string {
  std::filesystem::path input_name =
      std::filesystem::path(input_path).filename();
  bool changed = true;
  bool stripped_known_extension = false;
  while (changed) {
    changed = false;
    const std::string ext = input_name.extension().string();
    constexpr std::array<std::string_view, 9> extensions{
        ".gz",    ".fastq", ".fq",    ".fasta", ".fa",
        ".FASTQ", ".FQ",    ".FASTA", ".FA",
    };
    if (std::ranges::any_of(
            extensions, [&](std::string_view value) { return ext == value; })) {
      input_name.replace_extension("");
      changed = true;
      stripped_known_extension = true;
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
  std::ranges::transform(key, key.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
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
    if (std::ranges::any_of(checked_outputs, [&](const auto &previous) {
          return paths_refer_to_same_file(previous, output_path);
        })) {
      throw std::runtime_error("Output paths must be distinct.");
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
  // Textual comparison misses hard links and symlinks to an input, which the
  // archive writer would otherwise truncate.
  if (std::ranges::any_of(input_paths, [&](const auto &input_path) {
        return normalized_path_key(input_path) == archive_key ||
               paths_refer_to_same_file(input_path, archive_path);
      })) {
    throw std::runtime_error(
        "Output archive path must not overwrite an input file.");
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
  verify_read3_alias_binding(manifest, cp, require_digests);
}

void verify_read3_alias_binding(const bundle_manifest &manifest,
                                const compression_params &cp,
                                const bool require_digests) {
  if (!manifest.has_r3 || manifest.read3_alias_source.empty()) {
    return;
  }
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

void print_step_summary(const char *step_name,
                        const clock_type::time_point &step_start,
                        const clock_type::time_point &step_end) {
  spring::Logger::log_info_lazy(
      [&]() -> decltype(auto) { return (std::string(step_name) + " done!"); });
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Time for this step: " +
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                               step_end - step_start)
                               .count()) +
            " s");
  });
}

} // namespace spring
