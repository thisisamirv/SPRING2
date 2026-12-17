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

static const u32 crc32_mults_for_chunklen[][CRC32_NUM_CHUNKS - 1] MAYBE_UNUSED =

    {
        {0},

        {
            0xd31343ea,
            0xe95c1271,
            0x910eeec1,
        },

        {
            0x1d6708a0,
            0x0c30f51d,
            0xe95c1271,
        },

        {
            0xdb3839f3,
            0x1d6708a0,
            0xd31343ea,
        },

        {
            0x1753ab84,
            0xbbf2f6d6,
            0x0c30f51d,
        },

        {
            0x3796455c,
            0xb8e0e4a8,
            0xc352f6de,
        },

        {
            0x3954de39,
            0x1753ab84,
            0x1d6708a0,
        },

        {
            0x632d78c5,
            0x3fc33de4,
            0x9a1b53c8,
        },

        {
            0xa0decef3,
            0x7b4aa8b7,
            0xbbf2f6d6,
        },

        {
            0xe9c09bb0,
            0x3954de39,
            0xdb3839f3,
        },

        {
            0xd51917a4,
            0xcae68461,
            0xb8e0e4a8,
        },

        {
            0x154a8a62,
            0x41e7589c,
            0x3e9a43cd,
        },

        {
            0xf196555d,
            0xa0decef3,
            0x1753ab84,
        },

        {
            0x8eec2999,
            0xefb0a128,
            0x6044fbb0,
        },

        {
            0x27892abf,
            0x48d72bb1,
            0x3fc33de4,
        },

        {
            0x77bc2419,
            0xd51917a4,
            0x3796455c,
        },

        {
            0xcea114a5,
            0x68c0a2c5,
            0x7b4aa8b7,
        },

        {
            0xa1077e85,
            0x188cc628,
            0x0c21f835,
        },

        {
            0xc5ed75e1,
            0xf196555d,
            0x3954de39,
        },

        {
            0xca4fba3f,
            0x0acfa26f,
            0x6cb21510,
        },

        {
            0xcf5bcdc4,
            0x4fae7fc0,
            0xcae68461,
        },

        {
            0xf36b9d16,
            0x27892abf,
            0x632d78c5,
        },

        {
            0xf76fd988,
            0xed5c39b1,
            0x41e7589c,
        },

        {
            0x6c45d92e,
            0xff809fcd,
            0x0c46baec,
        },

        {
            0x6116b82b,
            0xcea114a5,
            0xa0decef3,
        },

        {
            0x4d9899bb,
            0x9f9d8d9c,
            0x53deb236,
        },

        {
            0x3e7c93b9,
            0x6666b805,
            0xefb0a128,
        },

        {
            0x388b20ac,
            0xc5ed75e1,
            0xe9c09bb0,
        },

        {
            0x0956d953,
            0x97fbdb14,
            0x48d72bb1,
        },

        {
            0x55cb4dfe,
            0x1b37c832,
            0xc07331b3,
        },

        {
            0x52222fea,
            0xcf5bcdc4,
            0xd51917a4,
        },

        {
            0x0603989b,
            0xb03c8112,
            0x5e04b9a5,
        },

        {
            0x4470c029,
            0x2339d155,
            0x68c0a2c5,
        },

        {
            0xb6f35093,
            0xf76fd988,
            0x154a8a62,
        },

        {
            0xc46805ba,
            0x416f9449,
            0x188cc628,
        },

        {
            0xc3876592,
            0x4b809189,
            0xc35cf6e7,
        },

        {
            0x5b0c98b9,
            0x6116b82b,
            0xf196555d,
        },

        {
            0x30d13e5f,
            0x4c5a315a,
            0x8c224466,
        },

        {
            0x54afca53,
            0xbccfa2c1,
            0x0acfa26f,
        },

        {
            0x93102436,
            0x3e7c93b9,
            0x8eec2999,
        },

        {
            0xbd2655a8,
            0x3e116c9d,
            0x4fae7fc0,
        },

        {
            0x70cd7f26,
            0x408e57f2,
            0x1691be45,
        },

        {
            0x2d546c53,
            0x0956d953,
            0x27892abf,
        },

        {
            0xb53410a8,
            0x42ebf0ad,
            0x161f3c12,
        },

        {
            0x67a93f75,
            0xcf3233e4,
            0xed5c39b1,
        },

        {
            0x9830ac33,
            0x52222fea,
            0x77bc2419,
        },

        {
            0xb0b6fc3e,
            0x2fde73f8,
            0xff809fcd,
        },

        {
            0x84170f16,
            0xced90d99,
            0x30de0f98,
        },

        {
            0xd7017a0c,
            0x4470c029,
            0xcea114a5,
        },

        {
            0xadb25de6,
            0x84f40beb,
            0x2b7e0e1b,
        },

        {
            0x8282fddc,
            0xec855937,
            0x9f9d8d9c,
        },

        {
            0x46362bee,
            0xc46805ba,
            0xa1077e85,
        },

        {
            0xb9077a01,
            0xdf7a24ac,
            0x6666b805,
        },

        {
            0xf51d9bc6,
            0x2b52dc39,
            0x7e774cf6,
        },

        {
            0x4ca19a29,
            0x5b0c98b9,
            0xc5ed75e1,
        },

        {
            0xdc0fc3fc,
            0xb939fcdf,
            0x3678fed2,
        },

        {
            0x63c3d167,
            0x70f9947d,
            0x97fbdb14,
        },

        {
            0x5851d254,
            0x54afca53,
            0xca4fba3f,
        },

        {
            0xfeacf2a1,
            0x7a3c0a6a,
            0x1b37c832,
        },

        {
            0x93b7edc8,
            0x1fea4d2a,
            0x58fa96ee,
        },

        {
            0x5539e44a,
            0xbd2655a8,
            0xcf5bcdc4,
        },

        {
            0xde32a3d2,
            0x4ff61aa1,
            0x6a6a3694,
        },

        {
            0xf0baeeb6,
            0x7ae2f6f4,
            0xb03c8112,
        },

        {
            0xbe15887f,
            0x2d546c53,
            0xf36b9d16,
        },

        {
            0x64f34a05,
            0xe0ee5efe,
            0x2339d155,
        },

        {
            0x1b6d1aea,
            0xfeafb67c,
            0x4fb001a8,
        },

        {
            0x82adb0b8,
            0x67a93f75,
            0xf76fd988,
        },

        {
            0x694587c7,
            0x3b34408b,
            0xeccb2978,
        },

        {
            0xd2fc57c3,
            0x07fcf8c6,
            0x416f9449,
        },

        {
            0x9dd6837c,
            0xb0b6fc3e,
            0x6c45d92e,
        },

        {
            0x3a9d1f97,
            0xefd033b2,
            0x4b809189,
        },

        {
            0x1eee1d2a,
            0xf2a6e46e,
            0x55b4c814,
        },

        {
            0xb57c7728,
            0xd7017a0c,
            0x6116b82b,
        },

        {
            0xf2fc5d61,
            0x242aac86,
            0x05245cf0,
        },

        {
            0x26387824,
            0xc15c4ca5,
            0x4c5a315a,
        },

        {
            0x8c151e77,
            0x8282fddc,
            0x4d9899bb,
        },

        {
            0x8ea1f680,
            0xf5ff6cdd,
            0xbccfa2c1,
        },

        {
            0xe8cf3d2a,
            0x338b1fb1,
            0xeda61f70,
        },

        {
            0x21f15b59,
            0xb9077a01,
            0x3e7c93b9,
        },

        {
            0x6f68d64a,
            0x901b0161,
            0xb9fd3537,
        },

        {
            0x71b74d95,
            0xf5ddd5ad,
            0x3e116c9d,
        },

        {
            0x4c2e7261,
            0x4ca19a29,
            0x388b20ac,
        },

        {
            0x8a2d38e8,
            0xd27ee0a1,
            0x408e57f2,
        },

        {
            0x7e58ca17,
            0x69dfedd2,
            0x3a76805e,
        },

        {
            0xf997967f,
            0x63c3d167,
            0x0956d953,
        },

        {
            0x48215963,
            0x71e1dfe0,
            0x42a6d410,
        },

        {
            0xa704b94c,
            0x679f198a,
            0x42ebf0ad,
        },

        {
            0x1d699056,
            0xfeacf2a1,
            0x55cb4dfe,
        },

        {
            0x6800bcc5,
            0x16024f15,
            0xcf3233e4,
        },

        {
            0x2d48e4ca,
            0xbe61582f,
            0x46026283,
        },

        {
            0x4c4c2b55,
            0x5539e44a,
            0x52222fea,
        },

        {
            0xd8ce94cb,
            0xbc613c26,
            0x33776b4b,
        },

        {
            0xd0b5a02b,
            0x490d3cc6,
            0x2fde73f8,
        },

        {
            0xa223f7ec,
            0xf0baeeb6,
            0x0603989b,
        },

        {
            0x58de337a,
            0x3bf3d597,
            0xced90d99,
        },

        {
            0x37f5d8f4,
            0x4d5b699b,
            0xd7262e5f,
        },

        {
            0xfa8a435d,
            0x64f34a05,
            0x4470c029,
        },

        {
            0x238709fe,
            0x52e7458f,
            0x9a174cd3,
        },

        {
            0x9e1ba6f5,
            0xef0272f7,
            0x84f40beb,
        },

        {
            0xcd8b57fa,
            0x82adb0b8,
            0xb6f35093,
        },

        {
            0x0aed142f,
            0xb1650290,
            0xec855937,
        },

        {
            0xd1f064db,
            0x6e7340d3,
            0x5c28cb52,
        },

        {
            0x464ac895,
            0xd2fc57c3,
            0xc46805ba,
        },

        {
            0xa0e6beea,
            0xcfeec3d0,
            0x0225d214,
        },

        {
            0x78703ce0,
            0xc60f6075,
            0xdf7a24ac,
        },

        {
            0xfea48165,
            0x3a9d1f97,
            0xc3876592,
        },

        {
            0xdb89b8db,
            0xa6172211,
            0x2b52dc39,
        },

        {
            0x7ca03731,
            0x1db42849,
            0xc5df246e,
        },

        {
            0x8801d0aa,
            0xb57c7728,
            0x5b0c98b9,
        },

        {
            0xf89cd7f0,
            0xcc396a0b,
            0xdb799c51,
        },

        {
            0x1611a808,
            0xaeae6105,
            0xb939fcdf,
        },

        {
            0xe3cdb888,
            0x26387824,
            0x30d13e5f,
        },

        {
            0x552a4cf6,
            0xee2d04bb,
            0x70f9947d,
        },

        {
            0x85e248e9,
            0x0a79663f,
            0x53339cf7,
        },

        {
            0x1c61c3e9,
            0x8ea1f680,
            0x54afca53,
        },

        {
            0xb14cfc2b,
            0x2e073302,
            0x10897992,
        },

        {
            0x6ec444cc,
            0x9e819f13,
            0x7a3c0a6a,
        },

        {
            0xe2fa5f80,
            0x21f15b59,
            0x93102436,
        },

        {
            0x6d33f4c6,
            0x31a27455,
            0x1fea4d2a,
        },

        {
            0xb6dec609,
            0x4d437056,
            0x42eb1e2a,
        },

        {
            0x1846c518,
            0x71b74d95,
            0xbd2655a8,
        },

        {
            0x9f947f8a,
            0x2b501619,
            0xa4924b0e,
        },

        {
            0xb7442f4d,
            0xba30a5d8,
            0x4ff61aa1,
        },

        {
            0xe2c93242,
            0x8a2d38e8,
            0x70cd7f26,
        },

        {
            0xcd6863df,
            0x78fd88dc,
            0x7ae2f6f4,
        },

        {
            0xd512001d,
            0xe6612dff,
            0x5c4d0ca9,
        },

        {
            0x4e8d6b6c,
            0xf997967f,
            0x2d546c53,
        },

        {
            0xfa653ba1,
            0xc99014d4,
            0xa0c9fd27,
        },

        {
            0x49893408,
            0x29c2448b,
            0xe0ee5efe,
        },
};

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

