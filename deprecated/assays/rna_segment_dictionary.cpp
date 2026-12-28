#include "rna_segment_dictionary.h"

#include "interrupt.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace spring {
namespace {

constexpr uint32_t kReadSampleMask = 15;
constexpr uint32_t kInterruptMask = 0xfffU;
constexpr uint16_t kReferenceFlag = 0x8000U;
constexpr uint16_t kMaxLiteral = 0x7fffU;
constexpr unsigned kBitsPerByte = 8;
constexpr unsigned kDictionaryWordBytes = sizeof(uint64_t);
constexpr std::size_t kSegmentHeaderBytes = 2 * sizeof(uint32_t);

auto base_code(char base) -> int {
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
    return -1;
  }
}

auto bucket_for(uint64_t word) -> std::size_t {
  word ^= word >> 30U;
  word *= 0xbf58476d1ce4e5b9ULL;
  word ^= word >> 27U;
  word *= 0x94d049bb133111ebULL;
  word ^= word >> 31U;
  return static_cast<std::size_t>(word) & (RNA_SEGMENT_SAMPLE_SLOTS - 1);
}

void append_integer(std::vector<char> &bytes, uint64_t value, unsigned width) {
  for (unsigned i = 0; i < width; ++i) {
    bytes.push_back(static_cast<char>((value >> (kBitsPerByte * i)) & 0xffU));
  }
}

auto read_integer(std::span<const char> bytes, std::size_t &offset,
                  unsigned width) -> uint64_t {
  if (offset > bytes.size() || width > bytes.size() - offset) {
    throw std::runtime_error("Corrupt RNA segment stream: truncated field");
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

void append_literals(std::vector<char> &commands, std::vector<char> &literals,
                     std::span<const char> bytes) {
  while (!bytes.empty()) {
    const auto count = std::min<std::size_t>(bytes.size(), kMaxLiteral);
    append_integer(commands, count, 2);
    literals.insert(literals.end(), bytes.begin(), bytes.begin() + count);
    bytes = bytes.subspan(count);
  }
}

} // namespace

RnaSegmentSampler::RnaSegmentSampler() : slots_(RNA_SEGMENT_SAMPLE_SLOTS) {}

void RnaSegmentSampler::observe(std::string_view read) {
  const uint64_t read_index = reads_seen_++;
  if ((bucket_for(read_index) & kReadSampleMask) != 0) {
    return;
  }
  uint64_t word = 0;
  std::size_t valid = 0;
  // Approximate distinct segments per read so long repeats do not dominate.
  std::array<uint64_t, 16> seen{};
  for (std::size_t i = 0; i < read.size(); ++i) {
    const int base = base_code(read[i]);
    if (base < 0) {
      valid = 0;
      word = 0;
      continue;
    }
    word = (word << 2U) | static_cast<uint64_t>(base);
    valid = std::min(valid + 1, RNA_SEGMENT_LENGTH);
    if (valid < RNA_SEGMENT_LENGTH) {
      continue;
    }
    const auto bucket = bucket_for(word);
    const auto seen_index = (bucket & 1023U) / 64U;
    const uint64_t seen_bit = 1ULL << (bucket & 63U);
    if ((seen.at(seen_index) & seen_bit) != 0) {
      continue;
    }
    seen.at(seen_index) |= seen_bit;
    auto &slot = slots_.at(bucket);
    if (slot.count == 0) {
      slot = {.word = word, .count = 1};
    } else if (slot.word == word) {
      if (slot.count != std::numeric_limits<uint32_t>::max()) {
        ++slot.count;
      }
    } else {
      --slot.count;
    }
  }
}

auto RnaSegmentSampler::finish() -> std::vector<uint64_t> {
  std::ranges::sort(slots_, [](const Slot &left, const Slot &right) {
    return left.count != right.count ? left.count > right.count
                                     : left.word < right.word;
  });
  std::vector<uint64_t> words;
  words.reserve(RNA_SEGMENT_MAX_ENTRIES);
  const uint32_t minimum_count =
      std::max<uint32_t>(2, slots_.front().count / 32);
  for (const auto &slot : slots_) {
    if (slot.count < minimum_count || words.size() == RNA_SEGMENT_MAX_ENTRIES) {
      break;
    }
    words.push_back(slot.word);
  }
  return words;
}

RnaSegmentDictionary::RnaSegmentDictionary(std::span<const uint64_t> words)
    : words_(words.begin(), words.end()) {
  if (words.size() > RNA_SEGMENT_MAX_ENTRIES) {
    throw std::runtime_error(
        "Corrupt RNA segment dictionary: too many entries");
  }
  indices_.reserve(words.size());
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (!indices_.emplace(words[i], static_cast<uint16_t>(i)).second) {
      throw std::runtime_error(
          "Corrupt RNA segment dictionary: duplicate entry");
    }
  }
}

auto RnaSegmentDictionary::serialize() const -> std::vector<char> {
  std::vector<char> bytes;
  bytes.reserve(4 + words_.size() * sizeof(uint64_t));
  append_integer(bytes, words_.size(), 4);
  for (const auto word : words_) {
    append_integer(bytes, word, kDictionaryWordBytes);
  }
  return bytes;
}

