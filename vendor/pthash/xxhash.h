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

/* SPRING2: XXH64 one-shot only (XXH32/XXH3/streaming carved out). */
#define XXH_NO_STREAM
#define XXH_NO_XXH3

#if defined(__cplusplus)
extern "C" {
#endif

#ifdef XXH_DOXYGEN

#define XXH_STATIC_LINKING_ONLY

#define XXH_IMPLEMENTATION

#define XXH_INLINE_ALL
#undef XXH_INLINE_ALL

#define XXH_PRIVATE_API
#undef XXH_PRIVATE_API

#define XXH_NAMESPACE
#undef XXH_NAMESPACE
#endif

#if (defined(XXH_INLINE_ALL) || defined(XXH_PRIVATE_API)) &&                   \
    !defined(XXH_INLINE_ALL_31684351384)

#define XXH_INLINE_ALL_31684351384

#undef XXH_STATIC_LINKING_ONLY
#define XXH_STATIC_LINKING_ONLY

#undef XXH_PUBLIC_API
#if defined(__GNUC__)
#define XXH_PUBLIC_API static __inline __attribute__((__unused__))
#elif defined(__cplusplus) ||                                                  \
    (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#define XXH_PUBLIC_API static inline
#elif defined(_MSC_VER)
#define XXH_PUBLIC_API static __inline
#else

#define XXH_PUBLIC_API static
#endif

#undef XXH_versionNumber

#undef XXH32
#undef XXH32_createState
#undef XXH32_freeState
#undef XXH32_reset
#undef XXH32_update
#undef XXH32_digest
#undef XXH32_copyState
#undef XXH32_canonicalFromHash
#undef XXH32_hashFromCanonical

#undef XXH64
#undef XXH64_createState
#undef XXH64_freeState
#undef XXH64_reset
#undef XXH64_update
#undef XXH64_digest
#undef XXH64_copyState
#undef XXH64_canonicalFromHash
#undef XXH64_hashFromCanonical

#undef XXH3_64bits
#undef XXH3_64bits_withSecret
#undef XXH3_64bits_withSeed
#undef XXH3_64bits_withSecretandSeed
#undef XXH3_createState
#undef XXH3_freeState
#undef XXH3_copyState
#undef XXH3_64bits_reset
#undef XXH3_64bits_reset_withSeed
#undef XXH3_64bits_reset_withSecret
#undef XXH3_64bits_update
#undef XXH3_64bits_digest
#undef XXH3_generateSecret

#undef XXH128
#undef XXH3_128bits
#undef XXH3_128bits_withSeed
#undef XXH3_128bits_withSecret
#undef XXH3_128bits_reset
#undef XXH3_128bits_reset_withSeed
#undef XXH3_128bits_reset_withSecret
#undef XXH3_128bits_reset_withSecretandSeed
#undef XXH3_128bits_update
#undef XXH3_128bits_digest
#undef XXH128_isEqual
#undef XXH128_cmp
#undef XXH128_canonicalFromHash
#undef XXH128_hashFromCanonical

#undef XXH_NAMESPACE

#define XXH_NAMESPACE XXH_INLINE_

#define XXH_IPREF(Id) XXH_NAMESPACE##Id
#define XXH_OK XXH_IPREF(XXH_OK)
#define XXH_ERROR XXH_IPREF(XXH_ERROR)
#define XXH_errorcode XXH_IPREF(XXH_errorcode)
#define XXH32_canonical_t XXH_IPREF(XXH32_canonical_t)
#define XXH64_canonical_t XXH_IPREF(XXH64_canonical_t)
#define XXH128_canonical_t XXH_IPREF(XXH128_canonical_t)
#define XXH32_state_s XXH_IPREF(XXH32_state_s)
#define XXH32_state_t XXH_IPREF(XXH32_state_t)
#define XXH64_state_s XXH_IPREF(XXH64_state_s)
#define XXH64_state_t XXH_IPREF(XXH64_state_t)
#define XXH3_state_s XXH_IPREF(XXH3_state_s)
#define XXH3_state_t XXH_IPREF(XXH3_state_t)
#define XXH128_hash_t XXH_IPREF(XXH128_hash_t)

#undef XXHASH_H_5627135585666179
#undef XXHASH_H_STATIC_13879238742
#endif

#ifndef XXHASH_H_5627135585666179
#define XXHASH_H_5627135585666179 1

#if !defined(XXH_INLINE_ALL) && !defined(XXH_PRIVATE_API)
#if defined(_WIN32) && defined(_MSC_VER) &&                                    \
    (defined(XXH_IMPORT) || defined(XXH_EXPORT))
#ifdef XXH_EXPORT
#define XXH_PUBLIC_API __declspec(dllexport)
#elif XXH_IMPORT
#define XXH_PUBLIC_API __declspec(dllimport)
#endif
#else
#define XXH_PUBLIC_API
#endif
#endif

#ifdef XXH_NAMESPACE
#define XXH_CAT(A, B) A##B
#define XXH_NAME2(A, B) XXH_CAT(A, B)
#define XXH_versionNumber XXH_NAME2(XXH_NAMESPACE, XXH_versionNumber)

#define XXH32 XXH_NAME2(XXH_NAMESPACE, XXH32)
#define XXH32_createState XXH_NAME2(XXH_NAMESPACE, XXH32_createState)
#define XXH32_freeState XXH_NAME2(XXH_NAMESPACE, XXH32_freeState)
#define XXH32_reset XXH_NAME2(XXH_NAMESPACE, XXH32_reset)
#define XXH32_update XXH_NAME2(XXH_NAMESPACE, XXH32_update)
#define XXH32_digest XXH_NAME2(XXH_NAMESPACE, XXH32_digest)
#define XXH32_copyState XXH_NAME2(XXH_NAMESPACE, XXH32_copyState)
#define XXH32_canonicalFromHash                                                \
  XXH_NAME2(XXH_NAMESPACE, XXH32_canonicalFromHash)
#define XXH32_hashFromCanonical                                                \
  XXH_NAME2(XXH_NAMESPACE, XXH32_hashFromCanonical)

#define XXH64 XXH_NAME2(XXH_NAMESPACE, XXH64)
#define XXH64_createState XXH_NAME2(XXH_NAMESPACE, XXH64_createState)
#define XXH64_freeState XXH_NAME2(XXH_NAMESPACE, XXH64_freeState)
#define XXH64_reset XXH_NAME2(XXH_NAMESPACE, XXH64_reset)
#define XXH64_update XXH_NAME2(XXH_NAMESPACE, XXH64_update)
#define XXH64_digest XXH_NAME2(XXH_NAMESPACE, XXH64_digest)
#define XXH64_copyState XXH_NAME2(XXH_NAMESPACE, XXH64_copyState)
#define XXH64_canonicalFromHash                                                \
  XXH_NAME2(XXH_NAMESPACE, XXH64_canonicalFromHash)
#define XXH64_hashFromCanonical                                                \
  XXH_NAME2(XXH_NAMESPACE, XXH64_hashFromCanonical)

#define XXH3_64bits XXH_NAME2(XXH_NAMESPACE, XXH3_64bits)
#define XXH3_64bits_withSecret XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_withSecret)
#define XXH3_64bits_withSeed XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_withSeed)
#define XXH3_64bits_withSecretandSeed                                          \
  XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_withSecretandSeed)
#define XXH3_createState XXH_NAME2(XXH_NAMESPACE, XXH3_createState)
#define XXH3_freeState XXH_NAME2(XXH_NAMESPACE, XXH3_freeState)
#define XXH3_copyState XXH_NAME2(XXH_NAMESPACE, XXH3_copyState)
#define XXH3_64bits_reset XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_reset)
#define XXH3_64bits_reset_withSeed                                             \
  XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_reset_withSeed)
