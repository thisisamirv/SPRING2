// vendor compression/C code — rewrite would break hot paths / ABI

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2024 Ilya Grebnov <ilya.grebnov@gmail.com>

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

#include "qlfc.h"
#include "coder_tables.h"
#include "libbsc.h"
#include "platform.h"
#include "predictor.h"
#include "qlfc_model.h"
#include "rangecoder.h"
#include <bit>
#ifdef LIBBSC_x86_64
#include <immintrin.h>
#elif defined(LIBBSC_AArch64)
#include <arm_neon.h>
#endif
#include <array>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace {

template <typename Vector, typename Element, std::size_t Extent>
INLINE auto load_simd(std::span<Element, Extent> bytes) -> Vector {
  Vector value{};
  std::memcpy(&value, bytes.data(), sizeof(value));
  return value;
}

template <typename Vector, typename Element, std::size_t Extent>
INLINE void store_simd(std::span<Element, Extent> bytes, const Vector &value) {
  std::memcpy(bytes.data(), &value, sizeof(value));
}

template <typename Array, typename Index>
INLINE auto checked_index(Array &values, Index index) -> decltype(auto) {
  std::span const view{values};
  if constexpr (std::is_signed_v<Index>) {
    if (index < 0) {
      throw std::out_of_range("QLFC model index out of range");
    }
  }
  auto const offset = static_cast<std::size_t>(index);
  if (offset >= view.size()) {
    throw std::out_of_range("QLFC model index out of range");
  }
  return view.subspan(offset).front();
}

template <typename Element, typename Index>
INLINE auto checked_pointer_index(Element *values, std::size_t extent,
                                  Index index) -> Element & {
  std::span<Element> view{values, extent};
  return checked_index(view, index);
}

INLINE auto weighted_probability(int char_value, int state_value,
                                 int static_value, int char_weight,
                                 int state_weight, int static_weight) -> int {
  int const weighted = (char_value * char_weight) +
                       (state_value * state_weight) +
                       (static_value * static_weight);
  return weighted >= 0 ? weighted / 32 : -1 - ((-1 - weighted) / 32);
}

INLINE auto highest_set_bit(unsigned int value) -> int {
  return value == 0 ? 0 : static_cast<int>(std::bit_width(value) - 1U);
}

INLINE auto advance_context(int context, int factor, int value, int modulus)
    -> int {
  return ((context * factor) + value) % modulus;
}

constexpr int kAverageRankMultiplier = 124;
constexpr int kAverageRankContribution = 4;
constexpr int kAverageRankDivisor = 128;

} // namespace

/* SPRING2: QLFC-static only (no dynamic CPU dispatch / adaptive / fast). */
#define QLFC_TRANSFORM_FUNCTION_NAME bsc_qlfc_transform
#define QLFC_TRANSFORM_SCAN_FUNCTION_NAME bsc_qlfc_transform_scan
#define QLFC_STATIC_ENCODE_FUNCTION_NAME bsc_qlfc_static_encode
#define QLFC_STATIC_DECODE_FUNCTION_NAME bsc_qlfc_static_decode

namespace {

#ifdef QLFC_TRANSFORM_FUNCTION_NAME

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2 ||                           \
    LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64

INLINE auto
QLFC_TRANSFORM_SCAN_FUNCTION_NAME(std::span<const unsigned char> input,
                                  ptrdiff_t index, unsigned char currentChar)
    -> ptrdiff_t {
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
  __m128i const value = _mm_set1_epi8(static_cast<char>(currentChar));

  while (index >= 16) {
    index -= 16;
    auto const inputBlock = input.subspan(static_cast<std::size_t>(index), 16);
    unsigned int const mask =
        static_cast<unsigned int>(_mm_movemask_epi8(
            _mm_cmpeq_epi8(load_simd<__m128i>(inputBlock), value))) ^
        0xffffU;
    if (mask != 0) {
      return index + static_cast<ptrdiff_t>(highest_set_bit(mask));
    }
  }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
  unsigned long long value = currentChar;
  value |= (value << 8);
  value |= (value << 16);
  value |= (value << 32);

  while (index >= 8) {
    index -= 8;
    auto const inputBlock = input.subspan(static_cast<std::size_t>(index), 8);
    unsigned long long const mask =
        load_simd<unsigned long long>(inputBlock) ^ value;
    if (mask != 0) {
      return index + (bsc_bit_scan_reverse64(mask) / 8);
    }
  }
#endif

  while (index > 0) {
    --index;
    if (input.subspan(static_cast<std::size_t>(index)).front() != currentChar) {
      return index;
    }
  }
  return -1;
}

auto QLFC_TRANSFORM_FUNCTION_NAME(const unsigned char *RESTRICT input,
                                  unsigned char *RESTRICT buffer,
                                  int input_size,
                                  unsigned char *RESTRICT MTFTable)
    -> std::span<unsigned char> {
  std::span<const unsigned char> const inputSpan{
      input, static_cast<std::size_t>(input_size)};
  std::span<unsigned char> const bufferSpan{
      buffer, static_cast<std::size_t>(input_size)};
  std::span<unsigned char, ALPHABET_SIZE> const tableSpan{MTFTable,
                                                          ALPHABET_SIZE};
  alignas(64) std::array<signed char, ALPHABET_SIZE> ranks{};
  alignas(64) std::array<signed char, ALPHABET_SIZE> flags{};
  std::span<signed char, ALPHABET_SIZE> const ranksSpan{ranks};

  for (ptrdiff_t position = 0; position < ALPHABET_SIZE; ++position) {
    ranks.at(position) = static_cast<signed char>(position - 128);
  }
  for (signed char &flag : flags) {
    flag = 0;
  }

  ptrdiff_t position = static_cast<ptrdiff_t>(input_size) - 1;
  ptrdiff_t buffer_offset = input_size;
  signed char nSymbols = 0;

  for (; position >= 0;) {
    unsigned char const currentChar1 =
        inputSpan.subspan(static_cast<std::size_t>(position)).front();
    position =
        QLFC_TRANSFORM_SCAN_FUNCTION_NAME(inputSpan, position, currentChar1);
    if (position < 0) {
      position = 0;
      break;
    }
    unsigned char const currentChar2 =
        inputSpan.subspan(static_cast<std::size_t>(position)).front();
    position =
        QLFC_TRANSFORM_SCAN_FUNCTION_NAME(inputSpan, position, currentChar2);

    signed char const rank1 = ranks.at(currentChar1);
    signed char rank2 = ranks.at(currentChar2);
    rank2 += (rank1 > rank2) ? 1 : 0;

    bufferSpan.subspan(static_cast<std::size_t>(--buffer_offset)).front() =
        rank1 + 128;
    if (flags.at(currentChar1) == 0) {
      flags.at(currentChar1) = 1;
      bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
          nSymbols++;
    }
    bufferSpan.subspan(static_cast<std::size_t>(--buffer_offset)).front() =
        rank2 + 128;
    if (flags.at(currentChar2) == 0) {
      flags.at(currentChar2) = 1;
      bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
          nSymbols++;
    }

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX512BW
    __m512i const rank1_vector = _mm512_set1_epi8(rank1);
    __m512i const rank2_vector = _mm512_set1_epi8(rank2);
    __m512i first_vector;
    __m512i second_vector;

    first_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 0>());
    second_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 1>());
    first_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(first_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                          rank1_vector, first_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(second_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                           rank1_vector, second_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<64 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<64 * 1>(), second_vector);

    first_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 2>());
    second_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 3>());
    first_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(first_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                          rank1_vector, first_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(second_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                           rank1_vector, second_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<64 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<64 * 3>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    __m256i const rank1_vector = _mm256_set1_epi8(rank1);
    __m256i const rank2_vector = _mm256_set1_epi8(rank2);
    __m256i first_vector;
    __m256i second_vector;

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 0>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 1>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 1>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 2>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 3>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 3>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 4>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 5>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 5>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 6>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 7>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 7>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
    __m128i const rank1_vector = _mm_set1_epi8(rank1);
    __m128i const rank2_vector = _mm_set1_epi8(rank2);
    __m128i first_vector;
    __m128i second_vector;

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 0>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 1>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 1>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 2>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 3>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 3>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 4>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 5>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 5>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 6>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 7>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 7>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 8>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 9>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 8>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 9>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 10>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 11>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 10>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 11>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 12>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 13>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 12>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 13>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 14>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 15>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 14>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 15>(), second_vector);
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    int8x16_t rank1_vector = vdupq_n_s8(rank1),
              rank2_vector = vdupq_n_s8(rank2), first_vector, second_vector;

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 0>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 1>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 1>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 2>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 3>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 3>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 4>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 5>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 5>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 6>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 7>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 7>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 8>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 9>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 8>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 9>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 10>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 11>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 10>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 11>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 12>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 13>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 12>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 13>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 14>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 15>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 14>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 15>(), second_vector);
#else
    for (int t = 0; t < 256; ++t) {
      ranks.at(t) -= (rank1 > ranks.at(t) ? (signed char)-1 : (signed char)0) +
                     (rank2 > ranks.at(t) ? (signed char)-1 : (signed char)0);
    }
