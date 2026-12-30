// DNA/archive I/O / pipeline TUs Implements archive-loading helpers used by
// decompression separately from the record reconstruction loops.

#include "decompress_archive_io.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "io_utils.h"
#include "legacy_id_codec.h"
#include "libbsc.h"
#include "params.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace spring {

namespace {

struct legacy_temp_name_state {
  mutable std::atomic<uint64_t> next_id{0};
};

auto next_legacy_temp_file_id() -> uint64_t {
  // Const so the counter is not a mutable global; fetch_add stays thread-safe.
  static const legacy_temp_name_state state;
  return state.next_id.fetch_add(1, std::memory_order_relaxed);
}

auto make_legacy_temp_file_path(const std::string &stem,
                                const std::string &suffix)
    -> std::filesystem::path {
  const uint64_t counter = next_legacy_temp_file_id();
  const std::filesystem::path temp_dir =
      std::filesystem::temp_directory_path() / "spring2-legacy-bsc";
  std::error_code ec;
  std::filesystem::create_directories(temp_dir, ec);
  if (ec) {
    throw std::runtime_error("Failed to create legacy decode temp directory: " +
                             ec.message());
  }

  return temp_dir / (stem + "_" + std::to_string(counter) + suffix);
}

void write_binary_temp_file(const std::filesystem::path &path,
                            std::string_view bytes) {
  const auto open_mode =
      static_cast<std::ios::openmode>(static_cast<unsigned>(std::ios::binary) |
                                      static_cast<unsigned>(std::ios::trunc));
  std::ofstream output(path, open_mode);
  if (!output.is_open()) {
    throw std::runtime_error("Failed to create legacy decode temp file: " +
                             path.generic_string());
  }
  if (!bytes.empty()) {
    write_disk_bytes(output, path, bytes);
  }
  if (!output.good()) {
    throw std::runtime_error("Failed writing legacy decode temp file: " +
                             path.generic_string());
  }
}

auto read_binary_temp_file(const std::filesystem::path &path)
    -> std::vector<char> {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open legacy decode output file: " +
                             path.generic_string());
  }

  std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
  if (input.bad() || (input.fail() && !input.eof())) {
    throw std::runtime_error("Failed reading legacy decode output file: " +
                             path.generic_string());
  }
  return bytes;
}

void cleanup_legacy_temp_files(const std::filesystem::path &input_path,
                               const std::filesystem::path &output_path) {
  std::error_code ec;
  std::filesystem::remove(input_path, ec);
  ec.clear();
  std::filesystem::remove(output_path, ec);
}

auto decode_legacy_packed_sequence_chunk_bytes(
    const std::vector<char> &packed_bytes, const int encoding_thread_id,
    const uint64_t num_bases) -> std::string {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("decode_legacy_packed_sequence_chunk start: chunk=" +
            std::to_string(encoding_thread_id) +
            ", packed_bytes=" + std::to_string(packed_bytes.size()) +
            ", num_bases=" + std::to_string(num_bases));
  });
  static const std::array<char, 4> base_lookup{'A', 'C', 'G', 'T'};

  // When metadata provides a base count, stop there so padding bits in the last
  // packed byte do not become part of the reference coordinate space.
  std::string decoded;
  if (num_bases == 0 && packed_bytes.size() > decoded.max_size() / 4U) {
    throw std::runtime_error(
        "Corrupt archive: legacy sequence chunk too large.");
  }
  const uint64_t bases_needed =
      num_bases > 0 ? num_bases
                    : static_cast<uint64_t>(packed_bytes.size()) * 4ULL;
  if (num_bases > 0 &&
      ((num_bases / 4U) + static_cast<uint64_t>(num_bases % 4U != 0)) >
          packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: legacy sequence chunk decoded base count mismatch.");
  }
  if (bases_needed > decoded.max_size()) {
    throw std::runtime_error(
        "Corrupt archive: legacy sequence chunk too large.");
  }
  decoded.reserve(static_cast<size_t>(bases_needed));
  uint64_t bases_decoded = 0;
  size_t packed_offset = 0;
  while (packed_offset < packed_bytes.size() && bases_decoded < bases_needed) {
    auto byte = static_cast<unsigned>(
        static_cast<uint8_t>(packed_bytes.at(packed_offset)));
    packed_offset += 1;
    for (unsigned base_index = 0;
         base_index < 4U && bases_decoded < bases_needed; ++base_index) {
      decoded.push_back(base_lookup.at(byte & 3U));
      byte >>= 2U;
      bases_decoded++;
    }
  }
  if (bases_decoded != bases_needed) {
    throw std::runtime_error(
        "Corrupt archive: legacy sequence chunk decoded base count mismatch.");
  }
  if (num_bases > 0 && packed_offset != packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes in legacy packed sequence chunk.");
  }

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("decode_legacy_packed_sequence_chunk done: chunk=" +
            std::to_string(encoding_thread_id) +
            ", bases=" + std::to_string(decoded.size()));
  });
  return decoded;
}