#define XXH3_64bits_reset_withSecret                                           \
  XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_reset_withSecret)
#define XXH3_64bits_reset_withSecretandSeed                                    \
  XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_reset_withSecretandSeed)
#define XXH3_64bits_update XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_update)
#define XXH3_64bits_digest XXH_NAME2(XXH_NAMESPACE, XXH3_64bits_digest)
#define XXH3_generateSecret XXH_NAME2(XXH_NAMESPACE, XXH3_generateSecret)
#define XXH3_generateSecret_fromSeed                                           \
  XXH_NAME2(XXH_NAMESPACE, XXH3_generateSecret_fromSeed)

#define XXH128 XXH_NAME2(XXH_NAMESPACE, XXH128)
#define XXH3_128bits XXH_NAME2(XXH_NAMESPACE, XXH3_128bits)
#define XXH3_128bits_withSeed XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_withSeed)
#define XXH3_128bits_withSecret                                                \
  XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_withSecret)
#define XXH3_128bits_withSecretandSeed                                         \
  XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_withSecretandSeed)
#define XXH3_128bits_reset XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_reset)
#define XXH3_128bits_reset_withSeed                                            \
  XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_reset_withSeed)
#define XXH3_128bits_reset_withSecret                                          \
  XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_reset_withSecret)
