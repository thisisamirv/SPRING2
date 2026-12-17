/* Feature-test macros must precede system headers in this combined unit. */
#ifdef __APPLE__
#undef _ANSI_SOURCE
#undef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
/* Begin common_defs.h */
/*
 * common_defs.h
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef COMMON_DEFS_H
#define COMMON_DEFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef _MSC_VER
#include <intrin.h>
#include <stdlib.h>

#pragma warning(disable : 4146)

#pragma warning(disable : 4018)
#pragma warning(disable : 4244)
#pragma warning(disable : 4267)
#pragma warning(disable : 4310)

#pragma warning(disable : 4100)
#pragma warning(disable : 4127)
#pragma warning(disable : 4189)
#pragma warning(disable : 4232)
#pragma warning(disable : 4245)
#pragma warning(disable : 4295)
#endif
#include <string.h>

#undef ARCH_X86_64
#undef ARCH_X86_32
#undef ARCH_ARM64
#undef ARCH_ARM32
#ifdef _MSC_VER

#if defined(_M_X64) && !defined(_M_ARM64EC)
#define ARCH_X86_64
#elif defined(_M_IX86)
#define ARCH_X86_32
#elif defined(_M_ARM64)
#define ARCH_ARM64
#elif defined(_M_ARM)
#define ARCH_ARM32
#endif
#else
#if defined(__x86_64__)
#define ARCH_X86_64
#elif defined(__i386__)
#define ARCH_X86_32
#elif defined(__aarch64__)
#define ARCH_ARM64
#elif defined(__arm__)
#define ARCH_ARM32
#endif
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

#ifdef _MSC_VER
#ifdef _WIN64
typedef long long ssize_t;
#else
typedef long ssize_t;
#endif
#endif

typedef size_t machine_word_t;

#define WORDBYTES ((int)sizeof(machine_word_t))

#define WORDBITS (8 * WORDBYTES)

#if defined(__GNUC__) && !defined(__clang__) && !defined(__INTEL_COMPILER)
#define GCC_PREREQ(major, minor)                                               \
  (__GNUC__ > (major) || (__GNUC__ == (major) && __GNUC_MINOR__ >= (minor)))
#if !GCC_PREREQ(4, 9)
#error "gcc versions older than 4.9 are no longer supported"
#endif
#else
#define GCC_PREREQ(major, minor) 0
#endif
#ifdef __clang__
#ifdef __apple_build_version__
#define CLANG_PREREQ(major, minor, apple_version)                              \
  (__apple_build_version__ >= (apple_version))
#else
#define CLANG_PREREQ(major, minor, apple_version)                              \
  (__clang_major__ > (major) ||                                                \
   (__clang_major__ == (major) && __clang_minor__ >= (minor)))
#endif
#if !CLANG_PREREQ(3, 9, 8000000)
#error "clang versions older than 3.9 are no longer supported"
#endif
#else
#define CLANG_PREREQ(major, minor, apple_version) 0
#endif
#ifdef _MSC_VER
#define MSVC_PREREQ(version) (_MSC_VER >= (version))
#if !MSVC_PREREQ(1900)
#error "MSVC versions older than Visual Studio 2015 are no longer supported"
#endif
#else
#define MSVC_PREREQ(version) 0
#endif

#ifndef __has_attribute
#define __has_attribute(attribute) 0
#endif

#ifndef __has_builtin
#define __has_builtin(builtin) 0
#endif

#ifdef _MSC_VER
#define inline __inline
#endif

#if defined(__GNUC__) || __has_attribute(always_inline)
#define forceinline inline __attribute__((always_inline, unused))
#elif defined(_MSC_VER)
#define forceinline __forceinline
#else
#define forceinline inline
#endif

#if defined(__GNUC__) || __has_attribute(unused)
#define MAYBE_UNUSED __attribute__((unused))
#else
#define MAYBE_UNUSED
#endif

#if defined(__GNUC__) || __has_attribute(noreturn)
#define NORETURN __attribute__((noreturn))
#else
#define NORETURN
#endif

#if !defined(__STDC_VERSION__) || (__STDC_VERSION__ < 201112L)
#if defined(__GNUC__) || defined(__clang__)
#define restrict __restrict__
#else
#define restrict
#endif
#endif

#if defined(__GNUC__) || __has_builtin(__builtin_expect)
#define likely(expr) __builtin_expect(!!(expr), 1)
#else
#define likely(expr) (expr)
#endif

#if defined(__GNUC__) || __has_builtin(__builtin_expect)
#define unlikely(expr) __builtin_expect(!!(expr), 0)
#else
#define unlikely(expr) (expr)
#endif

#undef prefetchr
#if defined(__GNUC__) || __has_builtin(__builtin_prefetch)
#define prefetchr(addr) __builtin_prefetch((addr), 0)
#elif defined(_MSC_VER)
#if defined(ARCH_X86_32) || defined(ARCH_X86_64)
#define prefetchr(addr) _mm_prefetch((addr), _MM_HINT_T0)
#elif defined(ARCH_ARM64)
#define prefetchr(addr) __prefetch2((addr), 0x00)
#elif defined(ARCH_ARM32)
#define prefetchr(addr) __prefetch(addr)
#endif
#endif
#ifndef prefetchr
#define prefetchr(addr)
#endif

#undef prefetchw
#if defined(__GNUC__) || __has_builtin(__builtin_prefetch)
#define prefetchw(addr) __builtin_prefetch((addr), 1)
#elif defined(_MSC_VER)
#if defined(ARCH_X86_32) || defined(ARCH_X86_64)
#define prefetchw(addr) _m_prefetchw(addr)
#elif defined(ARCH_ARM64)
#define prefetchw(addr) __prefetch2((addr), 0x10)
#elif defined(ARCH_ARM32)
#define prefetchw(addr) __prefetchw(addr)
#endif
#endif
#ifndef prefetchw
#define prefetchw(addr)
#endif

#undef _aligned_attribute
#if defined(__GNUC__) || __has_attribute(aligned)
#define _aligned_attribute(n) __attribute__((aligned(n)))
#elif defined(_MSC_VER)
#define _aligned_attribute(n) __declspec(align(n))
#endif

#if defined(__GNUC__) || __has_attribute(target)
#define _target_attribute(attrs) __attribute__((target(attrs)))
#else
#define _target_attribute(attrs)
#endif

#define ARRAY_LEN(A) (sizeof(A) / sizeof((A)[0]))
#define MIN(a, b) ((a) <= (b) ? (a) : (b))
#define MAX(a, b) ((a) >= (b) ? (a) : (b))
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define STATIC_ASSERT(expr) ((void)sizeof(char[1 - (2 * !(expr))]))
#define ALIGN(n, a) (((n) + (a) - 1) & ~((a) - 1))
#define ROUND_UP(n, d) ((d) * DIV_ROUND_UP((n), (d)))

#if defined(__BYTE_ORDER__)
#define CPU_IS_LITTLE_ENDIAN() (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#elif defined(_MSC_VER)
#define CPU_IS_LITTLE_ENDIAN() true
#else
static forceinline bool CPU_IS_LITTLE_ENDIAN(void) {
  union {
    u32 w;
    u8 b;
  } u;

  u.w = 1;
  return u.b;
}
#endif

static forceinline u16 bswap16(u16 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_bswap16)
  return __builtin_bswap16(v);
#elif defined(_MSC_VER)
  return _byteswap_ushort(v);
#else
  return (v << 8) | (v >> 8);
#endif
}

static forceinline u32 bswap32(u32 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_bswap32)
  return __builtin_bswap32(v);
#elif defined(_MSC_VER)
  return _byteswap_ulong(v);
#else
  return ((v & 0x000000FF) << 24) | ((v & 0x0000FF00) << 8) |
         ((v & 0x00FF0000) >> 8) | ((v & 0xFF000000) >> 24);
#endif
}

static forceinline u64 bswap64(u64 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_bswap64)
  return __builtin_bswap64(v);
#elif defined(_MSC_VER)
  return _byteswap_uint64(v);
#else
  return ((v & 0x00000000000000FF) << 56) | ((v & 0x000000000000FF00) << 40) |
         ((v & 0x0000000000FF0000) << 24) | ((v & 0x00000000FF000000) << 8) |
         ((v & 0x000000FF00000000) >> 8) | ((v & 0x0000FF0000000000) >> 24) |
         ((v & 0x00FF000000000000) >> 40) | ((v & 0xFF00000000000000) >> 56);
#endif
}

#define le16_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? (v) : bswap16(v))
#define le32_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? (v) : bswap32(v))
#define le64_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? (v) : bswap64(v))
#define be16_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? bswap16(v) : (v))
#define be32_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? bswap32(v) : (v))
#define be64_bswap(v) (CPU_IS_LITTLE_ENDIAN() ? bswap64(v) : (v))

#if (defined(__GNUC__) || defined(__clang__)) &&                               \
    (defined(ARCH_X86_64) || defined(ARCH_X86_32) ||                           \
     defined(__ARM_FEATURE_UNALIGNED) || defined(__powerpc64__) ||             \
     defined(__powerpc__) || defined(__POWERPC__) || defined(__wasm__))
#define UNALIGNED_ACCESS_IS_FAST 1
#elif defined(_MSC_VER)
#define UNALIGNED_ACCESS_IS_FAST 1
#else
#define UNALIGNED_ACCESS_IS_FAST 0
#endif

#define MEMCOPY memcpy

#define DEFINE_UNALIGNED_TYPE(type)                                            \
  static forceinline type load_##type##_unaligned(const void *p) {             \
    type v;                                                                    \
                                                                               \
    MEMCOPY(&v, p, sizeof(v));                                                 \
    return v;                                                                  \
  }                                                                            \
                                                                               \
  static forceinline void store_##type##_unaligned(type v, void *p) {          \
    MEMCOPY(p, &v, sizeof(v));                                                 \
  }

DEFINE_UNALIGNED_TYPE(u16)
DEFINE_UNALIGNED_TYPE(u32)
DEFINE_UNALIGNED_TYPE(u64)
DEFINE_UNALIGNED_TYPE(machine_word_t)

#undef MEMCOPY

#define load_word_unaligned load_machine_word_t_unaligned
#define store_word_unaligned store_machine_word_t_unaligned

static forceinline u16 get_unaligned_le16(const u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST)
    return le16_bswap(load_u16_unaligned(p));
  else
    return ((u16)p[1] << 8) | p[0];
}

static forceinline u16 get_unaligned_be16(const u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST)
    return be16_bswap(load_u16_unaligned(p));
  else
    return ((u16)p[0] << 8) | p[1];
}

static forceinline u32 get_unaligned_le32(const u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST)
    return le32_bswap(load_u32_unaligned(p));
  else
    return ((u32)p[3] << 24) | ((u32)p[2] << 16) | ((u32)p[1] << 8) | p[0];
}

static forceinline u32 get_unaligned_be32(const u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST)
    return be32_bswap(load_u32_unaligned(p));
  else
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static forceinline u64 get_unaligned_le64(const u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST)
    return le64_bswap(load_u64_unaligned(p));
  else
    return ((u64)p[7] << 56) | ((u64)p[6] << 48) | ((u64)p[5] << 40) |
           ((u64)p[4] << 32) | ((u64)p[3] << 24) | ((u64)p[2] << 16) |
           ((u64)p[1] << 8) | p[0];
}

static forceinline machine_word_t get_unaligned_leword(const u8 *p) {
  STATIC_ASSERT(WORDBITS == 32 || WORDBITS == 64);
  if (WORDBITS == 32)
    return get_unaligned_le32(p);
  else
    return get_unaligned_le64(p);
}

static forceinline void put_unaligned_le16(u16 v, u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST) {
    store_u16_unaligned(le16_bswap(v), p);
  } else {
    p[0] = (u8)(v >> 0);
    p[1] = (u8)(v >> 8);
  }
}

static forceinline void put_unaligned_be16(u16 v, u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST) {
    store_u16_unaligned(be16_bswap(v), p);
  } else {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)(v >> 0);
  }
}

static forceinline void put_unaligned_le32(u32 v, u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST) {
    store_u32_unaligned(le32_bswap(v), p);
  } else {
    p[0] = (u8)(v >> 0);
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
  }
}

static forceinline void put_unaligned_be32(u32 v, u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST) {
    store_u32_unaligned(be32_bswap(v), p);
  } else {
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)(v >> 0);
  }
}

static forceinline void put_unaligned_le64(u64 v, u8 *p) {
  if (UNALIGNED_ACCESS_IS_FAST) {
    store_u64_unaligned(le64_bswap(v), p);
  } else {
    p[0] = (u8)(v >> 0);
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
    p[4] = (u8)(v >> 32);
    p[5] = (u8)(v >> 40);
    p[6] = (u8)(v >> 48);
    p[7] = (u8)(v >> 56);
  }
}

static forceinline void put_unaligned_leword(machine_word_t v, u8 *p) {
  STATIC_ASSERT(WORDBITS == 32 || WORDBITS == 64);
  if (WORDBITS == 32)
    put_unaligned_le32(v, p);
  else
    put_unaligned_le64(v, p);
}

static forceinline unsigned bsr32(u32 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_clz)
  return 31 - __builtin_clz(v);
#elif defined(_MSC_VER)
  unsigned long i;

  _BitScanReverse(&i, v);
  return i;
#else
  unsigned i = 0;

  while ((v >>= 1) != 0)
    i++;
  return i;
#endif
}

static forceinline unsigned bsr64(u64 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_clzll)
  return 63 - __builtin_clzll(v);
#elif defined(_MSC_VER) && defined(_WIN64)
  unsigned long i;

  _BitScanReverse64(&i, v);
  return i;
#else
  unsigned i = 0;

  while ((v >>= 1) != 0)
    i++;
  return i;
#endif
}

static forceinline unsigned bsrw(machine_word_t v) {
  STATIC_ASSERT(WORDBITS == 32 || WORDBITS == 64);
  if (WORDBITS == 32)
    return bsr32(v);
  else
    return bsr64(v);
}

static forceinline unsigned bsf32(u32 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_ctz)
  return __builtin_ctz(v);
#elif defined(_MSC_VER)
  unsigned long i;

  _BitScanForward(&i, v);
  return i;
#else
  unsigned i = 0;

  for (; (v & 1) == 0; v >>= 1)
    i++;
  return i;
#endif
}

static forceinline unsigned bsf64(u64 v) {
#if defined(__GNUC__) || __has_builtin(__builtin_ctzll)
  return __builtin_ctzll(v);
#elif defined(_MSC_VER) && defined(_WIN64)
  unsigned long i;

  _BitScanForward64(&i, v);
  return i;
#else
  unsigned i = 0;

  for (; (v & 1) == 0; v >>= 1)
    i++;
  return i;
#endif
}

static forceinline unsigned bsfw(machine_word_t v) {
  STATIC_ASSERT(WORDBITS == 32 || WORDBITS == 64);
  if (WORDBITS == 32)
    return bsf32(v);
  else
    return bsf64(v);
}

#undef rbit32
#if (defined(__GNUC__) || defined(__clang__)) && defined(ARCH_ARM32) &&        \
    (__ARM_ARCH >= 7 || (__ARM_ARCH == 6 && defined(__ARM_ARCH_6T2__)))
static forceinline u32 rbit32(u32 v) {
  __asm__("rbit %0, %1" : "=r"(v) : "r"(v));
  return v;
}
#define rbit32 rbit32
#elif (defined(__GNUC__) || defined(__clang__)) && defined(ARCH_ARM64)
static forceinline u32 rbit32(u32 v) {
  __asm__("rbit %w0, %w1" : "=r"(v) : "r"(v));
  return v;
}
#define rbit32 rbit32
#endif

#endif

/* End common_defs.h */

/* Begin lib_common.h */

#ifndef LIB_LIB_COMMON_H
#define LIB_LIB_COMMON_H

#ifdef LIBDEFLATE_H

#error "lib_common.h must always be included before libdeflate.h"
#endif

#if defined(LIBDEFLATE_DLL) && (defined(_WIN32) || defined(__CYGWIN__))
#define LIBDEFLATE_EXPORT_SYM __declspec(dllexport)
#elif defined(__GNUC__)
#define LIBDEFLATE_EXPORT_SYM __attribute__((visibility("default")))
#else
#define LIBDEFLATE_EXPORT_SYM
#endif

#if defined(__GNUC__) && defined(__i386__)
#define LIBDEFLATE_ALIGN_STACK __attribute__((force_align_arg_pointer))
#else
#define LIBDEFLATE_ALIGN_STACK
#endif

#define LIBDEFLATEAPI LIBDEFLATE_EXPORT_SYM LIBDEFLATE_ALIGN_STACK

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef u8 libdeflate_byte_t;

void *libdeflate_aligned_malloc(size_t alignment, size_t size);
void libdeflate_aligned_free(void *ptr);

#ifdef __clang_analyzer__
#define LIBDEFLATE_ENABLE_ASSERTIONS
#endif

#ifdef LIBDEFLATE_ENABLE_ASSERTIONS
NORETURN void libdeflate_assertion_failed(const char *expr, const char *file,
                                          int line);