#endif

    ranks.at(currentChar1) = -127;
    ranks.at(currentChar2) = -128;
  }

  if (position >= 0) {
    unsigned char const currentChar = inputSpan.front();
    signed char const rank = ranks.at(currentChar);

    --buffer_offset;
    bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
        static_cast<unsigned char>(static_cast<int>(rank) + 128);
    if (flags.at(currentChar) == 0) {
      flags.at(currentChar) = 1;
      bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
          static_cast<unsigned char>(nSymbols++);
    }

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX512BW
    __m512i const rank_vector = _mm512_set1_epi8(rank);
    __m512i first_vector;
    __m512i second_vector;

    first_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 0>());
    second_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 1>());
    first_vector = _mm512_sub_epi8(
        first_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        second_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<64 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<64 * 1>(), second_vector);

    first_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 2>());
    second_vector = load_simd<__m512i>(ranksSpan.subspan<64 * 3>());
    first_vector = _mm512_sub_epi8(
        first_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        second_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<64 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<64 * 3>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    __m256i const rank_vector = _mm256_set1_epi8(rank);
    __m256i first_vector;
    __m256i second_vector;

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 0>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 1>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 1>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 2>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 3>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 3>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 4>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 5>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 5>(), second_vector);

    first_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 6>());
    second_vector = load_simd<__m256i>(ranksSpan.subspan<32 * 7>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<32 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<32 * 7>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
    __m128i const rank_vector = _mm_set1_epi8(rank);
    __m128i first_vector;
    __m128i second_vector;

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 0>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 1>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 1>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 2>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 3>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 3>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 4>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 5>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 5>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 6>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 7>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 7>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 8>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 9>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 8>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 9>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 10>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 11>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 10>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 11>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 12>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 13>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 12>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 13>(), second_vector);

    first_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 14>());
    second_vector = load_simd<__m128i>(ranksSpan.subspan<16 * 15>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<16 * 14>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 15>(), second_vector);
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    int8x16_t rank_vector = vdupq_n_s8(rank), first_vector, second_vector;

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 0>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 1>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 0>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 1>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 2>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 3>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 2>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 3>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 4>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 5>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 4>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 5>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 6>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 7>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 6>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 7>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 8>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 9>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 8>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 9>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 10>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 11>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 10>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 11>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 12>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 13>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 12>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 13>(), second_vector);

    first_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 14>());
    second_vector = load_simd<int8x16_t>(ranksSpan.subspan<16 * 15>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<16 * 14>(), first_vector);
    store_simd(ranksSpan.subspan<16 * 15>(), second_vector);
#else
    for (int t = 0; t < 256; ++t) {
      ranks.at(t) -= (ranks.at(t) < rank ? -1 : 0);
    }
#endif

    ranks.at(currentChar) = -128;
  }

  bufferSpan.back() = 1;

  for (ptrdiff_t position = 0; position < ALPHABET_SIZE; ++position) {
    checked_index(tableSpan,
                  static_cast<std::size_t>(ranks.at(position) + 128)) =
        static_cast<unsigned char>(position);
  }
  for (ptrdiff_t position = 1; position < ALPHABET_SIZE; ++position) {
    if (flags.at(checked_index(tableSpan,
                               static_cast<std::size_t>(position))) == 0) {
      checked_index(tableSpan, static_cast<std::size_t>(position)) =
          checked_index(tableSpan, static_cast<std::size_t>(position - 1));
      break;
    }
  }

  return bufferSpan.subspan(static_cast<std::size_t>(buffer_offset));
}

#else

std::span<unsigned char>
QLFC_TRANSFORM_FUNCTION_NAME(const unsigned char *RESTRICT input,
                             unsigned char *RESTRICT buffer, int n,
                             unsigned char *RESTRICT MTFTable) {
  std::span<const unsigned char> const inputSpan{input,
                                                 static_cast<std::size_t>(n)};
  std::span<unsigned char> const bufferSpan{buffer,
                                            static_cast<std::size_t>(n)};
  std::span<unsigned char, ALPHABET_SIZE> const tableSpan{MTFTable,
                                                          ALPHABET_SIZE};
  std::array<unsigned char, ALPHABET_SIZE> Flag{};

  for (int i = 0; i < ALPHABET_SIZE; ++i)
    Flag.at(i) = 0;
  for (int i = 0; i < ALPHABET_SIZE; ++i) {
    checked_index(tableSpan, static_cast<std::size_t>(i)) =
        static_cast<unsigned char>(i);
  }

  if (inputSpan.back() == 0) {
    checked_index(tableSpan, 0) = 1;
    checked_index(tableSpan, 1) = 0;
  }

  int index = n, nSymbols = 0;
  for (int i = n - 1; i >= 0;) {
    unsigned char currentChar =
        inputSpan.subspan(static_cast<std::size_t>(i--)).front();
    while ((i >= 0) &&
           (inputSpan.subspan(static_cast<std::size_t>(i)).front() ==
            currentChar)) {
      --i;
    }

    unsigned char previousChar = tableSpan.front();
    unsigned char rank = 1;
    tableSpan.front() = currentChar;
    while (true) {
      unsigned char temporaryChar0 = checked_index(tableSpan, rank);
      checked_index(tableSpan, rank) = previousChar;
      if (temporaryChar0 == currentChar) {
        rank += 0;
        break;
      }

      unsigned char temporaryChar1 = checked_index(tableSpan, rank + 1);
      checked_index(tableSpan, rank + 1) = temporaryChar0;
      if (temporaryChar1 == currentChar) {
        rank += 1;
        break;
      }

      unsigned char temporaryChar2 = checked_index(tableSpan, rank + 2);
      checked_index(tableSpan, rank + 2) = temporaryChar1;
      if (temporaryChar2 == currentChar) {
        rank += 2;
        break;
      }

      unsigned char temporaryChar3 = checked_index(tableSpan, rank + 3);
      checked_index(tableSpan, rank + 3) = temporaryChar2;
      if (temporaryChar3 == currentChar) {
        rank += 3;
        break;
      }

      rank += 4;
      previousChar = temporaryChar3;
    }

    if (Flag.at(currentChar) == 0) {
      Flag.at(currentChar) = 1;
      rank = nSymbols++;
    }

    --index;
    bufferSpan.subspan(static_cast<std::size_t>(index)).front() = rank;
  }

  bufferSpan.back() = 1;

  for (int rank = 1; rank < ALPHABET_SIZE; ++rank) {
    if (Flag.at(checked_index(tableSpan, static_cast<std::size_t>(rank))) ==
        0) {
      checked_index(tableSpan, static_cast<std::size_t>(rank)) =
          checked_index(tableSpan, static_cast<std::size_t>(rank - 1));
      break;
    }
  }

  return bufferSpan.subspan(static_cast<std::size_t>(index));
}

