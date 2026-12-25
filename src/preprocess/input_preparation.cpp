// pipeline TUs enable-all remainder Normalizes input FASTQ/FASTA records into
// Spring's temporary block files and side streams before reordering, encoding,
// and archive assembly.

#include "input_preparation.h"
#include "assay_atac.h"
#include "assay_rna.h"
#include "assay_sc_atac.h"
#include "assay_sc_rna.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "fs_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "params.h"
#include "parse_utils.h"
#include "preprocess_artifacts.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include "resource/memory_budget.h"
#include "rna_segment_dictionary.h"
#include "rna_tail_sparse.h"
#include "stream_modes.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <ios>
#include <iosfwd>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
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
constexpr uint32_t kInterruptionCheckMask = 0xfffU;

template <typename T>
auto thread_block_data(std::span<T> items, uint64_t thread_id,
                       uint32_t reads_per_block) -> T * {
  const auto offset = static_cast<std::size_t>(thread_id) *
                      static_cast<std::size_t>(reads_per_block);
  return items.subspan(offset).data();
}

template <typename T, std::size_t Extent>
auto c_at(std::span<T, Extent> items, std::size_t index) -> T & {
  return at(items, index);
}

void append_preprocess_file(const std::filesystem::path &path,
                            const std::string &bytes) {
  if (bytes.empty()) {
    return;
  }
  std::error_code create_ec;
  std::filesystem::create_directories(path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create preprocessing directory '" +
                             path.parent_path().string() +
                             "': " + create_ec.message());
  }
  std::ofstream output(path, spring::binary_open_mode(std::ios::app));
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             path.string() + "'.");
  }
  write_disk_bytes(output, path, bytes);
}

void write_preprocess_file(const std::filesystem::path &path,
                           const std::string &bytes) {
  std::error_code create_ec;
  std::filesystem::create_directories(path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create preprocessing directory '" +
                             path.parent_path().string() +
                             "': " + create_ec.message());
  }
  std::ofstream output(path, spring::binary_open_mode());
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             path.string() + "'.");
  }
  write_disk_bytes(output, path, bytes);
}

auto read_preprocess_file(const std::filesystem::path &path) -> std::string {
  const std::ifstream input(path, spring::binary_open_mode());
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             path.string() + "'.");
  }
  std::ostringstream contents(std::ios::binary);
  contents << input.rdbuf();
  if (input.bad()) {
    throw std::runtime_error("Failed to read preprocessing artifact '" +
                             path.string() + "'.");
  }
  return contents.str();
}

void append_preprocess_file(const std::filesystem::path &path,
                            const std::vector<uint32_t> &values) {
  if (values.empty()) {
    return;
  }
  std::error_code create_ec;
  std::filesystem::create_directories(path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create preprocessing directory '" +
                             path.parent_path().string() +
                             "': " + create_ec.message());
  }
  std::ofstream output(path, spring::binary_open_mode(std::ios::app));
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             path.string() + "'.");
  }
  const std::string_view bytes(spring::byte_ptr(values.data()),
                               values.size() * sizeof(uint32_t));
  write_disk_bytes(output, path, bytes);
}

void append_preprocess_file_contents(
    const std::filesystem::path &source, std::ofstream &destination,
    const std::filesystem::path &destination_path) {
  std::ifstream input(source, spring::binary_open_mode());
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             source.string() + "'.");
  }
  std::array<char, 1U << 16U> buffer{};
  while (input) {
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const std::streamsize count = input.gcount();
    if (count > 0) {
      write_disk_bytes(destination, destination_path,
                       {buffer.data(), static_cast<std::size_t>(count)});
    }
  }
  if (input.bad()) {
    throw std::runtime_error("Failed to read preprocessing artifact '" +
                             source.string() + "'.");
  }
}

void copy_preprocess_file_to_archive_member(
    const std::filesystem::path &source, const std::string &archive_path,
    const std::filesystem::path &archive_members_dir) {
  const std::filesystem::path destination =
      resolve_archive_entry_disk_path(archive_members_dir, archive_path);
  std::error_code create_ec;
  std::filesystem::create_directories(destination.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error(
        "Failed to create preprocessing archive-member directory '" +
        destination.parent_path().string() + "': " + create_ec.message());
  }
  std::ofstream output(destination, spring::binary_open_mode());
  if (!output.is_open()) {
    throw std::runtime_error("Failed to create preprocessing archive member '" +
                             destination.string() + "'.");
  }
  append_preprocess_file_contents(source, output, destination);
}

void append_adjusted_preprocess_order(
    const std::filesystem::path &source, std::ofstream &destination,
    const std::filesystem::path &destination_path, const uint32_t offset) {
  std::ifstream input(source, spring::binary_open_mode());
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open preprocessing artifact '" +
                             source.string() + "'.");
  }
  BufferedDiskWriter buffered_output(destination, destination_path);
  uint32_t read_count = 0;
  uint32_t value = 0;
  while (input.read(spring::byte_ptr(&value), sizeof(value))) {
    if ((read_count & kInterruptionCheckMask) == 0) {
      throw_if_interrupted();
    }
    if (value > std::numeric_limits<uint32_t>::max() - offset) {
      throw std::runtime_error(
          "N-read order overflow while merging paired-end mates.");
    }
    value += offset;
    buffered_output.write({spring::byte_ptr(&value), sizeof(value)});
    ++read_count;
  }
  if (input.bad() || input.gcount() != 0) {
    throw std::runtime_error("Truncated N-read order preprocessing artifact.");
  }
  buffered_output.flush();
}

auto has_non_acgtn_symbol(const std::string &read) -> bool {
  // Short-read packing stores only upper-case ACGTN and does not keep case,
  // so anything else (lower-case bases, spaces, IUPAC) must use the lossless
  // long-read path.
  return std::ranges::any_of(read, [](char base) -> bool {
    if (base == '\r' || base == '\n') {
      return false;
    }
    return base != 'A' && base != 'C' && base != 'G' && base != 'T' &&
           base != 'N';
  });
}

// Tells the user about input forms the archive restores in a normalised way
// (record content and digests are unaffected).
void report_input_format_notes(const input_detection_summary &summary,
                               const bool paired_end) {
  bool nonstandard_plus = false;
  bool mixed_line_endings = false;
  bool missing_final_newline = false;
  bool trailing_blank_line = false;
  for (std::size_t stream_index = 0; stream_index < (paired_end ? 2U : 1U);
       ++stream_index) {
    const fastq_format_notes &notes = summary.format_notes.at(stream_index);
    nonstandard_plus = nonstandard_plus || notes.nonstandard_plus;
    mixed_line_endings =
        mixed_line_endings || (notes.saw_crlf_line && notes.saw_lf_line);
    missing_final_newline =
        missing_final_newline || notes.missing_final_newline;
    trailing_blank_line = trailing_blank_line || notes.trailing_blank_line;
  }
  if (trailing_blank_line) {
    std::cerr << "Warning: the input ends with an empty line; decompressed "
                 "output omits it.\n";
  }
  if (nonstandard_plus) {
    std::cerr << "Warning: the '+' lines are not all a bare '+' or a copy of "
                 "the read ID; decompressed FASTQ uses the form of the first "
                 "record for every record.\n";
  }
  if (mixed_line_endings) {
    std::cerr << "Warning: the input mixes LF and CRLF line endings; "
                 "decompressed output uses CRLF for every line.\n";
  }
  if (missing_final_newline) {
    std::cerr << "Warning: the input does not end with a newline; "
                 "decompressed output ends with one.\n";
  }
}

struct preprocess_paths {
  std::array<std::string, 2> input_paths;
  std::array<std::string, 2> id_output_paths;
  std::array<std::string, 2> quality_output_paths;
  std::array<std::string, 2> read_block_paths;
  std::array<std::string, 2> read_length_paths;
  std::array<std::string, 2> fasta_layout_paths;
};

auto block_file_path(const std::string &base_path, const uint32_t block_num)
    -> std::string {
  return base_path + "." + std::to_string(block_num);
}

auto compressed_block_file_path(const std::string &base_path,
                                const uint32_t block_num) -> std::string {
  return block_file_path(base_path, block_num) + ".bsc";
}

auto block_count(const uint64_t num_reads, const uint32_t num_reads_per_block)
    -> uint32_t {
  if (num_reads == 0) {
    return 0;
  }
  return static_cast<uint32_t>(1 + ((num_reads - 1) / num_reads_per_block));
}

void open_input_stream(std::ifstream &file_stream, std::istream *&input_stream,
                       std::unique_ptr<gzip_istream> &gzip_stream,
                       const std::string &path, const bool gzip_enabled) {
  if (gzip_enabled) {
    gzip_stream = std::make_unique<gzip_istream>(path);
    input_stream = gzip_stream.get();
    return;
  }

  file_stream.open(path, std::ios::binary);
  input_stream = &file_stream;
  gzip_stream.reset();
}

void reset_input_stream(std::ifstream &file_stream, std::istream *&input_stream,
                        std::unique_ptr<gzip_istream> &gzip_stream,
                        const std::string &path, const bool gzip_enabled) {
  if (gzip_enabled) {
    file_stream.close();
    gzip_stream.reset();
    input_stream = nullptr;
    open_input_stream(file_stream, input_stream, gzip_stream, path, true);
    return;
  }

  input_stream->clear();
  input_stream->seekg(0);
  if (!*input_stream) {
    throw std::runtime_error("Failed to rewind compression input stream.");
  }
}

void close_input_stream(std::ifstream &file_stream, std::istream *&input_stream,
                        std::unique_ptr<gzip_istream> &gzip_stream,
                        const bool gzip_enabled) {
  if (gzip_enabled) {
    gzip_stream.reset();
    input_stream = nullptr;
  }
  if (file_stream.is_open()) {
    file_stream.close();
  }
}

auto build_preprocess_paths(const std::string &input_path_1,
                            const std::string &input_path_2)
    -> preprocess_paths {
  static constexpr std::string_view kInMemoryBaseDir = "in-memory";
  preprocess_paths paths;
  paths.input_paths = {input_path_1, input_path_2};
  paths.id_output_paths = {
      std::string(kInMemoryBaseDir) + "/id_1",
      std::string(kInMemoryBaseDir) + "/id_2",
  };
  paths.quality_output_paths = {
      std::string(kInMemoryBaseDir) + "/quality_1",
      std::string(kInMemoryBaseDir) + "/quality_2",
  };
  paths.read_block_paths = {
      std::string(kInMemoryBaseDir) + "/read_1",
      std::string(kInMemoryBaseDir) + "/read_2",
  };
  paths.read_length_paths = {
      std::string(kInMemoryBaseDir) + "/readlength_1",
      std::string(kInMemoryBaseDir) + "/readlength_2",
  };
  paths.fasta_layout_paths = {
      std::string(kInMemoryBaseDir) + "/fasta_layout_1",
      std::string(kInMemoryBaseDir) + "/fasta_layout_2",
  };
  return paths;
}

auto reads_for_thread_step(const uint32_t reads_in_step,
                           const uint32_t num_reads_per_block,
                           const uint64_t thread_id) -> uint32_t {
  const uint64_t begin = thread_id * static_cast<uint64_t>(num_reads_per_block);
  if (begin >= reads_in_step) {
    return 0;
  }
  const uint64_t end = std::min<uint64_t>(
      reads_in_step, begin + static_cast<uint64_t>(num_reads_per_block));
  return static_cast<uint32_t>(end - begin);
}

void open_preprocess_streams(
    std::array<std::ifstream, 2> &input_files,
    std::array<std::istream *, 2> &input_streams,
    std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    std::array<std::unique_ptr<std::istringstream>, 2> &memory_streams,
    const preprocess_paths &paths, const compression_params &compression_params,
    const std::array<bool, 2> &gzip_enabled,
    const std::vector<std::string> *memory_inputs) {
  for (int stream_index = 0; stream_index < 2; stream_index++) {
    if (stream_index == 1 && !compression_params.encoding.paired_end) {
      continue;
    }

    if (memory_inputs != nullptr) {
      memory_streams.at(stream_index) = std::make_unique<std::istringstream>(
          memory_inputs->at(static_cast<size_t>(stream_index)), std::ios::in);
      input_streams.at(stream_index) = memory_streams.at(stream_index).get();
    } else {
      open_input_stream(
          input_files.at(stream_index), input_streams.at(stream_index),
          gzip_streams.at(stream_index), paths.input_paths.at(stream_index),
          gzip_enabled.at(stream_index));
    }
  }
}

void close_preprocess_streams(
    std::array<std::ifstream, 2> &input_files,
    std::array<std::istream *, 2> &input_streams,
    std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    const compression_params &compression_params,
    const std::array<bool, 2> &gzip_enabled) {
  for (int stream_index = 0; stream_index < 2; stream_index++) {
    if (stream_index == 1 && !compression_params.encoding.paired_end) {
      continue;
    }

    close_input_stream(
        input_files.at(stream_index), input_streams.at(stream_index),
        gzip_streams.at(stream_index), gzip_enabled.at(stream_index));
  }
}

// Detect whether the FASTQ uses "+ID" format or just "+" for quality headers.
// Checks the first FASTQ record and returns true if the plus line contains
// anything beyond the initial '+' character.
void detect_quality_header_format(
    std::array<std::ifstream, 2> &input_files,
    std::array<std::istream *, 2> &input_streams,
    std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    const preprocess_paths &paths, const compression_params &compression_params,
    const std::array<bool, 2> &gzip_enabled,
    std::array<bool, 2> &quality_header_has_id_by_stream) {
  if (compression_params.encoding.fasta_mode) {
    quality_header_has_id_by_stream = {false, false};
    return;
  }

  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    if (stream_index == 1 && !compression_params.encoding.paired_end) {
      continue;
    }

    std::string line;
    if (!std::getline(*input_streams.at(stream_index), line) ||
        !std::getline(*input_streams.at(stream_index), line) ||
        !std::getline(*input_streams.at(stream_index), line)) {
      // Truncated first record: rewind so main ingest does not start
      // mid-record.
      reset_input_stream(
          input_files.at(stream_index), input_streams.at(stream_index),
          gzip_streams.at(stream_index), paths.input_paths.at(stream_index),
          gzip_enabled.at(stream_index));
      continue;
    }

    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }

    quality_header_has_id_by_stream.at(stream_index) = line.length() > 1;

    SPRING_LOG_DEBUG(
        "Quality header detection: stream=" + std::to_string(stream_index + 1) +
        ", plus_line_length=" + std::to_string(line.length()) + ", has_id=" +
        std::string(quality_header_has_id_by_stream.at(stream_index)
                        ? "true"
                        : "false"));

    reset_input_stream(
        input_files.at(stream_index), input_streams.at(stream_index),
        gzip_streams.at(stream_index), paths.input_paths.at(stream_index),
        gzip_enabled.at(stream_index));
  }
}

void detect_paired_id_pattern(
    std::array<std::ifstream, 2> &input_files,
    std::array<std::istream *, 2> &input_streams,
    std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    const preprocess_paths &paths, const compression_params &compression_params,
    const std::array<bool, 2> &gzip_enabled, uint8_t &paired_id_code,
    bool &paired_id_match) {
  if (!compression_params.encoding.paired_end ||
      !compression_params.encoding.preserve_id) {
    return;
  }

  std::string id_1;
  std::string id_2;
  const bool read_id_1 =
      static_cast<bool>(std::getline(*input_streams.at(0), id_1));
  const bool read_id_2 =
      static_cast<bool>(std::getline(*input_streams.at(1), id_2));
  const auto throw_if_id_io_error = [](std::istream &stream,
                                       int stream_index) -> void {
    if (stream.bad() || (!stream.eof() && stream.fail())) {
      throw std::runtime_error(
          "Failed reading paired-end ID for pattern detection (stream " +
          std::to_string(stream_index + 1) + ", I/O error, not EOF).");
    }
  };
  if (!read_id_1) {
    throw_if_id_io_error(*input_streams.at(0), 0);
  }
  if (!read_id_2) {
    throw_if_id_io_error(*input_streams.at(1), 1);
  }
  if (read_id_1 && read_id_2) {
    paired_id_code = find_id_pattern(id_1, id_2);
    paired_id_match = paired_id_code != 0;
  } else {
    paired_id_code = 0;
    paired_id_match = false;
  }

  for (int stream_index = 0; stream_index < 2; stream_index++) {
    reset_input_stream(
        input_files.at(stream_index), input_streams.at(stream_index),
        gzip_streams.at(stream_index), paths.input_paths.at(stream_index),
        gzip_enabled.at(stream_index));
  }
}