auto decompress_legacy_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, const int encoding_thread_count,
    const int decoding_thread_count, const compression_params &cp)
    -> std::vector<std::string> {
  std::vector<std::string> decoded_chunks(
      static_cast<size_t>(encoding_thread_count));
  std::exception_ptr captured_exception;

  std::mutex error_mutex;
  parallel_for(
      0, encoding_thread_count, decoding_thread_count,
      [&](int64_t encoding_thread_id_i64) -> void {
        const int encoding_thread_id = static_cast<int>(encoding_thread_id_i64);
        try {
          const std::string packed_member =
              block_file_path(packed_seq_base_path,
                              static_cast<uint32_t>(encoding_thread_id)) +
              ".bsc";
          const std::string tail_member =
              block_file_path(packed_seq_base_path,
                              static_cast<uint32_t>(encoding_thread_id)) +
              ".tail";

          if (!artifact.contains(packed_member)) {
            if (artifact.contains(tail_member)) {
              throw std::runtime_error("Corrupt archive: legacy sequence "
                                       "tail exists without packed "
                                       "chunk for " +
                                       tail_member);
            }
            // Leave empty; trailing empties are allowed, internal holes are
            // not.
            return;
          }

          std::vector<char> const packed_bytes =
              decompress_legacy_archive_bsc_member(artifact, packed_member);
          const uint64_t expected_bases =
              spring::at(cp.read_info.file_len_seq_thr,
                         static_cast<size_t>(encoding_thread_id));
          std::string decoded = decode_legacy_packed_sequence_chunk_bytes(
              packed_bytes, encoding_thread_id, expected_bases);
          if (artifact.contains(tail_member)) {
            decoded.append(artifact.require(tail_member));
          }
          decoded_chunks.at(static_cast<size_t>(encoding_thread_id)) =
              std::move(decoded);
        } catch (...) {
          std::scoped_lock const lock(error_mutex);
          if (!captured_exception) {
            captured_exception = std::current_exception();
          }
        }
      });

  if (captured_exception) {
    std::rethrow_exception(captured_exception);
  }

  // Reject internal holes (empty chunk between nonempty ones): those shift
  // later chunk coordinates and silently reconstruct the wrong sequence.
  int last_nonempty = -1;
  for (int encoding_thread_id = 0; encoding_thread_id < encoding_thread_count;
       ++encoding_thread_id) {
    if (decoded_chunks.at(static_cast<size_t>(encoding_thread_id)).empty()) {
      continue;
    }
    if (last_nonempty >= 0 && encoding_thread_id > last_nonempty + 1) {
      throw std::runtime_error(
          "Corrupt archive: missing legacy packed sequence chunk " +
          std::to_string(last_nonempty + 1) + " (internal hole before chunk " +
          std::to_string(encoding_thread_id) + ")");
    }
    last_nonempty = encoding_thread_id;
  }

  return decoded_chunks;
}

} // namespace