#endif

#endif

#ifdef QLFC_STATIC_ENCODE_FUNCTION_NAME

struct QlfcAdaptiveState {
  int contextRank0;
  int contextRank4;
  int contextRun;
  int maxRank;
  int avgRank;
};

struct QlfcRankSymbol {
  int currentChar;
  int rank;
};

struct QlfcRunSymbol {
  int currentChar;
  int rank;
  int runSize;
};

auto encode_rank_code(RangeCoder &coder, QlfcStatisticalModel1 *model,
                      QlfcRankSymbol symbol,
                      const QlfcAdaptiveState &encoderState,
                      std::array<unsigned char, ALPHABET_SIZE> &rankHistory)
    -> void {
  int const currentChar = symbol.currentChar;
  int const rank = symbol.rank;
  int const avgRank = encoderState.avgRank;
  int const maxRank = encoderState.maxRank;
  int const contextRank4 = encoderState.contextRank4;
  int const contextRun = encoderState.contextRun;
  int const history = rankHistory.at(currentChar);
  int const state = model_rank_state(contextRank4, contextRun, history);

  short *RESTRICT statePredictor =
      &checked_index(model->Rank.StateModel, state);
  short *RESTRICT charPredictor =
      &checked_index(model->Rank.CharModel, currentChar);
  short *RESTRICT staticPredictor = &model->Rank.StaticModel;

  if (avgRank < 32) {
    if (rank == 1) {
      rankHistory.at(currentChar) = 0;

      int const probability = weighted_probability(
          *charPredictor, *statePredictor, *staticPredictor, F_RANK_TM_LR0,
          F_RANK_TM_LR1, F_RANK_TM_LR2);

      ProbabilityCounter::UpdateBit0(*statePredictor, F_RANK_TS_TH0,
                                     F_RANK_TS_AR0);
      ProbabilityCounter::UpdateBit0(*charPredictor, F_RANK_TC_TH0,
                                     F_RANK_TC_AR0);
      ProbabilityCounter::UpdateBit0(*staticPredictor, F_RANK_TP_TH0,
                                     F_RANK_TP_AR0);

      coder.EncodeBit0(probability);
    } else {
      {
        int const probability = weighted_probability(
            *charPredictor, *statePredictor, *staticPredictor, F_RANK_TM_LR0,
            F_RANK_TM_LR1, F_RANK_TM_LR2);

        ProbabilityCounter::UpdateBit1(*statePredictor, F_RANK_TS_TH1,
                                       F_RANK_TS_AR1);
        ProbabilityCounter::UpdateBit1(*charPredictor, F_RANK_TC_TH1,
                                       F_RANK_TC_AR1);
        ProbabilityCounter::UpdateBit1(*staticPredictor, F_RANK_TP_TH1,
                                       F_RANK_TP_AR1);

        coder.EncodeBit1(probability);
      }

      int const bitRankSize = highest_set_bit(static_cast<unsigned int>(rank));
      rankHistory.at(currentChar) = bitRankSize;

      statePredictor =
          std::span{checked_index(model->Rank.Exponent.StateModel, state)}
              .data();
      charPredictor =
          std::span{checked_index(model->Rank.Exponent.CharModel, currentChar)}
              .data();
      staticPredictor = &checked_index(model->Rank.Exponent.StaticModel, 0);

      for (int bit = 1; bit < bitRankSize; ++bit,
               statePredictor = std::next(statePredictor),
               charPredictor = std::next(charPredictor),
               staticPredictor = std::next(staticPredictor)) {
        int const probability = weighted_probability(
            *charPredictor, *statePredictor, *staticPredictor, F_RANK_EM_LR0,
            F_RANK_EM_LR1, F_RANK_EM_LR2);

        ProbabilityCounter::UpdateBit1(*statePredictor, F_RANK_ES_TH1,
                                       F_RANK_ES_AR1);
        ProbabilityCounter::UpdateBit1(*charPredictor, F_RANK_EC_TH1,
                                       F_RANK_EC_AR1);
        ProbabilityCounter::UpdateBit1(*staticPredictor, F_RANK_EP_TH1,
                                       F_RANK_EP_AR1);

        coder.EncodeBit1(probability);
      }
      if (bitRankSize < maxRank) {
        int const probability = weighted_probability(
            *charPredictor, *statePredictor, *staticPredictor, F_RANK_EM_LR0,
            F_RANK_EM_LR1, F_RANK_EM_LR2);

        ProbabilityCounter::UpdateBit0(*statePredictor, F_RANK_ES_TH0,
                                       F_RANK_ES_AR0);
        ProbabilityCounter::UpdateBit0(*charPredictor, F_RANK_EC_TH0,
                                       F_RANK_EC_AR0);
        ProbabilityCounter::UpdateBit0(*staticPredictor, F_RANK_EP_TH0,
                                       F_RANK_EP_AR0);

        coder.EncodeBit0(probability);
      }

      statePredictor =
          std::span{
              checked_index(
                  checked_index(model->Rank.Mantissa, bitRankSize).StateModel,
                  state)}
              .data();
      charPredictor =
          std::span{
              checked_index(
                  checked_index(model->Rank.Mantissa, bitRankSize).CharModel,
                  currentChar)}
              .data();
      staticPredictor =
          std::span{
              checked_index(model->Rank.Mantissa, bitRankSize).StaticModel}
              .data();

      for (int context = 1, bit = bitRankSize - 1; bit >= 0; --bit) {
        int const probability = weighted_probability(
            checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
            checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
            checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
            F_RANK_MM_LR0, F_RANK_MM_LR1, F_RANK_MM_LR2);

        unsigned int const bit_value = (static_cast<unsigned int>(rank) >>
                                        static_cast<unsigned int>(bit)) &
                                       1U;
        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
            F_RANK_MS_TH0, F_RANK_MS_AR0, F_RANK_MS_TH1, F_RANK_MS_AR1);
        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
            F_RANK_MC_TH0, F_RANK_MC_AR0, F_RANK_MC_TH1, F_RANK_MC_AR1);
        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
            F_RANK_MP_TH0, F_RANK_MP_AR0, F_RANK_MP_TH1, F_RANK_MP_AR1);

        context += context + static_cast<int>(bit_value);
        coder.EncodeBit(bit_value, probability);
      }
    }
  } else {
    rankHistory.at(currentChar) = static_cast<unsigned char>(
        highest_set_bit(static_cast<unsigned int>(rank)));

    statePredictor =
        std::span{checked_index(model->Rank.Escape.StateModel, state)}.data();
    charPredictor =
        std::span{checked_index(model->Rank.Escape.CharModel, currentChar)}
            .data();
    staticPredictor = &model->Rank.Escape.StaticModel[0];

    for (int context = 1, bit = maxRank; bit >= 0; --bit) {
      int const probability = weighted_probability(
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RANK_PM_LR0, F_RANK_PM_LR1, F_RANK_PM_LR2);

      unsigned int const bit_value =
          (static_cast<unsigned int>(rank) >> static_cast<unsigned int>(bit)) &
          1U;
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          F_RANK_PS_TH0, F_RANK_PS_AR0, F_RANK_PS_TH1, F_RANK_PS_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          F_RANK_PC_TH0, F_RANK_PC_AR0, F_RANK_PC_TH1, F_RANK_PC_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RANK_PP_TH0, F_RANK_PP_AR0, F_RANK_PP_TH1, F_RANK_PP_AR1);

      context += context + static_cast<int>(bit_value);
      coder.EncodeBit(bit_value, probability);
    }
  }
}