void merge_paired_n_reads(std::array<std::string, 2> &n_read_streams,
                          std::array<std::vector<uint32_t>, 2> &n_read_orders,
                          const std::array<uint64_t, 2> &num_reads) {
  n_read_streams.at(0).append(n_read_streams.at(1));
  n_read_streams.at(1).clear();

  if (num_reads.at(0) > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error(
        "Mate-1 read count exceeds uint32 range for N-read merge.");
  }
  const auto mate1_count = static_cast<uint32_t>(num_reads.at(0));
  for (uint32_t &n_read_order : n_read_orders.at(1)) {
    if (n_read_order > std::numeric_limits<uint32_t>::max() - mate1_count) {
      throw std::runtime_error(
          "N-read order overflow while merging paired-end mates.");
    }
    n_read_order += mate1_count;
  }
  n_read_orders.at(0).insert(n_read_orders.at(0).end(),
                             n_read_orders.at(1).begin(),
                             n_read_orders.at(1).end());
  n_read_orders.at(1).clear();
}

void append_n_order_bytes(std::string &output_bytes,
                          const std::vector<uint32_t> &positions) {
  const size_t old_size = output_bytes.size();
  output_bytes.resize(old_size + (positions.size() * sizeof(uint32_t)));
  if (!positions.empty()) {
    std::memcpy(std::span<char>(output_bytes).subspan(old_size).data(),
                positions.data(), positions.size() * sizeof(uint32_t));
  }
}

void remove_redundant_mate_ids(
    const preprocess_paths &paths, const compression_params &compression_params,
    const bool paired_id_match,
    std::unordered_map<std::string, std::string> &archive_members,
    const std::array<uint64_t, 2> &num_reads,
    const uint32_t num_reads_per_block) {
  if (!compression_params.encoding.paired_end || !paired_id_match) {
    return;
  }

  if (!compression_params.encoding.long_flag &&
      !compression_params.encoding.preserve_order) {
    return;
  }

  const uint32_t num_blocks = block_count(num_reads.at(0), num_reads_per_block);
  for (uint32_t block_index = 0; block_index < num_blocks; block_index++) {
    const std::string block_path =
        compression_params.encoding.long_flag
            ? compressed_block_file_path(paths.id_output_paths.at(1),
                                         block_index)
            : block_file_path(paths.id_output_paths.at(1), block_index);
    archive_members.erase(
        std::filesystem::path(block_path).filename().string());
  }
}

auto max_read_length_in_step(const std::vector<uint32_t> &read_lengths,
                             const uint32_t reads_in_step) -> uint32_t {
  if (reads_in_step == 0) {
    return 0;
  }
  return *std::max_element(
      read_lengths.begin(),
      std::next(read_lengths.begin(),
                static_cast<std::ptrdiff_t>(reads_in_step)));
}

auto input_summary_differs(const input_detection_summary &expected,
                           const input_detection_summary &observed) -> bool {
  // Line endings are not checked: they are recorded as they are read.
  return expected.max_read_length != observed.max_read_length ||
         expected.contains_non_acgtn_symbols !=
             observed.contains_non_acgtn_symbols;
}

void detect_input_properties_in_file(const std::string &path,
                                     const bool fasta_input,
                                     input_detection_summary &summary,
                                     const int stream_index) {
  std::ifstream file_stream;
  std::istream *input_stream = nullptr;
  std::unique_ptr<gzip_istream> gzip_stream;
  open_input_stream(file_stream, input_stream, gzip_stream, path,
                    path_has_gzip_suffix(path));
  if (input_stream == nullptr) {
    throw std::runtime_error("Can't open file for pre-scan: " + path);
  }

  std::string line;
  if (fasta_input) {
    uint32_t current_len = 0;
    while (std::getline(*input_stream, line)) {
      if (!line.empty() && line.back() == '\r') {
        summary.use_crlf_by_stream.at(stream_index) = true;
        line.pop_back();
      }
      if (line.empty()) {
        continue;
      }
      // Match ingest: both classic '>' FASTA and quality-less '@' headers
      // start a new record so wrapped sequences are not fused with IDs.
      if (line.at(0) == '>' || line.at(0) == '@') {
        summary.max_read_length =
            std::max(summary.max_read_length, current_len);
        current_len = 0;
      } else {
        if (!summary.contains_non_acgtn_symbols && has_non_acgtn_symbol(line)) {
          summary.contains_non_acgtn_symbols = true;
        }
        current_len += static_cast<uint32_t>(line.length());
      }
    }
    summary.max_read_length = std::max(summary.max_read_length, current_len);
    return;
  }

  while (std::getline(*input_stream, line)) {
    if (!line.empty() && line.back() == '\r') {
      summary.use_crlf_by_stream.at(stream_index) = true;
      line.pop_back();
    }
    if (!std::getline(*input_stream, line)) {
      break;
    }
    if (!line.empty() && line.back() == '\r') {
      summary.use_crlf_by_stream.at(stream_index) = true;
      line.pop_back();
    }
    if (!summary.contains_non_acgtn_symbols && has_non_acgtn_symbol(line)) {
      summary.contains_non_acgtn_symbols = true;
    }
    summary.max_read_length =
        std::max(summary.max_read_length, static_cast<uint32_t>(line.length()));

    if (std::getline(*input_stream, line) && !line.empty() &&
        line.back() == '\r') {
      summary.use_crlf_by_stream.at(stream_index) = true;
    }
    if (std::getline(*input_stream, line) && !line.empty() &&
        line.back() == '\r') {
      summary.use_crlf_by_stream.at(stream_index) = true;
    }
  }

  close_input_stream(file_stream, input_stream, gzip_stream,
                     path_has_gzip_suffix(path));
}

} // namespace

namespace {

auto copy_input_detection_summary(const input_detection_summary &summary)
    -> input_detection_summary {
  return summary;
}
} // namespace

preprocess_retry_exception::preprocess_retry_exception(
    const input_detection_summary &summary)
    : std::runtime_error(
          "Input properties changed during preprocessing; retry required."),
      updated_summary_(copy_input_detection_summary(summary)) {}

auto detect_input_properties(const std::string &infile_1,
                             const std::string &infile_2, const bool paired_end,
                             const bool fasta_input)
    -> input_detection_summary {
  SPRING_LOG_INFO("Auto-detecting read lengths and line endings ...");
  input_detection_summary summary;
  detect_input_properties_in_file(infile_1, fasta_input, summary, 0);
  if (paired_end) {
    detect_input_properties_in_file(infile_2, fasta_input, summary, 1);
  }
  return summary;
}

namespace {

struct prep_state {
  compression_params *cp;
  const preprocess_paths *paths;
  const bool *fasta_input;
  ProgressBar *progress;
  const input_detection_summary *expected_summary;
  preprocess_artifact *output_artifact;
  const std::array<bool, 2> *input_gzip_enabled;
  std::array<std::ifstream, 2> *input_files;
  std::array<std::istream *, 2> *input_streams;
  std::array<std::unique_ptr<gzip_istream>, 2> *gzip_streams;
  std::array<std::string, 2> *n_read_streams;
  std::array<std::vector<uint32_t>, 2> *n_read_orders;
  const bool *apply_poly_at;
  const bool *sc_atac_assay;
  const bool *maybe_apply_atac_adapter_strip;
  AtacAdapterStripSample *atac_adapter_strip_sample;
  bool *atac_adapter_strip_active;
  std::array<uint32_t, 2> *atac_adapter_unrecorded_reads;
  const bool *apply_cb_strip;
  const bool *maybe_strip_grouped_index_id_suffix;
  const bool *defer_stream0_id_write_for_index_suffix;
  bool *grouped_index_id_suffix_strip_active;
  std::vector<std::string> *index_id_strip_i1_seqs;
  bool *index_id_unstripped_colon_seen;
  uint32_t *deferred_stream0_id_reads_in_step;
  std::string *cb_seq_bytes;
  std::string *cb_qual_bytes;
  const uint64_t *total_input_bytes;
  uint32_t *max_readlen;
  input_detection_summary *observed_summary;
  std::array<uint64_t, 2> *num_reads;
  std::array<uint64_t, 2> *num_reads_clean;
  uint32_t *num_reads_per_block;
  uint8_t *paired_id_code;
  bool *paired_id_match;
  std::array<char, 256> *quality_binning_table;
  std::array<bool, 2> *quality_header_has_id_by_stream;
  uint64_t *num_reads_per_step;
  std::vector<std::string> *read_array;
  std::vector<std::string> *id_array_1;
  std::vector<std::string> *id_array_2;
  std::vector<std::string> *quality_array;
  std::vector<uint8_t> *read_contains_N_array;
  std::vector<uint32_t> *read_lengths_array;
  std::vector<uint8_t> *paired_id_match_array;
  std::vector<short_read_thread_buffers> *short_read_buffers;
  std::string *quality_chunk;
  std::string *id_chunk;
  const std::filesystem::path *disk_artifact_dir;
};

struct stream_step_data {
  uint32_t reads_in_step = 0;
  std::string *id_array = nullptr;
  FastaLineSegments fasta_line_segments;
  std::vector<uint16_t> step_tail_info;
  std::vector<rna_long_tail> long_tail_info;
  std::vector<uint8_t> step_atac_adapter_info;
};

struct input_growth_request {
  std::size_t required;
  int stream_index;
};

auto grow_input_buffers(const prep_state &state,
                        const input_growth_request &request) -> void {
  const std::size_t required = request.required;
  const int stream_index = request.stream_index;
  auto &reads = *state.read_array;
  if (reads.size() < required) {
    const auto max_size = static_cast<std::size_t>(*state.num_reads_per_step);
    const auto doubled =
        reads.size() > max_size / 2 ? max_size : reads.size() * 2;
    const auto new_size = std::max(required, doubled);
    reads.resize(new_size);
    if (!*state.fasta_input) {
      state.quality_array->resize(new_size);
    }
    state.read_contains_N_array->resize(new_size);
    state.read_lengths_array->resize(new_size);
  }
  // Only this stream's ID vector: the other one may still be in use by the
  // step being encoded while this block is prefetched. ID vectors alternate per
  // pass, so they can lag behind the shared read buffers.
  auto &ids = *(stream_index == 0 ? state.id_array_1 : state.id_array_2);
  const std::size_t id_target = std::max(required, reads.size());
  if (ids.size() < id_target) {
    ids.resize(id_target);
  }
}

auto load_stream_block(const prep_state &state, int stream_index,
                       stream_step_data &step) -> void {
  auto &cp = *state.cp;
  const auto &fasta_input = *state.fasta_input;
  const auto &expected_summary = state.expected_summary;
  auto &input_streams = *state.input_streams;
  auto &observed_summary = *state.observed_summary;
  const auto &num_reads_per_step = *state.num_reads_per_step;
  auto &read_array = *state.read_array;
  auto &id_array_1 = *state.id_array_1;
  auto &id_array_2 = *state.id_array_2;
  auto &quality_array = *state.quality_array;
  auto &read_contains_N_array = *state.read_contains_N_array;
  auto &read_lengths_array = *state.read_lengths_array;

  const bool quality_binning =
      cp.quality.ill_bin_flag || cp.quality.bin_thr_flag;
  // Grow within the logical step so archive blocks and mate IDs stay aligned.
  // Defer the full-size buffer allocation until there are more than 1024 reads.
  constexpr uint32_t kInitialReadBatchSize = 1024;
  constexpr uint32_t kReadBatchSize = 4096;
  bool initial_batch_done = false;
  bool probe_after_initial_batch = false;
  while (step.reads_in_step < num_reads_per_step) {
    uint32_t batch_limit = kInitialReadBatchSize;
    if (probe_after_initial_batch) {
      batch_limit = 1;
    } else if (initial_batch_done) {
      batch_limit = kReadBatchSize - (step.reads_in_step % kReadBatchSize);
    }
    const auto batch_size = static_cast<uint32_t>(std::min<uint64_t>(
        batch_limit, num_reads_per_step - step.reads_in_step));
    const auto offset = static_cast<std::size_t>(step.reads_in_step);
    grow_input_buffers(state, {
                                  .required = offset + batch_size,
                                  .stream_index = stream_index,
                              });
    auto &ids = (stream_index == 0) ? id_array_1 : id_array_2;
    bool batch_saw_crlf = false;
    FastaLineSegments batch_segments;
    const bool collect_segments = fasta_input && cp.encoding.preserve_order;
    fastq_format_notes &format_notes =
        observed_summary.format_notes.at(stream_index);
    format_notes.plus_repeats_id =
        state.quality_header_has_id_by_stream->at(stream_index);
    format_notes.record_format = cp.encoding.record_text_format;
    format_notes.recorder.configure(
        spring::at(cp.encoding.use_crlf_by_stream,
                   static_cast<std::size_t>(stream_index)),
        format_notes.plus_repeats_id, cp.encoding.preserve_id);
    const uint32_t batch_reads = read_fastq_block(
        input_streams.at(stream_index), std::span(ids).subspan(offset).data(),
        std::span(read_array).subspan(offset).data(),
        fasta_input ? nullptr : std::span(quality_array).subspan(offset).data(),
        batch_size, fasta_input,
        std::span(read_lengths_array).subspan(offset).data(),
        cp.encoding.long_flag
            ? nullptr
            : std::span(read_contains_N_array).subspan(offset).data(),
        &c_at(std::span(cp.read_info.sequence_crc),
              static_cast<std::size_t>(stream_index)),
        (cp.encoding.preserve_quality && !quality_binning)
            ? &c_at(std::span(cp.read_info.quality_crc),
                    static_cast<std::size_t>(stream_index))
            : nullptr,
        cp.encoding.preserve_id ? &c_at(std::span(cp.read_info.id_crc),
                                        static_cast<std::size_t>(stream_index))
                                : nullptr,
        cp.encoding.preserve_quality, &batch_saw_crlf,
        collect_segments ? &batch_segments : nullptr, &format_notes);
    if (collect_segments) {
      batch_segments.resize(batch_reads);
      step.fasta_line_segments.insert(
          step.fasta_line_segments.end(),
          std::make_move_iterator(batch_segments.begin()),
          std::make_move_iterator(batch_segments.end()));
    }
    observed_summary.use_crlf_by_stream.at(stream_index) =
        observed_summary.use_crlf_by_stream.at(stream_index) || batch_saw_crlf;
    step.reads_in_step += batch_reads;
    if (batch_reads < batch_size) {
      break;
    }
    if (!initial_batch_done) {
      initial_batch_done = true;
      probe_after_initial_batch = true;
    } else if (probe_after_initial_batch) {
      probe_after_initial_batch = false;
    }
  }
  step.id_array = (stream_index == 0) ? id_array_1.data() : id_array_2.data();
  observed_summary.sampled_fragments += step.reads_in_step;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if (!observed_summary.contains_non_acgtn_symbols &&
        has_non_acgtn_symbol(read_array.at(read_index))) {
      observed_summary.contains_non_acgtn_symbols = true;
    }
  }
  if (expected_summary != nullptr && !cp.encoding.long_flag &&
      observed_summary.contains_non_acgtn_symbols) {
    throw preprocess_retry_exception(observed_summary);
  }
}