auto archive_member_bytes(const decompression_archive_artifact &artifact,
                          const std::string &member_name) -> std::vector<char> {
  const std::string &contents = artifact.require(member_name);
  return {contents.begin(), contents.end()};
}

auto decompress_archive_bsc_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name) -> std::vector<char> {
  std::vector<char> const compressed_bytes =
      archive_member_bytes(artifact, member_name);
  if (compressed_bytes.empty()) {
    return {};
  }
  return bsc_decompress_bytes(compressed_bytes);
}

auto decompress_legacy_archive_bsc_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name) -> std::vector<char> {
  const std::filesystem::path input_path =
      make_legacy_temp_file_path("legacy_member", ".bin");
  const std::filesystem::path output_path =
      make_legacy_temp_file_path("legacy_member_out", ".bin");

  try {
    write_binary_temp_file(input_path, artifact.require(member_name));
    bsc::BSC_decompress(input_path.string().c_str(),
                        output_path.string().c_str());
    std::vector<char> output = read_binary_temp_file(output_path);
    cleanup_legacy_temp_files(input_path, output_path);
    return output;
  } catch (...) {
    cleanup_legacy_temp_files(input_path, output_path);
    throw;
  }
}

void decompress_legacy_archive_bsc_str_array_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name, std::string *string_array,
    uint32_t num_strings, uint32_t *string_lengths) {
  const std::filesystem::path input_path =
      make_legacy_temp_file_path("legacy_str_array", ".bin");
  const std::filesystem::path output_path =
      make_legacy_temp_file_path("legacy_str_array_out", ".bin");

  try {
    write_binary_temp_file(input_path, artifact.require(member_name));
    bsc::BSC_str_array_decompress(input_path.string().c_str(), string_array,
                                  num_strings, string_lengths);
    cleanup_legacy_temp_files(input_path, output_path);
  } catch (...) {
    cleanup_legacy_temp_files(input_path, output_path);
    throw;
  }
}

void decompress_legacy_archive_id_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name, std::string *id_array,
    const uint32_t num_ids) {
  decompress_legacy_id_block_bytes(artifact.require(member_name), id_array,
                                   num_ids);
}

auto slice_monolithic_id_blocks(const decompression_archive_artifact &artifact,
                                const std::string &member_name,
                                const std::span<const uint64_t> file_len_thr,
                                const uint32_t num_reads,
                                const uint32_t num_reads_per_block)
    -> std::vector<std::string> {
  if (!artifact.contains(member_name)) {
    return {};
  }

  if (num_reads_per_block == 0) {
    throw std::runtime_error(
        "Invalid num_reads_per_block in archive metadata: 0");
  }
  const uint32_t num_blocks = (num_reads / num_reads_per_block) +
                              (num_reads % num_reads_per_block != 0 ? 1U : 0U);
  if (num_blocks > file_len_thr.size()) {
    throw std::runtime_error(
        std::string("Archive contains too many ID blocks (") +
        std::to_string(num_blocks) + ") for metadata array size (" +
        std::to_string(file_len_thr.size()) +
        "). Increase array size in params.h.");
  }

  const std::vector<char> packed_bytes =
      decompress_archive_bsc_member(artifact, member_name);
  std::vector<std::string> blocks(static_cast<size_t>(num_blocks));
  size_t cursor = 0;
  for (uint32_t block_index = 0; block_index < num_blocks; ++block_index) {
    const uint64_t block_len =
        spring::at(file_len_thr, static_cast<size_t>(block_index));
    if (block_len == 0) {
      continue;
    }
    if (block_len > packed_bytes.size() - cursor) {
      throw std::runtime_error(
          "Corrupt archive: truncated monolithic ID payload.");
    }
    const auto block_bytes =
        std::span<const char>(packed_bytes)
            .subspan(cursor, static_cast<size_t>(block_len));
    blocks.at(block_index).assign(block_bytes.begin(), block_bytes.end());
    cursor += static_cast<size_t>(block_len);
  }
  if (cursor != packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes in monolithic ID payload.");
  }
  return blocks;
}