auto encode_run_code(RangeCoder &coder, QlfcStatisticalModel1 *model,
                     QlfcRunSymbol symbol, QlfcAdaptiveState &encoderState,
                     std::array<unsigned char, ALPHABET_SIZE> &runHistory)
    -> void {
  int const currentChar = symbol.currentChar;
  int rank = symbol.rank;
  int const runSize = symbol.runSize;
  int &avgRank = encoderState.avgRank;
  int &contextRank0 = encoderState.contextRank0;
  int &contextRank4 = encoderState.contextRank4;
  int &contextRun = encoderState.contextRun;
  avgRank =
      ((avgRank * kAverageRankMultiplier) + (rank * kAverageRankContribution)) /
      kAverageRankDivisor;
  rank = rank - 1;
  int const history = runHistory.at(currentChar);
  int const state = model_run_state(contextRank0, contextRun, rank, history);
  short *RESTRICT statePredictor = nullptr;
  short *RESTRICT charPredictor = nullptr;
  short *RESTRICT staticPredictor = nullptr;
  statePredictor = &checked_index(model->Run.StateModel, state);
  charPredictor = &checked_index(model->Run.CharModel, currentChar);
  staticPredictor = &model->Run.StaticModel;

  if (runSize == 1) {
    runHistory.at(currentChar) = (runHistory.at(currentChar) + 2) / 4;

    int const probability =
        weighted_probability(*charPredictor, *statePredictor, *staticPredictor,
                             F_RUN_TM_LR0, F_RUN_TM_LR1, F_RUN_TM_LR2);

    ProbabilityCounter::UpdateBit0(*statePredictor, F_RUN_TS_TH0, F_RUN_TS_AR0);
    ProbabilityCounter::UpdateBit0(*charPredictor, F_RUN_TC_TH0, F_RUN_TC_AR0);
    ProbabilityCounter::UpdateBit0(*staticPredictor, F_RUN_TP_TH0,
                                   F_RUN_TP_AR0);

    coder.EncodeBit0(probability);
  } else {
    {
      int const probability = weighted_probability(
          *charPredictor, *statePredictor, *staticPredictor, F_RUN_TM_LR0,
          F_RUN_TM_LR1, F_RUN_TM_LR2);

      ProbabilityCounter::UpdateBit1(*statePredictor, F_RUN_TS_TH1,
                                     F_RUN_TS_AR1);
      ProbabilityCounter::UpdateBit1(*charPredictor, F_RUN_TC_TH1,
                                     F_RUN_TC_AR1);
      ProbabilityCounter::UpdateBit1(*staticPredictor, F_RUN_TP_TH1,
                                     F_RUN_TP_AR1);

      coder.EncodeBit1(probability);
    }

    int const bitRunSize = highest_set_bit(static_cast<unsigned int>(runSize));
    runHistory.at(currentChar) =
        (runHistory.at(currentChar) + (3 * bitRunSize) + 3) / 4;

    statePredictor =
        std::span{checked_index(model->Run.Exponent.StateModel, state)}.data();
    charPredictor =
        std::span{checked_index(model->Run.Exponent.CharModel, currentChar)}
            .data();
    staticPredictor = &checked_index(model->Run.Exponent.StaticModel, 0);

    for (int bit = 1; bit < bitRunSize; ++bit,
             statePredictor = std::next(statePredictor),
             charPredictor = std::next(charPredictor),
             staticPredictor = std::next(staticPredictor)) {
      int const probability = weighted_probability(
          *charPredictor, *statePredictor, *staticPredictor, F_RUN_EM_LR0,
          F_RUN_EM_LR1, F_RUN_EM_LR2);

      ProbabilityCounter::UpdateBit1(*statePredictor, F_RUN_ES_TH1,
                                     F_RUN_ES_AR1);
      ProbabilityCounter::UpdateBit1(*charPredictor, F_RUN_EC_TH1,
                                     F_RUN_EC_AR1);
      ProbabilityCounter::UpdateBit1(*staticPredictor, F_RUN_EP_TH1,
                                     F_RUN_EP_AR1);

      coder.EncodeBit1(probability);
    }
    {
      int const probability = weighted_probability(
          *charPredictor, *statePredictor, *staticPredictor, F_RUN_EM_LR0,
          F_RUN_EM_LR1, F_RUN_EM_LR2);

      ProbabilityCounter::UpdateBit0(*statePredictor, F_RUN_ES_TH0,
                                     F_RUN_ES_AR0);
      ProbabilityCounter::UpdateBit0(*charPredictor, F_RUN_EC_TH0,
                                     F_RUN_EC_AR0);
      ProbabilityCounter::UpdateBit0(*staticPredictor, F_RUN_EP_TH0,
                                     F_RUN_EP_AR0);

      coder.EncodeBit0(probability);
    }

    statePredictor =
        std::span{checked_index(
                      checked_index(model->Run.Mantissa, bitRunSize).StateModel,
                      state)}
            .data();
    charPredictor =
        std::span{checked_index(
                      checked_index(model->Run.Mantissa, bitRunSize).CharModel,
                      currentChar)}
            .data();
    staticPredictor =
        std::span{checked_index(model->Run.Mantissa, bitRunSize).StaticModel}
            .data();

    for (int context = 1, bit = bitRunSize - 1; bit >= 0; --bit) {
      int const probability = weighted_probability(
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RUN_MM_LR0, F_RUN_MM_LR1, F_RUN_MM_LR2);

      unsigned int const bit_value = (static_cast<unsigned int>(runSize) >>
                                      static_cast<unsigned int>(bit)) &
                                     1U;
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          F_RUN_MS_TH0, F_RUN_MS_AR0, F_RUN_MS_TH1, F_RUN_MS_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          F_RUN_MC_TH0, F_RUN_MC_AR0, F_RUN_MC_TH1, F_RUN_MC_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RUN_MP_TH0, F_RUN_MP_AR0, F_RUN_MP_TH1, F_RUN_MP_AR1);

      int const next_context_value =
          context + context + static_cast<int>(bit_value);
      context++;
      if (bitRunSize <= 5) {
        context = next_context_value;
      }
      coder.EncodeBit(bit_value, probability);
    }
  }

  contextRank0 = advance_context(contextRank0, 2, rank == 0 ? 1 : 0, 8);
  contextRank4 = advance_context(contextRank4, 4, rank < 3 ? rank : 3, 256);
  contextRun = advance_context(contextRun, 2, runSize < 3 ? 1 : 0, 16);
}