auto strip_poly_at_step(const prep_state &state, int stream_index,
                        stream_step_data &step) -> void {
  auto &cp = *state.cp;
  const auto &apply_poly_at = *state.apply_poly_at;
  auto &read_array = *state.read_array;
  auto &read_contains_N_array = *state.read_contains_N_array;
  auto &read_lengths_array = *state.read_lengths_array;
  if (apply_poly_at && step.reads_in_step > 0) {
    if (cp.encoding.long_flag) {
      step.long_tail_info.resize(step.reads_in_step);
      for (uint32_t read_index = 0; read_index < step.reads_in_step;
           ++read_index) {
        const auto tail = detect_long_rna_tail(read_array.at(read_index));
        if (tail.length == 0) {
          continue;
        }
        step.long_tail_info.at(read_index) = tail;
        read_lengths_array.at(read_index) -= tail.length;
        read_array.at(read_index).resize(read_lengths_array.at(read_index));
        cp.encoding.poly_at_stripped = true;
        if (read_index < step.fasta_line_segments.size() &&
            step.fasta_line_segments.at(read_index).size() == 1) {
          step.fasta_line_segments.at(read_index).clear();
        }
      }
      return;
    }
    step.step_tail_info.resize(step.reads_in_step, 0);
    bool any_stripped = false;
    for (uint32_t read_index = 0; read_index < step.reads_in_step;
         ++read_index) {
      if ((read_index & 0xffU) == 0) {
        throw_if_interrupted();
      }
      if (read_contains_N_array.at(read_index) != 0) {
        continue;
      }
      if (*state.apply_cb_strip && stream_index == 0) {
        const uint16_t tail_info = detect_rna_tail_info(
            read_array.at(read_index), read_lengths_array.at(read_index));
        if (read_lengths_array.at(read_index) -
                (static_cast<uint32_t>(tail_info) >> 1U) <=
            cp.encoding.cb_len) {
          continue;
        }
      }
      const uint16_t strip_info = detect_and_strip_rna_tail(
          read_array.at(read_index), read_lengths_array.at(read_index));
      step.step_tail_info.at(read_index) = strip_info;
      if ((static_cast<unsigned>(strip_info) >> 1U) > 0) {
        any_stripped = true;
        // A single original line needs no layout; retain wrapped line lengths
        // until after the tail has been restored during decompression.
        if (read_index < step.fasta_line_segments.size() &&
            step.fasta_line_segments.at(read_index).size() == 1) {
          step.fasta_line_segments.at(read_index).clear();
        }
      }
    }
    if (any_stripped) {
      cp.encoding.poly_at_stripped = true;
    }
  }
}

auto pad_atac_adapter_records(const prep_state &state) -> void {
  const auto &cp = *state.cp;
  auto &output_artifact = *state.output_artifact;
  auto &atac_adapter_unrecorded_reads = *state.atac_adapter_unrecorded_reads;
  for (int pad_stream = 0; pad_stream < 2; ++pad_stream) {
    if (pad_stream == 1 && !cp.encoding.paired_end) {
      continue;
    }
    const uint32_t pad_count =
        atac_adapter_unrecorded_reads.at(static_cast<size_t>(pad_stream));
    if (pad_count == 0) {
      continue;
    }
    output_artifact.post_encode_side_streams.compressed_atac_adapter_streams
        .at(static_cast<size_t>(pad_stream))
        .append(pad_count, '\0');
    atac_adapter_unrecorded_reads.at(static_cast<size_t>(pad_stream)) = 0;
  }
}

auto apply_atac_adapter_strips(const prep_state &state, stream_step_data &step)
    -> void {
  auto &cp = *state.cp;
  const auto &sc_atac_assay = *state.sc_atac_assay;
  auto &read_array = *state.read_array;
  auto &read_lengths_array = *state.read_lengths_array;
  bool any_stripped = false;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    const uint32_t strip_len =
        static_cast<unsigned>(step.step_atac_adapter_info.at(read_index)) >> 1U;
    if (strip_len == 0) {
      continue;
    }
    if (sc_atac_assay) {
      strip_sc_atac_adapter_tail(read_array.at(read_index),
                                 read_lengths_array.at(read_index),
                                 step.step_atac_adapter_info.at(read_index));
    } else {
      strip_atac_adapter_tail(read_array.at(read_index),
                              read_lengths_array.at(read_index),
                              step.step_atac_adapter_info.at(read_index));
    }
    any_stripped = true;
    if (read_index < step.fasta_line_segments.size()) {
      step.fasta_line_segments.at(read_index).clear();
    }
  }
  if (any_stripped) {
    cp.encoding.atac_adapter_stripped = true;
  }
}

auto strip_atac_adapter_step(const prep_state &state, int stream_index,
                             stream_step_data &step) -> void {
  const auto &cp = *state.cp;
  const auto &sc_atac_assay = *state.sc_atac_assay;
  const auto &maybe_apply_atac_adapter_strip =
      *state.maybe_apply_atac_adapter_strip;
  auto &atac_adapter_strip_sample = *state.atac_adapter_strip_sample;
  auto &atac_adapter_strip_active = *state.atac_adapter_strip_active;
  auto &atac_adapter_unrecorded_reads = *state.atac_adapter_unrecorded_reads;
  const auto &num_reads_per_step = *state.num_reads_per_step;
  auto &read_array = *state.read_array;
  auto &read_contains_N_array = *state.read_contains_N_array;
  auto &read_lengths_array = *state.read_lengths_array;
  if (maybe_apply_atac_adapter_strip && step.reads_in_step > 0) {
    step.step_atac_adapter_info.resize(step.reads_in_step, 0);
    uint32_t eligible_reads = 0;
    uint64_t stripped_bases = 0;
    for (uint32_t read_index = 0; read_index < step.reads_in_step;
         ++read_index) {
      if ((read_index & 0xffU) == 0) {
        throw_if_interrupted();
      }
      if (read_contains_N_array.at(read_index) != 0) {
        continue;
      }
      const uint8_t strip_info = sc_atac_assay
                                     ? detect_sc_atac_adapter_tail_info(
                                           read_array.at(read_index),
                                           read_lengths_array.at(read_index))
                                     : detect_atac_adapter_tail_info(
                                           read_array.at(read_index),
                                           read_lengths_array.at(read_index));
      step.step_atac_adapter_info.at(read_index) = strip_info;
      eligible_reads++;
      stripped_bases +=
          static_cast<uint64_t>(static_cast<unsigned>(strip_info) >> 1U);
    }
    const bool step_reached_eof =
        step.reads_in_step < static_cast<uint32_t>(num_reads_per_step);
    const bool treat_as_eof =
        step_reached_eof && (!cp.encoding.paired_end || stream_index == 1);
    if (update_atac_adapter_strip_sample(atac_adapter_strip_sample,
                                         eligible_reads, stripped_bases,
                                         treat_as_eof, 0, 0.0)) {
      atac_adapter_strip_active = atac_adapter_strip_sample.active;
      if (atac_adapter_strip_active) {
        pad_atac_adapter_records(state);
      }
      const double avg_stripped_bases_per_read =
          atac_adapter_strip_sample.eligible_reads == 0
              ? 0.0
              : static_cast<double>(atac_adapter_strip_sample.stripped_bases) /
                    static_cast<double>(
                        atac_adapter_strip_sample.eligible_reads);
      SPRING_LOG_DEBUG(
          std::string("ATAC adapter stripping ") +
          (atac_adapter_strip_active ? "enabled" : "disabled") +
          " after sampling " +
          std::to_string(atac_adapter_strip_sample.eligible_reads) +
          " reads (avg stripped bases/read=" +
          std::to_string(avg_stripped_bases_per_read) + ")");
    }
    if (atac_adapter_strip_active) {
      apply_atac_adapter_strips(state, step);
    } else {
      step.step_atac_adapter_info.clear();
      if (!atac_adapter_strip_sample.decided) {
        atac_adapter_unrecorded_reads.at(static_cast<size_t>(stream_index)) +=
            step.reads_in_step;
      }
    }
  }
}

auto note_step_max_length(const prep_state &state, const stream_step_data &step)
    -> void {
  const auto &cp = *state.cp;
  const auto &expected_summary = state.expected_summary;
  auto &observed_summary = *state.observed_summary;
  auto &read_lengths_array = *state.read_lengths_array;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    observed_summary.max_read_length = std::max(
        observed_summary.max_read_length, read_lengths_array.at(read_index));
  }
  if (expected_summary != nullptr && !cp.encoding.long_flag &&
      observed_summary.max_read_length > MAX_READ_LEN) {
    throw preprocess_retry_exception(observed_summary);
  }
}

auto index_suffix_batch_matches(const prep_state &state, int stream_index,
                                const stream_step_data &step,
                                const std::span<std::string> strip_id_span,
                                const std::vector<std::string> *i1_seqs)
    -> bool {
  auto &read_array = *state.read_array;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    std::string candidate_id = at(strip_id_span, read_index);
    const std::string &seq1 = (i1_seqs != nullptr) ? i1_seqs->at(read_index)
                                                   : read_array.at(read_index);
    const std::string *seq2 =
        (stream_index == 1) ? &read_array.at(read_index) : nullptr;
    if (!strip_grouped_sc_rna_index_suffix_from_id(candidate_id, seq1, seq2)) {
      return false;
    }
  }
  return true;
}

auto apply_index_suffix_strips(const prep_state &state, int stream_index,
                               const stream_step_data &step,
                               const std::span<std::string> strip_id_span,
                               const std::vector<std::string> *i1_seqs)
    -> void {
  auto &cp = *state.cp;
  auto &read_array = *state.read_array;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    const std::string &seq1 = (i1_seqs != nullptr) ? i1_seqs->at(read_index)
                                                   : read_array.at(read_index);
    const std::string *seq2 =
        (stream_index == 1) ? &read_array.at(read_index) : nullptr;
    if (!strip_grouped_sc_rna_index_suffix_from_id(
            at(strip_id_span, read_index), seq1, seq2)) {
      throw std::runtime_error(
          "Grouped sc-RNA index-ID suffix stripping became inconsistent "
          "across reads.");
    }
  }
  cp.encoding.index_id_suffix_reconstructed = true;
}

auto strip_index_id_suffix_step(const prep_state &state, int stream_index,
                                const stream_step_data &step) -> void {
  const auto &maybe_strip_grouped_index_id_suffix =
      *state.maybe_strip_grouped_index_id_suffix;
  const auto &defer_stream0_id_write_for_index_suffix =
      *state.defer_stream0_id_write_for_index_suffix;
  auto &grouped_index_id_suffix_strip_active =
      *state.grouped_index_id_suffix_strip_active;
  auto &index_id_unstripped_colon_seen = *state.index_id_unstripped_colon_seen;
  auto &index_id_strip_i1_seqs = *state.index_id_strip_i1_seqs;
  auto &deferred_stream0_id_reads_in_step =
      *state.deferred_stream0_id_reads_in_step;
  auto &read_array = *state.read_array;
  auto &id_array_1 = *state.id_array_1;
  if (!maybe_strip_grouped_index_id_suffix || step.reads_in_step == 0) {
    return;
  }
  if (stream_index == 0 && defer_stream0_id_write_for_index_suffix) {
    index_id_strip_i1_seqs.clear();
    index_id_strip_i1_seqs.reserve(step.reads_in_step);
    for (uint32_t read_index = 0; read_index < step.reads_in_step;
         ++read_index) {
      if ((read_index & 0xffU) == 0) {
        throw_if_interrupted();
      }
      index_id_strip_i1_seqs.push_back(read_array.at(read_index));
    }
    deferred_stream0_id_reads_in_step = step.reads_in_step;
    return;
  }
  if (stream_index != 0 &&
      (stream_index != 1 || !defer_stream0_id_write_for_index_suffix)) {
    return;
  }
  const std::span<std::string> strip_id_span =
      (stream_index == 1)
          ? std::span<std::string>(id_array_1)
          : std::span<std::string>(step.id_array, step.reads_in_step);
  const std::vector<std::string> *i1_seqs =
      (stream_index == 1) ? &index_id_strip_i1_seqs : nullptr;
  if (stream_index == 1 &&
      deferred_stream0_id_reads_in_step != step.reads_in_step) {
    throw std::runtime_error(
        "Grouped sc-RNA index-ID suffix stripping requires equal I1/I2 read "
        "counts in each step.");
  }
  // A step whose IDs do not all end in the index barcode is left unstripped.
  // Decompression appends the index read to every stored ID that ends in ':',
  // so an unstripped ID with that ending would come back altered; refuse that
  // case instead of writing an archive that cannot be restored.
  const bool batch_matches = index_suffix_batch_matches(
      state, stream_index, step, strip_id_span, i1_seqs);
  if (batch_matches) {
    if (!grouped_index_id_suffix_strip_active) {
      if (index_id_unstripped_colon_seen) {
        throw std::runtime_error(
            "Grouped sc-RNA index-ID suffix stripping cannot be used: an "
            "earlier read ID ends in ':' without an index barcode.");
      }
      grouped_index_id_suffix_strip_active = true;
      SPRING_LOG_DEBUG(
          "Grouped sc-RNA index-ID suffix stripping enabled (reconstruct "
          "trailing I1/I2 token from index reads)");
    }
    apply_index_suffix_strips(state, stream_index, step, strip_id_span,
                              i1_seqs);
    return;
  }
  bool has_colon_ending_id = false;
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    const std::string &id = at(strip_id_span, read_index);
    if (!id.empty() && id.back() == ':') {
      has_colon_ending_id = true;
      break;
    }
  }
  if (has_colon_ending_id) {
    if (grouped_index_id_suffix_strip_active) {
      throw std::runtime_error(
          "Grouped sc-RNA index-ID suffix stripping became inconsistent "
          "across reads: a read ID ends in ':' without an index barcode.");
    }
    index_id_unstripped_colon_seen = true;
  }
}