auto RnaSegmentDictionary::parse(std::string_view bytes)
    -> RnaSegmentDictionary {
  const std::span<const char> input(bytes.data(), bytes.size());
  std::size_t offset = 0;
  const uint64_t count = read_integer(input, offset, 4);
  if (count == 0 || count > RNA_SEGMENT_MAX_ENTRIES ||
      input.size() - offset != count * sizeof(uint64_t)) {
    throw std::runtime_error("Corrupt RNA segment dictionary: invalid size");
  }
  std::vector<uint64_t> words;
  words.reserve(static_cast<std::size_t>(count));
  for (uint64_t i = 0; i < count; ++i) {
    words.push_back(read_integer(input, offset, kDictionaryWordBytes));
  }
  return RnaSegmentDictionary(words);
}

auto RnaSegmentDictionary::encode(std::span<const char> bytes) const
    -> std::vector<char> {
  if (bytes.size() > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("RNA segment input exceeds supported block size");
  }
  std::vector<char> commands;
  std::vector<char> literals;
  literals.reserve(bytes.size());
  uint64_t word = 0;
  std::size_t valid = 0;
  std::size_t literal_start = 0;
  std::size_t first_match = 0;
  std::size_t best_match = 0;
  uint16_t best_index = 0;
  bool pending = false;
  const auto emit_match = [&] {
    append_literals(commands, literals,
                    bytes.subspan(literal_start, best_match - literal_start));
    append_integer(commands, kReferenceFlag | best_index, 2);
    literal_start = best_match + RNA_SEGMENT_LENGTH;
    pending = false;
  };
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if ((i & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const int base = base_code(bytes[i]);
    // The short-read encoder stores uppercase bases; do not normalize literals.
    if (base < 0 || (bytes[i] >= 'a' && bytes[i] <= 'z')) {
      valid = 0;
      word = 0;
      continue;
    }
    word = (word << 2U) | static_cast<uint64_t>(base);
    valid = std::min(valid + 1, RNA_SEGMENT_LENGTH);
    if (valid < RNA_SEGMENT_LENGTH) {
      continue;
    }
    const std::size_t start = i + 1 - RNA_SEGMENT_LENGTH;
    if (pending && start >= first_match + RNA_SEGMENT_LENGTH) {
      emit_match();
    }
    if (start < literal_start) {
      continue;
    }
    const auto match = indices_.find(word);
    if (match == indices_.end()) {
      continue;
    }
    if (!pending) {
      pending = true;
      first_match = start;
      best_match = start;
      best_index = match->second;
    } else if (match->second < best_index) {
      best_match = start;
      best_index = match->second;
    }
  }
  if (pending) {
    emit_match();
  }
  append_literals(commands, literals, bytes.subspan(literal_start));
  if (commands.size() > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error("RNA segment command stream is too large");
  }
  std::vector<char> result;
  result.reserve(kSegmentHeaderBytes + commands.size() + literals.size());
  append_integer(result, bytes.size(), 4);
  append_integer(result, commands.size(), 4);
  result.insert(result.end(), commands.begin(), commands.end());
  result.insert(result.end(), literals.begin(), literals.end());
  return result;
}

auto RnaSegmentDictionary::decode(std::span<const char> bytes,
                                  uint64_t maximum_output) const
    -> std::vector<char> {
  std::size_t offset = 0;
  const auto output_size = read_integer(bytes, offset, 4);
  const auto command_size = read_integer(bytes, offset, 4);
  if (output_size > maximum_output ||
      output_size > std::numeric_limits<std::size_t>::max() ||
      command_size > bytes.size() - offset) {
    throw std::runtime_error("Corrupt RNA segment stream: output too large");
  }
  const auto commands =
      bytes.subspan(offset, static_cast<std::size_t>(command_size));
  const auto literals =
      bytes.subspan(offset + static_cast<std::size_t>(command_size));
  std::size_t command_offset = 0;
  std::size_t literal_offset = 0;
  std::vector<char> output;
  output.reserve(static_cast<std::size_t>(output_size));
  constexpr std::array<char, 4> bases{'A', 'C', 'G', 'T'};
  while (command_offset < commands.size()) {
    if ((command_offset & kInterruptMask) == 0) {
      throw_if_interrupted();
    }
    const auto token =
        static_cast<uint16_t>(read_integer(commands, command_offset, 2));
    if ((token & kReferenceFlag) != 0) {
      const auto index = static_cast<std::size_t>(token & ~kReferenceFlag);
      if (index >= words_.size() ||
          output_size - output.size() < RNA_SEGMENT_LENGTH) {
        throw std::runtime_error("Corrupt RNA segment reference");
      }
      const uint64_t word = words_.at(index);
      for (std::size_t i = 0; i < RNA_SEGMENT_LENGTH; ++i) {
        const auto shift = 2U * (RNA_SEGMENT_LENGTH - 1 - i);
        output.push_back(bases.at((word >> shift) & 3U));
      }
    } else {
      const std::size_t count = token;
      if (count == 0 || count > literals.size() - literal_offset ||
          count > output_size - output.size()) {
        throw std::runtime_error("Corrupt RNA segment literal");
      }
      output.insert(output.end(), literals.begin() + literal_offset,
                    literals.begin() + literal_offset + count);
      literal_offset += count;
    }
  }
  if (output.size() != output_size || literal_offset != literals.size()) {
    throw std::runtime_error(
        "Corrupt RNA segment stream: output size mismatch");
  }
  return output;
}

} // namespace spring