auto encode_mtf_header(RangeCoder &coder,
                       const std::array<unsigned char, ALPHABET_SIZE> &MTFTable)
    -> int {
  int maxRank = 7;
  std::array<unsigned char, ALPHABET_SIZE> usedChar{};
  for (unsigned char &used_char : usedChar) {
    used_char = 0;
  }

  int prevChar = -1;
  for (int rank = 0; rank < ALPHABET_SIZE; ++rank) {
    int const currentChar = MTFTable.at(rank);

    for (int bit = 7; bit >= 0; --bit) {
      bool bit0 = false;
      bool bit1 = false;

      for (int c = 0; c < ALPHABET_SIZE; ++c) {
        if (c == prevChar || usedChar.at(c) == 0) {
          if ((static_cast<unsigned int>(currentChar) >>
               static_cast<unsigned int>(bit + 1)) ==
              (static_cast<unsigned int>(c) >>
               static_cast<unsigned int>(bit + 1))) {
            if ((static_cast<unsigned int>(c) &
                 (1U << static_cast<unsigned int>(bit))) != 0U) {
              bit1 = true;
            } else {
              bit0 = true;
            }
            if (bit0 && bit1) {
              break;
            }
          }
        }
      }

      if (bit0 && bit1) {
        coder.EncodeBit(static_cast<unsigned int>(
            (static_cast<unsigned int>(currentChar) &
             (1U << static_cast<unsigned int>(bit))) != 0U));
      }
    }

    if (currentChar == prevChar) {
      maxRank =
          (rank > 1) ? highest_set_bit(static_cast<unsigned int>(rank - 1)) : 0;
      break;
    }

    prevChar = currentChar;
    usedChar.at(currentChar) = 1;
  }

  return maxRank;
}

auto QLFC_STATIC_ENCODE_FUNCTION_NAME(const unsigned char *input, int inputSize,
                                      unsigned char *output, int outputSize,
                                      unsigned char *buffer,
                                      QlfcStatisticalModel1 *model) -> int {
  std::array<unsigned char, ALPHABET_SIZE> MTFTable{};

  bsc_qlfc_init_model(model);

  int contextRank0 = 0;
  int contextRank4 = 0;
  int contextRun = 0;
  int avgRank = 0;

  std::array<unsigned char, ALPHABET_SIZE> rankHistory{};
  std::array<unsigned char, ALPHABET_SIZE> runHistory{};
  for (int i = 0; i < ALPHABET_SIZE; ++i) {
    rankHistory.at(i) = runHistory.at(i) = 0;
  }

  std::span<unsigned char> const rankArray =
      bsc_qlfc_transform(input, buffer, inputSize, MTFTable.data());
  std::span<const unsigned char> const inputSpan{
      input, static_cast<std::size_t>(inputSize)};

  RangeCoder coder{};

  coder.InitEncoder(output, outputSize);
  coder.EncodeWord(static_cast<unsigned int>(inputSize));

  int const maxRank = encode_mtf_header(coder, MTFTable);

  std::size_t inputOffset = 0;
  std::size_t rankOffset = 0;
  for (; rankOffset < rankArray.size();) {
    if (coder.CheckEOB()) {
      return LIBBSC_NOT_COMPRESSIBLE;
    }

    int const currentChar = inputSpan.subspan(inputOffset).front();
    int runSize = 0;
    {
      std::size_t const inputStart = inputOffset;
      ++inputOffset;

      if (rankArray.size() - rankOffset > 16) {
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
        __m128i const value = _mm_set1_epi8(
            static_cast<char>(static_cast<unsigned char>(currentChar)));

        while (true) {
          auto const inputBlock = inputSpan.subspan(inputOffset, 16);
          unsigned int const mask =
              static_cast<unsigned int>(_mm_movemask_epi8(
                  _mm_cmpeq_epi8(load_simd<__m128i>(inputBlock), value))) ^
              0xffffU;
          if (mask != 0) {
            inputOffset += bsc_bit_scan_forward(mask);
            break;
          }

          inputOffset += 16;
        }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
        unsigned long long value = currentChar;
        value |= (value << 8);
        value |= (value << 16);
        value |= (value << 32);

        while (true) {
          auto const inputBlock = inputSpan.subspan(inputOffset, 8);
          unsigned long long const mask =
              load_simd<unsigned long long>(inputBlock) ^ value;
          if (mask != 0) {
            inputOffset += bsc_bit_scan_forward64(mask) / 8;
            break;
          }

          inputOffset += 8;
        }
#else
        while (inputSpan.subspan(inputOffset).front() == currentChar) {
          ++inputOffset;
        }
#endif
      } else {
        while ((inputOffset < inputSpan.size()) &&
               std::cmp_equal(inputSpan.subspan(inputOffset).front(),
                              currentChar)) {
          ++inputOffset;
        }
      }

      runSize = static_cast<int>(inputOffset - inputStart);
    }

    int const rank = rankArray.subspan(rankOffset++).front();
    QlfcAdaptiveState encoder_state{
        .contextRank0 = contextRank0,
        .contextRank4 = contextRank4,
        .contextRun = contextRun,
        .maxRank = maxRank,
        .avgRank = avgRank,
    };
    encode_rank_code(coder, model, {.currentChar = currentChar, .rank = rank},
                     encoder_state, rankHistory);

    encode_run_code(coder, model,
                    {
                        .currentChar = currentChar,
                        .rank = rank,
                        .runSize = runSize,
                    },
                    encoder_state, runHistory);
    avgRank = encoder_state.avgRank;
    contextRank0 = encoder_state.contextRank0;
    contextRank4 = encoder_state.contextRank4;
    contextRun = encoder_state.contextRun;
  }

  return coder.FinishEncoder();
}

#endif

#if defined(QLFC_STATIC_DECODE_FUNCTION_NAME) &&                               \
    (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE41 ||                         \
     LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64)