auto strip_cb_prefix_step(const prep_state &state, int stream_index,
                          const stream_step_data &step) -> void {
  auto &cp = *state.cp;
  const auto &apply_cb_strip = *state.apply_cb_strip;
  auto &cb_seq_bytes = *state.cb_seq_bytes;
  auto &cb_qual_bytes = *state.cb_qual_bytes;
  auto &read_array = *state.read_array;
  auto &quality_array = *state.quality_array;
  auto &read_lengths_array = *state.read_lengths_array;
  if (!apply_cb_strip || stream_index != 0 || step.reads_in_step == 0) {
    return;
  }
  std::string cb_seq_buffer;
  std::string cb_qual_buffer;
  cb_seq_buffer.reserve(static_cast<size_t>(step.reads_in_step) *
                        static_cast<size_t>(cp.encoding.cb_len));
  if (cp.encoding.preserve_quality) {
    cb_qual_buffer.reserve(static_cast<size_t>(step.reads_in_step) *
                           static_cast<size_t>(cp.encoding.cb_len));
  }
  for (uint32_t read_index = 0; read_index < step.reads_in_step; ++read_index) {
    if ((read_index & 0xffU) == 0) {
      throw_if_interrupted();
    }
    const std::string &read_seq = read_array.at(read_index);
    if (read_seq.size() <= cp.encoding.cb_len) {
      throw std::runtime_error(
          "CB prefix stripping requires all R1 reads to be longer than " +
          std::to_string(cp.encoding.cb_len) +
          " bases long; lower --cb-len or choose a different -y assay.");
    }
    const uint32_t strip_len = cp.encoding.cb_len;
    cb_seq_buffer.append(read_seq.substr(0, strip_len));
    if (cp.encoding.preserve_quality) {
      const std::string &qual = quality_array.at(read_index);
      if (qual.size() < strip_len) {
        throw std::runtime_error(
            "CB prefix stripping requires quality length to match sequence "
            "length.");
      }
      if (cp.quality.ill_bin_flag || cp.quality.bin_thr_flag) {
        for (uint32_t i = 0; i < strip_len; ++i) {
          cb_qual_buffer.push_back(state.quality_binning_table->at(
              static_cast<unsigned char>(qual.at(i))));
        }
      } else {
        cb_qual_buffer.append(qual, 0, strip_len);
      }
      quality_array.at(read_index) = qual.substr(strip_len);
    }
    read_array.at(read_index) = read_seq.substr(strip_len);
    read_lengths_array.at(read_index) =
        static_cast<uint32_t>(read_array.at(read_index).size());
  }
  if (!state.disk_artifact_dir->empty()) {
    const std::filesystem::path side_stream_root =
        *state.disk_artifact_dir / "side_streams";
    append_preprocess_file(side_stream_root / "cb_seq.raw", cb_seq_buffer);
    append_preprocess_file(side_stream_root / "cb_qual.raw", cb_qual_buffer);
  } else {
    cb_seq_bytes.append(cb_seq_buffer);
    if (cp.encoding.preserve_quality) {
      cb_qual_bytes.append(cb_qual_buffer);
    }
  }
  cp.encoding.cb_prefix_stripped = true;
  cp.encoding.cb_prefix_len = cp.encoding.cb_len;
}

auto log_stream_step(int stream_index, const stream_step_data &step,
                     uint32_t num_blocks_done) -> void {
  constexpr std::size_t kPreprocessStepLogReserve = 96;
  std::string preprocess_step_log;
  preprocess_step_log.reserve(kPreprocessStepLogReserve);
  preprocess_step_log.append("Preprocess step: stream=");
  preprocess_step_log.append(std::to_string(stream_index + 1));
  preprocess_step_log.append(", reads_in_step=");
  preprocess_step_log.append(std::to_string(step.reads_in_step));
  preprocess_step_log.append(", blocks_done=");
  preprocess_step_log.append(std::to_string(num_blocks_done));
  SPRING_LOG_DEBUG(preprocess_step_log);
}

auto update_ingest_progress(const prep_state &state) -> void {
  const auto &progress = state.progress;
  const auto &input_gzip_enabled = *state.input_gzip_enabled;
  auto &input_streams = *state.input_streams;
  auto &gzip_streams = *state.gzip_streams;
  const auto &total_input_bytes = *state.total_input_bytes;
  if ((progress != nullptr) && total_input_bytes > 0) {
    uint64_t bytes_read = 0;
    for (int stream_index = 0; stream_index < 2; stream_index++) {
      if (input_gzip_enabled.at(stream_index)) {
        if (gzip_streams.at(stream_index) != nullptr) {
          bytes_read += gzip_streams.at(stream_index)->compressed_offset();
        }
      } else if (input_streams.at(stream_index) != nullptr) {
        const std::streampos current_pos =
            input_streams.at(stream_index)->tellg();
        if (current_pos >= 0) {
          bytes_read += static_cast<uint64_t>(current_pos);
        }
      }
    }
    progress->update(static_cast<float>(bytes_read) /
                     static_cast<float>(total_input_bytes));
  }
}

auto record_poly_tail_side(const prep_state &state,
                           const stream_step_data &step,
                           short_read_thread_buffers &thread_buffer,
                           uint32_t read_index) -> void {
  const auto &apply_poly_at = *state.apply_poly_at;
  auto &read_contains_N_array = *state.read_contains_N_array;
  if (!apply_poly_at) {
    return;
  }
  uint16_t info = 0;
  if (read_contains_N_array.at(read_index) == 0 &&
      !step.step_tail_info.empty()) {
    info = step.step_tail_info.at(read_index);
  }
  append_uint16(thread_buffer.tail_info_bytes, info);
}

auto record_atac_adapter_side(const prep_state &state,
                              const stream_step_data &step,
                              short_read_thread_buffers &thread_buffer,
                              uint32_t read_index) -> void {
  const auto &atac_adapter_strip_active = *state.atac_adapter_strip_active;
  auto &quality_array = *state.quality_array;
  auto &read_contains_N_array = *state.read_contains_N_array;
  if (!atac_adapter_strip_active) {
    return;
  }
  uint8_t info = 0;
  if (read_contains_N_array.at(read_index) == 0 &&
      !step.step_atac_adapter_info.empty()) {
    info = step.step_atac_adapter_info.at(read_index);
    const uint32_t strip_len = static_cast<unsigned>(info) >> 1U;
    if (strip_len > 0) {
      thread_buffer.atac_adapter_bytes.push_back(static_cast<char>(info));
      if (!quality_array.empty()) {
        std::string &qual = quality_array.at(read_index);
        if (strip_len > qual.size()) {
          throw std::runtime_error(
              "ATAC adapter stripping exceeded available quality length");
        }
        const auto strip_begin =
            qual.end() - static_cast<std::ptrdiff_t>(strip_len);
        thread_buffer.atac_adapter_bytes.append(strip_begin, qual.end());
        qual.erase(strip_begin, qual.end());
      } else {
        for (uint32_t index = 0; index < strip_len; ++index) {
          thread_buffer.atac_adapter_bytes.push_back('I');
        }
      }
    } else {
      thread_buffer.atac_adapter_bytes.push_back('\0');
    }
  } else {
    thread_buffer.atac_adapter_bytes.push_back('\0');
  }
}

struct encode_worker_env {
  int stream_index = 0;
  uint32_t reads_in_step = 0;
  uint32_t num_blocks_done = 0;
  std::string *id_array = nullptr;
  FastaLineSegments *fasta_line_segments = nullptr;
  const std::vector<rna_long_tail> *long_tail_info = nullptr;
  std::unordered_map<std::string, std::string> *thread_members_data = nullptr;
  std::size_t worker_count = 0;
  uint8_t *paired_matches = nullptr;
  std::size_t paired_match_count = 0;
};

struct worker_slice {
  uint64_t thread_id = 0;
  uint32_t block_num = 0;
  uint32_t thread_read_count = 0;
};

// Stores the FASTA line layout of one block when it differs from the default
// single-line form. Used by both the short and long record paths.
auto archive_fasta_layout_block(
    const prep_state &state, const encode_worker_env &env,
    std::unordered_map<std::string, std::string> &thread_members,
    const worker_slice &slice) -> void {
  const auto &paths = *state.paths;
  const auto &num_reads_per_block = *state.num_reads_per_block;
  const auto &read_array = *state.read_array;
  const FastaLineSegments &fasta_line_segments = *env.fasta_line_segments;
  if (!*state.fasta_input || fasta_line_segments.empty()) {
    return;
  }
  const uint32_t thread_read_count = slice.thread_read_count;
  const auto seg_base =
      static_cast<uint32_t>(slice.thread_id * num_reads_per_block);
  bool block_needs_layout = false;
  for (uint32_t layout_index = 0; layout_index < thread_read_count;
       ++layout_index) {
    const uint32_t idx = seg_base + layout_index;
    if (idx < fasta_line_segments.size() &&
        !fasta_line_segments_are_trivial(fasta_line_segments.at(idx),
                                         read_array.at(idx).size())) {
      block_needs_layout = true;
      break;
    }
  }
  if (!block_needs_layout) {
    return;
  }
  add_archive_member(
      thread_members,
      std::filesystem::path(
          block_file_path(paths.fasta_layout_paths.at(env.stream_index),
                          env.num_blocks_done +
                              static_cast<uint32_t>(slice.thread_id)))
          .filename()
          .string(),
      bsc_compress_bytes(build_fasta_layout_block_bytes(
          fasta_line_segments, seg_base, thread_read_count)));
}

auto archive_ordered_blocks(
    const prep_state &state, const encode_worker_env &env,
    std::unordered_map<std::string, std::string> &thread_members,
    const worker_slice &slice, bool include_id = true,
    bool include_quality = true) -> void {
  const auto &cp = *state.cp;
  const auto &paths = *state.paths;
  const auto &defer_stream0_id_write_for_index_suffix =
      *state.defer_stream0_id_write_for_index_suffix;
  const auto &deferred_stream0_id_reads_in_step =
      *state.deferred_stream0_id_reads_in_step;
  const auto &num_reads_per_block = *state.num_reads_per_block;
  auto &id_array_1 = *state.id_array_1;
  auto &quality_array = *state.quality_array;
  auto &read_lengths_array = *state.read_lengths_array;
  const int stream_index = env.stream_index;
  const uint32_t num_blocks_done = env.num_blocks_done;
  std::string *id_array = env.id_array;
  const uint64_t thread_id = slice.thread_id;
  const uint32_t thread_read_count = slice.thread_read_count;
  if (include_id) {
    archive_fasta_layout_block(state, env, thread_members, slice);
  }
  if (include_id && cp.encoding.preserve_id) {
    if (stream_index != 0 || !defer_stream0_id_write_for_index_suffix) {
      add_archive_member(
          thread_members,
          std::filesystem::path(
              block_file_path(paths.id_output_paths.at(stream_index),
                              num_blocks_done +
                                  static_cast<uint32_t>(thread_id)))
              .filename()
              .string(),
          compress_id_block_bytes(
              thread_block_data(
                  std::span<std::string>(id_array, env.reads_in_step),
                  thread_id, num_reads_per_block),
              thread_read_count));
    }
    if (stream_index == 1 && defer_stream0_id_write_for_index_suffix) {
      const uint32_t deferred_thread_read_count = reads_for_thread_step(
          deferred_stream0_id_reads_in_step, num_reads_per_block, thread_id);
      if (deferred_thread_read_count > 0) {
        add_archive_member(
            thread_members,
            std::filesystem::path(
                block_file_path(paths.id_output_paths.at(0),
                                num_blocks_done +
                                    static_cast<uint32_t>(thread_id)))
                .filename()
                .string(),
            compress_id_block_bytes(
                thread_block_data(std::span<std::string>(id_array_1), thread_id,
                                  num_reads_per_block),
                deferred_thread_read_count));
      }
    }
  }
  if (include_quality && cp.encoding.preserve_quality) {
    std::string *quality_block = thread_block_data(
        std::span<std::string>(quality_array), thread_id, num_reads_per_block);
    std::vector<uint32_t> quality_lengths;
    const uint32_t *lengths =
        thread_block_data(std::span<uint32_t>(read_lengths_array), thread_id,
                          num_reads_per_block);
    if (*state.apply_poly_at) {
      quality_lengths.resize(thread_read_count);
      for (uint32_t i = 0; i < thread_read_count; ++i) {
        quality_lengths.at(i) = static_cast<uint32_t>(
            spring::at(std::span(quality_block, thread_read_count), i).size());
      }
      lengths = quality_lengths.data();
    }
    add_archive_member(
        thread_members,
        std::filesystem::path(
            block_file_path(paths.quality_output_paths.at(stream_index),
                            num_blocks_done + static_cast<uint32_t>(thread_id)))
            .filename()
            .string(),
        bsc_str_array_compress_bytes(quality_block, thread_read_count,
                                     lengths));
  }
}

auto archive_long_blocks(
    const prep_state &state, const encode_worker_env &env,
    std::unordered_map<std::string, std::string> &thread_members,
    const worker_slice &slice) -> void {
  const auto &cp = *state.cp;
  const auto &paths = *state.paths;
  const auto &num_reads_per_block = *state.num_reads_per_block;
  auto &read_array = *state.read_array;
  auto &quality_array = *state.quality_array;
  auto &read_lengths_array = *state.read_lengths_array;
  const int stream_index = env.stream_index;
  std::string *id_array = env.id_array;
  const uint64_t thread_id = slice.thread_id;
  const uint32_t block_num = slice.block_num;
  const uint32_t thread_read_count = slice.thread_read_count;
  const auto &tail_info = *env.long_tail_info;
  const size_t first_read =
      static_cast<size_t>(thread_id) * num_reads_per_block;
  const bool block_has_tails =
      !tail_info.empty() &&
      std::any_of(tail_info.begin() + static_cast<std::ptrdiff_t>(first_read),
                  tail_info.begin() + static_cast<std::ptrdiff_t>(
                                          first_read + thread_read_count),
                  [](const rna_long_tail &tail) { return tail.length != 0; });
  if (block_has_tails) {
    std::vector<char> tail_bytes;
    for (size_t i = first_read; i < first_read + thread_read_count; ++i) {
      if (((i - first_read) & 0xffU) == 0) {
        throw_if_interrupted();
      }
      const auto &tail = tail_info.at(i);
      for (unsigned shift = 0; shift < 32; shift += 8) {
        tail_bytes.push_back(static_cast<char>((tail.length >> shift) & 0xffU));
      }
      if (tail.length == 0) {
        continue;
      }
      tail_bytes.push_back(tail.base);
      if (cp.encoding.preserve_quality) {
        std::string &quality = quality_array.at(i);
        if (tail.length > quality.size()) {
          throw std::runtime_error(
              "RNA tail stripping exceeded available quality length");
        }
        const auto tail_begin =
            quality.end() - static_cast<std::ptrdiff_t>(tail.length);
        tail_bytes.insert(tail_bytes.end(), tail_begin, quality.end());
        quality.erase(tail_begin, quality.end());
      }
    }
    add_archive_member(thread_members,
                       "rna_tail_" + std::to_string(stream_index + 1) + "." +
                           std::to_string(block_num) + ".bsc",
                       bsc_compress_bytes(tail_bytes));
  }
  add_archive_member(
      thread_members,
      std::filesystem::path(
          compressed_block_file_path(paths.read_length_paths.at(stream_index),
                                     block_num))
          .filename()
          .string(),
      bsc_compress_bytes(build_read_length_block_bytes(
          thread_block_data(std::span<uint32_t>(read_lengths_array), thread_id,
                            num_reads_per_block),
          thread_read_count)));
  if (cp.encoding.preserve_id) {
    add_archive_member(
        thread_members,
        std::filesystem::path(
            compressed_block_file_path(paths.id_output_paths.at(stream_index),
                                       block_num))
            .filename()
            .string(),
        compress_id_block_bytes(
            thread_block_data(
                std::span<std::string>(id_array, env.reads_in_step), thread_id,
                num_reads_per_block),
            thread_read_count));
  }
  if (cp.encoding.preserve_quality) {
    add_archive_member(
        thread_members,
        std::filesystem::path(
            block_file_path(paths.quality_output_paths.at(stream_index),
                            block_num))
            .filename()
            .string(),
        bsc_compress_bytes(build_raw_string_block_bytes(
            thread_block_data(std::span<std::string>(quality_array), thread_id,
                              num_reads_per_block),
            thread_read_count,
            thread_block_data(std::span<uint32_t>(read_lengths_array),
                              thread_id, num_reads_per_block))));
  }
  add_archive_member(
      thread_members,
      std::filesystem::path(
          compressed_block_file_path(paths.read_block_paths.at(stream_index),
                                     block_num))
          .filename()
          .string(),
      bsc_compress_bytes(build_raw_string_block_bytes(
          thread_block_data(std::span<std::string>(read_array), thread_id,
                            num_reads_per_block),
          thread_read_count,
          thread_block_data(std::span<uint32_t>(read_lengths_array), thread_id,
                            num_reads_per_block))));
  archive_fasta_layout_block(state, env, thread_members, slice);
}

