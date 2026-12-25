// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Writes
// reordered alignment-related streams, unaligned payloads, and per-block
// compressed outputs that become part of the final Spring archive.

#include "stream_reordering.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "decompress_archive_io.h"
#include "libbsc.h"
#include "params.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include "resource/memory_budget.h"
#include "rna_segment_dictionary.h"
#include "rna_split_reference.h"
#include "rna_stream_codecs.h"
#include "stream_modes.h"
#include "thread_pool.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <istream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

namespace {

#pragma pack(push, 1)
struct bsc_block_header {
  std::int64_t block_offset;
  signed char record_size;
  signed char sorting_contexts;
};
#pragma pack(pop)

struct reordered_stream_paths {
  std::string flag_path;
  std::string position_path;
  std::string mate_position_path;
  std::string orientation_path;
  std::string mate_orientation_path;
  std::string read_length_path;
  std::string unaligned_path;
  std::string noise_path;
  std::string noise_position_path;
  std::string order_path;
};

struct output_block_buffers {
  std::vector<char> flag_bytes;
  std::vector<char> position_bytes;
  std::vector<char> noise_bytes;
  std::vector<char> noise_position_bytes;
  std::vector<char> orientation_bytes;
  std::vector<char> unaligned_bytes;
  std::vector<char> read_length_bytes;
  std::vector<char> mate_position_bytes;
  std::vector<char> mate_orientation_bytes;
};

struct rna_segment_context {
  RnaSegmentDictionary dictionary;
  std::vector<char> serialized;
  bool enabled;
  bool preserve_order;
  std::unique_ptr<RnaSplitReference> split_reference;

  rna_segment_context(const compression_params &cp,
                      std::string compressed_reference)
      : dictionary(cp.encoding.rna_segment_words),
        enabled(cp.read_info.assay == "rna" || cp.read_info.assay == "sc-rna"),
        preserve_order(cp.encoding.preserve_order) {
    if (!dictionary.empty()) {
      serialized = dictionary.serialize();
    }
    if (enabled && !compressed_reference.empty()) {
      decompression_archive_artifact artifact;
      artifact.files.emplace("read_seq.bin.bsc",
                             std::move(compressed_reference));
      split_reference =
          std::make_unique<RnaSplitReference>(decompress_unpack_seq_chunks(
              artifact, "read_seq.bin", cp.encoding.num_thr,
              cp.encoding.num_thr, cp));
    }
  }
};

std::mutex rna_compression_mutex;

auto rna_reference_fits_budget(const compression_params &cp,
                               uint64_t compressed_size) -> bool {
  if ((cp.read_info.assay != "rna" && cp.read_info.assay != "sc-rna") ||
      compressed_size == 0) {
    return false;
  }
  const std::span lengths(cp.read_info.file_len_seq_thr);
  if (cp.encoding.num_thr < 0 ||
      static_cast<std::size_t>(cp.encoding.num_thr) > lengths.size()) {
    throw std::runtime_error("Invalid RNA reference chunk count");
  }
  uint64_t bases = 0;
  for (int i = 0; i < cp.encoding.num_thr; ++i) {
    const auto length = lengths[static_cast<std::size_t>(i)];
    if (length > (std::numeric_limits<uint64_t>::max() - bases)) {
      throw std::runtime_error("RNA reference size exceeds supported range");
    }
    bases += length;
  }
  constexpr uint64_t kHeadroom = 288ULL * 1024 * 1024;
  if (bases > (std::numeric_limits<uint64_t>::max() - kHeadroom) / 3 ||
      compressed_size >
          (std::numeric_limits<uint64_t>::max() - kHeadroom - bases * 3) / 3) {
    return false;
  }
  const bool fits = memory_budget_available_bytes() >=
                    kHeadroom + bases * 3 + compressed_size * 3;
  if (!fits) {
    SPRING_LOG_DEBUG(
        "Skipping RNA split reference: insufficient memory headroom.");
  }
  return fits;
}

auto load_rna_disk_reference(const compression_params &cp,
                             const std::string &artifact_root_dir)
    -> std::string {
  if (cp.read_info.assay != "rna" && cp.read_info.assay != "sc-rna") {
    return {};
  }
  const auto count_path = std::filesystem::path(artifact_root_dir) / "meta" /
                          "unaligned_char_count.txt";
  std::ifstream count_input(count_path);
  uint64_t unaligned_count = 0;
  if (!(count_input >> unaligned_count)) {
    throw std::runtime_error("Failed to read RNA unaligned size '" +
                             count_path.string() + "'.");
  }
  if (unaligned_count < 32) {
    return {};
  }
  const auto path = std::filesystem::path(artifact_root_dir) /
                    "archive_members" / "read_seq.bin.bsc";
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) {
    throw std::runtime_error("Failed to inspect RNA reference '" +
                             path.string() + "': " + ec.message());
  }
  if (!rna_reference_fits_budget(cp, size)) {
    return {};
  }
  if (size > std::numeric_limits<std::size_t>::max() ||
      size >
          static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
    throw std::runtime_error("RNA reference is too large to load.");
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Failed to open RNA reference '" + path.string() +
                             "'.");
  }
  std::string bytes(static_cast<std::size_t>(size), '\0');
  input.read(bytes.data(), static_cast<std::streamsize>(size));
  if (!input) {
    throw std::runtime_error("Failed to read RNA reference '" + path.string() +
                             "'.");
  }
  return bytes;
}

#pragma pack(push, 1)
struct staged_stream_record_header {
  uint32_t relative_slot;
  uint16_t read_length;
  uint16_t noise_count;
  uint8_t flags;
  char orientation;
  uint64_t position;
};
#pragma pack(pop)

// Fraction of the compression memory budget the scatter phase may hold as
// in-RAM per-block buffers. Kept conservative so those buffers can coexist
// with the parallel rebuild's working set and the accumulated compressed
// block outputs without risking OOM.
constexpr double kScatterBufferBudgetFraction = 0.4;
// Fallback cap when no memory budget is supplied, so records are still batched
// into large flushes instead of one open/close per read.
constexpr uint64_t kDefaultScatterBufferCapBytes = 4ULL * 1024 * 1024 * 1024;
constexpr int64_t kMaxStoredMateDelta = 32767;

auto libbsc_input(const std::vector<char> &bytes) -> const unsigned char * {
  // libbsc's C API takes unsigned char* for an untyped byte buffer.
  return unsigned_byte_ptr(bytes.data());
}

auto pair_read_flag(const bool first_aligned, const bool second_aligned,
                    const int64_t mate_position_delta) -> int {
  if (first_aligned && second_aligned && mate_position_delta >= 0 &&
      mate_position_delta < kMaxStoredMateDelta) {
    return 0;
  }
  if (first_aligned && second_aligned) {
    return 1;
  }
  if (first_aligned && !second_aligned) {
    return 3;
  }
  if (!first_aligned && second_aligned) {
    return 4;
  }
  return 2;
}

struct staged_read_state {
  bool present = false;
  bool aligned = false;
  uint16_t read_length = 0;
  char orientation = '\0';
  uint64_t position = 0;
  std::string noise_codes;
  std::vector<uint16_t> noise_positions;
  std::string unaligned_bytes;
};

struct staged_pair_slot_state {
  staged_read_state read_1;
  staged_read_state read_2;
};

struct block_range {
  uint64_t begin;
  uint64_t end;
  bool valid;
};

template <typename T>
void append_binary(std::vector<char> &buffer, const T &value);

auto compress_output_block(const output_block_buffers &block_buffers,
                           const reordered_stream_paths &paths,
                           uint64_t block_num, bool paired_end,
                           const rna_segment_context &rna)
    -> std::unordered_map<std::string, std::string>;

auto block_file_path(const std::string &base_path, const uint64_t block_num)
    -> std::string {
  return base_path + '.' + std::to_string(block_num);
}

auto compressed_block_file_path(const std::string &base_path,
                                const uint64_t block_num) -> std::string {
  return block_file_path(base_path, block_num) + ".bsc";
}

auto stream_scratch_block_path(const std::string &scratch_root_dir,
                               const uint64_t block_num) -> std::string {
  return (std::filesystem::path(scratch_root_dir) /
          ("block." + std::to_string(block_num) + ".bin"))
      .string();
}

