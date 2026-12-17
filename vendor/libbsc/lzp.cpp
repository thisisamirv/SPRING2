// vendor compression/C code — rewrite would break hot paths / ABI

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2025 Ilya Grebnov <ilya.grebnov@gmail.com>

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.

Please see the file LICENSE for full copyright information and file AUTHORS
for full list of contributors.

See also the bsc and libbsc web site:
  http://libbsc.com/ for more information.

--*/

#include "lzp.h"
#include "libbsc.h"
#include "platform.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <memory>
#include <span>

namespace {

constexpr unsigned char LIBBSC_LZP_MATCH_FLAG = 0xf2;
constexpr int kLengthChunk = 254;

enum class MatchKind : unsigned char { none, good, bad };

struct LzpParameters {
  int hashSize{};
  int minLen{};
};

// The LZP decompression API does not provide an output buffer length.
class OutputCursor {
public:
  using value_type = unsigned char;
  using difference_type = std::ptrdiff_t;
  using pointer = unsigned char *;
  using reference = unsigned char &;
  using iterator_category = std::bidirectional_iterator_tag;

  explicit OutputCursor(pointer position) : position_(position) {}
  auto operator*() const -> reference { return *position_; }
  auto operator->() const -> pointer { return position_; }
  auto operator++() -> OutputCursor & {
    std::advance(position_, 1);
    return *this;
  }
  auto operator++(int) -> OutputCursor {
    auto old = *this;
    ++*this;
    return old;
  }
  auto operator--() -> OutputCursor & {
    std::advance(position_, -1);
    return *this;
  }
  auto operator--(int) -> OutputCursor {
    auto old = *this;
    --*this;
    return old;
  }
  auto operator+=(difference_type distance) -> OutputCursor & {
    std::advance(position_, distance);
    return *this;
  }
  auto operator+(difference_type distance) const -> OutputCursor {
    auto result = *this;
    result += distance;
    return result;
  }
  auto operator-(difference_type distance) const -> OutputCursor {
    return *this + -distance;
  }
  auto operator-(OutputCursor other) const -> difference_type {
    return position_ - other.position_;
  }
  auto operator==(const OutputCursor &other) const -> bool = default;
  auto operator<(OutputCursor other) const -> bool {
    return position_ < other.position_;
  }

private:
  pointer position_;
};

template <typename InputIterator>
INLINE void copy_match(InputIterator &input, int minLen, OutputCursor reference,
                       OutputCursor &output) {
  int len = minLen;
  while (true) {
    len += *input;
    if (*input++ != kLengthChunk) {
      break;
    }
  }
  const auto outputEnd = output + len;
  while (output < outputEnd) {
    *output++ = *reference++;
  }
}

template <typename InputIterator, typename OutputIterator>
INLINE void emit_unmatched(InputIterator &input, OutputIterator &output) {
  ++input;
  if (*output++ == LIBBSC_LZP_MATCH_FLAG) {
    *output++ = 255;
  }
}

INLINE auto lookup_entry(std::span<int> lookup, unsigned int index) -> int & {
  if (index >= lookup.size()) {
    std::abort();
  }
  return *std::next(lookup.begin(), index);
}

template <typename Value, typename Iterator>
INLINE auto load_unaligned(Iterator address) -> Value {
  Value value;
  std::memcpy(&value, std::to_address(address), sizeof(value));
  return value;
}

template <typename Value, typename Iterator>
INLINE auto load_input(std::span<const unsigned char> bytes, Iterator position,
                       std::ptrdiff_t offset) -> Value {
  const auto index = std::to_address(position) - bytes.data() + offset;
  if (index < 0 || static_cast<size_t>(index) > bytes.size() ||
      sizeof(Value) > bytes.size() - static_cast<size_t>(index)) {
    std::abort();
  }
  return load_unaligned<Value>(
      bytes.subspan(static_cast<size_t>(index), sizeof(Value)).data());
}

template <typename Iterator, typename Value>
INLINE void store_unaligned(Iterator address, Value value) {
  std::memcpy(std::to_address(address), &value, sizeof(value));
}

template <typename Iterator>
INLINE auto context_before(Iterator position) -> unsigned int {
  return static_cast<unsigned int>(*std::prev(position)) |
         (static_cast<unsigned int>(*std::prev(position, 2)) << 8U) |
         (static_cast<unsigned int>(*std::prev(position, 3)) << 16U) |
         (static_cast<unsigned int>(*std::prev(position, 4)) << 24U);
}

INLINE auto bsc_lzp_num_blocks(int length) -> int {
  struct entry {
    int blocks;
    int threshold;
  };

  static const std::array<entry, 12> break_points = {
      entry{.blocks = 128, .threshold = 128 * 128 * 65536},
      entry{.blocks = 96, .threshold = 96 * 96 * 65536},
      entry{.blocks = 64, .threshold = 64 * 64 * 65536},
      entry{.blocks = 48, .threshold = 48 * 48 * 65536},
      entry{.blocks = 32, .threshold = 32 * 32 * 65536},
      entry{.blocks = 24, .threshold = 24 * 24 * 65536},
      entry{.blocks = 16, .threshold = 16 * 16 * 65536},
      entry{.blocks = 12, .threshold = 12 * 12 * 65536},
      entry{.blocks = 8, .threshold = 8 * 8 * 65536},
      entry{.blocks = 6, .threshold = 6 * 6 * 65536},
      entry{.blocks = 4, .threshold = 4 * 4 * 65536},
      entry{.blocks = 2, .threshold = 2 * 2 * 65536},
  };

  for (std::size_t i = 0; i < break_points.size(); i += 1) {
    if (length >= break_points.at(i).threshold) {
      return break_points.at(i).blocks;
    }
  }

  return 1;
}

#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))

template <class T>
auto bsc_lzp_encode_small(const unsigned char *RESTRICT inputPtr,
                          const unsigned char *inputEndPtr,
                          unsigned char *RESTRICT outputPtr,
                          unsigned char *outputEndPtr, std::span<int> lookup,
                          unsigned int mask) -> int {
  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto inputMinLenEnd = inputEnd - sizeof(T) - 32;

  const auto outputEOB = outputEnd - 8;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 = load_input<unsigned long long>(inputBytes, input, -4);
      store_unaligned(output, static_cast<unsigned int>(next8 >> 32U));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
      for (unsigned int probe = 0; probe < 4; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index =
            static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
        value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) =
            static_cast<int>(input - inputStart + probeOffset);
        if (value > 0 && (load_input<T>(inputBytes, input, probeOffset) ==
                          load_input<T>(inputBytes, inputStart, value))) {
          matchOffset = probeOffset;
          matchKind = MatchKind::good;
          break;
        }
        if (value > 0 &&
            static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += 4;
        output += 4;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = 255;
        continue;
      }

      {
        const auto reference = inputStart + value;

        long long len = sizeof(T);

        for (; input + len < inputMinLenEnd;
             len += sizeof(unsigned long long)) {
          const auto difference =
              load_input<unsigned long long>(inputBytes, input, len) ^
              load_input<unsigned long long>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) / 8;
            break;
          }
        }

