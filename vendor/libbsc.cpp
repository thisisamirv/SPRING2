/* The LICENSE references below refer to LICENSE_libbsc. */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define LIBBSC_INTERNAL
#include "libbsc.h"
#undef LIBBSC_INTERNAL

/* Begin adler32.cpp */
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

/* Begin adler32.h */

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

#ifndef _LIBBSC_ADLER32_H
#define _LIBBSC_ADLER32_H

#ifdef __cplusplus
extern "C" {
#endif

unsigned int bsc_adler32(const unsigned char *input, int length, int features);

#ifdef __cplusplus
}
#endif

#endif

/* End adler32.h */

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

/* End adler32.cpp */

/* Begin bsc.cpp */
// vendor compression/C code — rewrite would break hot paths / ABI

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2012 Ilya Grebnov <ilya.grebnov@gmail.com>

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

/* SPRING2 keep: legacy file-based BSC_decompress only. */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

namespace spring::bsc {
namespace {

#pragma pack(push, 1)
struct BSC_BLOCK_HEADER {
  long long blockOffset;
  signed char recordSize;
  signed char sortingContexts;
};
#pragma pack(pop)

#define BSC_FSEEK fseek
#define BSC_FTELL ftell
#define BSC_FILEOFFSET long

auto paramFeatures() -> int {
  return static_cast<int>(static_cast<unsigned>(LIBBSC_FEATURE_FASTMODE) |
                          static_cast<unsigned>(LIBBSC_FEATURE_MULTITHREADING));
}

struct BSC_BLOCK {
  BSC_FILEOFFSET offset = 0;
  signed char recordSize = 0;
  signed char sortingContexts = 0;
  int blockSize = 0;
  int dataSize = 0;
};

auto read_block(FILE *input, const char *infile, BSC_FILEOFFSET fileSize,
                int &bufferSize,
                std::unique_ptr<unsigned char, decltype(&bsc_free)> &buffer)
    -> BSC_BLOCK {
  BSC_BLOCK block;
  if ((feof(input) != 0) || (BSC_FTELL(input) == fileSize)) {
    return block;
  }

  BSC_BLOCK_HEADER header = {
      .blockOffset = 0,
      .recordSize = 0,
      .sortingContexts = 0,
  };
  if (fread(&header, sizeof(BSC_BLOCK_HEADER), 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  block.recordSize = header.recordSize;
  if (block.recordSize < 1) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  block.sortingContexts = header.sortingContexts;
  if ((block.sortingContexts != LIBBSC_CONTEXTS_FOLLOWING) &&
      (block.sortingContexts != LIBBSC_CONTEXTS_PRECEDING)) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }
  block.offset = static_cast<BSC_FILEOFFSET>(header.blockOffset);

  std::array<unsigned char, LIBBSC_HEADER_SIZE> bscBlockHeader{};
  if (fread(bscBlockHeader.data(), LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (bsc_block_info(bscBlockHeader.data(), LIBBSC_HEADER_SIZE,
                     &block.blockSize, &block.dataSize,
                     paramFeatures()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  if ((block.blockSize > bufferSize) || (block.dataSize > bufferSize)) {
    bufferSize = std::max({bufferSize, block.blockSize, block.dataSize});
    buffer.reset(static_cast<unsigned char *>(bsc_malloc(bufferSize)));
  }

  if (buffer == nullptr) {
    std::cerr << "\nNot enough memory! Please check README file for more "
                 "information.\n";
    throw std::runtime_error("BSC error.");
  }

  memcpy(buffer.get(), bscBlockHeader.data(), LIBBSC_HEADER_SIZE);
  if (fread(std::next(buffer.get(), LIBBSC_HEADER_SIZE),
            block.blockSize - LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }
  return block;
}

void decompress_block(const BSC_BLOCK &block, unsigned char *buffer) {
  int result = bsc_decompress(buffer, block.blockSize, buffer, block.dataSize,
                              paramFeatures());
  if (result < LIBBSC_NO_ERROR) {
    switch (result) {
    case LIBBSC_DATA_CORRUPT:
      std::cerr << "\nThe compressed data is corrupted!\n";
      break;
    case LIBBSC_NOT_ENOUGH_MEMORY:
      std::cerr << "\nNot enough memory! Please check README file for "
                   "more information.\n";
      break;
    default:
      std::cerr << "\nInternal program error, please contact the author!\n";
    }
    throw std::runtime_error("BSC error.");
  }

  if (block.sortingContexts == LIBBSC_CONTEXTS_PRECEDING) {
    result = bsc_reverse_block(buffer, block.dataSize, paramFeatures());
    if (result != LIBBSC_NO_ERROR) {
      std::cerr << "\nInternal program error, please contact the author!\n";
      throw std::runtime_error("BSC error.");
    }
  }

  if (block.recordSize > 1) {
    result = bsc_reorder_reverse(buffer, block.dataSize, block.recordSize,
                                 paramFeatures());
    if (result != LIBBSC_NO_ERROR) {
      switch (result) {
      case LIBBSC_NOT_ENOUGH_MEMORY:
        std::cerr << "\nNot enough memory! Please check README file for "
                     "more information.\n";
        break;
      default:
        std::cerr << "\nInternal program error, please contact the author!\n";
      }
      throw std::runtime_error("BSC error.");
    }
  }
}

void write_block(FILE *output, const char *outfile, const BSC_BLOCK &block,
                 const unsigned char *buffer) {
  if (BSC_FSEEK(output, block.offset, SEEK_SET)) {
    std::cerr << "\nIO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (std::cmp_not_equal(fwrite(buffer, 1, block.dataSize, output),
                         block.dataSize)) {
    std::cerr << "\nIO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }
}

void Decompression(const char *infile, const char *outfile) {
  const std::unique_ptr<FILE, int (*)(FILE *)> input_guard(fopen(infile, "rb"),
                                                           &fclose);
  FILE *fInput = input_guard.get();
  if (fInput == nullptr) {
    std::cerr << "Can't open input file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  const std::unique_ptr<FILE, int (*)(FILE *)> output_guard(
      fopen(outfile, "wb"), &fclose);
  FILE *fOutput = output_guard.get();
  if (fOutput == nullptr) {
    std::cerr << "Can't create output file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_END)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  BSC_FILEOFFSET const fileSize = BSC_FTELL(fInput);
  if (fileSize < 0) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_SET)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  int nBlocks = 0;
  if (fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    std::cerr << "This is not bsc archive!\n";
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  std::unique_ptr<unsigned char, decltype(&bsc_free)> buffer(nullptr,
                                                             &bsc_free);

  while (true) {
    const BSC_BLOCK block =
        read_block(fInput, infile, fileSize, bufferSize, buffer);
    if (block.dataSize == 0) {
      break;
    }
    decompress_block(block, buffer.get());
    write_block(fOutput, outfile, block, buffer.get());
  }

  if (BSC_FSEEK(fOutput, 0, SEEK_END)) {
    std::cerr << "IO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }
}

} // namespace

void BSC_decompress(const char *infile, const char *outfile) {
  if (bsc_init(paramFeatures()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nInternal program error, please contact the author!\n";
    throw std::runtime_error("BSC error.");
  }
  Decompression(infile, outfile);
}

} // namespace spring::bsc

/* End bsc.cpp */

/* Begin bsc_str_array.cpp */

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2012 Ilya Grebnov <ilya.grebnov@gmail.com>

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

/* SPRING2 keep: legacy file-based BSC_str_array_decompress only. */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

namespace spring::bsc {
namespace {

#pragma pack(push, 1)
struct BSC_STR_ARRAY_BLOCK_HEADER {
  signed char recordSize;
  signed char sortingContexts;
};
#pragma pack(pop)

#define BSC_FSEEK fseek
#define BSC_FTELL ftell
#define BSC_FILEOFFSET long

auto str_array_param_features() -> int {
  return static_cast<int>(static_cast<unsigned>(LIBBSC_FEATURE_FASTMODE) |
                          static_cast<unsigned>(LIBBSC_FEATURE_MULTITHREADING));
}

struct BSC_STR_ARRAY_BLOCK {
  signed char recordSize = 0;
  signed char sortingContexts = 0;
  int blockSize = 0;
  int dataSize = 0;
};

auto read_str_array_block(
    FILE *input, const char *infile, BSC_FILEOFFSET fileSize, int &bufferSize,
    std::unique_ptr<unsigned char, decltype(&bsc_free)> &buffer)
    -> BSC_STR_ARRAY_BLOCK {
  BSC_STR_ARRAY_BLOCK block;
  if ((feof(input) != 0) || (BSC_FTELL(input) == fileSize)) {
    return block;
  }

  BSC_STR_ARRAY_BLOCK_HEADER header = {.recordSize = 0, .sortingContexts = 0};
  if (fread(&header, sizeof(BSC_STR_ARRAY_BLOCK_HEADER), 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  block.recordSize = header.recordSize;
  if (block.recordSize < 1) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  block.sortingContexts = header.sortingContexts;
  if ((block.sortingContexts != LIBBSC_CONTEXTS_FOLLOWING) &&
      (block.sortingContexts != LIBBSC_CONTEXTS_PRECEDING)) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  std::array<unsigned char, LIBBSC_HEADER_SIZE> bscBlockHeader{};
  if (fread(bscBlockHeader.data(), LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (bsc_block_info(bscBlockHeader.data(), LIBBSC_HEADER_SIZE,
                     &block.blockSize, &block.dataSize,
                     str_array_param_features()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  if ((block.blockSize > bufferSize) || (block.dataSize > bufferSize)) {
    bufferSize = std::max({bufferSize, block.blockSize, block.dataSize});
    buffer.reset(static_cast<unsigned char *>(bsc_malloc(bufferSize)));
  }

  if (buffer == nullptr) {
    std::cerr << "\nNot enough memory! Please check README file for more "
                 "information.\n";
    throw std::runtime_error("BSC error.");
  }

  memcpy(buffer.get(), bscBlockHeader.data(), LIBBSC_HEADER_SIZE);
  if (fread(std::next(buffer.get(), LIBBSC_HEADER_SIZE),
            block.blockSize - LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }
  return block;
}

void decompress_str_array_block(const BSC_STR_ARRAY_BLOCK &block,
                                unsigned char *buffer) {
  int result = bsc_decompress(buffer, block.blockSize, buffer, block.dataSize,
                              str_array_param_features());
  if (result < LIBBSC_NO_ERROR) {
    switch (result) {
    case LIBBSC_DATA_CORRUPT:
      std::cerr << "\nThe compressed data is corrupted!\n";
      break;
    case LIBBSC_NOT_ENOUGH_MEMORY:
      std::cerr << "\nNot enough memory! Please check README file for "
                   "more information.\n";
      break;
    default:
      std::cerr << "\nInternal program error, please contact the author!\n";
    }
    throw std::runtime_error("BSC error.");
  }

  if (block.sortingContexts == LIBBSC_CONTEXTS_PRECEDING) {
    result =
        bsc_reverse_block(buffer, block.dataSize, str_array_param_features());
    if (result != LIBBSC_NO_ERROR) {
      std::cerr << "\nInternal program error, please contact the author!\n";
      throw std::runtime_error("BSC error.");
    }
  }

  if (block.recordSize > 1) {
    result = bsc_reorder_reverse(buffer, block.dataSize, block.recordSize,
                                 str_array_param_features());
    if (result != LIBBSC_NO_ERROR) {
      switch (result) {
      case LIBBSC_NOT_ENOUGH_MEMORY:
        std::cerr << "\nNot enough memory! Please check README file for "
                     "more information.\n";
        break;
      default:
        std::cerr << "\nInternal program error, please contact the author!\n";
      }
      throw std::runtime_error("BSC error.");
    }
  }
}

void write_str_array(std::span<const unsigned char> input,
                     std::span<std::string> strings,
                     std::span<const uint32_t> lengths,
                     std::size_t &string_index, std::size_t &string_offset) {
  std::size_t bytes_read = 0;
  while (bytes_read < input.size()) {
    while (string_index < lengths.size() &&
           string_offset ==
               *std::next(lengths.begin(),
                          static_cast<std::ptrdiff_t>(string_index))) {
      ++string_index;
      string_offset = 0;
      if (string_index >= strings.size() && bytes_read < input.size()) {
        throw std::runtime_error(
            "BSC decompression error - string array not large enough.");
      }
    }

    if (string_index >= strings.size()) {
      throw std::runtime_error(
          "BSC decompression error - string array not large enough.");
    }

    const std::size_t string_length =
        *std::next(lengths.begin(), static_cast<std::ptrdiff_t>(string_index));
    std::string &current_string =
        *std::next(strings.begin(), static_cast<std::ptrdiff_t>(string_index));
    current_string.resize(string_length);

    const std::size_t bytes_to_copy =
        std::min(string_length - string_offset, input.size() - bytes_read);
    std::copy_n(
        std::next(input.begin(), static_cast<std::ptrdiff_t>(bytes_read)),
        bytes_to_copy,
        std::next(current_string.begin(),
                  static_cast<std::ptrdiff_t>(string_offset)));
    bytes_read += bytes_to_copy;
    string_offset += bytes_to_copy;
  }
}

void Decompression(const char *infile, std::span<std::string> strings,
                   std::span<const uint32_t> lengths) {
  if (strings.empty() || lengths.empty()) {
    throw std::runtime_error(
        "BSC decompression error - string array not large enough.");
  }

  std::size_t string_index = 0;
  std::size_t string_offset = 0;
  strings.front().resize(lengths.front());

  const std::unique_ptr<FILE, int (*)(FILE *)> input_guard(fopen(infile, "rb"),
                                                           &fclose);
  FILE *fInput = input_guard.get();
  if (fInput == nullptr) {
    std::cerr << "Can't open input file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_END)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  BSC_FILEOFFSET const fileSize = BSC_FTELL(fInput);
  if (fileSize < 0) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_SET)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  int nBlocks = 0;
  if (fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    std::cerr << "This is not bsc archive!\n";
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  std::unique_ptr<unsigned char, decltype(&bsc_free)> buffer(nullptr,
                                                             &bsc_free);

  while (true) {
    const BSC_STR_ARRAY_BLOCK block =
        read_str_array_block(fInput, infile, fileSize, bufferSize, buffer);
    if (block.dataSize == 0) {
      break;
    }

    decompress_str_array_block(block, buffer.get());
    write_str_array(std::span<const unsigned char>(
                        buffer.get(), static_cast<std::size_t>(block.dataSize)),
                    strings, lengths, string_index, string_offset);
  }
}

} // namespace

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param) {
  if (bsc_init(str_array_param_features()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nInternal program error, please contact the author!\n";
    throw std::runtime_error("BSC error.");
  }
  Decompression(
      infile, std::span<std::string>(str_array_param, size_str_array_param),
      std::span<const uint32_t>(str_lengths_param, size_str_array_param));
}

} // namespace spring::bsc

/* End bsc_str_array.cpp */

/* Begin bwt.cpp */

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

/* SPRING2: CPU libsais BWT only (CUDA/libcubwt paths removed). */

/* Begin bwt.h */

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

#ifndef _LIBBSC_BWT_H
#define _LIBBSC_BWT_H

#ifdef __cplusplus
extern "C" {
#endif

int bsc_bwt_init(int features);

int bsc_bwt_encode(unsigned char *data, int length, unsigned char *index_count,
                   int *sample_indexes, int features);

int bsc_bwt_decode(unsigned char *data, int length, int primary_index,
                   unsigned char index_count, int *sample_indexes,
                   int features);

#ifdef __cplusplus
}
#endif

#endif

/* End bwt.h */

#include "libsais.h"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <utility>

namespace {

auto sampling_stride(int length) -> int {
  auto bits = static_cast<unsigned int>(length / 8);
  bits |= bits >> 1U;
  bits |= bits >> 2U;
  bits |= bits >> 4U;
  bits |= bits >> 8U;
  bits |= bits >> 16U;
  return static_cast<int>((bits >> 1U) + 1U);
}

} // namespace

auto bsc_bwt_init(int features) -> int {
  (void)features;
  return LIBBSC_NO_ERROR;
}

auto bsc_bwt_encode(unsigned char *data, int length, unsigned char *index_count,
                    int *sample_indexes, int features) -> int {
  if ((data == nullptr) || (length < 1)) {
    return LIBBSC_BAD_PARAMETER;
  }

  int index = -1;

  const std::size_t workspace_size =
      static_cast<std::size_t>(length) * sizeof(int);
  const std::unique_ptr<int, decltype(&bsc_free)> workspace(
      static_cast<int *>(bsc_malloc(workspace_size)), &bsc_free);
  if (workspace) {
    if (index_count != nullptr && sample_indexes != nullptr) {
      std::array<int, 256> indexes{};
      const int stride = sampling_stride(length);

      (void)features;
      index = libsais_bwt_aux(data, data, workspace.get(), length, 0, nullptr,
                              stride, indexes.data());

      if (index == 0) {
        *index_count = static_cast<unsigned char>((length - 1) / stride);
        index = indexes.front();
        for (int sample = 0; std::cmp_less(sample, *index_count); ++sample) {
          *std::next(sample_indexes, sample) =
              *std::next(indexes.begin(), sample + 1) - 1;
        }
      }
    } else {
      (void)features;
      index = libsais_bwt(data, data, workspace.get(), length, 0, nullptr);
    }

    switch (index) {
    case -1:
      return LIBBSC_BAD_PARAMETER;
    case -2:
      return LIBBSC_NOT_ENOUGH_MEMORY;
    default:
      break;
    }

    return index;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_bwt_decode(unsigned char *data, int length, int primary_index,
                    unsigned char index_count, int *sample_indexes,
                    int features) -> int {
  if ((data == nullptr) || (length < 0) || (primary_index <= 0) ||
      (primary_index > length)) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= 1) {
    return LIBBSC_NO_ERROR;
  }

  const std::size_t workspace_size =
      (static_cast<std::size_t>(length) + 1U) * sizeof(int);
  const std::unique_ptr<int, decltype(&bsc_free)> workspace(
      static_cast<int *>(bsc_malloc(workspace_size)), &bsc_free);
  if (workspace) {
    const int stride = sampling_stride(length);
    if (index_count == static_cast<unsigned char>((length - 1) / stride) &&
        sample_indexes != nullptr) {
      std::array<int, 256> indexes{};
      indexes.front() = primary_index;
      for (int sample = 0; std::cmp_less(sample, index_count); ++sample) {
        *std::next(indexes.begin(), sample + 1) =
            *std::next(sample_indexes, sample) + 1;
      }

      (void)features;
      primary_index = libsais_unbwt_aux(data, data, workspace.get(), length,
                                        nullptr, stride, indexes.data());
    } else {
      (void)features;
      primary_index = libsais_unbwt(data, data, workspace.get(), length,
                                    nullptr, primary_index);
    }

    switch (primary_index) {
    case -1:
      return LIBBSC_BAD_PARAMETER;
    case -2:
      return LIBBSC_NOT_ENOUGH_MEMORY;
    default:
      break;
    }

    return LIBBSC_NO_ERROR;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

/* End bwt.cpp */

/* Begin coder.cpp */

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

/* Begin coder.h */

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

#ifndef _LIBBSC_CODER_H
#define _LIBBSC_CODER_H

#ifdef __cplusplus
extern "C" {
#endif

int bsc_coder_init(int features);

int bsc_coder_compress(const unsigned char *input, unsigned char *output,
                       int length, int coder, int features);

int bsc_coder_decompress(const unsigned char *input, unsigned char *output,
                         int coder, int features);

#ifdef __cplusplus
}
#endif

#endif

/* End coder.h */

/* Begin qlfc.h */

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

#ifndef _LIBBSC_QLFC_H
#define _LIBBSC_QLFC_H

#ifdef __cplusplus
extern "C" {
#endif

int bsc_qlfc_init(int features);

int bsc_qlfc_static_encode_block(const unsigned char *input,
                                 unsigned char *output, int inputSize,
                                 int outputSize);

int bsc_qlfc_static_decode_block(const unsigned char *input,
                                 unsigned char *output);

#ifdef __cplusplus
}
#endif

#endif

/* End qlfc.h */

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <iterator>

auto bsc_coder_init(int features) -> int {
  int result = LIBBSC_NO_ERROR;

  if (result == LIBBSC_NO_ERROR) {
    result = bsc_qlfc_init(features);
  }

  return result;
}

namespace {

auto bsc_coder_num_blocks(int length) -> int {
  struct Entry {
    int blocks;
    int threshold;
  };

  static const std::array<Entry, 12> break_points = {
      {
          {.blocks = 128, .threshold = 128 * 128 * 65536},
          {.blocks = 96, .threshold = 96 * 96 * 65536},
          {.blocks = 64, .threshold = 64 * 64 * 65536},
          {.blocks = 48, .threshold = 48 * 48 * 65536},
          {.blocks = 32, .threshold = 32 * 32 * 65536},
          {.blocks = 24, .threshold = 24 * 24 * 65536},
          {.blocks = 16, .threshold = 16 * 16 * 65536},
          {.blocks = 12, .threshold = 12 * 12 * 65536},
          {.blocks = 8, .threshold = 8 * 8 * 65536},
          {.blocks = 6, .threshold = 6 * 6 * 65536},
          {.blocks = 4, .threshold = 4 * 4 * 65536},
          {.blocks = 2, .threshold = 2 * 2 * 65536},
      },
  };

  for (const Entry &point : break_points) {
    if (length >= point.threshold) {
      return point.blocks;
    }
  }

  return 1;
}

struct BlockSizes {
  int input_size;
  int output_size;
};

auto bsc_coder_encode_block(const unsigned char *input, unsigned char *output,
                            BlockSizes sizes, int coder) -> int {
  if (coder == LIBBSC_CODER_QLFC_STATIC) {
    return bsc_qlfc_static_encode_block(input, output, sizes.input_size,
                                        sizes.output_size);
  }

  return LIBBSC_BAD_PARAMETER;
}

void bsc_coder_split_blocks(const unsigned char *input, int length, int nBlocks,
                            int *blockStart, int *blockSize) {
  int rankSize = 0;
  for (int i = 1; i < length; i += 32) {
    if (*std::next(input, i) != *std::next(input, i - 1)) {
      rankSize++;
    }
  }

  if (rankSize > nBlocks) {
    int const blockRankSize = rankSize / nBlocks;

    *blockStart = 0;
    rankSize = 0;
    for (int id = 0, i = 1; i < length; i += 32) {
      if (*std::next(input, i) != *std::next(input, i - 1)) {
        rankSize++;
        if (rankSize == blockRankSize) {
          rankSize = 0;

          *std::next(blockSize, id) = i - *std::next(blockStart, id);
          id++;
          *std::next(blockStart, id) = i;

          if (id == nBlocks - 1) {
            break;
          }
        }
      }
    }
    *std::next(blockSize, nBlocks - 1) =
        length - *std::next(blockStart, nBlocks - 1);
  } else {
    for (int p = 0; p < nBlocks; ++p) {
      *std::next(blockStart, p) = (length / nBlocks) * p;
      *std::next(blockSize, p) =
          (p != nBlocks - 1) ? length / nBlocks
                             : length - ((length / nBlocks) * (nBlocks - 1));
    }
  }
}

auto bsc_coder_compress_serial(const unsigned char *input,
                               unsigned char *output, int length, int coder)
    -> int {
  if (bsc_coder_num_blocks(length) == 1) {
    int result = bsc_coder_encode_block(
        input, std::next(output, 1),
        BlockSizes{.input_size = length, .output_size = length - 1}, coder);
    if (result >= LIBBSC_NO_ERROR) {
      *output = 1;
      result += 1;
    }

    return result;
  }

  std::array<int, ALPHABET_SIZE> compressedStart{};
  std::array<int, ALPHABET_SIZE> compressedSize{};

  int const nBlocks = bsc_coder_num_blocks(length);
  int outputPtr = 1 + (8 * nBlocks);

  bsc_coder_split_blocks(input, length, nBlocks, compressedStart.data(),
                         compressedSize.data());

  *output = static_cast<unsigned char>(nBlocks);
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int const inputStart =
        compressedStart.at(static_cast<std::size_t>(blockId));
    int inputSize = compressedSize.at(static_cast<std::size_t>(blockId));
    int outputSize = inputSize;
    outputSize = std::min(outputSize, length - outputPtr);

    int result = bsc_coder_encode_block(
        std::next(input, inputStart), std::next(output, outputPtr),
        BlockSizes{.input_size = inputSize, .output_size = outputSize}, coder);
    if (result < LIBBSC_NO_ERROR) {
      if (outputPtr + inputSize >= length) {
        return LIBBSC_NOT_COMPRESSIBLE;
      }
      result = inputSize;
      std::memcpy(std::next(output, outputPtr), std::next(input, inputStart),
                  static_cast<std::size_t>(inputSize));
    }

    const std::size_t table_offset =
        1U + (8U * static_cast<std::size_t>(blockId));
    std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(table_offset)),
                &inputSize, sizeof(int));
    std::memcpy(
        std::next(output, static_cast<std::ptrdiff_t>(table_offset + 4U)),
        &result, sizeof(int));

    outputPtr += result;
  }

  return outputPtr;
}

} // namespace

auto bsc_coder_compress(const unsigned char *input, unsigned char *output,
                        int length, int coder, int features) -> int {
  if (coder != LIBBSC_CODER_QLFC_STATIC) {
    return LIBBSC_BAD_PARAMETER;
  }

  (void)features;

  return bsc_coder_compress_serial(input, output, length, coder);
}

namespace {

auto bsc_coder_decode_block(const unsigned char *input, unsigned char *output,
                            int coder) -> int {
  if (coder == LIBBSC_CODER_QLFC_STATIC) {
    return bsc_qlfc_static_decode_block(input, output);
  }

  return LIBBSC_BAD_PARAMETER;
}

} // namespace

auto bsc_coder_decompress(const unsigned char *input, unsigned char *output,
                          int coder, int features) -> int {
  if (coder != LIBBSC_CODER_QLFC_STATIC) {
    return LIBBSC_BAD_PARAMETER;
  }

  int const nBlocks = *input;
  if (nBlocks == 1) {
    return bsc_coder_decode_block(std::next(input, 1), output, coder);
  }

  std::array<int, ALPHABET_SIZE> decompressionResult{};

  (void)features;

  {
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      std::size_t inputPtr = 0;
      int inputSize = 0;
      std::size_t outputPtr = 0;
      int outputSize = 0;

      inputPtr += 1U + (8U * static_cast<std::size_t>(nBlocks));

      for (int p = 0; p < blockId; ++p) {
        const std::size_t table_offset =
            1U + (8U * static_cast<std::size_t>(p));
        std::memcpy(
            &inputSize,
            std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
            sizeof(int));
        std::memcpy(&outputSize,
                    std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                    sizeof(int));

        inputPtr += static_cast<std::size_t>(inputSize);
        outputPtr += static_cast<std::size_t>(outputSize);
      }

      const std::size_t table_offset =
          1U + (8U * static_cast<std::size_t>(blockId));
      std::memcpy(
          &inputSize,
          std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
          sizeof(int));
      std::memcpy(&outputSize,
                  std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                  sizeof(int));

      if (inputSize != outputSize) {
        decompressionResult.at(static_cast<std::size_t>(blockId)) =
            bsc_coder_decode_block(
                std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                coder);
      } else {
        decompressionResult.at(static_cast<std::size_t>(blockId)) = inputSize;
        std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                    std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                    static_cast<std::size_t>(inputSize));
      }
    }
  }

  int dataSize = 0;
  int result = LIBBSC_NO_ERROR;
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    if (decompressionResult.at(static_cast<std::size_t>(blockId)) <
        LIBBSC_NO_ERROR) {
      result = decompressionResult.at(static_cast<std::size_t>(blockId));
    }
    dataSize += decompressionResult.at(static_cast<std::size_t>(blockId));
  }

  return (result == LIBBSC_NO_ERROR) ? dataSize : result;
}

/* End coder.cpp */

/* Begin libbsc.cpp */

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




/* Begin lzp.h */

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

#ifndef _LIBBSC_LZP_H
#define _LIBBSC_LZP_H

#ifdef __cplusplus
extern "C" {
#endif

int bsc_lzp_compress(const unsigned char *input, unsigned char *output,
                     int length, int hashSize, int minLen, int features);

int bsc_lzp_decompress(const unsigned char *input, unsigned char *output,
                       int length, int hashSize, int minLen, int features);

#ifdef __cplusplus
}
#endif

#endif

/* End lzp.h */

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace {

template <typename T> auto offset_pointer(T *base, int offset) -> T * {
  return std::next(base, static_cast<std::ptrdiff_t>(offset));
}

inline void bsc_store32(unsigned char *bytes, int value) {
  memcpy(bytes, &value, sizeof(value));
}

inline auto bsc_load32(const unsigned char *bytes) -> int {
  int value = 0;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

inline auto bsc_load_u32(const unsigned char *bytes) -> unsigned int {
  unsigned int value = 0;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

auto has_extended_mode(int mode) -> bool {
  const auto bits = static_cast<unsigned int>(mode);
  return bits != (bits & 0xffU);
}

constexpr unsigned int mode_without_sorter_mask = 0xffffffe0U;

auto verify_data_checksum(const unsigned char *data, int size,
                          unsigned int expected, int features) -> int {
  return expected == bsc_adler32(data, size, features) ? LIBBSC_NO_ERROR
                                                       : LIBBSC_DATA_CORRUPT;
}

} // namespace

auto bsc_init_full(int features, void *(*malloc)(size_t size),
                   void *(*zero_malloc)(size_t size),
                   void (*free)(void *address)) -> int {
  int result = LIBBSC_NO_ERROR;

  if (result == LIBBSC_NO_ERROR) {
    result = bsc_platform_init(features, malloc, zero_malloc, free);
  }
  if (result == LIBBSC_NO_ERROR) {
    result = bsc_coder_init(features);
  }
  if (result == LIBBSC_NO_ERROR) {
    result = bsc_bwt_init(features);
  }

  return result;
}

auto bsc_init(int features) -> int {
  return bsc_init_full(features, nullptr, nullptr, nullptr);
}

auto bsc_store(const unsigned char *input, unsigned char *output, int length,
               int features) -> int {
  unsigned int const adler32_data = bsc_adler32(input, length, features);

  memmove(offset_pointer(output, LIBBSC_HEADER_SIZE), input, length);
  bsc_store32(offset_pointer(output, 0), length + LIBBSC_HEADER_SIZE);
  bsc_store32(offset_pointer(output, 4), length);
  bsc_store32(offset_pointer(output, 8), 0);
  bsc_store32(offset_pointer(output, 12), 0);
  bsc_store32(offset_pointer(output, 16), static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, 20), static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, 24),
              static_cast<int>(bsc_adler32(output, 24, features)));
  return length + LIBBSC_HEADER_SIZE;
}

namespace {

struct CompressionParameters {
  int length;
  int lzp_hash_size;
  int lzp_min_length;
  int block_sorter;
  int coder;
  int features;
};

auto bsc_compress_inplace(unsigned char *data,
                          const CompressionParameters &parameters) -> int {
  const int length = parameters.length;
  const int lzp_hash_size = parameters.lzp_hash_size;
  const int lzp_min_length = parameters.lzp_min_length;
  int blockSorter = parameters.block_sorter;
  const int coder = parameters.coder;
  const int features = parameters.features;
  std::array<int, 256> indexes{};
  unsigned char num_indexes = 0;

  int mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    mode += static_cast<int>(static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC)
                             << 5U);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (lzp_min_length != 0 || lzp_hash_size != 0) {
    if (lzp_min_length < 4 || lzp_min_length > 255) {
      return LIBBSC_BAD_PARAMETER;
    }
    if (lzp_hash_size < 10 || lzp_hash_size > 28) {
      return LIBBSC_BAD_PARAMETER;
    }
    mode += static_cast<int>(static_cast<unsigned int>(lzp_min_length) << 8U);
    mode += static_cast<int>(static_cast<unsigned int>(lzp_hash_size) << 16U);
  }
  constexpr int max_block_size = 2146435072;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(data, data, length, features);
  }

  unsigned int const adler32_data = bsc_adler32(data, length, features);

  int lzSize = length;
  if (has_extended_mode(mode)) {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(length));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    lzSize = bsc_lzp_compress(data, buffer, length, lzp_hash_size,
                              lzp_min_length, features);
    if (lzSize < LIBBSC_NO_ERROR) {
      lzSize = length;
      mode = static_cast<int>(static_cast<unsigned int>(mode) & 0xffU);
    } else {
      memcpy(data, buffer, lzSize);
    }

    bsc_free(buffer);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = static_cast<int>(
        (static_cast<unsigned int>(mode) & mode_without_sorter_mask) |
        static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT));
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index =
        bsc_bwt_encode(data, lzSize, &num_indexes, indexes.data(), features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (length < 64 * 1024) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize + 4096))) {
    int result = bsc_coder_compress(data, buffer, lzSize, coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(offset_pointer(data, LIBBSC_HEADER_SIZE), buffer, result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + 1 + (4 * num_indexes) >= length)) {
      return LIBBSC_NOT_COMPRESSIBLE;
    }
    {
      if (num_indexes > 0) {
        memcpy(offset_pointer(data, LIBBSC_HEADER_SIZE + result),
               indexes.data(), static_cast<std::size_t>(4) * num_indexes);
      }
      *offset_pointer(data, LIBBSC_HEADER_SIZE + result + (4 * num_indexes)) =
          num_indexes;
      result += 1 + (4 * num_indexes);
    }
    bsc_store32(offset_pointer(data, 0), result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(data, 4), length);
    bsc_store32(offset_pointer(data, 8), mode);
    bsc_store32(offset_pointer(data, 12), index);
    bsc_store32(offset_pointer(data, 16), static_cast<int>(adler32_data));
    bsc_store32(
        offset_pointer(data, 20),
        static_cast<int>(bsc_adler32(offset_pointer(data, LIBBSC_HEADER_SIZE),
                                     result, features)));
    bsc_store32(offset_pointer(data, 24),
                static_cast<int>(bsc_adler32(data, 24, features)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

} // namespace

auto bsc_compress(const unsigned char *input, unsigned char *output, int length,
                  int lzpHashSize, int lzpMinLen, int blockSorter, int coder,
                  int features) -> int {
  if (input == output) {
    return bsc_compress_inplace(output, CompressionParameters{
                                            .length = length,
                                            .lzp_hash_size = lzpHashSize,
                                            .lzp_min_length = lzpMinLen,
                                            .block_sorter = blockSorter,
                                            .coder = coder,
                                            .features = features,
                                        });
  }

  std::array<int, 256> indexes{};
  unsigned char num_indexes = 0;

  int mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    mode += static_cast<int>(static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC)
                             << 5U);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < 4 || lzpMinLen > 255) {
      return LIBBSC_BAD_PARAMETER;
    }
    if (lzpHashSize < 10 || lzpHashSize > 28) {
      return LIBBSC_BAD_PARAMETER;
    }
    mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen) << 8U);
    mode += static_cast<int>(static_cast<unsigned int>(lzpHashSize) << 16U);
  }
  constexpr int max_block_size = 1073741824;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(input, output, length, features);
  }
  int lzSize = 0;
  if (has_extended_mode(mode)) {
    lzSize = bsc_lzp_compress(input, output, length, lzpHashSize, lzpMinLen,
                              features);
    if (lzSize < LIBBSC_NO_ERROR) {
      mode = static_cast<int>(static_cast<unsigned int>(mode) & 0xffU);
    }
  }
  if (!has_extended_mode(mode)) {
    lzSize = length;
    memcpy(output, input, length);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = static_cast<int>(
        (static_cast<unsigned int>(mode) & mode_without_sorter_mask) |
        static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT));
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index =
        bsc_bwt_encode(output, lzSize, &num_indexes, indexes.data(), features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (length < 64 * 1024) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize + 4096))) {
    // LZP payload currently resides in `output`; encode it into `buffer`.
    const unsigned char *compressed_input = output;
    unsigned char *encoded_output = buffer;
    int result = bsc_coder_compress(compressed_input, encoded_output, lzSize,
                                    coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(offset_pointer(output, LIBBSC_HEADER_SIZE), encoded_output,
             result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + 1 + (4 * num_indexes) >= length)) {
      return bsc_store(input, output, length, features);
    }
    {
      if (num_indexes > 0) {
        memcpy(offset_pointer(output, LIBBSC_HEADER_SIZE + result),
               indexes.data(), static_cast<std::size_t>(4) * num_indexes);
      }
      *offset_pointer(output, LIBBSC_HEADER_SIZE + result + (4 * num_indexes)) =
          num_indexes;
      result += 1 + (4 * num_indexes);
    }
    bsc_store32(offset_pointer(output, 0), result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(output, 4), length);
    bsc_store32(offset_pointer(output, 8), mode);
    bsc_store32(offset_pointer(output, 12), index);
    bsc_store32(offset_pointer(output, 16),
                static_cast<int>(bsc_adler32(input, length, features)));
    bsc_store32(
        offset_pointer(output, 20),
        static_cast<int>(bsc_adler32(offset_pointer(output, LIBBSC_HEADER_SIZE),
                                     result, features)));
    bsc_store32(offset_pointer(output, 24),
                static_cast<int>(bsc_adler32(output, 24, features)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_block_info(const unsigned char *blockHeader, int headerSize,
                    int *pBlockSize, int *pDataSize, int features) -> int {
  if (headerSize < LIBBSC_HEADER_SIZE) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(blockHeader, 24)) !=
      bsc_adler32(blockHeader, 24, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const blockSize = bsc_load32(offset_pointer(blockHeader, 0));
  int const dataSize = bsc_load32(offset_pointer(blockHeader, 4));
  int const mode = bsc_load32(offset_pointer(blockHeader, 8));
  int const index = bsc_load32(offset_pointer(blockHeader, 12));

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

  int test_mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    test_mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    if (blockSorter > 0) {
      return LIBBSC_DATA_CORRUPT;
    }
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    test_mode += static_cast<int>(
        static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC) << 5U);
    break;

  default:
    if (coder > 0) {
      return LIBBSC_DATA_CORRUPT;
    }
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < 4 || lzpMinLen > 255) {
      return LIBBSC_DATA_CORRUPT;
    }
    if (lzpHashSize < 10 || lzpHashSize > 28) {
      return LIBBSC_DATA_CORRUPT;
    }
    test_mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen) << 8U);
    test_mode +=
        static_cast<int>(static_cast<unsigned int>(lzpHashSize) << 16U);
  }

  if (test_mode != mode) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (blockSize < LIBBSC_HEADER_SIZE ||
      blockSize > LIBBSC_HEADER_SIZE + dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (index < 0 || index > dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (pBlockSize != nullptr) {
    *pBlockSize = blockSize;
  }
  if (pDataSize != nullptr) {
    *pDataSize = dataSize;
  }

  return LIBBSC_NO_ERROR;
}

namespace {

struct DecompressionParameters {
  int input_size;
  int output_size;
  int features;
};

auto bsc_decompress_inplace(unsigned char *data,
                            const DecompressionParameters &parameters) -> int {
  const int inputSize = parameters.input_size;
  const int outputSize = parameters.output_size;
  const int features = parameters.features;
  std::array<int, 256> indexes{};
  int blockSize = 0;
  int dataSize = 0;

  int const info =
      bsc_block_info(data, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(data, 20)) !=
      bsc_adler32(offset_pointer(data, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(data, 8));
  if (mode == 0) {
    memmove(data, offset_pointer(data, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index = bsc_load32(offset_pointer(data, 12));
  auto const adler32_data =
      static_cast<unsigned int>(bsc_load32(offset_pointer(data, 16)));

  const unsigned char index_count = *offset_pointer(data, blockSize - 1);
  if (index_count > 0) {
    memcpy(indexes.data(),
           offset_pointer(data, blockSize - 1 - (4 * index_count)),
           static_cast<std::size_t>(4) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

  int lzSize = LIBBSC_NO_ERROR;
  {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(blockSize));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    memcpy(buffer, data, blockSize);

    lzSize = bsc_coder_decompress(offset_pointer(buffer, LIBBSC_HEADER_SIZE),
                                  data, coder, features);

    bsc_free(buffer);
  }
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result = bsc_bwt_decode(data, lzSize, primary_index, index_count,
                            indexes.data(), features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      memcpy(buffer, data, lzSize);
      result = bsc_lzp_decompress(buffer, data, lzSize, lzpHashSize, lzpMinLen,
                                  features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(data, dataSize, adler32_data, features);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(data, dataSize, adler32_data, features);
}

} // namespace

auto bsc_decompress(const unsigned char *input, int inputSize,
                    unsigned char *output, int outputSize, int features)
    -> int {
  std::array<int, 256> indexes{};

  if (input == output) {
    return bsc_decompress_inplace(output, DecompressionParameters{
                                              .input_size = inputSize,
                                              .output_size = outputSize,
                                              .features = features,
                                          });
  }

  int blockSize = 0;
  int dataSize = 0;

  int const info =
      bsc_block_info(input, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(input, 20)) !=
      bsc_adler32(offset_pointer(input, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(input, 8));
  if (mode == 0) {
    memcpy(output, offset_pointer(input, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index = bsc_load32(offset_pointer(input, 12));
  auto const adler32_data =
      static_cast<unsigned int>(bsc_load32(offset_pointer(input, 16)));

  const unsigned char index_count = *offset_pointer(input, blockSize - 1);
  if (index_count > 0) {
    memcpy(indexes.data(),
           offset_pointer(input, blockSize - 1 - (4 * index_count)),
           static_cast<std::size_t>(4) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

  int const lzSize = bsc_coder_decompress(
      offset_pointer(input, LIBBSC_HEADER_SIZE), output, coder, features);
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result = bsc_bwt_decode(output, lzSize, primary_index, index_count,
                            indexes.data(), features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      memcpy(buffer, output, lzSize);
      result = bsc_lzp_decompress(buffer, output, lzSize, lzpHashSize,
                                  lzpMinLen, features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(output, dataSize, adler32_data, features);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(output, dataSize, adler32_data, features);
}

/* End libbsc.cpp */

/* Begin lzp.cpp */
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

auto bsc_lzp_decompress_internal(const unsigned char *input,
                                 unsigned char *output, int length,
                                 LzpParameters parameters, int features)
    -> int {
  const auto [hashSize, minLen] = parameters;
  static_cast<void>(features);
  const std::span<const unsigned char> inputBytes(input,
                                                  static_cast<size_t>(length));
  int const nBlocks = inputBytes.front();

  if (nBlocks == 1) {
    const auto block = inputBytes.subspan(1);
    return bsc_lzp_decode_block(block.data(), std::to_address(block.end()),
                                hashSize, output, minLen);
  }

  std::array<int, ALPHABET_SIZE> decompressionResult{};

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
  static_cast<void>(features);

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

/* End lzp.cpp */

/* Begin platform.cpp */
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

#include <array>
#include <cstdlib>
#include <cstring>
#include <iterator>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

#if (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2)

#ifdef _MSC_VER
#include <intrin.h>
#endif

struct CpuRegisters {
  unsigned int eax = 0;
  unsigned int ebx = 0;
  unsigned int ecx = 0;
  unsigned int edx = 0;
};

void bsc_cpuid(CpuRegisters &regs, unsigned int level) {
#ifdef _MSC_VER
  std::array<int, 4> registers{};
  __cpuid(registers.data(), static_cast<int>(level));
  auto value = registers.begin();
  regs.eax = static_cast<unsigned int>(*value++);
  regs.ebx = static_cast<unsigned int>(*value++);
  regs.ecx = static_cast<unsigned int>(*value++);
  regs.edx = static_cast<unsigned int>(*value);
#else
  __asm__ __volatile__("xchg %%ebx, %%edi\n\t"
                       "cpuid\n\t"
                       "xchg %%ebx, %%edi"
                       : "=a"(regs.eax), "=D"(regs.ebx), "=c"(regs.ecx),
                         "=d"(regs.edx)
                       : "a"(level), "c"(0));
#endif
}

auto bsc_xgetbv() -> unsigned long long {
#ifdef _MSC_VER
  return _xgetbv(0);
#else
  unsigned int eax = 0;
  unsigned int edx = 0;
  __asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
  return (static_cast<unsigned long long>(edx) << 32U) | eax;
#endif
}

#endif

auto bsc_default_malloc(size_t size) -> void * {
#ifdef _WIN32
  return VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
#else
  return malloc(size);
#endif
}

auto bsc_default_zero_malloc(size_t size) -> void * {
#ifdef _WIN32
  return VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
#else
  return calloc(1, size);
#endif
}

auto bsc_wrap_zero_malloc(size_t size) -> void * {
  void *address = bsc_malloc(size);
  if (address != nullptr) {
    memset(address, 0, size);
  }
  return address;
}

void bsc_default_free(void *address) {
#ifdef _WIN32
  VirtualFree(address, 0, MEM_RELEASE);
#else
  free(address);
#endif
}

struct AllocatorFunctions {
  void *(*malloc_function)(size_t) = bsc_default_malloc;
  void *(*zero_malloc_function)(size_t) = bsc_default_zero_malloc;
  void (*free_function)(void *) = bsc_default_free;
};

auto allocator_functions() -> AllocatorFunctions & {
  static AllocatorFunctions functions;
  return functions;
}

} // namespace

auto bsc_get_cpu_features(void) -> int {
#if (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2)
  static int cpu_features = -1;
  if (cpu_features >= 0) {
    return cpu_features;
  }

  CpuRegisters regs;
  bsc_cpuid(regs, 0);
  if (regs.eax < 1U) {
    return cpu_features = LIBBSC_CPU_FEATURE_NONE;
  }

  bsc_cpuid(regs, 1);
  if ((regs.edx & (1U << 26U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_NONE;
  }
  if ((regs.ecx & (1U << 0U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE2;
  }
  if ((regs.ecx & (1U << 9U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE3;
  }
  if ((regs.ecx & (1U << 19U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSSE3;
  }
  if ((regs.ecx & (1U << 23U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE41;
  }
  if ((regs.ecx & (1U << 20U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE41;
  }
  if ((regs.ecx & (1U << 28U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }
  if ((regs.ecx & (1U << 27U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }
  constexpr unsigned long long avx_state_mask = 0x6ULL;
  if ((bsc_xgetbv() & avx_state_mask) != avx_state_mask) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }

  bsc_cpuid(regs, 0);
  if (regs.eax < 7U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX;
  }

  bsc_cpuid(regs, 7);
  if ((regs.ebx & (1U << 5U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX;
  }
  if ((regs.ebx & (1U << 16U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  if ((regs.ebx & (1U << 28U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  constexpr unsigned long long avx512_state_mask = 0xE0ULL;
  if ((bsc_xgetbv() & avx512_state_mask) != avx512_state_mask) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  if ((regs.ebx & (1U << 17U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }
  if ((regs.ebx & (1U << 31U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }
  if ((regs.ebx & (1U << 30U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }

  return cpu_features = LIBBSC_CPU_FEATURE_AVX512BW;
#else
  return LIBBSC_CPU_FEATURE;
#endif
}

auto bsc_malloc(size_t size) -> void * {
  return allocator_functions().malloc_function(size);
}

auto bsc_zero_malloc(size_t size) -> void * {
  return allocator_functions().zero_malloc_function(size);
}

void bsc_free(void *address) { allocator_functions().free_function(address); }

auto bsc_platform_init(int features, void *(*malloc)(size_t size),
                       void *(*zero_malloc)(size_t size),
                       void (*free)(void *address)) -> int {

  if (zero_malloc != nullptr) {
    allocator_functions().zero_malloc_function = zero_malloc;
  } else if (malloc != nullptr) {
    allocator_functions().zero_malloc_function = bsc_wrap_zero_malloc;
  }

  if (malloc != nullptr) {
    allocator_functions().malloc_function = malloc;
  }

  if (free != nullptr) {
    allocator_functions().free_function = free;
  }

  (void)features;
  return LIBBSC_NO_ERROR;
}

/* End platform.cpp */

/* Begin preprocessing.cpp */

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

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <memory>
#include <span>
#include <utility>

namespace {

using FeatureFlags = int;

template <typename T>
auto span_element(std::span<T> values, std::size_t index) -> T & {
  return *std::next(values.begin(), static_cast<std::ptrdiff_t>(index));
}

} // namespace

auto bsc_reverse_block(unsigned char *data_buffer, int length,
                       FeatureFlags features) -> int {
  if ((data_buffer == nullptr) || (length < 0)) {
    return LIBBSC_BAD_PARAMETER;
  }
  const std::span<unsigned char> bytes(data_buffer,
                                       static_cast<std::size_t>(length));

  (void)features;

  {
    for (int left = 0, right = length - 1; left < right; ++left, --right) {
      std::ranges::iter_swap(std::next(bytes.begin(), left),
                             std::next(bytes.begin(), right));
    }
  }

  return LIBBSC_NO_ERROR;
}

auto bsc_reorder_reverse(unsigned char *data_buffer, int length,
                         int record_size, FeatureFlags features) -> int {
  if (record_size <= 0) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (record_size == 1) {
    return LIBBSC_NO_ERROR;
  }
  if ((data_buffer == nullptr) || (length < 0)) {
    return LIBBSC_BAD_PARAMETER;
  }

  const std::unique_ptr<unsigned char, decltype(&bsc_free)> scratch(
      static_cast<unsigned char *>(bsc_malloc(length)), &bsc_free);
  if (scratch) {
    std::memcpy(scratch.get(), data_buffer, static_cast<std::size_t>(length));
    const std::span<const unsigned char> source(
        scratch.get(), static_cast<std::size_t>(length));
    const std::span<unsigned char> destination(
        data_buffer, static_cast<std::size_t>(length));
    const int chunk = length / record_size;

    const auto reorder_record = [&](int row) {
      for (int column = 0; column < record_size; ++column) {
        const auto source_index = (static_cast<std::size_t>(column) *
                                   static_cast<std::size_t>(chunk)) +
                                  static_cast<std::size_t>(row);
        const auto destination_index = (static_cast<std::size_t>(row) *
                                        static_cast<std::size_t>(record_size)) +
                                       static_cast<std::size_t>(column);
        span_element(destination, destination_index) =
            span_element(source, source_index);
      }
    };

    (void)features;

    {
      for (int row = 0; row < chunk; ++row) {
        reorder_record(row);
      }
    }

    return LIBBSC_NO_ERROR;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

/* End preprocessing.cpp */

/* Begin qlfc.cpp */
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


/* Begin coder_tables.h */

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

#ifndef _LIBBSC_CODER_TABLES_H
#define _LIBBSC_CODER_TABLES_H

#include "libbsc_rank_state_table.inc"

#include "libbsc_run_state_table.inc"

static INLINE int model_rank_state(const int contextRank4, const int contextRun,
                                   const int rankSizeHistory) {
  return model_rank_state_table[(contextRun << 11) | (contextRank4 << 3) |
                                (rankSizeHistory)];
}

static INLINE int model_run_state(const int contextRank0, const int contextRun,
                                  const int rank, const int runSizeHistory) {
  return model_run_state_table[(contextRank0 << 10) | (contextRun << 6) |
                               ((rank < 7 ? rank : 7) << 3) |
                               (runSizeHistory < 7 ? runSizeHistory : 7)];
}

#endif

/* End coder_tables.h */

/* Begin predictor.h */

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

#ifndef _LIBBSC_CODER_PREDICTOR_H
#define _LIBBSC_CODER_PREDICTOR_H

struct ProbabilityCounter {

public:
  static INLINE void UpdateBit(unsigned int bit, short &probability,
                               const int threshold0, const int adaptationRate0,
                               const int threshold1,
                               const int adaptationRate1) {
    int delta0 = probability * adaptationRate0 -
                 ((4096 - threshold0) * adaptationRate0 - 4095);
    int delta1 = probability * adaptationRate1 - (threshold1 * adaptationRate1);

    probability = probability - ((bit ? delta1 : delta0) >> 12);
  }

  static INLINE void UpdateBit0(short &probability, const int threshold,
                                const int adaptationRate) {
    probability = probability +
                  (((4096 - threshold - probability) * adaptationRate) >> 12);
  };

  static INLINE void UpdateBit1(short &probability, const int threshold,
                                const int adaptationRate) {
    probability =
        probability - (((probability - threshold) * adaptationRate) >> 12);
  };
};

#endif

/* End predictor.h */

/* Begin qlfc_model.h */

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

#ifndef _LIBBSC_QLFC_MODEL_H
#define _LIBBSC_QLFC_MODEL_H

const int F_RANK_TS_TH0 = -116;
const int F_RANK_TS_AR0 = 33;
const int F_RANK_TS_TH1 = -78;
const int F_RANK_TS_AR1 = 34;
const int F_RANK_TC_TH0 = -2;
const int F_RANK_TC_AR0 = 282;
const int F_RANK_TC_TH1 = 12;
const int F_RANK_TC_AR1 = 274;
const int F_RANK_TP_TH0 = 4;
const int F_RANK_TP_AR0 = 697;
const int F_RANK_TP_TH1 = 55;
const int F_RANK_TP_AR1 = 1185;
const int F_RANK_TM_LR0 = 17;
const int F_RANK_TM_LR1 = 14;
const int F_RANK_TM_LR2 = 1;

const int F_RANK_ES_TH0 = -177;
const int F_RANK_ES_AR0 = 23;
const int F_RANK_ES_TH1 = -370;
const int F_RANK_ES_AR1 = 11;
const int F_RANK_EC_TH0 = -14;
const int F_RANK_EC_AR0 = 271;
const int F_RANK_EC_TH1 = 3;
const int F_RANK_EC_AR1 = 308;
const int F_RANK_EP_TH0 = -3;
const int F_RANK_EP_AR0 = 788;
const int F_RANK_EP_TH1 = 135;
const int F_RANK_EP_AR1 = 1364;
const int F_RANK_EM_LR0 = 22;
const int F_RANK_EM_LR1 = 6;
const int F_RANK_EM_LR2 = 4;

const int F_RANK_MS_TH0 = -254;
const int F_RANK_MS_AR0 = 16;
const int F_RANK_MS_TH1 = -177;
const int F_RANK_MS_AR1 = 20;
const int F_RANK_MC_TH0 = -55;
const int F_RANK_MC_AR0 = 73;
const int F_RANK_MC_TH1 = -54;
const int F_RANK_MC_AR1 = 74;
const int F_RANK_MP_TH0 = -6;
const int F_RANK_MP_AR0 = 575;
const int F_RANK_MP_TH1 = 1670;
const int F_RANK_MP_AR1 = 1173;
const int F_RANK_MM_LR0 = 15;
const int F_RANK_MM_LR1 = 10;
const int F_RANK_MM_LR2 = 7;

const int F_RANK_PS_TH0 = -126;
const int F_RANK_PS_AR0 = 32;
const int F_RANK_PS_TH1 = -126;
const int F_RANK_PS_AR1 = 32;
const int F_RANK_PC_TH0 = -33;
const int F_RANK_PC_AR0 = 120;
const int F_RANK_PC_TH1 = -25;
const int F_RANK_PC_AR1 = 157;
const int F_RANK_PP_TH0 = -6;
const int F_RANK_PP_AR0 = 585;
const int F_RANK_PP_TH1 = 150;
const int F_RANK_PP_AR1 = 275;
const int F_RANK_PM_LR0 = 16;
const int F_RANK_PM_LR1 = 11;
const int F_RANK_PM_LR2 = 5;

const int F_RUN_TS_TH0 = -68;
const int F_RUN_TS_AR0 = 38;
const int F_RUN_TS_TH1 = -112;
const int F_RUN_TS_AR1 = 36;
const int F_RUN_TC_TH0 = -4;
const int F_RUN_TC_AR0 = 221;
const int F_RUN_TC_TH1 = -13;
const int F_RUN_TC_AR1 = 231;
const int F_RUN_TP_TH0 = 0;
const int F_RUN_TP_AR0 = 0;
const int F_RUN_TP_TH1 = 0;
const int F_RUN_TP_AR1 = 0;
const int F_RUN_TM_LR0 = 14;
const int F_RUN_TM_LR1 = 18;
const int F_RUN_TM_LR2 = 0;

const int F_RUN_ES_TH0 = -90;
const int F_RUN_ES_AR0 = 45;
const int F_RUN_ES_TH1 = -92;
const int F_RUN_ES_AR1 = 44;
const int F_RUN_EC_TH0 = -3;
const int F_RUN_EC_AR0 = 325;
const int F_RUN_EC_TH1 = -11;
const int F_RUN_EC_AR1 = 341;
const int F_RUN_EP_TH0 = 24;
const int F_RUN_EP_AR0 = 887;
const int F_RUN_EP_TH1 = -4;
const int F_RUN_EP_AR1 = 765;
const int F_RUN_EM_LR0 = 14;
const int F_RUN_EM_LR1 = 15;
const int F_RUN_EM_LR2 = 3;

const int F_RUN_MS_TH0 = -275;
const int F_RUN_MS_AR0 = 14;
const int F_RUN_MS_TH1 = -185;
const int F_RUN_MS_AR1 = 22;
const int F_RUN_MC_TH0 = -18;
const int F_RUN_MC_AR0 = 191;
const int F_RUN_MC_TH1 = -15;
const int F_RUN_MC_AR1 = 241;
const int F_RUN_MP_TH0 = -73;
const int F_RUN_MP_AR0 = 54;
const int F_RUN_MP_TH1 = -214;
const int F_RUN_MP_AR1 = 19;
const int F_RUN_MM_LR0 = 7;
const int F_RUN_MM_LR1 = 15;
const int F_RUN_MM_LR2 = 10;

struct QlfcStatisticalModel1 {

public:
  struct Rank {
    short StaticModel;
    short StateModel[ALPHABET_SIZE];
    short CharModel[ALPHABET_SIZE];

    struct Exponent {
      short StaticModel[8];
      short StateModel[ALPHABET_SIZE][8];
      short CharModel[ALPHABET_SIZE][8];
    } Exponent;

    struct Mantissa {
      short StaticModel[ALPHABET_SIZE];
      short StateModel[ALPHABET_SIZE][ALPHABET_SIZE];
      short CharModel[ALPHABET_SIZE][ALPHABET_SIZE];
    } Mantissa[8];

    struct Escape {
      short StaticModel[ALPHABET_SIZE];
      short StateModel[ALPHABET_SIZE][ALPHABET_SIZE];
      short CharModel[ALPHABET_SIZE][ALPHABET_SIZE];
    } Escape;

  } Rank;

  struct Run {
    short StaticModel;
    short StateModel[ALPHABET_SIZE];
    short CharModel[ALPHABET_SIZE];

    struct Exponent {
      short StaticModel[32];
      short StateModel[ALPHABET_SIZE][32];
      short CharModel[ALPHABET_SIZE][32];
    } Exponent;

    struct Mantissa {
      short StaticModel[32];
      short StateModel[ALPHABET_SIZE][32];
      short CharModel[ALPHABET_SIZE][32];
    } Mantissa[32];

  } Run;
};

int bsc_qlfc_init_static_model();
void bsc_qlfc_init_model(QlfcStatisticalModel1 *model);

#endif

/* End qlfc_model.h */

/* Begin rangecoder.h */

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

#ifndef _LIBBSC_CODER_RANGECODER_H
#define _LIBBSC_CODER_RANGECODER_H

#include <string.h>

class RangeCoder {

private:
  union ari {
    struct u {
      unsigned int low32;
      unsigned int carry;
    } u;
    unsigned long long low;
  } ari;

  unsigned int ari_code;
  unsigned int ari_ffnum;
  unsigned int ari_cache;
  unsigned int ari_range;

  const unsigned char *RESTRICT ari_input;
  unsigned char *RESTRICT ari_output;
  unsigned char *RESTRICT ari_outputEOB;
  unsigned char *RESTRICT ari_outputStart;

  INLINE void OutputShort(unsigned short s) {
    memcpy(ari_output, &s, sizeof(unsigned short));
    ari_output += sizeof(unsigned short);
  };

  INLINE unsigned short InputShort() {
    unsigned short s;
    memcpy(&s, ari_input, sizeof(unsigned short));
    ari_input += sizeof(unsigned short);
    return s;
  };

  NOINLINE unsigned int ShiftLowSlow() {
    if (ari.u.low32 < 0xffff0000U || ari.u.carry) {
      OutputShort(ari_cache + ari.u.carry);
      if (ari_ffnum) {
        unsigned short s = ari.u.carry - 1;
        do {
          OutputShort(s);
        } while (--ari_ffnum);
      }
      ari_cache = ari.u.low32 >> 16;
      ari.u.carry = 0;
    } else
      ari_ffnum++;
    ari.u.low32 <<= 16;

    return ari_range << 16;
  }

  NOINLINE unsigned int ShiftLow() {
    unsigned int ari_low32 = ari.u.low32;

    if (!ari_ffnum && ari_low32 < 0xffff0000U) {
      OutputShort(ari_cache + ari.u.carry);

      ari_cache = ari_low32 >> 16;
      ari.low = (unsigned int)(ari_low32 << 16);

      return ari_range << 16;
    }

    return ShiftLowSlow();
  }

public:
  INLINE bool CheckEOB() { return ari_output >= ari_outputEOB; }

  INLINE void InitEncoder(unsigned char *output, int outputSize) {
    ari_outputStart = output;
    ari_output = output;
    ari_outputEOB = output + outputSize - 16;
    ari.low = 0;
    ari_ffnum = 0;
    ari_cache = 0;
    ari_range = 0xffffffff;
  };

  INLINE int FinishEncoder() {
    if (ari_range < 0x10000) {
      ShiftLow();
    }

    ShiftLow();
    ShiftLow();
    ShiftLow();
    return (int)(ari_output - ari_outputStart);
  }

  template <int P = 12> INLINE void EncodeBit0(int probability) {
    if (ari_range < 0x10000) {
      ari_range = ShiftLow();
    }

    ari_range = (ari_range >> P) * probability;
  }

  template <int P = 12> INLINE void EncodeBit1(int probability) {
    if (ari_range < 0x10000) {
      ari_range = ShiftLow();
    }

    unsigned int range = (ari_range >> P) * probability;
    ari.low += range;
    ari_range -= range;
  }

  template <int P = 12>
  INLINE void EncodeBit(unsigned int bit, int probability) {
    if (ari_range < 0x10000) {
      ari_range = ShiftLow();
    }

    unsigned int range = (ari_range >> P) * probability;

    ari.low = ari.low + ((~bit + 1u) & range);
    ari_range = range + ((~bit + 1u) & (ari_range - range - range));
  }

  INLINE void EncodeBit(unsigned int bit) {
    if (bit)
      EncodeBit1(2048);
    else
      EncodeBit0(2048);
  };

  INLINE void EncodeWord(unsigned int word) {
    for (int bit = 31; bit >= 0; --bit) {
      EncodeBit(word & (1u << bit));
    }
  };

  INLINE void InitDecoder(const unsigned char *input) {
    ari_input = input;
    ari_code = 0;
    ari_range = 0xffffffff;
    ari_code = (ari_code << 16) | InputShort();
    ari_code = (ari_code << 16) | InputShort();
    ari_code = (ari_code << 16) | InputShort();
  };

  template <int P = 12> INLINE int PeakBit(int probability) {
    if (ari_range < 0x10000) {
      ari_range <<= 16;
      ari_code = (ari_code << 16) | InputShort();
    }

    return ari_code >= (ari_range >> P) * probability;
  }

  template <int P = 12> INLINE int DecodeBit(int probability) {
    if (ari_range < 0x10000) {
      ari_range <<= 16;
      ari_code = (ari_code << 16) | InputShort();
    }

    unsigned int range = (ari_range >> P) * probability;
    int bit = ari_code >= range;

    ari_range = bit ? ari_range - range : range;
    ari_code = bit ? ari_code - range : ari_code;

    return bit;
  }

  template <int P = 12> INLINE void DecodeBit0(int probability) {
    ari_range = (ari_range >> P) * probability;
  }

  template <int P = 12> INLINE void DecodeBit1(int probability) {
    unsigned int range = (ari_range >> P) * probability;
    ari_code -= range;
    ari_range -= range;
  }

  INLINE unsigned int DecodeBit() { return DecodeBit(2048); }

  INLINE unsigned int DecodeWord() {
    unsigned int word = 0;
    for (int bit = 31; bit >= 0; --bit) {
      word += word + DecodeBit();
    }
    return word;
  }
};

#endif

/* End rangecoder.h */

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

/* End qlfc.cpp */

/* Begin qlfc_model.cpp */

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


#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>

namespace {

auto static_model() -> QlfcStatisticalModel1 & {
  static QlfcStatisticalModel1 model;
  return model;
}

void fill_short_pattern(std::span<std::byte> destination, short value) {
  const auto pattern = std::as_bytes(std::span<const short>(&value, 1));
  for (std::size_t offset = 0; offset + pattern.size() <= destination.size();
       offset += pattern.size()) {
    std::ranges::copy(pattern,
                      destination.subspan(offset, pattern.size()).begin());
  }
}

} // namespace

auto bsc_qlfc_init_static_model() -> int {
  auto &model = static_model();
  fill_short_pattern(std::as_writable_bytes(std::span(&model.Rank, 1)), 2048);
  fill_short_pattern(std::as_writable_bytes(std::span(&model.Run, 1)), 2048);

  return LIBBSC_NO_ERROR;
}

void bsc_qlfc_init_model(QlfcStatisticalModel1 *model) {
  std::memcpy(model, &static_model(), sizeof(QlfcStatisticalModel1));
}

/* End qlfc_model.cpp */