#define XXH3_128bits_reset_withSecretandSeed                                   \
  XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_reset_withSecretandSeed)
#define XXH3_128bits_update XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_update)
#define XXH3_128bits_digest XXH_NAME2(XXH_NAMESPACE, XXH3_128bits_digest)
#define XXH128_isEqual XXH_NAME2(XXH_NAMESPACE, XXH128_isEqual)
#define XXH128_cmp XXH_NAME2(XXH_NAMESPACE, XXH128_cmp)
#define XXH128_canonicalFromHash                                               \
  XXH_NAME2(XXH_NAMESPACE, XXH128_canonicalFromHash)
#define XXH128_hashFromCanonical                                               \
  XXH_NAME2(XXH_NAMESPACE, XXH128_hashFromCanonical)
#endif

#if !defined(XXH_INLINE_ALL) && !defined(XXH_PRIVATE_API)
#if defined(_WIN32) && defined(_MSC_VER) &&                                    \
    (defined(XXH_IMPORT) || defined(XXH_EXPORT))
#ifdef XXH_EXPORT
#define XXH_PUBLIC_API __declspec(dllexport)
#elif XXH_IMPORT
#define XXH_PUBLIC_API __declspec(dllimport)
#endif
#else
#define XXH_PUBLIC_API
#endif
#endif

#if defined(__GNUC__)
#define XXH_CONSTF __attribute__((__const__))
#define XXH_PUREF __attribute__((__pure__))
#define XXH_MALLOCF __attribute__((__malloc__))
#else
#define XXH_CONSTF
#define XXH_PUREF
#define XXH_MALLOCF
#endif

#define XXH_VERSION_MAJOR 0
#define XXH_VERSION_MINOR 8
#define XXH_VERSION_RELEASE 3

#define XXH_VERSION_NUMBER                                                     \
  (XXH_VERSION_MAJOR * 100 * 100 + XXH_VERSION_MINOR * 100 +                   \
   XXH_VERSION_RELEASE)

XXH_PUBLIC_API XXH_CONSTF unsigned XXH_versionNumber(void);

#include <stddef.h>

typedef enum { XXH_OK = 0, XXH_ERROR } XXH_errorcode;

#if defined(XXH_DOXYGEN)

typedef uint32_t XXH32_hash_t;

#elif !defined(__VMS) &&                                                       \
    (defined(__cplusplus) ||                                                   \
     (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)))
#ifdef _AIX
#include <inttypes.h>
#else
#include <stdint.h>
#endif
typedef uint32_t XXH32_hash_t;

