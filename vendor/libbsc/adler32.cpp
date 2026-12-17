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

#include "adler32.h"
#include "platform.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
#ifdef _MSC_VER
#include <intrin.h>
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
#include <x86intrin.h>
#endif
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
#include <arm_neon.h>
#endif

constexpr unsigned long BASE = 65521UL;
constexpr int NMAX = 5504;

#ifdef LIBBSC_DYNAMIC_CPU_DISPATCH
unsigned int bsc_adler32(const unsigned char *T, int n, int features);
unsigned int bsc_adler32_avx2(const unsigned char *T, int n, int features);
unsigned int bsc_adler32_avx(const unsigned char *T, int n, int features);
unsigned int bsc_adler32_ssse3(const unsigned char *T, int n, int features);
unsigned int bsc_adler32_sse2(const unsigned char *T, int n, int features);

#if LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_SSE2
unsigned int bsc_adler32(const unsigned char *T, int n, int features) {
  if (bsc_get_cpu_features() >= LIBBSC_CPU_FEATURE_AVX2) {
    return bsc_adler32_avx2(T, n, features);
  }
  if (bsc_get_cpu_features() >= LIBBSC_CPU_FEATURE_AVX) {
    return bsc_adler32_avx(T, n, features);
  }
  if (bsc_get_cpu_features() >= LIBBSC_CPU_FEATURE_SSSE3) {
    return bsc_adler32_ssse3(T, n, features);
  }

  return bsc_adler32_sse2(T, n, features);
}
#endif

#if LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_AVX2
#define ADLER32_FUNCTION_NAME bsc_adler32_avx2
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_AVX
#define ADLER32_FUNCTION_NAME bsc_adler32_avx
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_SSSE3
#define ADLER32_FUNCTION_NAME bsc_adler32_ssse3
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_SSE2
#define ADLER32_FUNCTION_NAME bsc_adler32_sse2
#endif
#else
#define ADLER32_FUNCTION_NAME bsc_adler32
#endif

#ifdef ADLER32_FUNCTION_NAME

namespace {

inline void adler32_update(std::span<const unsigned char> bytes,
                           unsigned int &sum1, unsigned int &sum2) {
  for (const auto byte : bytes) {
    sum1 += byte;
    sum2 += sum1;
  }
}

#if LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
inline auto make_uint32x4(std::uint32_t d0, std::uint32_t d1, std::uint32_t d2,
                          std::uint32_t d3) -> uint32x4_t {
  const std::uint64_t lower =
      static_cast<std::uint64_t>(d0) | (static_cast<std::uint64_t>(d1) << 32U);
  const std::uint64_t upper =
      static_cast<std::uint64_t>(d2) | (static_cast<std::uint64_t>(d3) << 32U);
  return vcombine_u32(vcreate_u32(lower), vcreate_u32(upper));
}

inline auto make_uint16x4(std::uint16_t w0, std::uint16_t w1, std::uint16_t w2,
                          std::uint16_t w3) -> uint16x4_t {
  return vcreate_u16(static_cast<std::uint64_t>(w0) |
                     (static_cast<std::uint64_t>(w1) << 16U) |
                     (static_cast<std::uint64_t>(w2) << 32U) |
                     (static_cast<std::uint64_t>(w3) << 48U));
}
#endif

} // namespace

