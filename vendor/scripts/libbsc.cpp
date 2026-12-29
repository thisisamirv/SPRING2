/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2024 Ilya Grebnov <ilya.grebnov@gmail.com>
   Copyright (c) 2009-2012 Ilya Grebnov <ilya.grebnov@gmail.com>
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

/* License: ../LICENSE (libbsc). */
#define LIBBSC_INTERNAL
#include "libbsc.h"
#include "resource/memory_budget.h"
#undef LIBBSC_INTERNAL
#include "libsais.h"

constexpr int LIBBSC_BLOCKSORTER_BWT = 1;
constexpr int LIBBSC_CODER_QLFC_STATIC = 1;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#ifdef LIBBSC_x86_64
#include <immintrin.h>
#elif defined(LIBBSC_AArch64)
#include <arm_neon.h>
#endif

#ifdef _WIN32
#include <fcntl.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#include <corecrt_share.h>
#else
#include <io.h>
#include <share.h>
#endif
#include <sys/stat.h>

#else
#include <cerrno>
#include <fcntl.h>
#ifdef __APPLE__
#include <sys/fcntl.h>
#endif
#include <sys/stat.h>  // IWYU pragma: keep
#include <sys/types.h> // IWYU pragma: keep
#include <unistd.h>
#endif

// Private helpers: internal to this translation unit.
namespace {

constexpr unsigned int kBitsPerByte =
    std::numeric_limits<unsigned char>::digits;
constexpr std::size_t kBscSampleIndexCapacity =
    static_cast<std::size_t>(std::numeric_limits<unsigned char>::max()) + 1;
constexpr int kBlockTableHeaderBytes = 1;
constexpr int kBlockTableEntryBytes = 8;
constexpr int kBlockTableCompressedSizeOffset = 4;

auto open_binary_input_cloexec(const char *path) -> std::FILE * {
#ifdef _WIN32
  int descriptor = -1;
  if (_sopen_s(&descriptor, path, _O_RDONLY | _O_BINARY | _O_NOINHERIT,
               _SH_DENYNO, _S_IREAD) != 0) {
    return nullptr;
  }
  // NOLINTNEXTLINE(misc-include-cleaner): _fdopen is declared by the C runtime.
  auto *const stream = _fdopen(descriptor, "rb");
  if (stream == nullptr) {
    _close(descriptor);
  }
  return stream;
#else
  int descriptor = -1;
  for (;;) {
    // POSIX open is variadic even when no creation mode is needed.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
    descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (descriptor != -1 || errno != EINTR) {
      break;
    }
  }
  if (descriptor == -1) {
    return nullptr;
  }
  // NOLINTNEXTLINE(misc-include-cleaner): fdopen is declared by the C runtime.
  auto *const stream = ::fdopen(descriptor, "rb");
  if (stream == nullptr) {
    close(descriptor);
  }
  return stream;
#endif
}

auto open_binary_output_cloexec(const char *path) -> std::FILE * {
#ifdef _WIN32
  int descriptor = -1;
  if (_sopen_s(&descriptor, path,
               _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY | _O_NOINHERIT,
               _SH_DENYNO, _S_IREAD | _S_IWRITE) != 0) {
    return nullptr;
  }
  // NOLINTNEXTLINE(misc-include-cleaner): _fdopen is declared by the C runtime.
  auto *const stream = _fdopen(descriptor, "wb");
  if (stream == nullptr) {
    _close(descriptor);
  }
  return stream;
#else
  // The creation mode is filtered by the process umask.
  constexpr mode_t mode =
      S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;
  constexpr int flags = O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC;
  int descriptor = -1;
  for (;;) {
    // POSIX open requires a variadic argument for the creation mode.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
    descriptor = open(path, flags, mode);
    if (descriptor != -1 || errno != EINTR) {
      break;
    }
  }
  if (descriptor == -1) {
    return nullptr;
  }
  // NOLINTNEXTLINE(misc-include-cleaner): fdopen is declared by the C runtime.
  auto *const stream = ::fdopen(descriptor, "wb");
  if (stream == nullptr) {
    close(descriptor);
  }
  return stream;
#endif
}

auto bsc_adler32(const unsigned char *input, int length) -> unsigned int;

auto bsc_bwt_encode(unsigned char *data, int length, unsigned char *index_count,
                    int *sample_indexes) -> int;

auto bsc_bwt_decode(unsigned char *data, int length, int primary_index,
                    unsigned char index_count, int *sample_indexes) -> int;

auto bsc_coder_decompress(const unsigned char *input, int inputSize,
                          unsigned char *output, int outputSize, int coder)
    -> int;

auto bsc_qlfc_static_encode_block(const unsigned char *input,
                                  unsigned char *output, int inputSize,
                                  int outputSize) -> int;

auto bsc_qlfc_static_decode_block(const unsigned char *input, int inputSize,
                                  unsigned char *output, int outputSize) -> int;

auto bsc_zero_malloc(size_t size) -> void *;

auto bsc_qlfc_init_static_model() -> int;

} // namespace

namespace {

auto bsc_lzp_compress_serial(const unsigned char *input, unsigned char *output,
                             int length, int hashSize, int minLen) -> int;
auto bsc_lzp_decompress_internal(const unsigned char *input,
                                 unsigned char *output, int length,
                                 int outputSize, int hashSize, int minLen)
    -> int;

} // namespace

constexpr std::uint32_t BASE = 65521UL;
constexpr int NMAX = 5504;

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