auto make_decompress_step_log_message(const char *label,
                                      const uint32_t num_reads_done,
                                      const uint32_t num_reads_cur_step,
                                      const uint32_t num_blocks_done)
    -> std::string {
  std::string message(label);
  message.append(std::to_string(num_reads_done));
  message.append(", reads_this_step=");
  message.append(std::to_string(num_reads_cur_step));
  message.append(", num_blocks_done=");
  message.append(std::to_string(num_blocks_done));
  return message;
}

reference_sequence_store::reference_sequence_store(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_path, const int encoding_thread_count,
    const int decode_thread_count, const compression_params &cp) {
  std::vector<std::string> decoded_chunks;
  if (cp.read_info.legacy_spring) {
    decoded_chunks = decompress_legacy_unpack_seq_chunks(
        artifact, packed_seq_path, encoding_thread_count, decode_thread_count,
        cp);
  } else {
    decoded_chunks = decompress_unpack_seq_chunks(artifact, packed_seq_path,
                                                  encoding_thread_count,
                                                  decode_thread_count, cp);
  }

  chunks_.reserve(static_cast<size_t>(encoding_thread_count));
  uint64_t next_start_offset = 0;
  for (int encoding_thread_id = 0; encoding_thread_id < encoding_thread_count;
       encoding_thread_id++) {
    reference_chunk chunk;
    if (cp.read_info.legacy_spring) {
      if (static_cast<size_t>(encoding_thread_id) >= decoded_chunks.size()) {
        throw std::runtime_error(
            "Corrupt archive: missing decoded sequence chunk " +
            std::to_string(encoding_thread_id));
      }
      chunk.size =
          decoded_chunks.at(static_cast<size_t>(encoding_thread_id)).size();
    } else {
      chunk.size = spring::at(cp.read_info.file_len_seq_thr,
                              static_cast<size_t>(encoding_thread_id));
    }
    chunk.start_offset = next_start_offset;
    next_start_offset += chunk.size;
    if (static_cast<size_t>(encoding_thread_id) < decoded_chunks.size()) {
      chunk.owned_data = std::move(decoded_chunks.at(encoding_thread_id));
    }
    if (chunk.size != chunk.owned_data.size()) {
      throw std::runtime_error(
          "Corrupt archive: sequence chunk " +
          std::to_string(encoding_thread_id) + " length metadata (" +
          std::to_string(chunk.size) + ") does not match decoded size (" +
          std::to_string(chunk.owned_data.size()) + ")");
    }
    start_offsets_.push_back(chunk.start_offset);
    chunks_.push_back(std::move(chunk));
    chunks_.back().data = chunks_.back().owned_data.data();
    total_size_ = next_start_offset;
  }
}

auto reference_sequence_store::read(const read_request request) const
    -> std::string {
  if (request.start_offset >= total_size_ ||
      request.length > total_size_ - request.start_offset) {
    throw std::runtime_error(
        "Corrupt archive: reference read exceeds sequence bounds.");
  }
  std::string read;
  read.reserve(request.length);

  uint64_t remaining = request.length;
  uint64_t current_offset = request.start_offset;
  size_t chunk_index = find_chunk_index(current_offset);
  while (remaining > 0) {
    if (chunk_index >= chunks_.size()) {
      throw std::runtime_error("Corrupt archive: reference read runs past the "
                               "end of the sequence store");
    }
    const reference_chunk &chunk = chunks_.at(chunk_index);
    const uint64_t offset_in_chunk = current_offset - chunk.start_offset;
    const uint64_t copy_size =
        std::min<uint64_t>(remaining, chunk.size - offset_in_chunk);
    const std::span<const char> bases(chunk.data,
                                      static_cast<size_t>(chunk.size));
    const auto piece = bases.subspan(static_cast<size_t>(offset_in_chunk),
                                     static_cast<size_t>(copy_size));
    read.append(piece.data(), piece.size());

    current_offset += copy_size;
    remaining -= copy_size;
    chunk_index++;
  }

  return read;
}