static const u8 deflate_length_slot[DEFLATE_MAX_MATCH_LEN + 1] = {
    0,  0,  0,  0,  1,  2,  3,  4,  5,  6,  7,  8,  8,  9,  9,  10, 10, 11, 11,
    12, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15, 16, 16, 16,
    16, 16, 16, 16, 16, 17, 17, 17, 17, 17, 17, 17, 17, 18, 18, 18, 18, 18, 18,
    18, 18, 19, 19, 19, 19, 19, 19, 19, 19, 20, 20, 20, 20, 20, 20, 20, 20, 20,
    20, 20, 20, 20, 20, 20, 20, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21,
    21, 21, 21, 21, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22,
    22, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 24, 24,
    24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24,
    24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 25, 25, 25, 25, 25, 25, 25, 25,
    25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25, 25,
    25, 25, 25, 25, 25, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26,
    26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 27,
    27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27,
    27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 27, 28,
};

static const u8 deflate_offset_slot[256] = {
    0,  1,  2,  3,  4,  4,  5,  5,  6,  6,  6,  6,  7,  7,  7,  7,  8,  8,  8,
    8,  8,  8,  8,  8,  9,  9,  9,  9,  9,  9,  9,  9,  10, 10, 10, 10, 10, 10,
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
    12, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
    13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 14, 14, 14, 14, 14,
    14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14,
    14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14,
    14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14,
    14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15, 15,
};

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

static const u8 bitreverse_tab[256] = {
    0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0, 0x10, 0x90, 0x50, 0xd0,
    0x30, 0xb0, 0x70, 0xf0, 0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8,
    0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8, 0x04, 0x84, 0x44, 0xc4,
    0x24, 0xa4, 0x64, 0xe4, 0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
    0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec, 0x1c, 0x9c, 0x5c, 0xdc,
    0x3c, 0xbc, 0x7c, 0xfc, 0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2,
    0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2, 0x0a, 0x8a, 0x4a, 0xca,
    0x2a, 0xaa, 0x6a, 0xea, 0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
    0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x56, 0xd6,
    0x36, 0xb6, 0x76, 0xf6, 0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee,
    0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe, 0x01, 0x81, 0x41, 0xc1,
    0x21, 0xa1, 0x61, 0xe1, 0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
    0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9, 0x19, 0x99, 0x59, 0xd9,
    0x39, 0xb9, 0x79, 0xf9, 0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5,
    0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5, 0x0d, 0x8d, 0x4d, 0xcd,
    0x2d, 0xad, 0x6d, 0xed, 0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
    0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3, 0x13, 0x93, 0x53, 0xd3,
    0x33, 0xb3, 0x73, 0xf3, 0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb,
    0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb, 0x07, 0x87, 0x47, 0xc7,
    0x27, 0xa7, 0x67, 0xe7, 0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
    0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef, 0x1f, 0x9f, 0x5f, 0xdf,
    0x3f, 0xbf, 0x7f, 0xff,
};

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