void reset_directory(const std::string &path) {
  std::error_code remove_ec;
  std::filesystem::remove_all(path, remove_ec);
  if (remove_ec) {
    throw std::runtime_error("Failed to clear stream scratch directory '" +
                             path + "': " + remove_ec.message());
  }

  std::error_code create_ec;
  std::filesystem::create_directories(path, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create stream scratch directory '" +
                             path + "': " + create_ec.message());
  }
}

// Appends a fully-assembled per-block scatter buffer to its scratch file with a
// single open/write/close. Records within a block are order-independent (the
// rebuild places each by its relative slot), so buffers may be flushed in any
// number of batches.
void append_buffer_to_scratch(const std::filesystem::path &path,
                              std::span<const char> bytes) {
  std::ofstream output(path, binary_open_mode(std::ios::app));
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open stream scratch file '" +
                             path.string() + "'.");
  }
  write_disk_bytes(output, path, {bytes.data(), bytes.size()});
}

// Reads an entire spilled scratch block into memory, returning empty bytes when
// the block produced no records (its file was never created).
auto read_scratch_block_bytes(const std::string &path) -> std::string {
  std::ifstream input(path, binary_open_mode(std::ios::ate));
  if (!input.is_open()) {
    return {};
  }
  const std::streamoff size = input.tellg();
  if (size <= 0) {
    return {};
  }
  std::string bytes(static_cast<size_t>(size), '\0');
  input.seekg(0);
  input.read(bytes.data(), size);
  if (!input) {
    throw std::runtime_error("Failed to read stream scratch block '" + path +
                             "'.");
  }
  return bytes;
}

// Read-only stream buffer over an existing byte range, letting the block parser
// consume in-RAM scatter buffers and spilled files through one code path
// without copying.
struct span_streambuf : std::streambuf {
  explicit span_streambuf(std::span<char> bytes) {
    // streambuf::setg requires a one-past-the-end pointer.
    setg(bytes.data(), bytes.data(), std::to_address(bytes.end()));
  }
};

auto read_uint16(std::ifstream &input, const char *label) -> uint16_t {
  uint16_t value = 0;
  input.read(byte_ptr(&value), sizeof(value));
  if (!input) {
    throw std::runtime_error(std::string("Failed to read ") + label + ".");
  }
  return value;
}

auto read_uint32(std::ifstream &input, const char *label) -> uint32_t {
  uint32_t value = 0;
  input.read(byte_ptr(&value), sizeof(value));
  if (!input) {
    throw std::runtime_error(std::string("Failed to read ") + label + ".");
  }
  return value;
}

auto read_uint64(std::ifstream &input, const char *label) -> uint64_t {
  uint64_t value = 0;
  input.read(byte_ptr(&value), sizeof(value));
  if (!input) {
    throw std::runtime_error(std::string("Failed to read ") + label + ".");
  }
  return value;
}

auto read_char(std::ifstream &input, const char *label) -> char {
  char value = '\0';
  input.read(&value, sizeof(value));
  if (!input) {
    throw std::runtime_error(std::string("Failed to read ") + label + ".");
  }
  return value;
}

void write_noise_for_state(std::vector<char> &noise_output,
                           const staged_read_state &state,
                           std::vector<char> &noise_position_output) {
  noise_output.insert(noise_output.end(), state.noise_codes.begin(),
                      state.noise_codes.end());
  for (const uint16_t position : state.noise_positions) {
    append_binary(noise_position_output, position);
  }
  noise_output.push_back('\n');
}

void write_unaligned_state(std::vector<char> &unaligned_output,
                           const staged_read_state &state) {
  unaligned_output.insert(unaligned_output.end(), state.unaligned_bytes.begin(),
                          state.unaligned_bytes.end());
}

void add_rna_dictionary_member(
    std::unordered_map<std::string, std::string> &archive_members,
    const reordered_stream_paths &paths, const rna_segment_context &rna) {
  const std::string prefix =
      paths.unaligned_path + RNA_SEGMENT_BLOCK_SUFFIX + ".";
  if (std::ranges::any_of(archive_members, [&prefix](const auto &entry) {
        return entry.first.starts_with(prefix);
      })) {
    archive_members.emplace(
        std::string(RNA_SEGMENT_MEMBER),
        std::string(rna.serialized.begin(), rna.serialized.end()));
  }
}

void ensure_libbsc_ready() {
  static std::once_flag init_once;
  std::call_once(init_once, []() -> void {
    const int init_result = ::bsc_init();
    if (init_result != LIBBSC_NO_ERROR) {
      throw std::runtime_error("Failed to initialize libbsc.");
    }
  });
}

auto compress_block_buffer(const std::vector<char> &input_bytes,
                           const std::string &output_path) -> std::string {
  if (input_bytes.empty()) {
    return {};
  }

  ensure_libbsc_ready();
  if (input_bytes.size() >
      static_cast<size_t>(std::numeric_limits<int>::max())) {
    throw std::runtime_error("Block too large for libbsc compressor: " +
                             output_path);
  }

  std::vector<unsigned char> compressed(input_bytes.size() +
                                        LIBBSC_HEADER_SIZE);
  int compressed_size =
      ::bsc_compress(libbsc_input(input_bytes), compressed.data(),
                     static_cast<int>(input_bytes.size()), 16, 128);
  if (compressed_size == LIBBSC_NOT_COMPRESSIBLE) {
    compressed_size = ::bsc_store(libbsc_input(input_bytes), compressed.data(),
                                  static_cast<int>(input_bytes.size()));
  }
  if (compressed_size < LIBBSC_NO_ERROR) {
    throw std::runtime_error("libbsc compression failed for block: " +
                             output_path);
  }

  const int nblocks = 1;
  const bsc_block_header header = {
      .block_offset = 0,
      .record_size = 1,
      .sorting_contexts =
          static_cast<signed char>(1) /* LIBBSC_CONTEXTS_FOLLOWING */,
  };

  std::string output_bytes;
  output_bytes.resize(sizeof(nblocks) + sizeof(header) + compressed_size);
  size_t cursor = 0;
  std::memcpy(spring::offset_data(output_bytes, cursor), &nblocks,
              sizeof(nblocks));
  cursor += sizeof(nblocks);
  std::memcpy(spring::offset_data(output_bytes, cursor), &header,
              sizeof(header));
  cursor += sizeof(header);
  std::memcpy(spring::offset_data(output_bytes, cursor), compressed.data(),
              compressed_size);
  return output_bytes;
}

auto build_reordered_stream_paths() -> reordered_stream_paths {
  return {
      .flag_path = "read_flag.txt",
      .position_path = "read_pos.bin",
      .mate_position_path = "read_pos_pair.bin",
      .orientation_path = "read_rev.txt",
      .mate_orientation_path = "read_rev_pair.txt",
      .read_length_path = "read_lengths.bin",
      .unaligned_path = "read_unaligned.txt",
      .noise_path = "read_noise.txt",
      .noise_position_path = "read_noisepos.bin",
      .order_path = "read_order.bin",
  };
}

auto block_read_range(const uint64_t block_num,
                      const uint32_t num_reads_per_block,
                      const uint64_t read_limit) -> block_range {
  const uint64_t begin = block_num * num_reads_per_block;
  if (begin >= read_limit) {
    return {.begin = 0, .end = 0, .valid = false};
  }

  const uint64_t end = std::min(
      (block_num + 1) * static_cast<uint64_t>(num_reads_per_block), read_limit);
  return {.begin = begin, .end = end, .valid = true};
}

template <typename T>
void append_binary(std::vector<char> &buffer, const T &value) {
  const size_t old_size = buffer.size();
  buffer.resize(old_size + sizeof(T));
  std::memcpy(spring::offset_data(buffer, old_size), &value, sizeof(T));
}

