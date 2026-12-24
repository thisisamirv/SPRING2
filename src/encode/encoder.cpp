// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Encodes
// reordered reads against their consensus/reference representation and writes
// the compressed sequence, position, noise, and unaligned side streams.

#include "encoder.h"
#include "bounded_access.h"
#include "common/test_failure_injection.h"
#include "dna_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "params.h"
#include "progress.h"
#include "read_reordering.h"
#include "resource/disk_manager.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <list>
#include <mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace spring {

namespace {
constexpr uint32_t kInterruptionCheckMask = 0xfffU;

// 255 marks bytes that are not ACGT. 3^5 is the first value that is not a
// 5-digit base-3 packing, and is stored as the ternary escape marker (243).
constexpr uint8_t kInvalidDnaDigit = 255;
constexpr auto kTernaryEscapeMarker = static_cast<uint8_t>(3 * 3 * 3 * 3 * 3);
constexpr size_t kBinaryBasesPerByte = 4;
constexpr size_t kTernaryBasesPerByte = 5;
constexpr size_t kPackWindow = kTernaryBasesPerByte;

template <typename Buffer, typename T>
auto append_binary(Buffer &buffer, const T &value) -> void {
  const size_t old_size = buffer.size();
  buffer.resize(old_size + sizeof(T));
  std::memcpy(spring::offset_data(buffer, old_size), &value, sizeof(T));
}

[[nodiscard]] auto acgt_digit(char base, const char *context) -> uint8_t {
  static const std::array<uint8_t, 256> base_to_int =
      []() -> std::array<uint8_t, 256> {
    std::array<uint8_t, 256> table{};
    table.fill(kInvalidDnaDigit);
    table.at(static_cast<uint8_t>('A')) = 0;
    table.at(static_cast<uint8_t>('a')) = 0;
    table.at(static_cast<uint8_t>('C')) = 2;
    table.at(static_cast<uint8_t>('c')) = 2;
    table.at(static_cast<uint8_t>('G')) = 1;
    table.at(static_cast<uint8_t>('g')) = 1;
    table.at(static_cast<uint8_t>('T')) = 3;
    table.at(static_cast<uint8_t>('t')) = 3;
    return table;
  }();
  const uint8_t digit = base_to_int.at(static_cast<unsigned char>(base));
  if (digit == kInvalidDnaDigit) {
    throw std::runtime_error(std::string("Invalid DNA base '") + base +
                             "' in " + context +
                             "; packed contig sequences only support ACGT");
  }
  return digit;
}

[[nodiscard]] auto upper_base(char base) -> unsigned char {
  return static_cast<unsigned char>(dna_ascii_upper(base));
}

[[nodiscard]] auto ternary_digit(char base, bool escape_g) -> uint8_t {
  const unsigned char upper = upper_base(base);
  if (upper == static_cast<unsigned char>('A')) {
    return 0;
  }
  if (escape_g) {
    if (upper == static_cast<unsigned char>('C')) {
      return 1;
    }
    if (upper == static_cast<unsigned char>('T')) {
      return 2;
    }
  } else if (upper == static_cast<unsigned char>('G')) {
    return 1;
  } else if (upper == static_cast<unsigned char>('T')) {
    return 2;
  }
  return kInvalidDnaDigit;
}

[[nodiscard]] auto is_escape_base(char base, bool escape_g) -> bool {
  const unsigned char upper = upper_base(base);
  const unsigned char escape_base = escape_g ? static_cast<unsigned char>('G')
                                             : static_cast<unsigned char>('C');
  return upper == escape_base;
}

auto append_shifted_escape(const std::array<char, kPackWindow> &bases,
                           size_t count, std::vector<char> &packed_bytes,
                           const char *context) -> void {
  packed_bytes.push_back(static_cast<char>(kTernaryEscapeMarker));
  unsigned escape_bits = 0;
  for (unsigned base_index = 0; base_index < count; ++base_index) {
    const auto digit =
        static_cast<unsigned>(acgt_digit(bases.at(base_index), context));
    escape_bits |= digit << (2U * base_index);
  }
  append_binary(packed_bytes, static_cast<uint16_t>(escape_bits));
}

auto pack_binary_quartet(const std::array<char, kPackWindow> &bases,
                         std::vector<char> &packed_bytes) -> void {
  const unsigned packed = (64U * acgt_digit(bases.at(3), "DNA pack")) +
                          (16U * acgt_digit(bases.at(2), "DNA pack")) +
                          (4U * acgt_digit(bases.at(1), "DNA pack")) +
                          acgt_digit(bases.at(0), "DNA pack");
  packed_bytes.push_back(static_cast<char>(static_cast<uint8_t>(packed)));
}

auto pack_binary_tail(const std::array<char, kPackWindow> &bases, size_t count,
                      std::vector<char> &packed_bytes) -> void {
  unsigned packed_bits = 0;
  for (unsigned base_index = 0; base_index < count; ++base_index) {
    const auto digit = static_cast<unsigned>(
        acgt_digit(bases.at(base_index), "DNA pack tail"));
    packed_bits |= digit << (2U * base_index);
  }
  packed_bytes.push_back(static_cast<char>(static_cast<uint8_t>(packed_bits)));
}

auto pack_ternary_quintet(const std::array<char, kPackWindow> &bases,
                          std::vector<char> &packed_bytes, bool escape_g)
    -> void {
  bool needs_escape = false;
  for (size_t base_index = 0; base_index < kTernaryBasesPerByte; ++base_index) {
    if (is_escape_base(bases.at(base_index), escape_g)) {
      needs_escape = true;
      break;
    }
  }
  if (needs_escape) {
    append_shifted_escape(bases, kTernaryBasesPerByte, packed_bytes,
                          "ternary escape pack");
    return;
  }

  unsigned packed = 0;
  unsigned place = 1;
  for (size_t base_index = 0; base_index < kTernaryBasesPerByte; ++base_index) {
    const uint8_t digit = ternary_digit(bases.at(base_index), escape_g);
    if (digit == kInvalidDnaDigit) {
      throw std::runtime_error(
          std::string("Invalid DNA base '") + bases.at(base_index) +
          "' in ternary pack; expected ACGT alphabet bases");
    }
    packed += static_cast<unsigned>(digit) * place;
    place *= 3U;
  }
  packed_bytes.push_back(static_cast<char>(static_cast<uint8_t>(packed)));
}
} // namespace

