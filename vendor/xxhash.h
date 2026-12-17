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

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#endif

#if defined(__cplusplus)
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
typedef uint8_t xxh_u8;
typedef uint32_t xxh_u32;
typedef uint64_t xxh_u64;
#else
#if UINT_MAX == 0xFFFFFFFFUL
typedef unsigned int xxh_u32;
#elif ULONG_MAX == 0xFFFFFFFFUL
typedef unsigned long xxh_u32;
#else
#error "unsupported platform: need a 32-bit type"
#endif
typedef unsigned char xxh_u8;
#if defined(__LP64__) && ULONG_MAX == 0xFFFFFFFFFFFFFFFFULL
typedef unsigned long xxh_u64;
#else
typedef unsigned long long xxh_u64;
#endif
#endif

#if defined(__GNUC__)
#define XXH_PUREF __attribute__((__pure__))
#else
#define XXH_PUREF
#endif

#if defined(__GNUC__)
#define XXH_PUBLIC_API static __inline __attribute__((__unused__))
#elif defined(_MSC_VER)
#define XXH_PUBLIC_API static __inline
#elif defined(__cplusplus) ||                                                  \
    (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#define XXH_PUBLIC_API static inline
#else
#define XXH_PUBLIC_API static
#endif

#ifndef XXH_FORCE_MEMORY_ACCESS
#if defined(__GNUC__) && !(defined(__ARM_ARCH) && __ARM_ARCH < 7 &&            \
                           defined(__ARM_FEATURE_UNALIGNED))
#define XXH_FORCE_MEMORY_ACCESS 1
#endif
#endif

#ifndef XXH_SIZE_OPT
#if (defined(__GNUC__) || defined(__clang__)) && defined(__OPTIMIZE_SIZE__)
#define XXH_SIZE_OPT 1
#else
#define XXH_SIZE_OPT 0
#endif
#endif

#ifndef XXH_FORCE_ALIGN_CHECK
#if XXH_SIZE_OPT >= 1 || defined(__i386) || defined(__x86_64__) ||             \
    defined(__aarch64__) || defined(__ARM_FEATURE_UNALIGNED) ||                \
    defined(_M_IX86) || defined(_M_X64) || defined(_M_ARM64) ||                \
    defined(_M_ARM)
#define XXH_FORCE_ALIGN_CHECK 0
#else
#define XXH_FORCE_ALIGN_CHECK 1
#endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#define XXH_COMPILER_GUARD(var) __asm__("" : "+r"(var))
#else
#define XXH_COMPILER_GUARD(var) ((void)0)
#endif

#if defined(__GNUC__) || defined(__clang__)
#define XXH_FORCE_INLINE                                                       \
  static __inline__ __attribute__((__always_inline__, __unused__))
#elif defined(_MSC_VER)
#define XXH_FORCE_INLINE static __forceinline
#elif defined(__cplusplus) ||                                                  \
    (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#define XXH_FORCE_INLINE static inline
#else
#define XXH_FORCE_INLINE static
#endif

#if defined(XXH_DEBUGLEVEL) && (XXH_DEBUGLEVEL >= 1)
#include <assert.h>
#define XXH_ASSERT(c) assert(c)
#else
#define XXH_ASSERT(c) ((void)0)
#endif

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 2))
static xxh_u32 XXH_read32(const void *memPtr) {
  return *(const xxh_u32 *)memPtr;
}
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 1))
static xxh_u32 XXH_read32(const void *ptr) {
  typedef __attribute__((__aligned__(1))) xxh_u32 xxh_unalign32;
  return *((const xxh_unalign32 *)ptr);
}
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))
#else
static xxh_u32 XXH_read32(const void *memPtr) {
  xxh_u32 val;
  memcpy(&val, memPtr, sizeof(val));
  return val;
}
#endif

