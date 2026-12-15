// Implements archive-loading helpers used by decompression separately from the
// record reconstruction loops.

#include "decompress_archive_io.h"
#include "io_utils.h"
#include "legacy_id_codec.h"
#include "libbsc/bsc.h"
#include "progress.h"
#include "thread_pool.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace spring {

namespace {

std::atomic<uint64_t> g_legacy_temp_file_counter{0};

std::filesystem::path make_legacy_temp_file_path(const std::string &stem,
                                                 const std::string &suffix) {
  const uint64_t counter = g_legacy_temp_file_counter.fetch_add(1);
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
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output.is_open()) {
    throw std::runtime_error("Failed to create legacy decode temp file: " +
                             path.generic_string());
  }
  if (!bytes.empty()) {
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  }
  if (!output.good()) {
    throw std::runtime_error("Failed writing legacy decode temp file: " +
                             path.generic_string());
  }
}

std::vector<char> read_binary_temp_file(const std::filesystem::path &path) {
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

std::string
decode_legacy_packed_sequence_chunk_bytes(const std::vector<char> &packed_bytes,
                                          const int encoding_thread_id,
                                          const uint64_t num_bases) {
  SPRING_LOG_DEBUG("decode_legacy_packed_sequence_chunk start: chunk=" +
                   std::to_string(encoding_thread_id) +
                   ", packed_bytes=" + std::to_string(packed_bytes.size()) +
                   ", num_bases=" + std::to_string(num_bases));
  static const char base_lookup[4] = {'A', 'C', 'G', 'T'};

  // When metadata provides a base count, stop there so padding bits in the last
  // packed byte do not become part of the reference coordinate space.
  const uint64_t bases_needed =
      num_bases > 0 ? num_bases
                    : static_cast<uint64_t>(packed_bytes.size()) * 4ULL;

  std::string decoded;
  decoded.reserve(static_cast<size_t>(bases_needed));
  uint64_t bases_decoded = 0;
  size_t packed_offset = 0;
  while (packed_offset < packed_bytes.size() && bases_decoded < bases_needed) {
    uint8_t byte = static_cast<uint8_t>(packed_bytes[packed_offset++]);
    for (int i = 0; i < 4 && bases_decoded < bases_needed; ++i) {
      decoded.push_back(base_lookup[byte & 3]);
      byte >>= 2;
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

  SPRING_LOG_DEBUG("decode_legacy_packed_sequence_chunk done: chunk=" +
                   std::to_string(encoding_thread_id) +
                   ", bases=" + std::to_string(decoded.size()));
  return decoded;
}

std::vector<std::string> decompress_legacy_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, const int encoding_thread_count,
    const int decoding_thread_count, const compression_params &cp) {
  std::vector<std::string> decoded_chunks(
      static_cast<size_t>(encoding_thread_count));
  std::string *const decoded_chunks_data = decoded_chunks.data();
  std::exception_ptr captured_exception;

  std::mutex error_mutex;
  parallel_for(
      0, encoding_thread_count, decoding_thread_count,
      [&](int64_t encoding_thread_id_i64) {
        const int encoding_thread_id = static_cast<int>(encoding_thread_id_i64);
        do {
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
              continue;
            }

            std::vector<char> packed_bytes =
                decompress_legacy_archive_bsc_member(artifact, packed_member);
            const uint64_t expected_bases =
                cp.read_info.file_len_seq_thr[encoding_thread_id];
            std::string decoded = decode_legacy_packed_sequence_chunk_bytes(
                packed_bytes, encoding_thread_id, expected_bases);
            if (artifact.contains(tail_member)) {
              decoded.append(artifact.require(tail_member));
            }
            decoded_chunks_data[static_cast<size_t>(encoding_thread_id)] =
                std::move(decoded);
          } catch (...) {
            std::lock_guard<std::mutex> lock(error_mutex);
            if (!captured_exception) {
              captured_exception = std::current_exception();
            }
          }
        } while (false);
      });

  if (captured_exception) {
    std::rethrow_exception(captured_exception);
  }

  // Reject internal holes (empty chunk between nonempty ones): those shift
  // later chunk coordinates and silently reconstruct the wrong sequence.
  int last_nonempty = -1;
  for (int encoding_thread_id = 0; encoding_thread_id < encoding_thread_count;
       ++encoding_thread_id) {
    if (decoded_chunks[static_cast<size_t>(encoding_thread_id)].empty()) {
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

std::vector<char>
archive_member_bytes(const decompression_archive_artifact &artifact,
                     const std::string &member_name) {
  const std::string &contents = artifact.require(member_name);
  return std::vector<char>(contents.begin(), contents.end());
}

std::vector<char>
decompress_archive_bsc_member(const decompression_archive_artifact &artifact,
                              const std::string &member_name) {
  std::vector<char> compressed_bytes =
      archive_member_bytes(artifact, member_name);
  if (compressed_bytes.empty()) {
    return {};
  }
  return bsc_decompress_bytes(compressed_bytes);
}

std::vector<char> decompress_legacy_archive_bsc_member(
    const decompression_archive_artifact &artifact,
    const std::string &member_name) {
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

std::vector<std::string> slice_monolithic_id_blocks(
    const decompression_archive_artifact &artifact,
    const std::string &member_name, const uint64_t *file_len_thr,
    const uint32_t num_reads, const uint32_t num_reads_per_block) {
  if (!artifact.contains(member_name)) {
    return {};
  }

  const std::vector<char> packed_bytes =
      decompress_archive_bsc_member(artifact, member_name);
  const uint32_t num_blocks =
      (num_reads + num_reads_per_block - 1) / num_reads_per_block;
  if (num_blocks > compression_params::ReadMetadata::kFileLenThrSize) {
    throw std::runtime_error(
        std::string("Archive contains too many ID blocks (") +
        std::to_string(num_blocks) + ") for metadata array size (" +
        std::to_string(compression_params::ReadMetadata::kFileLenThrSize) +
        "). Increase array size in params.h.");
  }

  std::vector<std::string> blocks(static_cast<size_t>(num_blocks));
  size_t cursor = 0;
  for (uint32_t block_index = 0; block_index < num_blocks; ++block_index) {
    const uint64_t block_len = file_len_thr[block_index];
    if (block_len == 0) {
      continue;
    }
    if (cursor + block_len > packed_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: truncated monolithic ID payload.");
    }
    blocks[block_index].assign(packed_bytes.data() + cursor,
                               static_cast<size_t>(block_len));
    cursor += static_cast<size_t>(block_len);
  }
  if (cursor != packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes in monolithic ID payload.");
  }
  return blocks;
}

std::string make_decompress_step_log_message(const char *label,
                                             const uint32_t num_reads_done,
                                             const uint32_t num_reads_cur_step,
                                             const uint32_t num_blocks_done) {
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
          decoded_chunks[static_cast<size_t>(encoding_thread_id)].size();
    } else {
      chunk.size = cp.read_info.file_len_seq_thr[encoding_thread_id];
    }
    chunk.start_offset = next_start_offset;
    next_start_offset += chunk.size;
    if (static_cast<size_t>(encoding_thread_id) < decoded_chunks.size()) {
      chunk.owned_data = std::move(decoded_chunks[encoding_thread_id]);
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

std::string reference_sequence_store::read(const uint64_t start_offset,
                                           const uint32_t read_length) const {
  std::string read;
  read.reserve(read_length);

  uint64_t remaining = read_length;
  uint64_t current_offset = start_offset;
  size_t chunk_index = find_chunk_index(current_offset);
  while (remaining > 0) {
    if (chunk_index >= chunks_.size()) {
      throw std::runtime_error("Corrupt archive: reference read runs past the "
                               "end of the sequence store");
    }
    const reference_chunk &chunk = chunks_[chunk_index];
    const uint64_t offset_in_chunk = current_offset - chunk.start_offset;
    const uint64_t copy_size =
        std::min<uint64_t>(remaining, chunk.size - offset_in_chunk);
    read.append(chunk.data + offset_in_chunk, static_cast<size_t>(copy_size));

    current_offset += copy_size;
    remaining -= copy_size;
    chunk_index++;
  }

  return read;
}

size_t reference_sequence_store::find_chunk_index(const uint64_t offset) const {
  auto it = std::ranges::upper_bound(start_offsets_, offset);
  if (it == start_offsets_.begin()) {
    throw std::runtime_error(
        "Reference offset out of range (offset=" + std::to_string(offset) +
        ", total=" + std::to_string(total_size_) + ")");
  }
  const size_t chunk_index =
      static_cast<size_t>(std::prev(it) - start_offsets_.begin());
  const auto &chunk = chunks_[chunk_index];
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

std::string block_file_path(const std::string &base_path,
                            const uint32_t block_num) {
  std::string path = base_path;
  path.push_back('.');
  path.append(std::to_string(block_num));
  return path;
}

std::string compressed_block_file_path(const std::string &base_path,
                                       const uint32_t block_num) {
  std::string path = block_file_path(base_path, block_num);
  path.append(".bsc");
  return path;
}

uint32_t compute_thread_read_count(const uint32_t step_read_count,
                                   const uint32_t num_reads_per_block,
                                   const uint64_t thread_id) {
  return static_cast<uint32_t>(
      std::min((uint64_t)step_read_count,
               (thread_id + 1) * (uint64_t)num_reads_per_block) -
      thread_id * (uint64_t)num_reads_per_block);
}

std::string decode_packed_sequence_chunk_bytes(
    const std::vector<char> &packed_bytes, const int encoding_thread_id,
    const uint64_t num_bases, const bool bisulfite_ternary,
    const char bisulfite_ternary_escape_base) {
  SPRING_LOG_DEBUG("decode_packed_sequence_chunk start: chunk=" +
                   std::to_string(encoding_thread_id) +
                   ", num_bases=" + std::to_string(num_bases) + ", ternary=" +
                   (bisulfite_ternary ? "yes" : "no") + ", escape_base=" +
                   std::string(1, bisulfite_ternary_escape_base));
  static const char base_lookup[4] = {'A', 'G', 'C', 'T'};
  // escape 'C' => {A,G,T}; escape 'G' => {A,C,T}. Legacy default is 'C'.
  const char ternary_bases[3] = {
      'A',
      bisulfite_ternary_escape_base == 'G' ? 'C' : 'G',
      'T',
  };

  std::string decoded;
  decoded.reserve(static_cast<size_t>(num_bases));
  uint64_t bases_decoded = 0;
  size_t packed_offset = 0;

  if (!bisulfite_ternary) {
    while (packed_offset < packed_bytes.size() && bases_decoded < num_bases) {
      uint8_t byte = static_cast<uint8_t>(packed_bytes[packed_offset++]);
      for (int i = 0; i < 4 && bases_decoded < num_bases; i++) {
        decoded.push_back(base_lookup[byte & 3]);
        byte >>= 2;
        bases_decoded++;
      }
    }
  } else {
    while (packed_offset < packed_bytes.size() && bases_decoded < num_bases) {
      uint8_t byte = static_cast<uint8_t>(packed_bytes[packed_offset++]);

      if (byte < 243) {
        for (int k = 0; k < 5 && bases_decoded < num_bases; k++) {
          uint8_t val = byte % 3;
          byte /= 3;
          decoded.push_back(ternary_bases[val]);
          bases_decoded++;
        }
      } else {
        if (packed_offset + sizeof(uint16_t) > packed_bytes.size()) {
          throw std::runtime_error(
              "Corrupt archive: truncated bisulfite sequence escape block.");
        }
        uint16_t escape = 0;
        std::memcpy(&escape, packed_bytes.data() + packed_offset,
                    sizeof(uint16_t));
        packed_offset += sizeof(uint16_t);
        for (int k = 0; k < 5 && bases_decoded < num_bases; k++) {
          uint8_t val = (escape >> (2 * k)) & 3;
          decoded.push_back(base_lookup[val]);
          bases_decoded++;
        }
      }
    }
  }
  SPRING_LOG_DEBUG("decode_packed_sequence_chunk done: chunk=" +
                   std::to_string(encoding_thread_id) +
                   ", bases=" + std::to_string(bases_decoded));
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

uint64_t compute_num_reads_per_step(const uint32_t num_reads,
                                    const uint32_t num_reads_per_block,
                                    const int num_thr, const bool paired_end) {
  if (num_reads_per_block == 0) {
    throw std::runtime_error(
        "Invalid num_reads_per_block in archive metadata: 0");
  }
  uint64_t num_reads_per_step =
      static_cast<uint64_t>(num_thr) * num_reads_per_block;
  const uint64_t total_reads = paired_end ? num_reads / 2 : num_reads;
  if (num_reads_per_step > total_reads)
    num_reads_per_step = total_reads;
  return num_reads_per_step;
}

uint32_t compute_num_reads_cur_step(const uint32_t num_reads,
                                    const uint32_t num_reads_done,
                                    const uint64_t num_reads_per_step,
                                    const bool paired_end) {
  const uint32_t total_reads = paired_end ? num_reads / 2 : num_reads;
  if (num_reads_done + num_reads_per_step >= total_reads)
    return total_reads - num_reads_done;
  return static_cast<uint32_t>(num_reads_per_step);
}

uint32_t resolve_num_reads_per_block(const compression_params &cp,
                                     const bool long_mode) {
  const int declared = long_mode ? cp.encoding.num_reads_per_block_long
                                 : cp.encoding.num_reads_per_block;
  if (declared <= 0) {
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

int resolve_archive_encoding_thread_count(const compression_params &cp) {
  const int declared = cp.encoding.num_thr;
  if (declared <= 0 ||
      std::cmp_greater(declared,
                       compression_params::ReadMetadata::kFileLenThrSize)) {
    throw std::runtime_error(
        "Invalid encoding thread count in archive metadata: " +
        std::to_string(declared));
  }

  int inferred = 0;
  for (size_t i = 0; i < compression_params::ReadMetadata::kFileLenThrSize;
       i++) {
    if (cp.read_info.file_len_seq_thr[i] != 0 ||
        cp.read_info.file_len_id_thr[i] != 0) {
      inferred = static_cast<int>(i) + 1;
    }
  }

  const int resolved = std::max(declared, inferred);
  if (resolved != declared) {
    SPRING_LOG_DEBUG("Archive metadata thread count mismatch: declared=" +
                     std::to_string(declared) +
                     ", inferred_from_lengths=" + std::to_string(inferred) +
                     ", using=" + std::to_string(resolved));
  }
  return resolved;
}

std::vector<std::string> decompress_unpack_seq_chunks(
    const decompression_archive_artifact &artifact,
    const std::string &packed_seq_base_path, const int encoding_thread_count,
    const int decoding_thread_count, const compression_params &cp) {
  SPRING_LOG_DEBUG(
      "decompress_unpack_seq start: base_path=" + packed_seq_base_path +
      ", encoding_threads=" + std::to_string(encoding_thread_count) +
      ", decoding_threads=" + std::to_string(decoding_thread_count));
  const std::string monolithic_compressed_path = packed_seq_base_path + ".bsc";

  if (artifact.contains(monolithic_compressed_path) &&
      artifact.require(monolithic_compressed_path).empty()) {
    SPRING_LOG_DEBUG("Skipping sequence unpack: monolithic archive is empty.");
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
    std::memcpy(&chunk_bytes,
                monolithic_packed_bytes.data() + monolithic_cursor,
                sizeof(uint64_t));
    monolithic_cursor += sizeof(uint64_t);
    SPRING_LOG_DEBUG("Slicing chunk tid=" + std::to_string(tid) +
                     ", packed_size=" + std::to_string(chunk_bytes));
    if (monolithic_cursor + chunk_bytes > monolithic_packed_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: truncated packed sequence stream while slicing "
          "monolithic data");
    }
    packed_chunks[static_cast<size_t>(tid)].assign(
        monolithic_packed_bytes.data() + monolithic_cursor,
        monolithic_packed_bytes.data() + monolithic_cursor +
            static_cast<size_t>(chunk_bytes));
    monolithic_cursor += static_cast<size_t>(chunk_bytes);
  }
  if (monolithic_cursor != monolithic_packed_bytes.size()) {
    throw std::runtime_error(
        "Corrupt archive: trailing bytes after packed sequence chunks.");
  }
  SPRING_LOG_DEBUG(
      "decompress_unpack_seq slicing complete; starting per-chunk decode.");

  std::exception_ptr decode_exception;
  std::vector<std::string> decoded_chunks(
      static_cast<size_t>(encoding_thread_count));
  std::vector<char> *const packed_chunks_data = packed_chunks.data();
  std::string *const decoded_chunks_data = decoded_chunks.data();
  std::mutex error_mutex;
  parallel_for(
      0, encoding_thread_count, decoding_thread_count,
      [&](int64_t encoding_thread_id_i64) {
        const int encoding_thread_id = static_cast<int>(encoding_thread_id_i64);
        try {
          decoded_chunks_data[static_cast<size_t>(encoding_thread_id)] =
              decode_packed_sequence_chunk_bytes(
                  packed_chunks_data[static_cast<size_t>(encoding_thread_id)],
                  encoding_thread_id,
                  cp.read_info.file_len_seq_thr[encoding_thread_id],
                  cp.encoding.bisulfite_ternary,
                  cp.encoding.bisulfite_ternary_escape_base);
        } catch (...) {
          std::lock_guard<std::mutex> lock(error_mutex);
          decode_exception = std::current_exception();
        }
      });
  if (decode_exception) {
    std::rethrow_exception(decode_exception);
  }
  SPRING_LOG_DEBUG("decompress_unpack_seq complete.");
  return decoded_chunks;
}

void set_dec_noise_array(std::array<std::array<char, 256>, 256> &dec_noise) {
  // Zero-fill so corrupt codes / non-ACGTN bases never read indeterminate
  // memory; apply_noise_codes_to_read rejects '\0' lookup results. Table is
  // 256-wide so any uint8_t index is in-bounds.
  for (auto &row : dec_noise) {
    row.fill('\0');
  }
  dec_noise[(uint8_t)'A'][(uint8_t)'0'] = 'C';
  dec_noise[(uint8_t)'A'][(uint8_t)'1'] = 'G';
  dec_noise[(uint8_t)'A'][(uint8_t)'2'] = 'T';
  dec_noise[(uint8_t)'A'][(uint8_t)'3'] = 'N';
  dec_noise[(uint8_t)'C'][(uint8_t)'0'] = 'A';
  dec_noise[(uint8_t)'C'][(uint8_t)'1'] = 'G';
  dec_noise[(uint8_t)'C'][(uint8_t)'2'] = 'T';
  dec_noise[(uint8_t)'C'][(uint8_t)'3'] = 'N';
  dec_noise[(uint8_t)'G'][(uint8_t)'0'] = 'T';
  dec_noise[(uint8_t)'G'][(uint8_t)'1'] = 'A';
  dec_noise[(uint8_t)'G'][(uint8_t)'2'] = 'C';
  dec_noise[(uint8_t)'G'][(uint8_t)'3'] = 'N';
  dec_noise[(uint8_t)'T'][(uint8_t)'0'] = 'G';
  dec_noise[(uint8_t)'T'][(uint8_t)'1'] = 'C';
  dec_noise[(uint8_t)'T'][(uint8_t)'2'] = 'A';
  dec_noise[(uint8_t)'T'][(uint8_t)'3'] = 'N';
  dec_noise[(uint8_t)'N'][(uint8_t)'0'] = 'A';
  dec_noise[(uint8_t)'N'][(uint8_t)'1'] = 'G';
  dec_noise[(uint8_t)'N'][(uint8_t)'2'] = 'C';
  dec_noise[(uint8_t)'N'][(uint8_t)'3'] = 'T';
}

} // namespace spring