auto reference_sequence_store::find_chunk_index(const uint64_t offset) const
    -> size_t {
  auto const it = std::ranges::upper_bound(start_offsets_, offset);
  if (it == start_offsets_.begin()) {
    throw std::runtime_error(
        "Reference offset out of range (offset=" + std::to_string(offset) +
        ", total=" + std::to_string(total_size_) + ")");
  }
  const size_t chunk_index =
      static_cast<size_t>(std::prev(it) - start_offsets_.begin());
  const auto &chunk = chunks_.at(chunk_index);
  if (offset >= chunk.start_offset + chunk.size) {
    throw std::runtime_error(
        "Reference offset out of range (offset=" + std::to_string(offset) +
        ", chunk_idx=" + std::to_string(chunk_index) +
        ", chunk_start=" + std::to_string(chunk.start_offset) +
        ", chunk_size=" + std::to_string(chunk.size) +
        ", total=" + std::to_string(total_size_) +
        ", num_chunks=" + std::to_string(chunks_.size()) + ")");
  }
  return chunk_index;
}

auto block_file_path(const std::string &base_path, const uint32_t block_num)
    -> std::string {
  std::string path = base_path;
  path.push_back('.');
  path.append(std::to_string(block_num));
  return path;
}

auto compressed_block_file_path(const std::string &base_path,
                                const uint32_t block_num) -> std::string {
  std::string path = block_file_path(base_path, block_num);
  path.append(".bsc");
  return path;
}

auto compute_thread_read_count(const uint32_t step_read_count,
                               const uint32_t num_reads_per_block,
                               const uint64_t thread_id) -> uint32_t {
  return static_cast<uint32_t>(
      std::min(static_cast<uint64_t>(step_read_count),
               (thread_id + 1) * static_cast<uint64_t>(num_reads_per_block)) -
      (thread_id * static_cast<uint64_t>(num_reads_per_block)));
}

