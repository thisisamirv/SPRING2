// Implements preprocessing artifact helpers that encode side streams and
// archive-member payloads apart from generic input normalization.

#include "preprocess_artifacts.h"

#include "bounded_access.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace spring {

namespace {

constexpr std::uint8_t kInvalidBase = 255;
constexpr std::uint32_t kBasesPerCleanByte = 4U;
constexpr std::uint32_t kBasesPerNByte = 2U;
constexpr unsigned kCleanBaseMask = 0x03U;
constexpr unsigned kNBaseMask = 0x0FU;

// 256-wide so high-bit bytes never index OOB; 255 = invalid.
auto dna_acgt_table() -> const std::array<std::uint8_t, 256> & {
  static const std::array<std::uint8_t, 256> table =
      []() -> std::array<std::uint8_t, 256> {
    std::array<std::uint8_t, 256> bases{};
    bases.fill(kInvalidBase);
    bases.at(static_cast<std::uint8_t>('A')) = 0;
    bases.at(static_cast<std::uint8_t>('C')) = 2;
    bases.at(static_cast<std::uint8_t>('G')) = 1;
    bases.at(static_cast<std::uint8_t>('T')) = 3;
    bases.at(static_cast<std::uint8_t>('a')) = 0;
    bases.at(static_cast<std::uint8_t>('c')) = 2;
    bases.at(static_cast<std::uint8_t>('g')) = 1;
    bases.at(static_cast<std::uint8_t>('t')) = 3;
    return bases;
  }();
  return table;
}

auto dna_acgtn_table() -> const std::array<std::uint8_t, 256> & {
  static const std::array<std::uint8_t, 256> table =
      []() -> std::array<std::uint8_t, 256> {
    std::array<std::uint8_t, 256> bases = dna_acgt_table();
    bases.at(static_cast<std::uint8_t>('N')) = 4;
    bases.at(static_cast<std::uint8_t>('n')) = 4;
    return bases;
  }();
  return table;
}

auto encode_dna_base(char base, const std::array<std::uint8_t, 256> &table,
                     const char *context) -> std::uint8_t {
  const std::uint8_t encoded = table.at(static_cast<std::uint8_t>(base));
  if (encoded == kInvalidBase) {
    throw std::runtime_error(std::string("Invalid DNA base '") + base +
                             "' in " + context);
  }
  return encoded;
}

auto append_packed_byte(std::string &buffer, std::size_t index,
                        std::uint8_t packed) -> void {
  buffer.at(index) = static_cast<char>(packed);
}

} // namespace

auto add_archive_member(std::unordered_map<std::string, std::string> &members,
                        const std::string &path, const std::vector<char> &bytes)
    -> void {
  members[path] = std::string(bytes.begin(), bytes.end());
}

auto append_uint16(std::string &buffer, const uint16_t value) -> void {
  std::array<char, sizeof(uint16_t)> bytes{};
  std::memcpy(bytes.data(), &value, sizeof(value));
  buffer.append(bytes.data(), bytes.size());
}

auto append_encoded_dna_bits(std::string &buffer, const std::string &read)
    -> void {
  const auto &dna_to_int = dna_acgt_table();
  if (read.size() > std::numeric_limits<uint16_t>::max()) {
    throw std::runtime_error(
        "Read too long for short-mode clean-read DNA packing.");
  }
  const auto readlen = static_cast<uint16_t>(read.size());
  append_uint16(buffer, readlen);
  const uint32_t encoded_bytes =
      (static_cast<uint32_t>(readlen) + (kBasesPerCleanByte - 1U)) /
      kBasesPerCleanByte;
  const std::size_t old_size = buffer.size();
  buffer.resize(old_size + encoded_bytes);

  for (uint32_t byte_index = 0; byte_index < encoded_bytes; ++byte_index) {
    unsigned packed = 0U;
    for (uint32_t base_index = 0; base_index < kBasesPerCleanByte;
         ++base_index) {
      const uint32_t read_index =
          (byte_index * kBasesPerCleanByte) + base_index;
      if (read_index >= readlen) {
        break;
      }
      const unsigned encoded =
          static_cast<unsigned>(encode_dna_base(read.at(read_index), dna_to_int,
                                                "clean-read pack")) &
          kCleanBaseMask;
      packed |= encoded << (2U * base_index);
    }
    append_packed_byte(buffer, old_size + byte_index,
                       static_cast<std::uint8_t>(packed));
  }
}

