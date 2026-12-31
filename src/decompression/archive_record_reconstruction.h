// Declares the short-read, long-read, and packed-sequence archive record
// reconstruction entry points used by Spring's restoration flow.

#ifndef SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
#define SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_

#include "bounded_access.h"
#include "integrity_utils.h"
#include "io_utils.h"
#include "text_format.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

struct compression_params;

struct decompression_archive_artifact {
  std::unordered_map<std::string, std::string> files;
  std::string scratch_dir;

  [[nodiscard]] auto contains(const std::string &path) const -> bool {
    return files.contains(path);
  }

  [[nodiscard]] auto require(const std::string &path) const
      -> const std::string & {
    auto const it = files.find(path);
    if (it == files.end()) {
      throw std::runtime_error("Archive is missing required member: " + path);
    }
    return it->second;
  }
};

/**
 * @brief Represents a single genomic record (from FASTA or FASTQ).
 */
struct ReadRecord {
  std::string id;       ///< Header line as in the source file (with '@' / '>')
  std::string sequence; ///< DNA sequence
  std::string quality;  ///< Phred quality scores (empty for FASTA)
};

struct decompression_digest_buffers {
  std::span<uint32_t, 2> sequence;
  std::span<uint32_t, 2> quality;
  std::span<uint32_t, 2> id;
};

// The canonical form records are written in before formatting is restored.
struct output_text_form {
  bool use_crlf = false;
  bool fasta_mode = false;
  bool quality_header_has_id = false;
};

/**
 * @brief Abstract sink for receiving decompressed records.
 */
class DecompressionSink {
public:
  DecompressionSink() = default;
  DecompressionSink(const DecompressionSink &) = default;
  auto operator=(const DecompressionSink &) -> DecompressionSink & = default;
  DecompressionSink(DecompressionSink &&) = default;
  auto operator=(DecompressionSink &&) -> DecompressionSink & = default;
  virtual ~DecompressionSink() = default;

  // The global progress bar belongs to the thread running a CLI workflow, so
  // sinks fed from another thread must not report on it.
  [[nodiscard]] virtual auto reports_progress() const -> bool { return true; }

  /**
   * @brief Called when a batch of records for a specific stream has been
   * reconstructed.
   */
  // Pointer parameters are separated by integer parameters so adjacent
  // arguments are not implicitly convertible to each other.
  virtual void consume_step(std::string *id_buffer, int stream_index,
                            std::string *read_buffer, uint32_t count,
                            const std::string *quality_buffer) = 0;

  // Optional FASTA blank/wrap layout for the next consume_step. Cleared by the
  // sinks that format records. DNA stays clean; layout restores line breaks.
  void set_fasta_layout_for_next_step(const FastaLineSegments *layout) {
    pending_fasta_layout_ = layout;
  }

  // Restores one stream's original text form (archive format version 3).
  void set_text_format(int stream_index, const output_text_form &form,
                       text_format_restorer restorer) {
    text_formats_.at(static_cast<size_t>(stream_index))
        .emplace(
            text_format_state{.form = form, .restorer = std::move(restorer)});
  }

  // False when a restored stream does not reproduce its recorded lines or
  // checksum. Content digests are checked separately.
  [[nodiscard]] auto text_format_matches() const -> bool {
    return std::ranges::all_of(text_formats_, [](const auto &state) -> bool {
      return !state || !state->used || state->restorer.matches_original();
    });
  }

  /**
   * @brief Finalizes and returns the computed integrity digests.
   */
  void get_digests(const decompression_digest_buffers &output) const {
    std::ranges::copy(sequence_crc_, output.sequence.begin());
    std::ranges::copy(quality_crc_, output.quality.begin());
    std::ranges::copy(id_crc_, output.id.begin());
  }

  void set_digest_length_framed(bool length_framed) {
    digest_length_framed_ = length_framed;
  }

protected:
  [[nodiscard]] auto take_fasta_layout() -> const FastaLineSegments * {
    return std::exchange(pending_fasta_layout_, nullptr);
  }

  [[nodiscard]] auto has_text_format(int stream_index) const -> bool {
    return text_formats_.at(static_cast<size_t>(stream_index)).has_value();
  }

  // Formats records [start, end) of a step in the stream's original form.
  [[nodiscard]] auto
  format_original_text(int stream_index, const std::string *ids,
                       const std::string *reads, const std::string *qualities,
                       uint32_t start, uint32_t end,
                       const FastaLineSegments *layout) -> std::string {
    text_format_state &state =
        *text_formats_.at(static_cast<size_t>(stream_index));
    state.used = true;
    std::string canonical;
    append_fastq_records(canonical, ids, reads, qualities, start, end,
                         state.form.use_crlf, state.form.fasta_mode,
                         state.form.quality_header_has_id, layout);
    return state.restorer.restore(canonical);
  }

