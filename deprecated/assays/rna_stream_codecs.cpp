#include "rna_stream_codecs.h"

#include "interrupt.h"
#include "params.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace spring {
namespace {

constexpr uint32_t kInterruptMask = 0xfffU;
constexpr uint64_t kPositionBinBits = 12;
constexpr std::size_t kMaxPositionBins = 255;
constexpr unsigned kBitsPerByte = 8;
constexpr unsigned kPositionBytes = sizeof(uint64_t);

void append_integer(std::vector<char> &out, uint64_t value, unsigned width) {
  for (unsigned i = 0; i < width; ++i) {
    out.push_back(static_cast<char>((value >> (kBitsPerByte * i)) & 0xffU));
  }
}

auto read_integer(std::span<const char> bytes, std::size_t &offset,
                  unsigned width) -> uint64_t {
  if (offset > bytes.size() || width > bytes.size() - offset) {
    throw std::runtime_error("Corrupt RNA stream: truncated field");
  }
  uint64_t value = 0;
  for (unsigned i = 0; i < width; ++i) {
    value |=
        static_cast<uint64_t>(static_cast<unsigned char>(bytes[offset + i]))
        << (kBitsPerByte * i);
  }
  offset += width;
  return value;
}

template <typename T>
auto native_value(std::span<const char> bytes, std::size_t offset) -> T {
  T value{};
  std::memcpy(&value, bytes.data() + offset, sizeof(value));
  return value;
}

template <typename T> void append_native(std::vector<char> &out, T value) {
  const auto old_size = out.size();
  out.resize(old_size + sizeof(value));
  std::memcpy(out.data() + old_size, &value, sizeof(value));
}

} // namespace

auto encode_rna_lengths(std::span<const char> lengths, bool paired)
    -> std::vector<char> {
  if (lengths.size() % sizeof(uint16_t) != 0 ||
      lengths.size() / sizeof(uint16_t) >
          std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("Invalid RNA read length stream");
  }
  const auto count = static_cast<uint32_t>(lengths.size() / sizeof(uint16_t));
  if (paired && count % 2 != 0) {
    throw std::runtime_error("Invalid paired RNA read length stream");
  }
  std::array<std::array<uint32_t, MAX_READ_LEN + 1>, 2> counts{};
  for (uint32_t i = 0; i < count; ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const auto value = native_value<uint16_t>(lengths, i * sizeof(uint16_t));
    if (value > MAX_READ_LEN) {
      throw std::runtime_error("Invalid RNA read length");
    }
    ++counts.at(paired ? i % 2 : 0).at(value);
  }
  std::array<uint16_t, 2> defaults{};
  for (std::size_t lane = 0; lane < (paired ? 2U : 1U); ++lane) {
    defaults.at(lane) = static_cast<uint16_t>(std::distance(
        counts.at(lane).begin(),
        std::max_element(counts.at(lane).begin(), counts.at(lane).end())));
  }
  std::vector<char> out;
  append_integer(out, count, 4);
  append_integer(out, defaults.at(0), 2);
  if (paired) {
    append_integer(out, defaults.at(1), 2);
  }
  const auto bitmap_offset = out.size();
  out.resize(bitmap_offset +
                 (static_cast<std::size_t>(count) + kBitsPerByte - 1) /
                     kBitsPerByte,
             0);
  for (uint32_t i = 0; i < count; ++i) {
    const auto value = native_value<uint16_t>(lengths, i * sizeof(uint16_t));
    if (value != defaults.at(paired ? i % 2 : 0)) {
      out.at(bitmap_offset + i / kBitsPerByte) |=
          static_cast<char>(1U << (i % kBitsPerByte));
      append_integer(out, value, 2);
    }
  }
  return out;
}

auto decode_rna_lengths(std::span<const char> encoded, uint32_t expected_count,
                        bool paired) -> std::vector<char> {
  std::size_t offset = 0;
  const auto count = read_integer(encoded, offset, 4);
  if (count != expected_count || (paired && count % 2 != 0)) {
    throw std::runtime_error("Corrupt RNA read length count");
  }
  std::array<uint16_t, 2> defaults{};
  defaults.at(0) = static_cast<uint16_t>(read_integer(encoded, offset, 2));
  if (paired) {
    defaults.at(1) = static_cast<uint16_t>(read_integer(encoded, offset, 2));
  }
  if (defaults.at(0) > MAX_READ_LEN ||
      (paired && defaults.at(1) > MAX_READ_LEN)) {
    throw std::runtime_error("Corrupt RNA default read length");
  }
  const auto bitmap_size =
      (static_cast<std::size_t>(count) + kBitsPerByte - 1) / kBitsPerByte;
  if (bitmap_size > encoded.size() - offset) {
    throw std::runtime_error("Corrupt RNA read length bitmap");
  }
  const auto bitmap = encoded.subspan(offset, bitmap_size);
  offset += bitmap_size;
  if (count % kBitsPerByte != 0 && !bitmap.empty() &&
      (static_cast<unsigned char>(bitmap.back()) >> (count % kBitsPerByte)) !=
          0) {
    throw std::runtime_error("Corrupt RNA read length bitmap padding");
  }
  std::vector<char> out;
  out.reserve(static_cast<std::size_t>(count) * sizeof(uint16_t));
  for (uint32_t i = 0; i < count; ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    uint16_t value = defaults.at(paired ? i % 2 : 0);
    if ((static_cast<unsigned char>(bitmap[i / kBitsPerByte]) &
         (1U << (i % kBitsPerByte))) != 0) {
      value = static_cast<uint16_t>(read_integer(encoded, offset, 2));
      if (value > MAX_READ_LEN || value == defaults.at(paired ? i % 2 : 0)) {
        throw std::runtime_error("Corrupt RNA exceptional read length");
      }
    }
    append_native(out, value);
  }
  if (offset != encoded.size()) {
    throw std::runtime_error("Corrupt RNA read length stream: trailing bytes");
  }
  return out;
}