void decode_unaligned_reads(const std::vector<char> &encoded,
                            const uint32_t expected_read_count,
                            std::vector<char> &decoded_chars,
                            std::vector<uint16_t> &decoded_lengths) {
  decoded_lengths.assign(expected_read_count, 0);
  std::vector<uint64_t> encoded_offsets(expected_read_count, 0);
  std::vector<uint64_t> decoded_offsets(expected_read_count, 0);

  uint64_t encoded_cursor = 0;
  uint64_t decoded_total = 0;
  for (uint32_t read_index = 0; read_index < expected_read_count;
       ++read_index) {
    if (encoded_cursor + sizeof(uint32_t) > encoded.size()) {
      throw std::runtime_error(
          "Corrupted unaligned stream: truncated read length header.");
    }

    uint32_t read_length = 0;
    std::memcpy(&read_length, spring::offset_data(encoded, encoded_cursor),
                sizeof(uint32_t));
    encoded_cursor += sizeof(uint32_t);

    if (read_length > std::numeric_limits<uint16_t>::max()) {
      throw std::runtime_error(
          "Corrupted unaligned stream: read length exceeds uint16 range.");
    }
    const auto encoded_bytes = static_cast<uint64_t>(read_length);
    if (encoded_cursor + encoded_bytes > encoded.size()) {
      throw std::runtime_error(
          "Corrupted unaligned stream: truncated raw payload.");
    }

    decoded_lengths.at(read_index) = static_cast<uint16_t>(read_length);
    encoded_offsets.at(read_index) = encoded_cursor;
    decoded_offsets.at(read_index) = decoded_total;
    decoded_total += read_length;
    encoded_cursor += encoded_bytes;
  }

  if (encoded_cursor != encoded.size()) {
    throw std::runtime_error(
        "Corrupted unaligned stream: trailing bytes after expected records.");
  }

  decoded_chars.assign(decoded_total, 0);

  parallel_for(0, expected_read_count, [&](int64_t read_index) -> void {
    const uint16_t read_length = decoded_lengths.at(read_index);
    const char *encoded_read =
        spring::offset_data(encoded, encoded_offsets.at(read_index));
    char *decoded_read =
        spring::offset_data(decoded_chars, decoded_offsets.at(read_index));
    std::memcpy(decoded_read, encoded_read, read_length);
  });
}

void write_noise_for_read(std::vector<char> &noise_output,
                          const std::vector<uint16_t> &noise_positions,
                          std::vector<char> &noise_position_output,
                          const std::vector<uint64_t> &noise_offset_by_read,
                          const std::vector<char> &noise_codes,
                          const std::vector<uint16_t> &noise_count_by_read,
                          const uint64_t read_index) {
  for (uint16_t noise_index = 0;
       noise_index < noise_count_by_read.at(read_index); noise_index++) {
    noise_output.push_back(
        noise_codes.at(noise_offset_by_read.at(read_index) + noise_index));
    append_binary(
        noise_position_output,
        noise_positions.at(noise_offset_by_read.at(read_index) + noise_index));
  }
  noise_output.push_back('\n');
}

void write_unaligned_read(std::vector<char> &unaligned_output,
                          const std::vector<char> &unaligned_chars,
                          const std::vector<uint64_t> &position_by_read,
                          const std::vector<uint16_t> &read_lengths_by_read,
                          const uint64_t read_index) {
  const uint64_t offset = position_by_read.at(read_index);
  const uint16_t read_length = read_lengths_by_read.at(read_index);
  if (offset > unaligned_chars.size() ||
      read_length > unaligned_chars.size() - offset) {
    throw std::runtime_error(
        "Unaligned read offset/length exceeds decoded payload.");
  }
  unaligned_output.insert(
      unaligned_output.end(),
      unaligned_chars.begin() + static_cast<std::ptrdiff_t>(offset),
      unaligned_chars.begin() +
          static_cast<std::ptrdiff_t>(offset + read_length));
}

void write_aligned_position(std::vector<char> &position_output,
                            const bool preserve_order,
                            const bool first_read_in_block,
                            const uint64_t current_position,
                            uint64_t &previous_position) {
  if (preserve_order || first_read_in_block) {
    append_binary(position_output, current_position);
    previous_position = current_position;
    return;
  }

  // Backward or large jumps encode as sentinel 65535 + absolute position.
  if (current_position < previous_position ||
      current_position - previous_position >= 65535) {
    const uint16_t encoded_delta = 65535;
    append_binary(position_output, encoded_delta);
    append_binary(position_output, current_position);
  } else {
    const auto encoded_delta =
        static_cast<uint16_t>(current_position - previous_position);
    append_binary(position_output, encoded_delta);
  }
  previous_position = current_position;
}

void add_compressed_block(std::unordered_map<std::string, std::string> &members,
                          const std::string &path,
                          const std::vector<char> &input_bytes) {
  members[path] = compress_block_buffer(input_bytes, path);
}

template <typename Encode>
void add_optional_rna_block(
    std::unordered_map<std::string, std::string> &members,
    const std::string &base_path, const char *suffix, uint64_t block_num,
    const std::vector<char> &input_bytes, bool enabled, Encode encode) {
  const auto ordinary_path = compressed_block_file_path(base_path, block_num);
  auto ordinary = compress_block_buffer(input_bytes, ordinary_path);
  if (enabled && !input_bytes.empty()) {
    std::scoped_lock lock(rna_compression_mutex);
    constexpr uint64_t kOptionalHeadroom = 256ULL * 1024 * 1024;
    if (memory_budget_available_bytes() >=
        kOptionalHeadroom + 8ULL * input_bytes.size()) {
      const auto encoded = encode(input_bytes);
      const auto candidate_path =
          compressed_block_file_path(base_path + suffix, block_num);
      const auto candidate = compress_block_buffer(encoded, candidate_path);
      const auto padded = [](std::size_t size) {
        return ((size + 511U) / 512U) * 512U;
      };
      if (padded(candidate.size()) < padded(ordinary.size())) {
        members.emplace(candidate_path, candidate);
        return;
      }
    } else {
      SPRING_LOG_DEBUG("Skipping optional RNA stream: insufficient memory "
                       "headroom.");
    }
  }
  members.emplace(ordinary_path, std::move(ordinary));
}

struct scatter_budget {
  uint64_t read_limit;
  uint32_t reads_per_block;
  uint64_t output_blocks;
  uint64_t cap_bytes;
};

struct scatter_progress {
  uint64_t buffered_bytes;
  uint64_t flush_count;
  bool spilled_any;
};

void flush_scatter_buffers(uint64_t output_blocks,
                           std::vector<std::string> &block_buffers,
                           uint64_t &buffered_bytes,
                           const std::string &scratch_root_dir,
                           uint64_t &flush_count) {
  for (uint64_t block_num = 0; block_num < output_blocks; ++block_num) {
    std::string &buffer = block_buffers.at(static_cast<size_t>(block_num));
    if (buffer.empty()) {
      continue;
    }
    append_buffer_to_scratch(
        stream_scratch_block_path(scratch_root_dir, block_num), buffer);
    buffer.clear();
    buffer.shrink_to_fit();
  }
  buffered_bytes = 0;
  ++flush_count;
}

void stage_stream_record(
    uint32_t read_order, bool aligned, uint16_t read_length,
    const std::string &payload, char orientation,
    const std::vector<uint16_t> &noise_positions, uint64_t position,
    bool mate_read, uint32_t half_read_count, bool paired_end,
    const scatter_budget &budget, std::vector<std::string> &block_buffers,
    const std::string &scratch_root_dir, scatter_progress &progress) {
  const uint32_t slot = paired_end && read_order >= half_read_count
                            ? read_order - half_read_count
                            : read_order;
  if (slot >= budget.read_limit) {
    throw std::runtime_error(
        "Corruption in read order stream: slot index exceeds output limit.");
  }
  const uint64_t block_num = slot / budget.reads_per_block;
  if (block_num >= budget.output_blocks) {
    throw std::runtime_error("Corruption in read order stream: block index "
                             "exceeds output blocks.");
  }
  staged_stream_record_header header{};
  header.relative_slot = slot % budget.reads_per_block;
  header.read_length = read_length;
  if (noise_positions.size() > std::numeric_limits<uint16_t>::max()) {
    throw std::runtime_error(
        "Noise position count exceeds uint16 range for staged stream record.");
  }
  header.noise_count = static_cast<uint16_t>(noise_positions.size());
  header.flags =
      static_cast<uint8_t>((aligned ? 1U : 0U) | (mate_read ? 2U : 0U));
  header.orientation = orientation;
  header.position = position;

  std::string &buffer = block_buffers.at(static_cast<size_t>(block_num));
  buffer.append(byte_ptr(&header), sizeof(header));
  if (!payload.empty()) {
    buffer.append(payload.data(), payload.size());
  }
  if (!noise_positions.empty()) {
    buffer.append(byte_ptr(noise_positions.data()),
                  noise_positions.size() * sizeof(uint16_t));
  }
  progress.buffered_bytes += sizeof(header) + payload.size() +
                             (noise_positions.size() * sizeof(uint16_t));

  if (progress.buffered_bytes >= budget.cap_bytes) {
    progress.spilled_any = true;
    flush_scatter_buffers(budget.output_blocks, block_buffers,
                          progress.buffered_bytes, scratch_root_dir,
                          progress.flush_count);
  }
}