        input += len;
        len -= sizeof(T);

        *output++ = LIBBSC_LZP_MATCH_FLAG;
        while (len >= kLengthChunk) {
          len -= kLengthChunk;
          *output++ = kLengthChunk;
          if (output >= outputEOB) {
            break;
          }
        }
        *output++ = static_cast<unsigned char>(len);

        continue;
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

template <class T>
auto bsc_lzp_encode_small2x(const unsigned char *RESTRICT inputPtr,
                            const unsigned char *inputEndPtr,
                            unsigned char *RESTRICT outputPtr,
                            unsigned char *outputEndPtr, std::span<int> lookup,
                            unsigned int mask) -> int {
  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto guardSize = std::min(inputBytes.size(), (2 * sizeof(T)) + 32);
  const auto inputMinLenEnd = inputEnd - static_cast<std::ptrdiff_t>(guardSize);

  const auto outputEOB = outputEnd - 8;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 = load_input<unsigned long long>(inputBytes, input, -4);
      store_unaligned(output, static_cast<unsigned int>(next8 >> 32U));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
      for (unsigned int probe = 0; probe < 4; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index =
            static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
        value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) =
            static_cast<int>(input - inputStart + probeOffset);
        if (value > 0 && (load_input<T>(inputBytes, input,
                                        static_cast<std::ptrdiff_t>(sizeof(T)) +
                                            probeOffset) ==
                              load_input<T>(inputBytes, inputStart,
                                            value + static_cast<std::ptrdiff_t>(
                                                        sizeof(T))) &&
                          load_input<T>(inputBytes, input, probeOffset) ==
                              load_input<T>(inputBytes, inputStart, value))) {
          matchOffset = probeOffset;
          matchKind = MatchKind::good;
          break;
        }
        if (value > 0 &&
            static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += 4;
        output += 4;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = 255;
        continue;
      }

      {
        const auto reference = inputStart + value;

        long long len = sizeof(T) + sizeof(T);

        for (; input + len < inputMinLenEnd;
             len += sizeof(unsigned long long)) {
          const auto difference =
              load_input<unsigned long long>(inputBytes, input, len) ^
              load_input<unsigned long long>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) / 8;
            break;
          }
        }

        input += len;
        len -= sizeof(T) + sizeof(T);

        *output++ = LIBBSC_LZP_MATCH_FLAG;
        while (len >= kLengthChunk) {
          len -= kLengthChunk;
          *output++ = kLengthChunk;
          if (output >= outputEOB) {
            break;
          }
        }
        *output++ = static_cast<unsigned char>(len);

