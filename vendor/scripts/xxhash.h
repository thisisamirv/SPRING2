/*
 * xxHash - Extremely Fast Hash algorithm
 * Header File
 * Copyright (C) 2012-2023 Yann Collet
 *
 * BSD 2-Clause License (https://www.opensource.org/licenses/bsd-license.php)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *    * Redistributions of source code must retain the above copyright
 *      notice, this list of conditions and the following disclaimer.
 *    * Redistributions in binary form must reproduce the above
 *      copyright notice, this list of conditions and the following disclaimer
 *      in the documentation and/or other materials provided with the
 *      distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * You can contact the author at:
 *   - xxHash homepage: https://www.xxhash.com
 *   - xxHash source repository: https://github.com/Cyan4973/xxHash
 */

#ifndef SPRING2_XXHASH_H
#define SPRING2_XXHASH_H

#ifdef _MSC_VER
#include <intrin.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(__VMS) &&                                                         \
    (defined(__cplusplus) ||                                                   \
     (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)))
#ifdef _AIX
#include <inttypes.h>
#else
#include <stdint.h>
#endif
typedef uint32_t xxh_u32;
typedef uint64_t xxh_u64;
#else
#include <limits.h>
#if UINT_MAX == 0xFFFFFFFFUL
typedef unsigned int xxh_u32;
#elif ULONG_MAX == 0xFFFFFFFFUL
typedef unsigned long xxh_u32;
#else
#error "unsupported platform: need a 32-bit type"
#endif
#if defined(__LP64__) && ULONG_MAX == 0xFFFFFFFFFFFFFFFFULL
typedef unsigned long xxh_u64;
#else
typedef unsigned long long xxh_u64;
#endif
#endif

#ifdef __GNUC__
#define XXH_PUBLIC_API static __inline __attribute__((__unused__, __pure__))
#elif defined(_MSC_VER)
#define XXH_PUBLIC_API static __inline
#elif defined(__cplusplus) ||                                                  \
    (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#define XXH_PUBLIC_API static inline
#else
#define XXH_PUBLIC_API static
#endif

#if defined(_WIN32) || defined(__LITTLE_ENDIAN__) ||                           \
    (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define XXH_CPU_LITTLE_ENDIAN                                                  \
  1 // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.
#elif defined(__BIG_ENDIAN__) ||                                               \
    (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define XXH_CPU_LITTLE_ENDIAN 0
#else
static int XXH_isLittleEndian(void) {
  const union {
    xxh_u32 u;
    unsigned char c[4];
  } one = {1};
  return one.c[0];
}
#define XXH_CPU_LITTLE_ENDIAN XXH_isLittleEndian()
#endif

#ifdef __has_builtin
#define XXH_HAS_BUILTIN(x)                                                     \
  __has_builtin(                                                               \
      x) // NOLINT(cppcoreguidelines-macro-usage) -- required for compiler feature detection in C and C++.
#else
#define XXH_HAS_BUILTIN(x)                                                     \
  0 // NOLINT(cppcoreguidelines-macro-usage) -- required for compiler feature detection in C and C++.
#endif

#if !defined(NO_CLANG_BUILTIN) && XXH_HAS_BUILTIN(__builtin_rotateleft64)
#define XXH_rotl64 __builtin_rotateleft64
#elif defined(_MSC_VER)
#define XXH_rotl64(x, r) _rotl64(x, r)
#else
#define XXH_rotl64(x, r) (((x) << (r)) | ((x) >> (64 - (r))))
#endif

#ifdef _MSC_VER
#define XXH_swap64                                                             \
  _byteswap_uint64 // NOLINT(misc-include-cleaner) -- supplied by the MSVC intrinsics header.
#elif defined(__GNUC__) && ((__GNUC__ * 100 + __GNUC_MINOR__) >= 403)
#define XXH_swap64 __builtin_bswap64
#else
static xxh_u64 XXH_swap64(xxh_u64 x) {
  return ((x << 56) & 0xff00000000000000ULL) |
         ((x << 40) & 0x00ff000000000000ULL) |
         ((x << 24) & 0x0000ff0000000000ULL) |
         ((x << 8) & 0x000000ff00000000ULL) |
         ((x >> 8) & 0x00000000ff000000ULL) |
         ((x >> 24) & 0x0000000000ff0000ULL) |
         ((x >> 40) & 0x000000000000ff00ULL) |
         ((x >> 56) & 0x00000000000000ffULL);
}
#endif

#define XXH_PRIME64_1                                                          \
  0x9E3779B185EBCA87ULL // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.
#define XXH_PRIME64_2                                                          \
  0xC2B2AE3D27D4EB4FULL // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.
#define XXH_PRIME64_3                                                          \
  0x165667B19E3779F9ULL // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.
#define XXH_PRIME64_4                                                          \
  0x85EBCA77C2B2AE63ULL // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.
#define XXH_PRIME64_5                                                          \
  0x27D4EB2F165667C5ULL // NOLINT(cppcoreguidelines-macro-usage) -- retained for the public C-compatible implementation.

/* Hash the native byte representation of one uint64_t, as XXH64 did. */
/* The established API takes a value and a seed of the same type. */
XXH_PUBLIC_API xxh_u64
// NOLINTNEXTLINE(modernize-use-trailing-return-type, bugprone-easily-swappable-parameters) -- preserve the C-compatible API signature and established parameter order.
XXH64_uint64(xxh_u64 val, xxh_u64 seed) {
  xxh_u64 hash = seed + XXH_PRIME64_5 + 8;
  xxh_u64 lane = (XXH_CPU_LITTLE_ENDIAN != 0) ? val : XXH_swap64(val);
  lane *= XXH_PRIME64_2;
  lane = XXH_rotl64(lane, 31);
  lane *= XXH_PRIME64_1;
  hash ^= lane;
  hash = (XXH_rotl64(hash, 27) * XXH_PRIME64_1) + XXH_PRIME64_4;
  hash ^= hash >> 33U;
  hash *= XXH_PRIME64_2;
  hash ^= hash >> 29U;
  hash *= XXH_PRIME64_3;
  hash ^= hash >> 32U;
  return hash;
}

#ifdef __cplusplus
}
#endif

#endif