#else
#include <limits.h>
#if UINT_MAX == 0xFFFFFFFFUL
typedef unsigned int XXH32_hash_t;
#elif ULONG_MAX == 0xFFFFFFFFUL
typedef unsigned long XXH32_hash_t;
#else
#error "unsupported platform: need a 32-bit type"
#endif
#endif

#ifdef __has_attribute
#define XXH_HAS_ATTRIBUTE(x) __has_attribute(x)
#else
#define XXH_HAS_ATTRIBUTE(x) 0
#endif

#define XXH_C23_VN 201711L

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= XXH_C23_VN) &&           \
    defined(__has_c_attribute)
#define XXH_HAS_C_ATTRIBUTE(x) __has_c_attribute(x)
#else
#define XXH_HAS_C_ATTRIBUTE(x) 0
#endif

#if defined(__cplusplus) && defined(__has_cpp_attribute)
#define XXH_HAS_CPP_ATTRIBUTE(x) __has_cpp_attribute(x)
#else
#define XXH_HAS_CPP_ATTRIBUTE(x) 0
#endif

#if XXH_HAS_C_ATTRIBUTE(fallthrough) || XXH_HAS_CPP_ATTRIBUTE(fallthrough)
#define XXH_FALLTHROUGH [[fallthrough]]
#elif XXH_HAS_ATTRIBUTE(__fallthrough__)
#define XXH_FALLTHROUGH __attribute__((__fallthrough__))
#else
#define XXH_FALLTHROUGH
#endif

#if XXH_HAS_ATTRIBUTE(noescape)
#define XXH_NOESCAPE __attribute__((__noescape__))
#else
#define XXH_NOESCAPE
#endif

#ifndef XXH_NO_LONG_LONG

#if defined(XXH_DOXYGEN)

typedef uint64_t XXH64_hash_t;
#elif !defined(__VMS) &&                                                       \
    (defined(__cplusplus) ||                                                   \
     (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)))
#ifdef _AIX
#include <inttypes.h>
#else
#include <stdint.h>
#endif
typedef uint64_t XXH64_hash_t;
#else
#include <limits.h>
#if defined(__LP64__) && ULONG_MAX == 0xFFFFFFFFFFFFFFFFULL

typedef unsigned long XXH64_hash_t;
#else

typedef unsigned long long XXH64_hash_t;
#endif
#endif

XXH_PUBLIC_API XXH_PUREF XXH64_hash_t XXH64(XXH_NOESCAPE const void *input,
                                            size_t length, XXH64_hash_t seed);

typedef struct {
  unsigned char digest[sizeof(XXH64_hash_t)];
} XXH64_canonical_t;

#endif

#endif

#if defined(XXH_STATIC_LINKING_ONLY) && !defined(XXHASH_H_STATIC_13879238742)
#define XXHASH_H_STATIC_13879238742

#ifndef XXH_NO_LONG_LONG

struct XXH64_state_s {
  XXH64_hash_t total_len;
  XXH64_hash_t v[4];
  XXH64_hash_t mem64[4];

  XXH32_hash_t memsize;
  XXH32_hash_t reserved32;
  XXH64_hash_t reserved64;
};

#endif
#if defined(XXH_INLINE_ALL) || defined(XXH_PRIVATE_API)
#define XXH_IMPLEMENTATION
#endif

#endif

#if (defined(XXH_INLINE_ALL) || defined(XXH_PRIVATE_API) ||                    \
     defined(XXH_IMPLEMENTATION)) &&                                           \
    !defined(XXH_IMPLEM_13a8737387)
#define XXH_IMPLEM_13a8737387

#ifdef XXH_DOXYGEN

#define XXH_NO_LONG_LONG
#undef XXH_NO_LONG_LONG

#define XXH_FORCE_MEMORY_ACCESS 0

#define XXH_SIZE_OPT 0

#define XXH_FORCE_ALIGN_CHECK 0

#define XXH_NO_INLINE_HINTS 0

