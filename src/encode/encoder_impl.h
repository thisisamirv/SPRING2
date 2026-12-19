// Implements the templated overlap encoder and singleton handling pipeline
// that produces archive-ready read streams.

#ifndef SPRING_ENCODER_IMPL_H_
#define SPRING_ENCODER_IMPL_H_

#include "bitset_dictionary.h"
#include "dna_utils.h"
#include "encoder.h"
#include "fs_utils.h"
#include "hamming_bitset.h"
#include "progress.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace spring {

template <size_t bitset_size> struct encoder_global_b {
  // 256 entries so any uint8_t DNA index is in-bounds; stringtobitset
  // uppercases and rejects non-ACGTN before indexing.
  std::vector<std::array<std::bitset<bitset_size>, 256>> basemask;
  std::vector<std::bitset<bitset_size> *> basemask_ptrs;
  int max_readlen;
  std::bitset<bitset_size> mask63;
  explicit encoder_global_b(int max_readlen_param)
      : basemask(), max_readlen(max_readlen_param) {
    basemask.resize(static_cast<size_t>(max_readlen_param));
    basemask_ptrs.resize(static_cast<size_t>(max_readlen_param));
    for (int i = 0; i < max_readlen_param; i++) {
      basemask_ptrs[i] = basemask[static_cast<size_t>(i)].data();
    }
  }
  encoder_global_b(const encoder_global_b &) = delete;
  encoder_global_b &operator=(const encoder_global_b &) = delete;
  ~encoder_global_b() = default;
};