auto bsc_adler32(const unsigned char *input, int length) -> unsigned int {
  constexpr int kScalarChunkBytes = 16;
  constexpr unsigned int kAdlerChecksumHalfBits = 16U;
  unsigned int sum1 = 1;
  unsigned int sum2 = 0;

  if (length <= 0) {
    return sum1;
  }
  std::span<const unsigned char> data(input, static_cast<std::size_t>(length));

  while (length >= NMAX) {
    // NOLINTBEGIN(portability-simd-intrinsics)
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    constexpr int kVectorBytes = sizeof(__m256i);
    constexpr int kAdlerBatchBytes = 2 * kVectorBytes;
    constexpr int kAdlerBatchShift = 6;
    const __m256i tap1 = _mm256_setr_epi8(
        64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47,
        46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33);
    const __m256i tap2 = _mm256_setr_epi8(
        32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
        14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m256i zero = _mm256_setzero_si256();
    const __m256i ones = _mm256_set1_epi16(1);

    __m256i v_ps =
        _mm256_set_epi32(0, 0, 0, 0, 0, 0, 0,
                         static_cast<int>(sum1 * (NMAX / kAdlerBatchBytes)));
    __m256i v_s2 = _mm256_setzero_si256();
    __m256i v_s1 = _mm256_setzero_si256();

    for (int i = 0; i < NMAX / kAdlerBatchBytes; ++i) {
      __m256i bytes1;
      __m256i bytes2;
      std::memcpy(&bytes1, data.data(), sizeof(bytes1));
      std::memcpy(&bytes2, data.subspan(kVectorBytes).data(), sizeof(bytes2));

      v_ps = _mm256_add_epi32(v_ps, v_s1);

      v_s1 = _mm256_add_epi32(v_s1, _mm256_sad_epu8(bytes1, zero));
      v_s2 = _mm256_add_epi32(
          v_s2, _mm256_madd_epi16(_mm256_maddubs_epi16(bytes1, tap1), ones));

      v_s1 = _mm256_add_epi32(v_s1, _mm256_sad_epu8(bytes2, zero));
      v_s2 = _mm256_add_epi32(
          v_s2, _mm256_madd_epi16(_mm256_maddubs_epi16(bytes2, tap2), ones));

      data = data.subspan(kAdlerBatchBytes);
    }

    v_s2 = _mm256_add_epi32(v_s2, _mm256_slli_epi32(v_ps, kAdlerBatchShift));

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
    constexpr int kVectorBytes = sizeof(__m128i);
    constexpr int kAdlerBatchBytes = 2 * kVectorBytes;
    constexpr int kAdlerBatchShift = 5;
    const __m128i tap1 = _mm_setr_epi8(32, 31, 30, 29, 28, 27, 26, 25, 24, 23,
                                       22, 21, 20, 19, 18, 17);
    const __m128i tap2 =
        _mm_setr_epi8(16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m128i zero = _mm_setzero_si128();
    const __m128i ones = _mm_set1_epi16(1);

    __m128i v_ps = _mm_set_epi32(
        0, 0, 0, static_cast<int>(sum1 * (NMAX / kAdlerBatchBytes)));
    __m128i v_s2 = _mm_setzero_si128();
    __m128i v_s1 = _mm_setzero_si128();

    for (int i = 0; i < NMAX / kAdlerBatchBytes; ++i) {
      __m128i bytes1;
      __m128i bytes2;
      std::memcpy(&bytes1, data.data(), sizeof(bytes1));
      std::memcpy(&bytes2, data.subspan(kVectorBytes).data(), sizeof(bytes2));

      v_ps = _mm_add_epi32(v_ps, v_s1);

      v_s1 = _mm_add_epi32(v_s1, _mm_sad_epu8(bytes1, zero));
      v_s2 = _mm_add_epi32(
          v_s2, _mm_madd_epi16(_mm_maddubs_epi16(bytes1, tap1), ones));

      v_s1 = _mm_add_epi32(v_s1, _mm_sad_epu8(bytes2, zero));
      v_s2 = _mm_add_epi32(
          v_s2, _mm_madd_epi16(_mm_maddubs_epi16(bytes2, tap2), ones));

      data = data.subspan(kAdlerBatchBytes);
    }

    v_s2 = _mm_add_epi32(v_s2, _mm_slli_epi32(v_ps, kAdlerBatchShift));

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
    // NOLINTEND(portability-simd-intrinsics)
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    constexpr int kVectorBytes = sizeof(uint8x16_t);
    constexpr int kAdlerBatchBytes = 2 * kVectorBytes;
    constexpr int kAdlerBatchShift = 5;
    uint32x4_t v_s2 = make_uint32x4(0, 0, 0, sum1 * (NMAX / kAdlerBatchBytes));
    uint32x4_t v_s1 = make_uint32x4(0, 0, 0, 0);
    uint16x8_t v_column_sum_1 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_2 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_3 = vdupq_n_u16(0);
    uint16x8_t v_column_sum_4 = vdupq_n_u16(0);

    for (int i = 0; i < NMAX / kAdlerBatchBytes; ++i) {
      const uint8x16_t bytes1 = vld1q_u8(data.data());
      const uint8x16_t bytes2 = vld1q_u8(data.subspan(kVectorBytes).data());

      v_s2 = vaddq_u32(v_s2, v_s1);
      v_s1 = vpadalq_u16(v_s1, vpadalq_u8(vpaddlq_u8(bytes1), bytes2));

      v_column_sum_1 = vaddw_u8(v_column_sum_1, vget_low_u8(bytes1));
      v_column_sum_2 = vaddw_u8(v_column_sum_2, vget_high_u8(bytes1));
      v_column_sum_3 = vaddw_u8(v_column_sum_3, vget_low_u8(bytes2));
      v_column_sum_4 = vaddw_u8(v_column_sum_4, vget_high_u8(bytes2));

      data = data.subspan(kAdlerBatchBytes);
    }

    v_s2 = vshlq_n_u32(v_s2, kAdlerBatchShift);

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

    const uint32x2_t v_sum1 =
        vpadd_u32(vget_low_u32(v_s1), vget_high_u32(v_s1));
    const uint32x2_t v_sum2 =
        vpadd_u32(vget_low_u32(v_s2), vget_high_u32(v_s2));
    const uint32x2_t v_s1s2 = vpadd_u32(v_sum1, v_sum2);

    sum1 += vget_lane_u32(v_s1s2, 0);
    sum2 += vget_lane_u32(v_s1s2, 1);
#else
    for (int i = 0; i < NMAX / kScalarChunkBytes; ++i) {
      adler32_update(data.first<kScalarChunkBytes>(), sum1, sum2);
      data = data.subspan<kScalarChunkBytes>();
    }
#endif

    sum1 %= BASE;
    sum2 %= BASE;
    length -= NMAX;
  }

  while (length >= kScalarChunkBytes) {
    adler32_update(data.first<kScalarChunkBytes>(), sum1, sum2);
    data = data.subspan<kScalarChunkBytes>();
    length -= kScalarChunkBytes;
  }

  while (length > 0) {
    adler32_update(data.first<1>(), sum1, sum2);
    data = data.subspan<1>();
    length -= 1;
  }

  sum1 %= BASE;
  sum2 %= BASE;

  return sum1 | (sum2 << kAdlerChecksumHalfBits);
}

} // namespace

/* SPRING2 keep: legacy file-based BSC_decompress only. */

namespace spring::bsc {
namespace {

#pragma pack(push, 1)
struct BSC_BLOCK_HEADER {
  std::int64_t blockOffset;
  signed char recordSize;
  signed char sortingContexts;
};
#pragma pack(pop)

#define BSC_FSEEK std::fseek
#define BSC_FTELL std::ftell
#define BSC_FILEOFFSET long

struct BSC_BLOCK {
  BSC_FILEOFFSET offset = 0;
  signed char recordSize = 0;
  signed char sortingContexts = 0;
  int blockSize = 0;
  int dataSize = 0;
};

auto read_block(std::FILE *input, const char *infile, BSC_FILEOFFSET fileSize,
                int &bufferSize,
                std::unique_ptr<unsigned char, decltype(&bsc_free)> &buffer)
    -> BSC_BLOCK {
  BSC_BLOCK block;
  if ((std::feof(input) != 0) || (BSC_FTELL(input) == fileSize)) {
    return block;
  }

  BSC_BLOCK_HEADER header = {
      .blockOffset = 0,
      .recordSize = 0,
      .sortingContexts = 0,
  };
  if (std::fread(&header, sizeof(BSC_BLOCK_HEADER), 1, input) != 1) {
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
  if ((header.blockOffset < 0) ||
      (header.blockOffset > std::numeric_limits<BSC_FILEOFFSET>::max())) {
    throw std::runtime_error("BSC error - invalid output offset.");
  }
  block.offset = static_cast<BSC_FILEOFFSET>(header.blockOffset);

  std::array<unsigned char, LIBBSC_HEADER_SIZE> bscBlockHeader{};
  if (std::fread(bscBlockHeader.data(), LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (bsc_block_info(bscBlockHeader.data(), LIBBSC_HEADER_SIZE,
                     &block.blockSize, &block.dataSize) != LIBBSC_NO_ERROR) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  if (block.dataSize >
      std::numeric_limits<BSC_FILEOFFSET>::max() - block.offset) {
    throw std::runtime_error("BSC error - invalid output extent.");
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

  std::memcpy(buffer.get(), bscBlockHeader.data(), LIBBSC_HEADER_SIZE);
  if (std::fread(std::next(buffer.get(), LIBBSC_HEADER_SIZE),
                 block.blockSize - LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }
  return block;
}

void decompress_block(const BSC_BLOCK &block, unsigned char *buffer) {
  int result = bsc_decompress(buffer, block.blockSize, buffer, block.dataSize);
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
    result = bsc_reverse_block(buffer, block.dataSize);
    if (result != LIBBSC_NO_ERROR) {
      std::cerr << "\nInternal program error, please contact the author!\n";
      throw std::runtime_error("BSC error.");
    }
  }

  if (block.recordSize > 1) {
    result = bsc_reorder_reverse(buffer, block.dataSize, block.recordSize);
    if (result != LIBBSC_NO_ERROR) {
      if (result == LIBBSC_NOT_ENOUGH_MEMORY) {
        std::cerr << "\nNot enough memory! Please check README file for "
                     "more information.\n";
      } else {
        std::cerr << "\nInternal program error, please contact the author!\n";
      }
      throw std::runtime_error("BSC error.");
    }
  }
}

void write_block(std::FILE *output, const char *outfile, const BSC_BLOCK &block,
                 const unsigned char *buffer) {
  if (BSC_FSEEK(output, block.offset, SEEK_SET)) {
    std::cerr << "\nIO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (std::cmp_not_equal(std::fwrite(buffer, 1, block.dataSize, output),
                         block.dataSize)) {
    std::cerr << "\nIO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }
}

void Decompression(const char *infile, const char *outfile) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE *)> input_guard(
      open_binary_input_cloexec(infile), &std::fclose);
  std::FILE *fInput = input_guard.get();
  if (fInput == nullptr) {
    std::cerr << "Can't open input file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  const std::unique_ptr<std::FILE, int (*)(std::FILE *)> output_guard(
      open_binary_output_cloexec(outfile), &std::fclose);
  std::FILE *fOutput = output_guard.get();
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
  if (std::fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    std::cerr << "This is not bsc archive!\n";
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  std::unique_ptr<unsigned char, decltype(&bsc_free)> buffer(nullptr,
                                                             &bsc_free);
  std::uint64_t blocksRead = 0;
  std::uint64_t outputSize = 0;
  std::uint64_t outputEnd = 0;

  while (true) {
    const BSC_BLOCK block =
        read_block(fInput, infile, fileSize, bufferSize, buffer);
    if (block.dataSize == 0) {
      break;
    }
    decompress_block(block, buffer.get());
    write_block(fOutput, outfile, block, buffer.get());
    ++blocksRead;
    outputSize += static_cast<std::uint64_t>(block.dataSize);
    outputEnd =
        std::max(outputEnd, static_cast<std::uint64_t>(block.offset) +
                                static_cast<std::uint64_t>(block.dataSize));
  }

  if (std::cmp_not_equal(blocksRead, nBlocks) || (outputSize != outputEnd)) {
    throw std::runtime_error("BSC error - incomplete archive.");
  }

  if (BSC_FSEEK(fOutput, 0, SEEK_END)) {
    std::cerr << "IO error on file: " << outfile << "!\n";
    throw std::runtime_error("BSC error.");
  }
}

} // namespace

void BSC_decompress(const char *infile, const char *outfile) {
  if (bsc_init() != LIBBSC_NO_ERROR) {
    std::cerr << "\nInternal program error, please contact the author!\n";
    throw std::runtime_error("BSC error.");
  }
  Decompression(infile, outfile);
}

/* SPRING2 keep: legacy file-based BSC_str_array_decompress only. */

namespace {

#pragma pack(push, 1)
struct BSC_STR_ARRAY_BLOCK_HEADER {
  signed char recordSize;
  signed char sortingContexts;
};
#pragma pack(pop)

#define BSC_FSEEK std::fseek
#define BSC_FTELL std::ftell
#define BSC_FILEOFFSET long

struct BSC_STR_ARRAY_BLOCK {
  signed char recordSize = 0;
  signed char sortingContexts = 0;
  int blockSize = 0;
  int dataSize = 0;
};

auto read_str_array_block(
    std::FILE *input, const char *infile, BSC_FILEOFFSET fileSize,
    int &bufferSize,
    std::unique_ptr<unsigned char, decltype(&bsc_free)> &buffer)
    -> BSC_STR_ARRAY_BLOCK {
  BSC_STR_ARRAY_BLOCK block;
  if ((std::feof(input) != 0) || (BSC_FTELL(input) == fileSize)) {
    return block;
  }

  BSC_STR_ARRAY_BLOCK_HEADER header = {.recordSize = 0, .sortingContexts = 0};
  if (std::fread(&header, sizeof(BSC_STR_ARRAY_BLOCK_HEADER), 1, input) != 1) {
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
  if (std::fread(bscBlockHeader.data(), LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (bsc_block_info(bscBlockHeader.data(), LIBBSC_HEADER_SIZE,
                     &block.blockSize, &block.dataSize) != LIBBSC_NO_ERROR) {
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

  std::memcpy(buffer.get(), bscBlockHeader.data(), LIBBSC_HEADER_SIZE);
  if (std::fread(std::next(buffer.get(), LIBBSC_HEADER_SIZE),
                 block.blockSize - LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }
  return block;
}

void decompress_str_array_block(const BSC_STR_ARRAY_BLOCK &block,
                                unsigned char *buffer) {
  int result = bsc_decompress(buffer, block.blockSize, buffer, block.dataSize);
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
    result = bsc_reverse_block(buffer, block.dataSize);
    if (result != LIBBSC_NO_ERROR) {
      std::cerr << "\nInternal program error, please contact the author!\n";
      throw std::runtime_error("BSC error.");
    }
  }

  if (block.recordSize > 1) {
    result = bsc_reorder_reverse(buffer, block.dataSize, block.recordSize);
    if (result != LIBBSC_NO_ERROR) {
      if (result == LIBBSC_NOT_ENOUGH_MEMORY) {
        std::cerr << "\nNot enough memory! Please check README file for "
                     "more information.\n";
      } else {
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
  std::uint64_t expectedOutputSize = 0;
  for (const std::uint32_t length : lengths) {
    if (length >
        std::numeric_limits<std::uint64_t>::max() - expectedOutputSize) {
      throw std::runtime_error(
          "BSC decompression error - string array is too large.");
    }
    expectedOutputSize += length;
  }
  strings.front().resize(lengths.front());

  const std::unique_ptr<std::FILE, int (*)(std::FILE *)> input_guard(
      open_binary_input_cloexec(infile), &std::fclose);
  std::FILE *fInput = input_guard.get();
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
  if (std::fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    std::cerr << "This is not bsc archive!\n";
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  std::unique_ptr<unsigned char, decltype(&bsc_free)> buffer(nullptr,
                                                             &bsc_free);
  std::uint64_t blocksRead = 0;
  std::uint64_t outputSize = 0;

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
    ++blocksRead;
    outputSize += static_cast<std::uint64_t>(block.dataSize);
  }

  if (std::cmp_not_equal(blocksRead, nBlocks) ||
      (outputSize != expectedOutputSize)) {
    throw std::runtime_error("BSC error - incomplete archive.");
  }
}

} // namespace

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param) {
  if (bsc_init() != LIBBSC_NO_ERROR) {
    std::cerr << "\nInternal program error, please contact the author!\n";
    throw std::runtime_error("BSC error.");
  }
  Decompression(
      infile, std::span<std::string>(str_array_param, size_str_array_param),
      std::span<const uint32_t>(str_lengths_param, size_str_array_param));
}

} // namespace spring::bsc

/* SPRING2: CPU libsais BWT only (CUDA/libcubwt paths removed). */

namespace {

auto sampling_stride(int length) -> int {
  constexpr int kBwtTargetSampleCount = 8;
  constexpr unsigned int kByteShift = 8U;
  constexpr unsigned int kHalfWordShift = 16U;
  auto bits = static_cast<unsigned int>(length / kBwtTargetSampleCount);
  bits |= bits >> 1U;
  bits |= bits >> 2U;
  bits |= bits >> 4U;
  bits |= bits >> kByteShift;
  bits |= bits >> kHalfWordShift;
  return static_cast<int>((bits >> 1U) + 1U);
}

auto parallel_for_slot() -> std::atomic<bsc_parallel_for_fn> & {
  static std::atomic<bsc_parallel_for_fn> slot{nullptr};
  return slot;
}

// Runs fn(0..count-1), through the installed runner when there is one.
template <typename Fn> void run_indexed(const int count, Fn &fn) {
  const bsc_parallel_for_fn runner = parallel_for_slot().load();
  if (runner == nullptr || count < 2) {
    for (int index = 0; index < count; ++index) {
      fn(index);
    }
    return;
  }
  runner(
      count,
      [](void *context, int index) -> void {
        (*static_cast<Fn *>(context))(index);
      },
      &fn);
}

auto bsc_bwt_encode(unsigned char *data, int length, unsigned char *index_count,
                    int *sample_indexes) -> int {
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
      std::array<int, kBscSampleIndexCapacity> indexes{};
      const int stride = sampling_stride(length);

      index = libsais_bwt_aux(data, data, workspace.get(), length, stride,
                              indexes.data());

      if (index == 0) {
        *index_count = static_cast<unsigned char>((length - 1) / stride);
        index = indexes.front();
        for (int sample = 0; std::cmp_less(sample, *index_count); ++sample) {
          *std::next(sample_indexes, sample) =
              *std::next(indexes.begin(), sample + 1) - 1;
        }
      }
    } else {
      index = libsais_bwt(data, data, workspace.get(), length);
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
                    unsigned char index_count, int *sample_indexes) -> int {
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
      std::array<int, kBscSampleIndexCapacity> indexes{};
      indexes.front() = primary_index;
      for (int sample = 0; std::cmp_less(sample, index_count); ++sample) {
        const int sample_index = *std::next(sample_indexes, sample);
        if (sample_index < 0 || sample_index >= length) {
          return LIBBSC_DATA_CORRUPT;
        }
        *std::next(indexes.begin(), sample + 1) = sample_index + 1;
      }

      primary_index = libsais_unbwt_aux(data, data, workspace.get(), length,
                                        stride, indexes.data());
    } else {
      primary_index =
          libsais_unbwt(data, data, workspace.get(), length, primary_index);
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

INLINE auto bsc_num_blocks_for_length(int length) -> int {
  struct Entry {
    int blocks;
    int threshold;
  };

  constexpr int kThresholdScale = 65536;
  constexpr auto make_entry = [](int blocks) -> Entry {
    return {.blocks = blocks, .threshold = blocks * blocks * kThresholdScale};
  };
  static const std::array<Entry, 12> break_points = {
      make_entry(128), make_entry(96), make_entry(64), make_entry(48),
      make_entry(32),  make_entry(24), make_entry(16), make_entry(12),
      make_entry(8),   make_entry(6),  make_entry(4),  make_entry(2),
  };

  for (const Entry &point : break_points) {
    if (length >= point.threshold) {
      return point.blocks;
    }
  }

  return 1;
}

void bsc_coder_split_blocks(const unsigned char *input, int length, int nBlocks,
                            int *blockStart, int *blockSize) {
  constexpr int kRankSampleStride = 32;
  int rankSize = 0;
  for (int i = 1; i < length; i += kRankSampleStride) {
    if (*std::next(input, i) != *std::next(input, i - 1)) {
      rankSize++;
    }
  }

  if (rankSize > nBlocks) {
    int const blockRankSize = rankSize / nBlocks;

    *blockStart = 0;
    rankSize = 0;
    for (int id = 0, i = 1; i < length; i += kRankSampleStride) {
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
                               unsigned char *output, int length) -> int {
  if (bsc_num_blocks_for_length(length) == 1) {
    int result = bsc_qlfc_static_encode_block(
        input, std::next(output, kBlockTableHeaderBytes), length,
        length - kBlockTableHeaderBytes);
    if (result >= LIBBSC_NO_ERROR) {
      *output = 1;
      result += kBlockTableHeaderBytes;
    }

    return result;
  }

  std::array<int, ALPHABET_SIZE> compressedStart{};
  std::array<int, ALPHABET_SIZE> compressedSize{};

  int const nBlocks = bsc_num_blocks_for_length(length);
  int outputPtr = kBlockTableHeaderBytes + (kBlockTableEntryBytes * nBlocks);

  bsc_coder_split_blocks(input, length, nBlocks, compressedStart.data(),
                         compressedSize.data());

  *output = static_cast<unsigned char>(nBlocks);

  // With a parallel runner every block is first encoded against a limit of its
  // own input size. The sequential loop below applies the real limit, which
  // only shrinks near the end of the buffer; blocks whose limit differs are
  // encoded again exactly as before, so the output never depends on the runner.
  const bool useStaged = parallel_for_slot().load() != nullptr;
  std::array<std::vector<unsigned char>, ALPHABET_SIZE> staged;
  std::array<int, ALPHABET_SIZE> stagedResult{};
  if (useStaged) {
    auto encodeBlock = [&](int blockId) -> void {
      const auto slot = static_cast<std::size_t>(blockId);
      const int blockSize = compressedSize.at(slot);
      staged.at(slot).resize(static_cast<std::size_t>(blockSize));
      stagedResult.at(slot) = bsc_qlfc_static_encode_block(
          std::next(input, compressedStart.at(slot)), staged.at(slot).data(),
          blockSize, blockSize);
    };
    run_indexed(nBlocks, encodeBlock);
  }

  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int const inputStart =
        compressedStart.at(static_cast<std::size_t>(blockId));
    int inputSize = compressedSize.at(static_cast<std::size_t>(blockId));
    int outputSize = inputSize;
    outputSize = std::min(outputSize, length - outputPtr);

    int result = 0;
    if (useStaged && outputSize == inputSize) {
      const auto slot = static_cast<std::size_t>(blockId);
      result = stagedResult.at(slot);
      if (result >= LIBBSC_NO_ERROR) {
        std::memcpy(std::next(output, outputPtr), staged.at(slot).data(),
                    static_cast<std::size_t>(result));
      }
    } else {
      result = bsc_qlfc_static_encode_block(std::next(input, inputStart),
                                            std::next(output, outputPtr),
                                            inputSize, outputSize);
    }
    if (result < LIBBSC_NO_ERROR) {
      if (outputPtr + inputSize >= length) {
        return LIBBSC_NOT_COMPRESSIBLE;
      }
      result = inputSize;
      std::memcpy(std::next(output, outputPtr), std::next(input, inputStart),
                  static_cast<std::size_t>(inputSize));
    }

    const std::size_t table_offset =
        kBlockTableHeaderBytes +
        (kBlockTableEntryBytes * static_cast<std::size_t>(blockId));
    std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(table_offset)),
                &inputSize, sizeof(int));
    std::memcpy(
        std::next(output, static_cast<std::ptrdiff_t>(
                              table_offset + kBlockTableCompressedSizeOffset)),
        &result, sizeof(int));

    outputPtr += result;
  }

  return outputPtr;
}

auto bsc_coder_decompress(const unsigned char *input, int inputSize,
                          unsigned char *output, int outputSize, int coder)
    -> int {
  if (coder != LIBBSC_CODER_QLFC_STATIC) {
    return LIBBSC_BAD_PARAMETER;
  }

  if (inputSize < 1 || outputSize < 0) {
    return LIBBSC_DATA_CORRUPT;
  }
  int const nBlocks = *input;
  if (nBlocks == 1) {
    return bsc_qlfc_static_decode_block(
        std::next(input, kBlockTableHeaderBytes),
        inputSize - kBlockTableHeaderBytes, output, outputSize);
  }

  const int tableSize =
      kBlockTableHeaderBytes + (kBlockTableEntryBytes * nBlocks);
  if (nBlocks == 0 || tableSize > inputSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  int remainingInput = inputSize - tableSize;
  int remainingOutput = outputSize;
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int blockInputSize = 0;
    int blockOutputSize = 0;
    const int tableOffset =
        kBlockTableHeaderBytes + (kBlockTableEntryBytes * blockId);
    std::memcpy(&blockOutputSize, std::next(input, tableOffset), sizeof(int));
    std::memcpy(&blockInputSize,
                std::next(input, tableOffset + kBlockTableCompressedSizeOffset),
                sizeof(int));
    if (blockInputSize < 0 || blockOutputSize < 0 ||
        blockInputSize > remainingInput || blockOutputSize > remainingOutput) {
      return LIBBSC_DATA_CORRUPT;
    }
    remainingInput -= blockInputSize;
    remainingOutput -= blockOutputSize;
  }
  if (remainingInput != 0) {
    return LIBBSC_DATA_CORRUPT;
  }
  std::array<int, ALPHABET_SIZE> decompressionResult{};

  {
    // Block offsets come from prefix sums of the (already validated) size
    // table; the blocks themselves are independent and can run concurrently.
    struct block_job {
      std::size_t inputPtr;
      int inputSize;
      std::size_t outputPtr;
      int outputSize;
    };
    std::array<block_job, ALPHABET_SIZE> jobs{};
    std::size_t inputPtr =
        kBlockTableHeaderBytes +
        (kBlockTableEntryBytes * static_cast<std::size_t>(nBlocks));
    std::size_t outputPtr = 0;
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      const std::size_t table_offset =
          kBlockTableHeaderBytes +
          (kBlockTableEntryBytes * static_cast<std::size_t>(blockId));
      block_job &job = jobs.at(static_cast<std::size_t>(blockId));
      std::memcpy(
          &job.inputSize,
          std::next(input, static_cast<std::ptrdiff_t>(
                               table_offset + kBlockTableCompressedSizeOffset)),
          sizeof(int));
      std::memcpy(&job.outputSize,
                  std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                  sizeof(int));
      job.inputPtr = inputPtr;
      job.outputPtr = outputPtr;
      inputPtr += static_cast<std::size_t>(job.inputSize);
      outputPtr += static_cast<std::size_t>(job.outputSize);
    }

    auto decodeBlock = [&](int blockId) -> void {
      const auto slot = static_cast<std::size_t>(blockId);
      const block_job &job = jobs.at(slot);
      if (job.inputSize != job.outputSize) {
        decompressionResult.at(slot) = bsc_qlfc_static_decode_block(
            std::next(input, static_cast<std::ptrdiff_t>(job.inputPtr)),
            job.inputSize,
            std::next(output, static_cast<std::ptrdiff_t>(job.outputPtr)),
            job.outputSize);
      } else {
        decompressionResult.at(slot) = job.inputSize;
        std::memcpy(
            std::next(output, static_cast<std::ptrdiff_t>(job.outputPtr)),
            std::next(input, static_cast<std::ptrdiff_t>(job.inputPtr)),
            static_cast<std::size_t>(job.inputSize));
      }
    };
    run_indexed(nBlocks, decodeBlock);

    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      const auto slot = static_cast<std::size_t>(blockId);
      const block_job &job = jobs.at(slot);
      if (job.inputSize != job.outputSize &&
          decompressionResult.at(slot) >= 0 &&
          decompressionResult.at(slot) != job.outputSize) {
        return LIBBSC_DATA_CORRUPT;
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

constexpr int kBscBlockSizeOffset = 0;
constexpr int kBscDataSizeOffset = 4;
constexpr int kBscModeOffset = 8;
constexpr int kBscPrimaryIndexOffset = 12;
constexpr int kBscDataChecksumOffset = 16;
constexpr int kBscCompressedChecksumOffset = 20;
constexpr int kBscHeaderChecksumOffset = 24;
constexpr int kBscIndexCountBytes = 1;
constexpr int kBscUncompressedMode = 0;
constexpr unsigned kBscCoderShift = 5;
constexpr unsigned kBscCoderMask = 0x7U;
constexpr unsigned kBscBlockSorterMask = 0x1fU;
constexpr unsigned kBscLzpMinLengthShift = 8;
constexpr unsigned kBscLzpHashSizeShift = 16;
constexpr unsigned kBscModeByteMask = UINT8_MAX;
constexpr int kBscLzpMinLength = 128;
constexpr int kBscLzpHashSize = 16;
constexpr int kBscMinEncodedLzpLength = 4;
constexpr int kBscMaxEncodedLzpLength = 255;
constexpr int kBscMinEncodedLzpHashBits = 10;
constexpr int kBscMaxEncodedLzpHashBits = 28;
constexpr int kBscSampleIndexMinimumInputBytes = 64 * 1024;
constexpr int kBscSampleIndexBytes = 4;
constexpr int kBscCoderBufferExtraBytes = 4096;

template <typename T> auto offset_pointer(T *base, int offset) -> T * {
  return std::next(base, static_cast<std::ptrdiff_t>(offset));
}

inline void bsc_store32(unsigned char *bytes, int value) {
  std::memcpy(bytes, &value, sizeof(value));
}

inline auto bsc_load32(const unsigned char *bytes) -> int {
  int value = 0;
  std::memcpy(&value, bytes, sizeof(value));
  return value;
}

inline auto bsc_load_u32(const unsigned char *bytes) -> unsigned int {
  unsigned int value = 0;
  std::memcpy(&value, bytes, sizeof(value));
  return value;
}

auto has_extended_mode(int mode) -> bool {
  const auto bits = static_cast<unsigned int>(mode);
  return bits != (bits & kBscModeByteMask);
}

auto verify_data_checksum(const unsigned char *data, int size,
                          unsigned int expected) -> int {
  return expected == bsc_adler32(data, size) ? LIBBSC_NO_ERROR
                                             : LIBBSC_DATA_CORRUPT;
}

} // namespace

auto bsc_init() -> int { return bsc_qlfc_init_static_model(); }

void bsc_set_parallel_for(bsc_parallel_for_fn runner) {
  parallel_for_slot().store(runner);
}

auto bsc_get_parallel_for() -> bsc_parallel_for_fn {
  return parallel_for_slot().load();
}

auto bsc_store(const unsigned char *input, unsigned char *output, int length)
    -> int {
  unsigned int const adler32_data = bsc_adler32(input, length);

  std::memmove(offset_pointer(output, LIBBSC_HEADER_SIZE), input, length);
  bsc_store32(offset_pointer(output, kBscBlockSizeOffset),
              length + LIBBSC_HEADER_SIZE);
  bsc_store32(offset_pointer(output, kBscDataSizeOffset), length);
  bsc_store32(offset_pointer(output, kBscModeOffset), kBscUncompressedMode);
  bsc_store32(offset_pointer(output, kBscPrimaryIndexOffset), 0);
  bsc_store32(offset_pointer(output, kBscDataChecksumOffset),
              static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, kBscCompressedChecksumOffset),
              static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, kBscHeaderChecksumOffset),
              static_cast<int>(bsc_adler32(output, kBscHeaderChecksumOffset)));
  return length + LIBBSC_HEADER_SIZE;
}

namespace {

auto bsc_compress_inplace(unsigned char *data, int length, int lzp_hash_size,
                          int lzp_min_length) -> int {
  std::array<int, kBscSampleIndexCapacity> indexes{};
  unsigned char num_indexes = 0;

  int mode = static_cast<int>(
      static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT) |
      (static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC) << kBscCoderShift));

  if (lzp_min_length != 0 || lzp_hash_size != 0) {
    if (lzp_min_length != kBscLzpMinLength ||
        lzp_hash_size != kBscLzpHashSize) {
      return LIBBSC_BAD_PARAMETER;
    }
    mode += static_cast<int>(static_cast<unsigned int>(lzp_min_length)
                             << kBscLzpMinLengthShift);
    mode += static_cast<int>(static_cast<unsigned int>(lzp_hash_size)
                             << kBscLzpHashSizeShift);
  }
  constexpr int max_block_size = 2146435072;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(data, data, length);
  }

  unsigned int const adler32_data = bsc_adler32(data, length);

  int lzSize = length;
  if (has_extended_mode(mode)) {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(length));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    lzSize = bsc_lzp_compress_serial(data, buffer, length, lzp_hash_size,
                                     lzp_min_length);
    if (lzSize < LIBBSC_NO_ERROR) {
      lzSize = length;
      mode =
          static_cast<int>(static_cast<unsigned int>(mode) & kBscModeByteMask);
    } else {
      std::memcpy(data, buffer, lzSize);
    }

    bsc_free(buffer);
  }

  const int index = bsc_bwt_encode(data, lzSize, &num_indexes, indexes.data());

  if (length < kBscSampleIndexMinimumInputBytes) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(
          bsc_malloc(lzSize + kBscCoderBufferExtraBytes))) {
    int result = bsc_coder_compress_serial(data, buffer, lzSize);
    if (result >= LIBBSC_NO_ERROR) {
      std::memcpy(offset_pointer(data, LIBBSC_HEADER_SIZE), buffer, result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + kBscIndexCountBytes + (kBscSampleIndexBytes * num_indexes) >=
         length)) {
      return LIBBSC_NOT_COMPRESSIBLE;
    }
    {
      if (num_indexes > 0) {
        std::memcpy(
            offset_pointer(data, LIBBSC_HEADER_SIZE + result), indexes.data(),
            static_cast<std::size_t>(kBscSampleIndexBytes) * num_indexes);
      }
      *offset_pointer(data, LIBBSC_HEADER_SIZE + result +
                                (kBscSampleIndexBytes * num_indexes)) =
          num_indexes;
      result += kBscIndexCountBytes + (kBscSampleIndexBytes * num_indexes);
    }
    bsc_store32(offset_pointer(data, kBscBlockSizeOffset),
                result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(data, kBscDataSizeOffset), length);
    bsc_store32(offset_pointer(data, kBscModeOffset), mode);
    bsc_store32(offset_pointer(data, kBscPrimaryIndexOffset), index);
    bsc_store32(offset_pointer(data, kBscDataChecksumOffset),
                static_cast<int>(adler32_data));
    bsc_store32(offset_pointer(data, kBscCompressedChecksumOffset),
                static_cast<int>(bsc_adler32(
                    offset_pointer(data, LIBBSC_HEADER_SIZE), result)));
    bsc_store32(offset_pointer(data, kBscHeaderChecksumOffset),
                static_cast<int>(bsc_adler32(data, kBscHeaderChecksumOffset)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

} // namespace

auto bsc_compress(const unsigned char *input, unsigned char *output, int length,
                  int lzpHashSize, int lzpMinLen) -> int {
  if (input == output) {
    return bsc_compress_inplace(output, length, lzpHashSize, lzpMinLen);
  }

  std::array<int, kBscSampleIndexCapacity> indexes{};
  unsigned char num_indexes = 0;

  int mode = static_cast<int>(
      static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT) |
      (static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC) << kBscCoderShift));

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen != kBscLzpMinLength || lzpHashSize != kBscLzpHashSize) {
      return LIBBSC_BAD_PARAMETER;
    }
    mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen)
                             << kBscLzpMinLengthShift);
    mode += static_cast<int>(static_cast<unsigned int>(lzpHashSize)
                             << kBscLzpHashSizeShift);
  }
  constexpr int max_block_size = 1073741824;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(input, output, length);
  }
  int lzSize = 0;
  if (has_extended_mode(mode)) {
    lzSize =
        bsc_lzp_compress_serial(input, output, length, lzpHashSize, lzpMinLen);
    if (lzSize < LIBBSC_NO_ERROR) {
      mode =
          static_cast<int>(static_cast<unsigned int>(mode) & kBscModeByteMask);
    }
  }
  if (!has_extended_mode(mode)) {
    lzSize = length;
    std::memcpy(output, input, length);
  }

  const int index =
      bsc_bwt_encode(output, lzSize, &num_indexes, indexes.data());

  if (length < kBscSampleIndexMinimumInputBytes) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(
          bsc_malloc(lzSize + kBscCoderBufferExtraBytes))) {
    // LZP payload currently resides in `output`; encode it into `buffer`.
    const unsigned char *compressed_input = output;
    unsigned char *encoded_output = buffer;
    int result =
        bsc_coder_compress_serial(compressed_input, encoded_output, lzSize);
    if (result >= LIBBSC_NO_ERROR) {
      std::memcpy(offset_pointer(output, LIBBSC_HEADER_SIZE), encoded_output,
                  result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + kBscIndexCountBytes + (kBscSampleIndexBytes * num_indexes) >=
         length)) {
      return bsc_store(input, output, length);
    }
    {
      if (num_indexes > 0) {
        std::memcpy(
            offset_pointer(output, LIBBSC_HEADER_SIZE + result), indexes.data(),
            static_cast<std::size_t>(kBscSampleIndexBytes) * num_indexes);
      }
      *offset_pointer(output, LIBBSC_HEADER_SIZE + result +
                                  (kBscSampleIndexBytes * num_indexes)) =
          num_indexes;
      result += kBscIndexCountBytes + (kBscSampleIndexBytes * num_indexes);
    }
    bsc_store32(offset_pointer(output, kBscBlockSizeOffset),
                result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(output, kBscDataSizeOffset), length);
    bsc_store32(offset_pointer(output, kBscModeOffset), mode);
    bsc_store32(offset_pointer(output, kBscPrimaryIndexOffset), index);
    bsc_store32(offset_pointer(output, kBscDataChecksumOffset),
                static_cast<int>(bsc_adler32(input, length)));
    bsc_store32(offset_pointer(output, kBscCompressedChecksumOffset),
                static_cast<int>(bsc_adler32(
                    offset_pointer(output, LIBBSC_HEADER_SIZE), result)));
    bsc_store32(
        offset_pointer(output, kBscHeaderChecksumOffset),
        static_cast<int>(bsc_adler32(output, kBscHeaderChecksumOffset)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_block_info(const unsigned char *blockHeader, int headerSize,
                    int *pBlockSize, int *pDataSize) -> int {
  if (headerSize < LIBBSC_HEADER_SIZE) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(blockHeader, kBscHeaderChecksumOffset)) !=
      bsc_adler32(blockHeader, kBscHeaderChecksumOffset)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const blockSize =
      bsc_load32(offset_pointer(blockHeader, kBscBlockSizeOffset));
  int const dataSize =
      bsc_load32(offset_pointer(blockHeader, kBscDataSizeOffset));
  int const mode = bsc_load32(offset_pointer(blockHeader, kBscModeOffset));
  int const index =
      bsc_load32(offset_pointer(blockHeader, kBscPrimaryIndexOffset));

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize =
      static_cast<int>((mode_bits >> kBscLzpHashSizeShift) & kBscModeByteMask);
  int const lzpMinLen =
      static_cast<int>((mode_bits >> kBscLzpMinLengthShift) & kBscModeByteMask);
  int const coder =
      static_cast<int>((mode_bits >> kBscCoderShift) & kBscCoderMask);
  int const blockSorter = static_cast<int>(mode_bits & kBscBlockSorterMask);

  int test_mode = 0;

  if (blockSorter == LIBBSC_BLOCKSORTER_BWT) {
    test_mode = LIBBSC_BLOCKSORTER_BWT;
  } else if (blockSorter > 0) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (coder == LIBBSC_CODER_QLFC_STATIC) {
    test_mode += static_cast<int>(
        static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC) << kBscCoderShift);
  } else if (coder > 0) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < kBscMinEncodedLzpLength ||
        lzpMinLen > kBscMaxEncodedLzpLength) {
      return LIBBSC_DATA_CORRUPT;
    }
    if (lzpHashSize < kBscMinEncodedLzpHashBits ||
        lzpHashSize > kBscMaxEncodedLzpHashBits) {
      return LIBBSC_DATA_CORRUPT;
    }
    test_mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen)
                                  << kBscLzpMinLengthShift);
    test_mode += static_cast<int>(static_cast<unsigned int>(lzpHashSize)
                                  << kBscLzpHashSizeShift);
  }

  if (test_mode != mode) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (blockSize < LIBBSC_HEADER_SIZE || dataSize < 0 ||
      blockSize - LIBBSC_HEADER_SIZE > dataSize ||
      (mode == kBscUncompressedMode &&
       blockSize - LIBBSC_HEADER_SIZE != dataSize)) {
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

auto bsc_decompress_inplace(unsigned char *data, int inputSize, int outputSize)
    -> int {
  std::array<int, kBscSampleIndexCapacity> indexes{};
  int blockSize = 0;
  int dataSize = 0;

  int const info = bsc_block_info(data, inputSize, &blockSize, &dataSize);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(data, kBscCompressedChecksumOffset)) !=
      bsc_adler32(offset_pointer(data, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(data, kBscModeOffset));
  if (mode == kBscUncompressedMode) {
    std::memmove(data, offset_pointer(data, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index =
      bsc_load32(offset_pointer(data, kBscPrimaryIndexOffset));
  auto const adler32_data = static_cast<unsigned int>(
      bsc_load32(offset_pointer(data, kBscDataChecksumOffset)));

  if (blockSize <= LIBBSC_HEADER_SIZE) {
    return LIBBSC_DATA_CORRUPT;
  }
  const unsigned char index_count =
      *offset_pointer(data, blockSize - kBscIndexCountBytes);
  const int coderSize = blockSize - LIBBSC_HEADER_SIZE - kBscIndexCountBytes -
                        (kBscSampleIndexBytes * index_count);
  if (coderSize < 1) {
    return LIBBSC_DATA_CORRUPT;
  }
  if (index_count > 0) {
    std::memcpy(indexes.data(),
                offset_pointer(data, blockSize - kBscIndexCountBytes -
                                         (kBscSampleIndexBytes * index_count)),
                static_cast<std::size_t>(kBscSampleIndexBytes) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize =
      static_cast<int>((mode_bits >> kBscLzpHashSizeShift) & kBscModeByteMask);
  int const lzpMinLen =
      static_cast<int>((mode_bits >> kBscLzpMinLengthShift) & kBscModeByteMask);
  int const coder =
      static_cast<int>((mode_bits >> kBscCoderShift) & kBscCoderMask);
  int const blockSorter = static_cast<int>(mode_bits & kBscBlockSorterMask);

  int lzSize = LIBBSC_NO_ERROR;
  {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(blockSize));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    std::memcpy(buffer, data, blockSize);

    lzSize = bsc_coder_decompress(offset_pointer(buffer, LIBBSC_HEADER_SIZE),
                                  coderSize, data, dataSize, coder);

    bsc_free(buffer);
  }
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  if (blockSorter != LIBBSC_BLOCKSORTER_BWT) {
    return LIBBSC_DATA_CORRUPT;
  }
  int result =
      bsc_bwt_decode(data, lzSize, primary_index, index_count, indexes.data());
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      std::memcpy(buffer, data, lzSize);
      result = bsc_lzp_decompress_internal(buffer, data, lzSize, dataSize,
                                           lzpHashSize, lzpMinLen);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(data, dataSize, adler32_data);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(data, dataSize, adler32_data);
}

} // namespace

auto bsc_decompress(const unsigned char *input, int inputSize,
                    unsigned char *output, int outputSize) -> int {
  std::array<int, kBscSampleIndexCapacity> indexes{};

  if (input == output) {
    return bsc_decompress_inplace(output, inputSize, outputSize);
  }

  int blockSize = 0;
  int dataSize = 0;

  int const info = bsc_block_info(input, inputSize, &blockSize, &dataSize);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(input, kBscCompressedChecksumOffset)) !=
      bsc_adler32(offset_pointer(input, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(input, kBscModeOffset));
  if (mode == kBscUncompressedMode) {
    std::memcpy(output, offset_pointer(input, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index =
      bsc_load32(offset_pointer(input, kBscPrimaryIndexOffset));
  auto const adler32_data = static_cast<unsigned int>(
      bsc_load32(offset_pointer(input, kBscDataChecksumOffset)));

  if (blockSize <= LIBBSC_HEADER_SIZE) {
    return LIBBSC_DATA_CORRUPT;
  }
  const unsigned char index_count =
      *offset_pointer(input, blockSize - kBscIndexCountBytes);
  const int coderSize = blockSize - LIBBSC_HEADER_SIZE - kBscIndexCountBytes -
                        (kBscSampleIndexBytes * index_count);
  if (coderSize < 1) {
    return LIBBSC_DATA_CORRUPT;
  }
  if (index_count > 0) {
    std::memcpy(indexes.data(),
                offset_pointer(input, blockSize - kBscIndexCountBytes -
                                          (kBscSampleIndexBytes * index_count)),
                static_cast<std::size_t>(kBscSampleIndexBytes) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize =
      static_cast<int>((mode_bits >> kBscLzpHashSizeShift) & kBscModeByteMask);
  int const lzpMinLen =
      static_cast<int>((mode_bits >> kBscLzpMinLengthShift) & kBscModeByteMask);
  int const coder =
      static_cast<int>((mode_bits >> kBscCoderShift) & kBscCoderMask);
  int const blockSorter = static_cast<int>(mode_bits & kBscBlockSorterMask);

  int const lzSize =
      bsc_coder_decompress(offset_pointer(input, LIBBSC_HEADER_SIZE), coderSize,
                           output, dataSize, coder);
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  if (blockSorter != LIBBSC_BLOCKSORTER_BWT) {
    return LIBBSC_DATA_CORRUPT;
  }
  int result = bsc_bwt_decode(output, lzSize, primary_index, index_count,
                              indexes.data());
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      std::memcpy(buffer, output, lzSize);
      result = bsc_lzp_decompress_internal(buffer, output, lzSize, dataSize,
                                           lzpHashSize, lzpMinLen);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(output, dataSize, adler32_data);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(output, dataSize, adler32_data);
}

namespace {

constexpr unsigned char LIBBSC_LZP_MATCH_FLAG = 0xf2;
constexpr unsigned char kLzpEscapedMatchFlag = 255;
constexpr int kLengthChunk = 254;
constexpr int kLzpContextBytes = 4;
constexpr unsigned kLzpHashProbeCount = 4U;
constexpr std::ptrdiff_t kLzpInputLookaheadBytes = 32;
constexpr std::ptrdiff_t kLzpOutputMarginBytes = 8;
constexpr unsigned kLzpHashMixHighShift = 15U;
constexpr unsigned kLzpHashMixLowShift = 3U;
#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))
constexpr unsigned kLzpWideMixShift = 12U;
constexpr unsigned kLzpWideMixLowShift = 3U;
constexpr unsigned kLzpWideHalfBits = 32U;
constexpr int kLzpFastDecodeMaxHashBits = 17;
#endif

enum class MatchKind : unsigned char { none, good, bad };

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
INLINE auto copy_match(InputIterator &input, InputIterator inputEnd, int minLen,
                       OutputCursor reference, OutputCursor &output,
                       OutputCursor outputEnd) -> bool {
  const auto remaining = outputEnd - output;
  if (minLen < 0 || minLen > remaining) {
    return false;
  }
  auto len = static_cast<OutputCursor::difference_type>(minLen);
  while (true) {
    if (input == inputEnd || *input > remaining - len) {
      return false;
    }
    const auto chunk = *input++;
    len += chunk;
    if (chunk != kLengthChunk) {
      break;
    }
  }
  const auto matchEnd = output + len;
  while (output < matchEnd) {
    *output++ = *reference++;
  }
  return true;
}

template <typename InputIterator, typename OutputIterator>
INLINE void emit_unmatched(InputIterator &input, OutputIterator &output) {
  ++input;
  if (*output++ == LIBBSC_LZP_MATCH_FLAG) {
    *output++ = kLzpEscapedMatchFlag;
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
         (static_cast<unsigned int>(*std::prev(position, kLzpContextBytes - 2))
          << kBitsPerByte) |
         (static_cast<unsigned int>(*std::prev(position, kLzpContextBytes - 1))
          << (static_cast<unsigned int>(kLzpContextBytes - 2) * kBitsPerByte)) |
         (static_cast<unsigned int>(*std::prev(position, kLzpContextBytes))
          << (static_cast<unsigned int>(kLzpContextBytes - 1) * kBitsPerByte));
}

#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))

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
  const auto outputEOB = outputEnd - kLzpOutputMarginBytes;
  const auto inputMinLenEnd = inputEnd - minLen - kLzpInputLookaheadBytes;

  auto heuristic = input;
  std::uint64_t heuristic_v =
      (input < inputMinLenEnd) ? load_unaligned<std::uint64_t>(heuristic) : 0;

  for (int i = 0; i < kLzpContextBytes; ++i) {
    *output++ = *input++;
  }

  {
    while ((input < inputMinLenEnd) && (output < outputEOB)) {
      auto next8 =
          load_input<std::uint64_t>(inputBytes, input, -kLzpContextBytes);
      store_unaligned(output,
                      static_cast<unsigned int>(next8 >> kLzpWideHalfBits));
      next8 = bsc_byteswap_uint64(next8);

      int value = 0;
      int matchOffset = 0;
      MatchKind matchKind = MatchKind::none;
      const auto mix =
          (((next8 >> kLzpWideMixShift) ^ next8) >> kLzpWideMixLowShift) ^
          next8;
      for (unsigned int probe = 0; probe < kLzpHashProbeCount; ++probe) {
        const auto probeOffset = static_cast<int>(probe);
        const auto index = static_cast<unsigned int>(
            (mix >> ((4U - probe) * kBitsPerByte)) & mask);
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
        if (value > 0 && static_cast<unsigned char>(
                             next8 >> ((3U - probe) * kBitsPerByte)) ==
                             LIBBSC_LZP_MATCH_FLAG) {
          matchOffset = probeOffset + 1;
          matchKind = MatchKind::bad;
          break;
        }
      }

      if (matchKind == MatchKind::none) {
        input += kLzpContextBytes;
        output += kLzpContextBytes;
        continue;
      }
      input += matchOffset;
      output += matchOffset;
      if (matchKind == MatchKind::bad) {
        *output++ = kLzpEscapedMatchFlag;
        continue;
      }

      {
        const auto reference = inputStart + value;

        if (((heuristic - input) > 0) &&
            (heuristic_v !=
             load_unaligned<std::uint64_t>(reference + (heuristic - input)))) {
          emit_unmatched(input, output);
          continue;
        }

        std::int64_t len = sizeof(T);

        for (; input + len < inputMinLenEnd; len += sizeof(std::uint64_t)) {
          const auto difference =
              load_input<std::uint64_t>(inputBytes, input, len) ^
              load_input<std::uint64_t>(inputBytes, reference, len);
          if (difference != 0) {
            len += bsc_bit_scan_forward64(difference) /
                   static_cast<int>(kBitsPerByte);
            break;
          }
        }

        if (len < minLen) {
          heuristic = input + len;
          heuristic_v = load_unaligned<std::uint64_t>(heuristic);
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
      unsigned int const index = ((context >> kLzpHashMixHighShift) ^ context ^
                                  (context >> kLzpHashMixLowShift)) &
                                 mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << kBitsPerByte) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = kLzpEscapedMatchFlag;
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
  if ((load_input<unsigned int>(inputBytes, input, minLen - kLzpContextBytes) ==
       load_input<unsigned int>(inputBytes, reference,
                                minLen - kLzpContextBytes)) &&
      (load_unaligned<unsigned int>(input) ==
       load_unaligned<unsigned int>(reference)))
#else
  if ((std::memcmp(std::to_address(input + minLen - kLzpContextBytes),
                   std::to_address(reference + minLen - kLzpContextBytes),
                   sizeof(unsigned int)) == 0) &&
      (std::memcmp(std::to_address(input), std::to_address(reference),
                   sizeof(unsigned int)) == 0))
#endif
  {
#ifndef LIBBSC_NO_UNALIGNED_ACCESS
    if ((heuristic > input) &&
        (load_unaligned<unsigned int>(heuristic) !=
         load_unaligned<unsigned int>(reference + (heuristic - input))))
#else
    if ((heuristic > input) &&
        (std::memcmp(std::to_address(heuristic),
                     std::to_address(reference + (heuristic - input)),
                     sizeof(unsigned int)) != 0))
#endif
    {
      return false;
    }

    int len = kLzpContextBytes;
    for (; input + len < inputMinLenEnd; len += sizeof(unsigned int)) {
#ifndef LIBBSC_NO_UNALIGNED_ACCESS
      if (load_input<unsigned int>(inputBytes, input, len) !=
          load_input<unsigned int>(inputBytes, reference, len)) {
        break;
      }
#else
      if (std::memcmp(std::to_address(input + len),
                      std::to_address(reference + len),
                      sizeof(unsigned int)) != 0)
        break;
#endif
    }

    if (len < minLen) {
      heuristic = input + len;
      return false;
    }

#ifndef LIBBSC_NO_UNALIGNED_ACCESS
    len += (load_input<std::uint16_t>(inputBytes, input, len) ==
            load_input<std::uint16_t>(inputBytes, reference, len))
               ? static_cast<int>(sizeof(std::uint16_t))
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
  const auto outputEOB = outputEnd - kLzpOutputMarginBytes;

  auto heuristic = input;
  const auto inputMinLenEnd = inputEnd - minLen - kLzpInputLookaheadBytes;

  for (int i = 0; i < kLzpContextBytes; ++i) {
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
      unsigned int const index = ((context >> kLzpHashMixHighShift) ^ context ^
                                  (context >> kLzpHashMixLowShift)) &
                                 mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      if (!try_generic_match(matchState, value)) {
        unsigned char const next = *output++ = *input++;
        context = (context << kBitsPerByte) | next;
        if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
          *output++ = kLzpEscapedMatchFlag;
        }
      }
    }
  }

  {
    unsigned int context = context_before(input);

    while ((input < inputEnd) && (output < outputEOB)) {
      unsigned int const index = ((context >> kLzpHashMixHighShift) ^ context ^
                                  (context >> kLzpHashMixLowShift)) &
                                 mask;
      int const value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) = static_cast<int>(input - inputStart);

      unsigned char const next = *output++ = *input++;
      context = (context << kBitsPerByte) | next;
      if (next == LIBBSC_LZP_MATCH_FLAG && value > 0) {
        *output++ = kLzpEscapedMatchFlag;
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
  if (inputEnd - input - minLen < kLzpInputLookaheadBytes ||
      outputEnd - output <= kLzpOutputMarginBytes) {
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
    result = bsc_lzp_encode_large<std::uint64_t>(
        input, inputEnd, output, outputEnd,
        (1U << static_cast<unsigned int>(hashSize)) - 1U, lookup, minLen);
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

template <typename InputIterator> struct LzpDecodeState {
  InputIterator input{};
  InputIterator inputEnd{};
  OutputCursor output{nullptr};
  OutputCursor outputStart{nullptr};
  OutputCursor outputEnd{nullptr};
  std::span<int> lookup;
  unsigned int mask = 0;
  int minLen = 0;
};

#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))
template <typename InputIterator>
auto decode_lzp_fast(LzpDecodeState<InputIterator> &state) -> bool {
  auto &[input, inputEnd, output, outputStart, outputEnd, lookup, mask,
         minLen] = state;
  auto prev4 = load_unaligned<unsigned int>(output - kLzpContextBytes);

  while (inputEnd - input > 2 * kLzpContextBytes &&
         outputEnd - output >= kLzpContextBytes) {
    const auto next4 = load_unaligned<unsigned int>(input);
    store_unaligned(output, next4);
    std::uint64_t const next8 = bsc_byteswap_uint64(
        (static_cast<std::uint64_t>(next4) << kLzpWideHalfBits) | prev4);

    int value = 0;
    int matchOffset = -1;
    const auto mix =
        (((next8 >> kLzpWideMixShift) ^ next8) >> kLzpWideMixLowShift) ^ next8;
    for (unsigned int probe = 0; probe < kLzpHashProbeCount; ++probe) {
      const auto probeOffset = static_cast<int>(probe);
      const auto index = static_cast<unsigned int>(
          (mix >> ((4U - probe) * kBitsPerByte)) & mask);
      value = lookup_entry(lookup, index);
      lookup_entry(lookup, index) =
          static_cast<int>(output - outputStart + probeOffset);
      if (static_cast<unsigned char>(next8 >> ((3U - probe) * kBitsPerByte)) ==
              LIBBSC_LZP_MATCH_FLAG &&
          value > 0) {
        matchOffset = probeOffset;
        break;
      }
    }
    if (matchOffset < 0) {
      prev4 = next4;
      input += kLzpContextBytes;
      output += kLzpContextBytes;
      continue;
    }
    input += matchOffset + 1;
    output += matchOffset;

    if (*input != kLzpEscapedMatchFlag) {
      if (!copy_match(input, inputEnd, minLen, outputStart + value, output,
                      outputEnd)) {
        return false;
      }
    } else {
      input++;
      output++;
    }
    prev4 = load_unaligned<unsigned int>(output - kLzpContextBytes);
  }
  return true;
}
#endif

template <typename InputIterator>
auto decode_lzp_remaining(LzpDecodeState<InputIterator> &state) -> int {
  auto &[input, inputEnd, output, outputStart, outputEnd, lookup, mask,
         minLen] = state;
  unsigned int context = context_before(output);

  while (input < inputEnd) {
    if (output == outputEnd) {
      return LIBBSC_DATA_CORRUPT;
    }
    unsigned int const index = ((context >> kLzpHashMixHighShift) ^ context ^
                                (context >> kLzpHashMixLowShift)) &
                               mask;
    int const value = lookup_entry(lookup, index);
    lookup_entry(lookup, index) = static_cast<int>(output - outputStart);
    if (*input == LIBBSC_LZP_MATCH_FLAG && value > 0) {
      input++;
      if (input == inputEnd) {
        return LIBBSC_UNEXPECTED_EOB;
      }
      if (*input != kLzpEscapedMatchFlag) {
        if (!copy_match(input, inputEnd, minLen, outputStart + value, output,
                        outputEnd)) {
          return LIBBSC_DATA_CORRUPT;
        }
        context = context_before(output);
      } else {
        input++;
        context =
            (context << kBitsPerByte) | (*output++ = LIBBSC_LZP_MATCH_FLAG);
      }
    } else {
      context = (context << kBitsPerByte) | (*output++ = *input++);
    }
  }
  return static_cast<int>(output - outputStart);
}

auto bsc_lzp_decode_block(const unsigned char *RESTRICT inputPtr,
                          const unsigned char *inputEndPtr, int hashSize,
                          unsigned char *RESTRICT outputPtr, int outputSize,
                          int minLen) -> int {
  if (inputEndPtr - inputPtr < kLzpContextBytes ||
      outputSize < kLzpContextBytes) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  const std::span<const unsigned char> inputBytes(
      inputPtr, static_cast<size_t>(inputEndPtr - inputPtr));
  const auto output = OutputCursor(outputPtr);
  const auto lookupSize = size_t{1} << static_cast<unsigned int>(hashSize);
  const std::unique_ptr<int, decltype(&bsc_free)> lookupStorage(
      static_cast<int *>(bsc_zero_malloc(lookupSize * sizeof(int))), &bsc_free);
  if (!lookupStorage) {
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }
  LzpDecodeState state{
      .input = inputBytes.begin(),
      .inputEnd = inputBytes.end(),
      .output = output,
      .outputStart = output,
      .outputEnd = output + outputSize,
      .lookup = std::span<int>(lookupStorage.get(), lookupSize),
      .mask = (1U << static_cast<unsigned int>(hashSize)) - 1U,
      .minLen = minLen,
  };

  for (int i = 0; i < kLzpContextBytes; ++i) {
    *state.output++ = *state.input++;
  }

#if !defined(LIBBSC_NO_UNALIGNED_ACCESS) &&                                    \
    (defined(LIBBSC_x86_64) || defined(LIBBSC_AArch64))
  if (hashSize <= kLzpFastDecodeMaxHashBits && !decode_lzp_fast(state)) {
    return LIBBSC_DATA_CORRUPT;
  }
#endif
  return decode_lzp_remaining(state);
}

auto bsc_lzp_compress_serial(const unsigned char *input, unsigned char *output,
                             int length, int hashSize, int minLen) -> int {
  if (length < 2) {
    return LIBBSC_NOT_COMPRESSIBLE;
  }
  const std::span<const unsigned char> inputBytes(input,
                                                  static_cast<size_t>(length));
  const std::span<unsigned char> outputBytes(output,
                                             static_cast<size_t>(length));
  if (bsc_num_blocks_for_length(length) == 1) {
    const auto outputBlock = outputBytes.subspan(
        kBlockTableHeaderBytes, static_cast<size_t>(length - 2));
    int result = bsc_lzp_encode_block(
        inputBytes.data(), std::to_address(inputBytes.end()),
        outputBlock.data(), std::to_address(outputBlock.end()), hashSize,
        minLen);
    if (result >= LIBBSC_NO_ERROR) {
      result = (outputBytes.front() = 1, result + kBlockTableHeaderBytes);
    }

    return result;
  }

  int const nBlocks = bsc_num_blocks_for_length(length);
  int const chunkSize = length / nBlocks;
  int outputPtr = kBlockTableHeaderBytes + (kBlockTableEntryBytes * nBlocks);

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
      std::memcpy(outputBlock.data(), inputBlock.data(), inputSize);
    }

    const auto header = outputBytes.subspan(
        kBlockTableHeaderBytes +
            (kBlockTableEntryBytes * static_cast<size_t>(blockId)),
        kBlockTableEntryBytes);
    std::memcpy(header.data(), &inputSize, sizeof(int));
    std::memcpy(header.subspan(kBlockTableCompressedSizeOffset).data(), &result,
                sizeof(int));

    outputPtr += result;
  }

  return outputPtr;
}

auto bsc_lzp_decompress_internal(const unsigned char *input,
                                 unsigned char *output, int length,
                                 int outputSize, int hashSize, int minLen)
    -> int {
  if (length <= 0 || outputSize < 0) {
    return LIBBSC_DATA_CORRUPT;
  }
  const std::span<const unsigned char> inputBytes(input,
                                                  static_cast<size_t>(length));
  int const nBlocks = inputBytes.front();

  if (nBlocks == 1) {
    const auto block = inputBytes.subspan(kBlockTableHeaderBytes);
    return bsc_lzp_decode_block(block.data(), std::to_address(block.end()),
                                hashSize, output, outputSize, minLen);
  }

  const auto tableSize = kBlockTableHeaderBytes +
                         (kBlockTableEntryBytes * static_cast<size_t>(nBlocks));
  if (nBlocks == 0 || tableSize > inputBytes.size()) {
    return LIBBSC_DATA_CORRUPT;
  }
  size_t inputOffset = tableSize;
  size_t outputOffset = 0;
  const auto outputCapacity = static_cast<size_t>(outputSize);
  const std::span<unsigned char> outputBytes(output, outputCapacity);
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int blockInputSize = 0;
    int blockOutputSize = 0;
    const auto header = inputBytes.subspan(
        kBlockTableHeaderBytes +
            (kBlockTableEntryBytes * static_cast<size_t>(blockId)),
        kBlockTableEntryBytes);
    std::memcpy(&blockOutputSize, header.data(), sizeof(int));
    std::memcpy(&blockInputSize,
                header.subspan(kBlockTableCompressedSizeOffset).data(),
                sizeof(int));
    if (blockInputSize < 0 || blockOutputSize < 0 ||
        static_cast<size_t>(blockInputSize) > inputBytes.size() - inputOffset ||
        static_cast<size_t>(blockOutputSize) > outputCapacity - outputOffset) {
      return LIBBSC_DATA_CORRUPT;
    }
    const auto block =
        inputBytes.subspan(inputOffset, static_cast<size_t>(blockInputSize));
    auto *blockOutput = outputBytes.subspan(outputOffset).data();
    if (blockInputSize != blockOutputSize) {
      const int result =
          bsc_lzp_decode_block(block.data(), std::to_address(block.end()),
                               hashSize, blockOutput, blockOutputSize, minLen);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != blockOutputSize) {
        return LIBBSC_DATA_CORRUPT;
      }
    } else {
      std::memcpy(blockOutput, block.data(),
                  static_cast<size_t>(blockInputSize));
    }
    inputOffset += static_cast<size_t>(blockInputSize);
    outputOffset += static_cast<size_t>(blockOutputSize);
  }
  if (inputOffset != inputBytes.size()) {
    return LIBBSC_DATA_CORRUPT;
  }
  return static_cast<int>(outputOffset);
}

} // namespace

auto bsc_malloc(size_t size) -> void * {
  return spring_memory_budget_malloc(size);
}

namespace {

auto bsc_zero_malloc(size_t size) -> void * {
  return spring_memory_budget_calloc(1, size);
}

} // namespace

void bsc_free(void *address) { spring_memory_budget_free(address); }

namespace {

template <typename T>
auto span_element(std::span<T> values, std::size_t index) -> T & {
  return *std::next(values.begin(), static_cast<std::ptrdiff_t>(index));
}

} // namespace

auto bsc_reverse_block(unsigned char *data_buffer, int length) -> int {
  if ((data_buffer == nullptr) || (length < 0)) {
    return LIBBSC_BAD_PARAMETER;
  }
  const std::span<unsigned char> bytes(data_buffer,
                                       static_cast<std::size_t>(length));

  {
    for (int left = 0, right = length - 1; left < right; ++left, --right) {
      std::ranges::iter_swap(std::next(bytes.begin(), left),
                             std::next(bytes.begin(), right));
    }
  }

  return LIBBSC_NO_ERROR;
}

auto bsc_reorder_reverse(unsigned char *data_buffer, int length,
                         int record_size) -> int {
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

    {
      for (int row = 0; row < chunk; ++row) {
        reorder_record(row);
      }
    }

    return LIBBSC_NO_ERROR;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

namespace {

#include "../tables/libbsc_rank_state_table.inc"

#include "../tables/libbsc_run_state_table.inc"

constexpr unsigned kRankStateRunShift = 11U;
constexpr unsigned kRankStateRankShift = 3U;
constexpr unsigned kRunStateRankZeroShift = 10U;
constexpr unsigned kRunStateRunShift = 6U;
constexpr unsigned kRunStateRankShift = 3U;
constexpr int kRunStateFieldMaximum = 7;

INLINE auto model_rank_state(const int contextRank4, const int contextRun,
                             const int rankSizeHistory) -> int {
  const auto table_index =
      (static_cast<unsigned int>(contextRun) << kRankStateRunShift) |
      (static_cast<unsigned int>(contextRank4) << kRankStateRankShift) |
      static_cast<unsigned int>(rankSizeHistory);
  return *std::next(std::data(model_rank_state_table),
                    static_cast<std::ptrdiff_t>(table_index));
}

INLINE auto model_run_state(const int contextRank0, const int contextRun,
                            const int rank, const int runSizeHistory) -> int {
  const auto table_index =
      (static_cast<unsigned int>(contextRank0) << kRunStateRankZeroShift) |
      (static_cast<unsigned int>(contextRun) << kRunStateRunShift) |
      (static_cast<unsigned int>(
           rank < kRunStateFieldMaximum ? rank : kRunStateFieldMaximum)
       << kRunStateRankShift) |
      static_cast<unsigned int>(runSizeHistory < kRunStateFieldMaximum
                                    ? runSizeHistory
                                    : kRunStateFieldMaximum);
  return *std::next(std::data(model_run_state_table),
                    static_cast<std::ptrdiff_t>(table_index));
}

constexpr int kProbabilityScale = 4096;
constexpr int kProbabilityRounding = 4095;

// Floor division by 4096, identical to an arithmetic right shift by 12.
INLINE auto shift_right_12(int value) -> int {
  return value >= 0 ? value / kProbabilityScale
                    : -1 - ((-1 - value) / kProbabilityScale);
}

struct ProbabilityCounter {
public:
  static INLINE void UpdateBit(unsigned int bit, std::int16_t &probability,
                               const int threshold0, const int adaptationRate0,
                               const int threshold1,
                               const int adaptationRate1) {
    const int delta0 = (probability * adaptationRate0) -
                       (((kProbabilityScale - threshold0) * adaptationRate0) -
                        kProbabilityRounding);
    const int delta1 =
        (probability * adaptationRate1) - (threshold1 * adaptationRate1);

    probability = static_cast<std::int16_t>(
        probability - shift_right_12(bit != 0U ? delta1 : delta0));
  }

  static INLINE void UpdateBit0(std::int16_t &probability, const int threshold,
                                const int adaptationRate) {
    probability = static_cast<std::int16_t>(
        probability +
        shift_right_12((kProbabilityScale - threshold - probability) *
                       adaptationRate));
  };

  static INLINE void UpdateBit1(std::int16_t &probability, const int threshold,
                                const int adaptationRate) {
    probability = static_cast<std::int16_t>(
        probability -
        shift_right_12((probability - threshold) * adaptationRate));
  };
};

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

// Preserve the original contiguous model layout used by the range coder.
template <std::size_t Columns>
using QlfcModelTable =
    std::array<std::array<std::int16_t, Columns>, ALPHABET_SIZE>;
using QlfcModelRow = std::array<std::int16_t, ALPHABET_SIZE>;
constexpr std::size_t kQlfcRankBitContexts = 8;
constexpr std::size_t kQlfcSimdAlignmentBytes = 64;
constexpr std::size_t kQlfcRunBitContexts = 32;
constexpr int kQlfcMaxRunExponent = 31;
constexpr int kUniformProbability = 2048;
constexpr int kBinaryContextRadix = 2;
constexpr int kRankContextRadix = 4;
constexpr int kThreeWayContextMaximum = 3;

struct QlfcStatisticalModel1 {

public:
  struct Rank {
    std::int16_t StaticModel{};
    QlfcModelRow StateModel{};
    QlfcModelRow CharModel{};

    struct Exponent {
      std::array<std::int16_t, kQlfcRankBitContexts> StaticModel{};
      QlfcModelTable<kQlfcRankBitContexts> StateModel{};
      QlfcModelTable<kQlfcRankBitContexts> CharModel{};
    } Exponent;

    struct MantissaModel {
      QlfcModelRow StaticModel{};
      QlfcModelTable<ALPHABET_SIZE> StateModel{};
      QlfcModelTable<ALPHABET_SIZE> CharModel{};
    };
    std::array<MantissaModel, kQlfcRankBitContexts> Mantissa{};

    struct Escape {
      QlfcModelRow StaticModel{};
      QlfcModelTable<ALPHABET_SIZE> StateModel{};
      QlfcModelTable<ALPHABET_SIZE> CharModel{};
    } Escape;

  } Rank;

  struct Run {
    std::int16_t StaticModel{};
    QlfcModelRow StateModel{};
    QlfcModelRow CharModel{};

    struct Exponent {
      std::array<std::int16_t, kQlfcRunBitContexts> StaticModel{};
      QlfcModelTable<kQlfcRunBitContexts> StateModel{};
      QlfcModelTable<kQlfcRunBitContexts> CharModel{};
    } Exponent;

    struct MantissaModel {
      std::array<std::int16_t, kQlfcRunBitContexts> StaticModel{};
      QlfcModelTable<kQlfcRunBitContexts> StateModel{};
      QlfcModelTable<kQlfcRunBitContexts> CharModel{};
    };
    std::array<MantissaModel, kQlfcRunBitContexts> Mantissa{};

  } Run;
};

auto bsc_qlfc_init_model(QlfcStatisticalModel1 *model) -> void;

// `ari_low` keeps the carry in bits 32..63 and the low word in bits 0..31; this
// preserves the established encoder/decoder bitstream.
class RangeCoder {

private:
  static constexpr unsigned int kCarryThreshold = 0xFFFF0000U;
  static constexpr unsigned int kRangeInitial = 0xFFFFFFFFU;
  static constexpr unsigned int kRangeChunkBits = 16U;
  static constexpr unsigned int kRangeWordBits = 32U;
  static constexpr unsigned int kProbabilityBits = 12U;
  static constexpr unsigned int kRangeMinimum = 1U << kRangeChunkBits;
  static constexpr int kEncoderOutputMargin = 16;

  std::uint64_t ari_low = 0U;

  unsigned int ari_code = 0U;
  unsigned int ari_ffnum = 0U;
  unsigned int ari_cache = 0U;
  unsigned int ari_range = 0U;

  const unsigned char *RESTRICT ari_input = nullptr;
  std::size_t ari_input_remaining = 0;
  unsigned char *RESTRICT ari_output = nullptr;
  unsigned char *RESTRICT ari_outputEOB = nullptr;
  unsigned char *RESTRICT ari_outputStart = nullptr;

  INLINE auto OutputShort(const std::uint16_t value) -> void {
    std::memcpy(ari_output, &value, sizeof(value));
    ari_output = std::next(ari_output, sizeof(value));
  };

  INLINE auto InputShort() -> std::uint16_t {
    if (ari_input_remaining < sizeof(std::uint16_t)) {
      throw std::out_of_range("Truncated QLFC stream");
    }
    std::uint16_t value = 0;
    std::memcpy(&value, ari_input, sizeof(value));
    ari_input = std::next(ari_input, sizeof(value));
    ari_input_remaining -= sizeof(value);
    return value;
  };

  NOINLINE auto ShiftLowSlow() -> unsigned int {
    const auto low32 = static_cast<unsigned int>(ari_low);
    const auto carry = static_cast<unsigned int>(ari_low >> kRangeWordBits);
    if (low32 < kCarryThreshold || carry != 0U) {
      OutputShort(ari_cache + carry);
      if (ari_ffnum != 0U) {
        const auto fill = static_cast<std::uint16_t>(carry - 1U);
        while (ari_ffnum != 0U) {
          OutputShort(fill);
          --ari_ffnum;
        }
      }
      ari_cache = low32 >> kRangeChunkBits;
    } else {
      ari_ffnum++;
    }
    // The carry is always clear here: it was either zero or consumed above.
    ari_low = static_cast<std::uint32_t>(low32 << kRangeChunkBits);

    return ari_range << kRangeChunkBits;
  }

  NOINLINE auto ShiftLow() -> unsigned int {
    const auto ari_low32 = static_cast<unsigned int>(ari_low);

    if (ari_ffnum == 0U && ari_low32 < kCarryThreshold) {
      OutputShort(ari_cache +
                  static_cast<unsigned int>(ari_low >> kRangeWordBits));

      ari_cache = ari_low32 >> kRangeChunkBits;
      ari_low = ari_low32 << kRangeChunkBits;

      return ari_range << kRangeChunkBits;
    }

    return ShiftLowSlow();
  }

public:
  INLINE auto CheckEOB() -> bool { return ari_output >= ari_outputEOB; }

  INLINE auto InitEncoder(unsigned char *output, int outputSize) -> void {
    ari_outputStart = output;
    ari_output = output;
    ari_outputEOB = std::next(output, outputSize - kEncoderOutputMargin);
    ari_low = 0;
    ari_ffnum = 0;
    ari_cache = 0;
    ari_range = kRangeInitial;
  };

  INLINE auto FinishEncoder() -> int {
    if (ari_range < kRangeMinimum) {
      ShiftLow();
    }

    ShiftLow();
    ShiftLow();
    ShiftLow();
    return static_cast<int>(std::distance(ari_outputStart, ari_output));
  }

  template <unsigned int P = kProbabilityBits>
  INLINE auto EncodeBit0(int probability) -> void {
    if (ari_range < kRangeMinimum) {
      ari_range = ShiftLow();
    }

    ari_range = (ari_range >> P) * probability;
  }

  template <unsigned int P = kProbabilityBits>
  INLINE auto EncodeBit1(int probability) -> void {
    if (ari_range < kRangeMinimum) {
      ari_range = ShiftLow();
    }

    const unsigned int range = (ari_range >> P) * probability;
    ari_low += range;
    ari_range -= range;
  }

  template <unsigned int P = kProbabilityBits>
  INLINE auto EncodeBit(unsigned int bit, int probability) -> void {
    if (ari_range < kRangeMinimum) {
      ari_range = ShiftLow();
    }

    const unsigned int range = (ari_range >> P) * probability;

    ari_low = ari_low + ((~bit + 1U) & range);
    ari_range = range + ((~bit + 1U) & (ari_range - range - range));
  }

  INLINE auto EncodeBit(unsigned int bit) -> void {
    if (bit != 0U) {
      EncodeBit1(kUniformProbability);
    } else {
      EncodeBit0(kUniformProbability);
    }
  };

  INLINE auto EncodeWord(unsigned int word) -> void {
    for (unsigned int bit = kRangeWordBits; bit > 0U;) {
      --bit;
      EncodeBit(word & (1U << bit));
    }
  };

  INLINE auto InitDecoder(const unsigned char *input, int inputSize) -> void {
    ari_input = input;
    ari_input_remaining = static_cast<std::size_t>(inputSize);
    ari_code = 0;
    ari_range = kRangeInitial;
    ari_code = (ari_code << kRangeChunkBits) | InputShort();
    ari_code = (ari_code << kRangeChunkBits) | InputShort();
    ari_code = (ari_code << kRangeChunkBits) | InputShort();
  };

  template <unsigned int P = kProbabilityBits>
  INLINE auto DecodeBit(int probability) -> int {
    if (ari_range < kRangeMinimum) {
      ari_range <<= kRangeChunkBits;
      ari_code = (ari_code << kRangeChunkBits) | InputShort();
    }

    const unsigned int range = (ari_range >> P) * probability;
    const int bit = ari_code >= range;

    ari_range = bit ? ari_range - range : range;
    ari_code = bit ? ari_code - range : ari_code;

    return bit;
  }

  INLINE auto DecodeBit() -> unsigned int {
    return DecodeBit(kUniformProbability);
  }

  INLINE auto DecodeWord() -> unsigned int {
    unsigned int word = 0;
    for (int bit = static_cast<int>(kRangeWordBits) - 1; bit >= 0; --bit) {
      word += word + DecodeBit();
    }
    return word;
  }
};

} // namespace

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
  constexpr int kWeightScale = 32;
  int const weighted = (char_value * char_weight) +
                       (state_value * state_weight) +
                       (static_value * static_weight);
  return weighted >= 0 ? weighted / kWeightScale
                       : -1 - ((-1 - weighted) / kWeightScale);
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
constexpr int kRankZeroContextCount = 8;
constexpr int kRankContextCount = 256;
constexpr int kRunContextCount = 16;
constexpr int kAverageRankContextCutoff = 32;
constexpr int kShortRunExponentCutoff = 5;
constexpr int kSymbolMostSignificantBit =
    std::numeric_limits<unsigned char>::digits - 1;
constexpr int kRunHistoryDivisor = 4;
constexpr int kRunHistorySingleBias = 2;
constexpr int kRunHistoryExponentWeight = 3;
constexpr int kRunHistoryExponentBias = 3;

} // namespace

/* SPRING2: QLFC-static only (no dynamic CPU dispatch / adaptive / fast). */

namespace {

constexpr std::size_t kQlfcSimdBlockBytes = 16;
#if LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
constexpr int kQlfcScanWordBytes = sizeof(std::uint64_t);
#endif

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2 ||                           \
    LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64

constexpr signed char kLowestSignedRank =
    std::numeric_limits<signed char>::min();
constexpr int kSignedRankBias = -kLowestSignedRank;

INLINE auto bsc_qlfc_transform_scan(std::span<const unsigned char> input,
                                    ptrdiff_t index, unsigned char currentChar)
    -> ptrdiff_t {
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
  __m128i const value = _mm_set1_epi8(static_cast<char>(currentChar));

  while (std::cmp_greater_equal(index, kQlfcSimdBlockBytes)) {
    index -= static_cast<ptrdiff_t>(kQlfcSimdBlockBytes);
    auto const inputBlock =
        input.subspan(static_cast<std::size_t>(index), kQlfcSimdBlockBytes);
    unsigned int const mask =
        static_cast<unsigned int>(_mm_movemask_epi8(
            _mm_cmpeq_epi8(load_simd<__m128i>(inputBlock), value))) ^
        UINT16_MAX;
    if (mask != 0) {
      return index + static_cast<ptrdiff_t>(highest_set_bit(mask));
    }
  }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
  std::uint64_t value = currentChar;
  value |= (value << kBitsPerByte);
  value |= (value << (2U * kBitsPerByte));
  value |= (value << (4U * kBitsPerByte));

  while (index >= kQlfcScanWordBytes) {
    index -= kQlfcScanWordBytes;
    auto const inputBlock =
        input.subspan(static_cast<std::size_t>(index), kQlfcScanWordBytes);
    std::uint64_t const mask = load_simd<std::uint64_t>(inputBlock) ^ value;
    if (mask != 0) {
      return index + (bsc_bit_scan_reverse64(mask) / kBitsPerByte);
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

// Lane-wise byte arithmetic has no portable equivalent that keeps this kernel's
// code generation across SSE2/AVX2/AVX-512/NEON.
// NOLINTBEGIN(portability-simd-intrinsics)
auto bsc_qlfc_transform(const unsigned char *RESTRICT input,
                        unsigned char *RESTRICT buffer, int input_size,
                        unsigned char *RESTRICT MTFTable)
    -> std::span<unsigned char> {
  std::span<const unsigned char> const inputSpan{
      input, static_cast<std::size_t>(input_size)};
  std::span<unsigned char> const bufferSpan{
      buffer, static_cast<std::size_t>(input_size)};
  std::span<unsigned char, ALPHABET_SIZE> const tableSpan{MTFTable,
                                                          ALPHABET_SIZE};
  alignas(kQlfcSimdAlignmentBytes) std::array<signed char, ALPHABET_SIZE>
      ranks{};
  alignas(kQlfcSimdAlignmentBytes) std::array<signed char, ALPHABET_SIZE>
      flags{};
  std::span<signed char, ALPHABET_SIZE> const ranksSpan{ranks};

  for (ptrdiff_t position = 0; position < ALPHABET_SIZE; ++position) {
    ranks.at(position) = static_cast<signed char>(position - kSignedRankBias);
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
    position = bsc_qlfc_transform_scan(inputSpan, position, currentChar1);
    if (position < 0) {
      position = 0;
      break;
    }
    unsigned char const currentChar2 =
        inputSpan.subspan(static_cast<std::size_t>(position)).front();
    position = bsc_qlfc_transform_scan(inputSpan, position, currentChar2);

    signed char const rank1 = ranks.at(currentChar1);
    signed char rank2 = ranks.at(currentChar2);
    rank2 += (rank1 > rank2) ? 1 : 0;

    bufferSpan.subspan(static_cast<std::size_t>(--buffer_offset)).front() =
        rank1 + kSignedRankBias;
    if (flags.at(currentChar1) == 0) {
      flags.at(currentChar1) = 1;
      bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
          nSymbols++;
    }
    bufferSpan.subspan(static_cast<std::size_t>(--buffer_offset)).front() =
        rank2 + kSignedRankBias;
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

    first_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(first_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                          rank1_vector, first_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(second_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                           rank1_vector, second_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(first_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                          rank1_vector, first_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        _mm512_sub_epi8(second_vector, _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(
                                           rank1_vector, second_vector))),
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    __m256i const rank1_vector = _mm256_set1_epi8(rank1);
    __m256i const rank2_vector = _mm256_set1_epi8(rank2);
    __m256i first_vector;
    __m256i second_vector;

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(first_vector,
                        _mm256_cmpgt_epi8(rank1_vector, first_vector)),
        _mm256_cmpgt_epi8(rank2_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        _mm256_sub_epi8(second_vector,
                        _mm256_cmpgt_epi8(rank1_vector, second_vector)),
        _mm256_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
    __m128i const rank1_vector = _mm_set1_epi8(rank1);
    __m128i const rank2_vector = _mm_set1_epi8(rank2);
    __m128i first_vector;
    __m128i second_vector;

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 8>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 9>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 8>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 9>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 10>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 11>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 10>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 11>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 12>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 13>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 12>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 13>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 14>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 15>());
    first_vector = _mm_sub_epi8(
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank1_vector, first_vector)),
        _mm_cmpgt_epi8(rank2_vector, first_vector));
    second_vector =
        _mm_sub_epi8(_mm_sub_epi8(second_vector,
                                  _mm_cmpgt_epi8(rank1_vector, second_vector)),
                     _mm_cmpgt_epi8(rank2_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 14>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 15>(), second_vector);
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    const int8x16_t rank1_vector = vdupq_n_s8(rank1);
    const int8x16_t rank2_vector = vdupq_n_s8(rank2);
    int8x16_t first_vector;
    int8x16_t second_vector;

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 8>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 9>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 8>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 9>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 10>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 11>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 10>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 11>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 12>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 13>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 12>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 13>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 14>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 15>());
    first_vector = vsubq_s8(
        vsubq_s8(first_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, first_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, first_vector)));
    second_vector = vsubq_s8(
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank1_vector, second_vector))),
        vreinterpretq_s8_u8(vcgtq_s8(rank2_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 14>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 15>(), second_vector);
#else
    for (int t = 0; t < ALPHABET_SIZE; ++t) {
      ranks.at(t) -= (rank1 > ranks.at(t) ? (signed char)-1 : (signed char)0) +
                     (rank2 > ranks.at(t) ? (signed char)-1 : (signed char)0);
    }
#endif

    ranks.at(currentChar1) = static_cast<signed char>(kLowestSignedRank + 1);
    ranks.at(currentChar2) = kLowestSignedRank;
  }

  if (position >= 0) {
    unsigned char const currentChar = inputSpan.front();
    signed char const rank = ranks.at(currentChar);

    --buffer_offset;
    bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
        static_cast<unsigned char>(static_cast<int>(rank) + kSignedRankBias);
    if (flags.at(currentChar) == 0) {
      flags.at(currentChar) = 1;
      bufferSpan.subspan(static_cast<std::size_t>(buffer_offset)).front() =
          static_cast<unsigned char>(nSymbols++);
    }

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX512BW
    __m512i const rank_vector = _mm512_set1_epi8(rank);
    __m512i first_vector;
    __m512i second_vector;

    first_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = _mm512_sub_epi8(
        first_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        second_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m512i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = _mm512_sub_epi8(
        first_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, first_vector)));
    second_vector = _mm512_sub_epi8(
        second_vector,
        _mm512_movm_epi8(_mm512_cmpgt_epi8_mask(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_AVX2
    __m256i const rank_vector = _mm256_set1_epi8(rank);
    __m256i first_vector;
    __m256i second_vector;

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<__m256i>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector = _mm256_sub_epi8(
        first_vector, _mm256_cmpgt_epi8(rank_vector, first_vector));
    second_vector = _mm256_sub_epi8(
        second_vector, _mm256_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);
#elif LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
    __m128i const rank_vector = _mm_set1_epi8(rank);
    __m128i first_vector;
    __m128i second_vector;

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 8>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 9>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 8>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 9>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 10>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 11>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 10>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 11>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 12>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 13>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 12>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 13>(), second_vector);

    first_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 14>());
    second_vector =
        load_simd<__m128i>(ranksSpan.subspan<sizeof(first_vector) * 15>());
    first_vector =
        _mm_sub_epi8(first_vector, _mm_cmpgt_epi8(rank_vector, first_vector));
    second_vector =
        _mm_sub_epi8(second_vector, _mm_cmpgt_epi8(rank_vector, second_vector));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 14>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 15>(), second_vector);
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
    const int8x16_t rank_vector = vdupq_n_s8(rank);
    int8x16_t first_vector;
    int8x16_t second_vector;

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 0>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 1>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 0>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 1>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 2>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 3>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 2>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 3>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 4>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 5>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 4>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 5>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 6>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 7>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 6>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 7>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 8>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 9>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 8>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 9>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 10>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 11>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 10>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 11>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 12>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 13>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 12>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 13>(), second_vector);

    first_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 14>());
    second_vector =
        load_simd<int8x16_t>(ranksSpan.subspan<sizeof(first_vector) * 15>());
    first_vector = vsubq_s8(
        first_vector, vreinterpretq_s8_u8(vcgtq_s8(rank_vector, first_vector)));
    second_vector =
        vsubq_s8(second_vector,
                 vreinterpretq_s8_u8(vcgtq_s8(rank_vector, second_vector)));
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 14>(), first_vector);
    store_simd(ranksSpan.subspan<sizeof(first_vector) * 15>(), second_vector);
#else
    for (int t = 0; t < ALPHABET_SIZE; ++t) {
      ranks.at(t) -= (ranks.at(t) < rank ? -1 : 0);
    }
#endif

    ranks.at(currentChar) = kLowestSignedRank;
  }

  bufferSpan.back() = 1;

  for (ptrdiff_t position = 0; position < ALPHABET_SIZE; ++position) {
    checked_index(tableSpan, static_cast<std::size_t>(
                                 static_cast<ptrdiff_t>(ranks.at(position)) +
                                 kSignedRankBias)) =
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
// NOLINTEND(portability-simd-intrinsics)

#else

std::span<unsigned char> bsc_qlfc_transform(const unsigned char *RESTRICT input,
                                            unsigned char *RESTRICT buffer,
                                            int n,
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

  std::int16_t *RESTRICT statePredictor =
      &checked_index(model->Rank.StateModel, state);
  std::int16_t *RESTRICT charPredictor =
      &checked_index(model->Rank.CharModel, currentChar);
  std::int16_t *RESTRICT staticPredictor = &model->Rank.StaticModel;

  if (avgRank < kAverageRankContextCutoff) {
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
    staticPredictor = &checked_index(model->Rank.Escape.StaticModel, 0);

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
  std::int16_t *RESTRICT statePredictor = nullptr;
  std::int16_t *RESTRICT charPredictor = nullptr;
  std::int16_t *RESTRICT staticPredictor = nullptr;
  statePredictor = &checked_index(model->Run.StateModel, state);
  charPredictor = &checked_index(model->Run.CharModel, currentChar);
  staticPredictor = &model->Run.StaticModel;

  if (runSize == 1) {
    runHistory.at(currentChar) =
        (runHistory.at(currentChar) + kRunHistorySingleBias) /
        kRunHistoryDivisor;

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
        (runHistory.at(currentChar) + (kRunHistoryExponentWeight * bitRunSize) +
         kRunHistoryExponentBias) /
        kRunHistoryDivisor;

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
      if (bitRunSize <= kShortRunExponentCutoff) {
        context = next_context_value;
      }
      coder.EncodeBit(bit_value, probability);
    }
  }

  contextRank0 = advance_context(contextRank0, kBinaryContextRadix,
                                 rank == 0 ? 1 : 0, kRankZeroContextCount);
  contextRank4 = advance_context(
      contextRank4, kRankContextRadix,
      rank < kThreeWayContextMaximum ? rank : kThreeWayContextMaximum,
      kRankContextCount);
  contextRun = advance_context(contextRun, kBinaryContextRadix,
                               runSize < kThreeWayContextMaximum ? 1 : 0,
                               kRunContextCount);
}

auto encode_mtf_header(RangeCoder &coder,
                       const std::array<unsigned char, ALPHABET_SIZE> &MTFTable)
    -> int {
  int maxRank = kSymbolMostSignificantBit;
  std::array<unsigned char, ALPHABET_SIZE> usedChar{};
  for (unsigned char &used_char : usedChar) {
    used_char = 0;
  }

  int prevChar = -1;
  for (int rank = 0; rank < ALPHABET_SIZE; ++rank) {
    int const currentChar = MTFTable.at(rank);

    for (int bit = kSymbolMostSignificantBit; bit >= 0; --bit) {
      bool bit0 = false;
      bool bit1 = false;

      for (int c = 0; c < ALPHABET_SIZE; ++c) {
        if ((c == prevChar || usedChar.at(c) == 0) &&
            (static_cast<unsigned int>(currentChar) >>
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

auto bsc_qlfc_static_encode(const unsigned char *input, int inputSize,
                            unsigned char *output, int outputSize,
                            unsigned char *buffer, QlfcStatisticalModel1 *model)
    -> int {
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

      if (rankArray.size() - rankOffset > kQlfcSimdBlockBytes) {
#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
        __m128i const value = _mm_set1_epi8(
            static_cast<char>(static_cast<unsigned char>(currentChar)));

        while (true) {
          auto const inputBlock =
              inputSpan.subspan(inputOffset, kQlfcSimdBlockBytes);
          unsigned int const mask =
              static_cast<unsigned int>(_mm_movemask_epi8(
                  _mm_cmpeq_epi8(load_simd<__m128i>(inputBlock), value))) ^
              UINT16_MAX;
          if (mask != 0) {
            inputOffset += bsc_bit_scan_forward(mask);
            break;
          }

          inputOffset += kQlfcSimdBlockBytes;
        }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
        std::uint64_t value = currentChar;
        value |= (value << kBitsPerByte);
        value |= (value << (2U * kBitsPerByte));
        value |= (value << (4U * kBitsPerByte));

        while (true) {
          auto const inputBlock =
              inputSpan.subspan(inputOffset, kQlfcScanWordBytes);
          std::uint64_t const mask =
              load_simd<std::uint64_t>(inputBlock) ^ value;
          if (mask != 0) {
            inputOffset +=
                bsc_bit_scan_forward64(mask) / static_cast<int>(kBitsPerByte);
            break;
          }

          inputOffset += kQlfcScanWordBytes;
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

#if (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE41 ||                         \
     LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64)

alignas(64) constexpr std::array<std::array<unsigned char, kQlfcSimdBlockBytes>,
                                 kQlfcSimdBlockBytes> rank16_shuffle =
    []() constexpr {
      std::array<std::array<unsigned char, kQlfcSimdBlockBytes>,
                 kQlfcSimdBlockBytes>
          rows{};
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

auto decode_mtf_header(RangeCoder &coder,
                       std::array<unsigned char, ALPHABET_SIZE> &MTFTable)
    -> int {
  int maxRank = kSymbolMostSignificantBit;
  std::array<unsigned char, ALPHABET_SIZE> usedChar{};
  for (unsigned char &used_char : usedChar) {
    used_char = 0;
  }

  int prevChar = -1;
  for (int rank = 0; rank < ALPHABET_SIZE; ++rank) {
    int currentChar = 0;

    for (int bit = kSymbolMostSignificantBit; bit >= 0; --bit) {
      bool bit0 = false;
      bool bit1 = false;

      for (int c = 0; c < ALPHABET_SIZE; ++c) {
        if ((c == prevChar || usedChar.at(c) == 0) &&
            static_cast<unsigned int>(currentChar) ==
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

  std::int16_t *RESTRICT statePredictor =
      &checked_index(model->Rank.StateModel, state);
  std::int16_t *RESTRICT charPredictor =
      &checked_index(model->Rank.CharModel, currentChar);
  std::int16_t *RESTRICT staticPredictor = &model->Rank.StaticModel;

  int rank = 1;
  if (avgRank < kAverageRankContextCutoff) {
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
        if (std::cmp_greater_equal(bitRankSize, kQlfcRankBitContexts)) {
          throw std::out_of_range("Invalid QLFC rank");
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
      static_cast<std::size_t>(rank) & ~(kQlfcSimdBlockBytes - 1);
  auto const tableBlock = MTFTableSpan.subspan(rankBlock);
  auto vector_value = load_simd<__m128i>(tableBlock);
  std::size_t const shuffleIndex =
      static_cast<std::size_t>(rank) & (kQlfcSimdBlockBytes - 1);
  std::span<const unsigned char, kQlfcSimdBlockBytes> const shuffleRow{
      rank16_shuffle.at(shuffleIndex)};
  store_simd(tableBlock,
             _mm_shuffle_epi8(_mm_insert_epi8(vector_value, currentChar, 0),
                              load_simd<__m128i>(shuffleRow)));

  for (std::size_t offset = rankBlock; offset >= kQlfcSimdBlockBytes;
       offset -= kQlfcSimdBlockBytes) {
    auto const previousBlock =
        MTFTableSpan.subspan(offset - kQlfcSimdBlockBytes);
    auto const previous_vector = load_simd<__m128i>(previousBlock);
    store_simd(previousBlock,
               _mm_alignr_epi8(vector_value, previous_vector, 1));
    vector_value = previous_vector;
  }
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
  std::size_t const rankBlock =
      static_cast<std::size_t>(rank) & ~(kQlfcSimdBlockBytes - 1);
  auto const tableBlock = MTFTableSpan.subspan(rankBlock);
  auto vector_value = load_simd<uint8x16_t>(tableBlock);
  std::size_t const shuffleIndex =
      static_cast<std::size_t>(rank) & (kQlfcSimdBlockBytes - 1);
  std::span<const unsigned char, kQlfcSimdBlockBytes> const shuffleRow{
      rank16_shuffle.at(shuffleIndex)};
  store_simd(tableBlock,
             vqtbl1q_u8(vsetq_lane_u8(static_cast<unsigned char>(currentChar),
                                      vector_value, 0),
                        load_simd<uint8x16_t>(shuffleRow)));

  for (std::size_t offset = rankBlock; offset >= kQlfcSimdBlockBytes;
       offset -= kQlfcSimdBlockBytes) {
    auto const previousBlock =
        MTFTableSpan.subspan(offset - kQlfcSimdBlockBytes);
    auto const previous_vector = load_simd<uint8x16_t>(previousBlock);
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
  std::int16_t *RESTRICT statePredictor = nullptr;
  std::int16_t *RESTRICT charPredictor = nullptr;
  std::int16_t *RESTRICT staticPredictor = nullptr;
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
      if (bitRunSize >= kQlfcMaxRunExponent) {
        throw std::out_of_range("Invalid QLFC run length");
      }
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
        (runHistory.at(currentChar) + (kRunHistoryExponentWeight * bitRunSize) +
         kRunHistoryExponentBias) /
        kRunHistoryDivisor;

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
      if (bitRunSize <= kShortRunExponentCutoff) {
        context = next_context_value;
      }
    }

    contextRank0 = advance_context(contextRank0, 2, rank == 0 ? 1 : 0,
                                   kRankZeroContextCount);
    contextRank4 = advance_context(contextRank4, 4, rank < 3 ? rank : 3,
                                   kRankContextCount);
    contextRun =
        advance_context(contextRun, 2, runSize < 3 ? 1 : 0, kRunContextCount);

    if (runSize > decoded_size - output_index) {
      throw std::out_of_range("QLFC run exceeds output");
    }
    for (; runSize > 0; --runSize) {
      std::span<unsigned char>{output, static_cast<std::size_t>(decoded_size)}
          .subspan(static_cast<std::size_t>(output_index++))
          .front() = static_cast<unsigned char>(currentChar);
    }
  } else {
    runHistory.at(currentChar) =
        (runHistory.at(currentChar) + kRunHistorySingleBias) /
        kRunHistoryDivisor;
    ProbabilityCounter::UpdateBit0(*statePredictor, F_RUN_TS_TH0, F_RUN_TS_AR0);
    ProbabilityCounter::UpdateBit0(*charPredictor, F_RUN_TC_TH0, F_RUN_TC_AR0);
    ProbabilityCounter::UpdateBit0(*staticPredictor, F_RUN_TP_TH0,
                                   F_RUN_TP_AR0);

    contextRank0 = advance_context(contextRank0, 2, rank == 0 ? 1 : 0,
                                   kRankZeroContextCount);
    contextRank4 = advance_context(contextRank4, 4, rank < 3 ? rank : 3,
                                   kRankContextCount);
    contextRun = advance_context(contextRun, 2, 1, kRunContextCount);

    std::span<unsigned char>{output, static_cast<std::size_t>(decoded_size)}
        .subspan(static_cast<std::size_t>(output_index++))
        .front() = static_cast<unsigned char>(currentChar);
  }
}

auto bsc_qlfc_static_decode(const unsigned char *input, int inputSize,
                            unsigned char *output, int outputSize,
                            QlfcStatisticalModel1 *model) -> int {
  RangeCoder coder{};

  alignas(kQlfcSimdAlignmentBytes) std::array<unsigned char, ALPHABET_SIZE>
      MTFTable{};

  bsc_qlfc_init_model(model);

  std::array<unsigned char, ALPHABET_SIZE> rankHistory{};
  std::array<unsigned char, ALPHABET_SIZE> runHistory{};
  for (int i = 0; i < ALPHABET_SIZE; ++i) {
    rankHistory.at(i) = runHistory.at(i) = 0;
  }

  coder.InitDecoder(input, inputSize);
  const unsigned int decoded_word = coder.DecodeWord();
  if (std::cmp_greater(decoded_word, outputSize)) {
    return LIBBSC_DATA_CORRUPT;
  }
  int const decoded_size = static_cast<int>(decoded_word);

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
    if (rank < 0 || rank >= ALPHABET_SIZE) {
      return LIBBSC_DATA_CORRUPT;
    }

    update_mtf_table(MTFTable, {.currentChar = currentChar, .rank = rank});

    decode_run_code(coder, model, {.currentChar = currentChar, .rank = rank},
                    decoder_state, runHistory, output_cursor);
  }

  return decoded_size;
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

auto bsc_qlfc_static_decode_block(const unsigned char *input, int inputSize,
                                  unsigned char *output, int outputSize)
    -> int {
  if (auto *model = static_cast<QlfcStatisticalModel1 *>(
          bsc_malloc(sizeof(QlfcStatisticalModel1)))) {
    int result = LIBBSC_DATA_CORRUPT;
    try {
      result =
          bsc_qlfc_static_decode(input, inputSize, output, outputSize, model);
    } catch (const std::out_of_range &) {
      result = LIBBSC_DATA_CORRUPT;
    }

    bsc_free(model);

    return result;
  };
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

void fill_short_pattern(std::span<std::byte> destination, std::int16_t value) {
  const auto pattern = std::as_bytes(std::span<const std::int16_t>(&value, 1));
  for (std::size_t offset = 0; offset + pattern.size() <= destination.size();
       offset += pattern.size()) {
    std::ranges::copy(pattern,
                      destination.subspan(offset, pattern.size()).begin());
  }
}

auto static_model() -> const QlfcStatisticalModel1 & {
  struct StaticModel {
    QlfcStatisticalModel1 value{};

    StaticModel() {
      fill_short_pattern(std::as_writable_bytes(std::span(&value.Rank, 1)),
                         kUniformProbability);
      fill_short_pattern(std::as_writable_bytes(std::span(&value.Run, 1)),
                         kUniformProbability);
    }
  };
  static const StaticModel model;
  return model.value;
}

auto bsc_qlfc_init_static_model() -> int {
  static_cast<void>(static_model());
  return LIBBSC_NO_ERROR;
}

auto bsc_qlfc_init_model(QlfcStatisticalModel1 *model) -> void {
  std::memcpy(model, &static_model(), sizeof(QlfcStatisticalModel1));
}

} // namespace