auto ADLER32_FUNCTION_NAME(const unsigned char *input, int length,
                           int /*features*/) -> unsigned int {
  unsigned int sum1 = 1;
  unsigned int sum2 = 0;

  if (length <= 0) {
    return sum1;
  }
  std::span<const unsigned char> data(input, static_cast<std::size_t>(length));

  while (length >= NMAX) {
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    const __m256i tap1 = _mm256_setr_epi8(
        64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47,
        46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33);
    const __m256i tap2 = _mm256_setr_epi8(
        32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
        14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m256i zero = _mm256_setzero_si256();
    const __m256i ones = _mm256_set1_epi16(1);

    __m256i v_ps = _mm256_set_epi32(0, 0, 0, 0, 0, 0, 0,
                                    static_cast<int>(sum1 * (NMAX / 64)));
    __m256i v_s2 = _mm256_setzero_si256();
    __m256i v_s1 = _mm256_setzero_si256();

    for (int i = 0; i < NMAX / 64; ++i) {
      __m256i bytes1;
      __m256i bytes2;
      std::memcpy(&bytes1, data.data(), sizeof(bytes1));
      std::memcpy(&bytes2, data.subspan(32).data(), sizeof(bytes2));

      v_ps = _mm256_add_epi32(v_ps, v_s1);

      v_s1 = _mm256_add_epi32(v_s1, _mm256_sad_epu8(bytes1, zero));
      v_s2 = _mm256_add_epi32(
          v_s2, _mm256_madd_epi16(_mm256_maddubs_epi16(bytes1, tap1), ones));

      v_s1 = _mm256_add_epi32(v_s1, _mm256_sad_epu8(bytes2, zero));
      v_s2 = _mm256_add_epi32(
          v_s2, _mm256_madd_epi16(_mm256_maddubs_epi16(bytes2, tap2), ones));

      data = data.subspan(64);
    }

    v_s2 = _mm256_add_epi32(v_s2, _mm256_slli_epi32(v_ps, 6));

    __m128i hv_s1 = _mm_add_epi32(_mm256_castsi256_si128(v_s1),
                                  _mm256_extracti128_si256(v_s1, 1));
    hv_s1 =
        _mm_add_epi32(hv_s1, _mm_shuffle_epi32(hv_s1, _MM_SHUFFLE(2, 3, 0, 1)));
    hv_s1 =
        _mm_add_epi32(hv_s1, _mm_shuffle_epi32(hv_s1, _MM_SHUFFLE(1, 0, 3, 2)));
    sum1 += _mm_cvtsi128_si32(hv_s1);

    __m128i hv_s2 = _mm_add_epi32(_mm256_castsi256_si128(v_s2),
                                  _mm256_extracti128_si256(v_s2, 1));
    hv_s2 =
        _mm_add_epi32(hv_s2, _mm_shuffle_epi32(hv_s2, _MM_SHUFFLE(2, 3, 0, 1)));
    hv_s2 =
        _mm_add_epi32(hv_s2, _mm_shuffle_epi32(hv_s2, _MM_SHUFFLE(1, 0, 3, 2)));
    sum2 += _mm_cvtsi128_si32(hv_s2);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSSE3
    const __m128i tap1 = _mm_setr_epi8(32, 31, 30, 29, 28, 27, 26, 25, 24, 23,
                                       22, 21, 20, 19, 18, 17);
    const __m128i tap2 =
        _mm_setr_epi8(16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m128i zero = _mm_setzero_si128();
    const __m128i ones = _mm_set1_epi16(1);

    __m128i v_ps = _mm_set_epi32(0, 0, 0, static_cast<int>(sum1 * (NMAX / 32)));
    __m128i v_s2 = _mm_setzero_si128();
    __m128i v_s1 = _mm_setzero_si128();

    for (int i = 0; i < NMAX / 32; ++i) {
      __m128i bytes1;
      __m128i bytes2;
      std::memcpy(&bytes1, data.data(), sizeof(bytes1));
      std::memcpy(&bytes2, data.subspan(16).data(), sizeof(bytes2));

      v_ps = _mm_add_epi32(v_ps, v_s1);

      v_s1 = _mm_add_epi32(v_s1, _mm_sad_epu8(bytes1, zero));
      v_s2 = _mm_add_epi32(
          v_s2, _mm_madd_epi16(_mm_maddubs_epi16(bytes1, tap1), ones));

      v_s1 = _mm_add_epi32(v_s1, _mm_sad_epu8(bytes2, zero));
      v_s2 = _mm_add_epi32(
          v_s2, _mm_madd_epi16(_mm_maddubs_epi16(bytes2, tap2), ones));

      data = data.subspan(32);
    }

    v_s2 = _mm_add_epi32(v_s2, _mm_slli_epi32(v_ps, 5));

    v_s1 =
        _mm_add_epi32(v_s1, _mm_shuffle_epi32(v_s1, _MM_SHUFFLE(2, 3, 0, 1)));
    v_s1 =
        _mm_add_epi32(v_s1, _mm_shuffle_epi32(v_s1, _MM_SHUFFLE(1, 0, 3, 2)));
    sum1 += _mm_cvtsi128_si32(v_s1);

    v_s2 =
        _mm_add_epi32(v_s2, _mm_shuffle_epi32(v_s2, _MM_SHUFFLE(2, 3, 0, 1)));
    v_s2 =
        _mm_add_epi32(v_s2, _mm_shuffle_epi32(v_s2, _MM_SHUFFLE(1, 0, 3, 2)));
    sum2 += _mm_cvtsi128_si32(v_s2);
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    uint32x4_t v_s2 = make_uint32x4(0, 0, 0, sum1 * (NMAX / 32));
    uint32x4_t v_s1 = make_uint32x4(0, 0, 0, 0);
    uint16x8_t v_column_sum_1 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_2 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_3 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_4 = vdupq_n_u16(0);

    for (int i = 0; i < NMAX / 32; ++i) {
      const uint8x16_t bytes1 = vld1q_u8(data.data());
      const uint8x16_t bytes2 = vld1q_u8(data.subspan(16).data());

      v_s2 = vaddq_u32(v_s2, v_s1);
      v_s1 = vpadalq_u16(v_s1, vpadalq_u8(vpaddlq_u8(bytes1), bytes2));

      v_column_sum_1 = vaddw_u8(v_column_sum_1, vget_low_u8(bytes1));
      v_column_sum_2 = vaddw_u8(v_column_sum_2, vget_high_u8(bytes1));
      v_column_sum_3 = vaddw_u8(v_column_sum_3, vget_low_u8(bytes2));
      v_column_sum_4 = vaddw_u8(v_column_sum_4, vget_high_u8(bytes2));

      data = data.subspan(32);
    }

    v_s2 = vshlq_n_u32(v_s2, 5);

    v_s2 = vmlal_u16(v_s2, vget_low_u16(v_column_sum_1),
                     make_uint16x4(32, 31, 30, 29));
    v_s2 = vmlal_u16(v_s2, vget_high_u16(v_column_sum_1),
                     make_uint16x4(28, 27, 26, 25));
    v_s2 = vmlal_u16(v_s2, vget_low_u16(v_column_sum_2),
                     make_uint16x4(24, 23, 22, 21));
    v_s2 = vmlal_u16(v_s2, vget_high_u16(v_column_sum_2),
                     make_uint16x4(20, 19, 18, 17));
    v_s2 = vmlal_u16(v_s2, vget_low_u16(v_column_sum_3),
                     make_uint16x4(16, 15, 14, 13));
    v_s2 = vmlal_u16(v_s2, vget_high_u16(v_column_sum_3),
                     make_uint16x4(12, 11, 10, 9));
    v_s2 = vmlal_u16(v_s2, vget_low_u16(v_column_sum_4),
                     make_uint16x4(8, 7, 6, 5));
    v_s2 = vmlal_u16(v_s2, vget_high_u16(v_column_sum_4),
                     make_uint16x4(4, 3, 2, 1));

    uint32x2_t v_sum1 = vpadd_u32(vget_low_u32(v_s1), vget_high_u32(v_s1));
    uint32x2_t v_sum2 = vpadd_u32(vget_low_u32(v_s2), vget_high_u32(v_s2));
    uint32x2_t v_s1s2 = vpadd_u32(v_sum1, v_sum2);

    sum1 += vget_lane_u32(v_s1s2, 0);
    sum2 += vget_lane_u32(v_s1s2, 1);
#else
    for (int i = 0; i < NMAX / 16; ++i) {
      adler32_update(data.first<16>(), sum1, sum2);
      data = data.subspan<16>();
    }
#endif

    sum1 %= BASE;
    sum2 %= BASE;
    length -= NMAX;
  }

  while (length >= 16) {
    adler32_update(data.first<16>(), sum1, sum2);
    data = data.subspan<16>();
    length -= 16;
  }

  while (length > 0) {
    adler32_update(data.first<1>(), sum1, sum2);
    data = data.subspan<1>();
    length -= 1;
  }

  sum1 %= BASE;
  sum2 %= BASE;

  return sum1 | (sum2 << 16U);
}

#endif
