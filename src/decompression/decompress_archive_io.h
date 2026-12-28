// Declares archive-loading helpers used by decompression separately from the
// record reconstruction loops.

#ifndef SPRING_DECOMPRESS_ARCHIVE_IO_H_
#define SPRING_DECOMPRESS_ARCHIVE_IO_H_

#include "archive_record_reconstruction.h"
#include "params.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace spring {

struct reference_chunk {
  uint64_t start_offset = 0;
  uint64_t size = 0;
  std::string owned_data;
  const char *data = nullptr;
};

auto archive_member_bytes(const decompression_archive_artifact &artifact,
                          const std::string &member_name) -> std::vector<char>;

auto decompress_archive_bsc_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name) -> std::vector<char>;

auto decompress_legacy_archive_bsc_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name) -> std::vector<char>;

void decompress_legacy_archive_bsc_str_array_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name, std::string *string_array,
    uint32_t num_strings, uint32_t *string_lengths);

void decompress_legacy_archive_id_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name, std::string *id_array, uint32_t num_ids);

class memory_cursor {
public:
  explicit memory_cursor(const std::vector<char> &bytes) : bytes_(bytes) {}

  template <typename T> auto read(const std::string &label) -> T {
    ensure_available(sizeof(T), label);
    T value{};
    std::memcpy(&value, bytes_.subspan(offset_, sizeof(T)).data(), sizeof(T));
    offset_ += sizeof(T);
    return value;
  }

  auto read_char(const std::string &label) -> char { return read<char>(label); }

  void read_bytes(char *destination, size_t count, const std::string &label) {
    ensure_available(count, label);
    if (count > 0) {
      std::memcpy(destination, bytes_.subspan(offset_, count).data(), count);
      offset_ += count;
    }
  }

  // Validates the length against the remaining bytes before allocating, so a
  // corrupt length cannot request a huge string.
  void read_string(std::string &destination, size_t count,
                   const std::string &label) {
    ensure_available(count, label);
    if (count == 0) {
      destination.clear();
      return;
    }
    destination.assign(bytes_.subspan(offset_, count).data(), count);
    offset_ += count;
  }

  [[nodiscard]] auto read_line(const std::string &label) -> std::string {
    if (offset_ >= bytes_.size()) {
      throw std::runtime_error("Corrupt archive: truncated " + label);
    }
    const char *begin = bytes_.subspan(offset_).data();
    const size_t remaining_bytes = remaining();
    const void *newline_ptr = std::memchr(begin, '\n', remaining_bytes);
    if (newline_ptr == nullptr) {
      throw std::runtime_error("Corrupt archive: truncated " + label);
    }
    const size_t line_len =
        static_cast<size_t>(static_cast<const char *>(newline_ptr) - begin);
    std::string line(begin, line_len);
    offset_ += line_len + 1;
    return line;
  }

  [[nodiscard]] auto remaining() const -> size_t {
    return offset_ <= bytes_.size() ? bytes_.size() - offset_ : 0;
  }

  [[nodiscard]] auto exhausted() const -> bool { return remaining() == 0; }

  void ensure_exhausted(const std::string &label) const {
    if (!exhausted()) {
      throw std::runtime_error("Corrupt archive: trailing bytes remain in " +
                               label + " (" + std::to_string(remaining()) +
                               " bytes)");
    }
  }

private:
  void ensure_available(size_t count, const std::string &label) const {
    // Avoid size_t wrap in offset_ + count > size().
    if (offset_ > bytes_.size() || count > bytes_.size() - offset_) {
      throw std::runtime_error("Corrupt archive: truncated " + label);
    }
  }

  std::span<const char> bytes_;
  size_t offset_ = 0;
};

auto slice_monolithic_id_blocks(const decompression_archive_artifact &artifact,
                                const std::string &member_name,
                                std::span<const uint64_t> file_len_thr,
                                uint32_t num_reads,
                                uint32_t num_reads_per_block)
    -> std::vector<std::string>;

auto make_decompress_step_log_message(const char *label,
                                      uint32_t num_reads_done,
                                      uint32_t num_reads_cur_step,
                                      uint32_t num_blocks_done) -> std::string;

class reference_sequence_store {
public:
  reference_sequence_store(const reference_sequence_store &) = delete;
  auto operator=(const reference_sequence_store &)
      -> reference_sequence_store & = delete;
  reference_sequence_store(reference_sequence_store &&) = delete;
  auto operator=(reference_sequence_store &&)
      -> reference_sequence_store & = delete;

  reference_sequence_store(const decompression_archive_artifact &artifact,
                           const std::string &packed_seq_path,
                           int encoding_thread_count, int decode_thread_count,
                           const compression_params &cp);
  ~reference_sequence_store() = default;

  struct read_request {
    uint64_t start_offset = 0;
    uint32_t length = 0;
  };

  [[nodiscard]] auto read(read_request request) const -> std::string;

private:
  [[nodiscard]] auto find_chunk_index(uint64_t offset) const -> size_t;

  std::vector<uint64_t> start_offsets_;
  std::vector<reference_chunk> chunks_;
  uint64_t total_size_ = 0;
};

auto block_file_path(const std::string &base_path, uint32_t block_num)
    -> std::string;

auto compressed_block_file_path(const std::string &base_path,
                                uint32_t block_num) -> std::string;

auto compute_thread_read_count(uint32_t step_read_count,
                               uint32_t num_reads_per_block, uint64_t thread_id)
    -> uint32_t;

auto decode_packed_sequence_chunk_bytes(
    const std::vector<char> &packed_bytes, int encoding_thread_id,
    uint64_t num_bases, bool bisulfite_ternary,
    char bisulfite_ternary_escape_base = 'C') -> std::string;

struct reads_per_step_request {
  uint32_t num_reads = 0;
  uint32_t num_reads_per_block = 0;
  int thread_count = 0;
  bool paired_end = false;
};

struct current_step_request {
  uint32_t num_reads = 0;
  uint32_t num_reads_done = 0;
  uint64_t num_reads_per_step = 0;
  bool paired_end = false;
};

auto compute_num_reads_per_step(const reads_per_step_request &request)
    -> uint64_t;

auto compute_num_reads_cur_step(const current_step_request &request)
    -> uint32_t;

auto resolve_archive_encoding_thread_count(const compression_params &cp) -> int;

// Validates metadata block size (>0) and, for PE, that num_reads is even.
[[nodiscard]] auto resolve_num_reads_per_block(const compression_params &cp,
                                               bool long_mode) -> uint32_t;

inline constexpr std::size_t kNoiseTableByteValues =
    static_cast<std::size_t>(std::numeric_limits<uint8_t>::max()) + 1;
using decoded_noise_lookup =
    std::array<std::array<char, kNoiseTableByteValues>, kNoiseTableByteValues>;

// 256×256 so apply_noise_codes_to_read can index any uint8_t safely; unset
// entries stay '\0' and are rejected as invalid noise codes.
void set_dec_noise_array(decoded_noise_lookup &dec_noise);

} // namespace spring

#endif // SPRING_DECOMPRESS_ARCHIVE_IO_H_