#define ASSERT(expr)                                                           \
  {                                                                            \
    if (unlikely(!(expr)))                                                     \
      libdeflate_assertion_failed(#expr, __FILE__, __LINE__);                  \
  }
#else
#define ASSERT(expr) (void)(expr)
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#endif

/* End lib_common.h */

/* Begin crc32_multipliers.h */


#ifndef LIB_CRC32_MULTIPLIERS_H
#define LIB_CRC32_MULTIPLIERS_H

#define CRC32_X159_MODG 0xae689191
#define CRC32_X95_MODG 0xccaa009e

#define CRC32_X287_MODG 0xf1da05aa
#define CRC32_X223_MODG 0x81256527

#define CRC32_X415_MODG 0x3db1ecdc
#define CRC32_X351_MODG 0xaf449247

#define CRC32_X543_MODG 0x8f352d95
#define CRC32_X479_MODG 0x1d9513d7

#define CRC32_X671_MODG 0x1c279815
#define CRC32_X607_MODG 0xae0b5394

#define CRC32_X799_MODG 0xdf068dc2
#define CRC32_X735_MODG 0x57c54819

#define CRC32_X927_MODG 0x31f8303f
#define CRC32_X863_MODG 0x0cbec0ed

#define CRC32_X1055_MODG 0x33fff533
#define CRC32_X991_MODG 0x910eeec1

#define CRC32_X1183_MODG 0x26b70c3d
#define CRC32_X1119_MODG 0x3f41287a

#define CRC32_X1311_MODG 0xe3543be0
#define CRC32_X1247_MODG 0x9026d5b1

#define CRC32_X1439_MODG 0x5a1bb05d
#define CRC32_X1375_MODG 0xd1df2327

#define CRC32_X1567_MODG 0x596c8d81
#define CRC32_X1503_MODG 0xf5e48c85

#define CRC32_X1695_MODG 0x682bdd4f
#define CRC32_X1631_MODG 0x3c656ced

#define CRC32_X1823_MODG 0x4a28bd43
#define CRC32_X1759_MODG 0xfe807bbd

#define CRC32_X1951_MODG 0x0077f00d
#define CRC32_X1887_MODG 0x1f0c2cdd

#define CRC32_X2079_MODG 0xce3371cb
#define CRC32_X2015_MODG 0xe95c1271

#define CRC32_X2207_MODG 0xa749e894
#define CRC32_X2143_MODG 0xb918a347

#define CRC32_X2335_MODG 0x2c538639
#define CRC32_X2271_MODG 0x71d54a59

#define CRC32_X2463_MODG 0x32b0733c
#define CRC32_X2399_MODG 0xff6f2fc2

#define CRC32_X2591_MODG 0x0e9bd5cc
#define CRC32_X2527_MODG 0xcec97417

#define CRC32_X2719_MODG 0x76278617
#define CRC32_X2655_MODG 0x1c63267b

#define CRC32_X2847_MODG 0xc51b93e3
#define CRC32_X2783_MODG 0xf183c71b

#define CRC32_X2975_MODG 0x7eaed122
#define CRC32_X2911_MODG 0x9b9bdbd0

#define CRC32_X3103_MODG 0x2ce423f1
#define CRC32_X3039_MODG 0xd31343ea

#define CRC32_X3231_MODG 0x8b8d8645
#define CRC32_X3167_MODG 0x4470ac44

#define CRC32_X3359_MODG 0x4b700aa8
#define CRC32_X3295_MODG 0xeea395c4

#define CRC32_X3487_MODG 0xeff5e99d
#define CRC32_X3423_MODG 0xf9d9c7ee

#define CRC32_X3615_MODG 0xad0d2bb2
#define CRC32_X3551_MODG 0xcd669a40

#define CRC32_X3743_MODG 0x9fb66bd3
#define CRC32_X3679_MODG 0x6d40f445

#define CRC32_X3871_MODG 0xc2dcc467
#define CRC32_X3807_MODG 0x9ee62949

#define CRC32_X3999_MODG 0x398e2ff2
#define CRC32_X3935_MODG 0x145575d5

#define CRC32_X4127_MODG 0x1072db28
#define CRC32_X4063_MODG 0x0c30f51d

#define CRC32_BARRETT_CONSTANT_1 0xb4e5b025f7011641ULL

#define CRC32_BARRETT_CONSTANT_2 0x00000001db710641ULL

#define CRC32_NUM_CHUNKS 4
#define CRC32_MIN_VARIABLE_CHUNK_LEN 128UL
#define CRC32_MAX_VARIABLE_CHUNK_LEN 16384UL

#include "libdeflate_crc_multipliers.inc"

#define CRC32_FIXED_CHUNK_LEN 32768UL
#define CRC32_FIXED_CHUNK_MULT_1 0x29c2448b
#define CRC32_FIXED_CHUNK_MULT_2 0x4b912f53
#define CRC32_FIXED_CHUNK_MULT_3 0x454c93be

#endif

/* End crc32_multipliers.h */

/* Begin cpu_features_arm.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * arm/cpu_features.c - feature detection for ARM CPUs
 *
 * Copyright 2018 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */


#if defined(__arm__) || defined(__aarch64__)

/* Begin cpu_features_arm.h */
/*
 * arm/cpu_features.h - feature detection for ARM CPUs
 *
 * Copyright 2018 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_ARM_CPU_FEATURES_H
#define LIB_ARM_CPU_FEATURES_H

#if defined(__arm__) || defined(__aarch64__)

#define ARM_CPU_FEATURE_NEON (1 << 0)
#define ARM_CPU_FEATURE_PMULL (1 << 1)

#define ARM_CPU_FEATURE_PREFER_PMULL (1 << 2)
#define ARM_CPU_FEATURE_CRC32 (1 << 3)
#define ARM_CPU_FEATURE_SHA3 (1 << 4)
#define ARM_CPU_FEATURE_DOTPROD (1 << 5)

#if (defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER)) &&          \
    (defined(__linux__) || (defined(__APPLE__) && defined(ARCH_ARM64)) ||      \
     (defined(_WIN32) && defined(ARCH_ARM64)))

#define ARM_CPU_FEATURES_KNOWN (1U << 31)
extern volatile u32 libdeflate_arm_cpu_features;

void libdeflate_init_arm_cpu_features(void);

static inline u32 get_arm_cpu_features(void) {
  if (libdeflate_arm_cpu_features == 0)
    libdeflate_init_arm_cpu_features();
  return libdeflate_arm_cpu_features;
}
#else
static inline u32 get_arm_cpu_features(void) { return 0; }
#endif

#if defined(__ARM_NEON) || (defined(_MSC_VER) && defined(ARCH_ARM64))
#define HAVE_NEON(features) 1
#define HAVE_NEON_NATIVE 1
#else
#define HAVE_NEON(features) ((features) & ARM_CPU_FEATURE_NEON)
#define HAVE_NEON_NATIVE 0
#endif

#if (defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER)) &&          \
    (HAVE_NEON_NATIVE || (GCC_PREREQ(6, 1) && defined(__ARM_FP)))
#define HAVE_NEON_INTRIN 1
#include <arm_neon.h>
#else
#define HAVE_NEON_INTRIN 0
#endif

#ifdef __ARM_FEATURE_CRYPTO
#define HAVE_PMULL(features) 1
#else
#define HAVE_PMULL(features) ((features) & ARM_CPU_FEATURE_PMULL)
#endif
#if defined(ARCH_ARM64) && HAVE_NEON_INTRIN &&                                 \
    (GCC_PREREQ(7, 1) || defined(__clang__) || defined(_MSC_VER)) &&           \
    CPU_IS_LITTLE_ENDIAN()
#define HAVE_PMULL_INTRIN 1

#ifdef _MSC_VER
#define compat_vmull_p64(a, b) vmull_p64(vcreate_p64(a), vcreate_p64(b))
#else
#define compat_vmull_p64(a, b) vmull_p64((a), (b))
#endif
#else
#define HAVE_PMULL_INTRIN 0
#endif

#ifdef __ARM_FEATURE_CRC32
#define HAVE_CRC32(features) 1
#else
#define HAVE_CRC32(features) ((features) & ARM_CPU_FEATURE_CRC32)
#endif
#if defined(ARCH_ARM64) &&                                                     \
    (defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER))
#define HAVE_CRC32_INTRIN 1
#if defined(__GNUC__) || defined(__clang__)
#include <arm_acle.h>
#endif

#if defined(__clang__) && !CLANG_PREREQ(16, 0, 16000000) &&                    \
    !defined(__ARM_FEATURE_CRC32)
#undef __crc32b
#define __crc32b(a, b)                                                         \
  ({                                                                           \
    uint32_t res;                                                              \
    __asm__("crc32b %w0, %w1, %w2" : "=r"(res) : "r"(a), "r"(b));              \
    res;                                                                       \
  })
#undef __crc32h
#define __crc32h(a, b)                                                         \
  ({                                                                           \
    uint32_t res;                                                              \
    __asm__("crc32h %w0, %w1, %w2" : "=r"(res) : "r"(a), "r"(b));              \
    res;                                                                       \
  })
#undef __crc32w
#define __crc32w(a, b)                                                         \
  ({                                                                           \
    uint32_t res;                                                              \
    __asm__("crc32w %w0, %w1, %w2" : "=r"(res) : "r"(a), "r"(b));              \
    res;                                                                       \
  })
#undef __crc32d
#define __crc32d(a, b)                                                         \
  ({                                                                           \
    uint32_t res;                                                              \
    __asm__("crc32x %w0, %w1, %2" : "=r"(res) : "r"(a), "r"(b));               \
    res;                                                                       \
  })
#pragma clang diagnostic ignored "-Wgnu-statement-expression"
#endif
#else
#define HAVE_CRC32_INTRIN 0
#endif

#ifdef __ARM_FEATURE_SHA3
#define HAVE_SHA3(features) 1
#else
#define HAVE_SHA3(features) ((features) & ARM_CPU_FEATURE_SHA3)
#endif
#if defined(ARCH_ARM64) && HAVE_NEON_INTRIN &&                                 \
    (GCC_PREREQ(9, 1) || CLANG_PREREQ(7, 0, 10010463))
#define HAVE_SHA3_INTRIN 1

#if defined(__clang__) && !CLANG_PREREQ(16, 0, 16000000) &&                    \
    !defined(__ARM_FEATURE_SHA3)
#undef veor3q_u8
#define veor3q_u8(a, b, c)                                                     \
  ({                                                                           \
    uint8x16_t res;                                                            \
    __asm__("eor3 %0.16b, %1.16b, %2.16b, %3.16b"                              \
            : "=w"(res)                                                        \
            : "w"(a), "w"(b), "w"(c));                                         \
    res;                                                                       \
  })
#pragma clang diagnostic ignored "-Wgnu-statement-expression"
#endif
#else
#define HAVE_SHA3_INTRIN 0
#endif

#ifdef __ARM_FEATURE_DOTPROD
#define HAVE_DOTPROD(features) 1
#else
#define HAVE_DOTPROD(features) ((features) & ARM_CPU_FEATURE_DOTPROD)
#endif
#if defined(ARCH_ARM64) && HAVE_NEON_INTRIN &&                                 \
    (GCC_PREREQ(8, 1) || CLANG_PREREQ(7, 0, 10010000) || defined(_MSC_VER))
#define HAVE_DOTPROD_INTRIN 1

#if defined(__clang__) && !CLANG_PREREQ(16, 0, 16000000) &&                    \
    !defined(__ARM_FEATURE_DOTPROD)
#undef vdotq_u32
#define vdotq_u32(a, b, c)                                                     \
  ({                                                                           \
    uint32x4_t res = (a);                                                      \
    __asm__("udot %0.4s, %1.16b, %2.16b" : "+w"(res) : "w"(b), "w"(c));        \
    res;                                                                       \
  })
#pragma clang diagnostic ignored "-Wgnu-statement-expression"
#endif
#else
#define HAVE_DOTPROD_INTRIN 0
#endif

#endif

#endif

/* End cpu_features_arm.h */

#ifdef ARM_CPU_FEATURES_KNOWN

#ifdef __linux__

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define AT_HWCAP 16
#define AT_HWCAP2 26

static void scan_auxv(unsigned long *hwcap, unsigned long *hwcap2) {
  int fd;
  unsigned long auxbuf[32];
  int filled = 0;
  int i;

  fd = open("/proc/self/auxv", O_RDONLY);
  if (fd < 0)
    return;

  for (;;) {
    do {
      int ret = read(fd, &((char *)auxbuf)[filled], sizeof(auxbuf) - filled);
      if (ret <= 0) {
        if (ret < 0 && errno == EINTR)
          continue;
        goto out;
      }
      filled += ret;
    } while (filled < 2 * sizeof(long));

    i = 0;
    do {
      unsigned long type = auxbuf[i];
      unsigned long value = auxbuf[i + 1];

      if (type == AT_HWCAP)
        *hwcap = value;
      else if (type == AT_HWCAP2)
        *hwcap2 = value;
      i += 2;
      filled -= 2 * sizeof(long);
    } while (filled >= 2 * sizeof(long));

    memmove(auxbuf, &auxbuf[i], filled);
  }
out:
  close(fd);
}

static u32 query_arm_cpu_features(void) {
  u32 features = 0;
  unsigned long hwcap = 0;
  unsigned long hwcap2 = 0;

  scan_auxv(&hwcap, &hwcap2);

#ifdef ARCH_ARM32
  STATIC_ASSERT(sizeof(long) == 4);
  if (hwcap & (1 << 12))
    features |= ARM_CPU_FEATURE_NEON;
#else
  STATIC_ASSERT(sizeof(long) == 8);
  if (hwcap & (1 << 1))
    features |= ARM_CPU_FEATURE_NEON;
  if (hwcap & (1 << 4))
    features |= ARM_CPU_FEATURE_PMULL;
  if (hwcap & (1 << 7))
    features |= ARM_CPU_FEATURE_CRC32;
  if (hwcap & (1 << 17))
    features |= ARM_CPU_FEATURE_SHA3;
  if (hwcap & (1 << 20))
    features |= ARM_CPU_FEATURE_DOTPROD;
#endif
  return features;
}

#elif defined(__APPLE__)

#include <TargetConditionals.h>
#include <sys/sysctl.h>
#include <sys/types.h>

static const struct {
  const char *name;
  u32 feature;
} feature_sysctls[] = {
    {"hw.optional.neon", ARM_CPU_FEATURE_NEON},
    {"hw.optional.AdvSIMD", ARM_CPU_FEATURE_NEON},
    {"hw.optional.arm.FEAT_PMULL", ARM_CPU_FEATURE_PMULL},
    {"hw.optional.armv8_crc32", ARM_CPU_FEATURE_CRC32},
    {"hw.optional.armv8_2_sha3", ARM_CPU_FEATURE_SHA3},
    {"hw.optional.arm.FEAT_SHA3", ARM_CPU_FEATURE_SHA3},
    {"hw.optional.arm.FEAT_DotProd", ARM_CPU_FEATURE_DOTPROD},
};

static u32 query_arm_cpu_features(void) {
  u32 features = 0;
  size_t i;

  for (i = 0; i < ARRAY_LEN(feature_sysctls); i++) {
    const char *name = feature_sysctls[i].name;
    u32 val = 0;
    size_t valsize = sizeof(val);

    if (sysctlbyname(name, &val, &valsize, NULL, 0) == 0 &&
        valsize == sizeof(val) && val == 1)
      features |= feature_sysctls[i].feature;
  }
  return features;
}
#elif defined(_WIN32)

#include <windows.h>

#ifndef PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE
#define PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE 43
#endif

static u32 query_arm_cpu_features(void) {
  u32 features = ARM_CPU_FEATURE_NEON;

  if (IsProcessorFeaturePresent(PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_PMULL;
  if (IsProcessorFeaturePresent(PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_CRC32;
  if (IsProcessorFeaturePresent(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_DOTPROD;

  return features;
}
#else
#error "unhandled case"
#endif

volatile u32 libdeflate_arm_cpu_features = 0;

void libdeflate_init_arm_cpu_features(void) {
  u32 features = query_arm_cpu_features();

#if defined(__APPLE__) && TARGET_OS_OSX
  features |= ARM_CPU_FEATURE_PREFER_PMULL;
#endif

  libdeflate_arm_cpu_features = features | ARM_CPU_FEATURES_KNOWN;
}

#endif
#endif

typedef int libdeflate_arm_cpu_features_dummy;

/* End cpu_features_arm.c */

/* Begin cpu_features_x86.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * x86/cpu_features.c - feature detection for x86 CPUs
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

/* Begin cpu_features_x86.h */
/*
 * x86/cpu_features.h - feature detection for x86 CPUs
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_X86_CPU_FEATURES_H
#define LIB_X86_CPU_FEATURES_H

#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#define X86_CPU_FEATURE_SSE2 (1U << 0U)
#define X86_CPU_FEATURE_PCLMULQDQ (1U << 1U)
#define X86_CPU_FEATURE_AVX (1U << 2U)
#define X86_CPU_FEATURE_AVX2 (1U << 3U)
#define X86_CPU_FEATURE_BMI2 (1U << 4U)

#define X86_CPU_FEATURE_ZMM (1U << 5U)
#define X86_CPU_FEATURE_AVX512BW (1U << 6U)
#define X86_CPU_FEATURE_AVX512VL (1U << 7U)
#define X86_CPU_FEATURE_VPCLMULQDQ (1U << 8U)
#define X86_CPU_FEATURE_AVX512VNNI (1U << 9U)
#define X86_CPU_FEATURE_AVXVNNI (1U << 10U)

#if defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER)

#define X86_CPU_FEATURES_KNOWN (1U << 31U)
u32 libdeflate_get_x86_cpu_features(void);
void libdeflate_init_x86_cpu_features(void);

static inline u32 get_x86_cpu_features(void) {
  return libdeflate_get_x86_cpu_features();
}

#include <immintrin.h>
// Clang's <immintrin.h> already pulls AVX/AVX2/AVX-512/AES. Do not include
// leaf headers like <avx2intrin.h> directly — they #error under modern Clang.
#else
static inline u32 get_x86_cpu_features(void) { return 0; }
#endif

#if defined(__SSE2__) ||                                                       \
    (defined(_MSC_VER) &&                                                      \
     (defined(ARCH_X86_64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
#define HAVE_SSE2(features) 1
#define HAVE_SSE2_NATIVE 1
#else
#define HAVE_SSE2(features) ((features) & X86_CPU_FEATURE_SSE2)
#define HAVE_SSE2_NATIVE 0
#endif

#if (defined(__PCLMUL__) && defined(__SSE4_1__)) ||                            \
    (defined(_MSC_VER) && defined(__AVX2__))
#define HAVE_PCLMULQDQ(features) 1
#else
#define HAVE_PCLMULQDQ(features) ((features) & X86_CPU_FEATURE_PCLMULQDQ)
#endif

#ifdef __AVX__
#define HAVE_AVX(features) 1
#else
#define HAVE_AVX(features) ((features) & X86_CPU_FEATURE_AVX)
#endif

#ifdef __AVX2__
#define HAVE_AVX2(features) 1
#else
#define HAVE_AVX2(features) ((features) & X86_CPU_FEATURE_AVX2)
#endif

#if defined(__BMI2__) || (defined(_MSC_VER) && defined(__AVX2__))
#define HAVE_BMI2(features) 1
#define HAVE_BMI2_NATIVE 1
#else
#define HAVE_BMI2(features) ((features) & X86_CPU_FEATURE_BMI2)
#define HAVE_BMI2_NATIVE 0
#endif

#ifdef __AVX512BW__
#define HAVE_AVX512BW(features) 1
#else
#define HAVE_AVX512BW(features) ((features) & X86_CPU_FEATURE_AVX512BW)
#endif

#ifdef __AVX512VL__
#define HAVE_AVX512VL(features) 1
#else
#define HAVE_AVX512VL(features) ((features) & X86_CPU_FEATURE_AVX512VL)
#endif

#ifdef __VPCLMULQDQ__
#define HAVE_VPCLMULQDQ(features) 1
#else
#define HAVE_VPCLMULQDQ(features) ((features) & X86_CPU_FEATURE_VPCLMULQDQ)
#endif

#ifdef __AVX512VNNI__
#define HAVE_AVX512VNNI(features) 1
#else
#define HAVE_AVX512VNNI(features) ((features) & X86_CPU_FEATURE_AVX512VNNI)
#endif

#ifdef __AVXVNNI__
#define HAVE_AVXVNNI(features) 1
#else
#define HAVE_AVXVNNI(features) ((features) & X86_CPU_FEATURE_AVXVNNI)
#endif

#endif

#endif

/* End cpu_features_x86.h */

#ifdef X86_CPU_FEATURES_KNOWN

#include <stdbool.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#endif

struct cpuid_registers {
  u32 eax;
  u32 ebx;
  u32 ecx;
  u32 edx;
};

static inline void cpuid(u32 leaf, u32 subleaf, struct cpuid_registers *regs) {
#ifdef _MSC_VER
  int result[4];

  __cpuidex(result, (int)leaf, (int)subleaf);
  regs->eax = result[0];
  regs->ebx = result[1];
  regs->ecx = result[2];
  regs->edx = result[3];
#else
  __asm__ volatile("cpuid"
                   : "=a"(regs->eax), "=b"(regs->ebx), "=c"(regs->ecx),
                     "=d"(regs->edx)
                   : "a"(leaf), "c"(subleaf));
#endif
}

static inline u64 read_xcr(u32 index) {
#ifdef _MSC_VER
  return _xgetbv(index);
#else
  u32 edx;
  u32 eax;

  __asm__ volatile(".byte 0x0f, 0x01, 0xd0"
                   : "=d"(edx), "=a"(eax)
                   : "c"(index));

  return ((u64)edx << 32U) | eax;
#endif
}

static volatile u32 *x86_cpu_features_storage(void) {
  static volatile u32 features = 0;
  return &features;
}

u32 libdeflate_get_x86_cpu_features(void) {
  volatile u32 *features = x86_cpu_features_storage();
  if (*features == 0) {
    libdeflate_init_x86_cpu_features();
  }
  return *features;
}

static inline bool os_supports_avx512(u64 xcr0) {
#ifdef __APPLE__

  return false;
#else
  const u64 avx512_xcr0_mask = 0xe6U;
  return (xcr0 & avx512_xcr0_mask) == avx512_xcr0_mask;
#endif
}

struct cpu_signature {
  u32 family;
  u32 model;
};

static inline bool allow_512bit_vectors(const u32 manufacturer[3],
                                        struct cpu_signature signature) {
  enum {
    INTEL_MODEL_55H = 0x55,
    INTEL_MODEL_6AH = 0x6a,
    INTEL_MODEL_6CH = 0x6c,
    INTEL_MODEL_7EH = 0x7e,
    INTEL_MODEL_8CH = 0x8c,
    INTEL_MODEL_8DH = 0x8d,
  };
  if (memcmp(manufacturer, "GenuineIntel", 12) != 0) {
    return true;
  }
  if (signature.family != 6) {
    return true;
  }
  switch (signature.model) {
  case INTEL_MODEL_55H:
  case INTEL_MODEL_6AH:
  case INTEL_MODEL_6CH:
  case INTEL_MODEL_7EH:
  case INTEL_MODEL_8CH:
  case INTEL_MODEL_8DH:
    return false;
  default:
    return true;
  }
}

void libdeflate_init_x86_cpu_features(void) {
  u32 max_leaf = 0;
  u32 manufacturer[3];
  u32 family = 0;
  u32 model = 0;
  struct cpuid_registers regs = {0, 0, 0, 0};
  u64 xcr0 = 0;
  u32 features = 0;

  cpuid(0, 0, &regs);
  max_leaf = regs.eax;
  manufacturer[0] = regs.ebx;
  manufacturer[1] = regs.edx;
  manufacturer[2] = regs.ecx;
  if (max_leaf < 1) {
    goto out;
  }

  cpuid(1, 0, &regs);
  family = (regs.eax >> 8U) & 0xfU;
  model = (regs.eax >> 4U) & 0xfU;
  if (family == 6 || family == 0xf) {
    model += (regs.eax >> 12U) & (0xfU << 4U);
  }
  if (family == 0xf) {
    family += (regs.eax >> 20U) & 0xffU;
  }
  if (regs.edx & (1U << 26U)) {
    features |= X86_CPU_FEATURE_SSE2;
  }

  if ((regs.ecx & (1U << 1U)) && (regs.ecx & (1U << 19U))) {
    features |= X86_CPU_FEATURE_PCLMULQDQ;
  }
  if (regs.ecx & (1U << 27U)) {
    xcr0 = read_xcr(0);
  }
  if ((regs.ecx & (1U << 28U)) && ((xcr0 & 0x6U) == 0x6U)) {
    features |= X86_CPU_FEATURE_AVX;
  }

  if (max_leaf < 7) {
    goto out;
  }

  cpuid(7, 0, &regs);
  if (regs.ebx & (1U << 8U)) {
    features |= X86_CPU_FEATURE_BMI2;
  }
  if ((xcr0 & 0x6U) == 0x6U) {
    if (regs.ebx & (1U << 5U)) {
      features |= X86_CPU_FEATURE_AVX2;
    }
    if (regs.ecx & (1U << 10U)) {
      features |= X86_CPU_FEATURE_VPCLMULQDQ;
    }
  }
  if (os_supports_avx512(xcr0)) {
    if (allow_512bit_vectors(manufacturer, (struct cpu_signature){
                                               .family = family,
                                               .model = model,
                                           })) {
      features |= X86_CPU_FEATURE_ZMM;
    }
    if (regs.ebx & (1U << 30U)) {
      features |= X86_CPU_FEATURE_AVX512BW;
    }
    if (regs.ebx & (1U << 31U)) {
      features |= X86_CPU_FEATURE_AVX512VL;
    }
    if (regs.ecx & (1U << 11U)) {
      features |= X86_CPU_FEATURE_AVX512VNNI;
    }
  }

  cpuid(7, 1, &regs);
  if ((regs.eax & (1U << 4U)) && ((xcr0 & 0x6U) == 0x6U)) {
    features |= X86_CPU_FEATURE_AVXVNNI;
  }

out:
  *x86_cpu_features_storage() = features | X86_CPU_FEATURES_KNOWN;
}

#endif

/* End cpu_features_x86.c */

/* Begin utils.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * utils.c - utility functions for libdeflate
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#include <stdint.h>
#include <stdlib.h>

void *libdeflate_aligned_malloc(size_t alignment, size_t size) {
  void *ptr = malloc(sizeof(void *) + alignment - 1 + size);

  if (ptr) {
    void *orig_ptr = ptr;

    ptr = (u8 *)orig_ptr +
          (ALIGN((uintptr_t)orig_ptr + sizeof(void *), alignment) -
           (uintptr_t)orig_ptr);
    ((void **)ptr)[-1] = orig_ptr;
  }
  return ptr;
}

void libdeflate_aligned_free(void *ptr) { free(((void **)ptr)[-1]); }

#ifdef LIBDEFLATE_ENABLE_ASSERTIONS
#include <stdio.h>
NORETURN void libdeflate_assertion_failed(const char *expr, const char *file,
                                          int line) {
  fprintf(stderr, "Assertion failed: %s at %s:%d\n", expr, file, line);
  abort();
}
#endif

/* End utils.c */

/* Begin deflate_compress.c */
/*
 * deflate_compress.c - a compressor for DEFLATE
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */


/* Begin deflate_compress.h */
#ifndef LIB_DEFLATE_COMPRESS_H
#define LIB_DEFLATE_COMPRESS_H

#include "libdeflate.h"

struct libdeflate_compressor;

unsigned int libdeflate_get_compression_level(struct libdeflate_compressor *c);

size_t libdeflate_deflate_compress_bound(struct libdeflate_compressor *c,
                                         size_t in_nbytes);

#endif

/* End deflate_compress.h */


/* Begin deflate_constants.h */


#ifndef LIB_DEFLATE_CONSTANTS_H
#define LIB_DEFLATE_CONSTANTS_H

#define DEFLATE_BLOCKTYPE_UNCOMPRESSED 0
#define DEFLATE_BLOCKTYPE_STATIC_HUFFMAN 1
#define DEFLATE_BLOCKTYPE_DYNAMIC_HUFFMAN 2

#define DEFLATE_MIN_MATCH_LEN 3
#define DEFLATE_MAX_MATCH_LEN 258

#define DEFLATE_MAX_MATCH_OFFSET 32768

#define DEFLATE_WINDOW_ORDER 15

#define DEFLATE_NUM_PRECODE_SYMS 19
#define DEFLATE_NUM_LITLEN_SYMS 288
#define DEFLATE_NUM_OFFSET_SYMS 32

#define DEFLATE_MAX_NUM_SYMS 288

#define DEFLATE_NUM_LITERALS 256
#define DEFLATE_END_OF_BLOCK 256
#define DEFLATE_FIRST_LEN_SYM 257

#define DEFLATE_MAX_PRE_CODEWORD_LEN 7
#define DEFLATE_MAX_LITLEN_CODEWORD_LEN 15
#define DEFLATE_MAX_OFFSET_CODEWORD_LEN 15

#define DEFLATE_MAX_CODEWORD_LEN 15

#define DEFLATE_MAX_LENS_OVERRUN 137

#define DEFLATE_MAX_EXTRA_LENGTH_BITS 5
#define DEFLATE_MAX_EXTRA_OFFSET_BITS 13

#endif

/* End deflate_constants.h */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
  MIN_BLOCK_LENGTH = 5000,
  SOFT_MAX_BLOCK_LENGTH = 300000,
  SEQ_STORE_LENGTH = 50000,
  FAST_SOFT_MAX_BLOCK_LENGTH = 65535,
  FAST_SEQ_STORE_LENGTH = 8192,
  FIXED_LITLEN_8BIT_END = 144,
  FIXED_LITLEN_7BIT_END = 280,
  FIXED_LITLEN_CODE_COUNT = 288,
};

#define MAX_LITLEN_CODEWORD_LEN 14
#define MAX_OFFSET_CODEWORD_LEN DEFLATE_MAX_OFFSET_CODEWORD_LEN
#define MAX_PRE_CODEWORD_LEN DEFLATE_MAX_PRE_CODEWORD_LEN

#define MATCHFINDER_WINDOW_ORDER DEFLATE_WINDOW_ORDER

/* Begin hc_matchfinder.h */
/*
 * hc_matchfinder.h - Lempel-Ziv matchfinding with a hash table of linked lists
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * ---------------------------------------------------------------------------
 *
 *				   Algorithm
 *
 * This is a Hash Chains (hc) based matchfinder.
 *
 * The main data structure is a hash table where each hash bucket contains a
 * linked list (or "chain") of sequences whose first 4 bytes share the same hash
 * code.  Each sequence is identified by its starting position in the input
 * buffer.
 *
 * The algorithm processes the input buffer sequentially.  At each byte
 * position, the hash code of the first 4 bytes of the sequence beginning at
 * that position (the sequence being matched against) is computed.  This
 * identifies the hash bucket to use for that position.  Then, this hash
 * bucket's linked list is searched for matches.  Then, a new linked list node
 * is created to represent the current sequence and is prepended to the list.
 *
 * This algorithm has several useful properties:
 *
 * - It only finds true Lempel-Ziv matches; i.e., those where the matching
 *   sequence occurs prior to the sequence being matched against.
 *
 * - The sequences in each linked list are always sorted by decreasing starting
 *   position.  Therefore, the closest (smallest offset) matches are found
 *   first, which in many compression formats tend to be the cheapest to encode.
 *
 * - Although fast running time is not guaranteed due to the possibility of the
 *   lists getting very long, the worst degenerate behavior can be easily
 *   prevented by capping the number of nodes searched at each position.
 *
 * - If the compressor decides not to search for matches at a certain position,
 *   then that position can be quickly inserted without searching the list.
 *
 * - The algorithm is adaptable to sliding windows: just store the positions
 *   relative to a "base" value that is updated from time to time, and stop
 *   searching each list when the sequences get too far away.
 *
 * ----------------------------------------------------------------------------
 *
 *				 Optimizations
 *
 * The main hash table and chains handle length 4+ matches.  Length 3 matches
 * are handled by a separate hash table with no chains.  This works well for
 * typical "greedy" or "lazy"-style compressors, where length 3 matches are
 * often only helpful if they have small offsets.  Instead of searching a full
 * chain for length 3+ matches, the algorithm just checks for one close length 3
 * match, then focuses on finding length 4+ matches.
 *
 * The longest_match() and skip_bytes() functions are inlined into the
 * compressors that use them.  This isn't just about saving the overhead of a
 * function call.  These functions are intended to be called from the inner
 * loops of compressors, where giving the compiler more control over register
 * allocation is very helpful.  There is also significant benefit to be gained
 * from allowing the CPU to predict branches independently at each call site.
 * For example, "lazy"-style compressors can be written with two calls to
 * longest_match(), each of which starts with a different 'best_len' and
 * therefore has significantly different performance characteristics.
 *
 * Although any hash function can be used, a multiplicative hash is fast and
 * works well.
 *
 * On some processors, it is significantly faster to extend matches by whole
 * words (32 or 64 bits) instead of by individual bytes.  For this to be the
 * case, the processor must implement unaligned memory accesses efficiently and
 * must have either a fast "find first set bit" instruction or a fast "find last
 * set bit" instruction, depending on the processor's endianness.
 *
 * The code uses one loop for finding the first match and one loop for finding a
 * longer match.  Each of these loops is tuned for its respective task and in
 * combination are faster than a single generalized loop that handles both
 * tasks.
 *
 * The code also uses a tight inner loop that only compares the last and first
 * bytes of a potential match.  It is only when these bytes match that a full
 * match extension is attempted.
 *
 * ----------------------------------------------------------------------------
 */

#ifndef LIB_HC_MATCHFINDER_H
#define LIB_HC_MATCHFINDER_H

/* Begin matchfinder_common.h */


#ifndef LIB_MATCHFINDER_COMMON_H
#define LIB_MATCHFINDER_COMMON_H

/* Begin matchfinder_defs.h */


#ifndef LIB_MATCHFINDER_DEFS_H
#define LIB_MATCHFINDER_DEFS_H

#ifndef MATCHFINDER_WINDOW_ORDER
#define MATCHFINDER_WINDOW_ORDER 15
#endif

#define MATCHFINDER_WINDOW_SIZE (1UL << MATCHFINDER_WINDOW_ORDER)

static forceinline u32 loaded_u32_to_u24(u32 v) {
  if (CPU_IS_LITTLE_ENDIAN())
    return v & 0xFFFFFF;
  else
    return v >> 8;
}

static forceinline u32 load_u24_unaligned(const u8 *p) {
#if UNALIGNED_ACCESS_IS_FAST
  return loaded_u32_to_u24(load_u32_unaligned(p));
#else
  if (CPU_IS_LITTLE_ENDIAN())
    return ((u32)p[0] << 0) | ((u32)p[1] << 8) | ((u32)p[2] << 16);
  else
    return ((u32)p[2] << 0) | ((u32)p[1] << 8) | ((u32)p[0] << 16);
#endif
}

typedef s16 mf_pos_t;

#define MATCHFINDER_INITVAL ((mf_pos_t) - MATCHFINDER_WINDOW_SIZE)

#define MATCHFINDER_MEM_ALIGNMENT 32

#define MATCHFINDER_SIZE_ALIGNMENT 1024

#endif

/* End matchfinder_defs.h */

#undef matchfinder_init
#undef matchfinder_rebase
#ifdef _aligned_attribute
#define MATCHFINDER_ALIGNED _aligned_attribute(MATCHFINDER_MEM_ALIGNMENT)
#if defined(ARCH_ARM32) || defined(ARCH_ARM64)

/* Begin matchfinder_impl_arm.h */
/*
 * arm/matchfinder_impl.h - ARM implementations of matchfinder functions
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_ARM_MATCHFINDER_IMPL_H
#define LIB_ARM_MATCHFINDER_IMPL_H

#if defined(__arm__) || defined(__aarch64__)





#if defined(HAVE_NEON_NATIVE) && HAVE_NEON_NATIVE

static forceinline void matchfinder_init_neon(mf_pos_t *data, size_t size) {
  int16x8_t *p = (int16x8_t *)data;
  int16x8_t v = vdupq_n_s16(MATCHFINDER_INITVAL);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {
    p[0] = v;
    p[1] = v;
    p[2] = v;
    p[3] = v;
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_init matchfinder_init_neon

static forceinline void matchfinder_rebase_neon(mf_pos_t *data, size_t size) {
  int16x8_t *p = (int16x8_t *)data;
  int16x8_t v = vdupq_n_s16((u16)-MATCHFINDER_WINDOW_SIZE);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {
    p[0] = vqaddq_s16(p[0], v);
    p[1] = vqaddq_s16(p[1], v);
    p[2] = vqaddq_s16(p[2], v);
    p[3] = vqaddq_s16(p[3], v);
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_rebase matchfinder_rebase_neon

#endif

#endif

#endif

/* End matchfinder_impl_arm.h */

#elif defined(ARCH_X86_32) || defined(ARCH_X86_64)

/* Begin matchfinder_impl_x86.h */
/*
 * x86/matchfinder_impl.h - x86 implementations of matchfinder functions
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_X86_MATCHFINDER_IMPL_H
#define LIB_X86_MATCHFINDER_IMPL_H




#ifdef __AVX2__
static forceinline void matchfinder_init_avx2(mf_pos_t *data, size_t size) {
  __m256i *p = (__m256i *)data;
  __m256i v = _mm256_set1_epi16(MATCHFINDER_INITVAL);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {
    p[0] = v;
    p[1] = v;
    p[2] = v;
    p[3] = v;
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_init matchfinder_init_avx2

static forceinline void matchfinder_rebase_avx2(mf_pos_t *data, size_t size) {
  __m256i *p = (__m256i *)data;
  __m256i v = _mm256_set1_epi16((u16)-MATCHFINDER_WINDOW_SIZE);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {

    p[0] = _mm256_adds_epi16(p[0], v);
    p[1] = _mm256_adds_epi16(p[1], v);
    p[2] = _mm256_adds_epi16(p[2], v);
    p[3] = _mm256_adds_epi16(p[3], v);
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_rebase matchfinder_rebase_avx2

#elif HAVE_SSE2_NATIVE
static forceinline void matchfinder_init_sse2(mf_pos_t *data, size_t size) {
  __m128i *p = (__m128i *)data;
  __m128i v = _mm_set1_epi16(MATCHFINDER_INITVAL);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {
    p[0] = v;
    p[1] = v;
    p[2] = v;
    p[3] = v;
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_init matchfinder_init_sse2

static forceinline void matchfinder_rebase_sse2(mf_pos_t *data, size_t size) {
  __m128i *p = (__m128i *)data;
  __m128i v = _mm_set1_epi16((u16)-MATCHFINDER_WINDOW_SIZE);

  STATIC_ASSERT(MATCHFINDER_MEM_ALIGNMENT % sizeof(*p) == 0);
  STATIC_ASSERT(MATCHFINDER_SIZE_ALIGNMENT % (4 * sizeof(*p)) == 0);
  STATIC_ASSERT(sizeof(mf_pos_t) == 2);

  do {

    p[0] = _mm_adds_epi16(p[0], v);
    p[1] = _mm_adds_epi16(p[1], v);
    p[2] = _mm_adds_epi16(p[2], v);
    p[3] = _mm_adds_epi16(p[3], v);
    p += 4;
    size -= 4 * sizeof(*p);
  } while (size != 0);
}
#define matchfinder_rebase matchfinder_rebase_sse2
#endif

#endif

/* End matchfinder_impl_x86.h */

#endif
#else
#define MATCHFINDER_ALIGNED
#endif

#ifndef matchfinder_init
static forceinline void matchfinder_init(mf_pos_t *data, size_t size) {
  size_t num_entries = size / sizeof(*data);
  size_t i;

  for (i = 0; i < num_entries; i++)
    data[i] = MATCHFINDER_INITVAL;
}
#endif

#ifndef matchfinder_rebase
static forceinline void matchfinder_rebase(mf_pos_t *data, size_t size) {
  size_t num_entries = size / sizeof(*data);
  size_t i;

  if (MATCHFINDER_WINDOW_SIZE == 32768) {

    for (i = 0; i < num_entries; i++)
      data[i] = 0x8000 | (data[i] & ~(data[i] >> 15));
  } else {
    for (i = 0; i < num_entries; i++) {
      if (data[i] >= 0)
        data[i] -= (mf_pos_t)-MATCHFINDER_WINDOW_SIZE;
      else
        data[i] = (mf_pos_t)-MATCHFINDER_WINDOW_SIZE;
    }
  }
}
#endif

static forceinline u32 lz_hash(u32 seq, unsigned num_bits) {
  return (u32)(seq * 0x1E35A7BD) >> (32 - num_bits);
}

static forceinline u32 lz_extend(const u8 *const strptr,
                                 const u8 *const matchptr, const u32 start_len,
                                 const u32 max_len) {
  u32 len = start_len;
  machine_word_t v_word;

  if (UNALIGNED_ACCESS_IS_FAST) {

    if (likely(max_len - len >= 4 * WORDBYTES)) {

#define COMPARE_WORD_STEP                                                      \
  v_word =                                                                     \
      load_word_unaligned(&matchptr[len]) ^ load_word_unaligned(&strptr[len]); \
  if (v_word != 0)                                                             \
    goto word_differs;                                                         \
  len += WORDBYTES;

      COMPARE_WORD_STEP
      COMPARE_WORD_STEP
      COMPARE_WORD_STEP
      COMPARE_WORD_STEP
#undef COMPARE_WORD_STEP
    }

    while (len + WORDBYTES <= max_len) {
      v_word = load_word_unaligned(&matchptr[len]) ^
               load_word_unaligned(&strptr[len]);
      if (v_word != 0)
        goto word_differs;
      len += WORDBYTES;
    }
  }

  while (len < max_len && matchptr[len] == strptr[len])
    len++;
  return len;

word_differs:
  if (CPU_IS_LITTLE_ENDIAN())
    len += (bsfw(v_word) >> 3);
  else
    len += (WORDBITS - 1 - bsrw(v_word)) >> 3;
  return len;
}

#endif

/* End matchfinder_common.h */

#define HC_MATCHFINDER_HASH3_ORDER 15
#define HC_MATCHFINDER_HASH4_ORDER 16

#define HC_MATCHFINDER_TOTAL_HASH_SIZE                                         \
  (((1UL << HC_MATCHFINDER_HASH3_ORDER) +                                      \
    (1UL << HC_MATCHFINDER_HASH4_ORDER)) *                                     \
   sizeof(mf_pos_t))

struct MATCHFINDER_ALIGNED hc_matchfinder {

  mf_pos_t hash3_tab[1UL << HC_MATCHFINDER_HASH3_ORDER];

  mf_pos_t hash4_tab[1UL << HC_MATCHFINDER_HASH4_ORDER];

  mf_pos_t next_tab[MATCHFINDER_WINDOW_SIZE];
};

static forceinline void hc_matchfinder_init(struct hc_matchfinder *mf) {
  STATIC_ASSERT(HC_MATCHFINDER_TOTAL_HASH_SIZE % MATCHFINDER_SIZE_ALIGNMENT ==
                0);

  matchfinder_init((mf_pos_t *)mf, HC_MATCHFINDER_TOTAL_HASH_SIZE);
}

static forceinline void hc_matchfinder_slide_window(struct hc_matchfinder *mf) {
  STATIC_ASSERT(sizeof(*mf) % MATCHFINDER_SIZE_ALIGNMENT == 0);

  matchfinder_rebase((mf_pos_t *)mf, sizeof(*mf));
}

static forceinline u32 hc_matchfinder_longest_match(
    struct hc_matchfinder *const mf, const u8 **const in_base_p,
    const u8 *const in_next, u32 best_len, const u32 max_len,
    const u32 nice_len, const u32 max_search_depth, u32 *const next_hashes,
    u32 *const offset_ret) {
  u32 depth_remaining = max_search_depth;
  const u8 *best_matchptr = in_next;
  mf_pos_t cur_node3, cur_node4;
  u32 hash3, hash4;
  u32 next_hashseq;
  u32 seq4;
  const u8 *matchptr;
  u32 len;
  u32 cur_pos = in_next - *in_base_p;
  const u8 *in_base;
  mf_pos_t cutoff;

  if (cur_pos == MATCHFINDER_WINDOW_SIZE) {
    hc_matchfinder_slide_window(mf);
    *in_base_p += MATCHFINDER_WINDOW_SIZE;
    cur_pos = 0;
  }

  in_base = *in_base_p;
  cutoff = cur_pos - MATCHFINDER_WINDOW_SIZE;

  if (unlikely(max_len < 5))
    goto out;

  hash3 = next_hashes[0];
  hash4 = next_hashes[1];

  cur_node3 = mf->hash3_tab[hash3];
  cur_node4 = mf->hash4_tab[hash4];

  mf->hash3_tab[hash3] = cur_pos;

  mf->hash4_tab[hash4] = cur_pos;
  mf->next_tab[cur_pos] = cur_node4;

  next_hashseq = get_unaligned_le32(in_next + 1);
  next_hashes[0] = lz_hash(next_hashseq & 0xFFFFFF, HC_MATCHFINDER_HASH3_ORDER);
  next_hashes[1] = lz_hash(next_hashseq, HC_MATCHFINDER_HASH4_ORDER);
  prefetchw(&mf->hash3_tab[next_hashes[0]]);
  prefetchw(&mf->hash4_tab[next_hashes[1]]);

  if (best_len < 4) {

    if (cur_node3 <= cutoff)
      goto out;

    seq4 = load_u32_unaligned(in_next);

    if (best_len < 3) {
      matchptr = &in_base[cur_node3];
      if (load_u24_unaligned(matchptr) == loaded_u32_to_u24(seq4)) {
        best_len = 3;
        best_matchptr = matchptr;
      }
    }

    if (cur_node4 <= cutoff)
      goto out;

    for (;;) {

      matchptr = &in_base[cur_node4];

      if (load_u32_unaligned(matchptr) == seq4)
        break;

      cur_node4 = mf->next_tab[cur_node4 & (MATCHFINDER_WINDOW_SIZE - 1)];
      if (cur_node4 <= cutoff || !--depth_remaining)
        goto out;
    }

    best_matchptr = matchptr;
    best_len = lz_extend(in_next, best_matchptr, 4, max_len);
    if (best_len >= nice_len)
      goto out;
    cur_node4 = mf->next_tab[cur_node4 & (MATCHFINDER_WINDOW_SIZE - 1)];
    if (cur_node4 <= cutoff || !--depth_remaining)
      goto out;
  } else {
    if (cur_node4 <= cutoff || best_len >= nice_len)
      goto out;
  }

  for (;;) {
    for (;;) {
      matchptr = &in_base[cur_node4];

#if UNALIGNED_ACCESS_IS_FAST
      if ((load_u32_unaligned(matchptr + best_len - 3) ==
           load_u32_unaligned(in_next + best_len - 3)) &&
          (load_u32_unaligned(matchptr) == load_u32_unaligned(in_next)))
#else
      if (matchptr[best_len] == in_next[best_len])
#endif
        break;

      cur_node4 = mf->next_tab[cur_node4 & (MATCHFINDER_WINDOW_SIZE - 1)];
      if (cur_node4 <= cutoff || !--depth_remaining)
        goto out;
    }

#if UNALIGNED_ACCESS_IS_FAST
    len = 4;
#else
    len = 0;
#endif
    len = lz_extend(in_next, matchptr, len, max_len);
    if (len > best_len) {

      best_len = len;
      best_matchptr = matchptr;
      if (best_len >= nice_len)
        goto out;
    }

    cur_node4 = mf->next_tab[cur_node4 & (MATCHFINDER_WINDOW_SIZE - 1)];
    if (cur_node4 <= cutoff || !--depth_remaining)
      goto out;
  }
out:
  *offset_ret = in_next - best_matchptr;
  return best_len;
}

static forceinline void
hc_matchfinder_skip_bytes(struct hc_matchfinder *const mf,
                          const u8 **const in_base_p, const u8 *in_next,
                          const u8 *const in_end, const u32 count,
                          u32 *const next_hashes) {
  u32 cur_pos;
  u32 hash3, hash4;
  u32 next_hashseq;
  u32 remaining = count;

  if (unlikely(count + 5 > in_end - in_next))
    return;

  cur_pos = in_next - *in_base_p;
  hash3 = next_hashes[0];
  hash4 = next_hashes[1];
  do {
    if (cur_pos == MATCHFINDER_WINDOW_SIZE) {
      hc_matchfinder_slide_window(mf);
      *in_base_p += MATCHFINDER_WINDOW_SIZE;
      cur_pos = 0;
    }
    mf->hash3_tab[hash3] = cur_pos;
    mf->next_tab[cur_pos] = mf->hash4_tab[hash4];
    mf->hash4_tab[hash4] = cur_pos;

    next_hashseq = get_unaligned_le32(++in_next);
    hash3 = lz_hash(next_hashseq & 0xFFFFFF, HC_MATCHFINDER_HASH3_ORDER);
    hash4 = lz_hash(next_hashseq, HC_MATCHFINDER_HASH4_ORDER);
    cur_pos++;
  } while (--remaining);

  prefetchw(&mf->hash3_tab[hash3]);
  prefetchw(&mf->hash4_tab[hash4]);
  next_hashes[0] = hash3;
  next_hashes[1] = hash4;
}

#endif

/* End hc_matchfinder.h */


/* Begin ht_matchfinder.h */
/*
 * ht_matchfinder.h - Lempel-Ziv matchfinding with a hash table
 *
 * Copyright 2022 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * ---------------------------------------------------------------------------
 *
 * This is a Hash Table (ht) matchfinder.
 *
 * This is a variant of the Hash Chains (hc) matchfinder that is optimized for
 * very fast compression.  The ht_matchfinder stores the hash chains inline in
 * the hash table, whereas the hc_matchfinder stores them in a separate array.
 * Storing the hash chains inline is the faster method when max_search_depth
 * (the maximum chain length) is very small.  It is not appropriate when
 * max_search_depth is larger, as then it uses too much memory.
 *
 * Due to its focus on speed, the ht_matchfinder doesn't support length 3
 * matches.  It also doesn't allow max_search_depth to vary at runtime; it is
 * fixed at build time as HT_MATCHFINDER_BUCKET_SIZE.
 *
 * See hc_matchfinder.h for more information.
 */

#ifndef LIB_HT_MATCHFINDER_H
#define LIB_HT_MATCHFINDER_H


#define HT_MATCHFINDER_HASH_ORDER 15
#define HT_MATCHFINDER_BUCKET_SIZE 2

#define HT_MATCHFINDER_MIN_MATCH_LEN 4

#define HT_MATCHFINDER_REQUIRED_NBYTES 5

struct MATCHFINDER_ALIGNED ht_matchfinder {
  mf_pos_t hash_tab[1UL << HT_MATCHFINDER_HASH_ORDER]
                   [HT_MATCHFINDER_BUCKET_SIZE];
};

static forceinline void ht_matchfinder_init(struct ht_matchfinder *mf) {
  STATIC_ASSERT(sizeof(*mf) % MATCHFINDER_SIZE_ALIGNMENT == 0);

  matchfinder_init((mf_pos_t *)mf, sizeof(*mf));
}

static forceinline void ht_matchfinder_slide_window(struct ht_matchfinder *mf) {
  matchfinder_rebase((mf_pos_t *)mf, sizeof(*mf));
}

static forceinline u32 ht_matchfinder_longest_match(
    struct ht_matchfinder *const mf, const u8 **const in_base_p,
    const u8 *const in_next, const u32 max_len, const u32 nice_len,
    u32 *const next_hash, u32 *const offset_ret) {
  u32 best_len = 0;
  const u8 *best_matchptr = in_next;
  u32 cur_pos = in_next - *in_base_p;
  const u8 *in_base;
  mf_pos_t cutoff;
  u32 hash;
  u32 seq;
  mf_pos_t cur_node;
  const u8 *matchptr;
#if HT_MATCHFINDER_BUCKET_SIZE > 1
  mf_pos_t to_insert;
  u32 len;
#endif
#if HT_MATCHFINDER_BUCKET_SIZE > 2
  int i;
#endif

  STATIC_ASSERT(HT_MATCHFINDER_MIN_MATCH_LEN == 4);

  if (cur_pos == MATCHFINDER_WINDOW_SIZE) {
    ht_matchfinder_slide_window(mf);
    *in_base_p += MATCHFINDER_WINDOW_SIZE;
    cur_pos = 0;
  }
  in_base = *in_base_p;
  cutoff = cur_pos - MATCHFINDER_WINDOW_SIZE;

  hash = *next_hash;
  STATIC_ASSERT(HT_MATCHFINDER_REQUIRED_NBYTES == 5);
  *next_hash =
      lz_hash(get_unaligned_le32(in_next + 1), HT_MATCHFINDER_HASH_ORDER);
  seq = load_u32_unaligned(in_next);
  prefetchw(&mf->hash_tab[*next_hash]);
#if HT_MATCHFINDER_BUCKET_SIZE == 1

  cur_node = mf->hash_tab[hash][0];
  mf->hash_tab[hash][0] = cur_pos;
  if (cur_node <= cutoff)
    goto out;
  matchptr = &in_base[cur_node];
  if (load_u32_unaligned(matchptr) == seq) {
    best_len = lz_extend(in_next, matchptr, 4, max_len);
    best_matchptr = matchptr;
  }
#elif HT_MATCHFINDER_BUCKET_SIZE == 2

  cur_node = mf->hash_tab[hash][0];
  mf->hash_tab[hash][0] = cur_pos;
  if (cur_node <= cutoff)
    goto out;
  matchptr = &in_base[cur_node];

  to_insert = cur_node;
  cur_node = mf->hash_tab[hash][1];
  mf->hash_tab[hash][1] = to_insert;

  if (load_u32_unaligned(matchptr) == seq) {
    best_len = lz_extend(in_next, matchptr, 4, max_len);
    best_matchptr = matchptr;
    if (cur_node <= cutoff || best_len >= nice_len)
      goto out;
    matchptr = &in_base[cur_node];
    if (load_u32_unaligned(matchptr) == seq &&
        load_u32_unaligned(matchptr + best_len - 3) ==
            load_u32_unaligned(in_next + best_len - 3)) {
      len = lz_extend(in_next, matchptr, 4, max_len);
      if (len > best_len) {
        best_len = len;
        best_matchptr = matchptr;
      }
    }
  } else {
    if (cur_node <= cutoff)
      goto out;
    matchptr = &in_base[cur_node];
    if (load_u32_unaligned(matchptr) == seq) {
      best_len = lz_extend(in_next, matchptr, 4, max_len);
      best_matchptr = matchptr;
    }
  }
#else

  to_insert = cur_pos;
  for (i = 0; i < HT_MATCHFINDER_BUCKET_SIZE; i++) {
    cur_node = mf->hash_tab[hash][i];
    mf->hash_tab[hash][i] = to_insert;
    if (cur_node <= cutoff)
      goto out;
    matchptr = &in_base[cur_node];
    if (load_u32_unaligned(matchptr) == seq) {
      len = lz_extend(in_next, matchptr, 4, max_len);
      if (len > best_len) {
        best_len = len;
        best_matchptr = matchptr;
        if (best_len >= nice_len)
          goto out;
      }
    }
    to_insert = cur_node;
  }
#endif
out:
  *offset_ret = in_next - best_matchptr;
  return best_len;
}

static forceinline void
ht_matchfinder_skip_bytes(struct ht_matchfinder *const mf,
                          const u8 **const in_base_p, const u8 *in_next,
                          const u8 *const in_end, const u32 count,
                          u32 *const next_hash) {
  s32 cur_pos = in_next - *in_base_p;
  u32 hash;
  u32 remaining = count;
  int i;

  if (unlikely(count + HT_MATCHFINDER_REQUIRED_NBYTES > in_end - in_next))
    return;

  if (cur_pos + count - 1 >= MATCHFINDER_WINDOW_SIZE) {
    ht_matchfinder_slide_window(mf);
    *in_base_p += MATCHFINDER_WINDOW_SIZE;
    cur_pos -= MATCHFINDER_WINDOW_SIZE;
  }

  hash = *next_hash;
  do {
    for (i = HT_MATCHFINDER_BUCKET_SIZE - 1; i > 0; i--)
      mf->hash_tab[hash][i] = mf->hash_tab[hash][i - 1];
    mf->hash_tab[hash][0] = cur_pos;

    hash = lz_hash(get_unaligned_le32(++in_next), HT_MATCHFINDER_HASH_ORDER);
    cur_pos++;
  } while (--remaining);

  prefetchw(&mf->hash_tab[hash]);
  *next_hash = hash;
}

#endif

/* End ht_matchfinder.h */



#define MAX_BLOCK_LENGTH                                                       \
  MAX(SOFT_MAX_BLOCK_LENGTH + MIN_BLOCK_LENGTH - 1,                            \
      SOFT_MAX_BLOCK_LENGTH + 1 + DEFLATE_MAX_MATCH_LEN)

static forceinline void check_buildtime_parameters(void) {

  STATIC_ASSERT(SOFT_MAX_BLOCK_LENGTH >= MIN_BLOCK_LENGTH);
  STATIC_ASSERT(FAST_SOFT_MAX_BLOCK_LENGTH >= MIN_BLOCK_LENGTH);
  STATIC_ASSERT(SEQ_STORE_LENGTH * DEFLATE_MIN_MATCH_LEN >= MIN_BLOCK_LENGTH);
  STATIC_ASSERT(FAST_SEQ_STORE_LENGTH * HT_MATCHFINDER_MIN_MATCH_LEN >=
                MIN_BLOCK_LENGTH);

  STATIC_ASSERT(FAST_SOFT_MAX_BLOCK_LENGTH <= SOFT_MAX_BLOCK_LENGTH);

  STATIC_ASSERT(SEQ_STORE_LENGTH * DEFLATE_MIN_MATCH_LEN <=
                SOFT_MAX_BLOCK_LENGTH + MIN_BLOCK_LENGTH);
  STATIC_ASSERT(FAST_SEQ_STORE_LENGTH * HT_MATCHFINDER_MIN_MATCH_LEN <=
                FAST_SOFT_MAX_BLOCK_LENGTH + MIN_BLOCK_LENGTH);

  STATIC_ASSERT(MAX_LITLEN_CODEWORD_LEN <= DEFLATE_MAX_LITLEN_CODEWORD_LEN);
  STATIC_ASSERT(MAX_OFFSET_CODEWORD_LEN <= DEFLATE_MAX_OFFSET_CODEWORD_LEN);
  STATIC_ASSERT(MAX_PRE_CODEWORD_LEN <= DEFLATE_MAX_PRE_CODEWORD_LEN);
  STATIC_ASSERT((1U << (unsigned)MAX_LITLEN_CODEWORD_LEN) >=
                DEFLATE_NUM_LITLEN_SYMS);
  STATIC_ASSERT((1U << (unsigned)MAX_OFFSET_CODEWORD_LEN) >=
                DEFLATE_NUM_OFFSET_SYMS);
  STATIC_ASSERT((1U << (unsigned)MAX_PRE_CODEWORD_LEN) >=
                DEFLATE_NUM_PRECODE_SYMS);
}

static const u32 deflate_length_slot_base[] = {
    3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23,  27,
    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};

static const u8 deflate_extra_length_bits[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};

static const u32 deflate_offset_slot_base[] = {
    1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};

static const u8 deflate_extra_offset_bits[] = {
    0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

#include "libdeflate_slot_tables.inc"

static const u8 deflate_precode_lens_permutation[DEFLATE_NUM_PRECODE_SYMS] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
};

static const u8 deflate_extra_precode_bits[DEFLATE_NUM_PRECODE_SYMS] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 7,
};

struct deflate_codewords {
  u32 litlen[DEFLATE_NUM_LITLEN_SYMS];
  u32 offset[DEFLATE_NUM_OFFSET_SYMS];
};

struct deflate_lens {
  u8 litlen[DEFLATE_NUM_LITLEN_SYMS];
  u8 offset[DEFLATE_NUM_OFFSET_SYMS];
};

struct deflate_codes {
  struct deflate_codewords codewords;
  struct deflate_lens lens;
};

struct deflate_freqs {
  u32 litlen[DEFLATE_NUM_LITLEN_SYMS];
  u32 offset[DEFLATE_NUM_OFFSET_SYMS];
};

struct deflate_sequence {

#define SEQ_LENGTH_SHIFT 23U
#define SEQ_LITRUNLEN_MASK (((u32)1 << SEQ_LENGTH_SHIFT) - 1U)
  u32 litrunlen_and_length;

  u16 offset;

  u16 offset_slot;
};

enum {
  NUM_LITERAL_OBSERVATION_TYPES = 8,
  NUM_MATCH_OBSERVATION_TYPES = 2,
  NUM_OBSERVATIONS_PER_BLOCK_CHECK = 512,
};
#define NUM_OBSERVATION_TYPES                                                  \
  (NUM_LITERAL_OBSERVATION_TYPES + NUM_MATCH_OBSERVATION_TYPES)
struct block_split_stats {
  u32 new_observations[NUM_OBSERVATION_TYPES];
  u32 observations[NUM_OBSERVATION_TYPES];
  u32 num_new_observations;
  u32 num_observations;
};

struct deflate_output_bitstream;

struct libdeflate_compressor {

  void (*impl)(struct libdeflate_compressor *restrict compressor, const u8 *in,
               size_t in_nbytes, struct deflate_output_bitstream *os);

  unsigned compression_level;

  size_t max_passthrough_size;

  u32 max_search_depth;

  u32 nice_match_length;

  struct deflate_freqs freqs;

  struct block_split_stats split_stats;

  struct deflate_codes codes;

  struct deflate_codes static_codes;

  union {

    struct {
      u32 freqs[DEFLATE_NUM_PRECODE_SYMS];
      u32 codewords[DEFLATE_NUM_PRECODE_SYMS];
      u8 lens[DEFLATE_NUM_PRECODE_SYMS];
      unsigned items[DEFLATE_NUM_LITLEN_SYMS + DEFLATE_NUM_OFFSET_SYMS];
      unsigned num_litlen_syms;
      unsigned num_offset_syms;
      unsigned num_explicit_lens;
      unsigned num_items;
    } precode;

    struct {
      u32 codewords[DEFLATE_MAX_MATCH_LEN + 1];
      u8 lens[DEFLATE_MAX_MATCH_LEN + 1];
    } length;
  } o;

  union {

    struct {

      struct hc_matchfinder hc_mf;

      struct deflate_sequence sequences[SEQ_STORE_LENGTH + 1];

    } g;

    struct {

      struct ht_matchfinder ht_mf;

      struct deflate_sequence sequences[FAST_SEQ_STORE_LENGTH + 1];

    } f;

  } p;
};

typedef machine_word_t bitbuf_t;

#define BITBUF_NBITS ((8 * sizeof(bitbuf_t)) - 1)

#define CAN_BUFFER(n) (7 + (n) <= BITBUF_NBITS)

struct deflate_output_bitstream {

  bitbuf_t bitbuf;

  unsigned bitcount;

  u8 *next;

  u8 *end;

  bool overflow;
};

#define ADD_BITS(bits, n)                                                      \
  do {                                                                         \
    bitbuf |= (bitbuf_t)(bits) << bitcount;                                    \
    bitcount += (n);                                                           \
    ASSERT(bitcount <= BITBUF_NBITS);                                          \
  } while (0)

#define FLUSH_BITS()                                                           \
  do {                                                                         \
    if (UNALIGNED_ACCESS_IS_FAST && likely(out_next < out_fast_end)) {         \
                                                                               \
      put_unaligned_leword(bitbuf, out_next);                                  \
      bitbuf >>= bitcount & ~7U;                                               \
      out_next += bitcount >> 3U;                                              \
      bitcount &= 7U;                                                          \
    } else {                                                                   \
                                                                               \
      while (bitcount >= 8) {                                                  \
        ASSERT(out_next < os->end);                                            \
        *out_next++ = bitbuf;                                                  \
        bitcount -= 8;                                                         \
        bitbuf >>= 8U;                                                         \
      }                                                                        \
    }                                                                          \
  } while (0)

struct heapify_subtree_args {
  unsigned length;
  unsigned subtree_idx;
};

static void heapify_subtree(u32 nodes[], struct heapify_subtree_args args) {
  unsigned length = args.length;
  unsigned subtree_idx = args.subtree_idx;
  unsigned parent_idx = 0;
  unsigned child_idx = 0;
  u32 value = 0;

  value = nodes[subtree_idx];
  parent_idx = subtree_idx;
  while ((child_idx = parent_idx * 2) <= length) {
    if (child_idx < length && nodes[child_idx + 1] > nodes[child_idx]) {
      child_idx++;
    }
    if (value >= nodes[child_idx]) {
      break;
    }
    nodes[parent_idx] = nodes[child_idx];
    parent_idx = child_idx;
  }
  nodes[parent_idx] = value;
}

static void heapify_array(u32 nodes[], unsigned length) {
  unsigned subtree_idx = 0;

  for (subtree_idx = length / 2; subtree_idx >= 1; subtree_idx--) {
    heapify_subtree(nodes, (struct heapify_subtree_args){
                               .length = length,
                               .subtree_idx = subtree_idx,
                           });
  }
}

static void heap_sort(u32 nodes[], unsigned length) {
  nodes--;

  heapify_array(nodes, length);

  while (length >= 2) {
    u32 tmp = nodes[length];

    nodes[length] = nodes[1];
    nodes[1] = tmp;
    length--;
    heapify_subtree(nodes, (struct heapify_subtree_args){
                               .length = length,
                               .subtree_idx = 1,
                           });
  }
}

enum { NUM_SYMBOL_BITS = 10 };
#define NUM_FREQ_BITS (32U - (unsigned)NUM_SYMBOL_BITS)
#define SYMBOL_MASK ((1U << (unsigned)NUM_SYMBOL_BITS) - 1U)
#define FREQ_MASK (~SYMBOL_MASK)

#define GET_NUM_COUNTERS(num_syms) (num_syms)

static unsigned sort_symbols(unsigned num_syms, const u32 freqs[], u8 lens[],
                             u32 symout[]) {
  unsigned sym = 0;
  unsigned index = 0;
  unsigned num_used_syms = 0;
  unsigned num_counters = 0;
  unsigned counters[GET_NUM_COUNTERS(DEFLATE_MAX_NUM_SYMS)];

  num_counters = GET_NUM_COUNTERS(num_syms);

  memset(counters, 0, num_counters * sizeof(counters[0]));

  for (sym = 0; sym < num_syms; sym++) {
    counters[MIN(freqs[sym], num_counters - 1)]++;
  }

  num_used_syms = 0;
  for (index = 1; index < num_counters; index++) {
    unsigned count = counters[index];

    counters[index] = num_used_syms;
    num_used_syms += count;
  }

  for (sym = 0; sym < num_syms; sym++) {
    u32 freq = freqs[sym];

    if (freq != 0) {
      symout[counters[MIN(freq, num_counters - 1)]++] =
          sym | (freq << (unsigned)NUM_SYMBOL_BITS);
    } else {
      lens[sym] = 0;
    }
  }

  heap_sort(symout + counters[num_counters - 2],
            counters[num_counters - 1] - counters[num_counters - 2]);

  return num_used_syms;
}

static void build_tree(u32 nodes[], unsigned sym_count) {
  const unsigned last_idx = sym_count - 1;

  unsigned index = 0;

  unsigned queue_begin = 0;

  unsigned queue_end = 0;

  do {
    u32 new_freq = 0;

    if (index + 1 <= last_idx &&
        (queue_begin == queue_end ||
         (nodes[index + 1] & FREQ_MASK) <= (nodes[queue_begin] & FREQ_MASK))) {

      new_freq = (nodes[index] & FREQ_MASK) + (nodes[index + 1] & FREQ_MASK);
      index += 2;
    } else if (queue_begin + 2 <= queue_end &&
               (index > last_idx || (nodes[queue_begin + 1] & FREQ_MASK) <
                                        (nodes[index] & FREQ_MASK))) {

      new_freq = (nodes[queue_begin] & FREQ_MASK) +
                 (nodes[queue_begin + 1] & FREQ_MASK);
      nodes[queue_begin] = (queue_end << (unsigned)NUM_SYMBOL_BITS) |
                           (nodes[queue_begin] & SYMBOL_MASK);
      nodes[queue_begin + 1] = (queue_end << (unsigned)NUM_SYMBOL_BITS) |
                               (nodes[queue_begin + 1] & SYMBOL_MASK);
      queue_begin += 2;
    } else {

      new_freq = (nodes[index] & FREQ_MASK) + (nodes[queue_begin] & FREQ_MASK);
      nodes[queue_begin] = (queue_end << (unsigned)NUM_SYMBOL_BITS) |
                           (nodes[queue_begin] & SYMBOL_MASK);
      index++;
      queue_begin++;
    }
    nodes[queue_end] = new_freq | (nodes[queue_end] & SYMBOL_MASK);

  } while (++queue_end < last_idx);
}

static void compute_length_counts(u32 nodes[], unsigned root_idx,
                                  unsigned len_counts[],
                                  unsigned max_codeword_len) {
  unsigned len = 0;
  int node = 0;

  for (len = 0; len <= max_codeword_len; len++) {
    len_counts[len] = 0;
  }
  len_counts[1] = 2;

  nodes[root_idx] &= SYMBOL_MASK;

  for (node = (int)(root_idx - 1); node >= 0; node--) {

    unsigned parent = nodes[node] >> (unsigned)NUM_SYMBOL_BITS;
    unsigned parent_depth = nodes[parent] >> (unsigned)NUM_SYMBOL_BITS;
    unsigned depth = parent_depth + 1;

    nodes[node] =
        (nodes[node] & SYMBOL_MASK) | (depth << (unsigned)NUM_SYMBOL_BITS);

    if (depth >= max_codeword_len) {
      depth = max_codeword_len;
      do {
        depth--;
      } while (len_counts[depth] == 0);
    }

    len_counts[depth]--;
    len_counts[depth + 1] += 2;
  }
}

#ifdef rbit32
static forceinline u32 reverse_codeword(u32 codeword, u8 len) {
  return rbit32(codeword) >> ((32 - len) & 31);
}
#else

#include "libdeflate_bitreverse_table.inc"

static forceinline u32 reverse_codeword(u32 codeword, u8 len) {
  STATIC_ASSERT(DEFLATE_MAX_CODEWORD_LEN <= 16);
  codeword = ((u32)bitreverse_tab[codeword & 0xffU] << 8U) |
             (u32)bitreverse_tab[codeword >> 8U];
  return codeword >> (16U - len);
}
#endif

struct codeword_limits {
  unsigned max_length;
  unsigned num_symbols;
};

static void gen_codewords(u32 nodes[], u8 lens[], const unsigned len_counts[],
                          struct codeword_limits limits) {
  unsigned max_codeword_len = limits.max_length;
  unsigned num_syms = limits.num_symbols;
  u32 next_codewords[DEFLATE_MAX_CODEWORD_LEN + 1];
  unsigned index = 0;
  unsigned len = 0;
  unsigned sym = 0;

  for (index = 0, len = max_codeword_len; len >= 1; len--) {
    unsigned count = len_counts[len];

    while (count--) {
      lens[nodes[index++] & SYMBOL_MASK] = len;
    }
  }

  next_codewords[0] = 0;
  next_codewords[1] = 0;
  for (len = 2; len <= max_codeword_len; len++) {
    next_codewords[len] = (next_codewords[len - 1] + len_counts[len - 1]) << 1U;
  }

  for (sym = 0; sym < num_syms; sym++) {

    nodes[sym] = reverse_codeword(next_codewords[lens[sym]]++, lens[sym]);
  }
}

static void deflate_make_huffman_code(unsigned num_syms,
                                      unsigned max_codeword_len,
                                      const u32 freqs[], u8 lens[],
                                      u32 codewords[]) {
  u32 *nodes = codewords;
  unsigned num_used_syms = 0;

  STATIC_ASSERT(DEFLATE_MAX_NUM_SYMS <= 1U << (unsigned)NUM_SYMBOL_BITS);
  STATIC_ASSERT(MAX_BLOCK_LENGTH <= ((u32)1 << NUM_FREQ_BITS) - 1);

  num_used_syms = sort_symbols(num_syms, freqs, lens, nodes);

  if (unlikely(num_used_syms < 2)) {
    unsigned sym = num_used_syms ? (nodes[0] & SYMBOL_MASK) : 0;
    unsigned nonzero_idx = sym ? sym : 1;

    codewords[0] = 0;
    lens[0] = 1;
    codewords[nonzero_idx] = 1;
    lens[nonzero_idx] = 1;
    return;
  }

  build_tree(nodes, num_used_syms);

  {
    unsigned len_counts[DEFLATE_MAX_CODEWORD_LEN + 1];

    compute_length_counts(nodes, num_used_syms - 2, len_counts,
                          max_codeword_len);

    gen_codewords(nodes, lens, len_counts,
                  (struct codeword_limits){
                      .max_length = max_codeword_len,
                      .num_symbols = num_syms,
                  });
  }
}

static void
deflate_reset_symbol_frequencies(struct libdeflate_compressor *compressor) {
  memset(&compressor->freqs, 0, sizeof(compressor->freqs));
}

static void deflate_make_huffman_codes(const struct deflate_freqs *freqs,
                                       struct deflate_codes *codes) {
  deflate_make_huffman_code(DEFLATE_NUM_LITLEN_SYMS, MAX_LITLEN_CODEWORD_LEN,
                            freqs->litlen, codes->lens.litlen,
                            codes->codewords.litlen);

  deflate_make_huffman_code(DEFLATE_NUM_OFFSET_SYMS, MAX_OFFSET_CODEWORD_LEN,
                            freqs->offset, codes->lens.offset,
                            codes->codewords.offset);
}

static void
deflate_init_static_codes(struct libdeflate_compressor *compressor) {
  unsigned index = 0;

  for (index = 0; index < FIXED_LITLEN_8BIT_END; index++) {
    compressor->freqs.litlen[index] = 2;
  }
  for (; index < 256; index++) {
    compressor->freqs.litlen[index] = 1;
  }
  for (; index < FIXED_LITLEN_7BIT_END; index++) {
    compressor->freqs.litlen[index] = 4;
  }
  for (; index < FIXED_LITLEN_CODE_COUNT; index++) {
    compressor->freqs.litlen[index] = 2;
  }

  for (index = 0; index < 32; index++) {
    compressor->freqs.offset[index] = 1;
  }

  deflate_make_huffman_codes(&compressor->freqs, &compressor->static_codes);
}

static forceinline unsigned deflate_get_offset_slot(u32 offset) {

  unsigned shift = (256 - offset) >> 29U;

  ASSERT(offset >= 1 && offset <= 32768);

  return deflate_offset_slot[(offset - 1) >> shift] + (shift << 1U);
}

struct precode_buffers {
  u32 *freqs;
  unsigned *items;
};

static unsigned deflate_compute_precode_items(const u8 lens[],
                                              const unsigned num_lens,
                                              struct precode_buffers buffers) {
  u32 *precode_freqs = buffers.freqs;
  unsigned *precode_items = buffers.items;
  unsigned *itemptr = precode_items;
  unsigned run_start = 0;
  unsigned run_end = 0;
  unsigned extra_bits = 0;
  u8 len = 0;

  memset(precode_freqs, 0, DEFLATE_NUM_PRECODE_SYMS * sizeof(precode_freqs[0]));

  run_start = 0;
  do {

    len = lens[run_start];

    run_end = run_start;
    do {
      run_end++;
    } while (run_end != num_lens && len == lens[run_end]);

    if (len == 0) {

      while ((run_end - run_start) >= 11) {
        extra_bits = MIN((run_end - run_start) - 11, 0x7F);
        precode_freqs[18]++;
        *itemptr++ = 18U | (extra_bits << 5U);
        run_start += 11 + extra_bits;
      }

      if ((run_end - run_start) >= 3) {
        extra_bits = MIN((run_end - run_start) - 3, 0x7);
        precode_freqs[17]++;
        *itemptr++ = 17U | (extra_bits << 5U);
        run_start += 3 + extra_bits;
      }
    } else {

      if ((run_end - run_start) >= 4) {
        precode_freqs[len]++;
        *itemptr++ = len;
        run_start++;
        do {
          extra_bits = MIN((run_end - run_start) - 3, 0x3);
          precode_freqs[16]++;
          *itemptr++ = 16U | (extra_bits << 5U);
          run_start += 3 + extra_bits;
        } while ((run_end - run_start) >= 3);
      }
    }

    while (run_start != run_end) {
      precode_freqs[len]++;
      *itemptr++ = len;
      run_start++;
    }
  } while (run_start != num_lens);

  return itemptr - precode_items;
}

static void
deflate_precompute_huffman_header(struct libdeflate_compressor *compressor) {

  for (compressor->o.precode.num_litlen_syms = DEFLATE_NUM_LITLEN_SYMS;
       compressor->o.precode.num_litlen_syms > DEFLATE_FIRST_LEN_SYM;
       compressor->o.precode.num_litlen_syms--) {
    if (compressor->codes.lens
            .litlen[compressor->o.precode.num_litlen_syms - 1] != 0) {
      break;
    }
  }

  for (compressor->o.precode.num_offset_syms = DEFLATE_NUM_OFFSET_SYMS;
       compressor->o.precode.num_offset_syms > 1;
       compressor->o.precode.num_offset_syms--) {
    if (compressor->codes.lens
            .offset[compressor->o.precode.num_offset_syms - 1] != 0) {
      break;
    }
  }

  STATIC_ASSERT(offsetof(struct deflate_lens, offset) ==
                DEFLATE_NUM_LITLEN_SYMS);
  if (compressor->o.precode.num_litlen_syms != DEFLATE_NUM_LITLEN_SYMS) {
    memmove((u8 *)&compressor->codes.lens +
                compressor->o.precode.num_litlen_syms,
            (u8 *)&compressor->codes.lens + DEFLATE_NUM_LITLEN_SYMS,
            compressor->o.precode.num_offset_syms);
  }

  compressor->o.precode.num_items =
      deflate_compute_precode_items((u8 *)&compressor->codes.lens,
                                    compressor->o.precode.num_litlen_syms +
                                        compressor->o.precode.num_offset_syms,
                                    (struct precode_buffers){
                                        .freqs = compressor->o.precode.freqs,
                                        .items = compressor->o.precode.items,
                                    });

  deflate_make_huffman_code(DEFLATE_NUM_PRECODE_SYMS, MAX_PRE_CODEWORD_LEN,
                            compressor->o.precode.freqs,
                            compressor->o.precode.lens,
                            compressor->o.precode.codewords);

  for (compressor->o.precode.num_explicit_lens = DEFLATE_NUM_PRECODE_SYMS;
       compressor->o.precode.num_explicit_lens > 4;
       compressor->o.precode.num_explicit_lens--) {
    if (compressor->o.precode
            .lens[deflate_precode_lens_permutation
                      [compressor->o.precode.num_explicit_lens - 1]] != 0) {
      break;
    }
  }

  if (compressor->o.precode.num_litlen_syms != DEFLATE_NUM_LITLEN_SYMS) {
    memmove((u8 *)&compressor->codes.lens + DEFLATE_NUM_LITLEN_SYMS,
            (u8 *)&compressor->codes.lens +
                compressor->o.precode.num_litlen_syms,
            compressor->o.precode.num_offset_syms);
  }
}

static void
deflate_compute_full_len_codewords(struct libdeflate_compressor *compressor,
                                   const struct deflate_codes *codes) {
  u32 len = 0;

  STATIC_ASSERT(MAX_LITLEN_CODEWORD_LEN + DEFLATE_MAX_EXTRA_LENGTH_BITS <= 32);

  for (len = DEFLATE_MIN_MATCH_LEN; len <= DEFLATE_MAX_MATCH_LEN; len++) {
    unsigned slot = deflate_length_slot[len];
    unsigned litlen_sym = DEFLATE_FIRST_LEN_SYM + slot;
    u32 extra_bits = len - deflate_length_slot_base[slot];

    compressor->o.length.codewords[len] =
        codes->codewords.litlen[litlen_sym] |
        (extra_bits << codes->lens.litlen[litlen_sym]);
    compressor->o.length.lens[len] =
        codes->lens.litlen[litlen_sym] + deflate_extra_length_bits[slot];
  }
}

#define WRITE_MATCH(c_, codes_, length_, offset_, offset_slot_)                \
  do {                                                                         \
    const struct libdeflate_compressor *c__ = (c_);                            \
    const struct deflate_codes *codes__ = (codes_);                            \
    u32 length__ = (length_);                                                  \
    u32 offset__ = (offset_);                                                  \
    unsigned offset_slot__ = (offset_slot_);                                   \
                                                                               \
    STATIC_ASSERT(                                                             \
        CAN_BUFFER(MAX_LITLEN_CODEWORD_LEN + DEFLATE_MAX_EXTRA_LENGTH_BITS));  \
    ADD_BITS(c__->o.length.codewords[length__], c__->o.length.lens[length__]); \
                                                                               \
    if (!CAN_BUFFER(MAX_LITLEN_CODEWORD_LEN + DEFLATE_MAX_EXTRA_LENGTH_BITS +  \
                    MAX_OFFSET_CODEWORD_LEN + DEFLATE_MAX_EXTRA_OFFSET_BITS))  \
      FLUSH_BITS();                                                            \
                                                                               \
    ADD_BITS(codes__->codewords.offset[offset_slot__],                         \
             codes__->lens.offset[offset_slot__]);                             \
                                                                               \
    if (!CAN_BUFFER(MAX_OFFSET_CODEWORD_LEN + DEFLATE_MAX_EXTRA_OFFSET_BITS))  \
      FLUSH_BITS();                                                            \
                                                                               \
    ADD_BITS(offset__ - deflate_offset_slot_base[offset_slot__],               \
             deflate_extra_offset_bits[offset_slot__]);                        \
                                                                               \
    FLUSH_BITS();                                                              \
  } while (0)

struct deflate_flush_state {
  bitbuf_t bitbuf;
  unsigned bitcount;
  u8 *out_next;
  u8 *out_fast_end;
};

struct deflate_input_range {
  const u8 *begin;
  const u8 *end;
};

struct deflate_block_cost_input {
  u32 block_length;
  unsigned bitcount;
};

struct deflate_block_costs {
  u32 dynamic;
  u32 static_cost;
  u32 uncompressed;
};

static forceinline struct deflate_block_costs
deflate_calculate_block_costs(const struct libdeflate_compressor *compressor,
                              struct deflate_block_cost_input input) {
  struct deflate_block_costs costs = {
      .dynamic = 3,
      .static_cost = 3,
      .uncompressed = 3,
  };
  unsigned sym = 0;

  costs.dynamic += 5 + 5 + 4 + (3 * compressor->o.precode.num_explicit_lens);
  for (sym = 0; sym < DEFLATE_NUM_PRECODE_SYMS; sym++) {
    u32 extra = deflate_extra_precode_bits[sym];

    costs.dynamic += compressor->o.precode.freqs[sym] *
                     (extra + compressor->o.precode.lens[sym]);
  }

  for (sym = 0; sym < FIXED_LITLEN_8BIT_END; sym++) {
    costs.dynamic +=
        compressor->freqs.litlen[sym] * compressor->codes.lens.litlen[sym];
    costs.static_cost += compressor->freqs.litlen[sym] * 8;
  }
  for (; sym < 256; sym++) {
    costs.dynamic +=
        compressor->freqs.litlen[sym] * compressor->codes.lens.litlen[sym];
    costs.static_cost += compressor->freqs.litlen[sym] * 9;
  }

  costs.dynamic += compressor->codes.lens.litlen[DEFLATE_END_OF_BLOCK];
  costs.static_cost += 7;

  for (sym = DEFLATE_FIRST_LEN_SYM;
       sym < DEFLATE_FIRST_LEN_SYM + ARRAY_LEN(deflate_extra_length_bits);
       sym++) {
    u32 extra = deflate_extra_length_bits[sym - DEFLATE_FIRST_LEN_SYM];

    costs.dynamic += compressor->freqs.litlen[sym] *
                     (extra + compressor->codes.lens.litlen[sym]);
    costs.static_cost += compressor->freqs.litlen[sym] *
                         (extra + compressor->static_codes.lens.litlen[sym]);
  }

  for (sym = 0; sym < ARRAY_LEN(deflate_extra_offset_bits); sym++) {
    u32 extra = deflate_extra_offset_bits[sym];

    costs.dynamic += compressor->freqs.offset[sym] *
                     (extra + compressor->codes.lens.offset[sym]);
    costs.static_cost += compressor->freqs.offset[sym] * (extra + 5);
  }

  costs.uncompressed +=
      (-(input.bitcount + 3) & 7U) + 32 +
      (40 * (DIV_ROUND_UP(input.block_length, UINT16_MAX) - 1)) +
      (8 * input.block_length);
  return costs;
}

static forceinline const u8 *deflate_write_uncompressed_block(
    struct deflate_output_bitstream *os, struct deflate_flush_state *state,
    struct deflate_input_range input, bool is_final_block) {
  const u8 *in_next = input.begin;
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;

  do {
    u8 bfinal = 0;
    size_t len = UINT16_MAX;

    if (input.end - in_next <= UINT16_MAX) {
      bfinal = is_final_block ? 1 : 0;
      len = input.end - in_next;
    }

    ASSERT(os->end - out_next >= DIV_ROUND_UP(bitcount + 3, 8) + 4 + len);

    STATIC_ASSERT(DEFLATE_BLOCKTYPE_UNCOMPRESSED == 0);
    *out_next++ = ((unsigned)bfinal << bitcount) | bitbuf;
    if (bitcount > 5) {
      *out_next++ = 0;
    }
    bitbuf = 0;
    bitcount = 0;

    put_unaligned_le16(len, out_next);
    out_next += 2;
    put_unaligned_le16(~len, out_next);
    out_next += 2;
    memcpy(out_next, in_next, len);
    out_next += len;
    in_next += len;
  } while (in_next != input.end);

  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
  return in_next;
}

struct deflate_block_header_options {
  bool is_final_block;
  bool use_static_codes;
};

static forceinline void deflate_flush_bits(struct deflate_output_bitstream *os,
                                           bitbuf_t *bitbuf, unsigned *bitcount,
                                           u8 **out_next,
                                           const u8 *out_fast_end) {
  if (UNALIGNED_ACCESS_IS_FAST && likely(*out_next < out_fast_end)) {
    put_unaligned_leword(*bitbuf, *out_next);
    *bitbuf >>= *bitcount & ~7U;
    *out_next += *bitcount >> 3U;
    *bitcount &= 7U;
  } else {
    while (*bitcount >= 8) {
      ASSERT(*out_next < os->end);
      *(*out_next)++ = *bitbuf;
      *bitcount -= 8;
      *bitbuf >>= 8U;
    }
  }
}

struct deflate_bits {
  bitbuf_t value;
  unsigned count;
};

static forceinline void deflate_add_bits(bitbuf_t *bitbuf, unsigned *bitcount,
                                         struct deflate_bits bits) {
  *bitbuf |= bits.value << *bitcount;
  *bitcount += bits.count;
  ASSERT(*bitcount <= BITBUF_NBITS);
}

static forceinline void
deflate_write_precode_lens(struct libdeflate_compressor *compressor,
                           struct deflate_output_bitstream *os,
                           struct deflate_flush_state *state,
                           unsigned num_explicit_lens) {
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;
  unsigned precode_sym = 0;
  unsigned index = 0;

  if (CAN_BUFFER(3 * (DEFLATE_NUM_PRECODE_SYMS - 1))) {
    precode_sym = deflate_precode_lens_permutation[0];
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = compressor->o.precode.lens[precode_sym],
                         .count = 3,
                     });
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    index = 1;
    do {
      precode_sym = deflate_precode_lens_permutation[index];
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = compressor->o.precode.lens[precode_sym],
                           .count = 3,
                       });
    } while (++index < num_explicit_lens);
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
  } else {
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    index = 0;
    do {
      precode_sym = deflate_precode_lens_permutation[index];
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = compressor->o.precode.lens[precode_sym],
                           .count = 3,
                       });
      deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    } while (++index < num_explicit_lens);
  }

  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
}

