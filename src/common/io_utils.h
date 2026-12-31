// Declares binary and compressed I/O helpers used across preprocessing,
// archive assembly, and decompression.

#ifndef SPRING_IO_UTILS_H_
#define SPRING_IO_UTILS_H_

#include "params.h"
#include "text_format.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <istream>
#include <limits>
#include <streambuf>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>

namespace spring {

namespace detail {
auto checked_sequence_length(std::size_t length, std::string_view format)
    -> uint32_t;
} // namespace detail

// Gzip stream wrappers.
class gzip_istreambuf : public std::streambuf {
public:
  gzip_istreambuf();
  explicit gzip_istreambuf(const std::string &path);
  gzip_istreambuf(const gzip_istreambuf &) = delete;
  auto operator=(const gzip_istreambuf &) -> gzip_istreambuf & = delete;
  gzip_istreambuf(gzip_istreambuf &&) = delete;
  auto operator=(gzip_istreambuf &&) -> gzip_istreambuf & = delete;
  ~gzip_istreambuf() override;

  auto open(const std::string &path) -> bool;
  void close();
  [[nodiscard]] auto is_open() const -> bool;
  [[nodiscard]] auto compressed_offset() const -> uint64_t;

protected:
  auto underflow() -> int_type override;

private:
  static constexpr std::size_t kBufferSize = 1U << 15U;
  gzFile file_;
  std::array<char, kBufferSize> buffer_{};
};

class gzip_istream : public std::istream {
public:
  gzip_istream();
  explicit gzip_istream(const std::string &path);
  gzip_istream(const gzip_istream &) = delete;
  auto operator=(const gzip_istream &) -> gzip_istream & = delete;
  gzip_istream(gzip_istream &&) = delete;
  auto operator=(gzip_istream &&) -> gzip_istream & = delete;
  ~gzip_istream() override = default;