void partition_alignment_stream_records(
    const compression_params &cp, const std::string &artifact_root_dir,
    const uint64_t memory_budget_bytes,
    const std::string &read_order_entries_path,
    std::vector<std::string> &block_buffers,
    const std::string &scratch_root_dir, bool &spilled_any) {
  reset_directory(scratch_root_dir);

  const uint32_t num_reads = cp.read_info.num_reads;
  const uint32_t half_read_count = num_reads / 2;
  const bool paired_end = cp.encoding.paired_end;
  const bool preserve_order = cp.encoding.preserve_order;
  const uint32_t num_reads_per_block = cp.encoding.num_reads_per_block;
  const uint64_t read_limit = paired_end ? half_read_count : num_reads;
  const uint64_t output_blocks =
      read_limit == 0
          ? 0
          : (read_limit + static_cast<uint64_t>(num_reads_per_block) - 1) /
                static_cast<uint64_t>(num_reads_per_block);

  const std::filesystem::path artifact_root(artifact_root_dir);
  const std::filesystem::path orientation_path =
      artifact_root / "orientation_entries.bin";
  const std::filesystem::path position_path =
      artifact_root / "position_entries.bin";
  const std::filesystem::path read_length_path =
      artifact_root / "read_length_entries.bin";
  const std::filesystem::path noise_serialized_path =
      artifact_root / "noise_serialized.bin";
  const std::filesystem::path noise_positions_path =
      artifact_root / "noise_positions.bin";
  const std::filesystem::path unaligned_serialized_path =
      artifact_root / "unaligned_serialized.bin";

  const uint64_t aligned_read_count =
      std::filesystem::file_size(orientation_path) / sizeof(char);
  if (aligned_read_count > num_reads) {
    throw std::runtime_error(
        "Corruption in aligned streams: aligned read count exceeds total "
        "reads.");
  }

  std::ifstream orientation_input(orientation_path, std::ios::binary);
  std::ifstream position_input(position_path, std::ios::binary);
  std::ifstream read_length_input(read_length_path, std::ios::binary);
  std::ifstream noise_serialized_input(noise_serialized_path, std::ios::binary);
  std::ifstream noise_positions_input(noise_positions_path, std::ios::binary);
  std::ifstream unaligned_input(unaligned_serialized_path, std::ios::binary);
  std::ifstream read_order_input(read_order_entries_path, std::ios::binary);
  if (!orientation_input.is_open() || !position_input.is_open() ||
      !read_length_input.is_open() || !noise_serialized_input.is_open() ||
      !noise_positions_input.is_open() || !unaligned_input.is_open() ||
      ((paired_end || preserve_order) && !read_order_input.is_open())) {
    throw std::runtime_error("Failed to open one or more spilled encoder "
                             "streams for block rebuild.");
  }

  block_buffers.assign(static_cast<size_t>(output_blocks), std::string());
  spilled_any = false;

  // Hold scatter records in RAM, capped at a conservative fraction of the
  // memory budget. When the cap is reached, flush every non-empty buffer to its
  // per-block scratch file in one append each (a few thousand large writes
  // instead of one open/close per read) and keep going in spill mode.
  const uint64_t scatter_cap_bytes =
      memory_budget_bytes > 0
          ? static_cast<uint64_t>(static_cast<double>(memory_budget_bytes) *
                                  kScatterBufferBudgetFraction)
          : kDefaultScatterBufferCapBytes;
  const scatter_budget budget{
      .read_limit = read_limit,
      .reads_per_block = num_reads_per_block,
      .output_blocks = output_blocks,
      .cap_bytes = scatter_cap_bytes,
  };
  scatter_progress progress{
      .buffered_bytes = 0,
      .flush_count = 0,
      .spilled_any = false,
  };

  for (uint64_t entry_index = 0; entry_index < aligned_read_count;
       ++entry_index) {
    const uint32_t read_order =
        (paired_end || preserve_order)
            ? read_uint32(read_order_input, "aligned read order entry")
            : static_cast<uint32_t>(entry_index);
    const uint16_t read_length =
        read_uint16(read_length_input, "aligned read length entry");
    const char orientation =
        read_char(orientation_input, "aligned orientation");
    const uint64_t position = read_uint64(position_input, "aligned position");

    std::string noise_codes;
    std::getline(noise_serialized_input, noise_codes);
    if (!noise_codes.empty() && noise_codes.back() == '\r') {
      noise_codes.pop_back();
    }
    std::vector<uint16_t> noise_positions(noise_codes.size());
    if (!noise_positions.empty()) {
      noise_positions_input.read(
          byte_ptr(noise_positions.data()),
          static_cast<std::streamsize>(noise_positions.size() *
                                       sizeof(uint16_t)));
      if (!noise_positions_input) {
        throw std::runtime_error(
            "Corruption in spilled noise position stream.");
      }
    }

    stage_stream_record(read_order, true, read_length, noise_codes, orientation,
                        noise_positions, position,
                        paired_end && read_order >= half_read_count,
                        half_read_count, paired_end, budget, block_buffers,
                        scratch_root_dir, progress);
  }

  const uint64_t unaligned_read_count = num_reads - aligned_read_count;
  for (uint64_t unaligned_index = 0; unaligned_index < unaligned_read_count;
       ++unaligned_index) {
    const uint64_t entry_index = aligned_read_count + unaligned_index;
    const uint32_t read_order =
        (paired_end || preserve_order)
            ? read_uint32(read_order_input, "unaligned read order entry")
            : static_cast<uint32_t>(entry_index);
    const uint16_t read_length =
        read_uint16(read_length_input, "unaligned read length entry");
    const uint32_t payload_length =
        read_uint32(unaligned_input, "unaligned payload length");
    if (payload_length != read_length) {
      throw std::runtime_error(
          "Corruption in unaligned stream: payload length mismatch.");
    }
    std::string payload(payload_length, '\0');
    if (payload_length != 0) {
      unaligned_input.read(payload.data(),
                           static_cast<std::streamsize>(payload_length));
      if (!unaligned_input) {
        throw std::runtime_error(
            "Corruption in spilled unaligned stream payload.");
      }
    }

    stage_stream_record(read_order, false, read_length, payload, '\0', {}, 0,
                        paired_end && read_order >= half_read_count,
                        half_read_count, paired_end, budget, block_buffers,
                        scratch_root_dir, progress);
  }

  // If we ever crossed the cap the block data lives in scratch files: flush any
  // buffered tail and drop the in-RAM buffers so the rebuild reads from disk.
  // Otherwise everything stays resident and is handed to the rebuild directly.
  spilled_any = progress.spilled_any;
  if (spilled_any) {
    flush_scatter_buffers(output_blocks, block_buffers, progress.buffered_bytes,
                          scratch_root_dir, progress.flush_count);
    block_buffers.clear();
    block_buffers.shrink_to_fit();
  }

  SPRING_LOG_DEBUG(
      "partition_alignment_stream_records complete: output_blocks=" +
      std::to_string(output_blocks) +
      ", spilled=" + std::string(spilled_any ? "true" : "false") +
      ", flushes=" + std::to_string(progress.flush_count) +
      ", scatter_cap_bytes=" + std::to_string(budget.cap_bytes));
}