alignas(
    64) constexpr std::array<std::array<unsigned char, 16>, 16> rank16_shuffle =
    []() constexpr {
      std::array<std::array<unsigned char, 16>, 16> rows{};
      for (std::size_t shift = 0; shift < rows.size(); ++shift) {
        for (std::size_t index = 0; index < rows.at(shift).size(); ++index) {
          std::size_t value = index;
          if (index < shift) {
            value = index + 1;
          } else if (index == shift) {
            value = 0;
          }
          rows.at(shift).at(index) = static_cast<unsigned char>(value);
        }
      }
      return rows;
    }();

#endif

#ifdef QLFC_STATIC_DECODE_FUNCTION_NAME

auto decode_mtf_header(RangeCoder &coder,
                       std::array<unsigned char, ALPHABET_SIZE> &MTFTable)
    -> int {
  int maxRank = 7;
  std::array<unsigned char, ALPHABET_SIZE> usedChar{};
  for (unsigned char &used_char : usedChar) {
    used_char = 0;
  }

  int prevChar = -1;
  for (int rank = 0; rank < ALPHABET_SIZE; ++rank) {
    int currentChar = 0;

    for (int bit = 7; bit >= 0; --bit) {
      bool bit0 = false;
      bool bit1 = false;

      for (int c = 0; c < ALPHABET_SIZE; ++c) {
        if (c == prevChar || usedChar.at(c) == 0) {
          if (static_cast<unsigned int>(currentChar) ==
              (static_cast<unsigned int>(c) >>
               static_cast<unsigned int>(bit + 1))) {
            if ((static_cast<unsigned int>(c) &
                 (1U << static_cast<unsigned int>(bit))) != 0U) {
              bit1 = true;
            } else {
              bit0 = true;
            }
            if (bit0 && bit1) {
              break;
            }
          }
        }
      }

      if (bit0 && bit1) {
        currentChar += currentChar + static_cast<int>(coder.DecodeBit());
      } else {
        if (bit0) {
          currentChar += currentChar + 0;
        }
        if (bit1) {
          currentChar += currentChar + 1;
        }
      }
    }

    MTFTable.at(rank) = currentChar;

    if (currentChar == prevChar) {
      maxRank =
          (rank > 1) ? highest_set_bit(static_cast<unsigned int>(rank - 1)) : 0;
      break;
    }

    prevChar = currentChar;
    usedChar.at(currentChar) = 1;
  }

  return maxRank;
}

auto decode_rank_code(RangeCoder &coder, QlfcStatisticalModel1 *model,
                      int currentChar, const QlfcAdaptiveState &decoderState,
                      std::array<unsigned char, ALPHABET_SIZE> &rankHistory)
    -> int {
  int const contextRank4 = decoderState.contextRank4;
  int const contextRun = decoderState.contextRun;
  int const avgRank = decoderState.avgRank;
  int const maxRank = decoderState.maxRank;
  int const history = rankHistory.at(currentChar);
  int const state = model_rank_state(contextRank4, contextRun, history);

  short *RESTRICT statePredictor =
      &checked_index(model->Rank.StateModel, state);
  short *RESTRICT charPredictor =
      &checked_index(model->Rank.CharModel, currentChar);
  short *RESTRICT staticPredictor = &model->Rank.StaticModel;

  int rank = 1;
  if (avgRank < 32) {
    if (coder.DecodeBit(weighted_probability(
            *charPredictor, *statePredictor, *staticPredictor, F_RANK_TM_LR0,
            F_RANK_TM_LR1, F_RANK_TM_LR2)) != 0) {
      ProbabilityCounter::UpdateBit1(*statePredictor, F_RANK_TS_TH1,
                                     F_RANK_TS_AR1);
      ProbabilityCounter::UpdateBit1(*charPredictor, F_RANK_TC_TH1,
                                     F_RANK_TC_AR1);
      ProbabilityCounter::UpdateBit1(*staticPredictor, F_RANK_TP_TH1,
                                     F_RANK_TP_AR1);

      statePredictor =
          std::span{checked_index(model->Rank.Exponent.StateModel, state)}
              .data();
      charPredictor =
          std::span{checked_index(model->Rank.Exponent.CharModel, currentChar)}
              .data();
      staticPredictor = &checked_index(model->Rank.Exponent.StaticModel, 0);

      int bitRankSize = 1;
      while (true) {
        if (bitRankSize == maxRank) {
          break;
        }
        if (coder.DecodeBit(weighted_probability(
                *charPredictor, *statePredictor, *staticPredictor,
                F_RANK_EM_LR0, F_RANK_EM_LR1, F_RANK_EM_LR2)) != 0) {
          ProbabilityCounter::UpdateBit1(*statePredictor, F_RANK_ES_TH1,
                                         F_RANK_ES_AR1);
          statePredictor = std::next(statePredictor);
          ProbabilityCounter::UpdateBit1(*charPredictor, F_RANK_EC_TH1,
                                         F_RANK_EC_AR1);
          charPredictor = std::next(charPredictor);
          ProbabilityCounter::UpdateBit1(*staticPredictor, F_RANK_EP_TH1,
                                         F_RANK_EP_AR1);
          staticPredictor = std::next(staticPredictor);
          bitRankSize++;
        } else {
          ProbabilityCounter::UpdateBit0(*statePredictor, F_RANK_ES_TH0,
                                         F_RANK_ES_AR0);
          ProbabilityCounter::UpdateBit0(*charPredictor, F_RANK_EC_TH0,
                                         F_RANK_EC_AR0);
          ProbabilityCounter::UpdateBit0(*staticPredictor, F_RANK_EP_TH0,
                                         F_RANK_EP_AR0);
          break;
        }
      }

      rankHistory.at(currentChar) = bitRankSize;

      statePredictor =
          std::span{
              checked_index(
                  checked_index(model->Rank.Mantissa, bitRankSize).StateModel,
                  state)}
              .data();
      charPredictor =
          std::span{
              checked_index(
                  checked_index(model->Rank.Mantissa, bitRankSize).CharModel,
                  currentChar)}
              .data();
      staticPredictor =
          std::span{
              checked_index(model->Rank.Mantissa, bitRankSize).StaticModel}
              .data();

      for (int bit = bitRankSize - 1; bit >= 0; --bit) {
        auto const bit_value =
            static_cast<unsigned int>(coder.DecodeBit(weighted_probability(
                checked_pointer_index(charPredictor, ALPHABET_SIZE, rank),
                checked_pointer_index(statePredictor, ALPHABET_SIZE, rank),
                checked_pointer_index(staticPredictor, ALPHABET_SIZE, rank),
                F_RANK_MM_LR0, F_RANK_MM_LR1, F_RANK_MM_LR2)));

        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(statePredictor, ALPHABET_SIZE, rank),
            F_RANK_MS_TH0, F_RANK_MS_AR0, F_RANK_MS_TH1, F_RANK_MS_AR1);
        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(charPredictor, ALPHABET_SIZE, rank),
            F_RANK_MC_TH0, F_RANK_MC_AR0, F_RANK_MC_TH1, F_RANK_MC_AR1);
        ProbabilityCounter::UpdateBit(
            bit_value,
            checked_pointer_index(staticPredictor, ALPHABET_SIZE, rank),
            F_RANK_MP_TH0, F_RANK_MP_AR0, F_RANK_MP_TH1, F_RANK_MP_AR1);

        rank += rank + static_cast<int>(bit_value);
      }
    } else {
      rankHistory.at(currentChar) = 0;
      ProbabilityCounter::UpdateBit0(*statePredictor, F_RANK_TS_TH0,
                                     F_RANK_TS_AR0);
      ProbabilityCounter::UpdateBit0(*charPredictor, F_RANK_TC_TH0,
                                     F_RANK_TC_AR0);
      ProbabilityCounter::UpdateBit0(*staticPredictor, F_RANK_TP_TH0,
                                     F_RANK_TP_AR0);
    }
  } else {
    statePredictor =
        std::span{checked_index(model->Rank.Escape.StateModel, state)}.data();
    charPredictor =
        std::span{checked_index(model->Rank.Escape.CharModel, currentChar)}
            .data();
    staticPredictor = &checked_index(model->Rank.Escape.StaticModel, 0);

    rank = 0;
    for (int context = 1, bit = maxRank; bit >= 0; --bit) {
      auto const bit_value =
          static_cast<unsigned int>(coder.DecodeBit(weighted_probability(
              checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
              checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
              checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
              F_RANK_PM_LR0, F_RANK_PM_LR1, F_RANK_PM_LR2)));

      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          F_RANK_PS_TH0, F_RANK_PS_AR0, F_RANK_PS_TH1, F_RANK_PS_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          F_RANK_PC_TH0, F_RANK_PC_AR0, F_RANK_PC_TH1, F_RANK_PC_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RANK_PP_TH0, F_RANK_PP_AR0, F_RANK_PP_TH1, F_RANK_PP_AR1);

      context += context + static_cast<int>(bit_value);
      rank += rank + static_cast<int>(bit_value);
    }

    rankHistory.at(currentChar) = static_cast<unsigned char>(
        highest_set_bit(static_cast<unsigned int>(rank)));
  }

  return rank;
}