#define XXH3_INLINE_SECRET 0

#define XXH32_ENDJMP 0

#define XXH_OLD_NAMES
#undef XXH_OLD_NAMES

#define XXH_NO_STREAM
#undef XXH_NO_STREAM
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

#ifndef XXH_NO_INLINE_HINTS
#if XXH_SIZE_OPT >= 1 || defined(__NO_INLINE__)
#define XXH_NO_INLINE_HINTS 1
#else
#define XXH_NO_INLINE_HINTS 0
#endif
#endif

#ifndef XXH3_INLINE_SECRET
#if (defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12) ||            \
    !defined(XXH_INLINE_ALL)
#define XXH3_INLINE_SECRET 0
#else
#define XXH3_INLINE_SECRET 1
#endif
#endif

#ifndef XXH32_ENDJMP

#define XXH32_ENDJMP 0
#endif

#if defined(XXH_NO_STREAM)

#elif defined(XXH_NO_STDLIB)

static XXH_CONSTF void *XXH_malloc(size_t s) {
  (void)s;
  return NULL;
}
static void XXH_free(void *p) { (void)p; }

#else

#include <stdlib.h>

static XXH_MALLOCF void *XXH_malloc(size_t s) { return malloc(s); }

static void XXH_free(void *p) { free(p); }

#endif

#include <string.h>

static void *XXH_memcpy(void *dest, const void *src, size_t size) {
  return memcpy(dest, src, size);
}

#include <limits.h>

#ifdef _MSC_VER
#pragma warning(disable : 4127)
#endif

#if XXH_NO_INLINE_HINTS
#if defined(__GNUC__) || defined(__clang__)
#define XXH_FORCE_INLINE static __attribute__((__unused__))
#else
#define XXH_FORCE_INLINE static
#endif
#define XXH_NO_INLINE static

#elif defined(__GNUC__) || defined(__clang__)
#define XXH_FORCE_INLINE                                                       \
  static __inline__ __attribute__((__always_inline__, __unused__))
#define XXH_NO_INLINE static __attribute__((__noinline__))
#elif defined(_MSC_VER)
#define XXH_FORCE_INLINE static __forceinline
#define XXH_NO_INLINE static __declspec(noinline)
#elif defined(__cplusplus) ||                                                  \
    (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#define XXH_FORCE_INLINE static inline
#define XXH_NO_INLINE static
#else
#define XXH_FORCE_INLINE static
#define XXH_NO_INLINE static
#endif

#if XXH3_INLINE_SECRET
#define XXH3_WITH_SECRET_INLINE XXH_FORCE_INLINE
#else
#define XXH3_WITH_SECRET_INLINE XXH_NO_INLINE
#endif

#ifndef XXH_DEBUGLEVEL
#ifdef DEBUGLEVEL
#define XXH_DEBUGLEVEL DEBUGLEVEL
#else
#define XXH_DEBUGLEVEL 0
#endif
#endif

#if (XXH_DEBUGLEVEL >= 1)
#include <assert.h>
#define XXH_ASSERT(c) assert(c)
#else
#if defined(__INTEL_COMPILER)
#define XXH_ASSERT(c) XXH_ASSUME((unsigned char)(c))
#else
#define XXH_ASSERT(c) XXH_ASSUME(c)
#endif
#endif

#ifndef XXH_STATIC_ASSERT
#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define XXH_STATIC_ASSERT_WITH_MESSAGE(c, m)                                   \
  do {                                                                         \
    _Static_assert((c), m);                                                    \
  } while (0)
#elif defined(__cplusplus) && (__cplusplus >= 201103L)
#define XXH_STATIC_ASSERT_WITH_MESSAGE(c, m)                                   \
  do {                                                                         \
    static_assert((c), m);                                                     \
  } while (0)
#else
#define XXH_STATIC_ASSERT_WITH_MESSAGE(c, m)                                   \
  do {                                                                         \
    struct xxh_sa {                                                            \
      char x[(c) ? 1 : -1];                                                    \
    };                                                                         \
  } while (0)
#endif
#define XXH_STATIC_ASSERT(c) XXH_STATIC_ASSERT_WITH_MESSAGE((c), #c)
#endif

#if defined(__GNUC__) || defined(__clang__)
#define XXH_COMPILER_GUARD(var) __asm__("" : "+r"(var))
#else
#define XXH_COMPILER_GUARD(var) ((void)0)
#endif

#if defined(__clang__) && defined(__ARM_ARCH) && !defined(__wasm__)
#define XXH_COMPILER_GUARD_CLANG_NEON(var) __asm__("" : "+w"(var))
#else
#define XXH_COMPILER_GUARD_CLANG_NEON(var) ((void)0)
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
#else
typedef unsigned char xxh_u8;
#endif
typedef XXH32_hash_t xxh_u32;

#ifdef XXH_OLD_NAMES
#warning                                                                       \
    "XXH_OLD_NAMES is planned to be removed starting v0.9. If the program depends on it, consider moving away from it by employing newer type names directly"
#define BYTE xxh_u8
#define U8 xxh_u8
#define U32 xxh_u32
#endif

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))