void fill_single_end_scratch_block(std::string &block_bytes,
                                   uint32_t reads_in_block,
                                   const std::string &scratch_path,
                                   bool preserve_order,
                                   output_block_buffers &block_buffers,
                                   uint64_t &previous_position) {
  std::vector<staged_read_state> states(reads_in_block);
  span_streambuf block_sb{std::span<char>(block_bytes)};
  std::istream input(&block_sb);
  if (!block_bytes.empty()) {
    while (input.peek() != EOF) {
      staged_stream_record_header header{};
      input.read(byte_ptr(&header), sizeof(header));
      if (!input) {
        throw std::runtime_error("Corruption in stream scratch block '" +
                                 scratch_path + "'.");
      }
      if (header.relative_slot >= reads_in_block) {
        throw std::runtime_error("Corruption in stream scratch block: "
                                 "relative slot out of range.");
      }
      staged_read_state &state = states.at(header.relative_slot);
      state.present = true;
      state.aligned = (static_cast<unsigned>(header.flags) & 1U) != 0U;
      state.read_length = header.read_length;
      state.orientation = header.orientation;
      state.position = header.position;
      if (state.aligned) {
        state.noise_codes.assign(header.noise_count, '\0');
        if (header.noise_count != 0) {
          input.read(state.noise_codes.data(),
                     static_cast<std::streamsize>(header.noise_count));
          state.noise_positions.resize(header.noise_count);
          input.read(byte_ptr(state.noise_positions.data()),
                     static_cast<std::streamsize>(header.noise_count *
                                                  sizeof(uint16_t)));
        }
      } else {
        state.unaligned_bytes.assign(header.read_length, '\0');
        if (header.read_length != 0) {
          input.read(state.unaligned_bytes.data(),
                     static_cast<std::streamsize>(header.read_length));
        }
      }
      if (!input) {
        throw std::runtime_error("Corruption in stream scratch block '" +
                                 scratch_path + "'.");
      }
    }
  }

  for (uint32_t slot = 0; slot < reads_in_block; ++slot) {
    const staged_read_state &state = states.at(slot);
    if (!state.present) {
      throw std::runtime_error(
          "Missing single-end read state in stream scratch block.");
    }
    append_binary(block_buffers.read_length_bytes, state.read_length);
    if (state.aligned) {
      block_buffers.flag_bytes.push_back('0');
      block_buffers.orientation_bytes.push_back(state.orientation);
      write_aligned_position(block_buffers.position_bytes, preserve_order,
                             slot == 0, state.position, previous_position);
      write_noise_for_state(block_buffers.noise_bytes, state,
                            block_buffers.noise_position_bytes);
    } else {
      block_buffers.flag_bytes.push_back('2');
      write_unaligned_state(block_buffers.unaligned_bytes, state);
    }
  }
}

void fill_paired_end_scratch_block(std::string &block_bytes,
                                   uint32_t reads_in_block,
                                   const std::string &scratch_path,
                                   bool preserve_order,
                                   output_block_buffers &block_buffers,
                                   uint64_t &previous_position) {
  std::vector<staged_pair_slot_state> states(reads_in_block);
  span_streambuf block_sb{std::span<char>(block_bytes)};
  std::istream input(&block_sb);
  if (!block_bytes.empty()) {
    while (input.peek() != EOF) {
      staged_stream_record_header header{};
      input.read(byte_ptr(&header), sizeof(header));
      if (!input) {
        throw std::runtime_error("Corruption in stream scratch block '" +
                                 scratch_path + "'.");
      }
      if (header.relative_slot >= reads_in_block) {
        throw std::runtime_error("Corruption in stream scratch block: "
                                 "relative slot out of range.");
      }
      staged_read_state &state =
          (static_cast<unsigned>(header.flags) & 2U) != 0U
              ? states.at(header.relative_slot).read_2
              : states.at(header.relative_slot).read_1;
      state.present = true;
      state.aligned = (static_cast<unsigned>(header.flags) & 1U) != 0U;
      state.read_length = header.read_length;
      state.orientation = header.orientation;
      state.position = header.position;
      if (state.aligned) {
        state.noise_codes.assign(header.noise_count, '\0');
        if (header.noise_count != 0) {
          input.read(state.noise_codes.data(),
                     static_cast<std::streamsize>(header.noise_count));
          state.noise_positions.resize(header.noise_count);
          input.read(byte_ptr(state.noise_positions.data()),
                     static_cast<std::streamsize>(header.noise_count *
                                                  sizeof(uint16_t)));
        }
      } else {
        state.unaligned_bytes.assign(header.read_length, '\0');
        if (header.read_length != 0) {
          input.read(state.unaligned_bytes.data(),
                     static_cast<std::streamsize>(header.read_length));
        }
      }
      if (!input) {
        throw std::runtime_error("Corruption in stream scratch block '" +
                                 scratch_path + "'.");
      }
    }
  }

  for (uint32_t slot = 0; slot < reads_in_block; ++slot) {
    const staged_read_state &read_1 = states.at(slot).read_1;
    const staged_read_state &read_2 = states.at(slot).read_2;
    if (!read_1.present || !read_2.present) {
      throw std::runtime_error(
          "Missing paired-end read state in stream scratch block.");
    }
    append_binary(block_buffers.read_length_bytes, read_1.read_length);
    append_binary(block_buffers.read_length_bytes, read_2.read_length);
    const int64_t mate_position_delta = static_cast<int64_t>(read_2.position) -
                                        static_cast<int64_t>(read_1.position);
    const int read_flag =
        pair_read_flag(read_1.aligned, read_2.aligned, mate_position_delta);

    block_buffers.flag_bytes.push_back(static_cast<char>('0' + read_flag));
    if (read_flag == 0) {
      append_binary(block_buffers.mate_position_bytes,
                    static_cast<int16_t>(mate_position_delta));
      block_buffers.mate_orientation_bytes.push_back(
          read_1.orientation != read_2.orientation ? '0' : '1');
    }
    if (read_flag == 0 || read_flag == 1 || read_flag == 3) {
      write_aligned_position(block_buffers.position_bytes, preserve_order,
                             slot == 0, read_1.position, previous_position);
      write_noise_for_state(block_buffers.noise_bytes, read_1,
                            block_buffers.noise_position_bytes);
      block_buffers.orientation_bytes.push_back(read_1.orientation);
    } else {
      write_unaligned_state(block_buffers.unaligned_bytes, read_1);
    }

    if (read_flag == 0 || read_flag == 1 || read_flag == 4) {
      write_noise_for_state(block_buffers.noise_bytes, read_2,
                            block_buffers.noise_position_bytes);
      if (read_flag == 1 || read_flag == 4) {
        append_binary(block_buffers.position_bytes, read_2.position);
        block_buffers.orientation_bytes.push_back(read_2.orientation);
      }
    } else {
      write_unaligned_state(block_buffers.unaligned_bytes, read_2);
    }
  }
}

auto rebuild_stream_blocks(const compression_params &cp,
                           const std::string &scratch_root_dir,
                           std::vector<std::string> *in_ram_blocks,
                           const rna_segment_context &rna)
    -> std::unordered_map<std::string, std::string> {
  const reordered_stream_paths paths = build_reordered_stream_paths();
  const uint32_t num_reads = cp.read_info.num_reads;
  const uint32_t half_read_count = num_reads / 2;
  const bool paired_end = cp.encoding.paired_end;
  const bool preserve_order = cp.encoding.preserve_order;
  const uint32_t num_reads_per_block = cp.encoding.num_reads_per_block;
  const uint64_t read_limit = paired_end ? half_read_count : num_reads;
  const uint64_t output_blocks =
      read_limit == 0
          ? 0
          : (read_limit + static_cast<uint64_t>(num_reads_per_block) - 1) /
                static_cast<uint64_t>(num_reads_per_block);

  std::vector<std::unordered_map<std::string, std::string>> block_members(
      static_cast<size_t>(output_blocks));
  std::vector<std::string> rebuild_errors(static_cast<size_t>(output_blocks));

  parallel_for(
      0, static_cast<int64_t>(output_blocks), cp.encoding.num_thr,
      [&](int64_t block_index) -> void {
        try {
          const block_range current_block =
              block_read_range(static_cast<uint64_t>(block_index),
                               num_reads_per_block, read_limit);
          const auto reads_in_block =
              static_cast<uint32_t>(current_block.end - current_block.begin);
          const std::string scratch_path =
              stream_scratch_block_path(scratch_root_dir, block_index);

          // The block bytes come from the in-RAM scatter buffer when it fit in
          // the budget, otherwise from the spilled scratch file. Both share the
          // same record layout and are parsed through span_streambuf.
          std::string block_bytes =
              in_ram_blocks != nullptr
                  ? std::move(
                        (*in_ram_blocks).at(static_cast<size_t>(block_index)))
                  : read_scratch_block_bytes(scratch_path);

          output_block_buffers block_buffers;
          uint64_t previous_position = 0;
          if (!paired_end) {
            fill_single_end_scratch_block(block_bytes, reads_in_block,
                                          scratch_path, preserve_order,
                                          block_buffers, previous_position);
          } else {
            fill_paired_end_scratch_block(block_bytes, reads_in_block,
                                          scratch_path, preserve_order,
                                          block_buffers, previous_position);
          }
          block_members.at(static_cast<size_t>(block_index)) =
              compress_output_block(block_buffers, paths, block_index,
                                    paired_end, rna);
        } catch (const std::exception &ex) {
          rebuild_errors.at(static_cast<size_t>(block_index)) = ex.what();
        } catch (...) {
          rebuild_errors.at(static_cast<size_t>(block_index)) =
              "unknown stream rebuild failure";
        }
      });

  {
    std::string rebuild_error;
    for (const std::string &error_msg : rebuild_errors) {
      if (error_msg.empty()) {
        continue;
      }
      if (!rebuild_error.empty()) {
        rebuild_error.push_back('\n');
      }
      rebuild_error += error_msg;
    }
    if (!rebuild_error.empty()) {
      throw std::runtime_error(rebuild_error);
    }
  }

  std::unordered_map<std::string, std::string> archive_members;
  for (std::unordered_map<std::string, std::string> &block_output :
       block_members) {
    archive_members.insert(std::make_move_iterator(block_output.begin()),
                           std::make_move_iterator(block_output.end()));
  }
  add_rna_dictionary_member(archive_members, paths, rna);
  return archive_members;
}