static forceinline void
deflate_write_precode_items(struct libdeflate_compressor *compressor,
                            struct deflate_output_bitstream *os,
                            struct deflate_flush_state *state,
                            unsigned num_precode_items) {
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;
  unsigned precode_sym = 0;
  unsigned precode_item = 0;
  unsigned index = 0;

  do {
    precode_item = compressor->o.precode.items[index];
    precode_sym = precode_item & 0x1FU;
    STATIC_ASSERT(CAN_BUFFER(MAX_PRE_CODEWORD_LEN + 7));
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = compressor->o.precode.codewords[precode_sym],
                         .count = compressor->o.precode.lens[precode_sym],
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = precode_item >> 5U,
                         .count = deflate_extra_precode_bits[precode_sym],
                     });
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
  } while (++index < num_precode_items);

  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
}

static forceinline const struct deflate_codes *
deflate_write_block_header(struct libdeflate_compressor *compressor,
                           struct deflate_output_bitstream *os,
                           struct deflate_flush_state *state,
                           struct deflate_block_header_options options) {
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;
  const struct deflate_codes *codes = 0;

  if (options.use_static_codes) {
    codes = &compressor->static_codes;
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = (bitbuf_t)options.is_final_block,
                         .count = 1,
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = DEFLATE_BLOCKTYPE_STATIC_HUFFMAN,
                         .count = 2,
                     });
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    state->bitbuf = bitbuf;
    state->bitcount = bitcount;
    state->out_next = out_next;
  } else {
    const unsigned num_explicit_lens = compressor->o.precode.num_explicit_lens;
    const unsigned num_precode_items = compressor->o.precode.num_items;

    codes = &compressor->codes;
    STATIC_ASSERT(CAN_BUFFER(1 + 2 + 5 + 5 + 4 + 3));
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = (bitbuf_t)options.is_final_block,
                         .count = 1,
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = DEFLATE_BLOCKTYPE_DYNAMIC_HUFFMAN,
                         .count = 2,
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = compressor->o.precode.num_litlen_syms -
                                  DEFLATE_FIRST_LEN_SYM,
                         .count = 5,
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = compressor->o.precode.num_offset_syms - 1,
                         .count = 5,
                     });
    deflate_add_bits(&bitbuf, &bitcount,
                     (struct deflate_bits){
                         .value = num_explicit_lens - 4,
                         .count = 4,
                     });
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    state->bitbuf = bitbuf;
    state->bitcount = bitcount;
    state->out_next = out_next;
    deflate_write_precode_lens(compressor, os, state, num_explicit_lens);
    deflate_write_precode_items(compressor, os, state, num_precode_items);
  }

  return codes;
}