namespace detail {

template <typename T>
inline bool read_buffer_value(const std::string &buffer, size_t &offset,
                              T &value) {
  if (offset + sizeof(T) > buffer.size()) {
    return false;
  }
  std::memcpy(&value, buffer.data() + offset, sizeof(T));
  offset += sizeof(T);
  return true;
}

inline bool read_buffer_record(const std::string &buffer, size_t &offset,
                               std::string &value) {
  uint32_t record_size = 0;
  if (!read_buffer_value(buffer, offset, record_size)) {
    return false;
  }
  if (offset + record_size > buffer.size()) {
    return false;
  }
  value.assign(buffer.data() + offset, record_size);
  offset += record_size;
  return true;
}

// File-based counterparts for streaming singleton data from disk.
template <typename T> inline bool read_file_value(std::istream &in, T &value) {
  return static_cast<bool>(
      in.read(reinterpret_cast<char *>(&value), sizeof(T)));
}

inline void merge_position_entries(std::istream &in, std::ostream &out,
                                   uint64_t base) {
  uint64_t position = 0;
  while (read_file_value(in, position)) {
    position += base;
    out.write(reinterpret_cast<const char *>(&position), sizeof(position));
  }
  if (in.bad() || !in.eof() || in.gcount() != 0) {
    throw std::runtime_error("encoder_main: failed reading position entries");
  }
}

inline bool read_file_record(std::istream &in, std::string &value) {
  uint32_t record_size = 0;
  if (!read_file_value(in, record_size)) {
    return false;
  }
  value.resize(record_size);
  return static_cast<bool>(in.read(value.data(), record_size));
}

// Shared MT remaining flags: unlocked peeks race locked clears — use
// atomic_ref (same pattern as bbhashdict::empty_bin / reorder).
inline bool is_remaining_read(const uint8_t *remaining_reads,
                              const uint32_t read_id) {
  return std::atomic_ref(const_cast<uint8_t &>(remaining_reads[read_id]))
             .load(std::memory_order_relaxed) != 0;
}
inline void clear_remaining_read(uint8_t *remaining_reads,
                                 const uint32_t read_id) {
  std::atomic_ref(remaining_reads[read_id]).store(0, std::memory_order_relaxed);
}

template <size_t bitset_size>
uint32_t write_unaligned_range(
    reordered_stream_artifact &artifact, const std::bitset<bitset_size> *reads,
    const uint32_t *read_orders, const uint16_t *read_lengths,
    const uint8_t *remaining_reads,
    const encoder_global_b<bitset_size> &encoder_bits,
    const uint32_t begin_read_index, const uint32_t end_read_index,
    uint64_t &unaligned_length) {
  uint32_t remaining_read_count = 0;
  for (uint32_t read_index = begin_read_index; read_index < end_read_index;
       read_index++) {
    if (!is_remaining_read(remaining_reads, read_index)) {
      continue;
    }

    remaining_read_count++;
    const std::string unaligned_read = bitsettostring<bitset_size>(
        reads[read_index], read_lengths[read_index], encoder_bits);
    artifact.read_order_entries.push_back(read_orders[read_index]);
    artifact.read_length_entries.push_back(read_lengths[read_index]);
    const uint32_t unaligned_size =
        static_cast<uint32_t>(unaligned_read.size());
    const size_t old_size = artifact.unaligned_serialized.size();
    artifact.unaligned_serialized.resize(old_size + sizeof(uint32_t) +
                                         unaligned_read.size());
    std::memcpy(artifact.unaligned_serialized.data() + old_size,
                &unaligned_size, sizeof(uint32_t));
    if (!unaligned_read.empty()) {
      std::memcpy(artifact.unaligned_serialized.data() + old_size +
                      sizeof(uint32_t),
                  unaligned_read.data(), unaligned_read.size());
    }
    unaligned_length += read_lengths[read_index];
  }

  return remaining_read_count;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Disk-path helpers: flush per-thread metadata to disk during encoding, then
// stream-merge per-thread files into final artifact files after the parallel
// loop.
// ---------------------------------------------------------------------------
namespace detail {

// Streaming variant of write_unaligned_range: writes directly to open output
// streams instead of accumulating in an in-memory buffer.  Used in disk_path
// mode to avoid a ~100 GB peak allocation for large singleton pools.
template <size_t bitset_size>
uint32_t write_unaligned_range_streaming(
    std::ofstream &readorder_out, std::ofstream &readlen_out,
    std::ofstream &unaligned_out, const std::bitset<bitset_size> *reads,
    const uint32_t *read_orders, const uint16_t *read_lengths,
    const uint8_t *remaining_reads,
    const encoder_global_b<bitset_size> &encoder_bits,
    const uint32_t begin_read_index, const uint32_t end_read_index,
    uint64_t &unaligned_length) {
  uint32_t unaligned_read_count = 0;
  for (uint32_t read_index = begin_read_index; read_index < end_read_index;
       read_index++) {
    if (!is_remaining_read(remaining_reads, read_index)) {
      continue;
    }
    unaligned_read_count++;
    const std::string seq = bitsettostring<bitset_size>(
        reads[read_index], read_lengths[read_index], encoder_bits);
    readorder_out.write(
        reinterpret_cast<const char *>(&read_orders[read_index]),
        sizeof(uint32_t));
    readlen_out.write(reinterpret_cast<const char *>(&read_lengths[read_index]),
                      sizeof(uint16_t));
    const uint32_t seq_size = static_cast<uint32_t>(seq.size());
    unaligned_out.write(reinterpret_cast<const char *>(&seq_size),
                        sizeof(uint32_t));
    if (!seq.empty()) {
      unaligned_out.write(seq.data(), static_cast<std::streamsize>(seq.size()));
    }
    unaligned_length += read_lengths[read_index];
  }
  return unaligned_read_count;
}

// Per-thread flush: append accumulated metadata (except sequence_bytes) to the
// six open per-thread binary files and clear the in-memory vectors/strings.
// Called periodically from within the parallel loop to cap per-thread RAM
// usage. Returns false if any spill write failed so the caller can abort the
// shard.
inline bool flush_thread_metadata_to_disk(encoded_metadata_buffer &metadata,
                                          std::ofstream &pos_out,
                                          std::ofstream &noise_out,
                                          std::ofstream &noisepos_out,
                                          std::ofstream &orient_out,
                                          std::ofstream &readlen_out,
                                          std::ofstream &readorder_out) {
  if (!metadata.position_entries.empty()) {
    pos_out.write(
        reinterpret_cast<const char *>(metadata.position_entries.data()),
        static_cast<std::streamsize>(metadata.position_entries.size() *
                                     sizeof(uint64_t)));
    metadata.position_entries.clear();
  }
  if (!metadata.noise_serialized.empty()) {
    noise_out.write(
        metadata.noise_serialized.data(),
        static_cast<std::streamsize>(metadata.noise_serialized.size()));
    metadata.noise_serialized.clear();
  }
  if (!metadata.noise_positions.empty()) {
    noisepos_out.write(
        reinterpret_cast<const char *>(metadata.noise_positions.data()),
        static_cast<std::streamsize>(metadata.noise_positions.size() *
                                     sizeof(uint16_t)));
    metadata.noise_positions.clear();
  }
  if (!metadata.orientation_entries.empty()) {
    orient_out.write(
        metadata.orientation_entries.data(),
        static_cast<std::streamsize>(metadata.orientation_entries.size()));
    metadata.orientation_entries.clear();
  }
  if (!metadata.read_length_entries.empty()) {
    readlen_out.write(
        reinterpret_cast<const char *>(metadata.read_length_entries.data()),
        static_cast<std::streamsize>(metadata.read_length_entries.size() *
                                     sizeof(uint16_t)));
    metadata.read_length_entries.clear();
  }
  if (!metadata.read_order_entries.empty()) {
    readorder_out.write(
        reinterpret_cast<const char *>(metadata.read_order_entries.data()),
        static_cast<std::streamsize>(metadata.read_order_entries.size() *
                                     sizeof(uint32_t)));
    metadata.read_order_entries.clear();
  }
  return static_cast<bool>(pos_out) && static_cast<bool>(noise_out) &&
         static_cast<bool>(noisepos_out) && static_cast<bool>(orient_out) &&
         static_cast<bool>(readlen_out) && static_cast<bool>(readorder_out);
}

// Number of read_order entries to accumulate per thread before flushing to
// disk.  Limits per-thread peak to ~(threshold × ~15 bytes) ≈ 7 MB.
static constexpr size_t kMetadataFlushThreshold = 500'000;

} // namespace detail

inline void
initialize_encoder_dict_ranges(std::array<bbhashdict, NUM_DICT_ENCODER> &dict,
                               const int max_readlen) {
  if (max_readlen <= 0) {
    throw std::runtime_error(
        "initialize_encoder_dict_ranges: max_readlen must be positive");
  }
  if (max_readlen > 50) {
    dict[0].start = 0;
    dict[0].end = 20;
    dict[1].start = 21;
    dict[1].end = 41;
    return;
  }

  // Scale Illumina-style windows down for short reads. Clamp so dict[1] never
  // inverts (e.g. max_readlen == 1 → both windows collapse to [0,0]).
  dict[0].start = 0;
  dict[0].end = 20 * max_readlen / 50;
  dict[1].end = 41 * max_readlen / 50;
  dict[1].start = std::min(dict[0].end + 1, dict[1].end);
}

template <size_t bitset_size>
std::string bitsettostring(std::bitset<bitset_size> encoded_bases,
                           const uint16_t readlen,
                           const encoder_global_b<bitset_size> &egb) {
  static const char reverse_base_lookup[8] = {'A', 'N', 'G', 0, 'C', 0, 'T', 0};
  std::string read_string;
  read_string.resize(readlen);
  std::uint64_t packed_bases;
  for (int block_index = 0; block_index < 3 * readlen / 63 + 1; block_index++) {
    packed_bases = (encoded_bases & egb.mask63).to_ullong();
    encoded_bases >>= 63;
    for (int read_index = 21 * block_index;
         read_index < 21 * block_index + 21 && read_index < readlen;
         read_index++) {
      const char base = reverse_base_lookup[packed_bases % 8];
      if (base == '\0') {
        throw std::runtime_error(
            "Corrupt bit-packed DNA pattern while decoding bitset to string");
      }
      read_string[read_index] = base;
      packed_bases /= 8;
    }
  }
  return read_string;
}

template <size_t bitset_size>
void encode(std::bitset<bitset_size> *reads, bbhashdict *dictionaries,
            uint32_t *read_orders, uint16_t *read_lengths,
            uint8_t *remaining_reads, SpringMutex *read_locks,
            SpringMutex *dictionary_locks,
            std::vector<encoded_metadata_buffer> &thread_metadata_outputs,
            const reorder_encoder_artifact &reorder_artifact,
            const encoder_global &eg,
            const encoder_global_b<bitset_size> &egb) {
  static const int thresh_s = THRESH_ENCODER;
  static const int maxsearch = MAX_SEARCH_ENCODER;
  // Shared mutable singleton dict (Spring v1 style): any thread may absorb
  // any remaining singleton. Dict try_lock + unlocked Hamming + read try_lock
  // mean -t > 1 is not bit-identical across runs; -t 1 stays deterministic.
  const bool mutate_singleton_dict = true;

  std::vector<std::bitset<bitset_size>> index_masks(
      static_cast<size_t>(eg.numdict_s));
  generateindexmasks<bitset_size>(index_masks.data(), dictionaries,
                                  eg.numdict_s, 3);

  std::vector<std::vector<std::bitset<bitset_size>>> length_masks;
  length_masks.assign(static_cast<size_t>(eg.max_readlen) + 1,
                      std::vector<std::bitset<bitset_size>>(
                          static_cast<size_t>(eg.max_readlen) + 1));
  std::vector<std::bitset<bitset_size> *> length_masks_ptrs;
  length_masks_ptrs.reserve(static_cast<size_t>(eg.max_readlen) + 1);
  for (int i = 0; i <= eg.max_readlen; ++i) {
    length_masks_ptrs.push_back(length_masks[static_cast<size_t>(i)].data());
  }
  generatemasks<bitset_size>(length_masks_ptrs.data(), eg.max_readlen, 3);

  SPRING_LOG_INFO("Encoding reads");
  SPRING_LOG_DEBUG("block_id=enc-main, Encoder start: numreads=" +
                   std::to_string(eg.numreads) + ", singleton_pool=" +
                   std::to_string(eg.numreads_s + eg.numreads_N) +
                   ", threads=" + std::to_string(eg.num_thr) +
                   ", num_dict=" + std::to_string(eg.numdict_s));
  std::vector<std::string> open_stream_errors(static_cast<size_t>(eg.num_thr));
  // Declared outside the parallel block so the shared data-sharing rule
  // applies cleanly and to avoid a static local inside an outlined function.
  std::atomic<uint32_t> total_reads_encoded{0};
  auto *const index_masks_data = index_masks.data();
  auto *const length_masks_row0 = length_masks_ptrs[0];
  auto *const open_stream_errors_data = open_stream_errors.data();
  auto *const thread_metadata_outputs_data = thread_metadata_outputs.data();
  parallel_for(0, eg.num_thr, eg.num_thr, [&](int64_t thread_id) {
    // Catch inside the parallel body so a shard error becomes a clean
    // message instead of escaping the worker.
    try {
      bool done = false;
      const std::string block_id =
          std::string("enc-thread-") + std::to_string(thread_id);
      encoded_metadata_buffer thread_metadata;
      if (static_cast<size_t>(thread_id) >=
          reorder_artifact.aligned_shards.size()) {
        open_stream_errors_data[static_cast<size_t>(thread_id)] =
            std::string("Thread ") + std::to_string(thread_id) +
            ": Missing reorder shard.";
        done = true;
      }
      const reorder_encoder_shard *input_shard =
          done ? nullptr
               : &reorder_artifact
                      .aligned_shards[static_cast<size_t>(thread_id)];
      const bool shard_on_disk =
          (input_shard != nullptr && !input_shard->flag_file.empty());
      // File streams for the disk-streaming path (one per shard, no
      // contention).
      std::ifstream shard_flag_in, shard_read_in, shard_orientation_in,
          shard_position_in, shard_order_in, shard_read_length_in;
      if (shard_on_disk && !done) {
        shard_flag_in.open(input_shard->flag_file, std::ios::binary);
        shard_read_in.open(input_shard->read_file, std::ios::binary);
        shard_orientation_in.open(input_shard->orientation_file,
                                  std::ios::binary);
        shard_position_in.open(input_shard->position_file, std::ios::binary);
        shard_order_in.open(input_shard->order_file, std::ios::binary);
        shard_read_length_in.open(input_shard->read_length_file,
                                  std::ios::binary);
        if (!shard_flag_in || !shard_read_in || !shard_orientation_in ||
            !shard_position_in || !shard_order_in || !shard_read_length_in) {
          open_stream_errors_data[static_cast<size_t>(thread_id)] =
              std::string("Thread ") + std::to_string(thread_id) +
              ": Failed to open shard files for streaming.";
          done = true;
        } else {
          SPRING_LOG_INFO("Streaming aligned shard " +
                          std::to_string(thread_id) + " from disk.");
        }
      }
      // Byte-buffer cursors used in the in-memory path only.
      size_t read_cursor = 0;
      size_t flag_cursor = 0;
      size_t position_cursor = 0;
      size_t order_cursor = 0;
      size_t orientation_cursor = 0;
      size_t read_length_cursor = 0;
      // Disk-flush file handles (disk-path only; kept open for the thread's
      // lifetime to avoid repeated open/close overhead).
      const bool flush_metadata = !eg.metadata_spill_dir.empty();
      std::ofstream flush_pos_out, flush_noise_out, flush_noisepos_out,
          flush_orient_out, flush_readlen_out, flush_readorder_out;
      if (flush_metadata && !done) {
        const std::string tdir = eg.metadata_spill_dir + "/threads/" +
                                 std::to_string(thread_id) + "/";
        std::error_code mkdir_ec;
        std::filesystem::create_directories(tdir, mkdir_ec);
        if (mkdir_ec) {
          open_stream_errors_data[static_cast<size_t>(thread_id)] =
              std::string("Thread ") + std::to_string(thread_id) +
              ": Failed to create metadata spill dir: " + mkdir_ec.message();
          done = true;
        } else {
          flush_pos_out.open(tdir + "position_entries.bin", std::ios::binary);
          flush_noise_out.open(tdir + "noise_serialized.bin", std::ios::binary);
          flush_noisepos_out.open(tdir + "noise_positions.bin",
                                  std::ios::binary);
          flush_orient_out.open(tdir + "orientation_entries.bin",
                                std::ios::binary);
          flush_readlen_out.open(tdir + "read_length_entries.bin",
                                 std::ios::binary);
          flush_readorder_out.open(tdir + "read_order_entries.bin",
                                   std::ios::binary);
          if (!flush_pos_out || !flush_noise_out || !flush_noisepos_out ||
              !flush_orient_out || !flush_readlen_out || !flush_readorder_out) {
            open_stream_errors_data[static_cast<size_t>(thread_id)] =
                std::string("Thread ") + std::to_string(thread_id) +
                ": Failed to open metadata flush files.";
            done = true;
          }
        }
      }
      int64_t bucket_range[2];
      uint64_t bucket_start_index;
      uint64_t lookup_key;
      uint64_t abs_pos = 0;
      bool matched_read = 0;
      std::string current_read, reference_contig;
      std::bitset<bitset_size> forward_bitset, reverse_bitset,
          masked_window_bits;
      char read_flag = '0', orientation = 'd';
      std::list<contig_reads> current_contig;
      int64_t relative_position = 0;
      uint16_t read_length = 0;
      uint32_t read_order = 0, contig_read_count = 0;
      std::array<std::list<uint32_t>, NUM_DICT_ENCODER> deleted_rids;
      uint64_t thread_contig_flush_count = 0;
      uint64_t thread_forced_break_count = 0;
      uint64_t thread_singleton_absorbed = 0;

      while (!done) {
        if (shard_on_disk) {
          char flag_byte;
          if (!detail::read_file_value(shard_flag_in, flag_byte)) {
            done = true;
          } else {
            read_flag = flag_byte;
          }
        } else {
          if (flag_cursor >= input_shard->flag_bytes.size()) {
            done = true;
          } else {
            read_flag = input_shard->flag_bytes[flag_cursor++];
          }
        }
        if (!done) {
          contig_read_count++;
          if (shard_on_disk) {
            if (!detail::read_file_record(shard_read_in, current_read)) {
              throw std::runtime_error(
                  "Failed to stream read from shard file at read count " +
                  std::to_string(contig_read_count));
            }
            char o;
            if (!detail::read_file_value(shard_orientation_in, o)) {
              throw std::runtime_error("Failed to stream orientation from "
                                       "shard file at read count " +
                                       std::to_string(contig_read_count));
            }
            orientation = o;
            if (!detail::read_file_value(shard_position_in,
                                         relative_position)) {
              throw std::runtime_error(
                  "Failed to stream position from shard file at read count " +
                  std::to_string(contig_read_count));
            }
            if (!detail::read_file_value(shard_order_in, read_order)) {
              throw std::runtime_error(
                  "Failed to stream order from shard file at read count " +
                  std::to_string(contig_read_count));
            }
            if (!detail::read_file_value(shard_read_length_in, read_length)) {
              throw std::runtime_error(
                  "Failed to stream length from shard file at read count " +
                  std::to_string(contig_read_count));
            }
            uint32_t total = ++total_reads_encoded;
            if (total % 100000 == 0 && eg.numreads > 0) {
              if (auto *progress = ProgressBar::GlobalInstance()) {
                progress->update(static_cast<float>(total) /
                                 static_cast<float>(eg.numreads));
              }
            }
          } else {
            if (!detail::read_buffer_record(input_shard->read_bytes,
                                            read_cursor, current_read)) {
              throw std::runtime_error(
                  "Failed to read reordered read shard at read count " +
                  std::to_string(contig_read_count));
            }
            if (orientation_cursor >= input_shard->orientation_bytes.size()) {
              throw std::runtime_error(
                  "Failed to read orientation from in-memory shard at read "
                  "count " +
                  std::to_string(contig_read_count));
            }
            orientation = input_shard->orientation_bytes[orientation_cursor++];
            if (!detail::read_buffer_value(input_shard->position_bytes,
                                           position_cursor,
                                           relative_position)) {
              throw std::runtime_error("Failed to read position from in-memory "
                                       "shard at read count " +
                                       std::to_string(contig_read_count));
            }
            if (!detail::read_buffer_value(input_shard->order_bytes,
                                           order_cursor, read_order)) {
              throw std::runtime_error(
                  "Failed to read order from in-memory shard at read count " +
                  std::to_string(contig_read_count));
            }
            if (detail::read_buffer_value(input_shard->read_length_bytes,
                                          read_length_cursor, read_length)) {
              uint32_t total = ++total_reads_encoded;
              if (total % 100000 == 0 && eg.numreads > 0) {
                if (auto *progress = ProgressBar::GlobalInstance()) {
                  progress->update(static_cast<float>(total) /
                                   static_cast<float>(eg.numreads));
                }
              }
            } else {
              throw std::runtime_error(
                  "Failed to read length from in-memory shard at read count " +
                  std::to_string(contig_read_count));
            }
          }
        }
        // Safety check: force a contig break if the relative position is
        // excessively large, which could lead to massive memory allocation for
        // the consensus.
        bool excessive_growth = (relative_position > MAX_CONTIG_GROWTH);

        if (!done && read_flag != '0' && read_flag != '1') {
          throw std::runtime_error(
              std::string("Corrupt reorder shard: unexpected encoder flag '") +
              read_flag + "' at read count " +
              std::to_string(contig_read_count) + " (expected '0' or '1')");
        }

        if (read_flag == '0' || done || current_contig.size() > 10000000 ||
            excessive_growth) {
          if (!done) {
            thread_contig_flush_count++;
          }
          if (excessive_growth && !done && read_flag != '0') {
            thread_forced_break_count++;
            std::cerr
                << "Warning: Forcing contig break due to excessive growth ("
                << relative_position << " > " << MAX_CONTIG_GROWTH
                << ") at read count " << contig_read_count << "\n";
          }
          if (!current_contig.empty()) {
            current_contig.sort(
                [](const contig_reads &a, const contig_reads &b) {
                  return a.pos < b.pos;
                });
            auto contig_it = current_contig.begin();
            int64_t first_pos = (*contig_it).pos;
            for (; contig_it != current_contig.end(); ++contig_it) {
              (*contig_it).pos -= first_pos;
            }

            reference_contig = buildcontig(
                current_contig, static_cast<uint32_t>(current_contig.size()));
            if (static_cast<int64_t>(reference_contig.size()) >=
                    eg.max_readlen &&
                (eg.numreads_s + eg.numreads_N > 0)) {
              // Scan each contig window for singleton reads that can be folded
              // in.
              forward_bitset.reset();
              reverse_bitset.reset();
              stringtobitset(reference_contig.substr(0, eg.max_readlen),
                             static_cast<uint16_t>(eg.max_readlen),
                             forward_bitset,
                             const_cast<std::bitset<bitset_size> **>(
                                 egb.basemask_ptrs.data()));
              stringtobitset(
                  reverse_complement(reference_contig.substr(0, eg.max_readlen),
                                     eg.max_readlen),
                  static_cast<uint16_t>(eg.max_readlen), reverse_bitset,
                  const_cast<std::bitset<bitset_size> **>(
                      egb.basemask_ptrs.data()));
              for (std::int64_t window_start = 0;
                   window_start <
                   static_cast<int64_t>(reference_contig.size()) -
                       eg.max_readlen + 1;
                   window_start++) {
                for (int orientation_index = 0; orientation_index < 2;
                     orientation_index++) {
                  for (int dictionary_index = 0;
                       dictionary_index < eg.numdict_s; dictionary_index++) {
                    if (!orientation_index) {
                      masked_window_bits =
                          forward_bitset & index_masks_data[dictionary_index];
                    } else {
                      masked_window_bits =
                          reverse_bitset & index_masks_data[dictionary_index];
                    }
                    lookup_key = (masked_window_bits >>
                                  3 * dictionaries[dictionary_index].start)
                                     .to_ullong();
                    bucket_start_index =
                        dictionaries[dictionary_index].lookup(lookup_key);
                    if (bucket_start_index >=
                        dictionaries[dictionary_index].numkeys) {
                      continue;
                    }
                    // Brief dict lock: validate + snapshot range, then drop
                    // before Hamming (same pattern as reorder search_match).
                    if (mutate_singleton_dict) {
                      if (!dictionary_locks[detail::lock_shard(
                                                bucket_start_index)]
                               .try_lock()) {
                        continue;
                      }
                    }
                    dictionaries[dictionary_index].findpos(bucket_range,
                                                           bucket_start_index);
                    if (dictionaries[dictionary_index].is_empty_bin(
                            bucket_start_index)) {
                      if (mutate_singleton_dict) {
                        dictionary_locks[detail::lock_shard(bucket_start_index)]
                            .unlock();
                      }
                      continue;
                    }
                    if (!detail::valid_bucket_range(
                            dictionaries[dictionary_index], bucket_range)) {
                      if (mutate_singleton_dict) {
                        dictionaries[dictionary_index].mark_empty_bin(
                            bucket_start_index);
                        dictionary_locks[detail::lock_shard(bucket_start_index)]
                            .unlock();
                      }
                      continue;
                    }
                    uint64_t candidate_key =
                        ((reads[dictionaries[dictionary_index]
                                    .read_id[bucket_range[0]]] &
                          index_masks_data[dictionary_index]) >>
                         3 * dictionaries[dictionary_index].start)
                            .to_ullong();
                    if (lookup_key != candidate_key) {
                      if (mutate_singleton_dict) {
                        dictionary_locks[detail::lock_shard(bucket_start_index)]
                            .unlock();
                      }
                      continue;
                    }
                    const int64_t bucket_begin = bucket_range[0];
                    const int64_t bucket_end = bucket_range[1];
                    // Snapshot IDs under the dict lock; unlocked read_id[]
                    // loads race bbhashdict::remove (same as reorder).
                    const int64_t scan_limit = static_cast<int64_t>(maxsearch);
                    const int64_t to_copy = std::min(
                        scan_limit,
                        std::max<int64_t>(0, bucket_end - bucket_begin));
                    std::vector<uint32_t> candidates(
                        static_cast<size_t>(to_copy));
                    for (int64_t i = 0; i < to_copy; ++i) {
                      candidates[static_cast<size_t>(i)] =
                          dictionaries[dictionary_index]
                              .read_id[static_cast<size_t>(bucket_end - 1 - i)];
                    }
                    if (mutate_singleton_dict) {
                      dictionary_locks[detail::lock_shard(bucket_start_index)]
                          .unlock();
                    }

                    // Absorb in-threshold remaining singletons without
                    // holding the dict lock; try_lock skips contested reads.
                    int64_t considered = 0;
                    const auto &probe_ref =
                        orientation_index ? reverse_bitset : forward_bitset;
                    for (const uint32_t read_id : candidates) {
                      if (considered >= maxsearch) {
                        break;
                      }
                      if (!detail::is_remaining_read(remaining_reads,
                                                     read_id)) {
                        continue;
                      }
                      ++considered;
                      if (detail::masked_hamming_dna(
                              probe_ref, reads[read_id],
                              length_masks_row0[eg.max_readlen -
                                                read_lengths[read_id]]) >
                          static_cast<size_t>(thresh_s)) {
                        continue;
                      }
                      if (mutate_singleton_dict) {
                        if (!read_locks[detail::lock_shard(read_id)]
                                 .try_lock()) {
                          continue;
                        }
                        if (detail::is_remaining_read(remaining_reads,
                                                      read_id)) {
                          detail::clear_remaining_read(remaining_reads,
                                                       read_id);
                          matched_read = 1;
                        }
                        read_locks[detail::lock_shard(read_id)].unlock();
                      } else if (detail::is_remaining_read(remaining_reads,
                                                           read_id)) {
                        detail::clear_remaining_read(remaining_reads, read_id);
                        matched_read = 1;
                      }
                      if (matched_read == 1) {
                        matched_read = 0;
                        thread_singleton_absorbed++;
                        contig_read_count++;
                        char matched_orientation =
                            orientation_index ? 'r' : 'd';
                        std::int64_t matched_position =
                            orientation_index ? (window_start + eg.max_readlen -
                                                 read_lengths[read_id])
                                              : window_start;
                        std::string read_string =
                            orientation_index
                                ? reverse_complement(
                                      bitsettostring<bitset_size>(
                                          reads[read_id], read_lengths[read_id],
                                          egb),
                                      read_lengths[read_id])
                                : bitsettostring<bitset_size>(
                                      reads[read_id], read_lengths[read_id],
                                      egb);
                        current_contig.push_back(
                            {read_string, matched_position, matched_orientation,
                             read_orders[read_id], read_lengths[read_id]});
                        if (mutate_singleton_dict) {
                          for (int delete_dict_index = 0;
                               delete_dict_index < eg.numdict_s;
                               delete_dict_index++) {
                            if (dictionaries[delete_dict_index].numkeys == 0) {
                              continue;
                            }
                            if (read_lengths[read_id] >
                                dictionaries[delete_dict_index].end) {
                              deleted_rids[delete_dict_index].push_back(
                                  read_id);
                            }
                          }
                        }
                      }
                    }
                    if (mutate_singleton_dict) {
                      for (int delete_dict_index = 0;
                           delete_dict_index < eg.numdict_s;
                           delete_dict_index++) {
                        for (auto deleted_it =
                                 deleted_rids[delete_dict_index].begin();
                             deleted_it !=
                             deleted_rids[delete_dict_index].end();) {
                          masked_window_bits =
                              reads[*deleted_it] &
                              index_masks_data[delete_dict_index];
                          lookup_key =
                              (masked_window_bits >>
                               3 * dictionaries[delete_dict_index].start)
                                  .to_ullong();
                          bucket_start_index =
                              (*dictionaries[delete_dict_index].bphf)(
                                  lookup_key);
                          dictionary_locks[detail::lock_shard(
                                               bucket_start_index)]
                              .lock();
                          dictionaries[delete_dict_index].findpos(
                              bucket_range, bucket_start_index);
                          // Remove matched singletons once they have been
                          // absorbed.
                          dictionaries[delete_dict_index].remove(
                              bucket_range, bucket_start_index, *deleted_it);
                          deleted_it =
                              deleted_rids[delete_dict_index].erase(deleted_it);
                          dictionary_locks[detail::lock_shard(
                                               bucket_start_index)]
                              .unlock();
                        }
                      }
                    }
                  }
                }
                if (window_start !=
                    static_cast<int64_t>(reference_contig.size()) -
                        eg.max_readlen) {
                  forward_bitset >>= 3;
                  forward_bitset = forward_bitset & length_masks_row0[0];
                  const unsigned char next_base =
                      static_cast<unsigned char>(dna_ascii_upper(
                          reference_contig[window_start + eg.max_readlen]));
                  forward_bitset |= egb.basemask[eg.max_readlen - 1][next_base];
                  reverse_bitset <<= 3;
                  reverse_bitset = reverse_bitset & length_masks_row0[0];
                  reverse_bitset |= egb.basemask[0][static_cast<unsigned char>(
                      complement_base(static_cast<char>(next_base)))];
                }
              }
            }
            current_contig.sort(
                [](const contig_reads &a, const contig_reads &b) {
                  return a.pos < b.pos;
                });
            writecontig(reference_contig, current_contig, thread_metadata, eg,
                        abs_pos);
            // Disk-path: flush accumulated metadata to per-thread files once
            // the threshold is reached, keeping per-thread peak RAM < ~7 MB.
            if (flush_metadata && thread_metadata.read_order_entries.size() >=
                                      detail::kMetadataFlushThreshold) {
              if (!detail::flush_thread_metadata_to_disk(
                      thread_metadata, flush_pos_out, flush_noise_out,
                      flush_noisepos_out, flush_orient_out, flush_readlen_out,
                      flush_readorder_out)) {
                open_stream_errors_data[static_cast<size_t>(thread_id)] =
                    std::string("Thread ") + std::to_string(thread_id) +
                    ": Failed writing metadata flush files.";
                done = true;
              }
            }
          }
          if (!done) {
            current_contig = {{current_read, relative_position, orientation,
                               read_order, read_length}};
            contig_read_count = 1;
          }
        } else if (read_flag == '1') // read found during rightward search
        {
          // contig_read_count already advanced when the record was read.
          current_contig.push_back({current_read, relative_position,
                                    orientation, read_order, read_length});
        }
      }
      // Disk-path: final flush of any remaining metadata + close per-thread
      // files.
      if (flush_metadata) {
        if (!detail::flush_thread_metadata_to_disk(
                thread_metadata, flush_pos_out, flush_noise_out,
                flush_noisepos_out, flush_orient_out, flush_readlen_out,
                flush_readorder_out) &&
            open_stream_errors_data[static_cast<size_t>(thread_id)].empty()) {
          open_stream_errors_data[static_cast<size_t>(thread_id)] =
              std::string("Thread ") + std::to_string(thread_id) +
              ": Failed writing final metadata flush files.";
        }
        flush_pos_out.close();
        flush_noise_out.close();
        flush_noisepos_out.close();
        flush_orient_out.close();
        flush_readlen_out.close();
        flush_readorder_out.close();
      }
      thread_metadata_outputs_data[static_cast<size_t>(thread_id)] =
          std::move(thread_metadata);
      SPRING_LOG_DEBUG(
          "block_id=" + block_id + ", Encoder thread " +
          std::to_string(thread_id) + " summary: contig_flushes=" +
          std::to_string(thread_contig_flush_count) +
          ", forced_breaks=" + std::to_string(thread_forced_break_count) +
          ", absorbed_singletons=" + std::to_string(thread_singleton_absorbed));
    } catch (const std::exception &ex) {
      open_stream_errors_data[static_cast<size_t>(thread_id)] =
          std::string("Thread ") + std::to_string(thread_id) + ": " + ex.what();
    } catch (...) {
      open_stream_errors_data[static_cast<size_t>(thread_id)] =
          std::string("Thread ") + std::to_string(thread_id) +
          ": unknown encoder failure.";
    }
  });

  std::string encode_errors;
  for (const std::string &error_msg : open_stream_errors) {
    if (error_msg.empty()) {
      continue;
    }
    if (!encode_errors.empty()) {
      encode_errors.push_back('\n');
    }
    encode_errors += error_msg;
  }
  if (!encode_errors.empty()) {
    throw std::runtime_error(
        "Encoder failed to process one or more shards (archive would be "
        "incomplete):\n" +
        encode_errors);
  }

  // length_masks and index_masks are RAII-managed and freed automatically
}

template <size_t bitset_size>
void setglobalarrays(encoder_global &eg, encoder_global_b<bitset_size> &egb) {
  for (int i = 0; i < 63; i++) {
    egb.mask63[i] = 1;
  }
  for (int i = 0; i < eg.max_readlen; i++) {
    egb.basemask[i][static_cast<uint8_t>('A')][3 * i] = 0;
    egb.basemask[i][static_cast<uint8_t>('A')][3 * i + 1] = 0;
    egb.basemask[i][static_cast<uint8_t>('A')][3 * i + 2] = 0;
    egb.basemask[i][static_cast<uint8_t>('C')][3 * i] = 0;
    egb.basemask[i][static_cast<uint8_t>('C')][3 * i + 1] = 0;
    egb.basemask[i][static_cast<uint8_t>('C')][3 * i + 2] = 1;
    // G encodes as bits 0,1,0 (value 2 in the 3-bit DNA packing).
    egb.basemask[i][static_cast<uint8_t>('G')][3 * i] = 0;
    egb.basemask[i][static_cast<uint8_t>('G')][3 * i + 1] = 1;
    egb.basemask[i][static_cast<uint8_t>('G')][3 * i + 2] = 0;
    egb.basemask[i][static_cast<uint8_t>('T')][3 * i] = 0;
    egb.basemask[i][static_cast<uint8_t>('T')][3 * i + 1] = 1;
    egb.basemask[i][static_cast<uint8_t>('T')][3 * i + 2] = 1;
    egb.basemask[i][static_cast<uint8_t>('N')][3 * i] = 1;
    egb.basemask[i][static_cast<uint8_t>('N')][3 * i + 1] = 0;
    egb.basemask[i][static_cast<uint8_t>('N')][3 * i + 2] = 0;
  }

  // enc_noise uses substitution statistics from Minoche et al.
  eg.enc_noise[static_cast<uint8_t>('A')][static_cast<uint8_t>('C')] = '0';
  eg.enc_noise[static_cast<uint8_t>('A')][static_cast<uint8_t>('G')] = '1';
  eg.enc_noise[static_cast<uint8_t>('A')][static_cast<uint8_t>('T')] = '2';
  eg.enc_noise[static_cast<uint8_t>('A')][static_cast<uint8_t>('N')] = '3';
  eg.enc_noise[static_cast<uint8_t>('C')][static_cast<uint8_t>('A')] = '0';
  eg.enc_noise[static_cast<uint8_t>('C')][static_cast<uint8_t>('G')] = '1';
  eg.enc_noise[static_cast<uint8_t>('C')][static_cast<uint8_t>('T')] = '2';
  eg.enc_noise[static_cast<uint8_t>('C')][static_cast<uint8_t>('N')] = '3';
  eg.enc_noise[static_cast<uint8_t>('G')][static_cast<uint8_t>('T')] = '0';
  eg.enc_noise[static_cast<uint8_t>('G')][static_cast<uint8_t>('A')] = '1';
  eg.enc_noise[static_cast<uint8_t>('G')][static_cast<uint8_t>('C')] = '2';
  eg.enc_noise[static_cast<uint8_t>('G')][static_cast<uint8_t>('N')] = '3';
  eg.enc_noise[static_cast<uint8_t>('T')][static_cast<uint8_t>('G')] = '0';
  eg.enc_noise[static_cast<uint8_t>('T')][static_cast<uint8_t>('C')] = '1';
  eg.enc_noise[static_cast<uint8_t>('T')][static_cast<uint8_t>('A')] = '2';
  eg.enc_noise[static_cast<uint8_t>('T')][static_cast<uint8_t>('N')] = '3';
  eg.enc_noise[static_cast<uint8_t>('N')][static_cast<uint8_t>('A')] = '0';
  eg.enc_noise[static_cast<uint8_t>('N')][static_cast<uint8_t>('G')] = '1';
  eg.enc_noise[static_cast<uint8_t>('N')][static_cast<uint8_t>('C')] = '2';
  eg.enc_noise[static_cast<uint8_t>('N')][static_cast<uint8_t>('T')] = '3';
  return;
}

template <size_t bitset_size>
void readsingletons(std::bitset<bitset_size> *read, uint32_t *order_s,
                    uint16_t *read_lengths_s,
                    const reorder_encoder_artifact &reorder_artifact,
                    const encoder_global &eg,
                    const encoder_global_b<bitset_size> &egb) {
  std::string s;
  s.reserve(static_cast<size_t>(eg.max_readlen));
  auto **const basemask_ptrs =
      const_cast<std::bitset<bitset_size> **>(egb.basemask_ptrs.data());

  static constexpr std::array<char, 16> int_to_dna_n = {
      'A', 'G', 'C', 'T', 'N', 'N', 'N', 'N',
      'N', 'N', 'N', 'N', 'N', 'N', 'N', 'N'};
  uint8_t encoded_read_bytes[256];

  // --- Singleton (clean) reads ---
  if (!reorder_artifact.singleton_read_file.empty()) {
    // Disk-streaming path: read directly from the spilled file.
    SPRING_LOG_INFO("Streaming singleton reads from disk (" +
                    format_uint_with_commas(eg.numreads_s) + " reads)...");
    std::ifstream sin(reorder_artifact.singleton_read_file, std::ios::binary);
    if (!sin) {
      throw std::runtime_error("Failed to open singleton read file: " +
                               reorder_artifact.singleton_read_file);
    }
    for (uint32_t i = 0; i < eg.numreads_s; i++) {
      if (!detail::read_file_record(sin, s)) {
        throw std::runtime_error(
            "Failed reading singleton read from file stream.");
      }
      if (s.size() > static_cast<size_t>(eg.max_readlen)) {
        throw std::runtime_error(
            "Singleton read length " + std::to_string(s.size()) +
            " exceeds max_readlen=" + std::to_string(eg.max_readlen));
      }
      read_lengths_s[i] = static_cast<uint16_t>(s.size());
      stringtobitset<bitset_size>(s, read_lengths_s[i], read[i], basemask_ptrs);
    }
  } else {
    size_t singleton_cursor = 0;
    for (uint32_t i = 0; i < eg.numreads_s; i++) {
      if (!detail::read_buffer_record(reorder_artifact.singleton_read_bytes,
                                      singleton_cursor, s)) {
        throw std::runtime_error(
            "Failed reading singleton read from in-memory reorder artifact.");
      }
      if (s.size() > static_cast<size_t>(eg.max_readlen)) {
        throw std::runtime_error(
            "Singleton read length " + std::to_string(s.size()) +
            " exceeds max_readlen=" + std::to_string(eg.max_readlen));
      }
      read_lengths_s[i] = static_cast<uint16_t>(s.size());
      stringtobitset<bitset_size>(s, read_lengths_s[i], read[i], basemask_ptrs);
    }
  }

  // --- N-reads ---
  if (!reorder_artifact.n_read_file.empty()) {
    std::ifstream nin(reorder_artifact.n_read_file, std::ios::binary);
    if (!nin) {
      throw std::runtime_error("Failed to open n_read file: " +
                               reorder_artifact.n_read_file);
    }
    for (uint32_t i = eg.numreads_s; i < eg.numreads_s + eg.numreads_N; i++) {
      uint16_t readlen = 0;
      if (!detail::read_file_value(nin, readlen)) {
        throw std::runtime_error("Failed reading readlen from DNA+N file.");
      }
      const uint16_t encoded_byte_count =
          static_cast<uint16_t>((readlen + 1U) / 2U);
      if (readlen > static_cast<uint16_t>(eg.max_readlen)) {
        throw std::runtime_error(
            "N-read length " + std::to_string(readlen) +
            " exceeds max_readlen=" + std::to_string(eg.max_readlen));
      }
      if (encoded_byte_count > sizeof(encoded_read_bytes)) {
        throw std::runtime_error(
            "Corrupted DNA+N stream: record length exceeds decoder buffer.");
      }
      if (!nin.read(reinterpret_cast<char *>(encoded_read_bytes),
                    encoded_byte_count)) {
        throw std::runtime_error(
            "Failed reading encoded DNA+N payload from file.");
      }
      s.resize(readlen);
      for (uint16_t base_index = 0; base_index < readlen; ++base_index) {
        const uint8_t packed = encoded_read_bytes[base_index / 2];
        const uint8_t code =
            (base_index % 2 == 0) ? (packed & 0x0F) : (packed >> 4);
        s[base_index] = int_to_dna_n[code & 0x0F];
      }
      read_lengths_s[i] = readlen;
      stringtobitset<bitset_size>(s, readlen, read[i], basemask_ptrs);
    }
  } else {
    size_t n_read_cursor = 0;
    for (uint32_t i = eg.numreads_s; i < eg.numreads_s + eg.numreads_N; i++) {
      uint16_t readlen = 0;
      if (!detail::read_buffer_value(reorder_artifact.n_read_bytes,
                                     n_read_cursor, readlen)) {
        throw std::runtime_error("Failed reading readlen from DNA+N stream.");
      }
      if (readlen > static_cast<uint16_t>(eg.max_readlen)) {
        throw std::runtime_error(
            "N-read length " + std::to_string(readlen) +
            " exceeds max_readlen=" + std::to_string(eg.max_readlen));
      }
      const uint16_t encoded_byte_count =
          static_cast<uint16_t>((readlen + 1U) / 2U);
      if (encoded_byte_count > sizeof(encoded_read_bytes)) {
        throw std::runtime_error(
            "Corrupted DNA+N stream: record length exceeds decoder buffer.");
      }
      if (n_read_cursor + encoded_byte_count >
          reorder_artifact.n_read_bytes.size()) {
        throw std::runtime_error(
            "Failed reading encoded DNA+N payload from stream.");
      }
      std::memcpy(encoded_read_bytes,
                  reorder_artifact.n_read_bytes.data() + n_read_cursor,
                  encoded_byte_count);
      n_read_cursor += encoded_byte_count;
      s.resize(readlen);
      for (uint16_t base_index = 0; base_index < readlen; ++base_index) {
        const uint8_t packed = encoded_read_bytes[base_index / 2];
        const uint8_t code =
            (base_index % 2 == 0) ? (packed & 0x0F) : (packed >> 4);
        s[base_index] = int_to_dna_n[code & 0x0F];
      }
      read_lengths_s[i] = readlen;
      stringtobitset<bitset_size>(s, readlen, read[i], basemask_ptrs);
    }
  }

  // --- Singleton order ---
  if (!reorder_artifact.singleton_order_file.empty()) {
    std::ifstream soin(reorder_artifact.singleton_order_file, std::ios::binary);
    if (!soin) {
      throw std::runtime_error("Failed to open singleton order file: " +
                               reorder_artifact.singleton_order_file);
    }
    for (uint32_t i = 0; i < eg.numreads_s; i++) {
      if (!detail::read_file_value(soin, order_s[i])) {
        throw std::runtime_error(
            "Failed reading singleton order from file stream.");
      }
    }
  } else {
    size_t singleton_order_cursor = 0;
    for (uint32_t i = 0; i < eg.numreads_s; i++) {
      if (!detail::read_buffer_value(reorder_artifact.singleton_order_bytes,
                                     singleton_order_cursor, order_s[i])) {
        throw std::runtime_error(
            "Failed reading singleton order from in-memory reorder artifact.");
      }
    }
  }

  // --- N-read order ---
  if (!reorder_artifact.n_read_order_file.empty()) {
    std::ifstream noin(reorder_artifact.n_read_order_file, std::ios::binary);
    if (!noin) {
      throw std::runtime_error("Failed to open n_read order file: " +
                               reorder_artifact.n_read_order_file);
    }
    for (uint32_t i = eg.numreads_s; i < eg.numreads_s + eg.numreads_N; i++) {
      if (!detail::read_file_value(noin, order_s[i])) {
        throw std::runtime_error(
            "Failed reading N-read order from file stream.");
      }
    }
  } else {
    size_t n_order_cursor = 0;
    for (uint32_t i = eg.numreads_s; i < eg.numreads_s + eg.numreads_N; i++) {
      if (!detail::read_buffer_value(reorder_artifact.n_read_order_bytes,
                                     n_order_cursor, order_s[i])) {
        throw std::runtime_error(
            "Failed reading N-read order from in-memory reorder artifact.");
      }
    }
  }
}

template <size_t bitset_size>
reordered_stream_artifact
encoder_main(const reorder_encoder_artifact &reorder_artifact,
             compression_params &cp) {
  if (cp.encoding.num_thr >
      static_cast<int>(compression_params::ReadMetadata::kFileLenThrSize)) {
    throw std::runtime_error(
        std::string("Exceeded maximum supported thread count (") +
        std::to_string(compression_params::ReadMetadata::kFileLenThrSize) +
        "). Increase array size in util.h.");
  }
  encoder_global_b<bitset_size> egb(cp.read_info.max_readlen);
  encoder_global eg;

  eg.max_readlen = cp.read_info.max_readlen;
  eg.num_thr = cp.encoding.num_thr;
  eg.metadata_spill_dir = cp.encoding.encoder_metadata_spill_dir;

  getDataParams(eg, cp, reorder_artifact); // populate numreads
  setglobalarrays<bitset_size>(eg, egb);
  const uint32_t singleton_pool_size = eg.numreads_s + eg.numreads_N;
  eg.numdict_s = (singleton_pool_size < DICT_SINGLE_STAGE_READ_THRESHOLD)
                     ? 1
                     : NUM_DICT_ENCODER;
  SPRING_LOG_DEBUG("Encoder dictionary configuration: active_dicts=" +
                   std::to_string(eg.numdict_s) +
                   ", singleton_pool=" + std::to_string(singleton_pool_size));

  std::vector<std::bitset<bitset_size>> read;
  std::vector<uint32_t> order_s;
  std::vector<uint16_t> read_lengths_s;
  std::vector<encoded_metadata_buffer> thread_metadata_outputs(
      static_cast<size_t>(eg.num_thr));
  read.resize(static_cast<size_t>(singleton_pool_size));
  order_s.resize(static_cast<size_t>(singleton_pool_size));
  read_lengths_s.resize(static_cast<size_t>(singleton_pool_size));
  SPRING_LOG_INFO("Reading singletons...");
  readsingletons<bitset_size>(read.data(), order_s.data(),
                              read_lengths_s.data(), reorder_artifact, eg, egb);
  SPRING_LOG_DEBUG(
      "block_id=enc-main, Singleton read pools loaded: clean_singletons=" +
      format_uint_with_commas(eg.numreads_s) +
      ", N_reads=" + format_uint_with_commas(eg.numreads_N));

  SPRING_LOG_INFO("Correcting order...");
  reorder_encoder_artifact corrected_reorder_artifact = reorder_artifact;
  correct_order(order_s.data(), eg, corrected_reorder_artifact);

  std::array<bbhashdict, NUM_DICT_ENCODER> dict;
  initialize_encoder_dict_ranges(dict, eg.max_readlen);
  if (singleton_pool_size > 0) {
    SPRING_LOG_INFO("Building encoder dictionary for " +
                    format_uint_with_commas(singleton_pool_size) +
                    " singletons...");
    static constexpr char kNoDepletion[2] = {'N', 'N'};
    constructdictionary<bitset_size>(
        read.data(), dict.data(), read_lengths_s.data(), eg.numdict_s,
        singleton_pool_size, 3, kNoDepletion, singleton_pool_size,
        cp.encoding.use_external_mphf, cp.encoding.mphf_tmp_dir);
  }
  SPRING_LOG_INFO("Starting main encoding loop...");

  // Shared mutable singleton dict needs locks for every -t (see encode()).
  const uint32_t num_locks = NUM_LOCKS_REORDER;
  std::vector<SpringMutex> read_locks(num_locks);
  std::vector<SpringMutex> dictionary_locks(num_locks);
  auto remaining_reads_storage = std::make_unique<uint8_t[]>(
      static_cast<size_t>(eg.numreads_s) + eg.numreads_N);
  uint8_t *remaining_reads = remaining_reads_storage.get();
  std::fill(remaining_reads, remaining_reads + eg.numreads_s + eg.numreads_N,
            uint8_t{1});

  encode<bitset_size>(read.data(), dict.data(), order_s.data(),
                      read_lengths_s.data(), remaining_reads, read_locks.data(),
                      dictionary_locks.data(), thread_metadata_outputs,
                      corrected_reorder_artifact, eg, egb);

  reordered_stream_artifact artifact;

  // Cleanup state arrays and locks (SpringMutex destructors handle locks)
  // remaining_reads_storage will be freed automatically

  // Final sequence block synchronization.
  // We calculate absolute offsets for global positioning, then pack each
  // thread's sequence data into a separate .bsc block for the decompressor.
  std::vector<uint64_t> file_len_seq_thr(static_cast<size_t>(eg.num_thr));
  std::vector<uint64_t> thread_sequence_bases(static_cast<size_t>(eg.num_thr),
                                              0);
  uint64_t abs_pos = 0;
  for (int tid = 0; tid < eg.num_thr; tid++) {
    file_len_seq_thr[static_cast<size_t>(tid)] =
        thread_metadata_outputs[static_cast<size_t>(tid)].sequence_base_count;
  }

  for (int tid = 0; tid < eg.num_thr; tid++) {
    thread_sequence_bases[static_cast<size_t>(tid)] = abs_pos;
    abs_pos += file_len_seq_thr[static_cast<size_t>(tid)];
  }

  if (!eg.metadata_spill_dir.empty()) {
    // ------------------------------------------------------------------
    // Disk-path: stream-merge per-thread metadata files into final files,
    // applying the per-thread position base offset during the merge.
    // Per-thread temp dirs are removed as each is consumed.
    // ------------------------------------------------------------------
    SPRING_LOG_INFO("Merging encoder metadata to disk...");
    const std::string &spill = eg.metadata_spill_dir;

    // Helper: open a binary output file, creating parent dirs as needed.
    auto open_bin_out = [&](const std::string &rel) -> std::ofstream {
      const auto p = std::filesystem::path(spill) / rel;
      std::error_code ec;
      std::filesystem::create_directories(p.parent_path(), ec);
      std::ofstream f(p, std::ios::binary | std::ios::trunc);
      if (!f) {
        throw std::runtime_error("encoder_main: cannot open output file: " +
                                 p.string());
      }
      return f;
    };
    // Helper: stream-copy one binary file's content into an output stream.
    // Missing per-thread files are valid (zero entries). Open/read failures on
    // an existing path must not look like an empty stream.
    // NOTE: operator<<(streambuf*) sets failbit when the source has zero chars,
    // so we clear the failbit afterward — subsequent writes must still succeed.
    auto concat_file = [](std::ofstream &out, const std::string &path) {
      std::error_code exists_ec;
      if (!std::filesystem::exists(path, exists_ec)) {
        if (exists_ec) {
          throw std::runtime_error(
              "encoder_main: failed stating merge input '" + path +
              "': " + exists_ec.message());
        }
        return; // missing file = zero entries for this thread
      }
      std::ifstream in(path, std::ios::binary);
      if (!in) {
        throw std::runtime_error("encoder_main: failed opening merge input '" +
                                 path + "'");
      }
      out << in.rdbuf();
      if (in.bad() || (in.fail() && !in.eof())) {
        throw std::runtime_error("encoder_main: failed reading merge input '" +
                                 path + "'");
      }
      if (out.fail() && !out.bad()) {
        out.clear(); // empty source: clear harmless failbit, preserve badbit
      }
    };

    auto pos_out = open_bin_out("position_entries.bin");
    auto noise_out = open_bin_out("noise_serialized.bin");
    auto noisepos_out = open_bin_out("noise_positions.bin");
    auto orient_out = open_bin_out("orientation_entries.bin");
    auto readlen_out = open_bin_out("read_length_entries.bin");
    auto readorder_out = open_bin_out("read_order_entries.bin");

    auto require_merge_ok = [](const std::ofstream &out, const char *label) {
      if (!out || out.bad()) {
        throw std::runtime_error(
            std::string("encoder_main: failed merging ") + label +
            " (partial write; refusing to delete per-thread spill copies)");
      }
    };

    for (int tid = 0; tid < eg.num_thr; tid++) {
      const uint64_t thread_base =
          thread_sequence_bases[static_cast<size_t>(tid)];
      const std::string tdir = spill + "/threads/" + std::to_string(tid) + "/";
      // Positions: read thread-local values, add base offset, write.
      {
        const std::string path = tdir + "position_entries.bin";
        std::error_code ec;
        const bool exists = std::filesystem::exists(path, ec);
        if (ec) {
          throw std::runtime_error(
              "encoder_main: failed stating merge input '" + path +
              "': " + ec.message());
        }
        if (exists) {
          std::ifstream in(path, std::ios::binary);
          if (!in) {
            throw std::runtime_error(
                "encoder_main: failed opening merge input '" + path + "'");
          }
          detail::merge_position_entries(in, pos_out, thread_base);
        }
      }
      require_merge_ok(pos_out, "position_entries.bin");
      concat_file(noise_out, tdir + "noise_serialized.bin");
      require_merge_ok(noise_out, "noise_serialized.bin");
      concat_file(noisepos_out, tdir + "noise_positions.bin");
      require_merge_ok(noisepos_out, "noise_positions.bin");
      concat_file(orient_out, tdir + "orientation_entries.bin");
      require_merge_ok(orient_out, "orientation_entries.bin");
      concat_file(readlen_out, tdir + "read_length_entries.bin");
      require_merge_ok(readlen_out, "read_length_entries.bin");
      concat_file(readorder_out, tdir + "read_order_entries.bin");
      require_merge_ok(readorder_out, "read_order_entries.bin");
      // Only delete the per-thread spill after a successful merge of every
      // stream for this thread — otherwise a disk-full failure would destroy
      // the only complete copies.
      std::error_code ec;
      std::filesystem::remove_all(tdir, ec);
    }
    {
      std::error_code ec;
      std::filesystem::remove_all(spill + "/threads", ec);
    }

    // Unaligned reads: stream directly to disk to avoid a large in-memory
    // buffer (~100 GB for datasets with many unmatched singletons).
    auto uout = open_bin_out("unaligned_serialized.bin");
    uint64_t len_unaligned = 0;
    const uint32_t remaining_singleton_reads =
        detail::write_unaligned_range_streaming<bitset_size>(
            readorder_out, readlen_out, uout, read.data(), order_s.data(),
            read_lengths_s.data(), remaining_reads, egb, 0, eg.numreads_s,
            len_unaligned);
    const uint32_t remaining_n_reads =
        detail::write_unaligned_range_streaming<bitset_size>(
            readorder_out, readlen_out, uout, read.data(), order_s.data(),
            read_lengths_s.data(), remaining_reads, egb, eg.numreads_s,
            eg.numreads_s + eg.numreads_N, len_unaligned);
    if (!readorder_out || readorder_out.bad() || !readlen_out ||
        readlen_out.bad() || !uout || uout.bad()) {
      throw std::runtime_error(
          "encoder_main: failed writing residual unaligned metadata/streams");
    }
    pos_out.close();
    noise_out.close();
    noisepos_out.close();
    orient_out.close();
    readlen_out.close();
    readorder_out.close();
    uout.close();
    artifact.unaligned_char_count = len_unaligned;
    SPRING_LOG_DEBUG("block_id=enc-main, Encoder residual unaligned writes: "
                     "singleton_reads=" +
                     std::to_string(remaining_singleton_reads) +
                     ", N_reads=" + std::to_string(remaining_n_reads) +
                     ", unaligned_bases=" + std::to_string(len_unaligned));

    write_archive_member_file(spill, "meta/unaligned_char_count.txt",
                              std::to_string(len_unaligned));

    for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
      if (static_cast<size_t>(tid) >=
          compression_params::ReadMetadata::kFileLenThrSize) {
        throw std::runtime_error(
            std::string("Exceeded maximum supported thread count (") +
            std::to_string(compression_params::ReadMetadata::kFileLenThrSize) +
            "). Increase array size in params.h.");
      }
      cp.read_info.file_len_seq_thr[tid] = file_len_seq_thr[tid];
    }

    uint64_t total_seq_bases_disk = 0;
    for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
      total_seq_bases_disk += file_len_seq_thr[tid];
    }
    SPRING_LOG_DEBUG(
        "block_id=enc-main, Encoder sequence packing summary: threads=" +
        std::to_string(cp.encoding.num_thr) +
        ", total_seq_bases=" + std::to_string(total_seq_bases_disk));

    if (total_seq_bases_disk == 0) {
      SPRING_LOG_DEBUG("block_id=enc-main, Skipping sequence packing: no "
                       "sequence bases to compress.");
      write_archive_member_file(spill, "archive_members/read_seq.bin.bsc",
                                std::string());
    } else {
      write_archive_member_file(spill, "archive_members/read_seq.bin.bsc",
                                pack_compress_seq(eg, thread_metadata_outputs,
                                                  file_len_seq_thr.data()));
    }
    for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
      cp.read_info.file_len_seq_thr[tid] = file_len_seq_thr[tid];
    }

