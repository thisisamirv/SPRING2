// Declares the short-read, long-read, and packed-sequence archive record
// reconstruction entry points used by Spring's restoration flow.

#ifndef SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
#define SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_

#include "bounded_access.h"
#include "integrity_utils.h"
#include "io_utils.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {

struct compression_params;

struct decompression_archive_artifact {
  // Archive loading stages populate this aggregate directly.
  // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
  std::unordered_map<std::string, std::string> files;
  std::string scratch_dir;
  // NOLINTEND(misc-non-private-member-variables-in-classes)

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
  std::string id;       ///< Identifier line (excluding '@' or '>')
  std::string sequence; ///< DNA sequence
  std::string quality;  ///< Phred quality scores (empty for FASTA)
};

struct decompression_digest_buffers {
  std::span<uint32_t, 2> sequence;
  std::span<uint32_t, 2> quality;
  std::span<uint32_t, 2> id;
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

  /**
   * @brief Called when a batch of records for a specific stream has been
   * reconstructed.
   */
  // Pointer parameters are separated by integer parameters so adjacent
  // arguments are not implicitly convertible to each other.
  virtual void consume_step(std::string *id_buffer, int stream_index,
                            std::string *read_buffer, uint32_t count,
                            const std::string *quality_buffer) = 0;

  // Optional FASTA blank/wrap layout for the next consume_step. Default:
  // ignore.
  virtual void
  set_fasta_layout_for_next_step(const FastaLineSegments * /*unused*/) {}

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
  void update_stream_digests(int stream_index, const std::string &sequence,
                             const std::string *quality,
                             const std::string &id) {
    update_record_crc(sequence_crc_.at(static_cast<size_t>(stream_index)),
                      sequence, digest_length_framed_);
    if (quality != nullptr) {
      update_record_crc(quality_crc_.at(static_cast<size_t>(stream_index)),
                        *quality, digest_length_framed_);
    }
    update_record_crc(id_crc_.at(static_cast<size_t>(stream_index)), id,
                      digest_length_framed_);
  }

private:
  bool digest_length_framed_ = true;
  std::array<uint32_t, 2> sequence_crc_{};
  std::array<uint32_t, 2> quality_crc_{};
  std::array<uint32_t, 2> id_crc_{};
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

  // Optional per-read FASTA line-segment layout for the next consume_step.
  // Cleared after consume. DNA stays clean; layout restores blank/wrap lines.
  void
  set_fasta_layout_for_next_step(const FastaLineSegments *layout) override {
    pending_fasta_layout_ = layout;
  }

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
  const FastaLineSegments *pending_fasta_layout_ = nullptr;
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
  }
};

// Short-read archives reconstruct aligned and unaligned records separately.
void decompress_short(const decompression_archive_artifact &artifact,
                      DecompressionSink &sink, const compression_params &cp,
                      int decoding_thread_count);

// Long-read archives store read streams directly, without reference-based
// reconstruction.
void decompress_long(const decompression_archive_artifact &artifact,
                     DecompressionSink &sink, const compression_params &cp,
                     int decoding_thread_count);

// Packed reference chunks are decoded once, then concatenated by callers.
auto decompress_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, int encoding_thread_count,
    int decoding_thread_count, const compression_params &cp)
    -> std::vector<std::string>;

} // namespace spring

#endif // SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