struct QlfcDecodedSymbol {
  int currentChar;
  int rank;
};

struct QlfcOutputCursor {
  unsigned char *output;
  int size;
  int index;
};

auto update_mtf_table(std::array<unsigned char, ALPHABET_SIZE> &MTFTable,
                      QlfcDecodedSymbol symbol) -> void {
  int const currentChar = symbol.currentChar;
  int const rank = symbol.rank;
  std::span<unsigned char, ALPHABET_SIZE> const MTFTableSpan{MTFTable};

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE41
  std::size_t const rankBlock =
      static_cast<std::size_t>(rank) & ~std::size_t{15};
  auto const tableBlock = MTFTableSpan.subspan(rankBlock);
  auto vector_value = load_simd<__m128i>(tableBlock);
  std::size_t const shuffleIndex =
      static_cast<std::size_t>(rank) & std::size_t{15};
  std::span<const unsigned char, 16> const shuffleRow{
      rank16_shuffle.at(shuffleIndex)};
  store_simd(tableBlock,
             _mm_shuffle_epi8(_mm_insert_epi8(vector_value, currentChar, 0),
                              load_simd<__m128i>(shuffleRow)));

  for (std::size_t offset = rankBlock; offset >= 16; offset -= 16) {
    auto const previousBlock = MTFTableSpan.subspan(offset - 16);
    auto const previous_vector = load_simd<__m128i>(previousBlock);
    store_simd(previousBlock,
               _mm_alignr_epi8(vector_value, previous_vector, 1));
    vector_value = previous_vector;
  }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
  std::size_t const rankBlock =
      static_cast<std::size_t>(rank) & ~std::size_t{15};
  auto const tableBlock = MTFTableSpan.subspan(rankBlock);
  uint8x16_t vector_value = load_simd<uint8x16_t>(tableBlock);
  std::size_t const shuffleIndex =
      static_cast<std::size_t>(rank) & std::size_t{15};
  std::span<const unsigned char, 16> const shuffleRow{
      rank16_shuffle.at(shuffleIndex)};
  store_simd(tableBlock,
             vqtbl1q_u8(vsetq_lane_u8(static_cast<unsigned char>(currentChar),
                                      vector_value, 0),
                        load_simd<uint8x16_t>(shuffleRow)));

  for (std::size_t offset = rankBlock; offset >= 16; offset -= 16) {
    auto const previousBlock = MTFTableSpan.subspan(offset - 16);
    uint8x16_t const previous_vector = load_simd<uint8x16_t>(previousBlock);
    store_simd(previousBlock, vextq_u8(previous_vector, vector_value, 1));
    vector_value = previous_vector;
  }
#else
  for (int r = 0; r < rank; ++r) {
    MTFTable.at(r) = MTFTable.at(r + 1);
  }
  MTFTable.at(rank) = currentChar;
#endif
}