auto encode_rna_positions(std::span<const char> positions)
    -> std::vector<char> {
  if (positions.size() % sizeof(uint64_t) != 0 ||
      positions.size() / sizeof(uint64_t) >
          std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("Invalid RNA position stream");
  }
  const auto count = static_cast<uint32_t>(positions.size() / sizeof(uint64_t));
  std::unordered_map<uint64_t, uint32_t> frequencies;
  for (uint32_t i = 0; i < count; ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    ++frequencies[native_value<uint64_t>(positions, i * sizeof(uint64_t)) >>
                  kPositionBinBits];
  }
  std::vector<std::pair<uint64_t, uint32_t>> bins(frequencies.begin(),
                                                  frequencies.end());
  std::ranges::sort(bins, [](const auto &a, const auto &b) {
    return a.second != b.second ? a.second > b.second : a.first < b.first;
  });
  if (bins.size() > kMaxPositionBins) {
    bins.resize(kMaxPositionBins);
  }
  std::unordered_map<uint64_t, uint8_t> ranks;
  std::vector<char> out;
  append_integer(out, count, 4);
  append_integer(out, bins.size(), 1);
  for (std::size_t i = 0; i < bins.size(); ++i) {
    ranks.emplace(bins.at(i).first, static_cast<uint8_t>(i));
    append_integer(out, bins.at(i).first, kPositionBytes);
  }
  const auto codes_offset = out.size();
  out.resize(codes_offset + count);
  for (uint32_t i = 0; i < count; ++i) {
    const auto position =
        native_value<uint64_t>(positions, i * sizeof(uint64_t));
    const auto match = ranks.find(position >> kPositionBinBits);
    if (match == ranks.end()) {
      out.at(codes_offset + i) = static_cast<char>(0xff);
      append_integer(out, position, kPositionBytes);
    } else {
      out.at(codes_offset + i) = static_cast<char>(match->second);
      append_integer(out, position & ((1U << kPositionBinBits) - 1U), 2);
    }
  }
  return out;
}

auto decode_rna_positions(std::span<const char> encoded, uint64_t max_count)
    -> std::vector<char> {
  std::size_t offset = 0;
  const auto count = read_integer(encoded, offset, 4);
  const auto bin_count = read_integer(encoded, offset, 1);
  if (count > max_count ||
      count > std::numeric_limits<std::size_t>::max() / sizeof(uint64_t)) {
    throw std::runtime_error("Corrupt RNA position count");
  }
  std::vector<uint64_t> bins;
  bins.reserve(static_cast<std::size_t>(bin_count));
  for (uint64_t i = 0; i < bin_count; ++i) {
    const auto bin = read_integer(encoded, offset, kPositionBytes);
    if (bin > (std::numeric_limits<uint64_t>::max() >> kPositionBinBits) ||
        std::ranges::find(bins, bin) != bins.end()) {
      throw std::runtime_error("Corrupt RNA position bins");
    }
    bins.push_back(bin);
  }
  if (count > encoded.size() - offset) {
    throw std::runtime_error("Corrupt RNA position codes");
  }
  const auto codes = encoded.subspan(offset, static_cast<std::size_t>(count));
  offset += static_cast<std::size_t>(count);
  std::vector<char> out;
  out.reserve(static_cast<std::size_t>(count) * sizeof(uint64_t));
  for (uint64_t i = 0; i < count; ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const auto code = static_cast<unsigned char>(codes[static_cast<size_t>(i)]);
    uint64_t position = 0;
    if (code == 0xff) {
      position = read_integer(encoded, offset, kPositionBytes);
    } else {
      if (code >= bins.size()) {
        throw std::runtime_error("Corrupt RNA position bin index");
      }
      const auto within_bin = read_integer(encoded, offset, 2);
      if (within_bin >= (1U << kPositionBinBits)) {
        throw std::runtime_error("Corrupt RNA position offset");
      }
      position = (bins.at(code) << kPositionBinBits) | within_bin;
    }
    append_native(out, position);
  }
  if (offset != encoded.size()) {
    throw std::runtime_error("Corrupt RNA position stream: trailing bytes");
  }
  return out;
}

} // namespace spring