auto encode_preprocess_worker(const prep_state &state,
                              const encode_worker_env &env, uint64_t thread_id,
                              bool defer_quality = false) -> void {
  const auto &cp = *state.cp;
  const auto &grouped_index_id_suffix_strip_active =
      *state.grouped_index_id_suffix_strip_active;
  const auto &num_reads_per_block = *state.num_reads_per_block;
  const auto &paired_id_code = *state.paired_id_code;
  const auto &paired_id_match = *state.paired_id_match;
  auto &quality_binning_table = *state.quality_binning_table;
  auto &id_array_1 = *state.id_array_1;
  auto &id_array_2 = *state.id_array_2;
  auto &quality_array = *state.quality_array;
  auto &read_lengths_array = *state.read_lengths_array;
  const int stream_index = env.stream_index;
  const uint32_t reads_in_step = env.reads_in_step;
  const uint32_t num_blocks_done = env.num_blocks_done;
  auto *const thread_archive_members_data = env.thread_members_data;
  const auto worker_count = env.worker_count;
  auto *const paired_id_match_array_data = env.paired_matches;
  const auto paired_match_count = env.paired_match_count;
  auto &thread_members =
      at(std::span(thread_archive_members_data, worker_count),
         static_cast<std::size_t>(thread_id));
  bool thread_done = false;
  if (stream_index == 1) {
    at(std::span<uint8_t>(paired_id_match_array_data, paired_match_count),
       static_cast<std::size_t>(thread_id)) = paired_id_match ? 1 : 0;
  }
  if (thread_id * num_reads_per_block >= reads_in_step) {
    thread_done = true;
  }
  const worker_slice slice{
      .thread_id = thread_id,
      .block_num = num_blocks_done + static_cast<uint32_t>(thread_id),
      .thread_read_count =
          reads_for_thread_step(reads_in_step, num_reads_per_block, thread_id),
  };
  if (thread_done) {
    return;
  }
  for (auto read_index = static_cast<uint32_t>(thread_id * num_reads_per_block);
       read_index < (thread_id * num_reads_per_block) + slice.thread_read_count;
       read_index++) {
    const uint32_t read_length = read_lengths_array.at(read_index);
    if (cp.encoding.long_flag) {
      if (read_length > MAX_READ_LEN_LONG) {
        throw std::runtime_error("Too long read length: max for long mode is " +
                                 std::to_string(MAX_READ_LEN_LONG) +
                                 ", found " + std::to_string(read_length));
      }
    } else if (read_length > MAX_READ_LEN) {
      throw std::runtime_error("Too long read length: max for short mode is " +
                               std::to_string(MAX_READ_LEN) + ", found " +
                               std::to_string(read_length));
    }
    if (stream_index == 1 &&
        at(std::span<uint8_t>(paired_id_match_array_data, paired_match_count),
           static_cast<std::size_t>(thread_id)) != 0 &&
        !grouped_index_id_suffix_strip_active) {
      at(std::span<uint8_t>(paired_id_match_array_data, paired_match_count),
         static_cast<std::size_t>(thread_id)) =
          check_id_pattern(id_array_1.at(read_index), id_array_2.at(read_index),
                           paired_id_code)
              ? static_cast<uint8_t>(1)
              : static_cast<uint8_t>(0);
    }
  }
  if (!defer_quality && cp.encoding.preserve_quality &&
      (cp.quality.ill_bin_flag || cp.quality.bin_thr_flag)) {
    quantize_quality(thread_block_data(std::span<std::string>(quality_array),
                                       thread_id, num_reads_per_block),
                     slice.thread_read_count, quality_binning_table.data());
  }
  if (!cp.encoding.long_flag) {
    if (cp.encoding.preserve_order) {
      archive_ordered_blocks(state, env, thread_members, slice, true,
                             !defer_quality);
    }
  } else {
    archive_long_blocks(state, env, thread_members, slice);
  }
}

auto throw_if_joined_errors(const std::vector<std::string> &errors) -> void {
  std::string joined;
  for (const std::string &error_msg : errors) {
    if (error_msg.empty()) {
      continue;
    }
    if (!joined.empty()) {
      joined.push_back('\n');
    }
    joined += error_msg;
  }
  if (!joined.empty()) {
    throw std::runtime_error(joined);
  }
}

auto publish_encoded_step(const prep_state &state, int stream_index,
                          uint32_t num_blocks_done,
                          const stream_step_data &step, std::string *id_array,
                          FastaLineSegments &fasta_line_segments) -> void {
  const auto &cp = *state.cp;
  auto &output_artifact = *state.output_artifact;
  auto &num_reads = *state.num_reads;
  auto &paired_id_code = *state.paired_id_code;
  auto &paired_id_match = *state.paired_id_match;
  auto &paired_id_match_array = *state.paired_id_match_array;
  const uint32_t reads_in_step = step.reads_in_step;
  if (num_reads.at(0) + num_reads.at(1) + reads_in_step > MAX_NUM_READS) {
    std::cerr << "Max number of reads allowed is " << MAX_NUM_READS << "\n";
    throw std::runtime_error("Too many reads.");
  }
  std::vector<std::unordered_map<std::string, std::string>>
      thread_archive_members(static_cast<size_t>(cp.encoding.num_thr));
  auto *const paired_id_match_array_data = paired_id_match_array.data();
  const auto paired_match_count = paired_id_match_array.size();
  auto *const thread_archive_members_data = thread_archive_members.data();
  std::vector<std::string> parallel_step_errors(
      static_cast<size_t>(cp.encoding.num_thr));
  auto *const parallel_step_errors_data = parallel_step_errors.data();
  const auto worker_count = static_cast<std::size_t>(cp.encoding.num_thr);
  const uint32_t active_blocks =
      block_count(reads_in_step, *state.num_reads_per_block);
  const uint32_t split_blocks =
      !cp.encoding.long_flag && cp.encoding.preserve_order &&
              cp.encoding.preserve_id && cp.encoding.preserve_quality
          ? std::min(active_blocks,
                     static_cast<uint32_t>(cp.encoding.num_thr) - active_blocks)
          : 0;
  encode_worker_env worker_env{
      .stream_index = stream_index,
      .reads_in_step = reads_in_step,
      .num_blocks_done = num_blocks_done,
      .id_array = id_array,
      .fasta_line_segments = &fasta_line_segments,
      .long_tail_info = &step.long_tail_info,
      .thread_members_data = thread_archive_members_data,
      .worker_count = worker_count,
      .paired_matches = paired_id_match_array_data,
      .paired_match_count = paired_match_count,
  };
  parallel_for(
      0, cp.encoding.num_thr, cp.encoding.num_thr,
      [&](int64_t thread_id_int) -> void {
        try {
          const auto task_index = static_cast<uint32_t>(thread_id_int);
          if (task_index >= active_blocks &&
              task_index < active_blocks + split_blocks) {
            const uint32_t block_index = task_index - active_blocks;
            if (stream_index == 1) {
              // This idle slice still participates in paired-ID reduction.
              paired_id_match_array.at(task_index) = paired_id_match ? 1 : 0;
            }
            const uint32_t block_reads = reads_for_thread_step(
                reads_in_step, *state.num_reads_per_block, block_index);
            if (cp.quality.ill_bin_flag || cp.quality.bin_thr_flag) {
              quantize_quality(thread_block_data(
                                   std::span<std::string>(*state.quality_array),
                                   block_index, *state.num_reads_per_block),
                               block_reads,
                               state.quality_binning_table->data());
            }
            const worker_slice slice{
                .thread_id = block_index,
                .block_num = num_blocks_done + block_index,
                .thread_read_count = block_reads,
            };
            archive_ordered_blocks(state, worker_env,
                                   thread_archive_members.at(task_index), slice,
                                   false, true);
          } else {
            encode_preprocess_worker(state, worker_env,
                                     static_cast<uint64_t>(thread_id_int),
                                     task_index < split_blocks);
          }
        } catch (const std::exception &ex) {
          at(std::span<std::string>(parallel_step_errors_data, worker_count),
             static_cast<std::size_t>(thread_id_int)) = ex.what();
        } catch (...) {
          at(std::span<std::string>(parallel_step_errors_data, worker_count),
             static_cast<std::size_t>(thread_id_int)) =
              "unknown preprocess failure";
        }
      });
  throw_if_joined_errors(parallel_step_errors);
  for (std::unordered_map<std::string, std::string> &thread_members :
       thread_archive_members) {
    if (state.disk_artifact_dir->empty()) {
      output_artifact.archive_members.insert(
          std::make_move_iterator(thread_members.begin()),
          std::make_move_iterator(thread_members.end()));
    } else {
      for (const auto &[archive_path, contents] : thread_members) {
        write_archive_member_file(*state.disk_artifact_dir / "archive_members",
                                  archive_path, contents);
      }
    }
  }
  if (cp.encoding.paired_end && (stream_index == 1)) {
    if (paired_id_match) {
      for (int thread_id = 0; thread_id < cp.encoding.num_thr; thread_id++) {
        paired_id_match =
            paired_id_match && (paired_id_match_array.at(thread_id) != 0);
      }
    }
    if (!paired_id_match) {
      paired_id_code = 0;
    }
  }
}

void append_short_read_side_streams(
    const prep_state &state, int stream_index, bool disk_artifacts,
    uint32_t reads_in_step, const std::vector<std::string> &quality_array,
    std::string &quality_chunk, std::string &id_chunk, std::string *id_array) {
  auto &output_artifact = *state.output_artifact;
  quality_chunk.clear();
  id_chunk.clear();
  if (id_chunk.capacity() < static_cast<size_t>(reads_in_step) * 32U) {
    id_chunk.reserve(static_cast<size_t>(reads_in_step) * 32U);
  }
  if (!quality_array.empty()) {
    if (quality_chunk.capacity() < static_cast<size_t>(reads_in_step) * 32U) {
      quality_chunk.reserve(static_cast<size_t>(reads_in_step) * 32U);
    }
    for (uint32_t read_index = 0; read_index < reads_in_step; read_index++) {
      quality_chunk.append(quality_array.at(read_index));
      quality_chunk.push_back('\n');
    }
    if (disk_artifacts) {
      append_preprocess_file(
          *state.disk_artifact_dir / "side_streams" /
              ("quality_" + std::to_string(stream_index + 1) + ".raw"),
          quality_chunk);
    } else {
      output_artifact.post_encode_side_streams.raw_quality_streams
          .at(stream_index)
          .append(quality_chunk);
    }
  }

  const bool defer_id = *state.defer_stream0_id_write_for_index_suffix;
  if (stream_index == 1 && defer_id) {
    for (uint32_t read_index = 0; read_index < reads_in_step; ++read_index) {
      id_chunk.append(state.id_array_1->at(read_index));
      id_chunk.push_back('\n');
    }
    if (disk_artifacts) {
      append_preprocess_file(
          *state.disk_artifact_dir / "side_streams" / "id_1.raw", id_chunk);
    } else {
      output_artifact.post_encode_side_streams.raw_id_streams.at(0).append(
          id_chunk);
    }
    id_chunk.clear();
  }
  if (stream_index != 0 || !defer_id) {
    for (uint32_t read_index = 0; read_index < reads_in_step; read_index++) {
      id_chunk.append(
          at(std::span<std::string>(id_array, reads_in_step), read_index));
      id_chunk.push_back('\n');
    }
    if (disk_artifacts) {
      append_preprocess_file(
          *state.disk_artifact_dir / "side_streams" /
              ("id_" + std::to_string(stream_index + 1) + ".raw"),
          id_chunk);
    } else {
      output_artifact.post_encode_side_streams.raw_id_streams.at(stream_index)
          .append(id_chunk);
    }
  }
}

auto pack_short_reads_step(const prep_state &state, int stream_index,
                           const stream_step_data &step, std::string *id_array)
    -> void {
  const auto &cp = *state.cp;
  auto &output_artifact = *state.output_artifact;
  auto &n_read_streams = *state.n_read_streams;
  auto &n_read_orders = *state.n_read_orders;
  const auto &apply_poly_at = *state.apply_poly_at;
  const auto &atac_adapter_strip_active = *state.atac_adapter_strip_active;
  auto &num_reads = *state.num_reads;
  auto &num_reads_clean = *state.num_reads_clean;
  auto &num_reads_per_block = *state.num_reads_per_block;
  auto &read_array = *state.read_array;
  const auto &quality_array = *state.quality_array;
  auto &read_contains_N_array = *state.read_contains_N_array;
  auto &short_read_buffers = *state.short_read_buffers;
  auto &quality_chunk = *state.quality_chunk;
  auto &id_chunk = *state.id_chunk;
  const uint32_t reads_in_step = step.reads_in_step;
  const auto worker_count = static_cast<std::size_t>(cp.encoding.num_thr);
  if (cp.encoding.long_flag) {
    return;
  }
  const uint32_t active_blocks =
      block_count(reads_in_step, num_reads_per_block);
  if (short_read_buffers.size() < active_blocks) {
    short_read_buffers.resize(active_blocks);
  }
  const auto short_buffer_count = short_read_buffers.size();
  // Clear thread buffers for the next step (including tail bytes).
  for (short_read_thread_buffers &thread_buffer : short_read_buffers) {
    thread_buffer.clean_read_bytes.clear();
    thread_buffer.n_read_bytes.clear();
    thread_buffer.n_read_positions.clear();
    thread_buffer.tail_info_bytes.clear();
    thread_buffer.atac_adapter_bytes.clear();
    thread_buffer.clean_read_count = 0;
  }

  auto *const short_read_buffers_data = short_read_buffers.data();
  std::vector<std::string> short_pack_errors(
      static_cast<size_t>(cp.encoding.num_thr));
  auto *const short_pack_errors_data = short_pack_errors.data();
  parallel_for(
      0, cp.encoding.num_thr, cp.encoding.num_thr,
      [&](int64_t thread_id) -> void {
        try {
          const uint32_t begin_read =
              static_cast<uint32_t>(thread_id) * num_reads_per_block;
          if (begin_read >= reads_in_step) {
            return;
          }
          const uint32_t end_read =
              std::min(begin_read + num_reads_per_block, reads_in_step);

          short_read_thread_buffers &thread_buffer =
              at(std::span<short_read_thread_buffers>(short_read_buffers_data,
                                                      short_buffer_count),
                 static_cast<std::size_t>(thread_id));
          const uint32_t thread_read_count = end_read - begin_read;
          thread_buffer.n_read_positions.reserve((thread_read_count / 2) + 1);

          for (uint32_t read_index = begin_read; read_index < end_read;
               read_index++) {
            if (read_contains_N_array.at(read_index) == 0) {
              append_encoded_dna_bits(thread_buffer.clean_read_bytes,
                                      read_array.at(read_index));
              thread_buffer.clean_read_count++;
            } else {
              thread_buffer.n_read_positions.push_back(static_cast<uint32_t>(
                  num_reads.at(stream_index) + read_index));
              append_encoded_dna_n_bits(thread_buffer.n_read_bytes,
                                        read_array.at(read_index));
            }
            record_poly_tail_side(state, step, thread_buffer, read_index);
            record_atac_adapter_side(state, step, thread_buffer, read_index);
          }
        } catch (const std::exception &ex) {
          at(std::span<std::string>(short_pack_errors_data, worker_count),
             static_cast<std::size_t>(thread_id)) = ex.what();
        } catch (...) {
          at(std::span<std::string>(short_pack_errors_data, worker_count),
             static_cast<std::size_t>(thread_id)) =
              "unknown short-read pack failure";
        }
      });
  throw_if_joined_errors(short_pack_errors);

  const bool disk_artifacts = !state.disk_artifact_dir->empty();
  if (disk_artifacts) {
    std::string clean_read_bytes;
    std::string n_read_bytes;
    std::string tail_bytes;
    std::string atac_adapter_bytes;
    std::vector<uint32_t> n_read_positions;
    const uint32_t clean_read_count = flush_short_read_thread_buffers(
        short_read_buffers, clean_read_bytes, n_read_bytes, n_read_positions,
        apply_poly_at ? &tail_bytes : nullptr,
        atac_adapter_strip_active ? &atac_adapter_bytes : nullptr);
    append_preprocess_file(
        output_artifact.reorder_inputs.clean_read_files.at(stream_index),
        clean_read_bytes);
    append_preprocess_file(
        *state.disk_artifact_dir /
            ("n_read_" + std::to_string(stream_index + 1) + ".bin"),
        n_read_bytes);
    append_preprocess_file(
        *state.disk_artifact_dir /
            ("n_order_" + std::to_string(stream_index + 1) + ".bin"),
        n_read_positions);
    append_preprocess_file(
        *state.disk_artifact_dir / "side_streams" /
            ("tail_" + std::to_string(stream_index + 1) + ".rawbin"),
        tail_bytes);
    append_preprocess_file(
        *state.disk_artifact_dir / "side_streams" /
            ("atac_adapter_" + std::to_string(stream_index + 1) + ".raw"),
        atac_adapter_bytes);
    num_reads_clean.at(stream_index) += clean_read_count;
  } else {
    num_reads_clean.at(stream_index) += flush_short_read_thread_buffers(
        short_read_buffers,
        output_artifact.reorder_inputs.clean_read_streams.at(stream_index),
        n_read_streams.at(stream_index), n_read_orders.at(stream_index),
        apply_poly_at
            ? &output_artifact.post_encode_side_streams.raw_tail_streams.at(
                  stream_index)
            : nullptr,
        atac_adapter_strip_active
            ? &output_artifact.post_encode_side_streams
                   .compressed_atac_adapter_streams.at(stream_index)
            : nullptr);
  }
  if (!cp.encoding.preserve_order) {
    append_short_read_side_streams(
        state, stream_index, !state.disk_artifact_dir->empty(), reads_in_step,
        quality_array, quality_chunk, id_chunk, id_array);
  }
}