#ifndef XXH_CPU_LITTLE_ENDIAN
#if defined(_WIN32) || defined(__LITTLE_ENDIAN__) ||                           \
    (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define XXH_CPU_LITTLE_ENDIAN 1
#elif defined(__BIG_ENDIAN__) ||                                               \
    (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define XXH_CPU_LITTLE_ENDIAN 0
#else
static int XXH_isLittleEndian(void) {
  const union {
    xxh_u32 u;
    xxh_u8 c[4];
  } one = {1};
  return one.c[0];
}
#define XXH_CPU_LITTLE_ENDIAN XXH_isLittleEndian()
#endif
#endif

#ifdef __has_builtin
#define XXH_HAS_BUILTIN(x) __has_builtin(x)
#else
#define XXH_HAS_BUILTIN(x) 0
#endif

#if !defined(NO_CLANG_BUILTIN) && XXH_HAS_BUILTIN(__builtin_rotateleft64)
#define XXH_rotl64 __builtin_rotateleft64
#elif defined(_MSC_VER)
#define XXH_rotl64(x, r) _rotl64(x, r)
#else
#define XXH_rotl64(x, r) (((x) << (r)) | ((x) >> (64 - (r))))
#endif

#if defined(_MSC_VER)
#define XXH_swap32 _byteswap_ulong
#elif defined(__GNUC__) && ((__GNUC__ * 100 + __GNUC_MINOR__) >= 403)
#define XXH_swap32 __builtin_bswap32
#else
static xxh_u32 XXH_swap32(xxh_u32 x) {
  return ((x << 24) & 0xff000000U) | ((x << 8) & 0x00ff0000U) |
         ((x >> 8) & 0x0000ff00U) | ((x >> 24) & 0x000000ffU);
}
#endif

typedef enum { XXH_aligned, XXH_unaligned } XXH_alignment;

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))
XXH_FORCE_INLINE xxh_u32 XXH_readLE32(const void *memPtr) {
  const xxh_u8 *bytePtr = (const xxh_u8 *)memPtr;
  return bytePtr[0] | ((xxh_u32)bytePtr[1] << 8) | ((xxh_u32)bytePtr[2] << 16) |
         ((xxh_u32)bytePtr[3] << 24);
}
#else
XXH_FORCE_INLINE xxh_u32 XXH_readLE32(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_read32(ptr) : XXH_swap32(XXH_read32(ptr));
}
#endif

XXH_FORCE_INLINE xxh_u32 XXH_readLE32_align(const void *ptr,
                                            XXH_alignment align) {
  if (align == XXH_unaligned) {
    return XXH_readLE32(ptr);
  }
  return XXH_CPU_LITTLE_ENDIAN ? *(const xxh_u32 *)ptr
                               : XXH_swap32(*(const xxh_u32 *)ptr);
}

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 2))
static xxh_u64 XXH_read64(const void *memPtr) {
  return *(const xxh_u64 *)memPtr;
}
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 1))
static xxh_u64 XXH_read64(const void *ptr) {
  typedef __attribute__((__aligned__(1))) xxh_u64 xxh_unalign64;
  return *((const xxh_unalign64 *)ptr);
}
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))
#else
static xxh_u64 XXH_read64(const void *memPtr) {
  xxh_u64 val;
  memcpy(&val, memPtr, sizeof(val));
  return val;
}
#endif

#if defined(_MSC_VER)
#define XXH_swap64 _byteswap_uint64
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

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))
XXH_FORCE_INLINE xxh_u64 XXH_readLE64(const void *memPtr) {
  const xxh_u8 *bytePtr = (const xxh_u8 *)memPtr;
  return bytePtr[0] | ((xxh_u64)bytePtr[1] << 8) | ((xxh_u64)bytePtr[2] << 16) |
         ((xxh_u64)bytePtr[3] << 24) | ((xxh_u64)bytePtr[4] << 32) |
         ((xxh_u64)bytePtr[5] << 40) | ((xxh_u64)bytePtr[6] << 48) |
         ((xxh_u64)bytePtr[7] << 56);
}
#else
XXH_FORCE_INLINE xxh_u64 XXH_readLE64(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_read64(ptr) : XXH_swap64(XXH_read64(ptr));
}
#endif

XXH_FORCE_INLINE xxh_u64 XXH_readLE64_align(const void *ptr,
                                            XXH_alignment align) {
  if (align == XXH_unaligned) {
    return XXH_readLE64(ptr);
  }
  return XXH_CPU_LITTLE_ENDIAN ? *(const xxh_u64 *)ptr
                               : XXH_swap64(*(const xxh_u64 *)ptr);
}

#define XXH_PRIME64_1 0x9E3779B185EBCA87ULL
#define XXH_PRIME64_2 0xC2B2AE3D27D4EB4FULL
#define XXH_PRIME64_3 0x165667B19E3779F9ULL
#define XXH_PRIME64_4 0x85EBCA77C2B2AE63ULL
#define XXH_PRIME64_5 0x27D4EB2F165667C5ULL

