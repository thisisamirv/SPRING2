#include "rna_split_reference.h"

#include "interrupt.h"
#include "params.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace spring {
namespace {

constexpr std::size_t kSeedLength = 16;
constexpr std::size_t kSeedSlots = 1U << 20U;
constexpr uint32_t kInterruptMask = 0xfffU;
constexpr unsigned kBitsPerByte = 8;
constexpr unsigned kReferencePositionBytes = sizeof(uint64_t);
constexpr std::size_t kSplitSeedOverlap = 8;

auto base_code(char base) -> int {
  switch (base) {
  case 'A':
    return 0;
  case 'C':
    return 1;
  case 'G':
    return 2;
  case 'T':
    return 3;
  default:
    return -1;
  }
}

auto seed_bucket(uint32_t word) -> std::size_t {
  word ^= word >> 16U;
  word *= 0x7feb352dU;
  word ^= word >> 15U;
  word *= 0x846ca68bU;
  word ^= word >> 16U;
  return word & (kSeedSlots - 1);
}

void append_integer(std::vector<char> &out, uint64_t value, unsigned width) {
  for (unsigned i = 0; i < width; ++i) {
    out.push_back(static_cast<char>((value >> (kBitsPerByte * i)) & 0xffU));
  }
}

auto read_integer(std::span<const char> bytes, std::size_t &offset,
                  unsigned width) -> uint64_t {
  if (offset > bytes.size() || width > bytes.size() - offset) {
    throw std::runtime_error("Corrupt RNA split reference: truncated field");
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

} // namespace

RnaSplitReference::RnaSplitReference(std::vector<std::string> chunks)
    : chunks_(std::move(chunks)), seeds_(kSeedSlots) {
  uint64_t start = 0;
  for (const auto &chunk : chunks_) {
    offsets_.push_back(start);
    uint32_t word = 0;
    std::size_t valid = 0;
    for (std::size_t i = 0; i < chunk.size(); ++i) {
      if ((i & kInterruptMask) == 0) {
        throw_if_interrupted();
      }
      const auto base = base_code(chunk[i]);
      if (base < 0) {
        word = 0;
        valid = 0;
        continue;
      }
      word = (word << 2U) | static_cast<uint32_t>(base);
      valid = std::min(valid + 1, kSeedLength);
      if (valid == kSeedLength && (i + 1 - kSeedLength) % 4 == 0) {
        seeds_.at(seed_bucket(word)) = {
            .word = word, .position = start + i + 1 - kSeedLength};
      }
    }
    if (chunk.size() > std::numeric_limits<uint64_t>::max() - start) {
      throw std::runtime_error("RNA split reference exceeds supported size");
    }
    start += chunk.size();
  }
}

auto RnaSplitReference::chunk_at(uint64_t position) const -> std::size_t {
  const auto it = std::ranges::upper_bound(offsets_, position);
  if (it == offsets_.begin()) {
    return chunks_.size();
  }
  const auto index =
      static_cast<std::size_t>(std::distance(offsets_.begin(), it) - 1);
  if (position - offsets_.at(index) >= chunks_.at(index).size()) {
    return chunks_.size();
  }
  return index;
}

auto RnaSplitReference::longest_prefix(std::string_view read) const -> Match {
  Match best;
  uint32_t word = 0;
  std::size_t valid = 0;
  for (std::size_t i = 0; i < read.size(); ++i) {
    const auto base = base_code(read[i]);
    if (base < 0) {
      word = 0;
      valid = 0;
      continue;
    }
    word = (word << 2U) | static_cast<uint32_t>(base);
    valid = std::min(valid + 1, kSeedLength);
    if (valid < kSeedLength) {
      continue;
    }
    const std::size_t shift = i + 1 - kSeedLength;
    const auto &seed = seeds_.at(seed_bucket(word));
    if (seed.position == UINT64_MAX || seed.word != word ||
        seed.position < shift) {
      continue;
    }
    const uint64_t start = seed.position - shift;
    const auto chunk_index = chunk_at(start);
    if (chunk_index == chunks_.size()) {
      continue;
    }
    const auto &chunk = chunks_.at(chunk_index);
    const auto local_start =
        static_cast<std::size_t>(start - offsets_.at(chunk_index));
    const auto limit = std::min(read.size(), chunk.size() - local_start);
    std::size_t length = 0;
    while (length < limit && chunk[local_start + length] == read[length]) {
      ++length;
    }
    if (length > best.length) {
      best = {.position = start, .length = length};
      if (length == read.size()) {
        break;
      }
    }
  }
  return best;
}

auto RnaSplitReference::encode(std::span<const char> unaligned,
                               std::span<const uint16_t> lengths) const
    -> std::vector<char> {
  if (lengths.size() > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("RNA split reference block is too large");
  }
  std::vector<char> bitmap((lengths.size() + kBitsPerByte - 1) / kBitsPerByte,
                           0);
  std::vector<char> references;
  std::vector<char> literals;
  std::size_t cursor = 0;
  for (std::size_t i = 0; i < lengths.size(); ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const auto length = lengths[i];
    if (length > unaligned.size() - cursor) {
      throw std::runtime_error("Invalid RNA split reference input lengths");
    }
    const std::string_view read =
        length == 0 ? std::string_view{}
                    : std::string_view(unaligned.data() + cursor, length);
    cursor += length;
    auto first =
        read.size() >= 2 * kSeedLength ? longest_prefix(read) : Match{};
    if (first.length == read.size() && first.length >= 2 * kSeedLength) {
      first.length /= 2;
    }
    bool matched = false;
    if (first.length >= kSeedLength &&
        first.length + kSeedLength <= read.size()) {
      const auto minimum_split =
          std::max(kSeedLength, first.length > kSplitSeedOverlap
                                    ? first.length - kSplitSeedOverlap
                                    : 0);
      for (std::size_t split = first.length; split >= minimum_split; --split) {
        const auto second = longest_prefix(read.substr(split));
        if (second.length == read.size() - split) {
          bitmap.at(i / kBitsPerByte) |=
              static_cast<char>(1U << (i % kBitsPerByte));
          append_integer(references, first.position, kReferencePositionBytes);
          append_integer(references, second.position, kReferencePositionBytes);
          append_integer(references, split, 2);
          matched = true;
          break;
        }
      }
    }
    if (!matched) {
      literals.insert(literals.end(), read.begin(), read.end());
    }
  }
  if (cursor != unaligned.size() ||
      references.size() > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("Invalid RNA split reference input size");
  }
  std::vector<char> out;
  append_integer(out, lengths.size(), 4);
  append_integer(out, references.size(), 4);
  out.insert(out.end(), bitmap.begin(), bitmap.end());
  out.insert(out.end(), references.begin(), references.end());
  out.insert(out.end(), literals.begin(), literals.end());
  return out;
}

auto rna_unaligned_lengths(std::span<const char> flags,
                           std::span<const char> lengths, bool paired)
    -> std::vector<uint16_t> {
  const auto per_flag = paired ? 2U : 1U;
  if (flags.size() > std::numeric_limits<std::size_t>::max() /
                         (per_flag * sizeof(uint16_t)) ||
      lengths.size() != flags.size() * per_flag * sizeof(uint16_t)) {
    throw std::runtime_error("Invalid RNA split read length stream");
  }
  std::vector<uint16_t> out;
  for (std::size_t i = 0; i < flags.size(); ++i) {
    const char flag = flags[i];
    if (paired ? (flag < '0' || flag > '4') : (flag != '0' && flag != '2')) {
      throw std::runtime_error("Invalid RNA split read flag");
    }
    for (unsigned mate = 0; mate < per_flag; ++mate) {
      uint16_t length = 0;
      std::memcpy(&length,
                  lengths.data() + (i * per_flag + mate) * sizeof(uint16_t),
                  sizeof(length));
      if (length > MAX_READ_LEN) {
        throw std::runtime_error("Invalid RNA split read length");
      }
      const bool unaligned = mate == 0 ? (flag == '2' || flag == '4')
                                       : (flag == '2' || flag == '3');
      if (unaligned) {
        out.push_back(length);
      }
    }
  }
  return out;
}

auto decode_rna_split_reference(std::span<const char> encoded,
                                std::span<const uint16_t> lengths,
                                const RnaReferenceReader &read_reference)
    -> std::vector<char> {
  std::size_t offset = 0;
  const auto count = read_integer(encoded, offset, 4);
  const auto reference_size = read_integer(encoded, offset, 4);
  if (count != lengths.size()) {
    throw std::runtime_error("Corrupt RNA split reference count");
  }
  const auto bitmap_size = (lengths.size() + kBitsPerByte - 1) / kBitsPerByte;
  if (bitmap_size > encoded.size() - offset ||
      reference_size > encoded.size() - offset - bitmap_size) {
    throw std::runtime_error("Corrupt RNA split reference streams");
  }
  const auto bitmap = encoded.subspan(offset, bitmap_size);
  offset += bitmap_size;
  if (count % kBitsPerByte != 0 && !bitmap.empty() &&
      (static_cast<unsigned char>(bitmap.back()) >> (count % kBitsPerByte)) !=
          0) {
    throw std::runtime_error("Corrupt RNA split reference bitmap padding");
  }
  const auto refs =
      encoded.subspan(offset, static_cast<std::size_t>(reference_size));
  const auto literals =
      encoded.subspan(offset + static_cast<std::size_t>(reference_size));
  std::size_t ref_offset = 0;
  std::size_t literal_offset = 0;
  std::vector<char> out;
  for (std::size_t i = 0; i < lengths.size(); ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const auto length = lengths[i];
    if ((static_cast<unsigned char>(bitmap[i / kBitsPerByte]) &
         (1U << (i % kBitsPerByte))) == 0) {
      if (length > literals.size() - literal_offset) {
        throw std::runtime_error("Corrupt RNA split reference literals");
      }
      out.insert(out.end(), literals.begin() + literal_offset,
                 literals.begin() + literal_offset + length);
      literal_offset += length;
      continue;
    }
    const auto first_position =
        read_integer(refs, ref_offset, kReferencePositionBytes);
    const auto second_position =
        read_integer(refs, ref_offset, kReferencePositionBytes);
    const auto split = read_integer(refs, ref_offset, 2);
    if (split < kSeedLength || split + kSeedLength > length) {
      throw std::runtime_error("Corrupt RNA split reference lengths");
    }
    const auto first =
        read_reference(first_position, static_cast<uint32_t>(split));
    const auto second =
        read_reference(second_position, static_cast<uint32_t>(length - split));
    if (first.size() != split || second.size() != length - split) {
      throw std::runtime_error("Corrupt RNA split reference result");
    }
    out.insert(out.end(), first.begin(), first.end());
    out.insert(out.end(), second.begin(), second.end());
  }
  if (ref_offset != refs.size() || literal_offset != literals.size()) {
    throw std::runtime_error("Corrupt RNA split reference trailing data");
  }
  return out;
}

} // namespace spring