static const u32 crc32_slice1_table[] MAYBE_UNUSED = {
    0x00000000, 0x77073096, 0xee0e612c, 0x990951ba, 0x076dc419, 0x706af48f,
    0xe963a535, 0x9e6495a3, 0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988,
    0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91, 0x1db71064, 0x6ab020f2,
    0xf3b97148, 0x84be41de, 0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
    0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec, 0x14015c4f, 0x63066cd9,
    0xfa0f3d63, 0x8d080df5, 0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172,
    0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b, 0x35b5a8fa, 0x42b2986c,
    0xdbbbc9d6, 0xacbcf940, 0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
    0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116, 0x21b4f4b5, 0x56b3c423,
    0xcfba9599, 0xb8bda50f, 0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924,
    0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d, 0x76dc4190, 0x01db7106,
    0x98d220bc, 0xefd5102a, 0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
    0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818, 0x7f6a0dbb, 0x086d3d2d,
    0x91646c97, 0xe6635c01, 0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e,
    0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457, 0x65b0d9c6, 0x12b7e950,
    0x8bbeb8ea, 0xfcb9887c, 0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
    0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2, 0x4adfa541, 0x3dd895d7,
    0xa4d1c46d, 0xd3d6f4fb, 0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0,
    0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9, 0x5005713c, 0x270241aa,
    0xbe0b1010, 0xc90c2086, 0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
    0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4, 0x59b33d17, 0x2eb40d81,
    0xb7bd5c3b, 0xc0ba6cad, 0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a,
    0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683, 0xe3630b12, 0x94643b84,
    0x0d6d6a3e, 0x7a6a5aa8, 0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
    0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe, 0xf762575d, 0x806567cb,
    0x196c3671, 0x6e6b06e7, 0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc,
    0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5, 0xd6d6a3e8, 0xa1d1937e,
    0x38d8c2c4, 0x4fdff252, 0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
    0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60, 0xdf60efc3, 0xa867df55,
    0x316e8eef, 0x4669be79, 0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236,
    0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f, 0xc5ba3bbe, 0xb2bd0b28,
    0x2bb45a92, 0x5cb36a04, 0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
    0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a, 0x9c0906a9, 0xeb0e363f,
    0x72076785, 0x05005713, 0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38,
    0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21, 0x86d3d2d4, 0xf1d4e242,
    0x68ddb3f8, 0x1fda836e, 0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
    0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c, 0x8f659eff, 0xf862ae69,
    0x616bffd3, 0x166ccf45, 0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2,
    0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db, 0xaed16a4a, 0xd9d65adc,
    0x40df0b66, 0x37d83bf0, 0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
    0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6, 0xbad03605, 0xcdd70693,
    0x54de5729, 0x23d967bf, 0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94,
    0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d,
};

