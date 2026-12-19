// Declares the short-read, long-read, and packed-sequence archive record
// reconstruction entry points used by Spring's restoration flow.

#ifndef SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
#define SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_

#include "integrity_utils.h"
#include "io_utils.h"
#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {

struct compression_params;

struct decompression_archive_artifact {
  std::unordered_map<std::string, std::string> files;
  std::string scratch_dir;

  [[nodiscard]] bool contains(const std::string &path) const {
    return files.contains(path);
  }

  [[nodiscard]] const std::string &require(const std::string &path) const {
    auto it = files.find(path);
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

/**
 * @brief Abstract sink for receiving decompressed records.
 */
class DecompressionSink {
public:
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
  virtual void set_fasta_layout_for_next_step(const FastaLineSegments *) {}

  /**
   * @brief Finalizes and returns the computed integrity digests.
   */
  void get_digests(uint32_t seq_crc[2], uint32_t qual_crc[2],
                   uint32_t id_crc[2]) const {
    for (int i = 0; i < 2; ++i) {
      seq_crc[i] = sequence_crc_[i];
      qual_crc[i] = quality_crc_[i];
      id_crc[i] = id_crc_[i];
    }
  }

  void set_digest_length_framed(bool length_framed) {
    digest_length_framed_ = length_framed;
  }

protected:
  void update_stream_digests(int stream_index, const std::string &sequence,
                             const std::string *quality,
                             const std::string &id) {
    update_record_crc(sequence_crc_[stream_index], sequence,
                      digest_length_framed_);
    if (quality != nullptr) {
      update_record_crc(quality_crc_[stream_index], *quality,
                        digest_length_framed_);
    }
    update_record_crc(id_crc_[stream_index], id, digest_length_framed_);
  }

  bool digest_length_framed_ = true;
  uint32_t sequence_crc_[2] = {0, 0};
  uint32_t quality_crc_[2] = {0, 0};
  uint32_t id_crc_[2] = {0, 0};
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
  std::ofstream output_streams[2];
  bool should_gzip[2] = {};
  bool should_bgzf[2] = {};
  bool use_crlf_[2] = {};
  bool write_enabled_[2] = {};
  bool fasta_mode = false;
  bool quality_header_has_id_[2] = {};
  int compression_level_[2] = {};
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
    for (uint32_t i = 0; i < count; ++i) {
      update_stream_digests(stream_index, read_buffer[i],
                            quality_buffer ? &quality_buffer[i] : nullptr,
                            id_buffer[i]);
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
std::vector<std::string> decompress_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, int encoding_thread_count,
    int decoding_thread_count, const compression_params &cp);

} // namespace spring

#endif // SPRING_ARCHIVE_RECORD_RECONSTRUCTION_H_