  auto open(const std::string &path) -> bool;
  void close();
  [[nodiscard]] auto is_open() const -> bool;
  [[nodiscard]] auto compressed_offset() const -> uint64_t;

private:
  gzip_istreambuf buffer_;
};

auto gzip_compress_string(const std::string &input, int level) -> std::string;

// Per-read FASTA sequence line lengths (0 = blank line). Empty / single full
// length means "write the clean DNA as one line" (default).
using FastaLineSegments = std::vector<std::vector<uint32_t>>;

auto fasta_line_segments_are_trivial(const std::vector<uint32_t> &segments,
                                     std::size_t sequence_length) -> bool;

auto build_fasta_layout_block_bytes(const FastaLineSegments &segments,
                                    uint32_t start_index, uint32_t num_reads)
    -> std::vector<char>;

auto build_fasta_layout_block_bytes_v3(const FastaLineSegments &segments,
                                       uint32_t start_index, uint32_t num_reads)
    -> std::vector<char>;

void decode_fasta_layout_block_bytes(
    std::string_view bytes, uint32_t num_reads, FastaLineSegments &segments_out,
    uint32_t archive_format_version = ARCHIVE_FORMAT_VERSION_V2);

// Per-input-stream observations made while records are ingested. Content and
// record digests are unaffected by any of these.
struct fastq_format_notes {
  // The '+' line form the archive stores as the default.
  bool plus_repeats_id = false;
  bool saw_crlf_line = false;
  bool saw_lf_line = false;
  bool nonstandard_plus = false;
  bool missing_final_newline = false;
  bool trailing_blank_line = false;
  // Set to capture departures from the default form for byte-exact output.
  bool record_format = false;
  text_format_recorder recorder;
};

// True when the stream has no more input (peeks only, never consumes).
auto input_exhausted(std::istream &stream) -> bool;

// FASTQ block helpers.
auto read_fastq_block(
    std::istream *input_stream, std::string *id_array, std::string *read_array,
    std::string *quality_array, const uint32_t &num_reads,
    const bool &fasta_flag, uint32_t *read_lengths = nullptr,
    uint8_t *read_contains_n = nullptr, uint32_t *sequence_crc = nullptr,
    uint32_t *quality_crc = nullptr, uint32_t *id_crc = nullptr,
    bool validate_quality_length = false, bool *saw_crlf = nullptr,
    FastaLineSegments *fasta_line_segments = nullptr,
    fastq_format_notes *format_notes = nullptr) -> uint32_t;

void write_fastq_block(std::ofstream &output_stream, std::string *id_array,
                       std::string *read_array,
                       const std::string *quality_array,
                       const uint32_t &num_reads, const int &num_thr,
                       const bool &gzip_flag, const bool &bgzf_flag,
                       const int &compression_level, bool use_crlf,
                       bool fasta_mode, bool quality_header_has_id = false,
                       const FastaLineSegments *fasta_line_segments = nullptr);

// Appends records [start, end) in the canonical output form.
void append_fastq_records(std::string &output_buffer,
                          const std::string *id_array,
                          const std::string *read_array,
                          const std::string *quality_array, uint32_t start,
                          uint32_t end, bool use_crlf, bool fasta_mode,
                          bool quality_header_has_id,
                          const FastaLineSegments *fasta_line_segments);

// Writes already formatted text, compressing it on up to num_thr threads. A
// BGZF stream still needs write_bgzf_eof() after the last chunk of a step.
void write_text_block(std::ofstream &output_stream, const std::string &text,
                      int num_thr, bool gzip_flag, bool bgzf_flag,
                      int compression_level);

void write_bgzf_eof(std::ofstream &output_stream);

void write_bgzf_fastq_block(
    std::ofstream &output_stream, const std::string *id_array,
    const std::string *read_array, const std::string *quality_array,
    const uint32_t &num_reads, const int &num_thr, const int &compression_level,
    bool use_crlf, bool fasta_mode, bool quality_header_has_id = false,
    const FastaLineSegments *fasta_line_segments = nullptr);

// ID stream helpers (using libbsc).
auto compress_id_block_bytes(std::string *id_array, const uint32_t &num_ids,
                             bool pack_only = false) -> std::vector<char>;
// Guards against stale call sites still passing the removed compression_level
// argument: an int third argument would otherwise silently convert to
// pack_only instead of failing to compile.
auto compress_id_block_bytes(std::string *id_array, const uint32_t &num_ids,
                             int, bool pack_only = false)
    -> std::vector<char> = delete;

void decompress_id_block_bytes(std::string_view input_bytes,
                               std::string_view input_label,
                               std::string *id_array, const uint32_t &num_ids,
                               bool pack_only = false);

// Quality helpers.
auto bsc_str_array_compress_bytes(std::string *string_array,
                                  uint32_t num_strings,
                                  uint32_t const *string_lengths)
    -> std::vector<char>;

void quantize_quality(std::string *quality_array, const uint32_t &num_lines,
                      const char *quantization_table);

// Callers must provide a 256-entry table; high bytes map to the top bin.
void generate_illumina_binning_table(char *illumina_binning_table);

void generate_binary_binning_table(char *binary_binning_table, unsigned int thr,
                                   unsigned int high, unsigned int low);

// Reliability helpers.
auto bsc_compress_bytes(const std::vector<char> &input_bytes)
    -> std::vector<char>;

auto bsc_decompress_bytes(
    const std::vector<char> &input_bytes,
    std::size_t max_output_bytes = std::numeric_limits<std::size_t>::max())
    -> std::vector<char>;

void safe_bsc_str_array_decompress_bytes(std::string_view input_bytes,
                                         std::string_view input_label,
                                         std::string *string_array,
                                         uint32_t num_strings,
                                         uint32_t *string_lengths);

auto bsc_str_array_decompress_flat_bytes(std::string_view input_bytes,
                                         std::string_view input_label,
                                         uint32_t max_output_bytes)
    -> std::string;

// Detailed Gzip probing.
void extract_gzip_detailed_info(const std::string &path, bool &is_gzipped,
                                uint8_t &flg, uint32_t &mtime, uint8_t &xfl,
                                uint8_t &gzip_os, std::string &name,
                                bool &is_bgzf, uint16_t &bgzf_block_size,
                                uint64_t &uncompressed_size,
                                uint64_t &compressed_size,
                                uint32_t &member_count);

} // namespace spring

#endif // SPRING_IO_UTILS_H_