        continue;
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

template <class T>
auto bsc_lzp_encode_medium(const unsigned char *RESTRICT inputPtr,
                           const unsigned char *inputEndPtr,
                           unsigned char *RESTRICT outputPtr,
                           unsigned char *outputEndPtr, unsigned int mask,
                           std::span<int> lookup, int minLen) -> int {
  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto guardSize = std::min(inputBytes.size(), (2 * sizeof(T)) + 32);
  const auto inputMinLenEnd = inputEnd - static_cast<std::ptrdiff_t>(guardSize);

  const auto outputEOB = outputEnd - 8;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 = load_input<unsigned long long>(inputBytes, input, -4);
      store_unaligned(output, static_cast<unsigned int>(next8 >> 32U));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
      for (unsigned int probe = 0; probe < 4; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index =
            static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
        value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) =
            static_cast<int>(input - inputStart + probeOffset);
        if (value > 0 &&
            (load_input<T>(inputBytes, input,
                           minLen - static_cast<std::ptrdiff_t>(sizeof(T)) +
                               probeOffset) ==
                 load_input<T>(inputBytes, inputStart,
                               value + minLen -
                                   static_cast<std::ptrdiff_t>(sizeof(T))) &&
             load_input<T>(inputBytes, input, probeOffset) ==
                 load_input<T>(inputBytes, inputStart, value))) {
          matchOffset = probeOffset;
          matchKind = MatchKind::good;
          break;
        }
        if (value > 0 &&
            static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += 4;
        output += 4;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = 255;
        continue;
      }

      {
        const auto reference = inputStart + value;

        long long len = minLen;

        for (; input + len < inputMinLenEnd;
             len += sizeof(unsigned long long)) {
          const auto difference =
              load_input<unsigned long long>(inputBytes, input, len) ^
              load_input<unsigned long long>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) / 8;
            break;
          }
        }

        input += len;
        len -= minLen;

        *output++ = LIBBSC_LZP_MATCH_FLAG;
        while (len >= kLengthChunk) {
          len -= kLengthChunk;
          *output++ = kLengthChunk;
          if (output >= outputEOB) {
            break;
          }
        }
        *output++ = static_cast<unsigned char>(len);

        continue;
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

template <class T>
auto bsc_lzp_encode_large(const unsigned char *RESTRICT inputPtr,
                          const unsigned char *inputEndPtr,
                          unsigned char *RESTRICT outputPtr,
                          unsigned char *outputEndPtr, unsigned int mask,
                          std::span<int> lookup, int minLen) -> int {
  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto outputEOB = outputEnd - 8;
  const auto inputMinLenEnd = inputEnd - minLen - 32;

  auto heuristic = input;
  unsigned long long heuristic_v =
      (input < inputMinLenEnd) ? load_unaligned<unsigned long long>(heuristic)
                               : 0;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 = load_input<unsigned long long>(inputBytes, input, -4);
      store_unaligned(output, static_cast<unsigned int>(next8 >> 32U));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
      for (unsigned int probe = 0; probe < 4; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index =
            static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
        value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) =
            static_cast<int>(input - inputStart + probeOffset);
        if (value > 0 &&
            (load_input<T>(inputBytes, input,
                           minLen - static_cast<std::ptrdiff_t>(sizeof(T)) +
                               probeOffset) ==
                 load_input<T>(inputBytes, inputStart,
                               value + minLen -
                                   static_cast<std::ptrdiff_t>(sizeof(T))) &&
             load_input<T>(inputBytes, input, probeOffset) ==
                 load_input<T>(inputBytes, inputStart, value))) {
          matchOffset = probeOffset;
          matchKind = MatchKind::good;
          break;
        }
        if (value > 0 &&
            static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += 4;
        output += 4;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = 255;
        continue;
      }

      {
        const auto reference = inputStart + value;

        if (((heuristic - input) > 0) &&
            (heuristic_v != load_unaligned<unsigned long long>(
                                reference + (heuristic - input)))) {
          emit_unmatched(input, output);
          continue;
        }

        long long len = sizeof(T);

        for (; input + len < inputMinLenEnd;
             len += sizeof(unsigned long long)) {
          const auto difference =
              load_input<unsigned long long>(inputBytes, input, len) ^
              load_input<unsigned long long>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) / 8;
            break;
          }
        }

        if (len < minLen) {
          heuristic = input + len;
          heuristic_v = load_unaligned<unsigned long long>(heuristic);
          emit_unmatched(input, output);
          continue;
        }

        input += len;
        len -= minLen;

        *output++ = LIBBSC_LZP_MATCH_FLAG;
        while (len >= kLengthChunk) {
          len -= kLengthChunk;
          *output++ = kLengthChunk;
          if (output >= outputEOB) {
            break;
          }
        }
        *output++ = static_cast<unsigned char>(len);