auto compress_output_block(const output_block_buffers &block_buffers,
                           const reordered_stream_paths &paths,
                           const uint64_t block_num, const bool paired_end,
                           const rna_segment_context &rna)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> members;
  add_compressed_block(members,
                       compressed_block_file_path(paths.flag_path, block_num),
                       block_buffers.flag_bytes);
  add_optional_rna_block(
      members, paths.position_path, RNA_POSITION_BLOCK_SUFFIX, block_num,
      block_buffers.position_bytes, rna.enabled && rna.preserve_order,
      [](const auto &bytes) { return encode_rna_positions(bytes); });
  add_compressed_block(members,
                       compressed_block_file_path(paths.noise_path, block_num),
                       block_buffers.noise_bytes);
  add_compressed_block(
      members, compressed_block_file_path(paths.noise_position_path, block_num),
      block_buffers.noise_position_bytes);
  const auto ordinary_path =
      compressed_block_file_path(paths.unaligned_path, block_num);
  auto selected =
      compress_block_buffer(block_buffers.unaligned_bytes, ordinary_path);
  auto selected_path = ordinary_path;
  const auto padded = [](std::size_t size) {
    return ((size + 511U) / 512U) * 512U;
  };
  if (rna.split_reference != nullptr &&
      block_buffers.unaligned_bytes.size() >= 32) {
    std::scoped_lock lock(rna_compression_mutex);
    constexpr uint64_t kOptionalHeadroom = 256ULL * 1024 * 1024;
    if (memory_budget_available_bytes() >=
        kOptionalHeadroom + 8ULL * block_buffers.unaligned_bytes.size()) {
      const auto lengths =
          rna_unaligned_lengths(block_buffers.flag_bytes,
                                block_buffers.read_length_bytes, paired_end);
      const auto encoded =
          rna.split_reference->encode(block_buffers.unaligned_bytes, lengths);
      if (encoded.size() < block_buffers.unaligned_bytes.size()) {
        const auto candidate_path = compressed_block_file_path(
            paths.unaligned_path + RNA_SPLIT_BLOCK_SUFFIX, block_num);
        auto candidate = compress_block_buffer(encoded, candidate_path);
        SPRING_LOG_DEBUG("RNA split block " + std::to_string(block_num) +
                         ": original=" + std::to_string(selected.size()) +
                         ", candidate=" + std::to_string(candidate.size()) +
                         ", encoded=" + std::to_string(encoded.size()));
        if (padded(candidate.size()) < padded(selected.size())) {
          selected = std::move(candidate);
          selected_path = candidate_path;
        }
      } else {
        SPRING_LOG_DEBUG("RNA split block " + std::to_string(block_num) +
                         ": no uncompressed saving (original=" +
                         std::to_string(block_buffers.unaligned_bytes.size()) +
                         ", encoded=" + std::to_string(encoded.size()) + ")");
      }
    } else {
      SPRING_LOG_DEBUG(
          "Skipping RNA split block: insufficient memory headroom.");
    }
  }
  if (!rna.dictionary.empty() &&
      block_buffers.unaligned_bytes.size() >= RNA_SEGMENT_LENGTH) {
    std::scoped_lock lock(rna_compression_mutex);
    constexpr uint64_t kOptionalHeadroom = 256ULL * 1024 * 1024;
    const uint64_t required =
        kOptionalHeadroom + 6ULL * block_buffers.unaligned_bytes.size();
    if (memory_budget_available_bytes() >= required) {
      const auto encoded = rna.dictionary.encode(block_buffers.unaligned_bytes);
      if (encoded.size() < block_buffers.unaligned_bytes.size()) {
        const auto candidate_path = compressed_block_file_path(
            paths.unaligned_path + RNA_SEGMENT_BLOCK_SUFFIX, block_num);
        auto candidate = compress_block_buffer(encoded, candidate_path);
        SPRING_LOG_DEBUG(
            "RNA segment block " + std::to_string(block_num) +
            ": original=" + std::to_string(selected.size()) +
            ", candidate=" + std::to_string(candidate.size()) +
            ", dictionary=" + std::to_string(rna.serialized.size()));
        if (padded(selected.size()) >
            padded(candidate.size()) + padded(rna.serialized.size()) + 1024U) {
          selected = std::move(candidate);
          selected_path = candidate_path;
        }
      }
    } else {
      SPRING_LOG_DEBUG(
          "Skipping RNA segment block: insufficient memory headroom.");
    }
  }
  members.emplace(selected_path, std::move(selected));
  add_optional_rna_block(members, paths.read_length_path,
                         RNA_LENGTH_BLOCK_SUFFIX, block_num,
                         block_buffers.read_length_bytes, rna.enabled,
                         [paired_end](const auto &bytes) {
                           return encode_rna_lengths(bytes, paired_end);
                         });
  add_compressed_block(
      members, compressed_block_file_path(paths.orientation_path, block_num),
      block_buffers.orientation_bytes);

  if (paired_end) {
    add_compressed_block(
        members,
        compressed_block_file_path(paths.mate_position_path, block_num),
        block_buffers.mate_position_bytes);
    add_compressed_block(
        members,
        compressed_block_file_path(paths.mate_orientation_path, block_num),
        block_buffers.mate_orientation_bytes);
  }

  return members;
}