// Per-step input buffers. Two sets alternate so the next block can be parsed
// while the current one is being encoded.
struct step_buffers {
  std::vector<std::string> read_array;
  std::vector<std::string> quality_array;
  std::vector<uint8_t> read_contains_N_array;
  std::vector<uint32_t> read_lengths_array;
};

// Paired-end encoding of mate 2 still reads mate 1's IDs, so ID vectors
// alternate per pass instead of per step.
struct id_buffers {
  std::vector<std::string> id_array_1;
  std::vector<std::string> id_array_2;
};

struct ingest_buffers {
  std::array<step_buffers, 2> steps;
  std::array<id_buffers, 2> ids;
};

auto make_item_state(const prep_state &base_state, ingest_buffers &buffers,
                     uint64_t pass, int stream_index) -> prep_state {
  prep_state item_state = base_state;
  const std::size_t step_slot = base_state.cp->encoding.paired_end
                                    ? static_cast<std::size_t>(stream_index)
                                    : static_cast<std::size_t>(pass % 2U);
  step_buffers &step_set = buffers.steps.at(step_slot);
  id_buffers &id_set = buffers.ids.at(static_cast<std::size_t>(pass % 2U));
  item_state.read_array = &step_set.read_array;
  item_state.quality_array = &step_set.quality_array;
  item_state.read_contains_N_array = &step_set.read_contains_N_array;
  item_state.read_lengths_array = &step_set.read_lengths_array;
  item_state.id_array_1 = &id_set.id_array_1;
  item_state.id_array_2 = &id_set.id_array_2;
  return item_state;
}

auto ingest_prepared_input(const prep_state &base_state,
                           ingest_buffers &buffers) -> void {
  auto &cp = *base_state.cp;
  auto &max_readlen = *base_state.max_readlen;
  auto &num_reads = *base_state.num_reads;
  const auto &num_reads_per_step = *base_state.num_reads_per_step;
  const bool paired_end = cp.encoding.paired_end;
  cp.encoding.rna_fixed_read_lengths = {};
  cp.encoding.rna_segment_words.clear();
  cp.encoding.rna_extensions_used = false;
  std::optional<RnaSegmentSampler> rna_sampler;
  if (!cp.encoding.long_flag &&
      (cp.read_info.assay == "rna" || cp.read_info.assay == "sc-rna")) {
    constexpr uint64_t kSamplerHeadroom = 160ULL * 1024 * 1024;
    if (memory_budget_available_bytes() >= kSamplerHeadroom) {
      rna_sampler.emplace();
    } else {
      SPRING_LOG_INFO(
          "Skipping RNA segment sampling: insufficient memory headroom.");
    }
  }
  uint32_t num_blocks_done = 0;

  // Parsing only touches the item's own buffers, the input streams and the
  // observed summary, so it can run while the previous item is encoded.
  const auto load_item = [&](uint64_t pass,
                             int stream_index) -> stream_step_data {
    stream_step_data loaded;
    load_stream_block(make_item_state(base_state, buffers, pass, stream_index),
                      stream_index, loaded);
    return loaded;
  };

  uint64_t pass = 0;
  int stream_index = 0;
  bool warned_serial_loading = false;
  std::array<uint32_t, 2> original_read_lengths{};
  stream_step_data step = load_item(pass, stream_index);
  std::array<bool, 2> done = {true, true};
  while (true) {
    if (stream_index == 0) {
      done = {true, true};
    }
    done.at(stream_index) = false;
    const prep_state state =
        make_item_state(base_state, buffers, pass, stream_index);
    if (stream_index == 1 && state.id_array_1->size() < step.reads_in_step) {
      state.id_array_1->resize(step.reads_in_step);
    }
    if (*state.apply_poly_at && !cp.encoding.long_flag &&
        step.reads_in_step != 0) {
      auto &length = original_read_lengths.at(stream_index);
      if (num_reads.at(stream_index) == 0) {
        length = state.read_lengths_array->at(0);
      }
      for (uint32_t i = 0; i < step.reads_in_step && length != 0; ++i) {
        if (state.read_lengths_array->at(i) != length) {
          length = 0;
        }
      }
    }
    if (cp.encoding.long_flag) {
      note_step_max_length(state, step);
      max_readlen = std::max(max_readlen,
                             max_read_length_in_step(*state.read_lengths_array,
                                                     step.reads_in_step));
    }
    strip_poly_at_step(state, stream_index, step);
    strip_atac_adapter_step(state, stream_index, step);
    if (!cp.encoding.long_flag) {
      note_step_max_length(state, step);
    }
    strip_index_id_suffix_step(state, stream_index, step);
    strip_cb_prefix_step(state, stream_index, step);
    if (rna_sampler.has_value()) {
      for (uint32_t i = 0; i < step.reads_in_step; ++i) {
        if ((i & kInterruptionCheckMask) == 0) {
          throw_if_interrupted();
        }
        rna_sampler->observe(state.read_array->at(i));
      }
    }
    log_stream_step(stream_index, step, num_blocks_done);
    const uint32_t reads_in_step = step.reads_in_step;
    if (reads_in_step < num_reads_per_step) {
      done.at(stream_index) = true;
    }

    const bool pass_ends = !paired_end || stream_index == 1;
    const bool has_next = !pass_ends || !(done.at(0) && done.at(1));
    const uint64_t next_pass = pass_ends ? pass + 1 : pass;
    const int next_stream = (paired_end && stream_index == 0) ? 1 : 0;
    ScopedThreadStackReservation loader_stack;
    std::future<stream_step_data> next_step;
    const bool load_async = has_next && loader_stack.try_reserve(1);
    if (load_async) {
      next_step =
          std::async(std::launch::async, load_item, next_pass, next_stream);
    } else if (has_next && !warned_serial_loading) {
      Logger::log_warning(
          "Insufficient memory for the preprocessing loader stack; loading "
          "blocks serially.");
      warned_serial_loading = true;
    }

    if (reads_in_step != 0) {
      publish_encoded_step(state, stream_index, num_blocks_done, step,
                           step.id_array, step.fasta_line_segments);
      pack_short_reads_step(state, stream_index, step, step.id_array);
      num_reads.at(stream_index) += reads_in_step;
      max_readlen = std::max(
          max_readlen,
          max_read_length_in_step(*state.read_lengths_array, reads_in_step));
    }
    if (pass_ends) {
      if (paired_end && num_reads.at(0) != num_reads.at(1)) {
        throw std::runtime_error(
            "Number of reads in paired files do not match.");
      }
      if (!has_next) {
        break;
      }
      num_blocks_done += cp.encoding.num_thr;
      throw_if_interrupted();
    }
    step = load_async ? next_step.get() : load_item(next_pass, next_stream);
    if (pass_ends) {
      // The loader is idle here, so the stream offsets are safe to read.
      update_ingest_progress(base_state);
    }
    pass = next_pass;
    stream_index = next_stream;
  }
  if (*base_state.apply_poly_at && !cp.encoding.long_flag &&
      original_read_lengths.at(0) != 0 &&
      original_read_lengths.at(0) <= MAX_READ_LEN &&
      (!paired_end || (original_read_lengths.at(1) != 0 &&
                       original_read_lengths.at(1) <= MAX_READ_LEN))) {
    cp.encoding.rna_fixed_read_lengths = {
        static_cast<uint16_t>(original_read_lengths.at(0)),
        static_cast<uint16_t>(original_read_lengths.at(1))};
  }
  if (rna_sampler.has_value()) {
    cp.encoding.rna_segment_words = rna_sampler->finish();
    SPRING_LOG_DEBUG("RNA segment sample selected " +
                     std::to_string(cp.encoding.rna_segment_words.size()) +
                     " entries.");
  }
}

auto compress_finished_atac_streams(const compression_params &cp,
                                    preprocess_artifact &output_artifact)
    -> void {
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    if (stream_index == 1 && !cp.encoding.paired_end) {
      continue;
    }
    if (!cp.encoding.atac_adapter_stripped) {
      output_artifact.post_encode_side_streams.compressed_atac_adapter_streams
          .at(stream_index)
          .clear();
      continue;
    }
    if (!output_artifact.side_stream_artifact_root.empty()) {
      const std::string suffix = std::to_string(stream_index + 1);
      const std::filesystem::path raw_path =
          output_artifact.side_stream_artifact_root /
          ("atac_adapter_" + suffix + ".raw");
      const std::string adapter_bytes = read_preprocess_file(raw_path);
      std::string compressed_bytes;
      if (!adapter_bytes.empty()) {
        const std::vector<char> compressed = bsc_compress_bytes(
            std::vector<char>(adapter_bytes.begin(), adapter_bytes.end()));
        compressed_bytes.assign(compressed.begin(), compressed.end());
      }
      write_preprocess_file(output_artifact.side_stream_artifact_root /
                                ("atac_adapter_" + suffix + ".bsc"),
                            compressed_bytes);
      std::error_code remove_ec;
      std::filesystem::remove(raw_path, remove_ec);
      if (remove_ec) {
        throw std::runtime_error(
            "Failed to remove raw ATAC adapter artifact '" + raw_path.string() +
            "': " + remove_ec.message());
      }
      continue;
    }
    std::string &adapter_bytes =
        output_artifact.post_encode_side_streams.compressed_atac_adapter_streams
            .at(stream_index);
    if (!adapter_bytes.empty()) {
      const std::vector<char> compressed_adapter_bytes = bsc_compress_bytes(
          std::vector<char>(adapter_bytes.begin(), adapter_bytes.end()));
      adapter_bytes.assign(compressed_adapter_bytes.begin(),
                           compressed_adapter_bytes.end());
    }
  }
}

auto archive_preserve_order_atac(const compression_params &cp,
                                 preprocess_artifact &output_artifact) -> void {
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    if (stream_index == 1 && !cp.encoding.paired_end) {
      continue;
    }
    const std::string adapter_path =
        "atac_adapter_" + std::to_string(stream_index + 1) + ".bin";
    if (!output_artifact.archive_members_disk_dir.empty()) {
      const std::filesystem::path compressed_path =
          output_artifact.side_stream_artifact_root /
          ("atac_adapter_" + std::to_string(stream_index + 1) + ".bsc");
      std::error_code size_ec;
      const uintmax_t compressed_size =
          std::filesystem::file_size(compressed_path, size_ec);
      if (size_ec) {
        throw std::runtime_error("Failed to inspect ATAC adapter artifact '" +
                                 compressed_path.string() +
                                 "': " + size_ec.message());
      }
      if (compressed_size == 0) {
        write_archive_member_file(output_artifact.archive_members_disk_dir,
                                  adapter_path, {});
      } else {
        copy_preprocess_file_to_archive_member(
            compressed_path, adapter_path + ".bsc",
            output_artifact.archive_members_disk_dir);
      }
      continue;
    }
    const std::string &adapter_bytes =
        output_artifact.post_encode_side_streams.compressed_atac_adapter_streams
            .at(stream_index);
    if (adapter_bytes.empty()) {
      output_artifact.archive_members.insert_or_assign(adapter_path,
                                                       std::string());
      continue;
    }
    output_artifact.archive_members.insert_or_assign(adapter_path + ".bsc",
                                                     adapter_bytes);
  }
}

// Stores, for each stream that departs from its default text form, what is
// needed to restore the original bytes.
auto archive_text_format(compression_params &cp,
                         const input_detection_summary &summary,
                         preprocess_artifact &output_artifact) -> void {
  // A checksum of the original bytes only applies when nothing is discarded.
  const bool reproduces_input =
      cp.encoding.preserve_id &&
      (cp.encoding.fasta_mode ||
       (cp.encoding.preserve_quality && !cp.quality.ill_bin_flag &&
        !cp.quality.bin_thr_flag));
  for (std::size_t stream = 0; stream < (cp.encoding.paired_end ? 2U : 1U);
       ++stream) {
    const text_format_recorder &recorder =
        summary.format_notes.at(stream).recorder;
    if (!recorder.has_exceptions()) {
      continue;
    }
    add_archive_member(
        output_artifact.archive_members,
        "format_" + std::to_string(stream + 1) + ".bsc",
        bsc_compress_bytes(recorder.serialize(reproduces_input)));
    cp.encoding.has_text_format = true;
  }
}