#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 2))

static xxh_u32 XXH_read32(const void *memPtr) {
  return *(const xxh_u32 *)memPtr;
}

#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 1))

#ifdef XXH_OLD_NAMES
typedef union {
  xxh_u32 u32;
} __attribute__((__packed__)) unalign;
#endif
static xxh_u32 XXH_read32(const void *ptr) {
  typedef __attribute__((__aligned__(1))) xxh_u32 xxh_unalign32;
  return *((const xxh_unalign32 *)ptr);
}

#else

static xxh_u32 XXH_read32(const void *memPtr) {
  xxh_u32 val;
  XXH_memcpy(&val, memPtr, sizeof(val));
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

#define XXH_GCC_VERSION (__GNUC__ * 100 + __GNUC_MINOR__)

#ifdef __has_builtin
#define XXH_HAS_BUILTIN(x) __has_builtin(x)
#else
#define XXH_HAS_BUILTIN(x) 0
#endif

#if XXH_HAS_BUILTIN(__builtin_unreachable)
#define XXH_UNREACHABLE() __builtin_unreachable()

#elif defined(_MSC_VER)
#define XXH_UNREACHABLE() __assume(0)

#else
#define XXH_UNREACHABLE()
#endif

#if XXH_HAS_BUILTIN(__builtin_assume)
#define XXH_ASSUME(c) __builtin_assume(c)
#else
#define XXH_ASSUME(c)                                                          \
  if (!(c)) {                                                                  \
    XXH_UNREACHABLE();                                                         \
  }
#endif

#if !defined(NO_CLANG_BUILTIN) && XXH_HAS_BUILTIN(__builtin_rotateleft32) &&   \
    XXH_HAS_BUILTIN(__builtin_rotateleft64)
#define XXH_rotl32 __builtin_rotateleft32
#define XXH_rotl64 __builtin_rotateleft64

#elif defined(_MSC_VER)
#define XXH_rotl32(x, r) _rotl(x, r)
#define XXH_rotl64(x, r) _rotl64(x, r)
#else
#define XXH_rotl32(x, r) (((x) << (r)) | ((x) >> (32 - (r))))
#define XXH_rotl64(x, r) (((x) << (r)) | ((x) >> (64 - (r))))
#endif

#if defined(_MSC_VER)
#define XXH_swap32 _byteswap_ulong
#elif XXH_GCC_VERSION >= 403
#define XXH_swap32 __builtin_bswap32
#else
static xxh_u32 XXH_swap32(xxh_u32 x) {
  return ((x << 24) & 0xff000000) | ((x << 8) & 0x00ff0000) |
         ((x >> 8) & 0x0000ff00) | ((x >> 24) & 0x000000ff);
}
#endif

typedef enum { XXH_aligned, XXH_unaligned } XXH_alignment;

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))