void ingest_aligned_noise_records(
    bool paired_end, uint32_t aligned_read_count, bool preserve_order,
    const std::vector<uint32_t> *read_order_entries,
    const std::vector<char> &orientation_entries,
    const std::vector<uint64_t> &position_entries,
    const std::vector<uint16_t> &read_length_entries,
    const std::vector<char> &noise_serialized,
    const std::vector<uint16_t> &noise_positions,
    std::vector<char> &orientation_by_read,
    std::vector<uint16_t> &read_lengths_by_read,
    std::vector<bool> &aligned_flags, std::vector<uint64_t> &position_by_read,
    std::vector<uint16_t> &noise_count_by_read,
    std::vector<uint64_t> &noise_offset_by_read,
    std::vector<char> &noise_codes) {
  uint64_t next_noise_offset = 0;
  size_t noise_cursor = 0;
  for (uint32_t entry_index = 0; entry_index < aligned_read_count;
       ++entry_index) {
    const uint32_t read_order = (paired_end || preserve_order)
                                    ? (*read_order_entries).at(entry_index)
                                    : entry_index;

    orientation_by_read.at(read_order) = orientation_entries.at(entry_index);
    read_lengths_by_read.at(read_order) = read_length_entries.at(entry_index);
    aligned_flags.at(read_order) = true;
    position_by_read.at(read_order) = position_entries.at(entry_index);
    noise_offset_by_read.at(read_order) = next_noise_offset;

    const size_t bytes_remaining = noise_serialized.size() - noise_cursor;
    const std::string_view noise_tail(
        spring::offset_data(noise_serialized, noise_cursor), bytes_remaining);
    const size_t newline_at = noise_tail.find('\n');
    const size_t line_len =
        newline_at == std::string_view::npos ? bytes_remaining : newline_at;
    const char *line_begin = noise_tail.data();

    if (next_noise_offset + line_len > noise_positions.size()) {
      throw std::runtime_error(
          "Corruption in noise stream: excess codes found beyond position "
          "metadata limit.");
    }

    if (line_len > std::numeric_limits<uint16_t>::max()) {
      throw std::runtime_error(
          "Corruption in noise stream: noise line exceeds uint16 range.");
    }
    if (line_len > 0) {
      std::memcpy(spring::offset_data(noise_codes, next_noise_offset),
                  line_begin, line_len);
    }
    noise_count_by_read.at(read_order) = static_cast<uint16_t>(line_len);
    next_noise_offset += line_len;
    noise_cursor += line_len;
    if (newline_at != std::string_view::npos) {
      noise_cursor += 1;
    }
  }

  while (noise_cursor < noise_serialized.size() &&
         noise_serialized.at(noise_cursor) == '\n') {
    noise_cursor++;
  }

  if (noise_cursor != noise_serialized.size()) {
    throw std::runtime_error(
        "Corruption in noise stream: extra non-delimiter payload after "
        "aligned entries.");
  }

  if (next_noise_offset != noise_positions.size()) {
    throw std::runtime_error(
        "Corruption in noise stream: code/position entry count mismatch.");
  }
}

void ingest_unaligned_read_records(
    bool paired_end, uint32_t aligned_read_count, bool preserve_order,
    uint32_t unaligned_read_count,
    const std::vector<uint32_t> *read_order_entries,
    const std::vector<uint16_t> &read_length_entries,
    std::vector<uint64_t> &position_by_read,
    const std::vector<uint16_t> &unaligned_lengths,
    std::vector<uint16_t> &read_lengths_by_read,
    std::vector<bool> &aligned_flags) {
  uint64_t current_unaligned_offset = 0;
  for (uint32_t read_index = 0; read_index < unaligned_read_count;
       read_index++) {
    const uint32_t read_order =
        (paired_end || preserve_order)
            ? (*read_order_entries).at(aligned_read_count + read_index)
            : (aligned_read_count + read_index);
    const uint16_t read_length =
        read_length_entries.at(aligned_read_count + read_index);
    if (unaligned_lengths.at(read_index) != read_length) {
      throw std::runtime_error(
          "Corruption in unaligned stream: decoded read length does not match "
          "read-length metadata.");
    }
    read_lengths_by_read.at(read_order) = read_length;
    position_by_read.at(read_order) = current_unaligned_offset;
    current_unaligned_offset += read_length;
    aligned_flags.at(read_order) = false;
  }
}

void append_reordered_output_reads(
    const block_range &current_block, bool paired_end, uint64_t half_read_count,
    bool preserve_order, const std::vector<uint16_t> &read_lengths_by_read,
    const std::vector<bool> &aligned_flags,
    const std::vector<char> &orientation_by_read,
    const std::vector<uint64_t> &position_by_read,
    const std::vector<uint16_t> &noise_positions,
    const std::vector<uint64_t> &noise_offset_by_read,
    const std::vector<char> &noise_codes,
    const std::vector<uint16_t> &noise_count_by_read,
    const std::vector<char> &unaligned_chars,
    output_block_buffers &block_buffers, uint64_t &previous_position) {
  for (uint64_t read_index = current_block.begin;
       read_index < current_block.end; read_index++) {
    if (!paired_end) {
      append_binary(block_buffers.read_length_bytes,
                    read_lengths_by_read.at(read_index));
      if (aligned_flags.at(read_index)) {
        block_buffers.flag_bytes.push_back('0');
        block_buffers.orientation_bytes.push_back(
            orientation_by_read.at(read_index));
        write_aligned_position(block_buffers.position_bytes, preserve_order,
                               read_index == current_block.begin,
                               position_by_read.at(read_index),
                               previous_position);
        write_noise_for_read(block_buffers.noise_bytes, noise_positions,
                             block_buffers.noise_position_bytes,
                             noise_offset_by_read, noise_codes,
                             noise_count_by_read, read_index);
      } else {
        block_buffers.flag_bytes.push_back('2');
        write_unaligned_read(block_buffers.unaligned_bytes, unaligned_chars,
                             position_by_read, read_lengths_by_read,
                             read_index);
      }
    } else {
      const uint64_t mate_read_index = half_read_count + read_index;
      append_binary(block_buffers.read_length_bytes,
                    read_lengths_by_read.at(read_index));
      append_binary(block_buffers.read_length_bytes,
                    read_lengths_by_read.at(mate_read_index));
      const int64_t mate_position_delta =
          static_cast<int64_t>(position_by_read.at(mate_read_index)) -
          static_cast<int64_t>(position_by_read.at(read_index));
      const int read_flag = pair_read_flag(aligned_flags.at(read_index),
                                           aligned_flags.at(mate_read_index),
                                           mate_position_delta);

      block_buffers.flag_bytes.push_back(static_cast<char>('0' + read_flag));
      if (read_flag == 0) {
        const auto mate_position_delta_16 =
            static_cast<int16_t>(mate_position_delta);
        append_binary(block_buffers.mate_position_bytes,
                      mate_position_delta_16);
        block_buffers.mate_orientation_bytes.push_back(
            orientation_by_read.at(read_index) !=
                    orientation_by_read.at(mate_read_index)
                ? '0'
                : '1');
      }
      if (read_flag == 0 || read_flag == 1 || read_flag == 3) {
        write_aligned_position(block_buffers.position_bytes, preserve_order,
                               read_index == current_block.begin,
                               position_by_read.at(read_index),
                               previous_position);
        write_noise_for_read(block_buffers.noise_bytes, noise_positions,
                             block_buffers.noise_position_bytes,
                             noise_offset_by_read, noise_codes,
                             noise_count_by_read, read_index);
        block_buffers.orientation_bytes.push_back(
            orientation_by_read.at(read_index));
      } else {
        write_unaligned_read(block_buffers.unaligned_bytes, unaligned_chars,
                             position_by_read, read_lengths_by_read,
                             read_index);
      }

      if (read_flag == 0 || read_flag == 1 || read_flag == 4) {
        write_noise_for_read(block_buffers.noise_bytes, noise_positions,
                             block_buffers.noise_position_bytes,
                             noise_offset_by_read, noise_codes,
                             noise_count_by_read, mate_read_index);
        if (read_flag == 1 || read_flag == 4) {
          append_binary(block_buffers.position_bytes,
                        position_by_read.at(mate_read_index));
          block_buffers.orientation_bytes.push_back(
              orientation_by_read.at(mate_read_index));
        }
      } else {
        write_unaligned_read(block_buffers.unaligned_bytes, unaligned_chars,
                             position_by_read, read_lengths_by_read,
                             mate_read_index);
      }
    }
  }
}

} // namespace