void finish_archive_side_streams(const prep_state &state) {
  const auto &cp = *state.cp;
  auto &output_artifact = *state.output_artifact;
  auto &cb_seq_bytes = *state.cb_seq_bytes;
  auto &cb_qual_bytes = *state.cb_qual_bytes;
  auto &atac_adapter_strip_sample = *state.atac_adapter_strip_sample;
  const bool apply_cb_strip = *state.apply_cb_strip;
  const bool maybe_apply_atac_adapter_strip =
      *state.maybe_apply_atac_adapter_strip;

  if (apply_cb_strip && cp.encoding.cb_prefix_stripped &&
      cp.encoding.preserve_order) {
    const std::string cb_sequence =
        state.disk_artifact_dir->empty()
            ? cb_seq_bytes
            : read_preprocess_file(output_artifact.side_stream_artifact_root /
                                   "cb_seq.raw");
    const std::vector<char> compressed_cb_seq = bsc_compress_bytes(
        std::vector<char>(cb_sequence.begin(), cb_sequence.end()));
    add_archive_member(output_artifact.archive_members, "cb_prefix.dna.bsc",
                       compressed_cb_seq);
    if (cp.encoding.preserve_quality) {
      const std::string cb_quality =
          state.disk_artifact_dir->empty()
              ? cb_qual_bytes
              : read_preprocess_file(output_artifact.side_stream_artifact_root /
                                     "cb_qual.raw");
      const std::vector<char> compressed_cb_qual = bsc_compress_bytes(
          std::vector<char>(cb_quality.begin(), cb_quality.end()));
      add_archive_member(output_artifact.archive_members, "cb_prefix.qual.bsc",
                         compressed_cb_qual);
    }
  }
  if (apply_cb_strip && cp.encoding.cb_prefix_stripped &&
      !cp.encoding.preserve_order && state.disk_artifact_dir->empty()) {
    output_artifact.post_encode_side_streams.raw_cb_seq =
        std::move(cb_seq_bytes);
    output_artifact.post_encode_side_streams.raw_cb_qual =
        std::move(cb_qual_bytes);
  }
  if (maybe_apply_atac_adapter_strip &&
      update_atac_adapter_strip_sample(atac_adapter_strip_sample, 0, 0, true, 0,
                                       0.0)) {
    const double avg_stripped_bases_per_read =
        atac_adapter_strip_sample.eligible_reads == 0
            ? 0.0
            : static_cast<double>(atac_adapter_strip_sample.stripped_bases) /
                  static_cast<double>(atac_adapter_strip_sample.eligible_reads);
    SPRING_LOG_DEBUG(
        std::string("ATAC adapter stripping ") +
        (atac_adapter_strip_sample.active ? "would enable" : "disabled") +
        " at end of input after sampling " +
        std::to_string(atac_adapter_strip_sample.eligible_reads) +
        " reads (avg stripped bases/read=" +
        std::to_string(avg_stripped_bases_per_read) + ")");
  }
  if (maybe_apply_atac_adapter_strip) {
    compress_finished_atac_streams(cp, output_artifact);
  }
  if (!cp.encoding.long_flag && cp.encoding.preserve_order &&
      cp.encoding.poly_at_stripped) {
    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      if (stream_index == 1 && !cp.encoding.paired_end) {
        continue;
      }
      const auto count = state.num_reads->at(stream_index);
      if (count > std::numeric_limits<uint32_t>::max()) {
        throw std::runtime_error("RNA tail read count exceeds uint32 range");
      }
      const auto original_length =
          cp.encoding.rna_fixed_read_lengths.at(stream_index);
      const std::string name =
          std::string(original_length != 0 ? "tail_inferred_"
                                           : "tail_sparse_") +
          std::to_string(stream_index + 1) + ".bin.bsc";
      if (!output_artifact.archive_members_disk_dir.empty()) {
        const auto input_path =
            output_artifact.side_stream_artifact_root /
            ("tail_" + std::to_string(stream_index + 1) + ".rawbin");
        if (original_length != 0) {
          const auto inferred = encode_inferred_rna_tails_file(
              input_path, static_cast<uint32_t>(count), original_length);
          const auto compressed = bsc_compress_bytes(
              std::vector<char>(inferred.begin(), inferred.end()));
          write_archive_member_file(
              output_artifact.archive_members_disk_dir, name,
              std::string(compressed.begin(), compressed.end()));
          continue;
        }
        const auto sparse_path =
            output_artifact.side_stream_artifact_root /
            ("tail_sparse_" + std::to_string(stream_index + 1) + ".raw");
        encode_sparse_rna_tails_file(input_path, static_cast<uint32_t>(count),
                                     sparse_path, {});
        const std::string sparse = read_preprocess_file(sparse_path);
        const auto compressed =
            bsc_compress_bytes(std::vector<char>(sparse.begin(), sparse.end()));
        write_archive_member_file(
            output_artifact.archive_members_disk_dir, name,
            std::string(compressed.begin(), compressed.end()));
        continue;
      }
      const auto &raw =
          output_artifact.post_encode_side_streams.raw_tail_streams.at(
              static_cast<size_t>(stream_index));
      const auto sparse =
          original_length != 0
              ? encode_inferred_rna_tails(raw, static_cast<uint32_t>(count), {},
                                          original_length)
              : encode_sparse_rna_tails(raw, static_cast<uint32_t>(count), {});
      add_archive_member(
          output_artifact.archive_members, name,
          bsc_compress_bytes(std::vector<char>(sparse.begin(), sparse.end())));
    }
  }
  if (cp.encoding.preserve_order && cp.encoding.atac_adapter_stripped) {
    archive_preserve_order_atac(cp, output_artifact);
  }
}

auto finish_prepared_input(const prep_state &state) -> void {
  auto &cp = *state.cp;
  const auto &paths = *state.paths;
  const auto &expected_summary = state.expected_summary;
  auto &output_artifact = *state.output_artifact;
  const auto &input_gzip_enabled = *state.input_gzip_enabled;
  auto &input_files = *state.input_files;
  auto &input_streams = *state.input_streams;
  auto &gzip_streams = *state.gzip_streams;
  auto &n_read_streams = *state.n_read_streams;
  auto &n_read_orders = *state.n_read_orders;
  const auto &max_readlen = *state.max_readlen;
  auto &observed_summary = *state.observed_summary;
  auto &num_reads = *state.num_reads;
  auto &num_reads_clean = *state.num_reads_clean;
  const auto &num_reads_per_block = *state.num_reads_per_block;
  const auto &paired_id_code = *state.paired_id_code;
  const auto &paired_id_match = *state.paired_id_match;
  auto &quality_header_has_id_by_stream =
      *state.quality_header_has_id_by_stream;
  finish_archive_side_streams(state);
  close_preprocess_streams(input_files, input_streams, gzip_streams, cp,
                           input_gzip_enabled);
  if (num_reads.at(0) == 0) {
    throw std::runtime_error("No reads found.");
  }

  if (!state.disk_artifact_dir->empty()) {
    if (num_reads.at(0) > std::numeric_limits<uint32_t>::max()) {
      throw std::runtime_error(
          "Mate-1 read count exceeds uint32 range for N-read merge.");
    }
    const std::filesystem::path n_read_output =
        *state.disk_artifact_dir / "n_read.bin";
    const std::filesystem::path n_order_output =
        *state.disk_artifact_dir / "n_read_order.bin";
    {
      std::ofstream output(n_read_output, spring::binary_open_mode());
      if (!output.is_open()) {
        throw std::runtime_error("Failed to create preprocessing artifact '" +
                                 n_read_output.string() + "'.");
      }
      append_preprocess_file_contents(*state.disk_artifact_dir / "n_read_1.bin",
                                      output, n_read_output);
      if (cp.encoding.paired_end) {
        append_preprocess_file_contents(
            *state.disk_artifact_dir / "n_read_2.bin", output, n_read_output);
      }
    }
    {
      std::ofstream output(n_order_output, spring::binary_open_mode());
      if (!output.is_open()) {
        throw std::runtime_error("Failed to create preprocessing artifact '" +
                                 n_order_output.string() + "'.");
      }
      append_preprocess_file_contents(
          *state.disk_artifact_dir / "n_order_1.bin", output, n_order_output);
      if (cp.encoding.paired_end) {
        append_adjusted_preprocess_order(
            *state.disk_artifact_dir / "n_order_2.bin", output, n_order_output,
            static_cast<uint32_t>(num_reads.at(0)));
      }
    }
    output_artifact.reorder_inputs.n_read_file = n_read_output.string();
    output_artifact.reorder_inputs.n_read_order_file = n_order_output.string();
  } else {
    if (!cp.encoding.long_flag && cp.encoding.paired_end) {
      // Shift mate-2 N-read positions by file-1 length before merging the
      // streams.
      merge_paired_n_reads(n_read_streams, n_read_orders, num_reads);
    }

    output_artifact.reorder_inputs.n_read_bytes =
        std::move(n_read_streams.at(0));
    append_n_order_bytes(output_artifact.reorder_inputs.n_read_order_bytes,
                         n_read_orders.at(0));
  }

  remove_redundant_mate_ids(paths, cp, paired_id_match,
                            output_artifact.archive_members, num_reads,
                            num_reads_per_block);
  cp.read_info.paired_id_code = paired_id_code;
  cp.read_info.paired_id_match = paired_id_match;
  cp.read_info.quality_header_has_id = quality_header_has_id_by_stream.at(0);
  cp.read_info.quality_header_has_id_by_stream[0] =
      quality_header_has_id_by_stream.at(0);
  cp.read_info.quality_header_has_id_by_stream[1] =
      cp.encoding.paired_end ? quality_header_has_id_by_stream.at(1) : false;
  if (!cp.encoding.record_text_format) {
    cp.encoding.use_crlf_by_stream[0] =
        observed_summary.use_crlf_by_stream.at(0);
    cp.encoding.use_crlf_by_stream[1] =
        cp.encoding.paired_end ? observed_summary.use_crlf_by_stream.at(1)
                               : false;
  }
  cp.encoding.use_crlf =
      cp.encoding.use_crlf_by_stream[0] ||
      (cp.encoding.paired_end && cp.encoding.use_crlf_by_stream[1]);
  cp.read_info.num_reads =
      static_cast<uint32_t>(num_reads.at(0) + num_reads.at(1));
  cp.read_info.num_reads_clean[0] =
      static_cast<uint32_t>(num_reads_clean.at(0));
  cp.read_info.num_reads_clean[1] =
      static_cast<uint32_t>(num_reads_clean.at(1));
  cp.read_info.max_readlen = max_readlen;

  if (expected_summary != nullptr && !cp.encoding.long_flag &&
      input_summary_differs(*expected_summary, observed_summary)) {
    throw preprocess_retry_exception(observed_summary);
  }

  if (cp.encoding.record_text_format) {
    archive_text_format(cp, observed_summary, output_artifact);
  } else {
    report_input_format_notes(observed_summary, cp.encoding.paired_end);
  }
  if (!state.disk_artifact_dir->empty()) {
    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      const std::string suffix = std::to_string(stream_index + 1);
      append_preprocess_file(
          output_artifact.side_stream_artifact_root /
              ("quality_" + suffix + ".raw"),
          output_artifact.post_encode_side_streams.raw_quality_streams.at(
              stream_index));
      append_preprocess_file(
          output_artifact.side_stream_artifact_root / ("id_" + suffix + ".raw"),
          output_artifact.post_encode_side_streams.raw_id_streams.at(
              stream_index));
      append_preprocess_file(
          output_artifact.side_stream_artifact_root /
              ("tail_" + suffix + ".rawbin"),
          output_artifact.post_encode_side_streams.raw_tail_streams.at(
              stream_index));
      append_preprocess_file(
          output_artifact.side_stream_artifact_root /
              ("atac_adapter_" + suffix + ".bsc"),
          output_artifact.post_encode_side_streams
              .compressed_atac_adapter_streams.at(stream_index));
    }
    append_preprocess_file(output_artifact.side_stream_artifact_root /
                               "cb_seq.raw",
                           output_artifact.post_encode_side_streams.raw_cb_seq);
    append_preprocess_file(
        output_artifact.side_stream_artifact_root / "cb_qual.raw",
        output_artifact.post_encode_side_streams.raw_cb_qual);
    for (const auto &[archive_path, contents] :
         output_artifact.archive_members) {
      write_archive_member_file(*state.disk_artifact_dir / "archive_members",
                                archive_path, contents);
    }
    std::unordered_map<std::string, std::string>().swap(
        output_artifact.archive_members);
  }

  SPRING_LOG_DEBUG(
      "Preprocess complete: num_reads=" +
      std::to_string(cp.read_info.num_reads) +
      ", num_reads_clean_1=" + std::to_string(cp.read_info.num_reads_clean[0]) +
      ", num_reads_clean_2=" + std::to_string(cp.read_info.num_reads_clean[1]) +
      ", max_readlen=" + std::to_string(cp.read_info.max_readlen) +
      ", sequence_crc_1=" + std::to_string(cp.read_info.sequence_crc[0]) +
      ", sequence_crc_2=" + std::to_string(cp.read_info.sequence_crc[1]) +
      ", quality_crc_1=" + std::to_string(cp.read_info.quality_crc[0]) +
      ", quality_crc_2=" + std::to_string(cp.read_info.quality_crc[1]) +
      ", id_crc_1=" + std::to_string(cp.read_info.id_crc[0]) +
      ", id_crc_2=" + std::to_string(cp.read_info.id_crc[1]));

  SPRING_LOG_INFO("Max Read length: " +
                  format_uint_with_commas(cp.read_info.max_readlen));
  SPRING_LOG_INFO("Total number of reads: " +
                  format_uint_with_commas(cp.read_info.num_reads));

  if (cp.encoding.paired_end) {
    SPRING_LOG_INFO("Total number of reads without N: " +
                    format_uint_with_commas(static_cast<uint64_t>(
                        cp.read_info.num_reads_clean[0] +
                        cp.read_info.num_reads_clean[1])));
    SPRING_LOG_INFO(
        "Paired id match code: " +
        std::to_string(static_cast<int>(cp.read_info.paired_id_code)));
  }
}

void initialize_disk_preprocess_artifacts(
    const std::filesystem::path &disk_artifact_dir,
    preprocess_artifact &output_artifact) {
  output_artifact.disk_artifact_root = disk_artifact_dir;
  output_artifact.archive_members_disk_dir =
      disk_artifact_dir / "archive_members";
  output_artifact.side_stream_artifact_root =
      disk_artifact_dir / "side_streams";
  std::error_code side_stream_dir_ec;
  std::filesystem::create_directories(output_artifact.side_stream_artifact_root,
                                      side_stream_dir_ec);
  if (side_stream_dir_ec) {
    throw std::runtime_error(
        "Failed to create preprocessing side-stream directory '" +
        output_artifact.side_stream_artifact_root.string() +
        "': " + side_stream_dir_ec.message());
  }
  output_artifact.reorder_inputs.clean_read_files.at(0) =
      (disk_artifact_dir / "clean_read_1.bin").string();
  output_artifact.reorder_inputs.clean_read_files.at(1) =
      (disk_artifact_dir / "clean_read_2.bin").string();
  for (const int stream_index : {0, 1}) {
    const auto clean_path = std::filesystem::path(
        output_artifact.reorder_inputs.clean_read_files.at(stream_index));
    const std::ofstream clean_file(clean_path, spring::binary_open_mode());
    if (!clean_file.is_open()) {
      throw std::runtime_error("Failed to create preprocessing artifact '" +
                               clean_path.string() + "'.");
    }
  }
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    for (const std::string_view kind : {"quality", "id"}) {
      const auto path =
          output_artifact.side_stream_artifact_root /
          (std::string(kind) + "_" + std::to_string(stream_index + 1) + ".raw");
      const std::ofstream file(path, spring::binary_open_mode());
      if (!file.is_open()) {
        throw std::runtime_error(
            "Failed to create preprocessing side-stream artifact '" +
            path.string() + "'.");
      }
    }
    for (const std::string_view kind : {"tail", "atac_adapter"}) {
      const auto path =
          output_artifact.side_stream_artifact_root /
          (std::string(kind) + "_" + std::to_string(stream_index + 1) +
           (kind == "tail" ? ".rawbin" : ".bsc"));
      const std::ofstream file(path, spring::binary_open_mode());
      if (!file.is_open()) {
        throw std::runtime_error(
            "Failed to create preprocessing side-stream artifact '" +
            path.string() + "'.");
      }
    }
    const auto raw_adapter_path =
        output_artifact.side_stream_artifact_root /
        ("atac_adapter_" + std::to_string(stream_index + 1) + ".raw");
    const std::ofstream raw_adapter_file(raw_adapter_path,
                                         spring::binary_open_mode());
    if (!raw_adapter_file.is_open()) {
      throw std::runtime_error(
          "Failed to create preprocessing side-stream artifact '" +
          raw_adapter_path.string() + "'.");
    }
  }
  for (const std::string_view name : {"cb_seq.raw", "cb_qual.raw"}) {
    const auto path = output_artifact.side_stream_artifact_root / name;
    const std::ofstream file(path, spring::binary_open_mode());
    if (!file.is_open()) {
      throw std::runtime_error(
          "Failed to create preprocessing side-stream artifact '" +
          path.string() + "'.");
    }
  }
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    for (const std::string_view kind : {"n_read", "n_order"}) {
      const auto path =
          disk_artifact_dir /
          (std::string(kind) + "_" + std::to_string(stream_index + 1) + ".bin");
      const std::ofstream file(path, spring::binary_open_mode());
      if (!file.is_open()) {
        throw std::runtime_error("Failed to create preprocessing artifact '" +
                                 path.string() + "'.");
      }
    }
  }
}