auto decode_run_code(RangeCoder &coder, QlfcStatisticalModel1 *model,
                     QlfcDecodedSymbol symbol, QlfcAdaptiveState &decoderState,
                     std::array<unsigned char, ALPHABET_SIZE> &runHistory,
                     QlfcOutputCursor &outputCursor) -> void {
  int const currentChar = symbol.currentChar;
  int rank = symbol.rank;
  int &avgRank = decoderState.avgRank;
  int &contextRank0 = decoderState.contextRank0;
  int &contextRank4 = decoderState.contextRank4;
  int &contextRun = decoderState.contextRun;
  unsigned char *output = outputCursor.output;
  int const decoded_size = outputCursor.size;
  int &output_index = outputCursor.index;
  avgRank =
      ((avgRank * kAverageRankMultiplier) + (rank * kAverageRankContribution)) /
      kAverageRankDivisor;
  rank = rank - 1;
  int const run_history = runHistory.at(currentChar);
  int const run_state =
      model_run_state(contextRank0, contextRun, rank, run_history);
  short *RESTRICT statePredictor = nullptr;
  short *RESTRICT charPredictor = nullptr;
  short *RESTRICT staticPredictor = nullptr;
  statePredictor = &checked_index(model->Run.StateModel, run_state);
  charPredictor = &checked_index(model->Run.CharModel, currentChar);
  staticPredictor = &model->Run.StaticModel;

  if (coder.DecodeBit(weighted_probability(*charPredictor, *statePredictor,
                                           *staticPredictor, F_RUN_TM_LR0,
                                           F_RUN_TM_LR1, F_RUN_TM_LR2)) != 0) {
    ProbabilityCounter::UpdateBit1(*statePredictor, F_RUN_TS_TH1, F_RUN_TS_AR1);
    ProbabilityCounter::UpdateBit1(*charPredictor, F_RUN_TC_TH1, F_RUN_TC_AR1);
    ProbabilityCounter::UpdateBit1(*staticPredictor, F_RUN_TP_TH1,
                                   F_RUN_TP_AR1);

    statePredictor =
        std::span{checked_index(model->Run.Exponent.StateModel, run_state)}
            .data();
    charPredictor =
        std::span{checked_index(model->Run.Exponent.CharModel, currentChar)}
            .data();
    staticPredictor = &checked_index(model->Run.Exponent.StaticModel, 0);

    int runSize = 1;
    int bitRunSize = 1;
    while (true) {
      if (coder.DecodeBit(weighted_probability(
              *charPredictor, *statePredictor, *staticPredictor, F_RUN_EM_LR0,
              F_RUN_EM_LR1, F_RUN_EM_LR2)) != 0) {
        ProbabilityCounter::UpdateBit1(*statePredictor, F_RUN_ES_TH1,
                                       F_RUN_ES_AR1);
        statePredictor = std::next(statePredictor);
        ProbabilityCounter::UpdateBit1(*charPredictor, F_RUN_EC_TH1,
                                       F_RUN_EC_AR1);
        charPredictor = std::next(charPredictor);
        ProbabilityCounter::UpdateBit1(*staticPredictor, F_RUN_EP_TH1,
                                       F_RUN_EP_AR1);
        staticPredictor = std::next(staticPredictor);
        bitRunSize++;
      } else {
        ProbabilityCounter::UpdateBit0(*statePredictor, F_RUN_ES_TH0,
                                       F_RUN_ES_AR0);
        ProbabilityCounter::UpdateBit0(*charPredictor, F_RUN_EC_TH0,
                                       F_RUN_EC_AR0);
        ProbabilityCounter::UpdateBit0(*staticPredictor, F_RUN_EP_TH0,
                                       F_RUN_EP_AR0);
        break;
      }
    }

    runHistory.at(currentChar) =
        (runHistory.at(currentChar) + (3 * bitRunSize) + 3) / 4;

    statePredictor =
        std::span{checked_index(
                      checked_index(model->Run.Mantissa, bitRunSize).StateModel,
                      run_state)}
            .data();
    charPredictor =
        std::span{checked_index(
                      checked_index(model->Run.Mantissa, bitRunSize).CharModel,
                      currentChar)}
            .data();
    staticPredictor =
        std::span{checked_index(model->Run.Mantissa, bitRunSize).StaticModel}
            .data();

    for (int context = 1, bit = bitRunSize - 1; bit >= 0; --bit) {
      auto const bit_value =
          static_cast<unsigned int>(coder.DecodeBit(weighted_probability(
              checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
              checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
              checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
              F_RUN_MM_LR0, F_RUN_MM_LR1, F_RUN_MM_LR2)));

      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(statePredictor, ALPHABET_SIZE, context),
          F_RUN_MS_TH0, F_RUN_MS_AR0, F_RUN_MS_TH1, F_RUN_MS_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(charPredictor, ALPHABET_SIZE, context),
          F_RUN_MC_TH0, F_RUN_MC_AR0, F_RUN_MC_TH1, F_RUN_MC_AR1);
      ProbabilityCounter::UpdateBit(
          bit_value,
          checked_pointer_index(staticPredictor, ALPHABET_SIZE, context),
          F_RUN_MP_TH0, F_RUN_MP_AR0, F_RUN_MP_TH1, F_RUN_MP_AR1);

      runSize += runSize + static_cast<int>(bit_value);
      int const next_context_value =
          context + context + static_cast<int>(bit_value);
      context++;
      if (bitRunSize <= 5) {
        context = next_context_value;
      }
    }

    contextRank0 = advance_context(contextRank0, 2, rank == 0 ? 1 : 0, 8);
    contextRank4 = advance_context(contextRank4, 4, rank < 3 ? rank : 3, 256);
    contextRun = advance_context(contextRun, 2, runSize < 3 ? 1 : 0, 16);

    for (; runSize > 0; --runSize) {
      std::span<unsigned char>{output, static_cast<std::size_t>(decoded_size)}
          .subspan(static_cast<std::size_t>(output_index++))
          .front() = static_cast<unsigned char>(currentChar);
    }
  } else {
    runHistory.at(currentChar) = (runHistory.at(currentChar) + 2) / 4;
    ProbabilityCounter::UpdateBit0(*statePredictor, F_RUN_TS_TH0, F_RUN_TS_AR0);
    ProbabilityCounter::UpdateBit0(*charPredictor, F_RUN_TC_TH0, F_RUN_TC_AR0);
    ProbabilityCounter::UpdateBit0(*staticPredictor, F_RUN_TP_TH0,
                                   F_RUN_TP_AR0);

    contextRank0 = advance_context(contextRank0, 2, rank == 0 ? 1 : 0, 8);
    contextRank4 = advance_context(contextRank4, 4, rank < 3 ? rank : 3, 256);
    contextRun = advance_context(contextRun, 2, 1, 16);

    std::span<unsigned char>{output, static_cast<std::size_t>(decoded_size)}
        .subspan(static_cast<std::size_t>(output_index++))
        .front() = static_cast<unsigned char>(currentChar);
  }
}

auto QLFC_STATIC_DECODE_FUNCTION_NAME(const unsigned char *input,
                                      unsigned char *output,
                                      QlfcStatisticalModel1 *model) -> int {
  RangeCoder coder{};

  alignas(64) std::array<unsigned char, ALPHABET_SIZE> MTFTable{};

  bsc_qlfc_init_model(model);

  std::array<unsigned char, ALPHABET_SIZE> rankHistory{};
  std::array<unsigned char, ALPHABET_SIZE> runHistory{};
  for (int i = 0; i < ALPHABET_SIZE; ++i) {
    rankHistory.at(i) = runHistory.at(i) = 0;
  }

  coder.InitDecoder(input);
  int const decoded_size = static_cast<int>(coder.DecodeWord());

  int const maxRank = decode_mtf_header(coder, MTFTable);
  QlfcAdaptiveState decoder_state{
      .contextRank0 = 0,
      .contextRank4 = 0,
      .contextRun = 0,
      .maxRank = maxRank,
      .avgRank = 0,
  };

  QlfcOutputCursor output_cursor{
      .output = output,
      .size = decoded_size,
      .index = 0,
  };
  for (; output_cursor.index < decoded_size;) {
    int const currentChar = MTFTable.at(0);
    int const rank =
        decode_rank_code(coder, model, currentChar, decoder_state, rankHistory);

    update_mtf_table(MTFTable, {.currentChar = currentChar, .rank = rank});

    decode_run_code(coder, model, {.currentChar = currentChar, .rank = rank},
                    decoder_state, runHistory, output_cursor);
  }

  return decoded_size;
}

#endif

} // namespace

auto bsc_qlfc_init(int features) -> int {
  (void)features;
  return bsc_qlfc_init_static_model();
}

auto bsc_qlfc_static_encode_block(const unsigned char *input,
                                  unsigned char *output, int inputSize,
                                  int outputSize) -> int {
  if (auto *model = static_cast<QlfcStatisticalModel1 *>(
          bsc_malloc(sizeof(QlfcStatisticalModel1)))) {
    if (auto *buffer = static_cast<unsigned char *>(
            bsc_malloc(inputSize * sizeof(unsigned char)))) {
      int const result = bsc_qlfc_static_encode(input, inputSize, output,
                                                outputSize, buffer, model);

      bsc_free(buffer);
      bsc_free(model);

      return result;
    };
    bsc_free(model);
  };
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_qlfc_static_decode_block(const unsigned char *input,
                                  unsigned char *output) -> int {
  if (auto *model = static_cast<QlfcStatisticalModel1 *>(
          bsc_malloc(sizeof(QlfcStatisticalModel1)))) {
    int const result = bsc_qlfc_static_decode(input, output, model);

    bsc_free(model);

    return result;
  };
  return LIBBSC_NOT_ENOUGH_MEMORY;
}