struct deflate_match_args {
  u32 length;
  u32 offset;
  unsigned offset_slot;
};

static forceinline void deflate_write_match(
    struct libdeflate_compressor *compressor,
    struct deflate_output_bitstream *os, struct deflate_flush_state *state,
    const struct deflate_codes *codes, struct deflate_match_args args) {
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;

  STATIC_ASSERT(
      CAN_BUFFER(MAX_LITLEN_CODEWORD_LEN + DEFLATE_MAX_EXTRA_LENGTH_BITS));
  deflate_add_bits(&bitbuf, &bitcount,
                   (struct deflate_bits){
                       .value = compressor->o.length.codewords[args.length],
                       .count = compressor->o.length.lens[args.length],
                   });

  if (!CAN_BUFFER(MAX_LITLEN_CODEWORD_LEN + DEFLATE_MAX_EXTRA_LENGTH_BITS +
                  MAX_OFFSET_CODEWORD_LEN + DEFLATE_MAX_EXTRA_OFFSET_BITS)) {
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
  }

  deflate_add_bits(&bitbuf, &bitcount,
                   (struct deflate_bits){
                       .value = codes->codewords.offset[args.offset_slot],
                       .count = codes->lens.offset[args.offset_slot],
                   });

  if (!CAN_BUFFER(MAX_OFFSET_CODEWORD_LEN + DEFLATE_MAX_EXTRA_OFFSET_BITS)) {
    deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
  }

  deflate_add_bits(
      &bitbuf, &bitcount,
      (struct deflate_bits){
          .value = args.offset - deflate_offset_slot_base[args.offset_slot],
          .count = deflate_extra_offset_bits[args.offset_slot],
      });

  deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
}

static forceinline const u8 *deflate_write_literal_run(
    struct deflate_output_bitstream *os, struct deflate_flush_state *state,
    const struct deflate_codes *codes, const u8 *in_next, u32 litrunlen) {
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;
  unsigned lit = 0;

  if (CAN_BUFFER(4 * MAX_LITLEN_CODEWORD_LEN)) {
    for (; litrunlen >= 4; litrunlen -= 4) {
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    }
    if (litrunlen-- != 0) {
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      if (litrunlen-- != 0) {
        lit = *in_next++;
        deflate_add_bits(&bitbuf, &bitcount,
                         (struct deflate_bits){
                             .value = codes->codewords.litlen[lit],
                             .count = codes->lens.litlen[lit],
                         });
        if (litrunlen-- != 0) {
          lit = *in_next++;
          deflate_add_bits(&bitbuf, &bitcount,
                           (struct deflate_bits){
                               .value = codes->codewords.litlen[lit],
                               .count = codes->lens.litlen[lit],
                           });
        }
      }
      deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    }
  } else {
    while (litrunlen--) {
      lit = *in_next++;
      deflate_add_bits(&bitbuf, &bitcount,
                       (struct deflate_bits){
                           .value = codes->codewords.litlen[lit],
                           .count = codes->lens.litlen[lit],
                       });
      deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);
    }
  }

  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
  return in_next;
}

static forceinline void deflate_write_sequences(
    struct libdeflate_compressor *compressor,
    struct deflate_output_bitstream *os, struct deflate_flush_state *state,
    struct deflate_input_range input, const struct deflate_sequence *sequences,
    const struct deflate_codes *codes) {
  const u8 *in_next = input.begin;
  bitbuf_t bitbuf = state->bitbuf;
  unsigned bitcount = state->bitcount;
  u8 *out_next = state->out_next;
  u8 *const out_fast_end = state->out_fast_end;
  const struct deflate_sequence *seq = 0;

  for (seq = sequences;; seq++) {
    const u32 length = seq->litrunlen_and_length >> SEQ_LENGTH_SHIFT;
    const u32 litrunlen = seq->litrunlen_and_length & SEQ_LITRUNLEN_MASK;

    in_next = deflate_write_literal_run(os, state, codes, in_next, litrunlen);

    if (length == 0) {
      ASSERT(in_next == input.end);
      break;
    }

    deflate_write_match(compressor, os, state, codes,
                        (struct deflate_match_args){
                            .length = length,
                            .offset = seq->offset,
                            .offset_slot = seq->offset_slot,
                        });
    in_next += length;
  }

  bitbuf = state->bitbuf;
  bitcount = state->bitcount;
  out_next = state->out_next;
  deflate_add_bits(&bitbuf, &bitcount,
                   (struct deflate_bits){
                       .value = codes->codewords.litlen[DEFLATE_END_OF_BLOCK],
                       .count = codes->lens.litlen[DEFLATE_END_OF_BLOCK],
                   });
  deflate_flush_bits(os, &bitbuf, &bitcount, &out_next, out_fast_end);

  state->bitbuf = bitbuf;
  state->bitcount = bitcount;
  state->out_next = out_next;
}

static void deflate_flush_block(struct libdeflate_compressor *compressor,
                                struct deflate_output_bitstream *os,
                                const u8 *block_begin, u32 block_length,
                                const struct deflate_sequence *sequences,
                                bool is_final_block) {
  const struct deflate_input_range input = {
      .begin = block_begin,
      .end = block_begin + block_length,
  };
  struct deflate_flush_state state = {
      .bitbuf = os->bitbuf,
      .bitcount = os->bitcount,
      .out_next = os->next,
      .out_fast_end = os->end - MIN(WORDBYTES - 1, os->end - os->next),
  };
  const struct deflate_block_cost_input cost_input = {
      .block_length = block_length,
      .bitcount = state.bitcount,
  };
  struct deflate_block_costs costs;
  const struct deflate_codes *codes = 0;
  u32 best_cost = 0;

  ASSERT(block_length >= MIN_BLOCK_LENGTH ||
         (is_final_block && block_length > 0));
  ASSERT(block_length <= MAX_BLOCK_LENGTH);
  ASSERT(state.bitcount <= 7);
  ASSERT((state.bitbuf & ~(((bitbuf_t)1 << state.bitcount) - 1)) == 0);
  ASSERT(state.out_next <= os->end);
  ASSERT(!os->overflow);

  deflate_precompute_huffman_header(compressor);
  costs = deflate_calculate_block_costs(compressor, cost_input);
  best_cost = MIN(costs.dynamic, MIN(costs.static_cost, costs.uncompressed));

  if (DIV_ROUND_UP(state.bitcount + best_cost, 8) > os->end - state.out_next) {
    os->overflow = true;
    return;
  }

  if (best_cost == costs.uncompressed) {
    deflate_write_uncompressed_block(os, &state, input, is_final_block);
  } else {
    codes = deflate_write_block_header(
        compressor, os, &state,
        (struct deflate_block_header_options){
            .is_final_block = is_final_block,
            .use_static_codes = best_cost == costs.static_cost,
        });
    ASSERT(state.bitcount <= 7);
    deflate_compute_full_len_codewords(compressor, codes);
    deflate_write_sequences(compressor, os, &state, input, sequences, codes);
  }

  ASSERT(state.bitcount <= 7);
  ASSERT((8 * (state.out_next - os->next)) + state.bitcount - os->bitcount ==
         best_cost);
  os->bitbuf = state.bitbuf;
  os->bitcount = state.bitcount;
  os->next = state.out_next;
}

static void deflate_finish_block(struct libdeflate_compressor *compressor,
                                 struct deflate_output_bitstream *os,
                                 const u8 *block_begin, u32 block_length,
                                 const struct deflate_sequence *sequences,
                                 bool is_final_block) {
  compressor->freqs.litlen[DEFLATE_END_OF_BLOCK]++;
  deflate_make_huffman_codes(&compressor->freqs, &compressor->codes);
  deflate_flush_block(compressor, os, block_begin, block_length, sequences,
                      is_final_block);
}

static void init_block_split_stats(struct block_split_stats *stats) {
  int index = 0;

  for (index = 0; index < NUM_OBSERVATION_TYPES; index++) {
    stats->new_observations[index] = 0;
    stats->observations[index] = 0;
  }
  stats->num_new_observations = 0;
  stats->num_observations = 0;
}

static forceinline void observe_literal(struct block_split_stats *stats,
                                        u8 lit) {
  stats->new_observations[(((unsigned)lit >> 5U) & 0x6U) |
                          ((unsigned)lit & 1U)]++;
  stats->num_new_observations++;
}

static forceinline void observe_match(struct block_split_stats *stats,
                                      u32 length) {
  stats->new_observations[NUM_LITERAL_OBSERVATION_TYPES + (length >= 9)]++;
  stats->num_new_observations++;
}

static void merge_new_observations(struct block_split_stats *stats) {
  int index = 0;

  for (index = 0; index < NUM_OBSERVATION_TYPES; index++) {
    stats->observations[index] += stats->new_observations[index];
    stats->new_observations[index] = 0;
  }
  stats->num_observations += stats->num_new_observations;
  stats->num_new_observations = 0;
}

static bool do_end_block_check(struct block_split_stats *stats,
                               u32 block_length) {
  enum {
    SPLIT_DELTA_MULTIPLIER = 200,
    SPLIT_SMALL_BLOCK_LENGTH = 10000,
    SPLIT_SMALL_BLOCK_ITEMS = 8192,
  };
  if (stats->num_observations > 0) {

    u32 total_delta = 0;
    u32 num_items = 0;
    u32 cutoff = 0;
    int index = 0;

    for (index = 0; index < NUM_OBSERVATION_TYPES; index++) {
      u32 expected = stats->observations[index] * stats->num_new_observations;
      u32 actual = stats->new_observations[index] * stats->num_observations;
      u32 delta = (actual > expected) ? actual - expected : expected - actual;

      total_delta += delta;
    }

    num_items = stats->num_observations + stats->num_new_observations;

    cutoff = stats->num_new_observations * SPLIT_DELTA_MULTIPLIER / 512 *
             stats->num_observations;

    if (block_length < SPLIT_SMALL_BLOCK_LENGTH &&
        num_items < SPLIT_SMALL_BLOCK_ITEMS) {
      cutoff += (u64)cutoff * (SPLIT_SMALL_BLOCK_ITEMS - num_items) /
                SPLIT_SMALL_BLOCK_ITEMS;
    }

    if (total_delta + ((block_length / 4096) * stats->num_observations) >=
        cutoff) {
      return true;
    }
  }
  merge_new_observations(stats);
  return false;
}

static forceinline bool
ready_to_check_block(const struct block_split_stats *stats,
                     const u8 *in_block_begin, const u8 *in_next,
                     const u8 *in_end) {
  return (stats->num_new_observations >= NUM_OBSERVATIONS_PER_BLOCK_CHECK &&
          in_next - in_block_begin >= MIN_BLOCK_LENGTH &&
          in_end - in_next >= MIN_BLOCK_LENGTH) != 0;
}

static forceinline bool should_end_block(struct block_split_stats *stats,
                                         const u8 *in_block_begin,
                                         const u8 *in_next, const u8 *in_end) {

  if (!ready_to_check_block(stats, in_block_begin, in_next, in_end)) {
    return false;
  }

  return do_end_block_check(stats, in_next - in_block_begin);
}

static void deflate_begin_sequences(struct libdeflate_compressor *compressor,
                                    struct deflate_sequence *first_seq) {
  deflate_reset_symbol_frequencies(compressor);
  first_seq->litrunlen_and_length = 0;
}

static forceinline void
deflate_choose_literal(struct libdeflate_compressor *compressor,
                       unsigned literal, bool gather_split_stats,
                       struct deflate_sequence *seq) {
  compressor->freqs.litlen[literal]++;

  if (gather_split_stats) {
    observe_literal(&compressor->split_stats, literal);
  }

  STATIC_ASSERT(MAX_BLOCK_LENGTH <= SEQ_LITRUNLEN_MASK);
  seq->litrunlen_and_length++;
}

struct deflate_match {
  u32 length;
  u32 offset;
};

static forceinline void
deflate_choose_match(struct libdeflate_compressor *compressor,
                     struct deflate_match match, bool gather_split_stats,
                     struct deflate_sequence **seq_p) {
  struct deflate_sequence *seq = *seq_p;
  unsigned length_slot = deflate_length_slot[match.length];
  unsigned offset_slot = deflate_get_offset_slot(match.offset);

  compressor->freqs.litlen[DEFLATE_FIRST_LEN_SYM + length_slot]++;
  compressor->freqs.offset[offset_slot]++;
  if (gather_split_stats) {
    observe_match(&compressor->split_stats, match.length);
  }

  seq->litrunlen_and_length |= match.length << SEQ_LENGTH_SHIFT;
  seq->offset = match.offset;
  seq->offset_slot = offset_slot;

  seq++;
  seq->litrunlen_and_length = 0;
  *seq_p = seq;
}

static forceinline void adjust_max_and_nice_len(u32 *max_len, u32 *nice_len,
                                                size_t remaining) {
  if (unlikely(remaining < DEFLATE_MAX_MATCH_LEN)) {
    *max_len = remaining;
    *nice_len = MIN(*nice_len, *max_len);
  }
}

struct match_len_stats {
  u32 num_used_literals;
  u32 max_search_depth;
};

static u32 choose_min_match_len(struct match_len_stats stats) {
  u32 num_used_literals = stats.num_used_literals;
  u32 max_search_depth = stats.max_search_depth;

  static const u8 min_lens[] = {
      9, 9, 9, 9, 9, 9, 8, 8, 7, 7, 6, 6, 6, 6, 6, 6, 5, 5, 5, 5,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
      4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,

  };
  u32 min_len = 0;

  STATIC_ASSERT(DEFLATE_MIN_MATCH_LEN <= 3);
  STATIC_ASSERT(ARRAY_LEN(min_lens) <= DEFLATE_NUM_LITERALS + 1);

  if (num_used_literals >= ARRAY_LEN(min_lens)) {
    return 3;
  }
  min_len = min_lens[num_used_literals];

  if (max_search_depth < 16) {
    if (max_search_depth < 5) {
      min_len = MIN(min_len, 4);
    } else if (max_search_depth < 10) {
      min_len = MIN(min_len, 5);
    } else {
      min_len = MIN(min_len, 7);
    }
  }
  return min_len;
}

struct match_len_input {
  size_t data_len;
  u32 max_search_depth;
};

static u32 calculate_min_match_len(const u8 *data,
                                   struct match_len_input input) {
  size_t data_len = input.data_len;
  u32 max_search_depth = input.max_search_depth;
  u8 used[256] = {0};
  u32 num_used_literals = 0;
  size_t index = 0;

  if (data_len < 512) {
    return DEFLATE_MIN_MATCH_LEN;
  }

  data_len = MIN(data_len, 4096);
  for (index = 0; index < data_len; index++) {
    used[data[index]] = 1;
  }
  for (index = 0; index < 256; index++) {
    num_used_literals += used[index];
  }
  return choose_min_match_len((struct match_len_stats){
      .num_used_literals = num_used_literals,
      .max_search_depth = max_search_depth,
  });
}

static u32 recalculate_min_match_len(const struct deflate_freqs *freqs,
                                     u32 max_search_depth) {
  u32 literal_freq = 0;
  u32 cutoff = 0;
  u32 num_used_literals = 0;
  int index = 0;

  for (index = 0; index < DEFLATE_NUM_LITERALS; index++) {
    literal_freq += freqs->litlen[index];
  }

  cutoff = literal_freq >> 10U;

  for (index = 0; index < DEFLATE_NUM_LITERALS; index++) {
    if (freqs->litlen[index] > cutoff) {
      num_used_literals++;
    }
  }
  return choose_min_match_len((struct match_len_stats){
      .num_used_literals = num_used_literals,
      .max_search_depth = max_search_depth,
  });
}

static forceinline const u8 *choose_max_block_end(const u8 *in_block_begin,
                                                  const u8 *in_end,
                                                  size_t soft_max_len) {
  if (in_end - in_block_begin < soft_max_len + MIN_BLOCK_LENGTH) {
    return in_end;
  }
  return in_block_begin + soft_max_len;
}

static size_t deflate_compress_none(const u8 *in, size_t in_nbytes, u8 *out,
                                    size_t out_nbytes_avail) {
  const u8 *in_next = in;
  const u8 *const in_end = in + in_nbytes;
  u8 *out_next = out;
  u8 *const out_end = out + out_nbytes_avail;

  if (unlikely(in_nbytes == 0)) {
    if (out_nbytes_avail < 5) {
      return 0;
    }

    *out_next++ = 1U | ((unsigned)DEFLATE_BLOCKTYPE_UNCOMPRESSED << 1U);

    put_unaligned_le32((u32)UINT16_MAX << 16U, out_next);
    return 5;
  }

  do {
    u8 bfinal = 0;
    size_t len = UINT16_MAX;

    if (in_end - in_next <= UINT16_MAX) {
      bfinal = 1;
      len = in_end - in_next;
    }
    if (out_end - out_next < 5 + len) {
      return 0;
    }

    *out_next++ =
        (unsigned)bfinal | ((unsigned)DEFLATE_BLOCKTYPE_UNCOMPRESSED << 1U);

    put_unaligned_le16(len, out_next);
    out_next += 2;
    put_unaligned_le16(~len, out_next);
    out_next += 2;
    memcpy(out_next, in_next, len);
    out_next += len;
    in_next += len;
  } while (in_next != in_end);

  return out_next - out;
}