    return artifact; // vectors empty; all data written to spill dir
  }
  // ------------------------------------------------------------------
  // In-memory path: merge all per-thread metadata into the artifact.
  // ------------------------------------------------------------------
  for (int tid = 0; tid < eg.num_thr; tid++) {
    const encoded_metadata_buffer &thread_output =
        thread_metadata_outputs[static_cast<size_t>(tid)];
    const uint64_t thread_base =
        thread_sequence_bases[static_cast<size_t>(tid)];
    for (const uint64_t position : thread_output.position_entries) {
      artifact.position_entries.push_back(position + thread_base);
    }
    artifact.noise_serialized.insert(artifact.noise_serialized.end(),
                                     thread_output.noise_serialized.begin(),
                                     thread_output.noise_serialized.end());
    artifact.noise_positions.insert(artifact.noise_positions.end(),
                                    thread_output.noise_positions.begin(),
                                    thread_output.noise_positions.end());
    artifact.orientation_entries.insert(
        artifact.orientation_entries.end(),
        thread_output.orientation_entries.begin(),
        thread_output.orientation_entries.end());
    artifact.read_length_entries.insert(
        artifact.read_length_entries.end(),
        thread_output.read_length_entries.begin(),
        thread_output.read_length_entries.end());
    artifact.read_order_entries.insert(artifact.read_order_entries.end(),
                                       thread_output.read_order_entries.begin(),
                                       thread_output.read_order_entries.end());
  }

  uint64_t len_unaligned = 0;

  const uint32_t remaining_singleton_reads = detail::write_unaligned_range(
      artifact, read.data(), order_s.data(), read_lengths_s.data(),
      remaining_reads, egb, 0, eg.numreads_s, len_unaligned);
  const uint32_t remaining_n_reads = detail::write_unaligned_range(
      artifact, read.data(), order_s.data(), read_lengths_s.data(),
      remaining_reads, egb, eg.numreads_s, eg.numreads_s + eg.numreads_N,
      len_unaligned);
  artifact.unaligned_char_count = len_unaligned;
  SPRING_LOG_DEBUG("block_id=enc-main, Encoder residual unaligned writes: "
                   "singleton_reads=" +
                   std::to_string(remaining_singleton_reads) +
                   ", N_reads=" + std::to_string(remaining_n_reads) +
                   ", unaligned_bases=" + std::to_string(len_unaligned));
  for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
    if (static_cast<size_t>(tid) >=
        compression_params::ReadMetadata::kFileLenThrSize) {
      throw std::runtime_error(
          std::string("Exceeded maximum supported thread count (") +
          std::to_string(compression_params::ReadMetadata::kFileLenThrSize) +
          "). Increase array size in params.h.");
    }
    cp.read_info.file_len_seq_thr[tid] = file_len_seq_thr[tid];
  }

  uint64_t total_seq_bases = 0;
  for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
    total_seq_bases += file_len_seq_thr[tid];
  }
  SPRING_LOG_DEBUG(
      "block_id=enc-main, Encoder sequence packing summary: threads=" +
      std::to_string(cp.encoding.num_thr) +
      ", total_seq_bases=" + std::to_string(total_seq_bases));

  if (total_seq_bases == 0) {
    SPRING_LOG_DEBUG("block_id=enc-main, Skipping sequence packing: no "
                     "sequence bases to compress.");
    artifact.archive_members["read_seq.bin.bsc"] = std::string();
    return artifact;
  }

  // Generate per-thread .bsc sequence blocks as expected by the
  // decompressor.
  artifact.archive_members["read_seq.bin.bsc"] =
      pack_compress_seq(eg, thread_metadata_outputs, file_len_seq_thr.data());

  // Update metadata with final exact base counts after packing.
  for (int tid = 0; tid < cp.encoding.num_thr; tid++) {
    cp.read_info.file_len_seq_thr[tid] = file_len_seq_thr[tid];
  }

  // read/order_s/read_lengths_s are RAII-managed (std::vector)
  return artifact;
}

} // namespace spring

#endif // SPRING_ENCODER_IMPL_H_