auto reorder_compress_streams(const compression_params &cp,
                              const reordered_stream_artifact &artifact,
                              const std::vector<uint32_t> *read_order_override)
    -> std::unordered_map<std::string, std::string> {
  const reordered_stream_paths paths = build_reordered_stream_paths();
  std::string packed_reference;
  const auto reference = artifact.archive_members.find("read_seq.bin.bsc");
  if (artifact.unaligned_char_count >= 32 &&
      reference != artifact.archive_members.end() &&
      rna_reference_fits_budget(cp, reference->second.size())) {
    packed_reference = reference->second;
  }
  const rna_segment_context rna(cp, std::move(packed_reference));
  SPRING_LOG_DEBUG("reorder_compress_streams start: num_reads=" +
                   std::to_string(cp.read_info.num_reads) + ", paired_end=" +
                   std::string(cp.encoding.paired_end ? "true" : "false") +
                   ", preserve_order=" +
                   std::string(cp.encoding.preserve_order ? "true" : "false") +
                   ", threads=" + std::to_string(cp.encoding.num_thr));

  const uint32_t num_reads = cp.read_info.num_reads;
  uint32_t aligned_read_count = 0;
  uint32_t unaligned_read_count = 0;
  const uint32_t half_read_count = num_reads / 2;
  const int num_thr = cp.encoding.num_thr;
  const bool paired_end = cp.encoding.paired_end;
  const bool preserve_order = cp.encoding.preserve_order;

  std::vector<char> orientation_by_read(num_reads);
  std::vector<uint16_t> read_lengths_by_read(num_reads);
  std::vector<bool> aligned_flags(num_reads);
  std::vector<uint64_t> noise_offset_by_read(num_reads);
  std::vector<uint64_t> position_by_read(num_reads);
  std::vector<uint16_t> noise_count_by_read(num_reads);

  const std::vector<char> &orientation_entries = artifact.orientation_entries;
  const std::vector<uint64_t> &position_entries = artifact.position_entries;
  const std::vector<uint16_t> &read_length_entries =
      artifact.read_length_entries;
  const std::vector<uint32_t> *read_order_entries =
      read_order_override != nullptr ? read_order_override
                                     : &artifact.read_order_entries;
  const std::vector<char> &noise_serialized = artifact.noise_serialized;
  const std::vector<uint16_t> &noise_positions = artifact.noise_positions;

  if (orientation_entries.size() != position_entries.size()) {
    throw std::runtime_error(
        "Corruption in aligned streams: orientation/position size mismatch.");
  }

  aligned_read_count = static_cast<uint32_t>(orientation_entries.size());
  if (aligned_read_count > num_reads) {
    throw std::runtime_error("Corruption in aligned streams: aligned read "
                             "count exceeds total reads.");
  }

  if (read_length_entries.size() != num_reads) {
    throw std::runtime_error(
        "Corruption in read length stream: entry count does not match reads.");
  }

  if ((paired_end || preserve_order) &&
      read_order_entries->size() != num_reads) {
    throw std::runtime_error(
        "Corruption in read order stream: entry count does not match reads.");
  }

  std::vector<char> noise_codes(noise_positions.size());

  ingest_aligned_noise_records(
      paired_end, aligned_read_count, preserve_order, read_order_entries,
      orientation_entries, position_entries, read_length_entries,
      noise_serialized, noise_positions, orientation_by_read,
      read_lengths_by_read, aligned_flags, position_by_read,
      noise_count_by_read, noise_offset_by_read, noise_codes);
  unaligned_read_count = num_reads - aligned_read_count;
  SPRING_LOG_DEBUG(
      "reorder_compress_streams parsed input streams: aligned_reads=" +
      std::to_string(aligned_read_count) +
      ", unaligned_reads=" + std::to_string(unaligned_read_count) +
      ", noise_entries=" + std::to_string(noise_positions.size()));

  std::vector<char> unaligned_chars;
  std::vector<uint16_t> unaligned_lengths;
  decode_unaligned_reads(artifact.unaligned_serialized, unaligned_read_count,
                         unaligned_chars, unaligned_lengths);
  if (unaligned_chars.size() != artifact.unaligned_char_count) {
    throw std::runtime_error(
        "Corruption in unaligned stream: decoded size does not match recorded "
        "character count.");
  }

  ingest_unaligned_read_records(
      paired_end, aligned_read_count, preserve_order, unaligned_read_count,
      read_order_entries, read_length_entries, position_by_read,
      unaligned_lengths, read_lengths_by_read, aligned_flags);
  const uint32_t num_reads_per_block = cp.encoding.num_reads_per_block;
  const uint64_t read_limit = paired_end ? half_read_count : num_reads;
  const uint64_t output_blocks =
      (read_limit == 0)
          ? 0
          : (read_limit + static_cast<uint64_t>(num_reads_per_block) - 1) /
                static_cast<uint64_t>(num_reads_per_block);
  SPRING_LOG_DEBUG("reorder_compress_streams output planning: read_limit=" +
                   std::to_string(read_limit) + ", num_reads_per_block=" +
                   std::to_string(num_reads_per_block) +
                   ", output_blocks=" + std::to_string(output_blocks));

  std::vector<std::unordered_map<std::string, std::string>> block_members(
      static_cast<size_t>(output_blocks));
  std::vector<std::string> block_errors(static_cast<size_t>(output_blocks));

  parallel_for(0, static_cast<int64_t>(output_blocks), num_thr,
               [&](int64_t block_num_i) -> void {
                 try {
                   const auto block_num = static_cast<uint64_t>(block_num_i);
                   const block_range current_block = block_read_range(
                       block_num, num_reads_per_block, read_limit);
                   if (!current_block.valid) {
                     return;
                   }

                   output_block_buffers block_buffers;
                   uint64_t previous_position = 0;
                   append_reordered_output_reads(
                       current_block, paired_end, half_read_count,
                       preserve_order, read_lengths_by_read, aligned_flags,
                       orientation_by_read, position_by_read, noise_positions,
                       noise_offset_by_read, noise_codes, noise_count_by_read,
                       unaligned_chars, block_buffers, previous_position);

                   block_members.at(static_cast<size_t>(block_num)) =
                       compress_output_block(block_buffers, paths, block_num,
                                             paired_end, rna);
                 } catch (const std::exception &ex) {
                   block_errors.at(static_cast<size_t>(block_num_i)) =
                       ex.what();
                 } catch (...) {
                   block_errors.at(static_cast<size_t>(block_num_i)) =
                       "unknown stream compress failure";
                 }
               });

  {
    std::string compress_errors;
    for (const std::string &error_msg : block_errors) {
      if (error_msg.empty()) {
        continue;
      }
      if (!compress_errors.empty()) {
        compress_errors.push_back('\n');
      }
      compress_errors += error_msg;
    }
    if (!compress_errors.empty()) {
      throw std::runtime_error(compress_errors);
    }
  }

  SPRING_LOG_DEBUG("reorder_compress_streams complete: blocks_written=" +
                   std::to_string(output_blocks));
  std::unordered_map<std::string, std::string> archive_members;
  for (std::unordered_map<std::string, std::string> &block_output :
       block_members) {
    archive_members.insert(std::make_move_iterator(block_output.begin()),
                           std::make_move_iterator(block_output.end()));
  }
  add_rna_dictionary_member(archive_members, paths, rna);
  return archive_members;
}

auto reorder_compress_streams(const compression_params &cp,
                              const reordered_stream_artifact &artifact,
                              const std::string &read_order_entries_path)
    -> std::unordered_map<std::string, std::string> {
  std::ifstream input(read_order_entries_path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open read-order stream '" +
                             read_order_entries_path + "'.");
  }

  std::vector<uint32_t> read_order_entries(cp.read_info.num_reads);
  if (!read_order_entries.empty()) {
    input.read(byte_ptr(read_order_entries.data()),
               static_cast<std::streamsize>(read_order_entries.size() *
                                            sizeof(uint32_t)));
    if (!input) {
      throw std::runtime_error(
          "Corruption in read order stream: entry count does not match reads.");
    }
  }

  return reorder_compress_streams(cp, artifact, &read_order_entries);
}

auto reorder_compress_streams(const compression_params &cp,
                              const std::string &artifact_root_dir,
                              const std::string &read_order_entries_path,
                              const uint64_t memory_budget_bytes)
    -> std::unordered_map<std::string, std::string> {
  const std::string scratch_root_dir =
      (std::filesystem::path(artifact_root_dir).parent_path() /
       "stream-rebuild")
          .string();
  std::vector<std::string> block_buffers;
  bool spilled_any = false;
  partition_alignment_stream_records(cp, artifact_root_dir, memory_budget_bytes,
                                     read_order_entries_path, block_buffers,
                                     scratch_root_dir, spilled_any);
  std::unordered_map<std::string, std::string> archive_members =
      rebuild_stream_blocks(
          cp, scratch_root_dir, spilled_any ? nullptr : &block_buffers,
          rna_segment_context(cp,
                              load_rna_disk_reference(cp, artifact_root_dir)));
  std::error_code cleanup_ec;
  std::filesystem::remove_all(scratch_root_dir, cleanup_ec);
  return archive_members;
}

} // namespace spring