XXH_FORCE_INLINE xxh_u32 XXH_readLE32(const void *memPtr) {
  const xxh_u8 *bytePtr = (const xxh_u8 *)memPtr;
  return bytePtr[0] | ((xxh_u32)bytePtr[1] << 8) | ((xxh_u32)bytePtr[2] << 16) |
         ((xxh_u32)bytePtr[3] << 24);
}

XXH_FORCE_INLINE xxh_u32 XXH_readBE32(const void *memPtr) {
  const xxh_u8 *bytePtr = (const xxh_u8 *)memPtr;
  return bytePtr[3] | ((xxh_u32)bytePtr[2] << 8) | ((xxh_u32)bytePtr[1] << 16) |
         ((xxh_u32)bytePtr[0] << 24);
}

#else
XXH_FORCE_INLINE xxh_u32 XXH_readLE32(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_read32(ptr) : XXH_swap32(XXH_read32(ptr));
}

static xxh_u32 XXH_readBE32(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_swap32(XXH_read32(ptr)) : XXH_read32(ptr);
}
#endif

XXH_FORCE_INLINE xxh_u32 XXH_readLE32_align(const void *ptr,
                                            XXH_alignment align) {
  if (align == XXH_unaligned) {
    return XXH_readLE32(ptr);
  } else {
    return XXH_CPU_LITTLE_ENDIAN ? *(const xxh_u32 *)ptr
                                 : XXH_swap32(*(const xxh_u32 *)ptr);
  }
}

XXH_PUBLIC_API unsigned XXH_versionNumber(void) { return XXH_VERSION_NUMBER; }

#define XXH_PRIME32_1 0x9E3779B1U
#define XXH_PRIME32_2 0x85EBCA77U
#define XXH_PRIME32_3 0xC2B2AE3DU
#define XXH_PRIME32_4 0x27D4EB2FU
#define XXH_PRIME32_5 0x165667B1U

#ifdef XXH_OLD_NAMES
#define PRIME32_1 XXH_PRIME32_1
#define PRIME32_2 XXH_PRIME32_2
#define PRIME32_3 XXH_PRIME32_3
#define PRIME32_4 XXH_PRIME32_4
#define PRIME32_5 XXH_PRIME32_5
#endif

#ifndef XXH_NO_LONG_LONG

typedef XXH64_hash_t xxh_u64;

#ifdef XXH_OLD_NAMES
#define U64 xxh_u64
#endif

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 3))

#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 2))

static xxh_u64 XXH_read64(const void *memPtr) {
  return *(const xxh_u64 *)memPtr;
}

#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS == 1))

#ifdef XXH_OLD_NAMES
typedef union {
  xxh_u32 u32;
  xxh_u64 u64;
} __attribute__((__packed__)) unalign64;
#endif
static xxh_u64 XXH_read64(const void *ptr) {
  typedef __attribute__((__aligned__(1))) xxh_u64 xxh_unalign64;
  return *((const xxh_unalign64 *)ptr);
}

#else

static xxh_u64 XXH_read64(const void *memPtr) {
  xxh_u64 val;
  XXH_memcpy(&val, memPtr, sizeof(val));
  return val;
}

#endif

#if defined(_MSC_VER)
#define XXH_swap64 _byteswap_uint64
#elif XXH_GCC_VERSION >= 403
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

XXH_FORCE_INLINE xxh_u64 XXH_readBE64(const void *memPtr) {
  const xxh_u8 *bytePtr = (const xxh_u8 *)memPtr;
  return bytePtr[7] | ((xxh_u64)bytePtr[6] << 8) | ((xxh_u64)bytePtr[5] << 16) |
         ((xxh_u64)bytePtr[4] << 24) | ((xxh_u64)bytePtr[3] << 32) |
         ((xxh_u64)bytePtr[2] << 40) | ((xxh_u64)bytePtr[1] << 48) |
         ((xxh_u64)bytePtr[0] << 56);
}