  static constexpr uint32_t kTextFormatWindow = 1U << 16U;

  void update_stream_digests(int stream_index, const std::string &sequence,
                             const std::string *quality,
                             const std::string &read_id) {
    update_record_crc(sequence_crc_.at(static_cast<size_t>(stream_index)),
                      sequence, digest_length_framed_);
    if (quality != nullptr) {
      update_record_crc(quality_crc_.at(static_cast<size_t>(stream_index)),
                        *quality, digest_length_framed_);
    }
    update_record_crc(id_crc_.at(static_cast<size_t>(stream_index)), read_id,
                      digest_length_framed_);
  }

private:
  struct text_format_state {
    output_text_form form;
    text_format_restorer restorer;
    bool used = false;
  };

  bool digest_length_framed_ = true;
  std::array<uint32_t, 2> sequence_crc_{};
  std::array<uint32_t, 2> quality_crc_{};
  std::array<uint32_t, 2> id_crc_{};
  const FastaLineSegments *pending_fasta_layout_ = nullptr;
  std::array<std::optional<text_format_state>, 2> text_formats_{};
};

/**
 * @brief Standard sink implementation that writes records to FASTQ/FASTA files.
 */
class FileDecompressionSink : public DecompressionSink {
public:
  FileDecompressionSink(const std::string &outfile_1,
                        const std::string &outfile_2,
                        const compression_params &cp, int decoding_thread_count,
                        const std::array<int, 2> &compression_levels,
                        const std::array<bool, 2> &should_gzip,
                        const std::array<bool, 2> &should_bgzf,
                        const std::array<bool, 2> &write_enabled);
  ~FileDecompressionSink() override;
  FileDecompressionSink(const FileDecompressionSink &) = delete;
  auto operator=(const FileDecompressionSink &)
      -> FileDecompressionSink & = delete;
  FileDecompressionSink(FileDecompressionSink &&) = delete;
  auto operator=(FileDecompressionSink &&) -> FileDecompressionSink & = delete;

  void close();

  void consume_step(std::string *id_buffer, int stream_index,
                    std::string *read_buffer, uint32_t count,
                    const std::string *quality_buffer) override;

private:
  std::array<std::ofstream, 2> output_streams;
  std::array<bool, 2> should_gzip{};
  std::array<bool, 2> should_bgzf{};
  std::array<bool, 2> use_crlf_{};
  std::array<bool, 2> write_enabled_{};
  bool fasta_mode = false;
  std::array<bool, 2> quality_header_has_id_{};
  std::array<int, 2> compression_level_{};
  int num_thr = 0;
  bool paired_end = false;
};

/**
 * @brief Sink that discards all data but computes integrity hashes.
 * Useful for --verify dry-runs.
 */
class NullDecompressionSink : public DecompressionSink {
public:
  void consume_step(std::string *id_buffer, int stream_index,
                    std::string *read_buffer, uint32_t count,
                    const std::string *quality_buffer) override {
    const std::span<std::string> ids(id_buffer, count);
    const std::span<std::string> reads(read_buffer, count);
    const std::span<const std::string> qualities(
        quality_buffer, quality_buffer != nullptr ? count : 0);
    for (uint32_t i = 0; i < count; ++i) {
      update_stream_digests(stream_index, spring::at(reads, i),
                            qualities.empty() ? nullptr
                                              : &spring::at(qualities, i),
                            spring::at(ids, i));
    }
    const FastaLineSegments *layout = take_fasta_layout();
    if (has_text_format(stream_index)) {
      // Formatted only so that the restored bytes can be verified.
      for (uint32_t start = 0; start < count; start += kTextFormatWindow) {
        static_cast<void>(format_original_text(
            stream_index, id_buffer, read_buffer, quality_buffer, start,
            start + std::min(kTextFormatWindow, count - start), layout));
      }
    }
  }
};

// Zero-based, half-open encoded block range. It emits whole blocks, not
// trimmed record ranges, and does not verify whole-stream record digests.
struct decompression_block_range {
  uint32_t first = 0;
  uint32_t end = 0;
};

// Short-read archives reconstruct aligned and unaligned records separately.
void decompress_short(const decompression_archive_artifact &artifact,
                      DecompressionSink &sink, const compression_params &cp,
                      int decoding_thread_count, bool first_block_only = false,
                      std::optional<decompression_block_range> blocks = {});

// Long-read archives store read streams directly, without reference-based
// reconstruction.
void decompress_long(const decompression_archive_artifact &artifact,
                     DecompressionSink &sink, const compression_params &cp,
                     int decoding_thread_count, bool first_block_only = false,
                     std::optional<decompression_block_range> blocks = {});

// Packed reference chunks are decoded once, then concatenated by callers.
auto decompress_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, int encoding_thread_count,
    int decoding_thread_count, const compression_params &cp)
    -> std::vector<std::string>;

} // namespace spring

#endif // SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