static const u32 crc32_slice8_table[] MAYBE_UNUSED = {
    0x00000000, 0x77073096, 0xee0e612c, 0x990951ba, 0x076dc419, 0x706af48f,
    0xe963a535, 0x9e6495a3, 0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988,
    0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91, 0x1db71064, 0x6ab020f2,
    0xf3b97148, 0x84be41de, 0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
    0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec, 0x14015c4f, 0x63066cd9,
    0xfa0f3d63, 0x8d080df5, 0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172,
    0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b, 0x35b5a8fa, 0x42b2986c,
    0xdbbbc9d6, 0xacbcf940, 0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
    0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116, 0x21b4f4b5, 0x56b3c423,
    0xcfba9599, 0xb8bda50f, 0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924,
    0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d, 0x76dc4190, 0x01db7106,
    0x98d220bc, 0xefd5102a, 0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
    0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818, 0x7f6a0dbb, 0x086d3d2d,
    0x91646c97, 0xe6635c01, 0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e,
    0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457, 0x65b0d9c6, 0x12b7e950,
    0x8bbeb8ea, 0xfcb9887c, 0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
    0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2, 0x4adfa541, 0x3dd895d7,
    0xa4d1c46d, 0xd3d6f4fb, 0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0,
    0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9, 0x5005713c, 0x270241aa,
    0xbe0b1010, 0xc90c2086, 0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
    0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4, 0x59b33d17, 0x2eb40d81,
    0xb7bd5c3b, 0xc0ba6cad, 0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a,
    0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683, 0xe3630b12, 0x94643b84,
    0x0d6d6a3e, 0x7a6a5aa8, 0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
    0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe, 0xf762575d, 0x806567cb,
    0x196c3671, 0x6e6b06e7, 0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc,
    0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5, 0xd6d6a3e8, 0xa1d1937e,
    0x38d8c2c4, 0x4fdff252, 0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
    0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60, 0xdf60efc3, 0xa867df55,
    0x316e8eef, 0x4669be79, 0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236,
    0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f, 0xc5ba3bbe, 0xb2bd0b28,
    0x2bb45a92, 0x5cb36a04, 0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
    0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a, 0x9c0906a9, 0xeb0e363f,
    0x72076785, 0x05005713, 0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38,
    0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21, 0x86d3d2d4, 0xf1d4e242,
    0x68ddb3f8, 0x1fda836e, 0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
    0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c, 0x8f659eff, 0xf862ae69,
    0x616bffd3, 0x166ccf45, 0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2,
    0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db, 0xaed16a4a, 0xd9d65adc,
    0x40df0b66, 0x37d83bf0, 0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
    0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6, 0xbad03605, 0xcdd70693,
    0x54de5729, 0x23d967bf, 0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94,
    0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d, 0x00000000, 0x191b3141,
    0x32366282, 0x2b2d53c3, 0x646cc504, 0x7d77f445, 0x565aa786, 0x4f4196c7,
    0xc8d98a08, 0xd1c2bb49, 0xfaefe88a, 0xe3f4d9cb, 0xacb54f0c, 0xb5ae7e4d,
    0x9e832d8e, 0x87981ccf, 0x4ac21251, 0x53d92310, 0x78f470d3, 0x61ef4192,
    0x2eaed755, 0x37b5e614, 0x1c98b5d7, 0x05838496, 0x821b9859, 0x9b00a918,
    0xb02dfadb, 0xa936cb9a, 0xe6775d5d, 0xff6c6c1c, 0xd4413fdf, 0xcd5a0e9e,
    0x958424a2, 0x8c9f15e3, 0xa7b24620, 0xbea97761, 0xf1e8e1a6, 0xe8f3d0e7,
    0xc3de8324, 0xdac5b265, 0x5d5daeaa, 0x44469feb, 0x6f6bcc28, 0x7670fd69,
    0x39316bae, 0x202a5aef, 0x0b07092c, 0x121c386d, 0xdf4636f3, 0xc65d07b2,
    0xed705471, 0xf46b6530, 0xbb2af3f7, 0xa231c2b6, 0x891c9175, 0x9007a034,
    0x179fbcfb, 0x0e848dba, 0x25a9de79, 0x3cb2ef38, 0x73f379ff, 0x6ae848be,
    0x41c51b7d, 0x58de2a3c, 0xf0794f05, 0xe9627e44, 0xc24f2d87, 0xdb541cc6,
    0x94158a01, 0x8d0ebb40, 0xa623e883, 0xbf38d9c2, 0x38a0c50d, 0x21bbf44c,
    0x0a96a78f, 0x138d96ce, 0x5ccc0009, 0x45d73148, 0x6efa628b, 0x77e153ca,
    0xbabb5d54, 0xa3a06c15, 0x888d3fd6, 0x91960e97, 0xded79850, 0xc7cca911,
    0xece1fad2, 0xf5facb93, 0x7262d75c, 0x6b79e61d, 0x4054b5de, 0x594f849f,
    0x160e1258, 0x0f152319, 0x243870da, 0x3d23419b, 0x65fd6ba7, 0x7ce65ae6,
    0x57cb0925, 0x4ed03864, 0x0191aea3, 0x188a9fe2, 0x33a7cc21, 0x2abcfd60,
    0xad24e1af, 0xb43fd0ee, 0x9f12832d, 0x8609b26c, 0xc94824ab, 0xd05315ea,
    0xfb7e4629, 0xe2657768, 0x2f3f79f6, 0x362448b7, 0x1d091b74, 0x04122a35,
    0x4b53bcf2, 0x52488db3, 0x7965de70, 0x607eef31, 0xe7e6f3fe, 0xfefdc2bf,
    0xd5d0917c, 0xcccba03d, 0x838a36fa, 0x9a9107bb, 0xb1bc5478, 0xa8a76539,
    0x3b83984b, 0x2298a90a, 0x09b5fac9, 0x10aecb88, 0x5fef5d4f, 0x46f46c0e,
    0x6dd93fcd, 0x74c20e8c, 0xf35a1243, 0xea412302, 0xc16c70c1, 0xd8774180,
    0x9736d747, 0x8e2de606, 0xa500b5c5, 0xbc1b8484, 0x71418a1a, 0x685abb5b,
    0x4377e898, 0x5a6cd9d9, 0x152d4f1e, 0x0c367e5f, 0x271b2d9c, 0x3e001cdd,
    0xb9980012, 0xa0833153, 0x8bae6290, 0x92b553d1, 0xddf4c516, 0xc4eff457,
    0xefc2a794, 0xf6d996d5, 0xae07bce9, 0xb71c8da8, 0x9c31de6b, 0x852aef2a,
    0xca6b79ed, 0xd37048ac, 0xf85d1b6f, 0xe1462a2e, 0x66de36e1, 0x7fc507a0,
    0x54e85463, 0x4df36522, 0x02b2f3e5, 0x1ba9c2a4, 0x30849167, 0x299fa026,
    0xe4c5aeb8, 0xfdde9ff9, 0xd6f3cc3a, 0xcfe8fd7b, 0x80a96bbc, 0x99b25afd,
    0xb29f093e, 0xab84387f, 0x2c1c24b0, 0x350715f1, 0x1e2a4632, 0x07317773,
    0x4870e1b4, 0x516bd0f5, 0x7a468336, 0x635db277, 0xcbfad74e, 0xd2e1e60f,
    0xf9ccb5cc, 0xe0d7848d, 0xaf96124a, 0xb68d230b, 0x9da070c8, 0x84bb4189,
    0x03235d46, 0x1a386c07, 0x31153fc4, 0x280e0e85, 0x674f9842, 0x7e54a903,
    0x5579fac0, 0x4c62cb81, 0x8138c51f, 0x9823f45e, 0xb30ea79d, 0xaa1596dc,
    0xe554001b, 0xfc4f315a, 0xd7626299, 0xce7953d8, 0x49e14f17, 0x50fa7e56,
    0x7bd72d95, 0x62cc1cd4, 0x2d8d8a13, 0x3496bb52, 0x1fbbe891, 0x06a0d9d0,
    0x5e7ef3ec, 0x4765c2ad, 0x6c48916e, 0x7553a02f, 0x3a1236e8, 0x230907a9,
    0x0824546a, 0x113f652b, 0x96a779e4, 0x8fbc48a5, 0xa4911b66, 0xbd8a2a27,
    0xf2cbbce0, 0xebd08da1, 0xc0fdde62, 0xd9e6ef23, 0x14bce1bd, 0x0da7d0fc,
    0x268a833f, 0x3f91b27e, 0x70d024b9, 0x69cb15f8, 0x42e6463b, 0x5bfd777a,
    0xdc656bb5, 0xc57e5af4, 0xee530937, 0xf7483876, 0xb809aeb1, 0xa1129ff0,
    0x8a3fcc33, 0x9324fd72, 0x00000000, 0x01c26a37, 0x0384d46e, 0x0246be59,
    0x0709a8dc, 0x06cbc2eb, 0x048d7cb2, 0x054f1685, 0x0e1351b8, 0x0fd13b8f,
    0x0d9785d6, 0x0c55efe1, 0x091af964, 0x08d89353, 0x0a9e2d0a, 0x0b5c473d,
    0x1c26a370, 0x1de4c947, 0x1fa2771e, 0x1e601d29, 0x1b2f0bac, 0x1aed619b,
    0x18abdfc2, 0x1969b5f5, 0x1235f2c8, 0x13f798ff, 0x11b126a6, 0x10734c91,
    0x153c5a14, 0x14fe3023, 0x16b88e7a, 0x177ae44d, 0x384d46e0, 0x398f2cd7,
    0x3bc9928e, 0x3a0bf8b9, 0x3f44ee3c, 0x3e86840b, 0x3cc03a52, 0x3d025065,
    0x365e1758, 0x379c7d6f, 0x35dac336, 0x3418a901, 0x3157bf84, 0x3095d5b3,
    0x32d36bea, 0x331101dd, 0x246be590, 0x25a98fa7, 0x27ef31fe, 0x262d5bc9,
    0x23624d4c, 0x22a0277b, 0x20e69922, 0x2124f315, 0x2a78b428, 0x2bbade1f,
    0x29fc6046, 0x283e0a71, 0x2d711cf4, 0x2cb376c3, 0x2ef5c89a, 0x2f37a2ad,
    0x709a8dc0, 0x7158e7f7, 0x731e59ae, 0x72dc3399, 0x7793251c, 0x76514f2b,
    0x7417f172, 0x75d59b45, 0x7e89dc78, 0x7f4bb64f, 0x7d0d0816, 0x7ccf6221,
    0x798074a4, 0x78421e93, 0x7a04a0ca, 0x7bc6cafd, 0x6cbc2eb0, 0x6d7e4487,
    0x6f38fade, 0x6efa90e9, 0x6bb5866c, 0x6a77ec5b, 0x68315202, 0x69f33835,
    0x62af7f08, 0x636d153f, 0x612bab66, 0x60e9c151, 0x65a6d7d4, 0x6464bde3,
    0x662203ba, 0x67e0698d, 0x48d7cb20, 0x4915a117, 0x4b531f4e, 0x4a917579,
    0x4fde63fc, 0x4e1c09cb, 0x4c5ab792, 0x4d98dda5, 0x46c49a98, 0x4706f0af,
    0x45404ef6, 0x448224c1, 0x41cd3244, 0x400f5873, 0x4249e62a, 0x438b8c1d,
    0x54f16850, 0x55330267, 0x5775bc3e, 0x56b7d609, 0x53f8c08c, 0x523aaabb,
    0x507c14e2, 0x51be7ed5, 0x5ae239e8, 0x5b2053df, 0x5966ed86, 0x58a487b1,
    0x5deb9134, 0x5c29fb03, 0x5e6f455a, 0x5fad2f6d, 0xe1351b80, 0xe0f771b7,
    0xe2b1cfee, 0xe373a5d9, 0xe63cb35c, 0xe7fed96b, 0xe5b86732, 0xe47a0d05,
    0xef264a38, 0xeee4200f, 0xeca29e56, 0xed60f461, 0xe82fe2e4, 0xe9ed88d3,
    0xebab368a, 0xea695cbd, 0xfd13b8f0, 0xfcd1d2c7, 0xfe976c9e, 0xff5506a9,
    0xfa1a102c, 0xfbd87a1b, 0xf99ec442, 0xf85cae75, 0xf300e948, 0xf2c2837f,
    0xf0843d26, 0xf1465711, 0xf4094194, 0xf5cb2ba3, 0xf78d95fa, 0xf64fffcd,
    0xd9785d60, 0xd8ba3757, 0xdafc890e, 0xdb3ee339, 0xde71f5bc, 0xdfb39f8b,
    0xddf521d2, 0xdc374be5, 0xd76b0cd8, 0xd6a966ef, 0xd4efd8b6, 0xd52db281,
    0xd062a404, 0xd1a0ce33, 0xd3e6706a, 0xd2241a5d, 0xc55efe10, 0xc49c9427,
    0xc6da2a7e, 0xc7184049, 0xc25756cc, 0xc3953cfb, 0xc1d382a2, 0xc011e895,
    0xcb4dafa8, 0xca8fc59f, 0xc8c97bc6, 0xc90b11f1, 0xcc440774, 0xcd866d43,
    0xcfc0d31a, 0xce02b92d, 0x91af9640, 0x906dfc77, 0x922b422e, 0x93e92819,
    0x96a63e9c, 0x976454ab, 0x9522eaf2, 0x94e080c5, 0x9fbcc7f8, 0x9e7eadcf,
    0x9c381396, 0x9dfa79a1, 0x98b56f24, 0x99770513, 0x9b31bb4a, 0x9af3d17d,
    0x8d893530, 0x8c4b5f07, 0x8e0de15e, 0x8fcf8b69, 0x8a809dec, 0x8b42f7db,
    0x89044982, 0x88c623b5, 0x839a6488, 0x82580ebf, 0x801eb0e6, 0x81dcdad1,
    0x8493cc54, 0x8551a663, 0x8717183a, 0x86d5720d, 0xa9e2d0a0, 0xa820ba97,
    0xaa6604ce, 0xaba46ef9, 0xaeeb787c, 0xaf29124b, 0xad6fac12, 0xacadc625,
    0xa7f18118, 0xa633eb2f, 0xa4755576, 0xa5b73f41, 0xa0f829c4, 0xa13a43f3,
    0xa37cfdaa, 0xa2be979d, 0xb5c473d0, 0xb40619e7, 0xb640a7be, 0xb782cd89,
    0xb2cddb0c, 0xb30fb13b, 0xb1490f62, 0xb08b6555, 0xbbd72268, 0xba15485f,
    0xb853f606, 0xb9919c31, 0xbcde8ab4, 0xbd1ce083, 0xbf5a5eda, 0xbe9834ed,
    0x00000000, 0xb8bc6765, 0xaa09c88b, 0x12b5afee, 0x8f629757, 0x37def032,
    0x256b5fdc, 0x9dd738b9, 0xc5b428ef, 0x7d084f8a, 0x6fbde064, 0xd7018701,
    0x4ad6bfb8, 0xf26ad8dd, 0xe0df7733, 0x58631056, 0x5019579f, 0xe8a530fa,
    0xfa109f14, 0x42acf871, 0xdf7bc0c8, 0x67c7a7ad, 0x75720843, 0xcdce6f26,
    0x95ad7f70, 0x2d111815, 0x3fa4b7fb, 0x8718d09e, 0x1acfe827, 0xa2738f42,
    0xb0c620ac, 0x087a47c9, 0xa032af3e, 0x188ec85b, 0x0a3b67b5, 0xb28700d0,
    0x2f503869, 0x97ec5f0c, 0x8559f0e2, 0x3de59787, 0x658687d1, 0xdd3ae0b4,
    0xcf8f4f5a, 0x7733283f, 0xeae41086, 0x525877e3, 0x40edd80d, 0xf851bf68,
    0xf02bf8a1, 0x48979fc4, 0x5a22302a, 0xe29e574f, 0x7f496ff6, 0xc7f50893,
    0xd540a77d, 0x6dfcc018, 0x359fd04e, 0x8d23b72b, 0x9f9618c5, 0x272a7fa0,
    0xbafd4719, 0x0241207c, 0x10f48f92, 0xa848e8f7, 0x9b14583d, 0x23a83f58,
    0x311d90b6, 0x89a1f7d3, 0x1476cf6a, 0xaccaa80f, 0xbe7f07e1, 0x06c36084,
    0x5ea070d2, 0xe61c17b7, 0xf4a9b859, 0x4c15df3c, 0xd1c2e785, 0x697e80e0,
    0x7bcb2f0e, 0xc377486b, 0xcb0d0fa2, 0x73b168c7, 0x6104c729, 0xd9b8a04c,
    0x446f98f5, 0xfcd3ff90, 0xee66507e, 0x56da371b, 0x0eb9274d, 0xb6054028,
    0xa4b0efc6, 0x1c0c88a3, 0x81dbb01a, 0x3967d77f, 0x2bd27891, 0x936e1ff4,
    0x3b26f703, 0x839a9066, 0x912f3f88, 0x299358ed, 0xb4446054, 0x0cf80731,
    0x1e4da8df, 0xa6f1cfba, 0xfe92dfec, 0x462eb889, 0x549b1767, 0xec277002,
    0x71f048bb, 0xc94c2fde, 0xdbf98030, 0x6345e755, 0x6b3fa09c, 0xd383c7f9,
    0xc1366817, 0x798a0f72, 0xe45d37cb, 0x5ce150ae, 0x4e54ff40, 0xf6e89825,
    0xae8b8873, 0x1637ef16, 0x048240f8, 0xbc3e279d, 0x21e91f24, 0x99557841,
    0x8be0d7af, 0x335cb0ca, 0xed59b63b, 0x55e5d15e, 0x47507eb0, 0xffec19d5,
    0x623b216c, 0xda874609, 0xc832e9e7, 0x708e8e82, 0x28ed9ed4, 0x9051f9b1,
    0x82e4565f, 0x3a58313a, 0xa78f0983, 0x1f336ee6, 0x0d86c108, 0xb53aa66d,
    0xbd40e1a4, 0x05fc86c1, 0x1749292f, 0xaff54e4a, 0x322276f3, 0x8a9e1196,
    0x982bbe78, 0x2097d91d, 0x78f4c94b, 0xc048ae2e, 0xd2fd01c0, 0x6a4166a5,
    0xf7965e1c, 0x4f2a3979, 0x5d9f9697, 0xe523f1f2, 0x4d6b1905, 0xf5d77e60,
    0xe762d18e, 0x5fdeb6eb, 0xc2098e52, 0x7ab5e937, 0x680046d9, 0xd0bc21bc,
    0x88df31ea, 0x3063568f, 0x22d6f961, 0x9a6a9e04, 0x07bda6bd, 0xbf01c1d8,
    0xadb46e36, 0x15080953, 0x1d724e9a, 0xa5ce29ff, 0xb77b8611, 0x0fc7e174,
    0x9210d9cd, 0x2aacbea8, 0x38191146, 0x80a57623, 0xd8c66675, 0x607a0110,
    0x72cfaefe, 0xca73c99b, 0x57a4f122, 0xef189647, 0xfdad39a9, 0x45115ecc,
    0x764dee06, 0xcef18963, 0xdc44268d, 0x64f841e8, 0xf92f7951, 0x41931e34,
    0x5326b1da, 0xeb9ad6bf, 0xb3f9c6e9, 0x0b45a18c, 0x19f00e62, 0xa14c6907,
    0x3c9b51be, 0x842736db, 0x96929935, 0x2e2efe50, 0x2654b999, 0x9ee8defc,
    0x8c5d7112, 0x34e11677, 0xa9362ece, 0x118a49ab, 0x033fe645, 0xbb838120,
    0xe3e09176, 0x5b5cf613, 0x49e959fd, 0xf1553e98, 0x6c820621, 0xd43e6144,
    0xc68bceaa, 0x7e37a9cf, 0xd67f4138, 0x6ec3265d, 0x7c7689b3, 0xc4caeed6,
    0x591dd66f, 0xe1a1b10a, 0xf3141ee4, 0x4ba87981, 0x13cb69d7, 0xab770eb2,
    0xb9c2a15c, 0x017ec639, 0x9ca9fe80, 0x241599e5, 0x36a0360b, 0x8e1c516e,
    0x866616a7, 0x3eda71c2, 0x2c6fde2c, 0x94d3b949, 0x090481f0, 0xb1b8e695,
    0xa30d497b, 0x1bb12e1e, 0x43d23e48, 0xfb6e592d, 0xe9dbf6c3, 0x516791a6,
    0xccb0a91f, 0x740cce7a, 0x66b96194, 0xde0506f1, 0x00000000, 0x3d6029b0,
    0x7ac05360, 0x47a07ad0, 0xf580a6c0, 0xc8e08f70, 0x8f40f5a0, 0xb220dc10,
    0x30704bc1, 0x0d106271, 0x4ab018a1, 0x77d03111, 0xc5f0ed01, 0xf890c4b1,
    0xbf30be61, 0x825097d1, 0x60e09782, 0x5d80be32, 0x1a20c4e2, 0x2740ed52,
    0x95603142, 0xa80018f2, 0xefa06222, 0xd2c04b92, 0x5090dc43, 0x6df0f5f3,
    0x2a508f23, 0x1730a693, 0xa5107a83, 0x98705333, 0xdfd029e3, 0xe2b00053,
    0xc1c12f04, 0xfca106b4, 0xbb017c64, 0x866155d4, 0x344189c4, 0x0921a074,
    0x4e81daa4, 0x73e1f314, 0xf1b164c5, 0xccd14d75, 0x8b7137a5, 0xb6111e15,
    0x0431c205, 0x3951ebb5, 0x7ef19165, 0x4391b8d5, 0xa121b886, 0x9c419136,
    0xdbe1ebe6, 0xe681c256, 0x54a11e46, 0x69c137f6, 0x2e614d26, 0x13016496,
    0x9151f347, 0xac31daf7, 0xeb91a027, 0xd6f18997, 0x64d15587, 0x59b17c37,
    0x1e1106e7, 0x23712f57, 0x58f35849, 0x659371f9, 0x22330b29, 0x1f532299,
    0xad73fe89, 0x9013d739, 0xd7b3ade9, 0xead38459, 0x68831388, 0x55e33a38,
    0x124340e8, 0x2f236958, 0x9d03b548, 0xa0639cf8, 0xe7c3e628, 0xdaa3cf98,
    0x3813cfcb, 0x0573e67b, 0x42d39cab, 0x7fb3b51b, 0xcd93690b, 0xf0f340bb,
    0xb7533a6b, 0x8a3313db, 0x0863840a, 0x3503adba, 0x72a3d76a, 0x4fc3feda,
    0xfde322ca, 0xc0830b7a, 0x872371aa, 0xba43581a, 0x9932774d, 0xa4525efd,
    0xe3f2242d, 0xde920d9d, 0x6cb2d18d, 0x51d2f83d, 0x167282ed, 0x2b12ab5d,
    0xa9423c8c, 0x9422153c, 0xd3826fec, 0xeee2465c, 0x5cc29a4c, 0x61a2b3fc,
    0x2602c92c, 0x1b62e09c, 0xf9d2e0cf, 0xc4b2c97f, 0x8312b3af, 0xbe729a1f,
    0x0c52460f, 0x31326fbf, 0x7692156f, 0x4bf23cdf, 0xc9a2ab0e, 0xf4c282be,
    0xb362f86e, 0x8e02d1de, 0x3c220dce, 0x0142247e, 0x46e25eae, 0x7b82771e,
    0xb1e6b092, 0x8c869922, 0xcb26e3f2, 0xf646ca42, 0x44661652, 0x79063fe2,
    0x3ea64532, 0x03c66c82, 0x8196fb53, 0xbcf6d2e3, 0xfb56a833, 0xc6368183,
    0x74165d93, 0x49767423, 0x0ed60ef3, 0x33b62743, 0xd1062710, 0xec660ea0,
    0xabc67470, 0x96a65dc0, 0x248681d0, 0x19e6a860, 0x5e46d2b0, 0x6326fb00,
    0xe1766cd1, 0xdc164561, 0x9bb63fb1, 0xa6d61601, 0x14f6ca11, 0x2996e3a1,
    0x6e369971, 0x5356b0c1, 0x70279f96, 0x4d47b626, 0x0ae7ccf6, 0x3787e546,
    0x85a73956, 0xb8c710e6, 0xff676a36, 0xc2074386, 0x4057d457, 0x7d37fde7,
    0x3a978737, 0x07f7ae87, 0xb5d77297, 0x88b75b27, 0xcf1721f7, 0xf2770847,
    0x10c70814, 0x2da721a4, 0x6a075b74, 0x576772c4, 0xe547aed4, 0xd8278764,
    0x9f87fdb4, 0xa2e7d404, 0x20b743d5, 0x1dd76a65, 0x5a7710b5, 0x67173905,
    0xd537e515, 0xe857cca5, 0xaff7b675, 0x92979fc5, 0xe915e8db, 0xd475c16b,
    0x93d5bbbb, 0xaeb5920b, 0x1c954e1b, 0x21f567ab, 0x66551d7b, 0x5b3534cb,
    0xd965a31a, 0xe4058aaa, 0xa3a5f07a, 0x9ec5d9ca, 0x2ce505da, 0x11852c6a,
    0x562556ba, 0x6b457f0a, 0x89f57f59, 0xb49556e9, 0xf3352c39, 0xce550589,
    0x7c75d999, 0x4115f029, 0x06b58af9, 0x3bd5a349, 0xb9853498, 0x84e51d28,
    0xc34567f8, 0xfe254e48, 0x4c059258, 0x7165bbe8, 0x36c5c138, 0x0ba5e888,
    0x28d4c7df, 0x15b4ee6f, 0x521494bf, 0x6f74bd0f, 0xdd54611f, 0xe03448af,
    0xa794327f, 0x9af41bcf, 0x18a48c1e, 0x25c4a5ae, 0x6264df7e, 0x5f04f6ce,
    0xed242ade, 0xd044036e, 0x97e479be, 0xaa84500e, 0x4834505d, 0x755479ed,
    0x32f4033d, 0x0f942a8d, 0xbdb4f69d, 0x80d4df2d, 0xc774a5fd, 0xfa148c4d,
    0x78441b9c, 0x4524322c, 0x028448fc, 0x3fe4614c, 0x8dc4bd5c, 0xb0a494ec,
    0xf704ee3c, 0xca64c78c, 0x00000000, 0xcb5cd3a5, 0x4dc8a10b, 0x869472ae,
    0x9b914216, 0x50cd91b3, 0xd659e31d, 0x1d0530b8, 0xec53826d, 0x270f51c8,
    0xa19b2366, 0x6ac7f0c3, 0x77c2c07b, 0xbc9e13de, 0x3a0a6170, 0xf156b2d5,
    0x03d6029b, 0xc88ad13e, 0x4e1ea390, 0x85427035, 0x9847408d, 0x531b9328,
    0xd58fe186, 0x1ed33223, 0xef8580f6, 0x24d95353, 0xa24d21fd, 0x6911f258,
    0x7414c2e0, 0xbf481145, 0x39dc63eb, 0xf280b04e, 0x07ac0536, 0xccf0d693,
    0x4a64a43d, 0x81387798, 0x9c3d4720, 0x57619485, 0xd1f5e62b, 0x1aa9358e,
    0xebff875b, 0x20a354fe, 0xa6372650, 0x6d6bf5f5, 0x706ec54d, 0xbb3216e8,
    0x3da66446, 0xf6fab7e3, 0x047a07ad, 0xcf26d408, 0x49b2a6a6, 0x82ee7503,
    0x9feb45bb, 0x54b7961e, 0xd223e4b0, 0x197f3715, 0xe82985c0, 0x23755665,
    0xa5e124cb, 0x6ebdf76e, 0x73b8c7d6, 0xb8e41473, 0x3e7066dd, 0xf52cb578,
    0x0f580a6c, 0xc404d9c9, 0x4290ab67, 0x89cc78c2, 0x94c9487a, 0x5f959bdf,
    0xd901e971, 0x125d3ad4, 0xe30b8801, 0x28575ba4, 0xaec3290a, 0x659ffaaf,
    0x789aca17, 0xb3c619b2, 0x35526b1c, 0xfe0eb8b9, 0x0c8e08f7, 0xc7d2db52,
    0x4146a9fc, 0x8a1a7a59, 0x971f4ae1, 0x5c439944, 0xdad7ebea, 0x118b384f,
    0xe0dd8a9a, 0x2b81593f, 0xad152b91, 0x6649f834, 0x7b4cc88c, 0xb0101b29,
    0x36846987, 0xfdd8ba22, 0x08f40f5a, 0xc3a8dcff, 0x453cae51, 0x8e607df4,
    0x93654d4c, 0x58399ee9, 0xdeadec47, 0x15f13fe2, 0xe4a78d37, 0x2ffb5e92,
    0xa96f2c3c, 0x6233ff99, 0x7f36cf21, 0xb46a1c84, 0x32fe6e2a, 0xf9a2bd8f,
    0x0b220dc1, 0xc07ede64, 0x46eaacca, 0x8db67f6f, 0x90b34fd7, 0x5bef9c72,
    0xdd7beedc, 0x16273d79, 0xe7718fac, 0x2c2d5c09, 0xaab92ea7, 0x61e5fd02,
    0x7ce0cdba, 0xb7bc1e1f, 0x31286cb1, 0xfa74bf14, 0x1eb014d8, 0xd5ecc77d,
    0x5378b5d3, 0x98246676, 0x852156ce, 0x4e7d856b, 0xc8e9f7c5, 0x03b52460,
    0xf2e396b5, 0x39bf4510, 0xbf2b37be, 0x7477e41b, 0x6972d4a3, 0xa22e0706,
    0x24ba75a8, 0xefe6a60d, 0x1d661643, 0xd63ac5e6, 0x50aeb748, 0x9bf264ed,
    0x86f75455, 0x4dab87f0, 0xcb3ff55e, 0x006326fb, 0xf135942e, 0x3a69478b,
    0xbcfd3525, 0x77a1e680, 0x6aa4d638, 0xa1f8059d, 0x276c7733, 0xec30a496,
    0x191c11ee, 0xd240c24b, 0x54d4b0e5, 0x9f886340, 0x828d53f8, 0x49d1805d,
    0xcf45f2f3, 0x04192156, 0xf54f9383, 0x3e134026, 0xb8873288, 0x73dbe12d,
    0x6eded195, 0xa5820230, 0x2316709e, 0xe84aa33b, 0x1aca1375, 0xd196c0d0,
    0x5702b27e, 0x9c5e61db, 0x815b5163, 0x4a0782c6, 0xcc93f068, 0x07cf23cd,
    0xf6999118, 0x3dc542bd, 0xbb513013, 0x700de3b6, 0x6d08d30e, 0xa65400ab,
    0x20c07205, 0xeb9ca1a0, 0x11e81eb4, 0xdab4cd11, 0x5c20bfbf, 0x977c6c1a,
    0x8a795ca2, 0x41258f07, 0xc7b1fda9, 0x0ced2e0c, 0xfdbb9cd9, 0x36e74f7c,
    0xb0733dd2, 0x7b2fee77, 0x662adecf, 0xad760d6a, 0x2be27fc4, 0xe0beac61,
    0x123e1c2f, 0xd962cf8a, 0x5ff6bd24, 0x94aa6e81, 0x89af5e39, 0x42f38d9c,
    0xc467ff32, 0x0f3b2c97, 0xfe6d9e42, 0x35314de7, 0xb3a53f49, 0x78f9ecec,
    0x65fcdc54, 0xaea00ff1, 0x28347d5f, 0xe368aefa, 0x16441b82, 0xdd18c827,
    0x5b8cba89, 0x90d0692c, 0x8dd55994, 0x46898a31, 0xc01df89f, 0x0b412b3a,
    0xfa1799ef, 0x314b4a4a, 0xb7df38e4, 0x7c83eb41, 0x6186dbf9, 0xaada085c,
    0x2c4e7af2, 0xe712a957, 0x15921919, 0xdececabc, 0x585ab812, 0x93066bb7,
    0x8e035b0f, 0x455f88aa, 0xc3cbfa04, 0x089729a1, 0xf9c19b74, 0x329d48d1,
    0xb4093a7f, 0x7f55e9da, 0x6250d962, 0xa90c0ac7, 0x2f987869, 0xe4c4abcc,
    0x00000000, 0xa6770bb4, 0x979f1129, 0x31e81a9d, 0xf44f2413, 0x52382fa7,
    0x63d0353a, 0xc5a73e8e, 0x33ef4e67, 0x959845d3, 0xa4705f4e, 0x020754fa,
    0xc7a06a74, 0x61d761c0, 0x503f7b5d, 0xf64870e9, 0x67de9cce, 0xc1a9977a,
    0xf0418de7, 0x56368653, 0x9391b8dd, 0x35e6b369, 0x040ea9f4, 0xa279a240,
    0x5431d2a9, 0xf246d91d, 0xc3aec380, 0x65d9c834, 0xa07ef6ba, 0x0609fd0e,
    0x37e1e793, 0x9196ec27, 0xcfbd399c, 0x69ca3228, 0x582228b5, 0xfe552301,
    0x3bf21d8f, 0x9d85163b, 0xac6d0ca6, 0x0a1a0712, 0xfc5277fb, 0x5a257c4f,
    0x6bcd66d2, 0xcdba6d66, 0x081d53e8, 0xae6a585c, 0x9f8242c1, 0x39f54975,
    0xa863a552, 0x0e14aee6, 0x3ffcb47b, 0x998bbfcf, 0x5c2c8141, 0xfa5b8af5,
    0xcbb39068, 0x6dc49bdc, 0x9b8ceb35, 0x3dfbe081, 0x0c13fa1c, 0xaa64f1a8,
    0x6fc3cf26, 0xc9b4c492, 0xf85cde0f, 0x5e2bd5bb, 0x440b7579, 0xe27c7ecd,
    0xd3946450, 0x75e36fe4, 0xb044516a, 0x16335ade, 0x27db4043, 0x81ac4bf7,
    0x77e43b1e, 0xd19330aa, 0xe07b2a37, 0x460c2183, 0x83ab1f0d, 0x25dc14b9,
    0x14340e24, 0xb2430590, 0x23d5e9b7, 0x85a2e203, 0xb44af89e, 0x123df32a,
    0xd79acda4, 0x71edc610, 0x4005dc8d, 0xe672d739, 0x103aa7d0, 0xb64dac64,
    0x87a5b6f9, 0x21d2bd4d, 0xe47583c3, 0x42028877, 0x73ea92ea, 0xd59d995e,
    0x8bb64ce5, 0x2dc14751, 0x1c295dcc, 0xba5e5678, 0x7ff968f6, 0xd98e6342,
    0xe86679df, 0x4e11726b, 0xb8590282, 0x1e2e0936, 0x2fc613ab, 0x89b1181f,
    0x4c162691, 0xea612d25, 0xdb8937b8, 0x7dfe3c0c, 0xec68d02b, 0x4a1fdb9f,
    0x7bf7c102, 0xdd80cab6, 0x1827f438, 0xbe50ff8c, 0x8fb8e511, 0x29cfeea5,
    0xdf879e4c, 0x79f095f8, 0x48188f65, 0xee6f84d1, 0x2bc8ba5f, 0x8dbfb1eb,
    0xbc57ab76, 0x1a20a0c2, 0x8816eaf2, 0x2e61e146, 0x1f89fbdb, 0xb9fef06f,
    0x7c59cee1, 0xda2ec555, 0xebc6dfc8, 0x4db1d47c, 0xbbf9a495, 0x1d8eaf21,
    0x2c66b5bc, 0x8a11be08, 0x4fb68086, 0xe9c18b32, 0xd82991af, 0x7e5e9a1b,
    0xefc8763c, 0x49bf7d88, 0x78576715, 0xde206ca1, 0x1b87522f, 0xbdf0599b,
    0x8c184306, 0x2a6f48b2, 0xdc27385b, 0x7a5033ef, 0x4bb82972, 0xedcf22c6,
    0x28681c48, 0x8e1f17fc, 0xbff70d61, 0x198006d5, 0x47abd36e, 0xe1dcd8da,
    0xd034c247, 0x7643c9f3, 0xb3e4f77d, 0x1593fcc9, 0x247be654, 0x820cede0,
    0x74449d09, 0xd23396bd, 0xe3db8c20, 0x45ac8794, 0x800bb91a, 0x267cb2ae,
    0x1794a833, 0xb1e3a387, 0x20754fa0, 0x86024414, 0xb7ea5e89, 0x119d553d,
    0xd43a6bb3, 0x724d6007, 0x43a57a9a, 0xe5d2712e, 0x139a01c7, 0xb5ed0a73,
    0x840510ee, 0x22721b5a, 0xe7d525d4, 0x41a22e60, 0x704a34fd, 0xd63d3f49,
    0xcc1d9f8b, 0x6a6a943f, 0x5b828ea2, 0xfdf58516, 0x3852bb98, 0x9e25b02c,
    0xafcdaab1, 0x09baa105, 0xfff2d1ec, 0x5985da58, 0x686dc0c5, 0xce1acb71,
    0x0bbdf5ff, 0xadcafe4b, 0x9c22e4d6, 0x3a55ef62, 0xabc30345, 0x0db408f1,
    0x3c5c126c, 0x9a2b19d8, 0x5f8c2756, 0xf9fb2ce2, 0xc813367f, 0x6e643dcb,
    0x982c4d22, 0x3e5b4696, 0x0fb35c0b, 0xa9c457bf, 0x6c636931, 0xca146285,
    0xfbfc7818, 0x5d8b73ac, 0x03a0a617, 0xa5d7ada3, 0x943fb73e, 0x3248bc8a,
    0xf7ef8204, 0x519889b0, 0x6070932d, 0xc6079899, 0x304fe870, 0x9638e3c4,
    0xa7d0f959, 0x01a7f2ed, 0xc400cc63, 0x6277c7d7, 0x539fdd4a, 0xf5e8d6fe,
    0x647e3ad9, 0xc209316d, 0xf3e12bf0, 0x55962044, 0x90311eca, 0x3646157e,
    0x07ae0fe3, 0xa1d90457, 0x579174be, 0xf1e67f0a, 0xc00e6597, 0x66796e23,
    0xa3de50ad, 0x05a95b19, 0x34414184, 0x92364a30, 0x00000000, 0xccaa009e,
    0x4225077d, 0x8e8f07e3, 0x844a0efa, 0x48e00e64, 0xc66f0987, 0x0ac50919,
    0xd3e51bb5, 0x1f4f1b2b, 0x91c01cc8, 0x5d6a1c56, 0x57af154f, 0x9b0515d1,
    0x158a1232, 0xd92012ac, 0x7cbb312b, 0xb01131b5, 0x3e9e3656, 0xf23436c8,
    0xf8f13fd1, 0x345b3f4f, 0xbad438ac, 0x767e3832, 0xaf5e2a9e, 0x63f42a00,
    0xed7b2de3, 0x21d12d7d, 0x2b142464, 0xe7be24fa, 0x69312319, 0xa59b2387,
    0xf9766256, 0x35dc62c8, 0xbb53652b, 0x77f965b5, 0x7d3c6cac, 0xb1966c32,
    0x3f196bd1, 0xf3b36b4f, 0x2a9379e3, 0xe639797d, 0x68b67e9e, 0xa41c7e00,
    0xaed97719, 0x62737787, 0xecfc7064, 0x205670fa, 0x85cd537d, 0x496753e3,
    0xc7e85400, 0x0b42549e, 0x01875d87, 0xcd2d5d19, 0x43a25afa, 0x8f085a64,
    0x562848c8, 0x9a824856, 0x140d4fb5, 0xd8a74f2b, 0xd2624632, 0x1ec846ac,
    0x9047414f, 0x5ced41d1, 0x299dc2ed, 0xe537c273, 0x6bb8c590, 0xa712c50e,
    0xadd7cc17, 0x617dcc89, 0xeff2cb6a, 0x2358cbf4, 0xfa78d958, 0x36d2d9c6,
    0xb85dde25, 0x74f7debb, 0x7e32d7a2, 0xb298d73c, 0x3c17d0df, 0xf0bdd041,
    0x5526f3c6, 0x998cf358, 0x1703f4bb, 0xdba9f425, 0xd16cfd3c, 0x1dc6fda2,
    0x9349fa41, 0x5fe3fadf, 0x86c3e873, 0x4a69e8ed, 0xc4e6ef0e, 0x084cef90,
    0x0289e689, 0xce23e617, 0x40ace1f4, 0x8c06e16a, 0xd0eba0bb, 0x1c41a025,
    0x92cea7c6, 0x5e64a758, 0x54a1ae41, 0x980baedf, 0x1684a93c, 0xda2ea9a2,
    0x030ebb0e, 0xcfa4bb90, 0x412bbc73, 0x8d81bced, 0x8744b5f4, 0x4beeb56a,
    0xc561b289, 0x09cbb217, 0xac509190, 0x60fa910e, 0xee7596ed, 0x22df9673,
    0x281a9f6a, 0xe4b09ff4, 0x6a3f9817, 0xa6959889, 0x7fb58a25, 0xb31f8abb,
    0x3d908d58, 0xf13a8dc6, 0xfbff84df, 0x37558441, 0xb9da83a2, 0x7570833c,
    0x533b85da, 0x9f918544, 0x111e82a7, 0xddb48239, 0xd7718b20, 0x1bdb8bbe,
    0x95548c5d, 0x59fe8cc3, 0x80de9e6f, 0x4c749ef1, 0xc2fb9912, 0x0e51998c,
    0x04949095, 0xc83e900b, 0x46b197e8, 0x8a1b9776, 0x2f80b4f1, 0xe32ab46f,
    0x6da5b38c, 0xa10fb312, 0xabcaba0b, 0x6760ba95, 0xe9efbd76, 0x2545bde8,
    0xfc65af44, 0x30cfafda, 0xbe40a839, 0x72eaa8a7, 0x782fa1be, 0xb485a120,
    0x3a0aa6c3, 0xf6a0a65d, 0xaa4de78c, 0x66e7e712, 0xe868e0f1, 0x24c2e06f,
    0x2e07e976, 0xe2ade9e8, 0x6c22ee0b, 0xa088ee95, 0x79a8fc39, 0xb502fca7,
    0x3b8dfb44, 0xf727fbda, 0xfde2f2c3, 0x3148f25d, 0xbfc7f5be, 0x736df520,
    0xd6f6d6a7, 0x1a5cd639, 0x94d3d1da, 0x5879d144, 0x52bcd85d, 0x9e16d8c3,
    0x1099df20, 0xdc33dfbe, 0x0513cd12, 0xc9b9cd8c, 0x4736ca6f, 0x8b9ccaf1,
    0x8159c3e8, 0x4df3c376, 0xc37cc495, 0x0fd6c40b, 0x7aa64737, 0xb60c47a9,
    0x3883404a, 0xf42940d4, 0xfeec49cd, 0x32464953, 0xbcc94eb0, 0x70634e2e,
    0xa9435c82, 0x65e95c1c, 0xeb665bff, 0x27cc5b61, 0x2d095278, 0xe1a352e6,
    0x6f2c5505, 0xa386559b, 0x061d761c, 0xcab77682, 0x44387161, 0x889271ff,
    0x825778e6, 0x4efd7878, 0xc0727f9b, 0x0cd87f05, 0xd5f86da9, 0x19526d37,
    0x97dd6ad4, 0x5b776a4a, 0x51b26353, 0x9d1863cd, 0x1397642e, 0xdf3d64b0,
    0x83d02561, 0x4f7a25ff, 0xc1f5221c, 0x0d5f2282, 0x079a2b9b, 0xcb302b05,
    0x45bf2ce6, 0x89152c78, 0x50353ed4, 0x9c9f3e4a, 0x121039a9, 0xdeba3937,
    0xd47f302e, 0x18d530b0, 0x965a3753, 0x5af037cd, 0xff6b144a, 0x33c114d4,
    0xbd4e1337, 0x71e413a9, 0x7b211ab0, 0xb78b1a2e, 0x39041dcd, 0xf5ae1d53,
    0x2c8e0fff, 0xe0240f61, 0x6eab0882, 0xa201081c, 0xa8c40105, 0x646e019b,
    0xeae10678, 0x264b06e6,
};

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