auto log_preprocess_start(const std::string &infile_1,
                          const std::string &infile_2,
                          const compression_params &cp, bool fasta_input)
    -> void {
  SPRING_LOG_DEBUG(
      "Preprocess start: input1=" + infile_1 +
      (cp.encoding.paired_end ? (", input2=" + infile_2) : std::string()) +
      ", long_mode=" + std::string(cp.encoding.long_flag ? "true" : "false") +
      ", paired_end=" + std::string(cp.encoding.paired_end ? "true" : "false") +
      ", preserve_order=" +
      std::string(cp.encoding.preserve_order ? "true" : "false") +
      ", preserve_id=" +
      std::string(cp.encoding.preserve_id ? "true" : "false") +
      ", preserve_quality=" +
      std::string(cp.encoding.preserve_quality ? "true" : "false") +
      ", fasta_input=" + std::string(fasta_input ? "true" : "false"));
}

auto input_file_bytes(const std::string &infile_1, const std::string &infile_2,
                      bool paired_end) -> uint64_t {
  uint64_t total_input_bytes = 0;
  total_input_bytes += std::filesystem::exists(infile_1)
                           ? std::filesystem::file_size(infile_1)
                           : 0;
  if (paired_end) {
    total_input_bytes += std::filesystem::exists(infile_2)
                             ? std::filesystem::file_size(infile_2)
                             : 0;
  }
  return total_input_bytes;
}

auto configure_quality_binning(const compression_params &cp,
                               std::array<char, 256> &quality_binning_table)
    -> void {
  if (cp.quality.ill_bin_flag && cp.quality.bin_thr_flag) {
    throw std::runtime_error(
        "Quality modes ill_bin and binary cannot both be enabled.");
  }
  if (cp.quality.ill_bin_flag) {
    generate_illumina_binning_table(quality_binning_table.data());
  }
  if (cp.quality.bin_thr_flag) {
    generate_binary_binning_table(
        quality_binning_table.data(), cp.quality.bin_thr_thr,
        cp.quality.bin_thr_high, cp.quality.bin_thr_low);
  }
}

auto throw_if_input_not_open(
    const compression_params &cp, const std::array<bool, 2> &input_gzip_enabled,
    const std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    const std::array<std::ifstream, 2> &input_files,
    const std::vector<std::string> *memory_inputs) -> void {
  if (memory_inputs != nullptr) {
    return;
  }
  if ((input_gzip_enabled.at(0) &&
       (gzip_streams.at(0) == nullptr || !gzip_streams.at(0)->is_open())) ||
      (!input_gzip_enabled.at(0) && !input_files.at(0).is_open())) {
    throw std::runtime_error("Error opening input file");
  }
  if (cp.encoding.paired_end &&
      ((input_gzip_enabled.at(1) &&
        (gzip_streams.at(1) == nullptr || !gzip_streams.at(1)->is_open())) ||
       (!input_gzip_enabled.at(1) && !input_files.at(1).is_open()))) {
    throw std::runtime_error("Error opening input file");
  }
}

} // namespace

namespace {

void detect_and_log_quality_header_formats(
    const preprocess_paths &paths, compression_params &cp,
    const std::array<bool, 2> &input_gzip_enabled,
    std::array<std::ifstream, 2> &input_files,
    std::array<std::istream *, 2> &input_streams,
    std::array<std::unique_ptr<gzip_istream>, 2> &gzip_streams,
    std::array<bool, 2> &quality_header_has_id_by_stream) {
  detect_quality_header_format(input_files, input_streams, gzip_streams, paths,
                               cp, input_gzip_enabled,
                               quality_header_has_id_by_stream);
  if (cp.encoding.record_text_format) {
    for (std::size_t stream = 0; stream < 2; ++stream) {
      quality_header_has_id_by_stream.at(stream) =
          spring::at(cp.read_info.quality_header_has_id_by_stream, stream);
    }
  }
  SPRING_LOG_DEBUG(
      "Quality header formats: stream1=" +
      std::string(quality_header_has_id_by_stream.at(0) ? "+ID" : "+") +
      (cp.encoding.paired_end
           ? (", stream2=" +
              std::string(quality_header_has_id_by_stream.at(1) ? "+ID" : "+"))
           : std::string()));
}

} // namespace

auto preprocess(const std::string &infile_1, const std::string &infile_2,
                compression_params &cp, const bool &fasta_input,
                ProgressBar *progress,
                const input_detection_summary *expected_summary,
                const std::vector<std::string> *memory_inputs,
                const std::filesystem::path &disk_artifact_dir)
    -> preprocess_artifact {
  if (memory_inputs != nullptr &&
      memory_inputs->size() != (cp.encoding.paired_end ? 2U : 1U)) {
    throw std::runtime_error("Invalid in-memory compression input count.");
  }
  preprocess_artifact output_artifact;
  std::filesystem::path active_disk_artifact_dir;
  if (!disk_artifact_dir.empty()) {
    std::error_code remove_ec;
    std::filesystem::remove_all(disk_artifact_dir, remove_ec);
    if (remove_ec) {
      throw std::runtime_error(
          "Failed to reset preprocessing artifact directory '" +
          disk_artifact_dir.string() + "': " + remove_ec.message());
    }
    std::error_code create_ec;
    std::filesystem::create_directories(disk_artifact_dir, create_ec);
    if (create_ec) {
      throw std::runtime_error(
          "Failed to create preprocessing artifact directory '" +
          disk_artifact_dir.string() + "': " + create_ec.message());
    }
    active_disk_artifact_dir = disk_artifact_dir;
    initialize_disk_preprocess_artifacts(disk_artifact_dir, output_artifact);
  }
  log_preprocess_start(infile_1, infile_2, cp, fasta_input);
  const preprocess_paths paths = build_preprocess_paths(infile_1, infile_2);
  const std::array<bool, 2> input_gzip_enabled = {
      memory_inputs == nullptr && path_has_gzip_suffix(infile_1),
      memory_inputs == nullptr && cp.encoding.paired_end &&
          path_has_gzip_suffix(infile_2),
  };
  std::array<std::ifstream, 2> input_files;
  std::array<std::istream *, 2> input_streams = {nullptr, nullptr};
  std::array<std::unique_ptr<gzip_istream>, 2> gzip_streams{};
  std::array<std::unique_ptr<std::istringstream>, 2> memory_streams{};
  std::array<std::string, 2> n_read_streams;
  std::array<std::vector<uint32_t>, 2> n_read_orders;

  open_preprocess_streams(input_files, input_streams, gzip_streams,
                          memory_streams, paths, cp, input_gzip_enabled,
                          memory_inputs);

  const bool apply_poly_at = should_enable_rna_tail_stripping(cp);

  const bool allow_grouped_atac_adapter_strip =
      grouped_archive_allows_atac_adapter_stripping(cp.read_info.note);
  const bool sc_atac_assay = cp.read_info.assay == "sc-atac";
  const bool maybe_apply_atac_adapter_strip =
      allow_grouped_atac_adapter_strip &&
      (sc_atac_assay
           ? should_consider_sc_atac_adapter_stripping(cp, fasta_input)
           : should_consider_atac_adapter_stripping(
                 cp, fasta_input, allow_grouped_atac_adapter_strip));
  AtacAdapterStripSample atac_adapter_strip_sample;
  if (!maybe_apply_atac_adapter_strip) {
    atac_adapter_strip_sample.decided = true;
  }
  bool atac_adapter_strip_active = false;
  // Reads flushed before the ATAC latch without adapter side-stream bytes.
  // When stripping later activates, pad that many zero-info records so
  // reorder/decompress still see one record per read.
  std::array<uint32_t, 2> atac_adapter_unrecorded_reads = {0, 0};

  if (apply_poly_at) {
    SPRING_LOG_DEBUG("poly-A/T tail stripping enabled (min run length > " +
                     std::to_string(POLY_AT_TAIL_MIN_LEN) + " bp)");
  }

  if (maybe_apply_atac_adapter_strip) {
    SPRING_LOG_DEBUG("ATAC adapter stripping enabled (min overlap >= " +
                     std::to_string(ATAC_ADAPTER_MIN_MATCH) + " bp)");
  }

  // With --I1, cb_prefix_source_external disables R1 prefix stripping.
  const bool apply_cb_strip = should_enable_sc_rna_cb_prefix_stripping(cp);
  const bool maybe_strip_grouped_index_id_suffix =
      should_enable_grouped_sc_rna_index_suffix_stripping(cp);
  // Paired index IDs use I1+I2; I2 is only available after stream 1 is read, so
  // stream-0 ID compression is deferred until both mates can be verified.
  const bool defer_stream0_id_write_for_index_suffix =
      maybe_strip_grouped_index_id_suffix && cp.encoding.paired_end;
  // Latch true on the first fully-matching batch; earlier non-matching batches
  // stay unstripped (decompress skips restore when the stored ID has no
  // trailing ':'). Do not permanently disable on the first miss — that would
  // skip the optimization for the rest of the index archive.
  bool grouped_index_id_suffix_strip_active = false;
  std::vector<std::string> index_id_strip_i1_seqs;
  bool index_id_unstripped_colon_seen = false;
  uint32_t deferred_stream0_id_reads_in_step = 0;

  std::string cb_seq_bytes;
  std::string cb_qual_bytes;
  if (apply_cb_strip) {
    SPRING_LOG_DEBUG(
        "Single-cell R1 prefix stripping enabled (assay=" + cp.read_info.assay +
        ", cb_len=" + std::to_string(cp.encoding.cb_len) + " bp)");
  }

  uint64_t total_input_bytes = 0;
  if (memory_inputs != nullptr) {
    for (const auto &input : *memory_inputs) {
      total_input_bytes += input.size();
    }
  } else {
    total_input_bytes =
        input_file_bytes(infile_1, infile_2, cp.encoding.paired_end);
  }

  uint32_t max_readlen = 0;
  input_detection_summary observed_summary;
  std::array<uint64_t, 2> num_reads = {0, 0};
  std::array<uint64_t, 2> num_reads_clean = {0, 0};
  uint32_t num_reads_per_block = 0;
  if (!cp.encoding.long_flag) {
    num_reads_per_block = cp.encoding.num_reads_per_block;
  } else {
    num_reads_per_block = cp.encoding.num_reads_per_block_long;
  }
  uint8_t paired_id_code = 0;
  bool paired_id_match = false;

  std::array<char, 256> quality_binning_table{};
  configure_quality_binning(cp, quality_binning_table);
  throw_if_input_not_open(cp, input_gzip_enabled, gzip_streams, input_files,
                          memory_inputs);
  detect_paired_id_pattern(input_files, input_streams, gzip_streams, paths, cp,
                           input_gzip_enabled, paired_id_code, paired_id_match);
  if (cp.encoding.paired_end && cp.encoding.preserve_id) {
    SPRING_LOG_DEBUG(
        "Paired ID pattern detection: code=" +
        std::to_string(static_cast<int>(paired_id_code)) +
        ", match=" + std::string(paired_id_match ? "true" : "false"));
  }

  // Detect quality header format ("+ID" vs just "+")
  std::array<bool, 2> quality_header_has_id_by_stream = {false, false};
  detect_and_log_quality_header_formats(
      paths, cp, input_gzip_enabled, input_files, input_streams, gzip_streams,
      quality_header_has_id_by_stream);

  // Initialize integrity digests
  for (int i = 0; i < 2; ++i) {
    c_at(std::span(cp.read_info.sequence_crc), static_cast<std::size_t>(i)) = 0;
    c_at(std::span(cp.read_info.quality_crc), static_cast<std::size_t>(i)) = 0;
    c_at(std::span(cp.read_info.id_crc), static_cast<std::size_t>(i)) = 0;
  }
  if (cp.encoding.num_thr <= 0) {
    throw std::runtime_error("Number of threads must be positive.");
  }

  uint64_t num_reads_per_step = static_cast<uint64_t>(cp.encoding.num_thr) *
                                static_cast<uint64_t>(num_reads_per_block);
  if (num_reads_per_step == 0 ||
      num_reads_per_step > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("Invalid number of reads per preprocessing step.");
  }
  std::vector<uint8_t> paired_id_match_array(
      static_cast<size_t>(cp.encoding.num_thr), 0);

  std::vector<short_read_thread_buffers> short_read_buffers;
  std::string quality_chunk;
  std::string id_chunk;
  ingest_buffers buffers;

  const prep_state state{
      .cp = &cp,
      .paths = &paths,
      .fasta_input = &fasta_input,
      .progress = progress,
      .expected_summary = expected_summary,
      .output_artifact = &output_artifact,
      .input_gzip_enabled = &input_gzip_enabled,
      .input_files = &input_files,
      .input_streams = &input_streams,
      .gzip_streams = &gzip_streams,
      .n_read_streams = &n_read_streams,
      .n_read_orders = &n_read_orders,
      .apply_poly_at = &apply_poly_at,
      .sc_atac_assay = &sc_atac_assay,
      .maybe_apply_atac_adapter_strip = &maybe_apply_atac_adapter_strip,
      .atac_adapter_strip_sample = &atac_adapter_strip_sample,
      .atac_adapter_strip_active = &atac_adapter_strip_active,
      .atac_adapter_unrecorded_reads = &atac_adapter_unrecorded_reads,
      .apply_cb_strip = &apply_cb_strip,
      .maybe_strip_grouped_index_id_suffix =
          &maybe_strip_grouped_index_id_suffix,
      .defer_stream0_id_write_for_index_suffix =
          &defer_stream0_id_write_for_index_suffix,
      .grouped_index_id_suffix_strip_active =
          &grouped_index_id_suffix_strip_active,
      .index_id_strip_i1_seqs = &index_id_strip_i1_seqs,
      .index_id_unstripped_colon_seen = &index_id_unstripped_colon_seen,
      .deferred_stream0_id_reads_in_step = &deferred_stream0_id_reads_in_step,
      .cb_seq_bytes = &cb_seq_bytes,
      .cb_qual_bytes = &cb_qual_bytes,
      .total_input_bytes = &total_input_bytes,
      .max_readlen = &max_readlen,
      .observed_summary = &observed_summary,
      .num_reads = &num_reads,
      .num_reads_clean = &num_reads_clean,
      .num_reads_per_block = &num_reads_per_block,
      .paired_id_code = &paired_id_code,
      .paired_id_match = &paired_id_match,
      .quality_binning_table = &quality_binning_table,
      .quality_header_has_id_by_stream = &quality_header_has_id_by_stream,
      .num_reads_per_step = &num_reads_per_step,
      // The per-step buffers are bound per item in make_item_state().
      .read_array = nullptr,
      .id_array_1 = nullptr,
      .id_array_2 = nullptr,
      .quality_array = nullptr,
      .read_contains_N_array = nullptr,
      .read_lengths_array = nullptr,
      .paired_id_match_array = &paired_id_match_array,
      .short_read_buffers = &short_read_buffers,
      .quality_chunk = &quality_chunk,
      .id_chunk = &id_chunk,
      .disk_artifact_dir = &active_disk_artifact_dir,
  };
  ingest_prepared_input(state, buffers);
  finish_prepared_input(state);

  return output_artifact;
}

} // namespace spring