auto decode_packed_sequence_chunk_bytes(
    const std::vector<char> &packed_bytes, const int encoding_thread_id,
    const uint64_t num_bases, const bool bisulfite_ternary,
    const char bisulfite_ternary_escape_base) -> std::string {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("decode_packed_sequence_chunk start: chunk=" +
            std::to_string(encoding_thread_id) +
            ", num_bases=" + std::to_string(num_bases) +
            ", ternary=" + (bisulfite_ternary ? "yes" : "no") +
            ", escape_base=" + std::string(1, bisulfite_ternary_escape_base));
  });
  static const std::array<char, 4> base_lookup{'A', 'G', 'C', 'T'};
  // escape 'C' => {A,G,T}; escape 'G' => {A,C,T}. Legacy default is 'C'.
  // 3^5: bytes below this hold five ternary bases; at/above it, a uint16
  // follows.
  constexpr unsigned k_ternary_escape_sentinel = 243U;
  const std::array<char, 3> ternary_bases{
      'A',
      bisulfite_ternary_escape_base == 'G' ? 'C' : 'G',
      'T',
  };

  std::string decoded;
  // The claimed base count is archive-controlled; reserve only what the packed
  // bytes can actually encode so a corrupt count fails validation below.
  constexpr uint64_t k_ternary_bases_per_group = 5;
  decoded.reserve(static_cast<size_t>(std::min<uint64_t>(
      num_bases, packed_bytes.size() * k_ternary_bases_per_group)));
  uint64_t bases_decoded = 0;
  size_t packed_offset = 0;

  const std::span<const char> packed(packed_bytes);
  if (!bisulfite_ternary) {
    while (packed_offset < packed_bytes.size() && bases_decoded < num_bases) {
      auto byte = static_cast<unsigned>(
          static_cast<uint8_t>(packed_bytes.at(packed_offset)));
      packed_offset += 1;
      for (unsigned base_index = 0;
           base_index < 4U && bases_decoded < num_bases; ++base_index) {
        decoded.push_back(base_lookup.at(byte & 3U));
        byte >>= 2U;
        bases_decoded++;
      }
    }
  } else {
    while (packed_offset < packed_bytes.size() && bases_decoded < num_bases) {
      auto byte = static_cast<unsigned>(
          static_cast<uint8_t>(packed_bytes.at(packed_offset)));
      packed_offset += 1;

      if (byte < k_ternary_escape_sentinel) {
        for (unsigned base_index = 0; base_index < k_ternary_bases_per_group &&
                                      bases_decoded < num_bases;
             ++base_index) {
          const unsigned val = byte % 3U;
          byte /= 3U;
          decoded.push_back(ternary_bases.at(val));
          bases_decoded++;
        }
      } else {
        if (packed_offset + sizeof(uint16_t) > packed_bytes.size()) {
          throw std::runtime_error(
              "Corrupt archive: truncated bisulfite sequence escape block.");
        }
        const auto escape_bytes =
            packed.subspan(packed_offset, sizeof(uint16_t));
        uint16_t escape = 0;
        std::memcpy(&escape, escape_bytes.data(), escape_bytes.size());
        packed_offset += sizeof(uint16_t);
        const unsigned escape_bits = escape;
        for (unsigned base_index = 0; base_index < k_ternary_bases_per_group &&
                                      bases_decoded < num_bases;
             ++base_index) {
          const unsigned val = (escape_bits >> (2U * base_index)) & 3U;
          decoded.push_back(base_lookup.at(val));
          bases_decoded++;
        }
      }
    }
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("decode_packed_sequence_chunk done: chunk=" +
            std::to_string(encoding_thread_id) +
            ", bases=" + std::to_string(bases_decoded));
  });
  if (bases_decoded != num_bases) {
    throw std::runtime_error(
        "Corrupt archive: sequence chunk decoded base count mismatch.");
  }
  if (packed_offset != packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes in packed sequence chunk.");
  }
  return decoded;
}

auto compute_num_reads_per_step(const reads_per_step_request &request)
    -> uint64_t {
  if (request.num_reads_per_block == 0) {
    throw std::runtime_error(
        "Invalid num_reads_per_block in archive metadata: 0");
  }
  uint64_t num_reads_per_step =
      static_cast<uint64_t>(request.thread_count) * request.num_reads_per_block;
  const uint64_t total_reads =
      request.paired_end ? request.num_reads / 2 : request.num_reads;
  num_reads_per_step = std::min(num_reads_per_step, total_reads);
  return num_reads_per_step;
}

auto compute_num_reads_cur_step(const current_step_request &request)
    -> uint32_t {
  const uint32_t total_reads =
      request.paired_end ? request.num_reads / 2 : request.num_reads;
  if (request.num_reads_done + request.num_reads_per_step >= total_reads) {
    return total_reads - request.num_reads_done;
  }
  return static_cast<uint32_t>(request.num_reads_per_step);
}

auto resolve_num_reads_per_block(const compression_params &cp,
                                 const bool long_mode) -> uint32_t {
  // Compression only writes NUM_READS_PER_BLOCK(_LONG); a far larger value can
  // only come from corrupt metadata and would size every step buffer from it.
  constexpr int kMaxReadsPerBlock = 16'777'216;
  const int declared = long_mode ? cp.encoding.num_reads_per_block_long
                                 : cp.encoding.num_reads_per_block;
  if (declared <= 0 || declared > kMaxReadsPerBlock) {
    throw std::runtime_error(
        "Invalid num_reads_per_block in archive metadata: " +
        std::to_string(declared));
  }
  if (cp.encoding.paired_end && (cp.read_info.num_reads % 2U) != 0U) {
    throw std::runtime_error(
        "Corrupt archive: paired-end num_reads must be even (got " +
        std::to_string(cp.read_info.num_reads) + ")");
  }
  return static_cast<uint32_t>(declared);
}