/* Begin gzip_constants.h */


#ifndef LIB_GZIP_CONSTANTS_H
#define LIB_GZIP_CONSTANTS_H

#define GZIP_MIN_HEADER_SIZE 10
#define GZIP_FOOTER_SIZE 8
#define GZIP_MIN_OVERHEAD (GZIP_MIN_HEADER_SIZE + GZIP_FOOTER_SIZE)

#define GZIP_ID1 0x1F
#define GZIP_ID2 0x8B

#define GZIP_CM_DEFLATE 8

#define GZIP_FTEXT 0x01
#define GZIP_FHCRC 0x02
#define GZIP_FEXTRA 0x04
#define GZIP_FNAME 0x08
#define GZIP_FCOMMENT 0x10
#define GZIP_FRESERVED 0xE0

#define GZIP_MTIME_UNAVAILABLE 0

#define GZIP_XFL_SLOWEST_COMPRESSION 0x02
#define GZIP_XFL_FASTEST_COMPRESSION 0x04

#define GZIP_OS_FAT 0
#define GZIP_OS_AMIGA 1
#define GZIP_OS_VMS 2
#define GZIP_OS_UNIX 3
#define GZIP_OS_VM_CMS 4
#define GZIP_OS_ATARI_TOS 5
#define GZIP_OS_HPFS 6
#define GZIP_OS_MACINTOSH 7
#define GZIP_OS_Z_SYSTEM 8
#define GZIP_OS_CP_M 9
#define GZIP_OS_TOPS_20 10
#define GZIP_OS_NTFS 11
#define GZIP_OS_QDOS 12
#define GZIP_OS_RISCOS 13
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