        continue;
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

auto bsc_lzp_encode_large_fast_path(const unsigned char *RESTRICT inputPtr,
                                    const unsigned char *inputEndPtr,
                                    unsigned char *RESTRICT outputPtr,
                                    unsigned char const *outputEndPtr,
                                    std::span<int> lookup) -> int {
  using T = unsigned long long;

  const unsigned int mask =
      (1U << static_cast<unsigned int>(LIBBSC_DEFAULT_LZPHASHSIZE)) - 1U;
  const int minLen = LIBBSC_DEFAULT_LZPMINLEN;

  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto outputEOB = outputEnd - 8;
  const auto inputMinLenEnd = inputEnd - minLen - 32;

  auto heuristic = input;
  unsigned long long heuristic_v =
      (input < inputMinLenEnd) ? load_unaligned<unsigned long long>(heuristic)
                               : 0;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 = load_input<unsigned long long>(inputBytes, input, -4);
      store_unaligned(output, static_cast<unsigned int>(next8 >> 32U));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
      for (unsigned int probe = 0; probe < 4; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index =
            static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
        value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) =
            static_cast<int>(input - inputStart + probeOffset);
        if (value > 0 &&
            (load_input<T>(inputBytes, input,
                           minLen - static_cast<std::ptrdiff_t>(sizeof(T)) +
                               probeOffset) ==
                 load_input<T>(inputBytes, inputStart,
                               value + minLen -
                                   static_cast<std::ptrdiff_t>(sizeof(T))) &&
             load_input<T>(inputBytes, input, probeOffset) ==
                 load_input<T>(inputBytes, inputStart, value))) {
          matchOffset = probeOffset;
          matchKind = MatchKind::good;
          break;
        }
        if (value > 0 &&
            static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += 4;
        output += 4;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = 255;
        continue;
      }

      {
        const auto reference = inputStart + value;

        if (((heuristic - input) > 0) &&
            (heuristic_v != load_unaligned<unsigned long long>(
                                reference + (heuristic - input)))) {
          emit_unmatched(input, output);
          continue;
        }

        long long len = sizeof(T);

        for (; input + len < inputMinLenEnd;
             len += sizeof(unsigned long long)) {
          const auto difference =
              load_input<unsigned long long>(inputBytes, input, len) ^
              load_input<unsigned long long>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) / 8;
            break;
          }
        }

        if (len < minLen) {
          heuristic = input + len;
          heuristic_v = load_unaligned<unsigned long long>(heuristic);
          emit_unmatched(input, output);
          continue;
        }

        input += len;
        len -= minLen;

        *output++ = LIBBSC_LZP_MATCH_FLAG;
        while (len >= kLengthChunk) {
          len -= kLengthChunk;
          *output++ = kLengthChunk;
          if (output >= outputEOB) {
            break;
          }
        }
        *output++ = static_cast<unsigned char>(len);

