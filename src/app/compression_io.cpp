#include "app/command_internal.h"
#include "command_api.h"
#include "fs_utils.h"
#include "io_utils.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <istream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace spring {

namespace {

constexpr unsigned kMaxQualityScore = 94;

} // namespace

auto to_ascii_lowercase(std::string value) -> std::string {
  std::ranges::transform(value, value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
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
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return "Preparing compression inputs for direct streaming.";
  });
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

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Resolved compression I/O: paired_end=" +
            std::string(io_config.paired_end ? "true" : "false") +
            ", input1=" + io_config.input_path_1 +
            (io_config.paired_end ? (", input2=" + io_config.input_path_2)
                                  : std::string()) +
            ", archive=" + io_config.archive_path);
  });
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
    spring::Logger::log_debug_lazy(
        [&]() -> decltype(auto) { return "Quality mode set to lossless."; });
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
    spring::Logger::log_debug_lazy(
        [&]() -> decltype(auto) { return "Quality mode set to ill_bin."; });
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
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return (
          "Quality mode set to binary (thr=" +
          std::to_string(compression_params.quality.bin_thr_thr) +
          ", high=" + std::to_string(compression_params.quality.bin_thr_high) +
          ", low=" + std::to_string(compression_params.quality.bin_thr_low) +
          ").");
    });
    return;
  }

  throw std::runtime_error("Invalid quality options.");
}

} // namespace spring