auto resolve_archive_encoding_thread_count(const compression_params &cp)
    -> int {
  const int declared = cp.encoding.num_thr;
  if (declared <= 0 ||
      std::cmp_greater(declared,
                       compression_params::ReadMetadata::kFileLenThrSize)) {
    throw std::runtime_error(
        "Invalid encoding thread count in archive metadata: " +
        std::to_string(declared));
  }

  // Only sequence chunk lengths are per-thread. file_len_id_thr is indexed by
  // ID block, so its extent says nothing about the encoder thread count.
  int inferred = 0;
  for (size_t i = 0; i < compression_params::ReadMetadata::kFileLenThrSize;
       i++) {
    if (spring::at(cp.read_info.file_len_seq_thr, i) != 0) {
      inferred = static_cast<int>(i) + 1;
    }
  }

  const int resolved = std::max(declared, inferred);
  if (resolved != declared) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("Archive metadata thread count mismatch: declared=" +
              std::to_string(declared) + ", inferred_from_lengths=" +
              std::to_string(inferred) + ", using=" + std::to_string(resolved));
    });
  }
  return resolved;
}

auto decompress_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, const int encoding_thread_count,
    const int decoding_thread_count, const compression_params &cp)
    -> std::vector<std::string> {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("decompress_unpack_seq start: base_path=" + packed_seq_base_path +
            ", encoding_threads=" + std::to_string(encoding_thread_count) +
            ", decoding_threads=" + std::to_string(decoding_thread_count));
  });
  const std::string monolithic_compressed_path = packed_seq_base_path + ".bsc";

  if (artifact.contains(monolithic_compressed_path) &&
      artifact.require(monolithic_compressed_path).empty()) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return "Skipping sequence unpack: monolithic archive is empty.";
    });
    return std::vector<std::string>(static_cast<size_t>(encoding_thread_count));
  }

  std::vector<char> monolithic_packed_bytes =
      decompress_archive_bsc_member(artifact, monolithic_compressed_path);
  size_t monolithic_cursor = 0;

  if (std::cmp_greater(encoding_thread_count,
                       compression_params::ReadMetadata::kFileLenThrSize)) {
    std::ostringstream error;
    error
        << "Archive indicates too many sequence chunks (encoding_thread_count="
        << encoding_thread_count << ") for metadata array size ("
        << compression_params::ReadMetadata::kFileLenThrSize
        << "). Increase array size in params.h or recreate archive.";
    throw std::runtime_error(error.str());
  }

  std::vector<std::vector<char>> packed_chunks(
      static_cast<size_t>(encoding_thread_count));
  for (int tid = 0; tid < encoding_thread_count; tid++) {
    uint64_t chunk_bytes = 0;
    if (monolithic_cursor + sizeof(uint64_t) > monolithic_packed_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: failed reading packed chunk size header for tid=" +
          std::to_string(tid));
    }
    const auto size_bytes = std::span<const char>(monolithic_packed_bytes)
                                .subspan(monolithic_cursor, sizeof(uint64_t));
    std::memcpy(&chunk_bytes, size_bytes.data(), size_bytes.size());
    monolithic_cursor += sizeof(uint64_t);
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("Slicing chunk tid=" + std::to_string(tid) +
              ", packed_size=" + std::to_string(chunk_bytes));
    });
    if (chunk_bytes > monolithic_packed_bytes.size() - monolithic_cursor) {
      throw std::runtime_error(
          "Corrupt archive: truncated packed sequence stream while slicing "
          "monolithic data");
    }
    const auto chunk_payload =
        std::span<const char>(monolithic_packed_bytes)
            .subspan(monolithic_cursor, static_cast<size_t>(chunk_bytes));
    packed_chunks.at(static_cast<size_t>(tid))
        .assign(chunk_payload.begin(), chunk_payload.end());
    monolithic_cursor += static_cast<size_t>(chunk_bytes);
  }
  if (monolithic_cursor != monolithic_packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes after packed sequence chunks.");
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return "decompress_unpack_seq slicing complete; starting per-chunk decode.";
  });

  std::exception_ptr decode_exception;
  std::vector<std::string> decoded_chunks(
      static_cast<size_t>(encoding_thread_count));
  std::mutex error_mutex;
  parallel_for(
      0, encoding_thread_count, decoding_thread_count,
      [&](int64_t encoding_thread_id_i64) -> void {
        const int encoding_thread_id = static_cast<int>(encoding_thread_id_i64);
        const auto chunk_index = static_cast<size_t>(encoding_thread_id);
        try {
          decoded_chunks.at(chunk_index) = decode_packed_sequence_chunk_bytes(
              packed_chunks.at(chunk_index), encoding_thread_id,
              spring::at(cp.read_info.file_len_seq_thr, chunk_index),
              cp.encoding.bisulfite_ternary,
              cp.encoding.bisulfite_ternary_escape_base);
        } catch (...) {
          std::scoped_lock const lock(error_mutex);
          decode_exception = std::current_exception();
        }
      });
  if (decode_exception) {
    std::rethrow_exception(decode_exception);
  }
  spring::Logger::log_debug_lazy(
      [&]() -> decltype(auto) { return "decompress_unpack_seq complete."; });
  return decoded_chunks;
}