        continue;
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

#endif

struct GenericMatchState {
  std::span<const unsigned char> inputBytes;
  std::reference_wrapper<std::span<const unsigned char>::iterator> input;
  std::span<const unsigned char>::iterator inputStart;
  std::span<const unsigned char>::iterator inputMinLenEnd;
  std::reference_wrapper<std::span<unsigned char>::iterator> output;
  std::span<unsigned char>::iterator outputEOB;
  std::reference_wrapper<std::span<const unsigned char>::iterator> heuristic;
  std::reference_wrapper<unsigned int> context;
  int minLen{};
};

auto try_generic_match(const GenericMatchState &state, int value) -> bool {
  const auto inputBytes = state.inputBytes;
  auto &input = state.input.get();
  const auto inputStart = state.inputStart;
  const auto inputMinLenEnd = state.inputMinLenEnd;
  auto &output = state.output.get();
  const auto outputEOB = state.outputEOB;
  auto &heuristic = state.heuristic.get();
  auto &context = state.context.get();
  const auto minLen = state.minLen;
  if (value <= 0) {
    return false;
  }
  const auto reference = inputStart + value;
#ifndef LIBBSC_NO_UNALIGNED_ACCESS
  if ((load_input<unsigned int>(inputBytes, input, minLen - 4) ==
       load_input<unsigned int>(inputBytes, reference, minLen - 4)) &&
      (load_unaligned<unsigned int>(input) ==
       load_unaligned<unsigned int>(reference)))
#else
  if ((memcmp(std::to_address(input + minLen - 4),
              std::to_address(reference + minLen - 4),
              sizeof(unsigned int)) == 0) &&
      (memcmp(std::to_address(input), std::to_address(reference),
              sizeof(unsigned int)) == 0))
#endif
  {
#ifndef LIBBSC_NO_UNALIGNED_ACCESS
    if ((heuristic > input) &&
        (load_unaligned<unsigned int>(heuristic) !=
         load_unaligned<unsigned int>(reference + (heuristic - input))))
#else
    if ((heuristic > input) &&
        (memcmp(std::to_address(heuristic),
                std::to_address(reference + (heuristic - input)),
                sizeof(unsigned int)) != 0))
#endif
    {
      return false;
    }

    int len = 4;
    for (; input + len < inputMinLenEnd; len += sizeof(unsigned int)) {
#ifndef LIBBSC_NO_UNALIGNED_ACCESS
      if (load_input<unsigned int>(inputBytes, input, len) !=
          load_input<unsigned int>(inputBytes, reference, len)) {
        break;
      }
#else
      if (memcmp(std::to_address(input + len), std::to_address(reference + len),
                 sizeof(unsigned int)) != 0)
        break;
#endif
    }

    if (len < minLen) {
      heuristic = input + len;
      return false;
    }

#ifndef LIBBSC_NO_UNALIGNED_ACCESS
    len += (load_input<unsigned short>(inputBytes, input, len) ==
            load_input<unsigned short>(inputBytes, reference, len))
               ? static_cast<int>(sizeof(unsigned short))
               : 0;
    len += (load_input<unsigned char>(inputBytes, input, len) ==
            load_input<unsigned char>(inputBytes, reference, len))
               ? static_cast<int>(sizeof(unsigned char))
               : 0;
#else
    len += input[len] == reference[len];
    len += input[len] == reference[len];
    len += input[len] == reference[len];
#endif

    input += len;
    context = context_before(input);

    *output++ = LIBBSC_LZP_MATCH_FLAG;

    len -= minLen;
    while (len >= kLengthChunk) {
      len -= kLengthChunk;
      *output++ = kLengthChunk;
      if (output >= outputEOB) {
        break;
      }
    }

    *output++ = static_cast<unsigned char>(len);
    return true;
  }
  return false;
}

auto bsc_lzp_encode_generic(const unsigned char *RESTRICT inputPtr,
                            const unsigned char *inputEndPtr,
                            unsigned char *RESTRICT outputPtr,
                            unsigned char const *outputEndPtr,
                            unsigned int mask, std::span<int> lookup,
                            int minLen) -> int {
  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const std::span<unsigned char> outputBytes(
      outputPtr, static_cast<size_t>(outputEndPtr - outputPtr));
  auto input = inputBytes.begin();
  const auto inputStart = input;
  const auto inputEnd = inputBytes.end();
  auto output = outputBytes.begin();
  const auto outputStart = output;
  const auto outputEnd = outputBytes.end();
  const auto outputEOB = outputEnd - 8;

  auto heuristic = input;
  const auto inputMinLenEnd = inputEnd - minLen - 32;

  for (int i = 0; i < 4; ++i) {
    *output++ = *input++;
  }

  {
    unsigned int context = context_before(input);
    const GenericMatchState matchState{
        .inputBytes = inputBytes,
        .input = input,
        .inputStart = inputStart,
        .inputMinLenEnd = inputMinLenEnd,
        .output = output,
        .outputEOB = outputEOB,
        .heuristic = heuristic,
        .context = context,
        .minLen = minLen,
    };

    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      if (!try_generic_match(matchState, value)) {
        unsigned char const next = *output++ = *input++;
        context = (context << 8U) | next;
        if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
          *output++ = 255;
        }
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index =
          ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << 8U) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = 255;
      }
    }
  }

  return (output >= outputEOB) ? LIBBSC_NOT_COMPRESSIBLE
                               : static_cast<int>(output - outputStart);
}

auto bsc_lzp_encode_block(const unsigned char *input,
                          const unsigned char *inputEnd, unsigned char *output,
                          unsigned char *outputEnd, int hashSize, int minLen)
    -> int {
  if (inputEnd - input - minLen < 32 || outputEnd - output <= 8) {
    return LIBBSC_NOT_COMPRESSIBLE;
  }

  int result = LIBBSC_NOT_ENOUGH_MEMORY;
  if (int *lookupStorage = static_cast<int *>(bsc_zero_malloc(
          (static_cast<size_t>(1) << static_cast<unsigned int>(hashSize)) *
          sizeof(int)))) {
    const std::span<int> lookup(
        lookupStorage, size_t{1} << static_cast<unsigned int>(hashSize));
#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))
    if (hashSize <= 17) {
      result = (minLen == 1 * static_cast<int>(sizeof(unsigned int)) &&
                result == LIBBSC_NOT_ENOUGH_MEMORY)
                   ? bsc_lzp_encode_small<unsigned int>(
                         input, inputEnd, output, outputEnd, lookup,
                         (1U << static_cast<unsigned int>(hashSize)) - 1U)
                   : result;
      result = (minLen == 1 * static_cast<int>(sizeof(unsigned long long)) &&
                result == LIBBSC_NOT_ENOUGH_MEMORY)
                   ? bsc_lzp_encode_small<unsigned long long>(
                         input, inputEnd, output, outputEnd, lookup,
                         (1U << static_cast<unsigned int>(hashSize)) - 1U)
                   : result;
      result = (minLen == 2 * static_cast<int>(sizeof(unsigned long long)) &&
                result == LIBBSC_NOT_ENOUGH_MEMORY)
                   ? bsc_lzp_encode_small2x<unsigned long long>(
                         input, inputEnd, output, outputEnd, lookup,
                         (1U << static_cast<unsigned int>(hashSize)) - 1U)
                   : result;
      result = (minLen <= 2 * static_cast<int>(sizeof(unsigned int)) &&
                result == LIBBSC_NOT_ENOUGH_MEMORY)
                   ? bsc_lzp_encode_medium<unsigned int>(
                         input, inputEnd, output, outputEnd,
                         (1U << static_cast<unsigned int>(hashSize)) - 1U,
                         lookup, minLen)
                   : result;
      result = (minLen <= 2 * static_cast<int>(sizeof(unsigned long long)) &&
                result == LIBBSC_NOT_ENOUGH_MEMORY)
                   ? bsc_lzp_encode_medium<unsigned long long>(
                         input, inputEnd, output, outputEnd,
                         (1U << static_cast<unsigned int>(hashSize)) - 1U,
                         lookup, minLen)
                   : result;

      if (result == LIBBSC_NOT_ENOUGH_MEMORY) {
        result = hashSize == LIBBSC_DEFAULT_LZPHASHSIZE &&
                         minLen == LIBBSC_DEFAULT_LZPMINLEN
                     ? bsc_lzp_encode_large_fast_path(input, inputEnd, output,
                                                      outputEnd, lookup)
                     : bsc_lzp_encode_large<unsigned long long>(
                           input, inputEnd, output, outputEnd,
                           (1U << static_cast<unsigned int>(hashSize)) - 1U,
                           lookup, minLen);
      }
    }
#endif

    result = result == LIBBSC_NOT_ENOUGH_MEMORY
                 ? bsc_lzp_encode_generic(
                       input, inputEnd, output, outputEnd,
                       (1U << static_cast<unsigned int>(hashSize)) - 1U, lookup,
                       minLen)
                 : result;

    bsc_free(lookupStorage);
  }

  return result;
}