#else
XXH_FORCE_INLINE xxh_u64 XXH_readLE64(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_read64(ptr) : XXH_swap64(XXH_read64(ptr));
}

static xxh_u64 XXH_readBE64(const void *ptr) {
  return XXH_CPU_LITTLE_ENDIAN ? XXH_swap64(XXH_read64(ptr)) : XXH_read64(ptr);
}
#endif

XXH_FORCE_INLINE xxh_u64 XXH_readLE64_align(const void *ptr,
                                            XXH_alignment align) {
  if (align == XXH_unaligned)
    return XXH_readLE64(ptr);
  else
    return XXH_CPU_LITTLE_ENDIAN ? *(const xxh_u64 *)ptr
                                 : XXH_swap64(*(const xxh_u64 *)ptr);
}

#define XXH_PRIME64_1 0x9E3779B185EBCA87ULL

#define XXH_PRIME64_2 0xC2B2AE3D27D4EB4FULL

#define XXH_PRIME64_3 0x165667B19E3779F9ULL

#define XXH_PRIME64_4 0x85EBCA77C2B2AE63ULL

#define XXH_PRIME64_5 0x27D4EB2F165667C5ULL

#ifdef XXH_OLD_NAMES
#define PRIME64_1 XXH_PRIME64_1
#define PRIME64_2 XXH_PRIME64_2
#define PRIME64_3 XXH_PRIME64_3
#define PRIME64_4 XXH_PRIME64_4
#define PRIME64_5 XXH_PRIME64_5
#endif

static xxh_u64 XXH64_round(xxh_u64 acc, xxh_u64 input) {
  acc += input * XXH_PRIME64_2;
  acc = XXH_rotl64(acc, 31);
  acc *= XXH_PRIME64_1;
#if (defined(__AVX512F__)) && !defined(XXH_ENABLE_AUTOVECTORIZE)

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
  if (ptr == NULL)
    XXH_ASSERT(len == 0);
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

#ifdef XXH_OLD_NAMES
#define PROCESS1_64 XXH_PROCESS1_64
#define PROCESS4_64 XXH_PROCESS4_64
#define PROCESS8_64 XXH_PROCESS8_64
#else
#undef XXH_PROCESS1_64
#undef XXH_PROCESS4_64
#undef XXH_PROCESS8_64
#endif

XXH_FORCE_INLINE XXH_PUREF xxh_u64 XXH64_endian_align(const xxh_u8 *input,
                                                      size_t len, xxh_u64 seed,
                                                      XXH_alignment align) {
  xxh_u64 h64;
  if (input == NULL)
    XXH_ASSERT(len == 0);

  if (len >= 32) {
    const xxh_u8 *const bEnd = input + len;
    const xxh_u8 *const limit = bEnd - 31;
    xxh_u64 v1 = seed + XXH_PRIME64_1 + XXH_PRIME64_2;
    xxh_u64 v2 = seed + XXH_PRIME64_2;
    xxh_u64 v3 = seed + 0;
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

XXH_PUBLIC_API XXH64_hash_t XXH64(XXH_NOESCAPE const void *input, size_t len,
                                  XXH64_hash_t seed) {
#if !defined(XXH_NO_STREAM) && XXH_SIZE_OPT >= 2

  XXH64_state_t state;
  XXH64_reset(&state, seed);
  XXH64_update(&state, (const xxh_u8 *)input, len);
  return XXH64_digest(&state);
#else
  if (XXH_FORCE_ALIGN_CHECK) {
    if ((((size_t)input) & 7) == 0) {
      return XXH64_endian_align((const xxh_u8 *)input, len, seed, XXH_aligned);
    }
  }

  return XXH64_endian_align((const xxh_u8 *)input, len, seed, XXH_unaligned);

#endif
}

#endif

#endif

#if defined(__cplusplus)
}
#endif
