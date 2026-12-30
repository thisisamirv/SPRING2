#include "app/command_internal.h"
#include "bundle_manifest.h"
#include "command_api.h"
#include "fs_utils.h"
#include "params.h"
#include "progress.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace spring {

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

} // namespace

auto gzip_output_compression_level(
    const compression_params::GzipMetadata::Stream &stream,
    const int default_level) -> int {
  if (stream.xfl == 2) {
    constexpr int kMaxProfileCompressionLevel = 8;
    return kMaxProfileCompressionLevel;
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

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Resolved decompression I/O: archive=" + io_config.archive_path +
            ", output1=" + io_config.output_path_1 +
            (paired_end ? (", output2=" + io_config.output_path_2)
                        : std::string()) +
            ", unzip=" + std::string(unzip_flag ? "true" : "false"));
  });
  return io_config;
}

} // namespace spring