auto bsc_lzp_decode_block(const unsigned char *RESTRICT inputPtr,
                          const unsigned char *inputEndPtr, int hashSize,
                          unsigned char *RESTRICT outputPtr, int minLen)
    -> int {
  if (inputEndPtr - inputPtr < 4) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  auto input = inputBytes.begin();
  const auto inputEnd = inputBytes.end();
  auto output = OutputCursor(outputPtr);

  if (int *lookupStorage = static_cast<int *>(bsc_zero_malloc(
          (static_cast<size_t>(1) << static_cast<unsigned int>(hashSize)) *
          sizeof(int)))) {
    const std::span<int> lookup(
        lookupStorage, size_t{1} << static_cast<unsigned int>(hashSize));
    unsigned int const mask = (1U << static_cast<unsigned int>(hashSize)) - 1U;
    const auto outputStart = output;

    for (int i = 0; i < 4; ++i) {
      *output++ = *input++;
    }

#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))
    if (hashSize <= 17) {
      auto prev4 = load_unaligned<unsigned int>(output - 4);

      while (inputEnd - input > 8) {
        const auto next4 = load_unaligned<unsigned int>(input);
        store_unaligned(output, next4);
        unsigned long long const next8 =
            bsc_byteswap_uint64(((unsigned long long)next4 << 32U) | prev4);

        int value = 0;
        int matchOffset = -1;
        const auto mix = (((next8 >> 12U) ^ next8) >> 3U) ^ next8;
        for (unsigned int probe = 0; probe < 4; ++probe) {
          const auto probeOffset = static_cast<int>(probe);
          const auto index =
              static_cast<unsigned int>((mix >> ((4U - probe) * 8U)) & mask);
          value = lookup_entry(lookup, index);
          lookup_entry(lookup, index) =
              static_cast<int>(output - outputStart + probeOffset);
          if (static_cast<unsigned char>(next8 >> ((3U - probe) * 8U)) ==
                  LIBBSC_LZP_MATCH_FLAG &&
              value > 0) {
            matchOffset = probeOffset;
            break;
          }
        }
        if (matchOffset < 0) {
          prev4 = next4;
          input += 4;
          output += 4;
          continue;
        }
        input += matchOffset + 1;
        output += matchOffset;

        if (*input != 255) {
          copy_match(input, minLen, outputStart + value, output);

          prev4 = load_unaligned<unsigned int>(output - 4);
        } else {
          input++;
          output++;
          prev4 = load_unaligned<unsigned int>(output - 4);
        }
      }
    }
#endif

    {
      unsigned int context = context_before(output);

      while (input < inputEnd) {
        unsigned int const index =
            ((context >> 15U) ^ context ^ (context >> 3U)) & mask;
        int const value = lookup_entry(lookup, index);
        lookup_entry(lookup, index) = static_cast<int>(output - outputStart);
        if (*input == LIBBSC_LZP_MATCH_FLAG && value > 0) {
          input++;
          if (*input != 255) {
            copy_match(input, minLen, outputStart + value, output);

            context = context_before(output);
          } else {
            input++;
            context = (context << 8U) | (*output++ = LIBBSC_LZP_MATCH_FLAG);
          }
        } else {
          context = (context << 8U) | (*output++ = *input++);
        }
      }
    }

    bsc_free(lookupStorage);

    return static_cast<int>(output - outputStart);
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_lzp_compress_serial(const unsigned char *input, unsigned char *output,
                             int length, LzpParameters parameters) -> int {
  const auto [hashSize, minLen] = parameters;
  if (length < 2) {
    return LIBBSC_NOT_COMPRESSIBLE;
  }
  const std::span<const unsigned char> inputBytes(input,
                                                  static_cast<size_t>(length));
  const std::span<unsigned char> outputBytes(output,
                                             static_cast<size_t>(length));
  if (bsc_lzp_num_blocks(length) == 1) {
    const auto outputBlock =
        outputBytes.subspan(1, static_cast<size_t>(length - 2));
    int result = bsc_lzp_encode_block(
        inputBytes.data(), std::to_address(inputBytes.end()),
        outputBlock.data(), std::to_address(outputBlock.end()), hashSize,
        minLen);
    if (result >= LIBBSC_NO_ERROR) {
      result = (outputBytes.front() = 1, result + 1);
    }

    return result;
  }

  int const nBlocks = bsc_lzp_num_blocks(length);
  int const chunkSize = length / nBlocks;
  int outputPtr = 1 + (8 * nBlocks);

  outputBytes.front() = nBlocks;
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int const inputStart = blockId * chunkSize;
    int inputSize = blockId != nBlocks - 1 ? chunkSize : length - inputStart;
    int const outputSize = std::min(inputSize, length - outputPtr);

    const auto inputBlock = inputBytes.subspan(static_cast<size_t>(inputStart),
                                               static_cast<size_t>(inputSize));
    const auto outputBlock = outputBytes.subspan(
        static_cast<size_t>(outputPtr), static_cast<size_t>(outputSize));
    int result = bsc_lzp_encode_block(
        inputBlock.data(), std::to_address(inputBlock.end()),
        outputBlock.data(), std::to_address(outputBlock.end()), hashSize,
        minLen);
    if (result < LIBBSC_NO_ERROR) {
      if (outputPtr + inputSize >= length) {
        return LIBBSC_NOT_COMPRESSIBLE;
      }
      result = inputSize;
      memcpy(outputBlock.data(), inputBlock.data(), inputSize);
    }

    const auto header =
        outputBytes.subspan(1 + (8 * static_cast<size_t>(blockId)), 8);
    memcpy(header.data(), &inputSize, sizeof(int));
    memcpy(header.subspan(4).data(), &result, sizeof(int));

    outputPtr += result;
  }

  return outputPtr;
}

#ifdef LIBBSC_OPENMP

int bsc_lzp_compress_parallel(const unsigned char *input, unsigned char *output,
                              int n, int hashSize, int minLen) {
  if (unsigned char *buffer =
          static_cast<unsigned char *>(bsc_malloc(n * sizeof(unsigned char)))) {
    int compressionResult[ALPHABET_SIZE];

    int nBlocks = bsc_lzp_num_blocks(n);
    int result = LIBBSC_NO_ERROR;
    int chunkSize = n / nBlocks;

    int numThreads = omp_get_max_threads() / omp_get_num_threads();
    if (numThreads > nBlocks)
      numThreads = nBlocks;

    output[0] = nBlocks;
#pragma omp parallel num_threads(numThreads) if (numThreads > 1)
    {
      if (omp_get_num_threads() == 1) {
        result = bsc_lzp_compress_serial(
            input, output, n, {.hashSize = hashSize, .minLen = minLen});
      } else {
#pragma omp for ordered schedule(dynamic, 1)
        for (int blockId = 0; blockId < nBlocks; ++blockId) {
          int blockStart = blockId * chunkSize;
          int blockSize = blockId != nBlocks - 1 ? chunkSize : n - blockStart;
          int outputPtr = 1 + 8 * nBlocks;

          compressionResult[blockId] = bsc_lzp_encode_block(
              input + blockStart, input + blockStart + blockSize,
              buffer + blockStart, buffer + blockStart + blockSize, hashSize,
              minLen);
          if (compressionResult[blockId] < LIBBSC_NO_ERROR)
            compressionResult[blockId] = blockSize;

          memcpy(output + 1 + 8 * blockId + 0, &blockSize, sizeof(int));
          memcpy(output + 1 + 8 * blockId + 4, &compressionResult[blockId],
                 sizeof(int));

#pragma omp ordered
          {
            for (int p = 0; p < blockId; ++p) {
              outputPtr += compressionResult[p];
            }
          }

          if (outputPtr + compressionResult[blockId] < n) {
            if (compressionResult[blockId] != blockSize) {
              memcpy(output + outputPtr, buffer + blockStart,
                     compressionResult[blockId]);
            } else {
              memcpy(output + outputPtr, input + blockStart,
                     compressionResult[blockId]);
            }
          }

          if (blockId == nBlocks - 1) {
            result = outputPtr + compressionResult[blockId];
            if (result >= n)
              result = LIBBSC_NOT_COMPRESSIBLE;
          }
        }
      }
    }

    bsc_free(buffer);

    return result;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

#endif

auto bsc_lzp_decompress_internal(const unsigned char *input,
                                 unsigned char *output, int length,
                                 LzpParameters parameters, int features)
    -> int {
  const auto [hashSize, minLen] = parameters;
#ifndef LIBBSC_OPENMP
  static_cast<void>(features);
#endif
  const std::span<const unsigned char> inputBytes(input,
                                                  static_cast<size_t>(length));
  int const nBlocks = inputBytes.front();

  if (nBlocks == 1) {
    const auto block = inputBytes.subspan(1);
    return bsc_lzp_decode_block(block.data(), std::to_address(block.end()),
                                hashSize, output, minLen);
  }

  std::array<int, ALPHABET_SIZE> decompressionResult{};

#ifdef LIBBSC_OPENMP

  int numThreads = omp_get_max_threads() / omp_get_num_threads();
  if (numThreads > nBlocks)
    numThreads = nBlocks;

  if ((numThreads > 1) && (features & LIBBSC_FEATURE_MULTITHREADING)) {
#pragma omp parallel for schedule(dynamic, 1) num_threads(numThreads)
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      int inputPtr = 0;
      int inputSize;
      int outputPtr = 0;
      int outputSize;

      inputPtr += 1 + 8 * nBlocks;

      for (int p = 0; p < blockId; ++p) {
        memcpy(&inputSize, input + 1 + 8 * p + 4, sizeof(int));
        memcpy(&outputSize, input + 1 + 8 * p + 0, sizeof(int));

        inputPtr += inputSize;
        outputPtr += outputSize;
      }

      memcpy(&inputSize, input + 1 + 8 * blockId + 4, sizeof(int));
      memcpy(&outputSize, input + 1 + 8 * blockId + 0, sizeof(int));

      if (inputSize != outputSize) {
        decompressionResult.at(static_cast<size_t>(blockId)) =
            bsc_lzp_decode_block(input + inputPtr, input + inputPtr + inputSize,
                                 hashSize, output + outputPtr, minLen);
      } else {
        decompressionResult.at(static_cast<size_t>(blockId)) = inputSize;
        memcpy(output + outputPtr, input + inputPtr, inputSize);
      }
    }
  } else

#endif

  {
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      int inputPtr = 0;
      int inputSize = 0;
      int outputPtr = 0;
      int outputSize = 0;

      inputPtr += 1 + (8 * nBlocks);

      for (int p = 0; p < blockId; ++p) {
        const auto header =
            inputBytes.subspan(1 + (8 * static_cast<size_t>(p)), 8);
        memcpy(&inputSize, header.subspan(4).data(), sizeof(int));
        memcpy(&outputSize, header.data(), sizeof(int));

        inputPtr += inputSize;
        outputPtr += outputSize;
      }

      const auto header =
          inputBytes.subspan(1 + (8 * static_cast<size_t>(blockId)), 8);
      memcpy(&inputSize, header.subspan(4).data(), sizeof(int));
      memcpy(&outputSize, header.data(), sizeof(int));
      const auto block = inputBytes.subspan(static_cast<size_t>(inputPtr),
                                            static_cast<size_t>(inputSize));

      if (inputSize != outputSize) {
        decompressionResult.at(static_cast<size_t>(blockId)) =
            bsc_lzp_decode_block(block.data(), std::to_address(block.end()),
                                 hashSize, std::next(output, outputPtr),
                                 minLen);
      } else {
        decompressionResult.at(static_cast<size_t>(blockId)) = inputSize;
        memcpy(std::next(output, outputPtr), block.data(), inputSize);
      }
    }
  }

  int dataSize = 0;
  int result = LIBBSC_NO_ERROR;
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    if (decompressionResult.at(static_cast<size_t>(blockId)) <
        LIBBSC_NO_ERROR) {
      result = decompressionResult.at(static_cast<size_t>(blockId));
    }
    dataSize += decompressionResult.at(static_cast<size_t>(blockId));
  }

  return (result == LIBBSC_NO_ERROR) ? dataSize : result;
}