static void
deflate_compress_fastest(struct libdeflate_compressor *restrict compressor,
                         const u8 *in, size_t in_nbytes,
                         struct deflate_output_bitstream *os) {
  const u8 *in_next = in;
  const u8 *in_end = in_next + in_nbytes;
  const u8 *in_cur_base = in_next;
  u32 max_len = DEFLATE_MAX_MATCH_LEN;
  u32 nice_len = MIN(compressor->nice_match_length, max_len);
  u32 next_hash = 0;

  ht_matchfinder_init(&compressor->p.f.ht_mf);

  do {

    const u8 *const in_block_begin = in_next;
    const u8 *const in_max_block_end =
        choose_max_block_end(in_next, in_end, FAST_SOFT_MAX_BLOCK_LENGTH);
    struct deflate_sequence *seq = compressor->p.f.sequences;

    deflate_begin_sequences(compressor, seq);

    do {
      u32 length = 0;
      u32 offset = 0;
      size_t remaining = in_end - in_next;

      if (unlikely(remaining < DEFLATE_MAX_MATCH_LEN)) {
        max_len = remaining;
        if (max_len < HT_MATCHFINDER_REQUIRED_NBYTES) {
          do {
            deflate_choose_literal(compressor, *in_next++, false, seq);
          } while (--max_len);
          break;
        }
        nice_len = MIN(nice_len, max_len);
      }
      length = ht_matchfinder_longest_match(&compressor->p.f.ht_mf,
                                            &in_cur_base, in_next, max_len,
                                            nice_len, &next_hash, &offset);
      if (length) {

        deflate_choose_match(compressor,
                             (struct deflate_match){
                                 .length = length,
                                 .offset = offset,
                             },
                             false, &seq);
        ht_matchfinder_skip_bytes(&compressor->p.f.ht_mf, &in_cur_base,
                                  in_next + 1, in_end, length - 1, &next_hash);
        in_next += length;
      } else {

        deflate_choose_literal(compressor, *in_next++, false, seq);
      }

    } while (in_next < in_max_block_end &&
             seq < &compressor->p.f.sequences[FAST_SEQ_STORE_LENGTH]);

    deflate_finish_block(compressor, os, in_block_begin,
                         in_next - in_block_begin, compressor->p.f.sequences,
                         in_next == in_end);
  } while (in_next != in_end && !os->overflow);
}

static void
deflate_compress_greedy(struct libdeflate_compressor *restrict compressor,
                        const u8 *in, size_t in_nbytes,
                        struct deflate_output_bitstream *os) {
  const u8 *in_next = in;
  const u8 *in_end = in_next + in_nbytes;
  const u8 *in_cur_base = in_next;
  u32 max_len = DEFLATE_MAX_MATCH_LEN;
  u32 nice_len = MIN(compressor->nice_match_length, max_len);
  u32 next_hashes[2] = {0, 0};

  hc_matchfinder_init(&compressor->p.g.hc_mf);

  do {

    const u8 *const in_block_begin = in_next;
    const u8 *const in_max_block_end =
        choose_max_block_end(in_next, in_end, SOFT_MAX_BLOCK_LENGTH);
    struct deflate_sequence *seq = compressor->p.g.sequences;
    u32 min_len = 0;

    init_block_split_stats(&compressor->split_stats);
    deflate_begin_sequences(compressor, seq);
    min_len = calculate_min_match_len(
        in_next, (struct match_len_input){
                     .data_len = (size_t)(in_max_block_end - in_next),
                     .max_search_depth = compressor->max_search_depth,
                 });
    do {
      u32 length = 0;
      u32 offset = 0;

      adjust_max_and_nice_len(&max_len, &nice_len, in_end - in_next);
      length = hc_matchfinder_longest_match(
          &compressor->p.g.hc_mf, &in_cur_base, in_next, min_len - 1, max_len,
          nice_len, compressor->max_search_depth, next_hashes, &offset);

      if (length >= min_len &&
          (length > DEFLATE_MIN_MATCH_LEN || offset <= 4096)) {

        deflate_choose_match(compressor,
                             (struct deflate_match){
                                 .length = length,
                                 .offset = offset,
                             },
                             true, &seq);
        hc_matchfinder_skip_bytes(&compressor->p.g.hc_mf, &in_cur_base,
                                  in_next + 1, in_end, length - 1, next_hashes);
        in_next += length;
      } else {

        deflate_choose_literal(compressor, *in_next++, true, seq);
      }

    } while (in_next < in_max_block_end &&
             seq < &compressor->p.g.sequences[SEQ_STORE_LENGTH] &&
             !should_end_block(&compressor->split_stats, in_block_begin,
                               in_next, in_end));

    deflate_finish_block(compressor, os, in_block_begin,
                         in_next - in_block_begin, compressor->p.g.sequences,
                         in_next == in_end);
  } while (in_next != in_end && !os->overflow);
}

static forceinline void
deflate_compress_lazy_generic(struct libdeflate_compressor *restrict compressor,
                              const u8 *in, size_t in_nbytes,
                              struct deflate_output_bitstream *os, bool lazy2) {
  enum { LAZY_MIN_MATCH_MAX_OFFSET = 8192 };
  const u8 *in_next = in;
  const u8 *in_end = in_next + in_nbytes;
  const u8 *in_cur_base = in_next;
  u32 max_len = DEFLATE_MAX_MATCH_LEN;
  u32 nice_len = MIN(compressor->nice_match_length, max_len);
  u32 next_hashes[2] = {0, 0};

  hc_matchfinder_init(&compressor->p.g.hc_mf);

  do {

    const u8 *const in_block_begin = in_next;
    const u8 *const in_max_block_end =
        choose_max_block_end(in_next, in_end, SOFT_MAX_BLOCK_LENGTH);
    const u8 *next_recalc_min_len = in_next + MIN(in_end - in_next, 10000);
    struct deflate_sequence *seq = compressor->p.g.sequences;
    u32 min_len = 0;

    init_block_split_stats(&compressor->split_stats);
    deflate_begin_sequences(compressor, seq);
    min_len = calculate_min_match_len(
        in_next, (struct match_len_input){
                     .data_len = (size_t)(in_max_block_end - in_next),
                     .max_search_depth = compressor->max_search_depth,
                 });
    do {
      u32 cur_len = 0;
      u32 cur_offset = 0;
      u32 next_len = 0;
      u32 next_offset = 0;

      if (in_next >= next_recalc_min_len) {
        min_len = recalculate_min_match_len(&compressor->freqs,
                                            compressor->max_search_depth);
        next_recalc_min_len +=
            MIN(in_end - next_recalc_min_len, in_next - in_block_begin);
      }

      adjust_max_and_nice_len(&max_len, &nice_len, in_end - in_next);
      cur_len = hc_matchfinder_longest_match(
          &compressor->p.g.hc_mf, &in_cur_base, in_next, min_len - 1, max_len,
          nice_len, compressor->max_search_depth, next_hashes, &cur_offset);
      if (cur_len < min_len || (cur_len == DEFLATE_MIN_MATCH_LEN &&
                                cur_offset > LAZY_MIN_MATCH_MAX_OFFSET)) {

        deflate_choose_literal(compressor, *in_next++, true, seq);
        continue;
      }
      in_next++;

    have_cur_match:

      if (cur_len >= nice_len) {
        deflate_choose_match(compressor,
                             (struct deflate_match){
                                 .length = cur_len,
                                 .offset = cur_offset,
                             },
                             true, &seq);
        hc_matchfinder_skip_bytes(&compressor->p.g.hc_mf, &in_cur_base, in_next,
                                  in_end, cur_len - 1, next_hashes);
        in_next += cur_len - 1;
        continue;
      }

      adjust_max_and_nice_len(&max_len, &nice_len, in_end - in_next);
      next_len = hc_matchfinder_longest_match(
          &compressor->p.g.hc_mf, &in_cur_base, in_next++, cur_len - 1, max_len,
          nice_len, compressor->max_search_depth >> 1U, next_hashes,
          &next_offset);
      if (next_len >= cur_len &&
          (4 * (int)(next_len - cur_len)) +
                  ((int)bsr32(cur_offset) - (int)bsr32(next_offset)) >
              2) {

        deflate_choose_literal(compressor, *(in_next - 2), true, seq);
        cur_len = next_len;
        cur_offset = next_offset;
        goto have_cur_match;
      }

      if (lazy2) {

        adjust_max_and_nice_len(&max_len, &nice_len, in_end - in_next);
        next_len = hc_matchfinder_longest_match(
            &compressor->p.g.hc_mf, &in_cur_base, in_next++, cur_len - 1,
            max_len, nice_len, compressor->max_search_depth >> 2U, next_hashes,
            &next_offset);
        if (next_len >= cur_len &&
            (4 * (int)(next_len - cur_len)) +
                    ((int)bsr32(cur_offset) - (int)bsr32(next_offset)) >
                6) {

          deflate_choose_literal(compressor, *(in_next - 3), true, seq);
          deflate_choose_literal(compressor, *(in_next - 2), true, seq);
          cur_len = next_len;
          cur_offset = next_offset;
          goto have_cur_match;
        }

        deflate_choose_match(compressor,
                             (struct deflate_match){
                                 .length = cur_len,
                                 .offset = cur_offset,
                             },
                             true, &seq);
        if (cur_len > 3) {
          hc_matchfinder_skip_bytes(&compressor->p.g.hc_mf, &in_cur_base,
                                    in_next, in_end, cur_len - 3, next_hashes);
          in_next += cur_len - 3;
        }
      } else {

        deflate_choose_match(compressor,
                             (struct deflate_match){
                                 .length = cur_len,
                                 .offset = cur_offset,
                             },
                             true, &seq);
        hc_matchfinder_skip_bytes(&compressor->p.g.hc_mf, &in_cur_base, in_next,
                                  in_end, cur_len - 2, next_hashes);
        in_next += cur_len - 2;
      }

    } while (in_next < in_max_block_end &&
             seq < &compressor->p.g.sequences[SEQ_STORE_LENGTH] &&
             !should_end_block(&compressor->split_stats, in_block_begin,
                               in_next, in_end));

    deflate_finish_block(compressor, os, in_block_begin,
                         in_next - in_block_begin, compressor->p.g.sequences,
                         in_next == in_end);
  } while (in_next != in_end && !os->overflow);
}

static void
deflate_compress_lazy(struct libdeflate_compressor *restrict compressor,
                      const u8 *in, size_t in_nbytes,
                      struct deflate_output_bitstream *os) {
  deflate_compress_lazy_generic(compressor, in, in_nbytes, os, false);
}

static void
deflate_compress_lazy2(struct libdeflate_compressor *restrict compressor,
                       const u8 *in, size_t in_nbytes,
                       struct deflate_output_bitstream *os) {
  deflate_compress_lazy_generic(compressor, in, in_nbytes, os, true);
}

LIBDEFLATEAPI struct libdeflate_compressor *
libdeflate_alloc_compressor(int compression_level) {
  enum {
    PASSTHROUGH_SIZE_BASE = 55,
    LEVEL_6_NICE_LENGTH = 65,
    LEVEL_7_SEARCH_DEPTH = 100,
    LEVEL_7_NICE_LENGTH = 130,
    LEVEL_8_SEARCH_DEPTH = 300,
    LEVEL_9_SEARCH_DEPTH = 600,
  };
  struct libdeflate_compressor *compressor = 0;
  size_t size = offsetof(struct libdeflate_compressor, p);

  check_buildtime_parameters();

  /* SPRING2 only uses levels 1-9. */
  if (compression_level < 1 || compression_level > 9) {
    return 0;
  }

  if (compression_level >= 2) {
    size += sizeof(compressor->p.g);
  } else {
    size += sizeof(compressor->p.f);
  }

  compressor = libdeflate_aligned_malloc(MATCHFINDER_MEM_ALIGNMENT, size);
  if (!compressor) {
    return 0;
  }

  compressor->compression_level = compression_level;

  compressor->max_passthrough_size =
      PASSTHROUGH_SIZE_BASE - (compression_level * 4);

  switch (compression_level) {
  case 1:
    compressor->impl = deflate_compress_fastest;

    compressor->nice_match_length = 32;
    break;
  case 2:
    compressor->impl = deflate_compress_greedy;
    compressor->max_search_depth = 6;
    compressor->nice_match_length = 10;
    break;
  case 3:
    compressor->impl = deflate_compress_greedy;
    compressor->max_search_depth = 12;
    compressor->nice_match_length = 14;
    break;
  case 4:
    compressor->impl = deflate_compress_greedy;
    compressor->max_search_depth = 16;
    compressor->nice_match_length = 30;
    break;
  case 5:
    compressor->impl = deflate_compress_lazy;
    compressor->max_search_depth = 16;
    compressor->nice_match_length = 30;
    break;
  case 6:
    compressor->impl = deflate_compress_lazy;
    compressor->max_search_depth = 35;
    compressor->nice_match_length = LEVEL_6_NICE_LENGTH;
    break;
  case 7:
    compressor->impl = deflate_compress_lazy;
    compressor->max_search_depth = LEVEL_7_SEARCH_DEPTH;
    compressor->nice_match_length = LEVEL_7_NICE_LENGTH;
    break;
  case 8:
    compressor->impl = deflate_compress_lazy2;
    compressor->max_search_depth = LEVEL_8_SEARCH_DEPTH;
    compressor->nice_match_length = DEFLATE_MAX_MATCH_LEN;
    break;
  case 9:
  default:
    compressor->impl = deflate_compress_lazy2;
    compressor->max_search_depth = LEVEL_9_SEARCH_DEPTH;
    compressor->nice_match_length = DEFLATE_MAX_MATCH_LEN;
    break;
  }

  deflate_init_static_codes(compressor);

  return compressor;
}

LIBDEFLATEAPI size_t libdeflate_deflate_compress(
    struct libdeflate_compressor *compressor, const void *in, size_t in_nbytes,
    void *out, size_t out_nbytes_avail) {
  struct deflate_output_bitstream os;

  if (unlikely(in_nbytes <= compressor->max_passthrough_size)) {
    return deflate_compress_none(in, in_nbytes, out, out_nbytes_avail);
  }

  os.bitbuf = 0;
  os.bitcount = 0;
  os.next = out;
  os.end = os.next + out_nbytes_avail;
  os.overflow = false;

  (*compressor->impl)(compressor, in, in_nbytes, &os);

  if (os.overflow) {
    return 0;
  }

  ASSERT(os.bitcount <= 7);
  if (os.bitcount) {
    ASSERT(os.next < os.end);
    *os.next++ = os.bitbuf;
  }

  return os.next - (u8 *)out;
}

LIBDEFLATEAPI void
libdeflate_free_compressor(struct libdeflate_compressor *compressor) {
  if (compressor) {
    libdeflate_aligned_free(compressor);
  }
}

unsigned int
libdeflate_get_compression_level(struct libdeflate_compressor *compressor) {
  return compressor->compression_level;
}

size_t
libdeflate_deflate_compress_bound(struct libdeflate_compressor *compressor,
                                  size_t in_nbytes) {
  size_t max_blocks = 0;

  (void)compressor;
  STATIC_ASSERT(2 * MIN_BLOCK_LENGTH <= UINT16_MAX);
  max_blocks = MAX(DIV_ROUND_UP(in_nbytes, MIN_BLOCK_LENGTH), 1);

  return (5 * max_blocks) + in_nbytes;
}

/* End deflate_compress.c */

/* Begin crc32.c */
/*
 * crc32.c - CRC-32 checksum algorithm for the gzip format
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */


/* Begin crc32_tables.h */


#ifndef LIB_CRC32_TABLES_H
#define LIB_CRC32_TABLES_H

#include "libdeflate_crc_tables.inc"

#endif

/* End crc32_tables.h */

#include "libdeflate.h"

#include <stddef.h>
#include <stdint.h>

static u32 MAYBE_UNUSED crc32_slice8(u32 crc, const u8 *data, size_t len) {
  enum {
    SLICE8_TABLE_3 = 0x300,
    SLICE8_TABLE_5 = 0x500,
    SLICE8_TABLE_6 = 0x600,
    SLICE8_TABLE_7 = 0x700,
  };
  const u8 *const end = data + len;
  const u8 *end64 = data;

  for (; ((uintptr_t)data & 7U) && data != end; data++) {
    crc = (crc >> 8U) ^ crc32_slice8_table[(u32)(u8)crc ^ (u32)*data];
  }

  end64 = data + ((size_t)(end - data) & ~(size_t)7);
  for (; data != end64; data += 8) {
    u32 v1 = le32_bswap(*(const u32 *)(data + 0));
    u32 v2 = le32_bswap(*(const u32 *)(data + 4));

    crc = crc32_slice8_table[SLICE8_TABLE_7 + (u8)((crc ^ v1) >> 0U)] ^
          crc32_slice8_table[SLICE8_TABLE_6 + (u8)((crc ^ v1) >> 8U)] ^
          crc32_slice8_table[SLICE8_TABLE_5 + (u8)((crc ^ v1) >> 16U)] ^
          crc32_slice8_table[0x400 + (u8)((crc ^ v1) >> 24U)] ^
          crc32_slice8_table[SLICE8_TABLE_3 + (u8)(v2 >> 0U)] ^
          crc32_slice8_table[0x200 + (u8)(v2 >> 8U)] ^
          crc32_slice8_table[0x100 + (u8)(v2 >> 16U)] ^
          crc32_slice8_table[0x000 + (u8)(v2 >> 24U)];
  }

  for (; data != end; data++) {
    crc = (crc >> 8U) ^ crc32_slice8_table[(u32)(u8)crc ^ (u32)*data];
  }

  return crc;
}

static forceinline u32 MAYBE_UNUSED crc32_slice1(u32 crc, const u8 *data,
                                                 size_t len) {
  size_t index = 0;

  for (index = 0; index < len; index++) {
    crc = (crc >> 8U) ^ crc32_slice1_table[(u32)(u8)crc ^ (u32)data[index]];
  }
  return crc;
}

#undef DEFAULT_IMPL
#undef arch_select_crc32_func
#ifndef CRC32_FUNC_T_DEFINED
#define CRC32_FUNC_T_DEFINED
typedef u32 (*crc32_func_t)(u32 crc, const u8 *data, size_t len);
#endif
#if defined(ARCH_ARM32) || defined(ARCH_ARM64)

/* Begin crc32_impl_arm.h */
/*
 * arm/crc32_impl.h - ARM implementations of the gzip CRC-32 algorithm
 *
 * Copyright 2022 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_ARM_CRC32_IMPL_H
#define LIB_ARM_CRC32_IMPL_H

#if defined(__arm__) || defined(__aarch64__)




#ifndef CRC32_FUNC_T_DEFINED
#define CRC32_FUNC_T_DEFINED
typedef u32 (*crc32_func_t)(u32 crc, const u8 *p, size_t len);
#endif

#if defined(HAVE_CRC32_INTRIN) && HAVE_CRC32_INTRIN

#ifdef __clang__
#define ATTRIBUTES _target_attribute("crc")
#else
#define ATTRIBUTES _target_attribute("+crc")
#endif

static forceinline ATTRIBUTES u32 combine_crcs_slow(u32 crc0, u32 crc1,
                                                    u32 crc2, u32 crc3) {
  u64 res0 = 0, res1 = 0, res2 = 0;
  int i;

  for (i = 0; i < 32; i++) {
    if (CRC32_FIXED_CHUNK_MULT_3 & (1U << i))
      res0 ^= (u64)crc0 << i;
    if (CRC32_FIXED_CHUNK_MULT_2 & (1U << i))
      res1 ^= (u64)crc1 << i;
    if (CRC32_FIXED_CHUNK_MULT_1 & (1U << i))
      res2 ^= (u64)crc2 << i;
  }

  return __crc32d(0, res0 ^ res1 ^ res2) ^ crc3;
}

#define crc32_arm_crc crc32_arm_crc
static ATTRIBUTES u32 crc32_arm_crc(u32 crc, const u8 *p, size_t len) {
  if (len >= 64) {
    const size_t align = -(uintptr_t)p & 7;

    if (align) {
      if (align & 1)
        crc = __crc32b(crc, *p++);
      if (align & 2) {
        crc = __crc32h(crc, le16_bswap(*(u16 *)p));
        p += 2;
      }
      if (align & 4) {
        crc = __crc32w(crc, le32_bswap(*(u32 *)p));
        p += 4;
      }
      len -= align;
    }

    while (len >= CRC32_NUM_CHUNKS * CRC32_FIXED_CHUNK_LEN) {
      const u64 *wp0 = (const u64 *)p;
      const u64 *const wp0_end = (const u64 *)(p + CRC32_FIXED_CHUNK_LEN);
      u32 crc1 = 0, crc2 = 0, crc3 = 0;

      STATIC_ASSERT(CRC32_NUM_CHUNKS == 4);
      STATIC_ASSERT(CRC32_FIXED_CHUNK_LEN % (4 * 8) == 0);
      do {
        prefetchr(&wp0[64 + 0 * CRC32_FIXED_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 1 * CRC32_FIXED_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 2 * CRC32_FIXED_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 3 * CRC32_FIXED_CHUNK_LEN / 8]);
        crc = __crc32d(crc, le64_bswap(wp0[0 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1, le64_bswap(wp0[1 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2, le64_bswap(wp0[2 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3, le64_bswap(wp0[3 * CRC32_FIXED_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc, le64_bswap(wp0[0 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1, le64_bswap(wp0[1 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2, le64_bswap(wp0[2 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3, le64_bswap(wp0[3 * CRC32_FIXED_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc, le64_bswap(wp0[0 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1, le64_bswap(wp0[1 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2, le64_bswap(wp0[2 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3, le64_bswap(wp0[3 * CRC32_FIXED_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc, le64_bswap(wp0[0 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1, le64_bswap(wp0[1 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2, le64_bswap(wp0[2 * CRC32_FIXED_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3, le64_bswap(wp0[3 * CRC32_FIXED_CHUNK_LEN / 8]));
        wp0++;
      } while (wp0 != wp0_end);
      crc = combine_crcs_slow(crc, crc1, crc2, crc3);
      p += CRC32_NUM_CHUNKS * CRC32_FIXED_CHUNK_LEN;
      len -= CRC32_NUM_CHUNKS * CRC32_FIXED_CHUNK_LEN;
    }

    while (len >= 64) {
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 0)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 8)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 16)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 24)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 32)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 40)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 48)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 56)));
      p += 64;
      len -= 64;
    }
  }
  if (len & 32) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    crc = __crc32d(crc, get_unaligned_le64(p + 16));
    crc = __crc32d(crc, get_unaligned_le64(p + 24));
    p += 32;
  }
  if (len & 16) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    p += 16;
  }
  if (len & 8) {
    crc = __crc32d(crc, get_unaligned_le64(p));
    p += 8;
  }
  if (len & 4) {
    crc = __crc32w(crc, get_unaligned_le32(p));
    p += 4;
  }
  if (len & 2) {
    crc = __crc32h(crc, get_unaligned_le16(p));
    p += 2;
  }
  if (len & 1)
    crc = __crc32b(crc, *p);
  return crc;
}
#undef ATTRIBUTES
#endif

#if (defined(HAVE_CRC32_INTRIN) && HAVE_CRC32_INTRIN) &&                       \
    (defined(HAVE_PMULL_INTRIN) && HAVE_PMULL_INTRIN)

#ifdef __clang__
#define ATTRIBUTES _target_attribute("crc,aes")
#else
#define ATTRIBUTES _target_attribute("+crc,+crypto")
#endif

static forceinline ATTRIBUTES u64 clmul_u32(u32 a, u32 b) {
  uint64x2_t res =
      vreinterpretq_u64_p128(compat_vmull_p64((poly64_t)a, (poly64_t)b));

  return vgetq_lane_u64(res, 0);
}

static forceinline ATTRIBUTES u32 combine_crcs_fast(u32 crc0, u32 crc1,
                                                    u32 crc2, u32 crc3,
                                                    size_t i) {
  u64 res0 = clmul_u32(crc0, crc32_mults_for_chunklen[i][0]);
  u64 res1 = clmul_u32(crc1, crc32_mults_for_chunklen[i][1]);
  u64 res2 = clmul_u32(crc2, crc32_mults_for_chunklen[i][2]);

  return __crc32d(0, res0 ^ res1 ^ res2) ^ crc3;
}

#define crc32_arm_crc_pmullcombine crc32_arm_crc_pmullcombine
static ATTRIBUTES u32 crc32_arm_crc_pmullcombine(u32 crc, const u8 *p,
                                                 size_t len) {
  const size_t align = -(uintptr_t)p & 7;

  if (len >= align + CRC32_NUM_CHUNKS * CRC32_MIN_VARIABLE_CHUNK_LEN) {

    if (align) {
      if (align & 1)
        crc = __crc32b(crc, *p++);
      if (align & 2) {
        crc = __crc32h(crc, le16_bswap(*(u16 *)p));
        p += 2;
      }
      if (align & 4) {
        crc = __crc32w(crc, le32_bswap(*(u32 *)p));
        p += 4;
      }
      len -= align;
    }

    while (len >= CRC32_NUM_CHUNKS * CRC32_MAX_VARIABLE_CHUNK_LEN) {
      const u64 *wp0 = (const u64 *)p;
      const u64 *const wp0_end =
          (const u64 *)(p + CRC32_MAX_VARIABLE_CHUNK_LEN);
      u32 crc1 = 0, crc2 = 0, crc3 = 0;

      STATIC_ASSERT(CRC32_NUM_CHUNKS == 4);
      STATIC_ASSERT(CRC32_MAX_VARIABLE_CHUNK_LEN % (4 * 8) == 0);
      do {
        prefetchr(&wp0[64 + 0 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 1 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 2 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]);
        prefetchr(&wp0[64 + 3 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]);
        crc = __crc32d(crc,
                       le64_bswap(wp0[0 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1,
                        le64_bswap(wp0[1 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2,
                        le64_bswap(wp0[2 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3,
                        le64_bswap(wp0[3 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc,
                       le64_bswap(wp0[0 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1,
                        le64_bswap(wp0[1 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2,
                        le64_bswap(wp0[2 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3,
                        le64_bswap(wp0[3 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc,
                       le64_bswap(wp0[0 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1,
                        le64_bswap(wp0[1 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2,
                        le64_bswap(wp0[2 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3,
                        le64_bswap(wp0[3 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        wp0++;
        crc = __crc32d(crc,
                       le64_bswap(wp0[0 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc1 = __crc32d(crc1,
                        le64_bswap(wp0[1 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc2 = __crc32d(crc2,
                        le64_bswap(wp0[2 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        crc3 = __crc32d(crc3,
                        le64_bswap(wp0[3 * CRC32_MAX_VARIABLE_CHUNK_LEN / 8]));
        wp0++;
      } while (wp0 != wp0_end);
      crc = combine_crcs_fast(crc, crc1, crc2, crc3,
                              ARRAY_LEN(crc32_mults_for_chunklen) - 1);
      p += CRC32_NUM_CHUNKS * CRC32_MAX_VARIABLE_CHUNK_LEN;
      len -= CRC32_NUM_CHUNKS * CRC32_MAX_VARIABLE_CHUNK_LEN;
    }

    if (len >= CRC32_NUM_CHUNKS * CRC32_MIN_VARIABLE_CHUNK_LEN) {
      const size_t i = len / (CRC32_NUM_CHUNKS * CRC32_MIN_VARIABLE_CHUNK_LEN);
      const size_t chunk_len = i * CRC32_MIN_VARIABLE_CHUNK_LEN;
      const u64 *wp0 = (const u64 *)(p + 0 * chunk_len);
      const u64 *wp1 = (const u64 *)(p + 1 * chunk_len);
      const u64 *wp2 = (const u64 *)(p + 2 * chunk_len);
      const u64 *wp3 = (const u64 *)(p + 3 * chunk_len);
      const u64 *const wp0_end = wp1;
      u32 crc1 = 0, crc2 = 0, crc3 = 0;

      STATIC_ASSERT(CRC32_NUM_CHUNKS == 4);
      STATIC_ASSERT(CRC32_MIN_VARIABLE_CHUNK_LEN % (4 * 8) == 0);
      do {
        prefetchr(wp0 + 64);
        prefetchr(wp1 + 64);
        prefetchr(wp2 + 64);
        prefetchr(wp3 + 64);
        crc = __crc32d(crc, le64_bswap(*wp0++));
        crc1 = __crc32d(crc1, le64_bswap(*wp1++));
        crc2 = __crc32d(crc2, le64_bswap(*wp2++));
        crc3 = __crc32d(crc3, le64_bswap(*wp3++));
        crc = __crc32d(crc, le64_bswap(*wp0++));
        crc1 = __crc32d(crc1, le64_bswap(*wp1++));
        crc2 = __crc32d(crc2, le64_bswap(*wp2++));
        crc3 = __crc32d(crc3, le64_bswap(*wp3++));
        crc = __crc32d(crc, le64_bswap(*wp0++));
        crc1 = __crc32d(crc1, le64_bswap(*wp1++));
        crc2 = __crc32d(crc2, le64_bswap(*wp2++));
        crc3 = __crc32d(crc3, le64_bswap(*wp3++));
        crc = __crc32d(crc, le64_bswap(*wp0++));
        crc1 = __crc32d(crc1, le64_bswap(*wp1++));
        crc2 = __crc32d(crc2, le64_bswap(*wp2++));
        crc3 = __crc32d(crc3, le64_bswap(*wp3++));
      } while (wp0 != wp0_end);
      crc = combine_crcs_fast(crc, crc1, crc2, crc3, i);
      p += CRC32_NUM_CHUNKS * chunk_len;
      len -= CRC32_NUM_CHUNKS * chunk_len;
    }

    while (len >= 32) {
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 0)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 8)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 16)));
      crc = __crc32d(crc, le64_bswap(*(u64 *)(p + 24)));
      p += 32;
      len -= 32;
    }
  } else {
    while (len >= 32) {
      crc = __crc32d(crc, get_unaligned_le64(p + 0));
      crc = __crc32d(crc, get_unaligned_le64(p + 8));
      crc = __crc32d(crc, get_unaligned_le64(p + 16));
      crc = __crc32d(crc, get_unaligned_le64(p + 24));
      p += 32;
      len -= 32;
    }
  }
  if (len & 16) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    p += 16;
  }
  if (len & 8) {
    crc = __crc32d(crc, get_unaligned_le64(p));
    p += 8;
  }
  if (len & 4) {
    crc = __crc32w(crc, get_unaligned_le32(p));
    p += 4;
  }
  if (len & 2) {
    crc = __crc32h(crc, get_unaligned_le16(p));
    p += 2;
  }
  if (len & 1)
    crc = __crc32b(crc, *p);
  return crc;
}
#undef ATTRIBUTES
#endif

#if defined(HAVE_PMULL_INTRIN) && HAVE_PMULL_INTRIN

#ifndef CONCAT_IMPL
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif
#define crc32_arm_pmullx4 crc32_arm_pmullx4
#define SUFFIX _pmullx4
#ifdef __clang__

#define ATTRIBUTES _target_attribute("aes")
#else

#define ATTRIBUTES _target_attribute("+crypto")
#endif
#define ENABLE_EOR3 0

/* Begin crc32_pmull_helpers.h */
#if defined(__arm__) || defined(__aarch64__)

