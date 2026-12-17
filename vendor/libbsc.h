/* The LICENSE references below refer to LICENSE_libbsc. */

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

#ifndef _LIBBSC_LIBBSC_H
#define _LIBBSC_LIBBSC_H

/* SPRING2: Sort Transform removed; keep in-header for clangd/build parity. */
#ifndef LIBBSC_NO_SORT_TRANSFORM
#define LIBBSC_NO_SORT_TRANSFORM
#endif

#define LIBBSC_VERSION_MAJOR 3
#define LIBBSC_VERSION_MINOR 3
#define LIBBSC_VERSION_PATCH 12
#define LIBBSC_VERSION_STRING "3.3.12"

#include <stddef.h>

#define LIBBSC_NO_ERROR 0
#define LIBBSC_BAD_PARAMETER -1
#define LIBBSC_NOT_ENOUGH_MEMORY -2
#define LIBBSC_NOT_COMPRESSIBLE -3
#define LIBBSC_NOT_SUPPORTED -4
#define LIBBSC_UNEXPECTED_EOB -5
#define LIBBSC_DATA_CORRUPT -6

#define LIBBSC_BLOCKSORTER_NONE 0
#define LIBBSC_BLOCKSORTER_BWT 1

#define LIBBSC_CODER_NONE 0
#define LIBBSC_CODER_QLFC_STATIC 1

#define LIBBSC_FEATURE_NONE 0
#define LIBBSC_FEATURE_FASTMODE 1
#define LIBBSC_FEATURE_MULTITHREADING 2

#define LIBBSC_DEFAULT_LZPHASHSIZE 15
#define LIBBSC_DEFAULT_LZPMINLEN 72
#define LIBBSC_DEFAULT_BLOCKSORTER LIBBSC_BLOCKSORTER_BWT
#define LIBBSC_DEFAULT_CODER LIBBSC_CODER_QLFC_STATIC
#define LIBBSC_DEFAULT_FEATURES                                                \
  LIBBSC_FEATURE_FASTMODE | LIBBSC_FEATURE_MULTITHREADING

#define LIBBSC_HEADER_SIZE 28

#ifndef LIBBSC_API
#ifdef _WIN32
#ifdef LIBBSC_SHARED
#ifdef LIBBSC_EXPORTS
#define LIBBSC_API __declspec(dllexport)
#else
#define LIBBSC_API __declspec(dllimport)
#endif
#else
#define LIBBSC_API
#endif
#else
#define LIBBSC_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

LIBBSC_API int bsc_init(int features);

LIBBSC_API int bsc_init_full(int features, void *(*malloc)(size_t size),
                             void *(*zero_malloc)(size_t size),
                             void (*free)(void *address));

LIBBSC_API int bsc_compress(const unsigned char *input, unsigned char *output,
                            int length, int lzpHashSize, int lzpMinLen,
                            int blockSorter, int coder, int features);

LIBBSC_API int bsc_store(const unsigned char *input, unsigned char *output,
                         int length, int features);

LIBBSC_API int bsc_block_info(const unsigned char *blockHeader, int headerSize,
                              int *pBlockSize, int *pDataSize, int features);

LIBBSC_API int bsc_decompress(const unsigned char *input, int inputSize,
                              unsigned char *output, int outputSize,
                              int features);

#ifdef __cplusplus
}
#endif

#endif

#ifdef LIBBSC_INTERNAL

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

#ifndef _LIBBSC_PLATFORM_H
#define _LIBBSC_PLATFORM_H

#define ALPHABET_SIZE (256)

#define LIBBSC_CPU_FEATURE_NONE 0
#define LIBBSC_CPU_FEATURE_A64 1
#define LIBBSC_CPU_FEATURE_SSE2 2
#define LIBBSC_CPU_FEATURE_SSE3 3
#define LIBBSC_CPU_FEATURE_SSSE3 4
#define LIBBSC_CPU_FEATURE_SSE41 5
#define LIBBSC_CPU_FEATURE_SSE42 6
#define LIBBSC_CPU_FEATURE_AVX 7
#define LIBBSC_CPU_FEATURE_AVX2 8
#define LIBBSC_CPU_FEATURE_AVX512CD 9
#define LIBBSC_CPU_FEATURE_AVX512BW 10

#if (defined(_M_AMD64) || defined(_M_X64) || defined(__amd64) ||               \
     defined(__x86_64__)) &&                                                   \
    !defined(LIBBSC_x86_64)
#define LIBBSC_x86_64 1
#endif

#if (defined(_M_ARM64) || defined(__aarch64__)) && !defined(LIBBSC_AArch64)
#define LIBBSC_AArch64 1
#endif

#ifndef LIBBSC_CPU_FEATURE
#if defined(__AVX512VL__) && defined(__AVX512BW__) && defined(__AVX512DQ__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_AVX512BW
#elif defined(__AVX512F__) && defined(__AVX512CD__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_AVX512CD
#elif defined(__AVX2__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_AVX2
#elif defined(__AVX__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_AVX
#elif defined(__SSE4_2__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_SSE42
#elif defined(__SSE4_1__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_SSE41
#elif defined(__SSSE3__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_SSSE3
#elif defined(__SSE3__)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_SSE3
#elif defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2) ||         \
    defined(LIBBSC_x86_64)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_SSE2