auto bsc_lzp_compress_internal(const unsigned char *input,
                               unsigned char *output, int length,
                               LzpParameters parameters, int features) -> int {
  const auto [hashSize, minLen] = parameters;
#ifndef LIBBSC_OPENMP
  static_cast<void>(features);
#endif

#ifdef LIBBSC_OPENMP

  if ((bsc_lzp_num_blocks(length) != 1) &&
      (features & LIBBSC_FEATURE_MULTITHREADING)) {
    return bsc_lzp_compress_parallel(input, output, length, hashSize, minLen);
  }

#endif

  return bsc_lzp_compress_serial(input, output, length,
                                 {.hashSize = hashSize, .minLen = minLen});
}

} // namespace

auto bsc_lzp_compress(const unsigned char *input, unsigned char *output,
                      int length, int hashSize, int minLen, int features)
    -> int {
  return bsc_lzp_compress_internal(input, output, length,
                                   {.hashSize = hashSize, .minLen = minLen},
                                   features);
}

auto bsc_lzp_decompress(const unsigned char *input, unsigned char *output,
                        int length, int hashSize, int minLen, int features)
    -> int {
  return bsc_lzp_decompress_internal(input, output, length,
                                     {.hashSize = hashSize, .minLen = minLen},
                                     features);
}