#ifndef SUFFIX
#define SUFFIX _pmull_dummy
#define ATTRIBUTES
#define ENABLE_EOR3 0
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif

#undef u32_to_bytevec
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(u32_to_bytevec)(u32 a) {
  return vreinterpretq_u8_u32(vsetq_lane_u32(a, vdupq_n_u32(0), 0));
}
#define u32_to_bytevec ADD_SUFFIX(u32_to_bytevec)

#undef load_multipliers
static forceinline
    ATTRIBUTES poly64x2_t ADD_SUFFIX(load_multipliers)(const u64 p[2]) {
  return vreinterpretq_p64_u64(vld1q_u64(p));
}
#define load_multipliers ADD_SUFFIX(load_multipliers)

#undef clmul_low
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_low)(uint8x16_t a,
                                                               poly64x2_t b) {
  return vreinterpretq_u8_p128(compat_vmull_p64(
      vgetq_lane_p64(vreinterpretq_p64_u8(a), 0), vgetq_lane_p64(b, 0)));
}
#define clmul_low ADD_SUFFIX(clmul_low)

#undef clmul_high
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_high)(uint8x16_t a,
                                                                poly64x2_t b) {
#ifdef __clang__

  uint8x16_t res;

  __asm__("pmull2 %0.1q, %1.2d, %2.2d" : "=w"(res) : "w"(a), "w"(b));
  return res;
#else
  return vreinterpretq_u8_p128(vmull_high_p64(vreinterpretq_p64_u8(a), b));
#endif
}
#define clmul_high ADD_SUFFIX(clmul_high)

#undef eor3
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(eor3)(uint8x16_t a,
                                                          uint8x16_t b,
                                                          uint8x16_t c) {
#if defined(ENABLE_EOR3) && ENABLE_EOR3

  return veor3q_u8(a, b, c);
#else
  return veorq_u8(veorq_u8(a, b), c);
#endif
}
#define eor3 ADD_SUFFIX(eor3)

#undef fold_vec
static forceinline ATTRIBUTES uint8x16_t
ADD_SUFFIX(fold_vec)(uint8x16_t src, uint8x16_t dst, poly64x2_t multipliers) {
  uint8x16_t a = clmul_low(src, multipliers);
  uint8x16_t b = clmul_high(src, multipliers);

  return eor3(a, b, dst);
}
#define fold_vec ADD_SUFFIX(fold_vec)

#undef fold_partial_vec
static forceinline ATTRIBUTES MAYBE_UNUSED uint8x16_t
ADD_SUFFIX(fold_partial_vec)(uint8x16_t v, const u8 *p, size_t len,
                             poly64x2_t multipliers_1) {

  static const u8 shift_tab[48] = {
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
      0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
  };
  const uint8x16_t lshift = vld1q_u8(&shift_tab[len]);
  const uint8x16_t rshift = vld1q_u8(&shift_tab[len + 16]);
  uint8x16_t x0, x1, bsl_mask;

  x0 = vqtbl1q_u8(v, lshift);

  bsl_mask = vreinterpretq_u8_s8(vshrq_n_s8(vreinterpretq_s8_u8(rshift), 7));

  x1 = vbslq_u8(bsl_mask, vld1q_u8(p + len - 16), vqtbl1q_u8(v, rshift));

  return fold_vec(x0, x1, multipliers_1);
}
#define fold_partial_vec ADD_SUFFIX(fold_partial_vec)
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pmull_helpers.h */

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#define u32_to_bytevec ADD_SUFFIX(u32_to_bytevec)
#define load_multipliers ADD_SUFFIX(load_multipliers)
#define clmul_low ADD_SUFFIX(clmul_low)
#define fold_vec ADD_SUFFIX(fold_vec)
#define fold_partial_vec ADD_SUFFIX(fold_partial_vec)

static ATTRIBUTES u32 crc32_arm_pmullx4(u32 crc, const u8 *p, size_t len) {
  static const u64 _aligned_attribute(16) mults[3][2] = {
      {CRC32_X159_MODG, CRC32_X95_MODG},
      {CRC32_X543_MODG, CRC32_X479_MODG},
      {CRC32_X287_MODG, CRC32_X223_MODG},
  };
  static const u64 _aligned_attribute(16) barrett_consts[3][2] = {
      {
          CRC32_X95_MODG,
      },
      {
          CRC32_BARRETT_CONSTANT_1,
      },
      {
          CRC32_BARRETT_CONSTANT_2,
      },
  };
  const poly64x2_t multipliers_1 = load_multipliers(mults[0]);
  uint8x16_t v0, v1, v2, v3;

  if (len < 64 + 15) {
    if (len < 16)
      return crc32_slice1(crc, p, len);
    v0 = veorq_u8(vld1q_u8(p), u32_to_bytevec(crc));
    p += 16;
    len -= 16;
    while (len >= 16) {
      v0 = fold_vec(v0, vld1q_u8(p), multipliers_1);
      p += 16;
      len -= 16;
    }
  } else {
    const poly64x2_t multipliers_4 = load_multipliers(mults[1]);
    const poly64x2_t multipliers_2 = load_multipliers(mults[2]);
    const size_t align = -(uintptr_t)p & 15;
    const uint8x16_t *vp;

    v0 = veorq_u8(vld1q_u8(p), u32_to_bytevec(crc));
    p += 16;

    if (align) {
      v0 = fold_partial_vec(v0, p, align, multipliers_1);
      p += align;
      len -= align;
    }
    vp = (const uint8x16_t *)p;
    v1 = *vp++;
    v2 = *vp++;
    v3 = *vp++;
    while (len >= 64 + 64) {
      v0 = fold_vec(v0, *vp++, multipliers_4);
      v1 = fold_vec(v1, *vp++, multipliers_4);
      v2 = fold_vec(v2, *vp++, multipliers_4);
      v3 = fold_vec(v3, *vp++, multipliers_4);
      len -= 64;
    }
    v0 = fold_vec(v0, v2, multipliers_2);
    v1 = fold_vec(v1, v3, multipliers_2);
    if (len & 32) {
      v0 = fold_vec(v0, *vp++, multipliers_2);
      v1 = fold_vec(v1, *vp++, multipliers_2);
    }
    v0 = fold_vec(v0, v1, multipliers_1);
    if (len & 16)
      v0 = fold_vec(v0, *vp++, multipliers_1);
    p = (const u8 *)vp;
    len &= 15;
  }

  if (len)
    v0 = fold_partial_vec(v0, p, len, multipliers_1);

  v0 = veorq_u8(clmul_low(v0, load_multipliers(barrett_consts[0])),
                vextq_u8(v0, vdupq_n_u8(0), 8));
  v1 = clmul_low(v0, load_multipliers(barrett_consts[1]));
  v1 = clmul_low(v1, load_multipliers(barrett_consts[2]));
  v0 = veorq_u8(v0, v1);
  return vgetq_lane_u32(vreinterpretq_u32_u8(v0), 2);
}
#undef SUFFIX
#undef ATTRIBUTES
#undef ENABLE_EOR3
#endif

#if (defined(HAVE_PMULL_INTRIN) && HAVE_PMULL_INTRIN) &&                       \
    (defined(HAVE_CRC32_INTRIN) && HAVE_CRC32_INTRIN)

#define crc32_arm_pmullx12_crc crc32_arm_pmullx12_crc
#define SUFFIX _pmullx12_crc
#ifdef __clang__
#define ATTRIBUTES _target_attribute("aes,crc")
#else
#define ATTRIBUTES _target_attribute("+crypto,+crc")
#endif
#define ENABLE_EOR3 0

/* Begin crc32_pmull_wide.h */
#if defined(__arm__) || defined(__aarch64__)

#ifndef SUFFIX
#define SUFFIX _pmull_wide_dummy
#define ATTRIBUTES
#endif

#ifndef CONCAT_IMPL
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif

/* Begin crc32_pmull_helpers.h */
#if defined(__arm__) || defined(__aarch64__)

#ifndef SUFFIX
#define SUFFIX _pmull_dummy
#define ATTRIBUTES
#define ENABLE_EOR3 0
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif

#undef u32_to_bytevec
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(u32_to_bytevec)(u32 a) {
  return vreinterpretq_u8_u32(vsetq_lane_u32(a, vdupq_n_u32(0), 0));
}
#define u32_to_bytevec ADD_SUFFIX(u32_to_bytevec)

#undef load_multipliers
static forceinline
    ATTRIBUTES poly64x2_t ADD_SUFFIX(load_multipliers)(const u64 p[2]) {
  return vreinterpretq_p64_u64(vld1q_u64(p));
}
#define load_multipliers ADD_SUFFIX(load_multipliers)

#undef clmul_low
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_low)(uint8x16_t a,
                                                               poly64x2_t b) {
  return vreinterpretq_u8_p128(compat_vmull_p64(
      vgetq_lane_p64(vreinterpretq_p64_u8(a), 0), vgetq_lane_p64(b, 0)));
}
#define clmul_low ADD_SUFFIX(clmul_low)

#undef clmul_high
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_high)(uint8x16_t a,
                                                                poly64x2_t b) {
#ifdef __clang__

  uint8x16_t res;

  __asm__("pmull2 %0.1q, %1.2d, %2.2d" : "=w"(res) : "w"(a), "w"(b));
  return res;
#else
  return vreinterpretq_u8_p128(vmull_high_p64(vreinterpretq_p64_u8(a), b));
#endif
}
#define clmul_high ADD_SUFFIX(clmul_high)

#undef eor3
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(eor3)(uint8x16_t a,
                                                          uint8x16_t b,
                                                          uint8x16_t c) {
#if defined(ENABLE_EOR3) && ENABLE_EOR3

  return veor3q_u8(a, b, c);
#else
  return veorq_u8(veorq_u8(a, b), c);
#endif
}
#define eor3 ADD_SUFFIX(eor3)

#undef fold_vec
static forceinline ATTRIBUTES uint8x16_t
ADD_SUFFIX(fold_vec)(uint8x16_t src, uint8x16_t dst, poly64x2_t multipliers) {
  uint8x16_t a = clmul_low(src, multipliers);
  uint8x16_t b = clmul_high(src, multipliers);

  return eor3(a, b, dst);
}
#define fold_vec ADD_SUFFIX(fold_vec)

#undef fold_partial_vec
static forceinline ATTRIBUTES MAYBE_UNUSED uint8x16_t
ADD_SUFFIX(fold_partial_vec)(uint8x16_t v, const u8 *p, size_t len,
                             poly64x2_t multipliers_1) {

  static const u8 shift_tab[48] = {
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
      0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
  };
  const uint8x16_t lshift = vld1q_u8(&shift_tab[len]);
  const uint8x16_t rshift = vld1q_u8(&shift_tab[len + 16]);
  uint8x16_t x0, x1, bsl_mask;

  x0 = vqtbl1q_u8(v, lshift);

  bsl_mask = vreinterpretq_u8_s8(vshrq_n_s8(vreinterpretq_s8_u8(rshift), 7));

  x1 = vbslq_u8(bsl_mask, vld1q_u8(p + len - 16), vqtbl1q_u8(v, rshift));

  return fold_vec(x0, x1, multipliers_1);
}
#define fold_partial_vec ADD_SUFFIX(fold_partial_vec)
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pmull_helpers.h */

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

static ATTRIBUTES u32 ADD_SUFFIX(crc32_arm)(u32 crc, const u8 *p, size_t len) {
  uint8x16_t v0, v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11;

  if (len < 3 * 192) {
    static const u64 _aligned_attribute(16) mults[3][2] = {
        {CRC32_X543_MODG, CRC32_X479_MODG},
        {CRC32_X287_MODG, CRC32_X223_MODG},
        {CRC32_X159_MODG, CRC32_X95_MODG},
    };
    poly64x2_t multipliers_4, multipliers_2, multipliers_1;

    if (len < 64)
      goto tail;
    multipliers_4 = load_multipliers(mults[0]);
    multipliers_2 = load_multipliers(mults[1]);
    multipliers_1 = load_multipliers(mults[2]);

    v0 = veorq_u8(vld1q_u8(p + 0), u32_to_bytevec(crc));
    v1 = vld1q_u8(p + 16);
    v2 = vld1q_u8(p + 32);
    v3 = vld1q_u8(p + 48);
    p += 64;
    len -= 64;
    while (len >= 64) {
      v0 = fold_vec(v0, vld1q_u8(p + 0), multipliers_4);
      v1 = fold_vec(v1, vld1q_u8(p + 16), multipliers_4);
      v2 = fold_vec(v2, vld1q_u8(p + 32), multipliers_4);
      v3 = fold_vec(v3, vld1q_u8(p + 48), multipliers_4);
      p += 64;
      len -= 64;
    }
    v0 = fold_vec(v0, v2, multipliers_2);
    v1 = fold_vec(v1, v3, multipliers_2);
    if (len >= 32) {
      v0 = fold_vec(v0, vld1q_u8(p + 0), multipliers_2);
      v1 = fold_vec(v1, vld1q_u8(p + 16), multipliers_2);
      p += 32;
      len -= 32;
    }
    v0 = fold_vec(v0, v1, multipliers_1);
  } else {
    static const u64 _aligned_attribute(16) mults[4][2] = {
        {CRC32_X1567_MODG, CRC32_X1503_MODG},
        {CRC32_X799_MODG, CRC32_X735_MODG},
        {CRC32_X415_MODG, CRC32_X351_MODG},
        {CRC32_X159_MODG, CRC32_X95_MODG},
    };
    const poly64x2_t multipliers_12 = load_multipliers(mults[0]);
    const poly64x2_t multipliers_6 = load_multipliers(mults[1]);
    const poly64x2_t multipliers_3 = load_multipliers(mults[2]);
    const poly64x2_t multipliers_1 = load_multipliers(mults[3]);
    const size_t align = -(uintptr_t)p & 15;
    const uint8x16_t *vp;

    if (align) {
      if (align & 1)
        crc = __crc32b(crc, *p++);
      if (align & 2) {
        crc = __crc32h(crc, le16_bswap(*(u16 *)p));
        p += 2;
      }
      if (align & 4) {
        crc = __crc32w(crc, le32_bswap(*(u32 *)p));
        p += 4;
      }
      if (align & 8) {
        crc = __crc32d(crc, le64_bswap(*(u64 *)p));
        p += 8;
      }
      len -= align;
    }
    vp = (const uint8x16_t *)p;
    v0 = veorq_u8(*vp++, u32_to_bytevec(crc));
    v1 = *vp++;
    v2 = *vp++;
    v3 = *vp++;
    v4 = *vp++;
    v5 = *vp++;
    v6 = *vp++;
    v7 = *vp++;
    v8 = *vp++;
    v9 = *vp++;
    v10 = *vp++;
    v11 = *vp++;
    len -= 192;

    do {
      v0 = fold_vec(v0, *vp++, multipliers_12);
      v1 = fold_vec(v1, *vp++, multipliers_12);
      v2 = fold_vec(v2, *vp++, multipliers_12);
      v3 = fold_vec(v3, *vp++, multipliers_12);
      v4 = fold_vec(v4, *vp++, multipliers_12);
      v5 = fold_vec(v5, *vp++, multipliers_12);
      v6 = fold_vec(v6, *vp++, multipliers_12);
      v7 = fold_vec(v7, *vp++, multipliers_12);
      v8 = fold_vec(v8, *vp++, multipliers_12);
      v9 = fold_vec(v9, *vp++, multipliers_12);
      v10 = fold_vec(v10, *vp++, multipliers_12);
      v11 = fold_vec(v11, *vp++, multipliers_12);
      len -= 192;
    } while (len >= 192);

    v0 = fold_vec(v0, v6, multipliers_6);
    v1 = fold_vec(v1, v7, multipliers_6);
    v2 = fold_vec(v2, v8, multipliers_6);
    v3 = fold_vec(v3, v9, multipliers_6);
    v4 = fold_vec(v4, v10, multipliers_6);
    v5 = fold_vec(v5, v11, multipliers_6);
    if (len >= 96) {
      v0 = fold_vec(v0, *vp++, multipliers_6);
      v1 = fold_vec(v1, *vp++, multipliers_6);
      v2 = fold_vec(v2, *vp++, multipliers_6);
      v3 = fold_vec(v3, *vp++, multipliers_6);
      v4 = fold_vec(v4, *vp++, multipliers_6);
      v5 = fold_vec(v5, *vp++, multipliers_6);
      len -= 96;
    }
    v0 = fold_vec(v0, v3, multipliers_3);
    v1 = fold_vec(v1, v4, multipliers_3);
    v2 = fold_vec(v2, v5, multipliers_3);
    if (len >= 48) {
      v0 = fold_vec(v0, *vp++, multipliers_3);
      v1 = fold_vec(v1, *vp++, multipliers_3);
      v2 = fold_vec(v2, *vp++, multipliers_3);
      len -= 48;
    }
    v0 = fold_vec(v0, v1, multipliers_1);
    v0 = fold_vec(v0, v2, multipliers_1);
    p = (const u8 *)vp;
  }

  crc = __crc32d(0, vgetq_lane_u64(vreinterpretq_u64_u8(v0), 0));
  crc = __crc32d(crc, vgetq_lane_u64(vreinterpretq_u64_u8(v0), 1));
tail:

  if (len & 32) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    crc = __crc32d(crc, get_unaligned_le64(p + 16));
    crc = __crc32d(crc, get_unaligned_le64(p + 24));
    p += 32;
  }
  if (len & 16) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    p += 16;
  }
  if (len & 8) {
    crc = __crc32d(crc, get_unaligned_le64(p));
    p += 8;
  }
  if (len & 4) {
    crc = __crc32w(crc, get_unaligned_le32(p));
    p += 4;
  }
  if (len & 2) {
    crc = __crc32h(crc, get_unaligned_le16(p));
    p += 2;
  }
  if (len & 1)
    crc = __crc32b(crc, *p);
  return crc;
}

#undef SUFFIX
#undef ATTRIBUTES
#undef ENABLE_EOR3
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pmull_wide.h */

#endif

#if (defined(HAVE_PMULL_INTRIN) && HAVE_PMULL_INTRIN) &&                       \
    (defined(HAVE_CRC32_INTRIN) && HAVE_CRC32_INTRIN) &&                       \
    (defined(HAVE_SHA3_INTRIN) && HAVE_SHA3_INTRIN) &&                         \
    !defined(LIBDEFLATE_ASSEMBLER_DOES_NOT_SUPPORT_SHA3)

#define crc32_arm_pmullx12_crc_eor3 crc32_arm_pmullx12_crc_eor3
#define SUFFIX _pmullx12_crc_eor3
#ifdef __clang__
#define ATTRIBUTES _target_attribute("aes,crc,sha3")

#elif GCC_PREREQ(14, 0) || defined(__ARM_FEATURE_JCVT) ||                      \
    defined(__ARM_FEATURE_DOTPROD)
#define ATTRIBUTES _target_attribute("+crypto,+crc,+sha3")
#else
#define ATTRIBUTES _target_attribute("arch=armv8.2-a+crypto+crc+sha3")
#endif
#define ENABLE_EOR3 1

/* Begin crc32_pmull_wide.h */
#if defined(__arm__) || defined(__aarch64__)

#ifndef SUFFIX
#define SUFFIX _pmull_wide_dummy
#define ATTRIBUTES
#endif

#ifndef CONCAT_IMPL
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif

/* Begin crc32_pmull_helpers.h */
#if defined(__arm__) || defined(__aarch64__)

#ifndef SUFFIX
#define SUFFIX _pmull_dummy
#define ATTRIBUTES
#define ENABLE_EOR3 0
#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)
#endif

#undef u32_to_bytevec
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(u32_to_bytevec)(u32 a) {
  return vreinterpretq_u8_u32(vsetq_lane_u32(a, vdupq_n_u32(0), 0));
}
#define u32_to_bytevec ADD_SUFFIX(u32_to_bytevec)

#undef load_multipliers
static forceinline
    ATTRIBUTES poly64x2_t ADD_SUFFIX(load_multipliers)(const u64 p[2]) {
  return vreinterpretq_p64_u64(vld1q_u64(p));
}
#define load_multipliers ADD_SUFFIX(load_multipliers)

#undef clmul_low
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_low)(uint8x16_t a,
                                                               poly64x2_t b) {
  return vreinterpretq_u8_p128(compat_vmull_p64(
      vgetq_lane_p64(vreinterpretq_p64_u8(a), 0), vgetq_lane_p64(b, 0)));
}
#define clmul_low ADD_SUFFIX(clmul_low)

#undef clmul_high
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(clmul_high)(uint8x16_t a,
                                                                poly64x2_t b) {
#ifdef __clang__

  uint8x16_t res;

  __asm__("pmull2 %0.1q, %1.2d, %2.2d" : "=w"(res) : "w"(a), "w"(b));
  return res;
#else
  return vreinterpretq_u8_p128(vmull_high_p64(vreinterpretq_p64_u8(a), b));
#endif
}
#define clmul_high ADD_SUFFIX(clmul_high)

#undef eor3
static forceinline ATTRIBUTES uint8x16_t ADD_SUFFIX(eor3)(uint8x16_t a,
                                                          uint8x16_t b,
                                                          uint8x16_t c) {
#if defined(ENABLE_EOR3) && ENABLE_EOR3

  return veor3q_u8(a, b, c);
#else
  return veorq_u8(veorq_u8(a, b), c);
#endif
}
#define eor3 ADD_SUFFIX(eor3)

#undef fold_vec
static forceinline ATTRIBUTES uint8x16_t
ADD_SUFFIX(fold_vec)(uint8x16_t src, uint8x16_t dst, poly64x2_t multipliers) {
  uint8x16_t a = clmul_low(src, multipliers);
  uint8x16_t b = clmul_high(src, multipliers);

  return eor3(a, b, dst);
}
#define fold_vec ADD_SUFFIX(fold_vec)

#undef fold_partial_vec
static forceinline ATTRIBUTES MAYBE_UNUSED uint8x16_t
ADD_SUFFIX(fold_partial_vec)(uint8x16_t v, const u8 *p, size_t len,
                             poly64x2_t multipliers_1) {

  static const u8 shift_tab[48] = {
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
      0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
  };
  const uint8x16_t lshift = vld1q_u8(&shift_tab[len]);
  const uint8x16_t rshift = vld1q_u8(&shift_tab[len + 16]);
  uint8x16_t x0, x1, bsl_mask;

  x0 = vqtbl1q_u8(v, lshift);

  bsl_mask = vreinterpretq_u8_s8(vshrq_n_s8(vreinterpretq_s8_u8(rshift), 7));

  x1 = vbslq_u8(bsl_mask, vld1q_u8(p + len - 16), vqtbl1q_u8(v, rshift));

  return fold_vec(x0, x1, multipliers_1);
}
#define fold_partial_vec ADD_SUFFIX(fold_partial_vec)
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pmull_helpers.h */

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

static ATTRIBUTES u32 ADD_SUFFIX(crc32_arm)(u32 crc, const u8 *p, size_t len) {
  uint8x16_t v0, v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11;

  if (len < 3 * 192) {
    static const u64 _aligned_attribute(16) mults[3][2] = {
        {CRC32_X543_MODG, CRC32_X479_MODG},
        {CRC32_X287_MODG, CRC32_X223_MODG},
        {CRC32_X159_MODG, CRC32_X95_MODG},
    };
    poly64x2_t multipliers_4, multipliers_2, multipliers_1;

    if (len < 64)
      goto tail;
    multipliers_4 = load_multipliers(mults[0]);
    multipliers_2 = load_multipliers(mults[1]);
    multipliers_1 = load_multipliers(mults[2]);

    v0 = veorq_u8(vld1q_u8(p + 0), u32_to_bytevec(crc));
    v1 = vld1q_u8(p + 16);
    v2 = vld1q_u8(p + 32);
    v3 = vld1q_u8(p + 48);
    p += 64;
    len -= 64;
    while (len >= 64) {
      v0 = fold_vec(v0, vld1q_u8(p + 0), multipliers_4);
      v1 = fold_vec(v1, vld1q_u8(p + 16), multipliers_4);
      v2 = fold_vec(v2, vld1q_u8(p + 32), multipliers_4);
      v3 = fold_vec(v3, vld1q_u8(p + 48), multipliers_4);
      p += 64;
      len -= 64;
    }
    v0 = fold_vec(v0, v2, multipliers_2);
    v1 = fold_vec(v1, v3, multipliers_2);
    if (len >= 32) {
      v0 = fold_vec(v0, vld1q_u8(p + 0), multipliers_2);
      v1 = fold_vec(v1, vld1q_u8(p + 16), multipliers_2);
      p += 32;
      len -= 32;
    }
    v0 = fold_vec(v0, v1, multipliers_1);
  } else {
    static const u64 _aligned_attribute(16) mults[4][2] = {
        {CRC32_X1567_MODG, CRC32_X1503_MODG},
        {CRC32_X799_MODG, CRC32_X735_MODG},
        {CRC32_X415_MODG, CRC32_X351_MODG},
        {CRC32_X159_MODG, CRC32_X95_MODG},
    };
    const poly64x2_t multipliers_12 = load_multipliers(mults[0]);
    const poly64x2_t multipliers_6 = load_multipliers(mults[1]);
    const poly64x2_t multipliers_3 = load_multipliers(mults[2]);
    const poly64x2_t multipliers_1 = load_multipliers(mults[3]);
    const size_t align = -(uintptr_t)p & 15;
    const uint8x16_t *vp;

    if (align) {
      if (align & 1)
        crc = __crc32b(crc, *p++);
      if (align & 2) {
        crc = __crc32h(crc, le16_bswap(*(u16 *)p));
        p += 2;
      }
      if (align & 4) {
        crc = __crc32w(crc, le32_bswap(*(u32 *)p));
        p += 4;
      }
      if (align & 8) {
        crc = __crc32d(crc, le64_bswap(*(u64 *)p));
        p += 8;
      }
      len -= align;
    }
    vp = (const uint8x16_t *)p;
    v0 = veorq_u8(*vp++, u32_to_bytevec(crc));
    v1 = *vp++;
    v2 = *vp++;
    v3 = *vp++;
    v4 = *vp++;
    v5 = *vp++;
    v6 = *vp++;
    v7 = *vp++;
    v8 = *vp++;
    v9 = *vp++;
    v10 = *vp++;
    v11 = *vp++;
    len -= 192;

    do {
      v0 = fold_vec(v0, *vp++, multipliers_12);
      v1 = fold_vec(v1, *vp++, multipliers_12);
      v2 = fold_vec(v2, *vp++, multipliers_12);
      v3 = fold_vec(v3, *vp++, multipliers_12);
      v4 = fold_vec(v4, *vp++, multipliers_12);
      v5 = fold_vec(v5, *vp++, multipliers_12);
      v6 = fold_vec(v6, *vp++, multipliers_12);
      v7 = fold_vec(v7, *vp++, multipliers_12);
      v8 = fold_vec(v8, *vp++, multipliers_12);
      v9 = fold_vec(v9, *vp++, multipliers_12);
      v10 = fold_vec(v10, *vp++, multipliers_12);
      v11 = fold_vec(v11, *vp++, multipliers_12);
      len -= 192;
    } while (len >= 192);

    v0 = fold_vec(v0, v6, multipliers_6);
    v1 = fold_vec(v1, v7, multipliers_6);
    v2 = fold_vec(v2, v8, multipliers_6);
    v3 = fold_vec(v3, v9, multipliers_6);
    v4 = fold_vec(v4, v10, multipliers_6);
    v5 = fold_vec(v5, v11, multipliers_6);
    if (len >= 96) {
      v0 = fold_vec(v0, *vp++, multipliers_6);
      v1 = fold_vec(v1, *vp++, multipliers_6);
      v2 = fold_vec(v2, *vp++, multipliers_6);
      v3 = fold_vec(v3, *vp++, multipliers_6);
      v4 = fold_vec(v4, *vp++, multipliers_6);
      v5 = fold_vec(v5, *vp++, multipliers_6);
      len -= 96;
    }
    v0 = fold_vec(v0, v3, multipliers_3);
    v1 = fold_vec(v1, v4, multipliers_3);
    v2 = fold_vec(v2, v5, multipliers_3);
    if (len >= 48) {
      v0 = fold_vec(v0, *vp++, multipliers_3);
      v1 = fold_vec(v1, *vp++, multipliers_3);
      v2 = fold_vec(v2, *vp++, multipliers_3);
      len -= 48;
    }
    v0 = fold_vec(v0, v1, multipliers_1);
    v0 = fold_vec(v0, v2, multipliers_1);
    p = (const u8 *)vp;
  }

  crc = __crc32d(0, vgetq_lane_u64(vreinterpretq_u64_u8(v0), 0));
  crc = __crc32d(crc, vgetq_lane_u64(vreinterpretq_u64_u8(v0), 1));
tail:

  if (len & 32) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    crc = __crc32d(crc, get_unaligned_le64(p + 16));
    crc = __crc32d(crc, get_unaligned_le64(p + 24));
    p += 32;
  }
  if (len & 16) {
    crc = __crc32d(crc, get_unaligned_le64(p + 0));
    crc = __crc32d(crc, get_unaligned_le64(p + 8));
    p += 16;
  }
  if (len & 8) {
    crc = __crc32d(crc, get_unaligned_le64(p));
    p += 8;
  }
  if (len & 4) {
    crc = __crc32w(crc, get_unaligned_le32(p));
    p += 4;
  }
  if (len & 2) {
    crc = __crc32h(crc, get_unaligned_le16(p));
    p += 2;
  }
  if (len & 1)
    crc = __crc32b(crc, *p);
  return crc;
}

#undef SUFFIX
#undef ATTRIBUTES
#undef ENABLE_EOR3
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pmull_wide.h */

#endif

static inline crc32_func_t arch_select_crc32_func(void) {
  const u32 features MAYBE_UNUSED = get_arm_cpu_features();

#ifdef crc32_arm_pmullx12_crc_eor3
  if ((features & ARM_CPU_FEATURE_PREFER_PMULL) && HAVE_PMULL(features) &&
      HAVE_CRC32(features) && HAVE_SHA3(features))
    return crc32_arm_pmullx12_crc_eor3;
#endif
#ifdef crc32_arm_pmullx12_crc
  if ((features & ARM_CPU_FEATURE_PREFER_PMULL) && HAVE_PMULL(features) &&
      HAVE_CRC32(features))
    return crc32_arm_pmullx12_crc;
#endif
#ifdef crc32_arm_crc_pmullcombine
  if (HAVE_CRC32(features) && HAVE_PMULL(features))
    return crc32_arm_crc_pmullcombine;
#endif
#ifdef crc32_arm_crc
  if (HAVE_CRC32(features))
    return crc32_arm_crc;
#endif
#ifdef crc32_arm_pmullx4
  if (HAVE_PMULL(features))
    return crc32_arm_pmullx4;
#endif
  return NULL;
}
#define arch_select_crc32_func arch_select_crc32_func

#endif

#endif

/* End crc32_impl_arm.h */

#elif defined(ARCH_X86_32) || defined(ARCH_X86_64)