void set_dec_noise_array(decoded_noise_lookup &dec_noise) {
  // Zero-fill so corrupt codes / non-ACGTN bases never read indeterminate
  // memory; apply_noise_codes_to_read rejects '\0' lookup results. Table is
  // 256-wide so any uint8_t index is in-bounds.
  for (auto &row : dec_noise) {
    row.fill('\0');
  }
  dec_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('0')) = 'C';
  dec_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('1')) = 'G';
  dec_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('2')) = 'T';
  dec_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('3')) = 'N';
  dec_noise.at(static_cast<uint8_t>('C')).at(static_cast<uint8_t>('0')) = 'A';
  dec_noise.at(static_cast<uint8_t>('C')).at(static_cast<uint8_t>('1')) = 'G';
  dec_noise.at(static_cast<uint8_t>('C')).at(static_cast<uint8_t>('2')) = 'T';
  dec_noise.at(static_cast<uint8_t>('C')).at(static_cast<uint8_t>('3')) = 'N';
  dec_noise.at(static_cast<uint8_t>('G')).at(static_cast<uint8_t>('0')) = 'T';
  dec_noise.at(static_cast<uint8_t>('G')).at(static_cast<uint8_t>('1')) = 'A';
  dec_noise.at(static_cast<uint8_t>('G')).at(static_cast<uint8_t>('2')) = 'C';
  dec_noise.at(static_cast<uint8_t>('G')).at(static_cast<uint8_t>('3')) = 'N';
  dec_noise.at(static_cast<uint8_t>('T')).at(static_cast<uint8_t>('0')) = 'G';
  dec_noise.at(static_cast<uint8_t>('T')).at(static_cast<uint8_t>('1')) = 'C';
  dec_noise.at(static_cast<uint8_t>('T')).at(static_cast<uint8_t>('2')) = 'A';
  dec_noise.at(static_cast<uint8_t>('T')).at(static_cast<uint8_t>('3')) = 'N';
  dec_noise.at(static_cast<uint8_t>('N')).at(static_cast<uint8_t>('0')) = 'A';
  dec_noise.at(static_cast<uint8_t>('N')).at(static_cast<uint8_t>('1')) = 'G';
  dec_noise.at(static_cast<uint8_t>('N')).at(static_cast<uint8_t>('2')) = 'C';
  dec_noise.at(static_cast<uint8_t>('N')).at(static_cast<uint8_t>('3')) = 'T';
}

} // namespace spring