static xxh_u64 XXH64_round(xxh_u64 acc, xxh_u64 input) {
  acc += input * XXH_PRIME64_2;
  acc = XXH_rotl64(acc, 31);
  acc *= XXH_PRIME64_1;
#if defined(__AVX512F__) && !defined(XXH_ENABLE_AUTOVECTORIZE)
  XXH_COMPILER_GUARD(acc);
#endif
  return acc;
}

static xxh_u64 XXH64_mergeRound(xxh_u64 acc, xxh_u64 val) {
  val = XXH64_round(0, val);
  acc ^= val;
  acc = acc * XXH_PRIME64_1 + XXH_PRIME64_4;
  return acc;
}

static xxh_u64 XXH64_avalanche(xxh_u64 hash) {
  hash ^= hash >> 33;
  hash *= XXH_PRIME64_2;
  hash ^= hash >> 29;
  hash *= XXH_PRIME64_3;
  hash ^= hash >> 32;
  return hash;
}

#define XXH_get32bits(p) XXH_readLE32_align(p, align)
#define XXH_get64bits(p) XXH_readLE64_align(p, align)

static XXH_PUREF xxh_u64 XXH64_finalize(xxh_u64 hash, const xxh_u8 *ptr,
                                        size_t len, XXH_alignment align) {
  if (ptr == NULL) {
    XXH_ASSERT(len == 0);
  }
  len &= 31;
  while (len >= 8) {
    xxh_u64 const k1 = XXH64_round(0, XXH_get64bits(ptr));
    ptr += 8;
    hash ^= k1;
    hash = XXH_rotl64(hash, 27) * XXH_PRIME64_1 + XXH_PRIME64_4;
    len -= 8;
  }
  if (len >= 4) {
    hash ^= (xxh_u64)(XXH_get32bits(ptr)) * XXH_PRIME64_1;
    ptr += 4;
    hash = XXH_rotl64(hash, 23) * XXH_PRIME64_2 + XXH_PRIME64_3;
    len -= 4;
  }
  while (len > 0) {
    hash ^= (*ptr++) * XXH_PRIME64_5;
    hash = XXH_rotl64(hash, 11) * XXH_PRIME64_1;
    --len;
  }
  return XXH64_avalanche(hash);
}

XXH_FORCE_INLINE XXH_PUREF xxh_u64 XXH64_endian_align(const xxh_u8 *input,
                                                      size_t len, xxh_u64 seed,
                                                      XXH_alignment align) {
  xxh_u64 h64;
  if (input == NULL) {
    XXH_ASSERT(len == 0);
  }

  if (len >= 32) {
    const xxh_u8 *const bEnd = input + len;
    const xxh_u8 *const limit = bEnd - 31;
    xxh_u64 v1 = seed + XXH_PRIME64_1 + XXH_PRIME64_2;
    xxh_u64 v2 = seed + XXH_PRIME64_2;
    xxh_u64 v3 = seed;
    xxh_u64 v4 = seed - XXH_PRIME64_1;

    do {
      v1 = XXH64_round(v1, XXH_get64bits(input));
      input += 8;
      v2 = XXH64_round(v2, XXH_get64bits(input));
      input += 8;
      v3 = XXH64_round(v3, XXH_get64bits(input));
      input += 8;
      v4 = XXH64_round(v4, XXH_get64bits(input));
      input += 8;
    } while (input < limit);

    h64 = XXH_rotl64(v1, 1) + XXH_rotl64(v2, 7) + XXH_rotl64(v3, 12) +
          XXH_rotl64(v4, 18);
    h64 = XXH64_mergeRound(h64, v1);
    h64 = XXH64_mergeRound(h64, v2);
    h64 = XXH64_mergeRound(h64, v3);
    h64 = XXH64_mergeRound(h64, v4);
  } else {
    h64 = seed + XXH_PRIME64_5;
  }

  h64 += (xxh_u64)len;
  return XXH64_finalize(h64, input, len, align);
}

XXH_PUBLIC_API XXH_PUREF xxh_u64 XXH64(const void *input, size_t len,
                                       xxh_u64 seed) {
  if (XXH_FORCE_ALIGN_CHECK) {
    if ((((size_t)input) & 7) == 0) {
      return XXH64_endian_align((const xxh_u8 *)input, len, seed, XXH_aligned);
    }
  }
  return XXH64_endian_align((const xxh_u8 *)input, len, seed, XXH_unaligned);
}

#if defined(__cplusplus)
}
#endif

#endif