/* Begin crc32_impl_x86.h */
/*
 * x86/crc32_impl.h - x86 implementations of the gzip CRC-32 algorithm
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef LIB_X86_CRC32_IMPL_H
#define LIB_X86_CRC32_IMPL_H

#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)



#include <immintrin.h>

#ifndef crc32_slice1
extern u32 crc32_slice1(u32 crc, const u8 *data, size_t len);
#endif
#ifndef CRC32_FUNC_T_DEFINED
#define CRC32_FUNC_T_DEFINED
typedef u32 (*crc32_func_t)(u32 crc, const u8 *p, size_t len);
#endif

static const u8 MAYBE_UNUSED shift_tab[48] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
};

#if defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER)

#define crc32_x86_pclmulqdq crc32_x86_pclmulqdq
#define SUFFIX _pclmulqdq
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")
#define VL 16
#define USE_AVX512 0

/* Begin crc32_pclmul_template.h */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#include <immintrin.h>

// GCC provides __m128i_u as a builtin; MSVC/clang-MSVC need an alias.
#if defined(_MSC_VER) && !defined(LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED)
#define LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED 1
typedef __m128i __m128i_u;
typedef __m256i __m256i_u;
typedef __m512i __m512i_u;
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#ifndef SUFFIX
#define SUFFIX _pclmul_dummy
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")

#define VL 16
#define USE_AVX512 0

extern const u8 shift_tab[48];
#ifndef crc32_slice1
static u32 crc32_slice1(u32 crc, const u8 *data, size_t len) {

  (void)crc;
  (void)data;
  (void)len;
  return 0;
}
#endif
#endif

#if VL == 16
#define vec_t __m128i
#define fold_vec fold_vec128
#define VLOADU(p) _mm_loadu_si128((const __m128i_u *)(p))
#define VXOR(a, b) _mm_xor_si128((a), (b))
#define M128I_TO_VEC(a) a
#define MULTS_8V _mm_set_epi64x(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_4V _mm_set_epi64x(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_2V _mm_set_epi64x(CRC32_X223_MODG, CRC32_X287_MODG)
#define MULTS_1V _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG)
#elif VL == 32
#define vec_t __m256i
#define fold_vec fold_vec256
#define VLOADU(p) _mm256_loadu_si256((const __m256i_u *)(p))
#define VXOR(a, b) _mm256_xor_si256((a), (b))
#define M128I_TO_VEC(a) _mm256_zextsi128_si256(a)
#define MULTS(a, b) _mm256_set_epi64x(a, b, a, b)
#define MULTS_8V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_4V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_2V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_1V MULTS(CRC32_X223_MODG, CRC32_X287_MODG)
#elif VL == 64
#define vec_t __m512i
#define fold_vec fold_vec512
#define VLOADU(p) _mm512_loadu_si512((const __m512i_u *)(p))
#define VXOR(a, b) _mm512_xor_si512((a), (b))
#define M128I_TO_VEC(a) _mm512_zextsi128_si512(a)
#define MULTS(a, b) _mm512_set_epi64(a, b, a, b, a, b, a, b)
#define MULTS_8V MULTS(CRC32_X4063_MODG, CRC32_X4127_MODG)
#define MULTS_4V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_2V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_1V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#else
#error "unsupported vector length"
#endif

#undef fold_vec128
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_vec128)(__m128i src, __m128i dst, __m128i mults) {

  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x00));
  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x11));
  return dst;
}
#define fold_vec128 ADD_SUFFIX(fold_vec128)

#if VL >= 32
#undef fold_vec256
static inline ATTRIBUTES
    __m256i ADD_SUFFIX(fold_vec256)(__m256i src, __m256i dst, __m256i mults) {

#if USE_AVX512

  return _mm256_ternarylogic_epi32(_mm256_clmulepi64_epi128(src, mults, 0x00),
                                   _mm256_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
#else
  return _mm256_xor_si256(
      _mm256_xor_si256(dst, _mm256_clmulepi64_epi128(src, mults, 0x00)),
      _mm256_clmulepi64_epi128(src, mults, 0x11));
#endif
}
#define fold_vec256 ADD_SUFFIX(fold_vec256)
#endif

#if VL >= 64
#undef fold_vec512
static inline ATTRIBUTES
    __m512i ADD_SUFFIX(fold_vec512)(__m512i src, __m512i dst, __m512i mults) {

  return _mm512_ternarylogic_epi32(_mm512_clmulepi64_epi128(src, mults, 0x00),
                                   _mm512_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
}
#define fold_vec512 ADD_SUFFIX(fold_vec512)
#endif

#undef fold_lessthan16bytes
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_lessthan16bytes)(__m128i x, const u8 *p, size_t len,
                                             __m128i mults_128b) {

  __m128i lshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len]);
  __m128i rshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len + 16]);
  __m128i x0, x1;

  x0 = _mm_shuffle_epi8(x, lshift);

  x1 = _mm_blendv_epi8(_mm_shuffle_epi8(x, rshift),
                       _mm_loadu_si128((const __m128i_u *)(p + len - 16)),

                       rshift);

  return fold_vec128(x0, x1, mults_128b);
}
#define fold_lessthan16bytes ADD_SUFFIX(fold_lessthan16bytes)

static ATTRIBUTES MAYBE_UNUSED u32 ADD_SUFFIX(crc32_x86)(u32 crc, const u8 *p,
                                                         size_t len) {

  const vec_t mults_8v = MULTS_8V;
  const vec_t mults_4v = MULTS_4V;
  const vec_t mults_2v = MULTS_2V;
  const vec_t mults_1v = MULTS_1V;
  const __m128i mults_128b = _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG);
  const __m128i barrett_reduction_constants =
      _mm_set_epi64x(CRC32_BARRETT_CONSTANT_2, CRC32_BARRETT_CONSTANT_1);
  vec_t v0, v1, v2, v3, v4, v5, v6, v7;
  __m128i x0 = _mm_cvtsi32_si128(crc);
  __m128i x1;

  if (len < 8 * VL) {
    if (len < VL) {
      STATIC_ASSERT(VL == 16 || VL == 32 || VL == 64);
      if (len < 16) {
#if USE_AVX512
        if (len < 4)
          return crc32_slice1(crc, p, len);

        x0 = _mm_xor_si128(x0, _mm_maskz_loadu_epi8((1 << len) - 1, p));
        x0 = _mm_shuffle_epi8(
            x0, _mm_loadu_si128((const __m128i_u *)&shift_tab[len]));
        goto reduce_x0;
#else
        return crc32_slice1(crc, p, len);
#endif
      }

      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      if (len >= 32) {
        x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 16)),
                         mults_128b);
        if (len >= 48)
          x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 32)),
                           mults_128b);
      }
      p += len & ~15;
      goto less_than_16_remaining;
    }
    v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    if (len < 2 * VL) {
      p += VL;
      goto less_than_vl_remaining;
    }
    v1 = VLOADU(p + 1 * VL);
    if (len < 4 * VL) {
      p += 2 * VL;
      goto less_than_2vl_remaining;
    }
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    p += 4 * VL;
  } else {

    if (len > 65536 && ((uintptr_t)p & (VL - 1))) {
      size_t align = -(uintptr_t)p & (VL - 1);

      len -= align;
      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      p += 16;
      if (align & 15) {
        x0 = fold_lessthan16bytes(x0, p, align & 15, mults_128b);
        p += align & 15;
        align &= ~15;
      }
      while (align) {
        x0 = fold_vec128(x0, *(const __m128i *)p, mults_128b);
        p += 16;
        align -= 16;
      }
      v0 = M128I_TO_VEC(x0);
#if VL == 32
      v0 = _mm256_inserti128_si256(v0, *(const __m128i *)p, 1);
#elif VL == 64
      v0 = _mm512_inserti32x4(v0, *(const __m128i *)p, 1);
      v0 = _mm512_inserti64x4(v0, *(const __m256i *)(p + 16), 1);
#endif
      p -= 16;
    } else {
      v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    }
    v1 = VLOADU(p + 1 * VL);
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    v4 = VLOADU(p + 4 * VL);
    v5 = VLOADU(p + 5 * VL);
    v6 = VLOADU(p + 6 * VL);
    v7 = VLOADU(p + 7 * VL);
    p += 8 * VL;

    while (len >= 16 * VL) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_8v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_8v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_8v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_8v);
      v4 = fold_vec(v4, VLOADU(p + 4 * VL), mults_8v);
      v5 = fold_vec(v5, VLOADU(p + 5 * VL), mults_8v);
      v6 = fold_vec(v6, VLOADU(p + 6 * VL), mults_8v);
      v7 = fold_vec(v7, VLOADU(p + 7 * VL), mults_8v);
      p += 8 * VL;
      len -= 8 * VL;
    }

    v0 = fold_vec(v0, v4, mults_4v);
    v1 = fold_vec(v1, v5, mults_4v);
    v2 = fold_vec(v2, v6, mults_4v);
    v3 = fold_vec(v3, v7, mults_4v);
    if (len & (4 * VL)) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_4v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_4v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_4v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_4v);
      p += 4 * VL;
    }
  }

  v0 = fold_vec(v0, v2, mults_2v);
  v1 = fold_vec(v1, v3, mults_2v);
  if (len & (2 * VL)) {
    v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_2v);
    v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_2v);
    p += 2 * VL;
  }
less_than_2vl_remaining:

  v0 = fold_vec(v0, v1, mults_1v);
  if (len & VL) {
    v0 = fold_vec(v0, VLOADU(p), mults_1v);
    p += VL;
  }
less_than_vl_remaining:

#if VL == 16
  x0 = v0;
#else
  {
#if VL == 32
    __m256i y0 = v0;
#else
    const __m256i mults_256b = _mm256_set_epi64x(
        CRC32_X223_MODG, CRC32_X287_MODG, CRC32_X223_MODG, CRC32_X287_MODG);
    __m256i y0 = fold_vec256(_mm512_extracti64x4_epi64(v0, 0),
                             _mm512_extracti64x4_epi64(v0, 1), mults_256b);
    if (len & 32) {
      y0 =
          fold_vec256(y0, _mm256_loadu_si256((const __m256i_u *)p), mults_256b);
      p += 32;
    }
#endif
    x0 = fold_vec128(_mm256_extracti128_si256(y0, 0),
                     _mm256_extracti128_si256(y0, 1), mults_128b);
  }
  if (len & 16) {
    x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)p), mults_128b);
    p += 16;
  }
#endif
less_than_16_remaining:
  len &= 15;

  if (len)
    x0 = fold_lessthan16bytes(x0, p, len, mults_128b);
#if USE_AVX512
reduce_x0:
#endif

  x0 = _mm_xor_si128(_mm_clmulepi64_si128(x0, mults_128b, 0x10),
                     _mm_bsrli_si128(x0, 8));
  x1 = _mm_clmulepi64_si128(x0, barrett_reduction_constants, 0x00);
  x1 = _mm_clmulepi64_si128(x1, barrett_reduction_constants, 0x10);
  x0 = _mm_xor_si128(x0, x1);
  return _mm_extract_epi32(x0, 2);
}

#undef vec_t
#undef fold_vec
#undef VLOADU
#undef VXOR
#undef M128I_TO_VEC
#undef MULTS
#undef MULTS_8V
#undef MULTS_4V
#undef MULTS_2V
#undef MULTS_1V
#undef fold_vec128
#undef fold_vec256
#undef fold_vec512
#undef fold_lessthan16bytes

#undef SUFFIX
#undef ATTRIBUTES
#undef VL
#undef USE_AVX512
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pclmul_template.h */

#define crc32_x86_pclmulqdq_avx crc32_x86_pclmulqdq_avx
#define SUFFIX _pclmulqdq_avx
#define ATTRIBUTES _target_attribute("pclmul,avx")
#define VL 16
#define USE_AVX512 0

/* Begin crc32_pclmul_template.h */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#include <immintrin.h>

// GCC provides __m128i_u as a builtin; MSVC/clang-MSVC need an alias.
#if defined(_MSC_VER) && !defined(LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED)
#define LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED 1
typedef __m128i __m128i_u;
typedef __m256i __m256i_u;
typedef __m512i __m512i_u;
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#ifndef SUFFIX
#define SUFFIX _pclmul_dummy
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")

#define VL 16
#define USE_AVX512 0

extern const u8 shift_tab[48];
#ifndef crc32_slice1
static u32 crc32_slice1(u32 crc, const u8 *data, size_t len) {

  (void)crc;
  (void)data;
  (void)len;
  return 0;
}
#endif
#endif

#if VL == 16
#define vec_t __m128i
#define fold_vec fold_vec128
#define VLOADU(p) _mm_loadu_si128((const __m128i_u *)(p))
#define VXOR(a, b) _mm_xor_si128((a), (b))
#define M128I_TO_VEC(a) a
#define MULTS_8V _mm_set_epi64x(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_4V _mm_set_epi64x(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_2V _mm_set_epi64x(CRC32_X223_MODG, CRC32_X287_MODG)
#define MULTS_1V _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG)
#elif VL == 32
#define vec_t __m256i
#define fold_vec fold_vec256
#define VLOADU(p) _mm256_loadu_si256((const __m256i_u *)(p))
#define VXOR(a, b) _mm256_xor_si256((a), (b))
#define M128I_TO_VEC(a) _mm256_zextsi128_si256(a)
#define MULTS(a, b) _mm256_set_epi64x(a, b, a, b)
#define MULTS_8V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_4V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_2V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_1V MULTS(CRC32_X223_MODG, CRC32_X287_MODG)
#elif VL == 64
#define vec_t __m512i
#define fold_vec fold_vec512
#define VLOADU(p) _mm512_loadu_si512((const __m512i_u *)(p))
#define VXOR(a, b) _mm512_xor_si512((a), (b))
#define M128I_TO_VEC(a) _mm512_zextsi128_si512(a)
#define MULTS(a, b) _mm512_set_epi64(a, b, a, b, a, b, a, b)
#define MULTS_8V MULTS(CRC32_X4063_MODG, CRC32_X4127_MODG)
#define MULTS_4V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_2V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_1V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#else
#error "unsupported vector length"
#endif

#undef fold_vec128
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_vec128)(__m128i src, __m128i dst, __m128i mults) {

  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x00));
  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x11));
  return dst;
}
#define fold_vec128 ADD_SUFFIX(fold_vec128)

#if VL >= 32
#undef fold_vec256
static inline ATTRIBUTES
    __m256i ADD_SUFFIX(fold_vec256)(__m256i src, __m256i dst, __m256i mults) {

#if USE_AVX512

  return _mm256_ternarylogic_epi32(_mm256_clmulepi64_epi128(src, mults, 0x00),
                                   _mm256_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
#else
  return _mm256_xor_si256(
      _mm256_xor_si256(dst, _mm256_clmulepi64_epi128(src, mults, 0x00)),
      _mm256_clmulepi64_epi128(src, mults, 0x11));
#endif
}
#define fold_vec256 ADD_SUFFIX(fold_vec256)
#endif

#if VL >= 64
#undef fold_vec512
static inline ATTRIBUTES
    __m512i ADD_SUFFIX(fold_vec512)(__m512i src, __m512i dst, __m512i mults) {

  return _mm512_ternarylogic_epi32(_mm512_clmulepi64_epi128(src, mults, 0x00),
                                   _mm512_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
}
#define fold_vec512 ADD_SUFFIX(fold_vec512)
#endif

#undef fold_lessthan16bytes
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_lessthan16bytes)(__m128i x, const u8 *p, size_t len,
                                             __m128i mults_128b) {

  __m128i lshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len]);
  __m128i rshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len + 16]);
  __m128i x0, x1;

  x0 = _mm_shuffle_epi8(x, lshift);

  x1 = _mm_blendv_epi8(_mm_shuffle_epi8(x, rshift),
                       _mm_loadu_si128((const __m128i_u *)(p + len - 16)),

                       rshift);

  return fold_vec128(x0, x1, mults_128b);
}
#define fold_lessthan16bytes ADD_SUFFIX(fold_lessthan16bytes)

static ATTRIBUTES MAYBE_UNUSED u32 ADD_SUFFIX(crc32_x86)(u32 crc, const u8 *p,
                                                         size_t len) {

  const vec_t mults_8v = MULTS_8V;
  const vec_t mults_4v = MULTS_4V;
  const vec_t mults_2v = MULTS_2V;
  const vec_t mults_1v = MULTS_1V;
  const __m128i mults_128b = _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG);
  const __m128i barrett_reduction_constants =
      _mm_set_epi64x(CRC32_BARRETT_CONSTANT_2, CRC32_BARRETT_CONSTANT_1);
  vec_t v0, v1, v2, v3, v4, v5, v6, v7;
  __m128i x0 = _mm_cvtsi32_si128(crc);
  __m128i x1;

  if (len < 8 * VL) {
    if (len < VL) {
      STATIC_ASSERT(VL == 16 || VL == 32 || VL == 64);
      if (len < 16) {
#if USE_AVX512
        if (len < 4)
          return crc32_slice1(crc, p, len);

        x0 = _mm_xor_si128(x0, _mm_maskz_loadu_epi8((1 << len) - 1, p));
        x0 = _mm_shuffle_epi8(
            x0, _mm_loadu_si128((const __m128i_u *)&shift_tab[len]));
        goto reduce_x0;
#else
        return crc32_slice1(crc, p, len);
#endif
      }

      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      if (len >= 32) {
        x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 16)),
                         mults_128b);
        if (len >= 48)
          x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 32)),
                           mults_128b);
      }
      p += len & ~15;
      goto less_than_16_remaining;
    }
    v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    if (len < 2 * VL) {
      p += VL;
      goto less_than_vl_remaining;
    }
    v1 = VLOADU(p + 1 * VL);
    if (len < 4 * VL) {
      p += 2 * VL;
      goto less_than_2vl_remaining;
    }
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    p += 4 * VL;
  } else {

    if (len > 65536 && ((uintptr_t)p & (VL - 1))) {
      size_t align = -(uintptr_t)p & (VL - 1);

      len -= align;
      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      p += 16;
      if (align & 15) {
        x0 = fold_lessthan16bytes(x0, p, align & 15, mults_128b);
        p += align & 15;
        align &= ~15;
      }
      while (align) {
        x0 = fold_vec128(x0, *(const __m128i *)p, mults_128b);
        p += 16;
        align -= 16;
      }
      v0 = M128I_TO_VEC(x0);
#if VL == 32
      v0 = _mm256_inserti128_si256(v0, *(const __m128i *)p, 1);
#elif VL == 64
      v0 = _mm512_inserti32x4(v0, *(const __m128i *)p, 1);
      v0 = _mm512_inserti64x4(v0, *(const __m256i *)(p + 16), 1);
#endif
      p -= 16;
    } else {
      v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    }
    v1 = VLOADU(p + 1 * VL);
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    v4 = VLOADU(p + 4 * VL);
    v5 = VLOADU(p + 5 * VL);
    v6 = VLOADU(p + 6 * VL);
    v7 = VLOADU(p + 7 * VL);
    p += 8 * VL;

    while (len >= 16 * VL) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_8v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_8v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_8v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_8v);
      v4 = fold_vec(v4, VLOADU(p + 4 * VL), mults_8v);
      v5 = fold_vec(v5, VLOADU(p + 5 * VL), mults_8v);
      v6 = fold_vec(v6, VLOADU(p + 6 * VL), mults_8v);
      v7 = fold_vec(v7, VLOADU(p + 7 * VL), mults_8v);
      p += 8 * VL;
      len -= 8 * VL;
    }

    v0 = fold_vec(v0, v4, mults_4v);
    v1 = fold_vec(v1, v5, mults_4v);
    v2 = fold_vec(v2, v6, mults_4v);
    v3 = fold_vec(v3, v7, mults_4v);
    if (len & (4 * VL)) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_4v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_4v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_4v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_4v);
      p += 4 * VL;
    }
  }

  v0 = fold_vec(v0, v2, mults_2v);
  v1 = fold_vec(v1, v3, mults_2v);
  if (len & (2 * VL)) {
    v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_2v);
    v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_2v);
    p += 2 * VL;
  }
less_than_2vl_remaining:

  v0 = fold_vec(v0, v1, mults_1v);
  if (len & VL) {
    v0 = fold_vec(v0, VLOADU(p), mults_1v);
    p += VL;
  }
less_than_vl_remaining:

#if VL == 16
  x0 = v0;
#else
  {
#if VL == 32
    __m256i y0 = v0;
#else
    const __m256i mults_256b = _mm256_set_epi64x(
        CRC32_X223_MODG, CRC32_X287_MODG, CRC32_X223_MODG, CRC32_X287_MODG);
    __m256i y0 = fold_vec256(_mm512_extracti64x4_epi64(v0, 0),
                             _mm512_extracti64x4_epi64(v0, 1), mults_256b);
    if (len & 32) {
      y0 =
          fold_vec256(y0, _mm256_loadu_si256((const __m256i_u *)p), mults_256b);
      p += 32;
    }
#endif
    x0 = fold_vec128(_mm256_extracti128_si256(y0, 0),
                     _mm256_extracti128_si256(y0, 1), mults_128b);
  }
  if (len & 16) {
    x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)p), mults_128b);
    p += 16;
  }
#endif
less_than_16_remaining:
  len &= 15;

  if (len)
    x0 = fold_lessthan16bytes(x0, p, len, mults_128b);
#if USE_AVX512
reduce_x0:
#endif

  x0 = _mm_xor_si128(_mm_clmulepi64_si128(x0, mults_128b, 0x10),
                     _mm_bsrli_si128(x0, 8));
  x1 = _mm_clmulepi64_si128(x0, barrett_reduction_constants, 0x00);
  x1 = _mm_clmulepi64_si128(x1, barrett_reduction_constants, 0x10);
  x0 = _mm_xor_si128(x0, x1);
  return _mm_extract_epi32(x0, 2);
}

#undef vec_t
#undef fold_vec
#undef VLOADU
#undef VXOR
#undef M128I_TO_VEC
#undef MULTS
#undef MULTS_8V
#undef MULTS_4V
#undef MULTS_2V
#undef MULTS_1V
#undef fold_vec128
#undef fold_vec256
#undef fold_vec512
#undef fold_lessthan16bytes

#undef SUFFIX
#undef ATTRIBUTES
#undef VL
#undef USE_AVX512
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pclmul_template.h */

#endif

#if (GCC_PREREQ(10, 1) || CLANG_PREREQ(6, 0, 10000000)) &&                     \
    !defined(LIBDEFLATE_ASSEMBLER_DOES_NOT_SUPPORT_VPCLMULQDQ)
#define crc32_x86_vpclmulqdq_avx2 crc32_x86_vpclmulqdq_avx2
#define SUFFIX _vpclmulqdq_avx2
#define ATTRIBUTES _target_attribute("vpclmulqdq,pclmul,avx2")
#define VL 32
#define USE_AVX512 0

/* Begin crc32_pclmul_template.h */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#include <immintrin.h>

// GCC provides __m128i_u as a builtin; MSVC/clang-MSVC need an alias.
#if defined(_MSC_VER) && !defined(LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED)
#define LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED 1
typedef __m128i __m128i_u;
typedef __m256i __m256i_u;
typedef __m512i __m512i_u;
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#ifndef SUFFIX
#define SUFFIX _pclmul_dummy
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")

#define VL 16
#define USE_AVX512 0

extern const u8 shift_tab[48];
#ifndef crc32_slice1
static u32 crc32_slice1(u32 crc, const u8 *data, size_t len) {

  (void)crc;
  (void)data;
  (void)len;
  return 0;
}
#endif
#endif

#if VL == 16
#define vec_t __m128i
#define fold_vec fold_vec128
#define VLOADU(p) _mm_loadu_si128((const __m128i_u *)(p))
#define VXOR(a, b) _mm_xor_si128((a), (b))
#define M128I_TO_VEC(a) a
#define MULTS_8V _mm_set_epi64x(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_4V _mm_set_epi64x(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_2V _mm_set_epi64x(CRC32_X223_MODG, CRC32_X287_MODG)
#define MULTS_1V _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG)
#elif VL == 32
#define vec_t __m256i
#define fold_vec fold_vec256
#define VLOADU(p) _mm256_loadu_si256((const __m256i_u *)(p))
#define VXOR(a, b) _mm256_xor_si256((a), (b))
#define M128I_TO_VEC(a) _mm256_zextsi128_si256(a)
#define MULTS(a, b) _mm256_set_epi64x(a, b, a, b)
#define MULTS_8V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_4V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_2V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_1V MULTS(CRC32_X223_MODG, CRC32_X287_MODG)
#elif VL == 64
#define vec_t __m512i
#define fold_vec fold_vec512
#define VLOADU(p) _mm512_loadu_si512((const __m512i_u *)(p))
#define VXOR(a, b) _mm512_xor_si512((a), (b))
#define M128I_TO_VEC(a) _mm512_zextsi128_si512(a)
#define MULTS(a, b) _mm512_set_epi64(a, b, a, b, a, b, a, b)
#define MULTS_8V MULTS(CRC32_X4063_MODG, CRC32_X4127_MODG)
#define MULTS_4V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_2V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_1V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#else
#error "unsupported vector length"
#endif

#undef fold_vec128
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_vec128)(__m128i src, __m128i dst, __m128i mults) {

  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x00));
  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x11));
  return dst;
}
#define fold_vec128 ADD_SUFFIX(fold_vec128)

#if VL >= 32
#undef fold_vec256
static inline ATTRIBUTES
    __m256i ADD_SUFFIX(fold_vec256)(__m256i src, __m256i dst, __m256i mults) {

#if USE_AVX512

  return _mm256_ternarylogic_epi32(_mm256_clmulepi64_epi128(src, mults, 0x00),
                                   _mm256_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
#else
  return _mm256_xor_si256(
      _mm256_xor_si256(dst, _mm256_clmulepi64_epi128(src, mults, 0x00)),
      _mm256_clmulepi64_epi128(src, mults, 0x11));
#endif
}
#define fold_vec256 ADD_SUFFIX(fold_vec256)
#endif

#if VL >= 64
#undef fold_vec512
static inline ATTRIBUTES
    __m512i ADD_SUFFIX(fold_vec512)(__m512i src, __m512i dst, __m512i mults) {

  return _mm512_ternarylogic_epi32(_mm512_clmulepi64_epi128(src, mults, 0x00),
                                   _mm512_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
}
#define fold_vec512 ADD_SUFFIX(fold_vec512)
#endif

#undef fold_lessthan16bytes
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_lessthan16bytes)(__m128i x, const u8 *p, size_t len,
                                             __m128i mults_128b) {

  __m128i lshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len]);
  __m128i rshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len + 16]);
  __m128i x0, x1;

  x0 = _mm_shuffle_epi8(x, lshift);

  x1 = _mm_blendv_epi8(_mm_shuffle_epi8(x, rshift),
                       _mm_loadu_si128((const __m128i_u *)(p + len - 16)),

                       rshift);

  return fold_vec128(x0, x1, mults_128b);
}
#define fold_lessthan16bytes ADD_SUFFIX(fold_lessthan16bytes)

static ATTRIBUTES MAYBE_UNUSED u32 ADD_SUFFIX(crc32_x86)(u32 crc, const u8 *p,
                                                         size_t len) {

  const vec_t mults_8v = MULTS_8V;
  const vec_t mults_4v = MULTS_4V;
  const vec_t mults_2v = MULTS_2V;
  const vec_t mults_1v = MULTS_1V;
  const __m128i mults_128b = _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG);
  const __m128i barrett_reduction_constants =
      _mm_set_epi64x(CRC32_BARRETT_CONSTANT_2, CRC32_BARRETT_CONSTANT_1);
  vec_t v0, v1, v2, v3, v4, v5, v6, v7;
  __m128i x0 = _mm_cvtsi32_si128(crc);
  __m128i x1;

  if (len < 8 * VL) {
    if (len < VL) {
      STATIC_ASSERT(VL == 16 || VL == 32 || VL == 64);
      if (len < 16) {
#if USE_AVX512
        if (len < 4)
          return crc32_slice1(crc, p, len);

        x0 = _mm_xor_si128(x0, _mm_maskz_loadu_epi8((1 << len) - 1, p));
        x0 = _mm_shuffle_epi8(
            x0, _mm_loadu_si128((const __m128i_u *)&shift_tab[len]));
        goto reduce_x0;
#else
        return crc32_slice1(crc, p, len);
#endif
      }

      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      if (len >= 32) {
        x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 16)),
                         mults_128b);
        if (len >= 48)
          x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 32)),
                           mults_128b);
      }
      p += len & ~15;
      goto less_than_16_remaining;
    }
    v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    if (len < 2 * VL) {
      p += VL;
      goto less_than_vl_remaining;
    }
    v1 = VLOADU(p + 1 * VL);
    if (len < 4 * VL) {
      p += 2 * VL;
      goto less_than_2vl_remaining;
    }
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    p += 4 * VL;
  } else {

    if (len > 65536 && ((uintptr_t)p & (VL - 1))) {
      size_t align = -(uintptr_t)p & (VL - 1);

      len -= align;
      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      p += 16;
      if (align & 15) {
        x0 = fold_lessthan16bytes(x0, p, align & 15, mults_128b);
        p += align & 15;
        align &= ~15;
      }
      while (align) {
        x0 = fold_vec128(x0, *(const __m128i *)p, mults_128b);
        p += 16;
        align -= 16;
      }
      v0 = M128I_TO_VEC(x0);
#if VL == 32
      v0 = _mm256_inserti128_si256(v0, *(const __m128i *)p, 1);
#elif VL == 64
      v0 = _mm512_inserti32x4(v0, *(const __m128i *)p, 1);
      v0 = _mm512_inserti64x4(v0, *(const __m256i *)(p + 16), 1);
#endif
      p -= 16;
    } else {
      v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    }
    v1 = VLOADU(p + 1 * VL);
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    v4 = VLOADU(p + 4 * VL);
    v5 = VLOADU(p + 5 * VL);
    v6 = VLOADU(p + 6 * VL);
    v7 = VLOADU(p + 7 * VL);
    p += 8 * VL;

    while (len >= 16 * VL) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_8v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_8v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_8v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_8v);
      v4 = fold_vec(v4, VLOADU(p + 4 * VL), mults_8v);
      v5 = fold_vec(v5, VLOADU(p + 5 * VL), mults_8v);
      v6 = fold_vec(v6, VLOADU(p + 6 * VL), mults_8v);
      v7 = fold_vec(v7, VLOADU(p + 7 * VL), mults_8v);
      p += 8 * VL;
      len -= 8 * VL;
    }

    v0 = fold_vec(v0, v4, mults_4v);
    v1 = fold_vec(v1, v5, mults_4v);
    v2 = fold_vec(v2, v6, mults_4v);
    v3 = fold_vec(v3, v7, mults_4v);
    if (len & (4 * VL)) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_4v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_4v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_4v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_4v);
      p += 4 * VL;
    }
  }

  v0 = fold_vec(v0, v2, mults_2v);
  v1 = fold_vec(v1, v3, mults_2v);
  if (len & (2 * VL)) {
    v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_2v);
    v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_2v);
    p += 2 * VL;
  }
less_than_2vl_remaining:

  v0 = fold_vec(v0, v1, mults_1v);
  if (len & VL) {
    v0 = fold_vec(v0, VLOADU(p), mults_1v);
    p += VL;
  }
less_than_vl_remaining:

#if VL == 16
  x0 = v0;