#elif defined(LIBBSC_AArch64)
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_A64
#else
#define LIBBSC_CPU_FEATURE LIBBSC_CPU_FEATURE_NONE
#endif
#endif

#if defined(_OPENMP) && defined(LIBBSC_OPENMP_SUPPORT)
#include <omp.h>
#define LIBBSC_OPENMP
#endif

#if LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2
#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
#include <x86intrin.h>
#endif
#elif LIBBSC_CPU_FEATURE == LIBBSC_CPU_FEATURE_A64
#include <arm_neon.h>
#endif

#if defined(__GNUC__)
#define INLINE __inline__
#elif defined(_MSC_VER)
#define INLINE __forceinline
#elif defined(__IBMC__)
#define INLINE _Inline
#elif defined(__cplusplus)
#define INLINE inline
#else
#define INLINE
#endif

#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#elif defined(__GNUC__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif

#if defined(_MSC_VER)
#define ALIGNED(x) __declspec(align(x))
#elif defined(__GNUC__)
#define ALIGNED(x) __attribute__((aligned(x)))
#endif

#if defined(__GNUC__) || defined(__clang__) || defined(__CUDACC__)
#define RESTRICT __restrict__
#elif defined(_MSC_VER) || defined(__INTEL_COMPILER)
#define RESTRICT __restrict
#else
#define RESTRICT
#endif

#if defined(__GNUC__) || defined(__clang__)
#define bsc_byteswap_uint64(x) (__builtin_bswap64(x))
#define bsc_bit_scan_reverse(x) (__builtin_clz(x) ^ 31)
#define bsc_bit_scan_reverse64(x) (__builtin_clzll(x) ^ 63)
#define bsc_bit_scan_forward(x) (__builtin_ctz(x))
#define bsc_bit_scan_forward64(x) (__builtin_ctzll(x))
#elif defined(_MSC_VER)
#define bsc_byteswap_uint64(x) (_byteswap_uint64(x))

#pragma intrinsic(_BitScanReverse)
#pragma intrinsic(_BitScanForward)

static inline __forceinline unsigned long
bsc_bit_scan_reverse(unsigned long x) {
  unsigned long index;
  _BitScanReverse(&index, x);
  return index;
}

static inline __forceinline unsigned long
bsc_bit_scan_forward(unsigned long x) {
  unsigned long index;
  _BitScanForward(&index, x);
  return index;
}

#if defined(_M_X64) || defined(_M_ARM64)
static inline __forceinline unsigned long
bsc_bit_scan_reverse64(unsigned long long x) {
  unsigned long index;
  _BitScanReverse64(&index, x);
  return index;
}
#endif

#if defined(_M_X64) || defined(_M_ARM64)
static inline __forceinline unsigned long
bsc_bit_scan_forward64(unsigned long long x) {
  unsigned long index;
  _BitScanForward64(&index, x);
  return index;
}
#endif
#endif

#ifndef LIBBSC_API
#ifdef _WIN32
#ifdef LIBBSC_SHARED
#ifdef LIBBSC_EXPORTS
#define LIBBSC_API __declspec(dllexport)
#else
#define LIBBSC_API __declspec(dllimport)
#endif
#else
#define LIBBSC_API
#endif
#else
#define LIBBSC_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

int bsc_platform_init(int features, void *(*malloc)(size_t size),
                      void *(*zero_malloc)(size_t size),
                      void (*free)(void *address));

LIBBSC_API void *bsc_malloc(size_t size);

LIBBSC_API void *bsc_zero_malloc(size_t size);

LIBBSC_API void bsc_free(void *address);

LIBBSC_API int bsc_get_cpu_features(void);

#ifdef __cplusplus
}
#endif

#endif

#endif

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

#ifndef _LIBBSC_FILTERS_H
#define _LIBBSC_FILTERS_H

#define LIBBSC_CONTEXTS_FOLLOWING 1
#define LIBBSC_CONTEXTS_PRECEDING 2

#ifndef LIBBSC_API
#ifdef _WIN32
#ifdef LIBBSC_SHARED
#ifdef LIBBSC_EXPORTS
#define LIBBSC_API __declspec(dllexport)
#else
#define LIBBSC_API __declspec(dllimport)
#endif
#else
#define LIBBSC_API
#endif
#else
#define LIBBSC_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

LIBBSC_API int bsc_reverse_block(unsigned char *data_buffer, int length,
                                 int features);

LIBBSC_API int bsc_reorder_reverse(unsigned char *data_buffer, int length,
                                   int record_size, int features);

#ifdef __cplusplus
}
#endif

#endif

#ifdef __cplusplus
extern "C++" {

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

#ifndef SPRING_LIBBSC_BSC_H_
#define SPRING_LIBBSC_BSC_H_

#include <cstdint>
#include <string>

namespace spring {
namespace bsc {

void BSC_decompress(const char *infile, const char *outfile);

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param);

} // namespace bsc
} // namespace spring

#endif

} // extern "C++"
#endif