auto append_encoded_dna_n_bits(std::string &buffer, const std::string &read)
    -> void {
  const auto &dna_n_to_int = dna_acgtn_table();
  if (read.size() > std::numeric_limits<uint16_t>::max()) {
    throw std::runtime_error(
        "Read too long for short-mode N-read DNA packing.");
  }
  const auto readlen = static_cast<uint16_t>(read.size());
  append_uint16(buffer, readlen);
  const uint32_t encoded_bytes =
      (static_cast<uint32_t>(readlen) + (kBasesPerNByte - 1U)) / kBasesPerNByte;
  const std::size_t old_size = buffer.size();
  buffer.resize(old_size + encoded_bytes);

  for (uint32_t byte_index = 0; byte_index < encoded_bytes; ++byte_index) {
    unsigned packed = 0U;
    for (uint32_t base_index = 0; base_index < kBasesPerNByte; ++base_index) {
      const uint32_t read_index = (byte_index * kBasesPerNByte) + base_index;
      if (read_index >= readlen) {
        break;
      }
      const unsigned encoded =
          static_cast<unsigned>(encode_dna_base(read.at(read_index),
                                                dna_n_to_int, "N-read pack")) &
          kNBaseMask;
      packed |= encoded << (4U * base_index);
    }
    append_packed_byte(buffer, old_size + byte_index,
                       static_cast<std::uint8_t>(packed));
  }
}

auto flush_short_read_thread_buffers(
    const std::vector<short_read_thread_buffers> &thread_buffers,
    std::string &clean_output, std::string &n_read_output,
    std::vector<uint32_t> &n_read_order_output, std::string *tail_output,
    std::string *atac_adapter_output) -> uint32_t {
  uint32_t clean_read_count = 0;
  for (const short_read_thread_buffers &thread_buffer : thread_buffers) {
    if (!thread_buffer.clean_read_bytes.empty()) {
      clean_output.append(thread_buffer.clean_read_bytes);
    }
    if (!thread_buffer.n_read_bytes.empty()) {
      n_read_output.append(thread_buffer.n_read_bytes);
    }
    if (!thread_buffer.n_read_positions.empty()) {
      n_read_order_output.insert(n_read_order_output.end(),
                                 thread_buffer.n_read_positions.begin(),
                                 thread_buffer.n_read_positions.end());
    }
    if (tail_output != nullptr && !thread_buffer.tail_info_bytes.empty()) {
      tail_output->append(thread_buffer.tail_info_bytes);
    }
    if (atac_adapter_output != nullptr &&
        !thread_buffer.atac_adapter_bytes.empty()) {
      atac_adapter_output->append(thread_buffer.atac_adapter_bytes);
    }
    clean_read_count += thread_buffer.clean_read_count;
  }

  return clean_read_count;
}

auto build_raw_string_block_bytes(std::string *strings,
                                  const uint32_t string_count,
                                  const uint32_t *string_lengths)
    -> std::vector<char> {
  const std::span<std::string> string_span{strings, string_count};
  const std::span<const uint32_t> length_span{string_lengths, string_count};
  std::size_t total_size = 0;
  for (uint32_t index = 0; index < string_count; index++) {
    if (spring::at(length_span, index) >
        spring::at(string_span, index).size()) {
      throw std::runtime_error(
          "Raw string block length exceeds available string bytes.");
    }
    total_size += spring::at(length_span, index);
  }

  std::vector<char> output_bytes;
  output_bytes.reserve(total_size);
  for (uint32_t index = 0; index < string_count; index++) {
    const std::string &value = spring::at(string_span, index);
    const auto prefix =
        std::string_view(value).substr(0, spring::at(length_span, index));
    output_bytes.insert(output_bytes.end(), prefix.begin(), prefix.end());
  }
  return output_bytes;
}

auto build_read_length_block_bytes(const uint32_t *read_lengths,
                                   const uint32_t read_count)
    -> std::vector<char> {
  std::vector<char> output_bytes(static_cast<std::size_t>(read_count) *
                                 sizeof(uint32_t));
  if (read_count > 0) {
    std::memcpy(output_bytes.data(), read_lengths, output_bytes.size());
  }
  return output_bytes;
}

} // namespace spring