#else
  {
#if VL == 32
    __m256i y0 = v0;
#else
    const __m256i mults_256b = _mm256_set_epi64x(
        CRC32_X223_MODG, CRC32_X287_MODG, CRC32_X223_MODG, CRC32_X287_MODG);
    __m256i y0 = fold_vec256(_mm512_extracti64x4_epi64(v0, 0),
                             _mm512_extracti64x4_epi64(v0, 1), mults_256b);
    if (len & 32) {
      y0 =
          fold_vec256(y0, _mm256_loadu_si256((const __m256i_u *)p), mults_256b);
      p += 32;
    }
#endif
    x0 = fold_vec128(_mm256_extracti128_si256(y0, 0),
                     _mm256_extracti128_si256(y0, 1), mults_128b);
  }
  if (len & 16) {
    x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)p), mults_128b);
    p += 16;
  }
#endif
less_than_16_remaining:
  len &= 15;

  if (len)
    x0 = fold_lessthan16bytes(x0, p, len, mults_128b);
#if USE_AVX512
reduce_x0:
#endif

  x0 = _mm_xor_si128(_mm_clmulepi64_si128(x0, mults_128b, 0x10),
                     _mm_bsrli_si128(x0, 8));
  x1 = _mm_clmulepi64_si128(x0, barrett_reduction_constants, 0x00);
  x1 = _mm_clmulepi64_si128(x1, barrett_reduction_constants, 0x10);
  x0 = _mm_xor_si128(x0, x1);
  return _mm_extract_epi32(x0, 2);
}

#undef vec_t
#undef fold_vec
#undef VLOADU
#undef VXOR
#undef M128I_TO_VEC
#undef MULTS
#undef MULTS_8V
#undef MULTS_4V
#undef MULTS_2V
#undef MULTS_1V
#undef fold_vec128
#undef fold_vec256
#undef fold_vec512
#undef fold_lessthan16bytes

#undef SUFFIX
#undef ATTRIBUTES
#undef VL
#undef USE_AVX512
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pclmul_template.h */

#endif

#if (GCC_PREREQ(10, 1) || CLANG_PREREQ(6, 0, 10000000) ||                      \
     MSVC_PREREQ(1920)) &&                                                     \
    !defined(LIBDEFLATE_ASSEMBLER_DOES_NOT_SUPPORT_VPCLMULQDQ)

#define crc32_x86_vpclmulqdq_avx512_vl256 crc32_x86_vpclmulqdq_avx512_vl256
#define SUFFIX _vpclmulqdq_avx512_vl256
#define ATTRIBUTES _target_attribute("vpclmulqdq,pclmul,avx512bw,avx512vl")
#define VL 32
#define USE_AVX512 1

/* Begin crc32_pclmul_template.h */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#include <immintrin.h>

// GCC provides __m128i_u as a builtin; MSVC/clang-MSVC need an alias.
#if defined(_MSC_VER) && !defined(LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED)
#define LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED 1
typedef __m128i __m128i_u;
typedef __m256i __m256i_u;
typedef __m512i __m512i_u;
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#ifndef SUFFIX
#define SUFFIX _pclmul_dummy
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")

#define VL 16
#define USE_AVX512 0

extern const u8 shift_tab[48];
#ifndef crc32_slice1
static u32 crc32_slice1(u32 crc, const u8 *data, size_t len) {

  (void)crc;
  (void)data;
  (void)len;
  return 0;
}
#endif
#endif

#if VL == 16
#define vec_t __m128i
#define fold_vec fold_vec128
#define VLOADU(p) _mm_loadu_si128((const __m128i_u *)(p))
#define VXOR(a, b) _mm_xor_si128((a), (b))
#define M128I_TO_VEC(a) a
#define MULTS_8V _mm_set_epi64x(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_4V _mm_set_epi64x(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_2V _mm_set_epi64x(CRC32_X223_MODG, CRC32_X287_MODG)
#define MULTS_1V _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG)
#elif VL == 32
#define vec_t __m256i
#define fold_vec fold_vec256
#define VLOADU(p) _mm256_loadu_si256((const __m256i_u *)(p))
#define VXOR(a, b) _mm256_xor_si256((a), (b))
#define M128I_TO_VEC(a) _mm256_zextsi128_si256(a)
#define MULTS(a, b) _mm256_set_epi64x(a, b, a, b)
#define MULTS_8V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_4V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_2V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_1V MULTS(CRC32_X223_MODG, CRC32_X287_MODG)
#elif VL == 64
#define vec_t __m512i
#define fold_vec fold_vec512
#define VLOADU(p) _mm512_loadu_si512((const __m512i_u *)(p))
#define VXOR(a, b) _mm512_xor_si512((a), (b))
#define M128I_TO_VEC(a) _mm512_zextsi128_si512(a)
#define MULTS(a, b) _mm512_set_epi64(a, b, a, b, a, b, a, b)
#define MULTS_8V MULTS(CRC32_X4063_MODG, CRC32_X4127_MODG)
#define MULTS_4V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_2V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_1V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#else
#error "unsupported vector length"
#endif

#undef fold_vec128
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_vec128)(__m128i src, __m128i dst, __m128i mults) {

  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x00));
  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x11));
  return dst;
}
#define fold_vec128 ADD_SUFFIX(fold_vec128)

#if VL >= 32
#undef fold_vec256
static inline ATTRIBUTES
    __m256i ADD_SUFFIX(fold_vec256)(__m256i src, __m256i dst, __m256i mults) {

#if USE_AVX512

  return _mm256_ternarylogic_epi32(_mm256_clmulepi64_epi128(src, mults, 0x00),
                                   _mm256_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
#else
  return _mm256_xor_si256(
      _mm256_xor_si256(dst, _mm256_clmulepi64_epi128(src, mults, 0x00)),
      _mm256_clmulepi64_epi128(src, mults, 0x11));
#endif
}
#define fold_vec256 ADD_SUFFIX(fold_vec256)
#endif

#if VL >= 64
#undef fold_vec512
static inline ATTRIBUTES
    __m512i ADD_SUFFIX(fold_vec512)(__m512i src, __m512i dst, __m512i mults) {

  return _mm512_ternarylogic_epi32(_mm512_clmulepi64_epi128(src, mults, 0x00),
                                   _mm512_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
}
#define fold_vec512 ADD_SUFFIX(fold_vec512)
#endif

#undef fold_lessthan16bytes
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_lessthan16bytes)(__m128i x, const u8 *p, size_t len,
                                             __m128i mults_128b) {

  __m128i lshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len]);
  __m128i rshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len + 16]);
  __m128i x0, x1;

  x0 = _mm_shuffle_epi8(x, lshift);

  x1 = _mm_blendv_epi8(_mm_shuffle_epi8(x, rshift),
                       _mm_loadu_si128((const __m128i_u *)(p + len - 16)),

                       rshift);

  return fold_vec128(x0, x1, mults_128b);
}
#define fold_lessthan16bytes ADD_SUFFIX(fold_lessthan16bytes)

static ATTRIBUTES MAYBE_UNUSED u32 ADD_SUFFIX(crc32_x86)(u32 crc, const u8 *p,
                                                         size_t len) {

  const vec_t mults_8v = MULTS_8V;
  const vec_t mults_4v = MULTS_4V;
  const vec_t mults_2v = MULTS_2V;
  const vec_t mults_1v = MULTS_1V;
  const __m128i mults_128b = _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG);
  const __m128i barrett_reduction_constants =
      _mm_set_epi64x(CRC32_BARRETT_CONSTANT_2, CRC32_BARRETT_CONSTANT_1);
  vec_t v0, v1, v2, v3, v4, v5, v6, v7;
  __m128i x0 = _mm_cvtsi32_si128(crc);
  __m128i x1;

  if (len < 8 * VL) {
    if (len < VL) {
      STATIC_ASSERT(VL == 16 || VL == 32 || VL == 64);
      if (len < 16) {
#if USE_AVX512
        if (len < 4)
          return crc32_slice1(crc, p, len);

        x0 = _mm_xor_si128(x0, _mm_maskz_loadu_epi8((1 << len) - 1, p));
        x0 = _mm_shuffle_epi8(
            x0, _mm_loadu_si128((const __m128i_u *)&shift_tab[len]));
        goto reduce_x0;
#else
        return crc32_slice1(crc, p, len);
#endif
      }

      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      if (len >= 32) {
        x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 16)),
                         mults_128b);
        if (len >= 48)
          x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 32)),
                           mults_128b);
      }
      p += len & ~15;
      goto less_than_16_remaining;
    }
    v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    if (len < 2 * VL) {
      p += VL;
      goto less_than_vl_remaining;
    }
    v1 = VLOADU(p + 1 * VL);
    if (len < 4 * VL) {
      p += 2 * VL;
      goto less_than_2vl_remaining;
    }
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    p += 4 * VL;
  } else {

    if (len > 65536 && ((uintptr_t)p & (VL - 1))) {
      size_t align = -(uintptr_t)p & (VL - 1);

      len -= align;
      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      p += 16;
      if (align & 15) {
        x0 = fold_lessthan16bytes(x0, p, align & 15, mults_128b);
        p += align & 15;
        align &= ~15;
      }
      while (align) {
        x0 = fold_vec128(x0, *(const __m128i *)p, mults_128b);
        p += 16;
        align -= 16;
      }
      v0 = M128I_TO_VEC(x0);
#if VL == 32
      v0 = _mm256_inserti128_si256(v0, *(const __m128i *)p, 1);
#elif VL == 64
      v0 = _mm512_inserti32x4(v0, *(const __m128i *)p, 1);
      v0 = _mm512_inserti64x4(v0, *(const __m256i *)(p + 16), 1);
#endif
      p -= 16;
    } else {
      v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    }
    v1 = VLOADU(p + 1 * VL);
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    v4 = VLOADU(p + 4 * VL);
    v5 = VLOADU(p + 5 * VL);
    v6 = VLOADU(p + 6 * VL);
    v7 = VLOADU(p + 7 * VL);
    p += 8 * VL;

    while (len >= 16 * VL) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_8v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_8v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_8v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_8v);
      v4 = fold_vec(v4, VLOADU(p + 4 * VL), mults_8v);
      v5 = fold_vec(v5, VLOADU(p + 5 * VL), mults_8v);
      v6 = fold_vec(v6, VLOADU(p + 6 * VL), mults_8v);
      v7 = fold_vec(v7, VLOADU(p + 7 * VL), mults_8v);
      p += 8 * VL;
      len -= 8 * VL;
    }

    v0 = fold_vec(v0, v4, mults_4v);
    v1 = fold_vec(v1, v5, mults_4v);
    v2 = fold_vec(v2, v6, mults_4v);
    v3 = fold_vec(v3, v7, mults_4v);
    if (len & (4 * VL)) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_4v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_4v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_4v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_4v);
      p += 4 * VL;
    }
  }

  v0 = fold_vec(v0, v2, mults_2v);
  v1 = fold_vec(v1, v3, mults_2v);
  if (len & (2 * VL)) {
    v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_2v);
    v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_2v);
    p += 2 * VL;
  }
less_than_2vl_remaining:

  v0 = fold_vec(v0, v1, mults_1v);
  if (len & VL) {
    v0 = fold_vec(v0, VLOADU(p), mults_1v);
    p += VL;
  }
less_than_vl_remaining:

#if VL == 16
  x0 = v0;
#else
  {
#if VL == 32
    __m256i y0 = v0;
#else
    const __m256i mults_256b = _mm256_set_epi64x(
        CRC32_X223_MODG, CRC32_X287_MODG, CRC32_X223_MODG, CRC32_X287_MODG);
    __m256i y0 = fold_vec256(_mm512_extracti64x4_epi64(v0, 0),
                             _mm512_extracti64x4_epi64(v0, 1), mults_256b);
    if (len & 32) {
      y0 =
          fold_vec256(y0, _mm256_loadu_si256((const __m256i_u *)p), mults_256b);
      p += 32;
    }
#endif
    x0 = fold_vec128(_mm256_extracti128_si256(y0, 0),
                     _mm256_extracti128_si256(y0, 1), mults_128b);
  }
  if (len & 16) {
    x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)p), mults_128b);
    p += 16;
  }
#endif
less_than_16_remaining:
  len &= 15;

  if (len)
    x0 = fold_lessthan16bytes(x0, p, len, mults_128b);
#if USE_AVX512
reduce_x0:
#endif

  x0 = _mm_xor_si128(_mm_clmulepi64_si128(x0, mults_128b, 0x10),
                     _mm_bsrli_si128(x0, 8));
  x1 = _mm_clmulepi64_si128(x0, barrett_reduction_constants, 0x00);
  x1 = _mm_clmulepi64_si128(x1, barrett_reduction_constants, 0x10);
  x0 = _mm_xor_si128(x0, x1);
  return _mm_extract_epi32(x0, 2);
}

#undef vec_t
#undef fold_vec
#undef VLOADU
#undef VXOR
#undef M128I_TO_VEC
#undef MULTS
#undef MULTS_8V
#undef MULTS_4V
#undef MULTS_2V
#undef MULTS_1V
#undef fold_vec128
#undef fold_vec256
#undef fold_vec512
#undef fold_lessthan16bytes

#undef SUFFIX
#undef ATTRIBUTES
#undef VL
#undef USE_AVX512
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pclmul_template.h */

#define crc32_x86_vpclmulqdq_avx512_vl512 crc32_x86_vpclmulqdq_avx512_vl512
#define SUFFIX _vpclmulqdq_avx512_vl512
#define ATTRIBUTES _target_attribute("vpclmulqdq,pclmul,avx512bw,avx512vl")
#define VL 64
#define USE_AVX512 1

/* Begin crc32_pclmul_template.h */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) ||             \
    defined(_M_IX86)

#include <immintrin.h>

// GCC provides __m128i_u as a builtin; MSVC/clang-MSVC need an alias.
#if defined(_MSC_VER) && !defined(LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED)
#define LIBDEFLATE_MSVC_UNALIGNED_VEC_TYPES_DEFINED 1
typedef __m128i __m128i_u;
typedef __m256i __m256i_u;
typedef __m512i __m512i_u;
#endif

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define ADD_SUFFIX(name) CONCAT(name, SUFFIX)

#ifndef SUFFIX
#define SUFFIX _pclmul_dummy
#define ATTRIBUTES _target_attribute("pclmul,sse4.1")

#define VL 16
#define USE_AVX512 0

extern const u8 shift_tab[48];
#ifndef crc32_slice1
static u32 crc32_slice1(u32 crc, const u8 *data, size_t len) {

  (void)crc;
  (void)data;
  (void)len;
  return 0;
}
#endif
#endif

#if VL == 16
#define vec_t __m128i
#define fold_vec fold_vec128
#define VLOADU(p) _mm_loadu_si128((const __m128i_u *)(p))
#define VXOR(a, b) _mm_xor_si128((a), (b))
#define M128I_TO_VEC(a) a
#define MULTS_8V _mm_set_epi64x(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_4V _mm_set_epi64x(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_2V _mm_set_epi64x(CRC32_X223_MODG, CRC32_X287_MODG)
#define MULTS_1V _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG)
#elif VL == 32
#define vec_t __m256i
#define fold_vec fold_vec256
#define VLOADU(p) _mm256_loadu_si256((const __m256i_u *)(p))
#define VXOR(a, b) _mm256_xor_si256((a), (b))
#define M128I_TO_VEC(a) _mm256_zextsi128_si256(a)
#define MULTS(a, b) _mm256_set_epi64x(a, b, a, b)
#define MULTS_8V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_4V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_2V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#define MULTS_1V MULTS(CRC32_X223_MODG, CRC32_X287_MODG)
#elif VL == 64
#define vec_t __m512i
#define fold_vec fold_vec512
#define VLOADU(p) _mm512_loadu_si512((const __m512i_u *)(p))
#define VXOR(a, b) _mm512_xor_si512((a), (b))
#define M128I_TO_VEC(a) _mm512_zextsi128_si512(a)
#define MULTS(a, b) _mm512_set_epi64(a, b, a, b, a, b, a, b)
#define MULTS_8V MULTS(CRC32_X4063_MODG, CRC32_X4127_MODG)
#define MULTS_4V MULTS(CRC32_X2015_MODG, CRC32_X2079_MODG)
#define MULTS_2V MULTS(CRC32_X991_MODG, CRC32_X1055_MODG)
#define MULTS_1V MULTS(CRC32_X479_MODG, CRC32_X543_MODG)
#else
#error "unsupported vector length"
#endif

#undef fold_vec128
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_vec128)(__m128i src, __m128i dst, __m128i mults) {

  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x00));
  dst = _mm_xor_si128(dst, _mm_clmulepi64_si128(src, mults, 0x11));
  return dst;
}
#define fold_vec128 ADD_SUFFIX(fold_vec128)

#if VL >= 32
#undef fold_vec256
static inline ATTRIBUTES
    __m256i ADD_SUFFIX(fold_vec256)(__m256i src, __m256i dst, __m256i mults) {

#if USE_AVX512

  return _mm256_ternarylogic_epi32(_mm256_clmulepi64_epi128(src, mults, 0x00),
                                   _mm256_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
#else
  return _mm256_xor_si256(
      _mm256_xor_si256(dst, _mm256_clmulepi64_epi128(src, mults, 0x00)),
      _mm256_clmulepi64_epi128(src, mults, 0x11));
#endif
}
#define fold_vec256 ADD_SUFFIX(fold_vec256)
#endif

#if VL >= 64
#undef fold_vec512
static inline ATTRIBUTES
    __m512i ADD_SUFFIX(fold_vec512)(__m512i src, __m512i dst, __m512i mults) {

  return _mm512_ternarylogic_epi32(_mm512_clmulepi64_epi128(src, mults, 0x00),
                                   _mm512_clmulepi64_epi128(src, mults, 0x11),
                                   dst, 0x96);
}
#define fold_vec512 ADD_SUFFIX(fold_vec512)
#endif

#undef fold_lessthan16bytes
static inline ATTRIBUTES
    __m128i ADD_SUFFIX(fold_lessthan16bytes)(__m128i x, const u8 *p, size_t len,
                                             __m128i mults_128b) {

  __m128i lshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len]);
  __m128i rshift = _mm_loadu_si128((const __m128i_u *)&shift_tab[len + 16]);
  __m128i x0, x1;

  x0 = _mm_shuffle_epi8(x, lshift);

  x1 = _mm_blendv_epi8(_mm_shuffle_epi8(x, rshift),
                       _mm_loadu_si128((const __m128i_u *)(p + len - 16)),

                       rshift);

  return fold_vec128(x0, x1, mults_128b);
}
#define fold_lessthan16bytes ADD_SUFFIX(fold_lessthan16bytes)

static ATTRIBUTES MAYBE_UNUSED u32 ADD_SUFFIX(crc32_x86)(u32 crc, const u8 *p,
                                                         size_t len) {

  const vec_t mults_8v = MULTS_8V;
  const vec_t mults_4v = MULTS_4V;
  const vec_t mults_2v = MULTS_2V;
  const vec_t mults_1v = MULTS_1V;
  const __m128i mults_128b = _mm_set_epi64x(CRC32_X95_MODG, CRC32_X159_MODG);
  const __m128i barrett_reduction_constants =
      _mm_set_epi64x(CRC32_BARRETT_CONSTANT_2, CRC32_BARRETT_CONSTANT_1);
  vec_t v0, v1, v2, v3, v4, v5, v6, v7;
  __m128i x0 = _mm_cvtsi32_si128(crc);
  __m128i x1;

  if (len < 8 * VL) {
    if (len < VL) {
      STATIC_ASSERT(VL == 16 || VL == 32 || VL == 64);
      if (len < 16) {
#if USE_AVX512
        if (len < 4)
          return crc32_slice1(crc, p, len);

        x0 = _mm_xor_si128(x0, _mm_maskz_loadu_epi8((1 << len) - 1, p));
        x0 = _mm_shuffle_epi8(
            x0, _mm_loadu_si128((const __m128i_u *)&shift_tab[len]));
        goto reduce_x0;
#else
        return crc32_slice1(crc, p, len);
#endif
      }

      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      if (len >= 32) {
        x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 16)),
                         mults_128b);
        if (len >= 48)
          x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)(p + 32)),
                           mults_128b);
      }
      p += len & ~15;
      goto less_than_16_remaining;
    }
    v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    if (len < 2 * VL) {
      p += VL;
      goto less_than_vl_remaining;
    }
    v1 = VLOADU(p + 1 * VL);
    if (len < 4 * VL) {
      p += 2 * VL;
      goto less_than_2vl_remaining;
    }
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    p += 4 * VL;
  } else {

    if (len > 65536 && ((uintptr_t)p & (VL - 1))) {
      size_t align = -(uintptr_t)p & (VL - 1);

      len -= align;
      x0 = _mm_xor_si128(_mm_loadu_si128((const __m128i_u *)p), x0);
      p += 16;
      if (align & 15) {
        x0 = fold_lessthan16bytes(x0, p, align & 15, mults_128b);
        p += align & 15;
        align &= ~15;
      }
      while (align) {
        x0 = fold_vec128(x0, *(const __m128i *)p, mults_128b);
        p += 16;
        align -= 16;
      }
      v0 = M128I_TO_VEC(x0);
#if VL == 32
      v0 = _mm256_inserti128_si256(v0, *(const __m128i *)p, 1);
#elif VL == 64
      v0 = _mm512_inserti32x4(v0, *(const __m128i *)p, 1);
      v0 = _mm512_inserti64x4(v0, *(const __m256i *)(p + 16), 1);
#endif
      p -= 16;
    } else {
      v0 = VXOR(VLOADU(p), M128I_TO_VEC(x0));
    }
    v1 = VLOADU(p + 1 * VL);
    v2 = VLOADU(p + 2 * VL);
    v3 = VLOADU(p + 3 * VL);
    v4 = VLOADU(p + 4 * VL);
    v5 = VLOADU(p + 5 * VL);
    v6 = VLOADU(p + 6 * VL);
    v7 = VLOADU(p + 7 * VL);
    p += 8 * VL;

    while (len >= 16 * VL) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_8v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_8v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_8v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_8v);
      v4 = fold_vec(v4, VLOADU(p + 4 * VL), mults_8v);
      v5 = fold_vec(v5, VLOADU(p + 5 * VL), mults_8v);
      v6 = fold_vec(v6, VLOADU(p + 6 * VL), mults_8v);
      v7 = fold_vec(v7, VLOADU(p + 7 * VL), mults_8v);
      p += 8 * VL;
      len -= 8 * VL;
    }

    v0 = fold_vec(v0, v4, mults_4v);
    v1 = fold_vec(v1, v5, mults_4v);
    v2 = fold_vec(v2, v6, mults_4v);
    v3 = fold_vec(v3, v7, mults_4v);
    if (len & (4 * VL)) {
      v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_4v);
      v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_4v);
      v2 = fold_vec(v2, VLOADU(p + 2 * VL), mults_4v);
      v3 = fold_vec(v3, VLOADU(p + 3 * VL), mults_4v);
      p += 4 * VL;
    }
  }

  v0 = fold_vec(v0, v2, mults_2v);
  v1 = fold_vec(v1, v3, mults_2v);
  if (len & (2 * VL)) {
    v0 = fold_vec(v0, VLOADU(p + 0 * VL), mults_2v);
    v1 = fold_vec(v1, VLOADU(p + 1 * VL), mults_2v);
    p += 2 * VL;
  }
less_than_2vl_remaining:

  v0 = fold_vec(v0, v1, mults_1v);
  if (len & VL) {
    v0 = fold_vec(v0, VLOADU(p), mults_1v);
    p += VL;
  }
less_than_vl_remaining:

#if VL == 16
  x0 = v0;
#else
  {
#if VL == 32
    __m256i y0 = v0;
#else
    const __m256i mults_256b = _mm256_set_epi64x(
        CRC32_X223_MODG, CRC32_X287_MODG, CRC32_X223_MODG, CRC32_X287_MODG);
    __m256i y0 = fold_vec256(_mm512_extracti64x4_epi64(v0, 0),
                             _mm512_extracti64x4_epi64(v0, 1), mults_256b);
    if (len & 32) {
      y0 =
          fold_vec256(y0, _mm256_loadu_si256((const __m256i_u *)p), mults_256b);
      p += 32;
    }
#endif
    x0 = fold_vec128(_mm256_extracti128_si256(y0, 0),
                     _mm256_extracti128_si256(y0, 1), mults_128b);
  }
  if (len & 16) {
    x0 = fold_vec128(x0, _mm_loadu_si128((const __m128i_u *)p), mults_128b);
    p += 16;
  }
#endif
less_than_16_remaining:
  len &= 15;

  if (len)
    x0 = fold_lessthan16bytes(x0, p, len, mults_128b);
#if USE_AVX512
reduce_x0:
#endif

  x0 = _mm_xor_si128(_mm_clmulepi64_si128(x0, mults_128b, 0x10),
                     _mm_bsrli_si128(x0, 8));
  x1 = _mm_clmulepi64_si128(x0, barrett_reduction_constants, 0x00);
  x1 = _mm_clmulepi64_si128(x1, barrett_reduction_constants, 0x10);
  x0 = _mm_xor_si128(x0, x1);
  return _mm_extract_epi32(x0, 2);
}

#undef vec_t
#undef fold_vec
#undef VLOADU
#undef VXOR
#undef M128I_TO_VEC
#undef MULTS
#undef MULTS_8V
#undef MULTS_4V
#undef MULTS_2V
#undef MULTS_1V
#undef fold_vec128
#undef fold_vec256
#undef fold_vec512
#undef fold_lessthan16bytes

#undef SUFFIX
#undef ATTRIBUTES
#undef VL
#undef USE_AVX512
#undef CONCAT_IMPL
#undef CONCAT
#undef ADD_SUFFIX
#endif

/* End crc32_pclmul_template.h */

#endif

static inline crc32_func_t arch_select_crc32_func(void) {
  const u32 features MAYBE_UNUSED = get_x86_cpu_features();

#ifdef crc32_x86_vpclmulqdq_avx512_vl512
  if ((features & X86_CPU_FEATURE_ZMM) && HAVE_VPCLMULQDQ(features) &&
      HAVE_PCLMULQDQ(features) && HAVE_AVX512BW(features) &&
      HAVE_AVX512VL(features))
    return crc32_x86_vpclmulqdq_avx512_vl512;
#endif
#ifdef crc32_x86_vpclmulqdq_avx512_vl256
  if (HAVE_VPCLMULQDQ(features) && HAVE_PCLMULQDQ(features) &&
      HAVE_AVX512BW(features) && HAVE_AVX512VL(features))
    return crc32_x86_vpclmulqdq_avx512_vl256;
#endif
#ifdef crc32_x86_vpclmulqdq_avx2
  if (HAVE_VPCLMULQDQ(features) && HAVE_PCLMULQDQ(features) &&
      HAVE_AVX2(features))
    return crc32_x86_vpclmulqdq_avx2;
#endif
#ifdef crc32_x86_pclmulqdq_avx
  if (HAVE_PCLMULQDQ(features) && HAVE_AVX(features))
    return crc32_x86_pclmulqdq_avx;
#endif
#ifdef crc32_x86_pclmulqdq
  if (HAVE_PCLMULQDQ(features))
    return crc32_x86_pclmulqdq;
#endif
  return NULL;
}
#define arch_select_crc32_func arch_select_crc32_func

#endif

#endif

/* End crc32_impl_x86.h */

#endif

#ifndef DEFAULT_IMPL
#define DEFAULT_IMPL crc32_slice8
#endif

#ifdef arch_select_crc32_func
static u32 dispatch_crc32(u32 crc, const u8 *data, size_t len);

static inline volatile crc32_func_t *crc32_impl_ptr(void) {
  static volatile crc32_func_t implementation = dispatch_crc32;
  return &implementation;
}

static u32 dispatch_crc32(u32 crc, const u8 *data, size_t len) {
  crc32_func_t implementation = arch_select_crc32_func();

  if (implementation == 0) {
    implementation = DEFAULT_IMPL;
  }

  *crc32_impl_ptr() = implementation;
  return implementation(crc, data, len);
}
#endif

LIBDEFLATEAPI u32 libdeflate_crc32(u32 crc, const void *buffer, size_t len) {
  if (buffer == 0) {
    return 0;
  }
#ifdef arch_select_crc32_func
  return ~(*crc32_impl_ptr())(~crc, buffer, len);
#else
  return ~DEFAULT_IMPL(~crc, buffer, len);
#endif
}

/* End crc32.c */

/* Begin gzip_compress.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * gzip_compress.c - compress with a gzip wrapper
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */




/* Begin gzip_constants.h */


#ifndef LIB_GZIP_CONSTANTS_H
#define LIB_GZIP_CONSTANTS_H

#define GZIP_MIN_HEADER_SIZE 10
#define GZIP_FOOTER_SIZE 8
#define GZIP_MIN_OVERHEAD (GZIP_MIN_HEADER_SIZE + GZIP_FOOTER_SIZE)

#define GZIP_ID1 0x1F
#define GZIP_ID2 0x8B

#define GZIP_CM_DEFLATE 8

#define GZIP_MTIME_UNAVAILABLE 0

#define GZIP_XFL_SLOWEST_COMPRESSION 0x02
#define GZIP_XFL_FASTEST_COMPRESSION 0x04

#define GZIP_OS_UNKNOWN 255

#endif

/* End gzip_constants.h */

#include "libdeflate.h"

#include <stddef.h>

LIBDEFLATEAPI size_t libdeflate_gzip_compress(
    struct libdeflate_compressor *compressor, const void *in, size_t in_nbytes,
    void *out, size_t out_nbytes_avail) {
  u8 *out_next = out;
  unsigned compression_level = 0;
  u8 xfl = 0;
  size_t deflate_size = 0;

  if (out_nbytes_avail <= GZIP_MIN_OVERHEAD) {
    return 0;
  }

  *out_next++ = GZIP_ID1;

  *out_next++ = GZIP_ID2;

  *out_next++ = GZIP_CM_DEFLATE;

  *out_next++ = 0;

  put_unaligned_le32(GZIP_MTIME_UNAVAILABLE, out_next);
  out_next += 4;

  xfl = 0;
  compression_level = libdeflate_get_compression_level(compressor);
  if (compression_level < 2) {
    xfl = GZIP_XFL_FASTEST_COMPRESSION;
  } else if (compression_level >= 8) {
    xfl = GZIP_XFL_SLOWEST_COMPRESSION;
  }
  *out_next++ = xfl;

  *out_next++ = GZIP_OS_UNKNOWN;

  deflate_size =
      libdeflate_deflate_compress(compressor, in, in_nbytes, out_next,
                                  out_nbytes_avail - GZIP_MIN_OVERHEAD);
  if (deflate_size == 0) {
    return 0;
  }
  out_next += deflate_size;

  put_unaligned_le32(libdeflate_crc32(0, in, in_nbytes), out_next);
  out_next += 4;

  put_unaligned_le32((u32)in_nbytes, out_next);
  out_next += 4;

  return out_next - (u8 *)out;
}

LIBDEFLATEAPI size_t libdeflate_gzip_compress_bound(
    struct libdeflate_compressor *compressor, size_t in_nbytes) {
  return GZIP_MIN_OVERHEAD +
         libdeflate_deflate_compress_bound(compressor, in_nbytes);
}

/* End gzip_compress.c */