namespace {
[[nodiscard]] auto write_packed_sequence(const std::string &sequence_bytes,
                                         std::vector<char> &packed_bytes,
                                         bool bisulfite_ternary,
                                         char bisulfite_ternary_escape_base)
    -> uint64_t {
  const bool escape_g =
      bisulfite_ternary &&
      static_cast<unsigned char>(bisulfite_ternary_escape_base) ==
          static_cast<unsigned char>('G');
  packed_bytes.clear();
  packed_bytes.reserve(std::max<size_t>(sequence_bytes.size() / 2, 1));
  std::array<char, kPackWindow> trailing_bases{};
  uint64_t sequence_length = 0;
  size_t trailing_count = 0;
  const size_t bases_per_byte =
      bisulfite_ternary ? kTernaryBasesPerByte : kBinaryBasesPerByte;

  size_t cursor = 0;
  while (cursor < sequence_bytes.size()) {
    if (cursor + sizeof(uint32_t) > sequence_bytes.size()) {
      throw std::runtime_error(
          "Corrupted sequence buffer: truncated read length header.");
    }
    uint32_t record_len = 0;
    std::memcpy(&record_len, spring::offset_data(sequence_bytes, cursor),
                sizeof(uint32_t));
    cursor += sizeof(uint32_t);
    if (cursor + record_len > sequence_bytes.size()) {
      throw std::runtime_error(
          "Corrupted sequence buffer: truncated read payload.");
    }
    const std::span<const char> dna(spring::offset_data(sequence_bytes, cursor),
                                    static_cast<size_t>(record_len));
    cursor += record_len;

    sequence_length += record_len;
    for (uint32_t input_index = 0; input_index < record_len; ++input_index) {
      if ((input_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      trailing_bases.at(trailing_count) = spring::at(dna, input_index);
      ++trailing_count;
      if (trailing_count < bases_per_byte) {
        continue;
      }
      if (!bisulfite_ternary) {
        pack_binary_quartet(trailing_bases, packed_bytes);
      } else {
        pack_ternary_quintet(trailing_bases, packed_bytes, escape_g);
      }
      trailing_count = 0;
    }
  }

  if (trailing_count > 0) {
    if (!bisulfite_ternary) {
      pack_binary_tail(trailing_bases, trailing_count, packed_bytes);
    } else {
      append_shifted_escape(trailing_bases, trailing_count, packed_bytes,
                            "ternary escape pack tail");
    }
  }

  if (cursor != sequence_bytes.size()) {
    throw std::runtime_error(
        "Corrupted sequence buffer: trailing bytes after expected records.");
  }
  return sequence_length;
}
} // namespace

[[nodiscard]] auto pack_compress_seq(
    const encoder_global &encoder_state,
    const std::vector<encoded_metadata_buffer> &thread_metadata_outputs,
    uint64_t *thread_sequence_lengths) -> std::string {
  if (encoder_state.num_thr <= 0) {
    return {};
  }
  const std::span<uint64_t> sequence_lengths(
      thread_sequence_lengths, static_cast<size_t>(encoder_state.num_thr));
  SPRING_LOG_DEBUG("block_id=enc-pack-main, pack_compress_seq start: threads=" +
                   std::to_string(encoder_state.num_thr));
  std::vector<std::vector<char>> packed_chunks(
      static_cast<size_t>(encoder_state.num_thr));
  std::exception_ptr pack_exception;
  std::mutex error_mutex;
  parallel_for(
      0, encoder_state.num_thr, encoder_state.num_thr,
      [&](int64_t tid) -> void {
        try {
          SPRING_LOG_DEBUG("block_id=enc-pack-chunk-" + std::to_string(tid) +
                           ", pack_sequence_chunk start: bytes=" +
                           std::to_string(thread_metadata_outputs
                                              .at(static_cast<size_t>(tid))
                                              .sequence_bytes.size()));
          const uint64_t sequence_length = write_packed_sequence(
              thread_metadata_outputs.at(static_cast<size_t>(tid))
                  .sequence_bytes,
              packed_chunks.at(static_cast<size_t>(tid)),
              encoder_state.bisulfite_ternary,
              encoder_state.bisulfite_ternary_escape_base);
          spring::at(sequence_lengths, static_cast<size_t>(tid)) =
              sequence_length;
          if (sequence_length !=
              thread_metadata_outputs.at(static_cast<size_t>(tid))
                  .sequence_base_count) {
            throw std::runtime_error(
                "Sequence base count mismatch while packing encoder output.");
          }
          SPRING_LOG_DEBUG("block_id=enc-pack-chunk-" + std::to_string(tid) +
                           ", pack_sequence_chunk done: seq_bases=" +
                           std::to_string(sequence_length));
        } catch (...) {
          std::scoped_lock const lock(error_mutex);
          if (!pack_exception) {
            pack_exception = std::current_exception();
          }
        }
      });
  if (pack_exception) {
    std::rethrow_exception(pack_exception);
  }
  SPRING_LOG_DEBUG("block_id=enc-pack-main, per-thread packing complete.");

  size_t packed_size = 0;
  for (int tid = 0; tid < encoder_state.num_thr; tid++) {
    const std::vector<char> &chunk = packed_chunks.at(static_cast<size_t>(tid));
    packed_size += sizeof(uint64_t) + chunk.size();
  }
  std::vector<char> monolithic_packed_bytes;
  monolithic_packed_bytes.reserve(packed_size);
  for (int tid = 0; tid < encoder_state.num_thr; tid++) {
    const std::vector<char> &chunk = packed_chunks.at(static_cast<size_t>(tid));
    const auto chunk_size = static_cast<uint64_t>(chunk.size());
    const size_t old_size = monolithic_packed_bytes.size();
    monolithic_packed_bytes.resize(old_size + sizeof(uint64_t) + chunk.size());
    std::memcpy(spring::offset_data(monolithic_packed_bytes, old_size),
                &chunk_size, sizeof(uint64_t));
    if (!chunk.empty()) {
      std::memcpy(spring::offset_data(monolithic_packed_bytes,
                                      old_size + sizeof(uint64_t)),
                  chunk.data(), chunk.size());
    }
  }
  SPRING_LOG_DEBUG(
      "block_id=enc-pack-main, monolithic packed buffer assembled: "
      "bytes=" +
      std::to_string(monolithic_packed_bytes.size()));

  if (monolithic_packed_bytes.empty()) {
    return {};
  }

  const std::vector<char> compressed_bytes =
      bsc_compress_bytes(monolithic_packed_bytes);
  SPRING_LOG_DEBUG("block_id=enc-pack-main, in-memory BSC_compress complete: "
                   "bytes=" +
                   std::to_string(compressed_bytes.size()));
  return {compressed_bytes.begin(), compressed_bytes.end()};
}

[[nodiscard]] auto buildcontig(std::list<contig_reads> &current_contig,
                               const uint32_t &list_size) -> std::string {
  static constexpr std::array<char, 5> kBaseChars = {'A', 'C', 'G', 'T', 'N'};
  auto const base_index = [](const uint8_t base) -> uint8_t {
    switch (base) {
    case 'A':
    case 'a':
      return 0;
    case 'C':
    case 'c':
      return 1;
    case 'G':
    case 'g':
      return 2;
    case 'T':
    case 't':
      return 3;
    default:
      return 4;
    }
  };
  if (list_size == 1) {
    return current_contig.front().read;
  }
  auto current_contig_it = current_contig.begin();
  int64_t current_position = 0;
  int64_t contig_size = 0;
  int64_t positions_to_append = 0;
  std::vector<std::array<uint32_t, 4>> base_counts;
  for (; current_contig_it != current_contig.end(); ++current_contig_it) {
    if (current_contig_it == current_contig.begin()) {
      positions_to_append = (*current_contig_it).read_length;
    } else {
      current_position = (*current_contig_it).pos;
      if (current_position + (*current_contig_it).read_length > contig_size) {
        positions_to_append =
            current_position + (*current_contig_it).read_length - contig_size;
      } else {
        positions_to_append = 0;
      }
    }
    if (contig_size + positions_to_append > MAX_CONTIG_GROWTH) {
      std::stringstream ss;
      ss << "Excessive contig growth detected during encoding: "
         << (contig_size + positions_to_append)
         << " bases (pos=" << current_position
         << ", len=" << (*current_contig_it).read_length
         << ", size=" << contig_size << ") exceeds limit of "
         << MAX_CONTIG_GROWTH
         << ". This indicates either pathological input data or memory "
            "corruption.";
      throw std::runtime_error(ss.str());
    }
    base_counts.insert(base_counts.end(),
                       static_cast<size_t>(positions_to_append), {0, 0, 0, 0});
    contig_size = contig_size + positions_to_append;
    for (size_t i = 0;
         i < static_cast<size_t>((*current_contig_it).read_length); ++i) {
      const size_t idx = static_cast<size_t>(current_position) + i;
      const uint8_t base_idx =
          base_index(static_cast<uint8_t>((*current_contig_it).read.at(i)));
      if (base_idx < 4) {
        base_counts.at(idx).at(base_idx) += 1;
      }
    }
  }
  std::string ref(base_counts.size(), 'A');
  for (size_t i = 0; i < base_counts.size(); i++) {
    uint32_t best_base_count = 0;
    uint32_t best_base_index = 0;
    for (uint32_t candidate_base_index = 0; candidate_base_index < 4;
         candidate_base_index++) {
      if (base_counts.at(i).at(candidate_base_index) > best_base_count) {
        best_base_count = base_counts.at(i).at(candidate_base_index);
        best_base_index = candidate_base_index;
      }
    }
    ref.at(i) = kBaseChars.at(best_base_index);
  }
  return ref;
}

auto writecontig(const std::string &ref,
                 std::list<contig_reads> &current_contig,
                 encoded_metadata_buffer &metadata_output,
                 const encoder_global &eg, uint64_t &abs_pos) -> void {
  auto const ref_len = static_cast<uint32_t>(ref.size());
  append_binary(metadata_output.sequence_bytes, ref_len);
  metadata_output.sequence_bytes.append(ref);
  metadata_output.sequence_base_count += ref.size();
  uint16_t pos_var = 0;
  size_t previous_noise_offset = 0;
  auto current_contig_it = current_contig.begin();
  int64_t current_position = 0;
  uint64_t absolute_current_position = 0;
  for (; current_contig_it != current_contig.end(); ++current_contig_it) {
    current_position = (*current_contig_it).pos;
    if (current_position < 0 || static_cast<uint64_t>(current_position) +
                                        (*current_contig_it).read_length >
                                    ref.size()) {
      throw std::runtime_error(
          "writecontig: read at pos=" + std::to_string(current_position) +
          " + len=" + std::to_string((*current_contig_it).read_length) +
          " exceeds ref.size()=" + std::to_string(ref.size()) +
          ", abs_pos=" + std::to_string(abs_pos));
    }
    previous_noise_offset = 0;
    for (size_t read_offset = 0;
         read_offset < static_cast<size_t>((*current_contig_it).read_length);
         ++read_offset) {
      const size_t pos = static_cast<size_t>(current_position) + read_offset;
      const char ref_base = dna_ascii_upper(ref.at(pos));
      const char read_base =
          dna_ascii_upper((*current_contig_it).read.at(read_offset));
      if (read_base != ref_base) {
        const char noise_code =
            eg.enc_noise.at(static_cast<unsigned char>(ref_base))
                .at(static_cast<unsigned char>(read_base));
        if (noise_code == '\0') {
          throw std::runtime_error(
              std::string("writecontig: unsupported noise substitution '") +
              ref_base + "' -> '" + read_base + "' at read offset " +
              std::to_string(read_offset));
        }
        metadata_output.noise_serialized.push_back(noise_code);
        pos_var = static_cast<uint16_t>(read_offset - previous_noise_offset);
        metadata_output.noise_positions.push_back(pos_var);
        previous_noise_offset = read_offset;
      }
    }
    metadata_output.noise_serialized.push_back('\n');
    absolute_current_position = abs_pos + current_position;
    metadata_output.position_entries.push_back(absolute_current_position);
    metadata_output.read_order_entries.push_back((*current_contig_it).order);
    metadata_output.read_length_entries.push_back(
        (*current_contig_it).read_length);
    metadata_output.orientation_entries.push_back((*current_contig_it).RC);
  }
  abs_pos += ref.size();
}

auto getDataParams(encoder_global &eg, const compression_params &cp,
                   const reorder_encoder_artifact &reorder_artifact) -> void {
  const uint32_t clean_read_count =
      spring::at(cp.read_info.num_reads_clean, 0) +
      spring::at(cp.read_info.num_reads_clean, 1);
  const uint32_t total_read_count = cp.read_info.num_reads;
  const uint32_t singleton_count = reorder_artifact.singleton_count;

  if (singleton_count > clean_read_count) {
    throw std::runtime_error(
        "Encoder metadata inconsistency: singleton_count (" +
        std::to_string(singleton_count) + ") exceeds clean_read_count (" +
        std::to_string(clean_read_count) + ")");
  }
  if (clean_read_count > total_read_count) {
    throw std::runtime_error(
        "Encoder metadata inconsistency: clean_read_count (" +
        std::to_string(clean_read_count) + ") exceeds total_read_count (" +
        std::to_string(total_read_count) + ")");
  }

  eg.numreads_s = singleton_count;
  eg.numreads = clean_read_count - singleton_count;
  eg.numreads_N = total_read_count - clean_read_count;
  eg.bisulfite_ternary = cp.encoding.bisulfite_ternary;
  eg.bisulfite_ternary_escape_base = cp.encoding.bisulfite_ternary_escape_base;
}

namespace {
auto adjust_memory_shard_orders(std::string &order_bytes,
                                const std::vector<uint32_t> &cumulative_n_reads)
    -> void {
  for (size_t offset = 0; offset < order_bytes.size();
       offset += sizeof(uint32_t)) {
    uint32_t read_position = 0;
    std::memcpy(&read_position, spring::offset_data(order_bytes, offset),
                sizeof(uint32_t));
    if (read_position >= cumulative_n_reads.size()) {
      throw std::runtime_error(
          "correct_order: shard order id " + std::to_string(read_position) +
          " is out of range for cumulative_N_reads.size()=" +
          std::to_string(cumulative_n_reads.size()));
    }
    read_position += cumulative_n_reads.at(read_position);
    std::memcpy(spring::offset_data(order_bytes, offset), &read_position,
                sizeof(uint32_t));
  }
}

auto adjust_disk_shard_orders(const std::string &order_file,
                              const std::vector<uint32_t> &cumulative_n_reads)
    -> void {
  // Skip the round-trip if there are no N-reads (all offsets are zero).
  const bool any_offset = std::ranges::any_of(
      cumulative_n_reads, [](uint32_t offset) -> bool { return offset != 0; });
  if (!any_offset) {
    return;
  }

  std::vector<uint32_t> order_vals;
  {
    std::ifstream in(order_file, std::ios::binary);
    if (!in) {
      throw std::runtime_error("correct_order: cannot open shard order file: " +
                               order_file);
    }
    std::array<char, sizeof(uint32_t)> raw_order{};
    while (in.read(raw_order.data(),
                   static_cast<std::streamsize>(raw_order.size()))) {
      uint32_t val = 0;
      std::memcpy(&val, raw_order.data(), sizeof(val));
      order_vals.push_back(val);
    }
    if (in.bad() || (in.fail() && !in.eof())) {
      throw std::runtime_error(
          "correct_order: failed reading shard order file: " + order_file);
    }
    if (in.gcount() != 0) {
      throw std::runtime_error("correct_order: truncated shard order file: " +
                               order_file);
    }
  }
  for (uint32_t &read_position : order_vals) {
    if (read_position >= cumulative_n_reads.size()) {
      throw std::runtime_error(
          "correct_order: disk shard order id " +
          std::to_string(read_position) +
          " is out of range for cumulative_N_reads.size()=" +
          std::to_string(cumulative_n_reads.size()));
    }
    read_position += cumulative_n_reads.at(read_position);
  }

  namespace fs = std::filesystem;
  std::error_code path_error;
  const fs::path target = fs::canonical(order_file, path_error);
  if (path_error) {
    throw std::runtime_error(
        "correct_order: cannot resolve shard order file '" + order_file +
        "': " + path_error.message());
  }

  static std::atomic<uint64_t> next_stage_id{0};
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path stage_dir;
  constexpr int kMaxStageAttempts = 100;
  for (int attempt = 0; attempt < kMaxStageAttempts; ++attempt) {
    stage_dir =
        target.parent_path() / (".spring2-order-" + std::to_string(tick) + "-" +
                                std::to_string(next_stage_id.fetch_add(1)));
    std::error_code create_error;
    if (fs::create_directory(stage_dir, create_error)) {
      break;
    }
    if (create_error) {
      throw std::runtime_error(
          "correct_order: cannot create shard order staging directory '" +
          stage_dir.string() + "': " + create_error.message());
    }
    stage_dir.clear();
  }
  if (stage_dir.empty()) {
    throw std::runtime_error(
        "correct_order: cannot allocate shard order staging directory for '" +
        order_file + "'");
  }

  const fs::path staged = stage_dir / target.filename();
  const fs::path backup = stage_dir / (target.filename().string() + ".backup");
  std::vector<char> raw_orders(order_vals.size() * sizeof(uint32_t));
  if (!raw_orders.empty()) {
    std::memcpy(raw_orders.data(), order_vals.data(), raw_orders.size());
  }

  try {
    const auto binary_trunc = static_cast<std::ios::openmode>(
        static_cast<unsigned>(std::ios::binary) |
        static_cast<unsigned>(std::ios::trunc));
    std::ofstream out(staged, binary_trunc);
    if (!out) {
      throw std::runtime_error(
          "correct_order: cannot create staged shard order file: " +
          staged.string());
    }
    if (spring::test_hooks::failure_requested("order-file-write")) {
      const auto partial_size = raw_orders.size() / 2;
      if (partial_size > 0) {
        write_disk_bytes(out, staged, {raw_orders.data(), partial_size});
        out.flush();
      }
      throw std::runtime_error(
          "correct_order: injected shard order file write failure: " +
          order_file);
    }
    if (!raw_orders.empty()) {
      write_disk_bytes(out, staged, {raw_orders.data(), raw_orders.size()});
    }
    out.flush();
    if (!out) {
      throw std::runtime_error(
          "correct_order: failed writing staged shard order file: " +
          order_file);
    }
    out.close();
    if (out.fail()) {
      throw std::runtime_error(
          "correct_order: failed closing staged shard order file: " +
          order_file);
    }

    const auto original_permissions =
        fs::status(target, path_error).permissions();
    if (path_error) {
      throw std::runtime_error(
          "correct_order: cannot read shard order file permissions: " +
          path_error.message());
    }
    fs::permissions(staged, original_permissions, path_error);
    if (path_error) {
      throw std::runtime_error(
          "correct_order: cannot preserve shard order file permissions: " +
          path_error.message());
    }

    fs::rename(target, backup, path_error);
    if (path_error) {
      throw std::runtime_error(
          "correct_order: cannot stage original shard order file '" +
          order_file + "': " + path_error.message());
    }
    fs::rename(staged, target, path_error);
    if (path_error) {
      const std::string install_error = path_error.message();
      std::error_code restore_error;
      fs::rename(backup, target, restore_error);
      if (restore_error) {
        throw std::runtime_error(
            "correct_order: cannot install adjusted shard order file '" +
            order_file + "': " + install_error +
            "; original file retained at '" + backup.string() +
            "' because restoration failed: " + restore_error.message());
      }
      throw std::runtime_error(
          "correct_order: cannot install adjusted shard order file '" +
          order_file + "': " + install_error + "; original file was restored");
    }

    std::error_code cleanup_error;
    fs::remove(backup, cleanup_error);
    if (cleanup_error) {
      std::cerr << "Warning: failed to remove shard order backup '"
                << backup.string() << "': " << cleanup_error.message() << '\n';
    }
    cleanup_error.clear();
    fs::remove(stage_dir, cleanup_error);
    if (cleanup_error) {
      std::cerr << "Warning: failed to remove shard order staging directory '"
                << stage_dir.string() << "': " << cleanup_error.message()
                << '\n';
    }
  } catch (...) {
    std::error_code cleanup_error;
    fs::remove(staged, cleanup_error);
    if (cleanup_error) {
      std::cerr << "Warning: failed to remove staged shard order file '"
                << staged.string() << "': " << cleanup_error.message() << '\n';
    }
    cleanup_error.clear();
    fs::remove(stage_dir, cleanup_error);
    if (cleanup_error) {
      std::cerr << "Warning: failed to remove shard order staging directory '"
                << stage_dir.string() << "': " << cleanup_error.message()
                << '\n';
    }
    throw;
  }
}
} // namespace

auto correct_order(uint32_t *order_s, const encoder_global &eg,
                   reorder_encoder_artifact &reorder_artifact) -> void {
  const uint32_t total_read_count = eg.numreads + eg.numreads_s + eg.numreads_N;
  const size_t order_count = static_cast<size_t>(eg.numreads_s) + eg.numreads_N;
  const std::span<uint32_t> orders(order_s, order_count);
  std::vector<uint8_t> is_n_read(total_read_count, 0);
  for (uint32_t i = 0; i < eg.numreads_N; i++) {
    const uint32_t order_id =
        spring::at(orders, static_cast<size_t>(eg.numreads_s) + i);
    if (order_id >= total_read_count) {
      throw std::runtime_error("correct_order: N-read order id " +
                               std::to_string(order_id) +
                               " is out of range for total_read_count=" +
                               std::to_string(total_read_count));
    }
    is_n_read.at(order_id) = 1;
  }

  std::vector<uint32_t> cumulative_N_reads(eg.numreads + eg.numreads_s, 0);
  uint32_t clean_read_index = 0;
  uint32_t n_reads_seen = 0;
  for (uint32_t i = 0; i < total_read_count; i++) {
    if (is_n_read.at(i) != 0U) {
      n_reads_seen++;
    } else {
      cumulative_N_reads.at(clean_read_index++) = n_reads_seen;
    }
  }

  // Insert the removed N-read slots back into singleton and clean-read
  // orderings.
  for (uint32_t i = 0; i < eg.numreads_s; i++) {
    const uint32_t order_id = spring::at(orders, i);
    if (order_id >= cumulative_N_reads.size()) {
      throw std::runtime_error(
          "correct_order: singleton order id " + std::to_string(order_id) +
          " is out of range for cumulative_N_reads.size()=" +
          std::to_string(cumulative_N_reads.size()));
    }
    spring::at(orders, i) += cumulative_N_reads.at(order_id);
  }

  for (reorder_encoder_shard &shard : reorder_artifact.aligned_shards) {
    if (!shard.order_bytes.empty()) {
      adjust_memory_shard_orders(shard.order_bytes, cumulative_N_reads);
    } else if (!shard.order_file.empty()) {
      adjust_disk_shard_orders(shard.order_file, cumulative_N_reads);
    }
  }
}

} // namespace spring
