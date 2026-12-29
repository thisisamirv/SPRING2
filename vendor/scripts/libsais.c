/*--

This file is a part of libsais, a library for linear time suffix array,
longest common prefix array and burrows wheeler transform construction.

   Copyright (c) 2021-2025 Ilya Grebnov <ilya.grebnov@gmail.com>

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.

Please see the file LICENSE for full copyright information.

--*/
/* License: ../LICENSE (libsais). */

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* SPRING2: serial BWT/unbwt only; unused SA/GSA/int/ctx paths removed. */
#include "libsais.h"
#define LIBBSC_INTERNAL
#include "libbsc.h"
#undef LIBBSC_INTERNAL

#undef INLINE
#undef RESTRICT
#undef ALPHABET_SIZE

#define UNUSED(_x) (void)(_x)

typedef int32_t sa_sint_t;
typedef uint32_t sa_uint_t;
typedef ptrdiff_t fast_sint_t;
typedef size_t fast_uint_t;

enum {
  LIBSAIS_8U_BUCKET_START_SLOT = 6,
  LIBSAIS_8U_BUCKET_END_SLOT = 7,
  LIBSAIS_8U_BUCKET_SLOT_COUNT = 8,
  LIBSAIS_32S_6K_BUCKET_END_SLOT = 5,
  LIBSAIS_32S_6K_BUCKET_SLOT_COUNT = 6,
  LIBSAIS_UNROLLED_ITEMS = 8,
  LIBSAIS_UNROLLED_QUAD_ITEMS = 4,
};

typedef struct {
  sa_sint_t length;
  fast_sint_t suffix_cursor;
} LIBSAIS_GATHER_RANGE;

typedef struct {
  sa_sint_t suffix_count;
  fast_sint_t span_length;
} LIBSAIS_MARKED_RANGE;

typedef struct {
  sa_sint_t fs;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_WORKSPACE;

typedef struct {
  sa_sint_t alphabet_size;
  sa_sint_t suffix_count;
} LIBSAIS_SUFFIX_ALPHABET;

typedef struct {
  sa_sint_t *text;
  sa_sint_t *SA;
} LIBSAIS_TEXT_SUFFIX_BUFFERS;

typedef struct {
  sa_sint_t suffix_count;
  sa_sint_t unique_count;
} LIBSAIS_SUFFIX_COUNTS;

typedef struct {
  sa_sint_t length;
  sa_sint_t suffix_count;
} LIBSAIS_LMS_INTERVAL;

typedef struct {
  fast_sint_t *left_boundary;
  fast_sint_t *right_boundary;
} LIBSAIS_BOUNDARY_POINTERS;

typedef struct {
  fast_uint_t lastc;
  fast_uint_t shift;
} LIBSAIS_FASTBIT_PARAMETERS;

typedef struct {
  sa_uint_t *bucket1;
  sa_uint_t *bucket2;
} LIBSAIS_UNBWT_BUCKETS;

typedef struct {
  fast_sint_t start;
  fast_sint_t end;
} LIBSAIS_BLOCK_BOUNDS;

typedef struct {
  fast_sint_t length;
  sa_sint_t alphabet_size;
} LIBSAIS_FAST_TEXT_GEOMETRY;

typedef struct {
  sa_sint_t suffix_count;
  sa_sint_t name;
} LIBSAIS_NAMING_STATE;

typedef struct {
  sa_sint_t *SA;
  sa_sint_t *buckets;
} LIBSAIS_SORT_BUFFERS;

typedef struct {
  sa_sint_t unique_count;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_UNIQUE;

typedef struct {
  sa_sint_t local_buckets;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_BUCKETS;

typedef struct {
  sa_sint_t first_lms_suffix;
  sa_sint_t left_suffixes_count;
} LIBSAIS_LMS_PARTITION;

typedef struct {
  fast_sint_t start;
  fast_sint_t size;
} LIBSAIS_BLOCK_RANGE;

typedef struct {
  sa_sint_t group_number;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_GROUP;

typedef struct {
  sa_sint_t suffix_count;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_SUFFIXES;

typedef struct {
  sa_sint_t length;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_RANGE;

typedef struct {
  sa_sint_t length;
  sa_sint_t alphabet_size;
} LIBSAIS_TEXT_GEOMETRY;

static inline sa_sint_t libsais_sa_and(sa_sint_t left, sa_sint_t right) {
  return (sa_sint_t)((sa_uint_t)left & (sa_uint_t)right);
}

static inline sa_sint_t libsais_sa_or(sa_sint_t left, sa_sint_t right) {
  return (sa_sint_t)((sa_uint_t)left | (sa_uint_t)right);
}

static inline sa_sint_t libsais_sa_xor(sa_sint_t left, sa_sint_t right) {
  return (sa_sint_t)((sa_uint_t)left ^ (sa_uint_t)right);
}

static inline sa_sint_t libsais_sa_not(sa_sint_t value) {
  return (sa_sint_t) ~(sa_uint_t)value;
}

static inline sa_sint_t libsais_sa_marker(int condition, unsigned shift) {
  return (sa_sint_t)((sa_uint_t)(condition != 0) << shift);
}

#define SAINT_MAX INT32_MAX
#define SAINT_MIN INT32_MIN

#define ALPHABET_SIZE (1U << (unsigned)CHAR_BIT)

enum {
  SAINT_BIT = 32,
  UNBWT_FASTBITS = 19,
  LIBSAIS_LOCAL_BUFFER_SIZE = 2000,
  LIBSAIS_RECURSION_BUCKET_FACTOR = 8192,
  LIBSAIS_CACHE_LINE_SIZE = 64,
};

#define SUFFIX_GROUP_BIT (SAINT_BIT - 1)
#define SUFFIX_GROUP_MARKER                                                    \
  ((sa_sint_t)(UINT32_C(1) << (unsigned)(SUFFIX_GROUP_BIT - 1)))

#define BUCKETS_INDEX2(_c, _s)                                                 \
  ((fast_sint_t)(((fast_uint_t)(_c) << 1U) + (fast_uint_t)(_s)))
#define BUCKETS_INDEX4(_c, _s)                                                 \
  ((fast_sint_t)(((fast_uint_t)(_c) << 2U) + (fast_uint_t)(_s)))

typedef struct LIBSAIS_THREAD_STATE LIBSAIS_THREAD_STATE;

#if defined(__GNUC__) || defined(__clang__)
#define RESTRICT __restrict__
#elif defined(_MSC_VER) || defined(__INTEL_COMPILER)
#define RESTRICT __restrict
#else
/* Portable fallback for analyzers / compilers without a restrict keyword. */
#define RESTRICT
#endif

#ifdef __has_builtin
#if __has_builtin(__builtin_prefetch)
#define HAS_BUILTIN_PREFETCH
#endif
#elif defined(__GNUC__) &&                                                     \
    (((__GNUC__ == 3) && (__GNUC_MINOR__ >= 2)) || (__GNUC__ >= 4))
#define HAS_BUILTIN_PREFETCH
#endif

#ifdef __has_builtin
#if __has_builtin(__builtin_bswap16)
#define HAS_BUILTIN_BSWAP16
#endif
#elif defined(__GNUC__) &&                                                     \
    (((__GNUC__ == 4) && (__GNUC_MINOR__ >= 8)) || (__GNUC__ >= 5))
#define HAS_BUILTIN_BSWAP16
#endif

#ifdef HAS_BUILTIN_PREFETCH
#define libsais_prefetchr(address)                                             \
  __builtin_prefetch((const void *)(address), 0, 3)
#define libsais_prefetchw(address)                                             \
  __builtin_prefetch((const void *)(address), 1, 3)
#elif defined(_M_IX86) || defined(_M_AMD64)
#include <intrin.h>
#define libsais_prefetchr(address)                                             \
  _mm_prefetch((const void *)(address), _MM_HINT_T0)
#define libsais_prefetchw(address) _m_prefetchw((const void *)(address))
#elif defined(_M_ARM)
#include <intrin.h>
#define libsais_prefetchr(address) __prefetch((const void *)(address))
#define libsais_prefetchw(address) __prefetchw((const void *)(address))
#elif defined(_M_ARM64)
#include <intrin.h>
#define libsais_prefetchr(address) __prefetch2((const void *)(address), 0)
#define libsais_prefetchw(address) __prefetch2((const void *)(address), 16)
#else
#define libsais_prefetchr(address) ((void)(address))
#define libsais_prefetchw(address) ((void)(address))
#endif

#if !defined(__LITTLE_ENDIAN__) && !defined(__BIG_ENDIAN__)
#if defined(_LITTLE_ENDIAN) ||                                                 \
    (defined(BYTE_ORDER) && defined(LITTLE_ENDIAN) &&                          \
     BYTE_ORDER == LITTLE_ENDIAN) ||                                           \
    (defined(_BYTE_ORDER) && defined(_LITTLE_ENDIAN) &&                        \
     _BYTE_ORDER == _LITTLE_ENDIAN) ||                                         \
    (defined(__BYTE_ORDER) && defined(__LITTLE_ENDIAN) &&                      \
     __BYTE_ORDER == __LITTLE_ENDIAN) ||                                       \
    (defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) &&            \
     __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define __LITTLE_ENDIAN__
#elif defined(_BIG_ENDIAN) ||                                                  \
    (defined(BYTE_ORDER) && defined(BIG_ENDIAN) &&                             \
     BYTE_ORDER == BIG_ENDIAN) ||                                              \
    (defined(_BYTE_ORDER) && defined(_BIG_ENDIAN) &&                           \
     _BYTE_ORDER == _BIG_ENDIAN) ||                                            \
    (defined(__BYTE_ORDER) && defined(__BIG_ENDIAN) &&                         \
     __BYTE_ORDER == __BIG_ENDIAN) ||                                          \
    (defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) &&               \
     __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define __BIG_ENDIAN__
#elif defined(_WIN32)
#define __LITTLE_ENDIAN__
#endif
#endif

#if defined(__LITTLE_ENDIAN__) && !defined(__BIG_ENDIAN__)
#ifdef HAS_BUILTIN_BSWAP16
#define libsais_bswap16(x) (__builtin_bswap16(x))
#elif defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#define libsais_bswap16(x) (_byteswap_ushort(x))
#else
#define libsais_bswap16(x)                                                     \
  ((uint16_t)(((uint32_t)(uint16_t)(x) >> 8U) |                                \
              ((uint32_t)(uint16_t)(x) << 8U)))
#endif
#elif !defined(__LITTLE_ENDIAN__) && defined(__BIG_ENDIAN__)
#define libsais_bswap16(x) (x)
#else
/* Default to little-endian (all SPRING2 release/CI hosts). */
#define __LITTLE_ENDIAN__
#if defined(HAS_BUILTIN_BSWAP16)
#define libsais_bswap16(x) (__builtin_bswap16(x))
#elif defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#define libsais_bswap16(x) (_byteswap_ushort(x))
#else
#define libsais_bswap16(x)                                                     \
  ((uint16_t)(((uint32_t)(uint16_t)(x) >> 8U) |                                \
              ((uint32_t)(uint16_t)(x) << 8U)))
#endif
#endif

static void *libsais_align_up(const void *address, size_t alignment) {
  uintptr_t address_value = (uintptr_t)address;
  uintptr_t alignment_mask = (uintptr_t)alignment - 1;
  size_t adjustment = (size_t)((0U - address_value) & alignment_mask);
  return (unsigned char *)address + adjustment;
}

static void *libsais_alloc_aligned(size_t size, size_t alignment) {
  void *address = bsc_malloc(size + sizeof(short) + alignment - 1);
  if (address != NULL) {
    void *aligned_address =
        libsais_align_up((unsigned char *)address + sizeof(short), alignment);
    ((short *)aligned_address)[-1] =
        (short)((unsigned char *)aligned_address - (unsigned char *)address);

    return aligned_address;
  }

  return NULL;
}

static void libsais_free_aligned(void *aligned_address) {
  if (aligned_address != NULL) {
    bsc_free((unsigned char *)aligned_address - ((short *)aligned_address)[-1]);
  }
}

static void libsais_gather_lms_suffixes_8u(const uint8_t *RESTRICT text,
                                           sa_sint_t *RESTRICT SA,
                                           LIBSAIS_GATHER_RANGE gather,
                                           LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t length = gather.length;
  fast_sint_t suffix_cursor = gather.suffix_cursor;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  if (serial_block_size > 0) {
    const fast_sint_t prefetch_distance = 256;

    fast_sint_t index = 0;
    fast_sint_t other_index = serial_block_start + serial_block_size;
    fast_sint_t c0 = text[serial_block_start + serial_block_size - 1];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = serial_block_start + serial_block_size - 2,
        other_index = serial_block_start + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&text[index - prefetch_distance]);

      c1 = text[index - 0];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_cursor] = (sa_sint_t)(index + 1);
      suffix_cursor -= (fast_sint_t)(f1 & ~f0);
      c0 = text[index - 1];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_cursor] = (sa_sint_t)(index - 0);
      suffix_cursor -= (fast_sint_t)(f0 & ~f1);
      c1 = text[index - 2];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_cursor] = (sa_sint_t)(index - 1);
      suffix_cursor -= (fast_sint_t)(f1 & ~f0);
      c0 = text[index - 3];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_cursor] = (sa_sint_t)(index - 2);
      suffix_cursor -= (fast_sint_t)(f0 & ~f1);
    }

    for (other_index -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index >= other_index;
         index -= 1) {
      c1 = c0;
      c0 = text[index];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_cursor] = (sa_sint_t)(index + 1);
      suffix_cursor -= (fast_sint_t)(f0 & ~f1);
    }

    SA[suffix_cursor] = (sa_sint_t)(index + 1);
  }
}

static void libsais_gather_lms_suffixes_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = parallel_range.length;
  UNUSED(parallel_range.threads);
  UNUSED(thread_state);
  libsais_gather_lms_suffixes_8u(text, SA,
                                 (LIBSAIS_GATHER_RANGE){
                                     .length = length,
                                     .suffix_cursor = (fast_sint_t)length - 1,
                                 },
                                 (LIBSAIS_BLOCK_RANGE){
                                     .start = 0,
                                     .size = length,
                                 });
}

static sa_sint_t libsais_gather_lms_suffixes_32s(const sa_sint_t *RESTRICT text,
                                                 sa_sint_t *RESTRICT SA,
                                                 sa_sint_t length) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t index = length - 2;
  sa_sint_t suffix_position = length - 1;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = text[length - 1];
  fast_sint_t c1 = 0;

  for (; index >= (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&text[index - prefetch_distance]);

    c1 = text[index - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = index + 1;
    suffix_position -= (sa_sint_t)(f1 & ~f0);
    c0 = text[index - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index - 0;
    suffix_position -= (sa_sint_t)(f0 & ~f1);
    c1 = text[index - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = index - 1;
    suffix_position -= (sa_sint_t)(f1 & ~f0);
    c0 = text[index - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index - 2;
    suffix_position -= (sa_sint_t)(f0 & ~f1);
  }

  for (; index >= 0; index -= 1) {
    c1 = c0;
    c0 = text[index];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index + 1;
    suffix_position -= (sa_sint_t)(f0 & ~f1);
  }

  return length - 1 - suffix_position;
}

static sa_sint_t libsais_gather_compacted_lms_suffixes_32s(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t index = length - 2;
  sa_sint_t suffix_position = length - 1;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = text[length - 1];
  fast_sint_t c1 = 0;

  for (; index >= (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&text[index - prefetch_distance]);

    c1 = text[index - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = index + 1;
    suffix_position -= (sa_sint_t)(f1 & ~f0 & (fast_uint_t)(c0 >= 0));
    c0 = text[index - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index - 0;
    suffix_position -= (sa_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
    c1 = text[index - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = index - 1;
    suffix_position -= (sa_sint_t)(f1 & ~f0 & (fast_uint_t)(c0 >= 0));
    c0 = text[index - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index - 2;
    suffix_position -= (sa_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
  }

  for (; index >= 0; index -= 1) {
    c1 = c0;
    c0 = text[index];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    SA[suffix_position] = index + 1;
    suffix_position -= (sa_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
  }

  return length - 1 - suffix_position;
}

static void libsais_count_lms_suffixes_32s_2k(const sa_sint_t *RESTRICT text,
                                              LIBSAIS_TEXT_GEOMETRY geometry,
                                              sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const fast_sint_t prefetch_distance = 64;

  /* The bounded memory operations below use standard C; Annex K is optional. */
  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  sa_sint_t index = length - 2;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = text[length - 1];
  fast_sint_t c1 = 0;

  for (; index >= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&text[index - (2 * prefetch_distance)]);

    libsais_prefetchw(
        &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 0], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 1], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 2], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 3], 0)]);

    c1 = text[index - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

    c0 = text[index - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;

    c1 = text[index - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

    c0 = text[index - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
  }

  for (; index >= 0; index -= 1) {
    c1 = c0;
    c0 = text[index];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
  }

  buckets[BUCKETS_INDEX2((fast_uint_t)c0, 0)]++;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  memset(buckets, 0, (size_t)4 * ALPHABET_SIZE * sizeof(sa_sint_t));

  fast_sint_t suffix_position = serial_block_start + serial_block_size - 1;

  if (serial_block_size > 0) {
    const fast_sint_t prefetch_distance = 256;

    fast_sint_t index = 0;
    fast_sint_t other_index = suffix_position + 1;
    fast_sint_t c0 = text[suffix_position];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = suffix_position - 1,
        other_index = serial_block_start + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&text[index - prefetch_distance]);

      c1 = text[index - 0];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

      c0 = text[index - 1];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 0);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;

      c1 = text[index - 2];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index - 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

      c0 = text[index - 3];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 2);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
    }

    for (other_index -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index >= other_index;
         index -= 1) {
      c1 = c0;
      c0 = text[index];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
    }

    c1 = (index >= 0) ? text[index] : -1;
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = (sa_sint_t)(index + 1);
    suffix_position -= (fast_sint_t)(f1 & ~f0);
    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;
  }

  return (sa_sint_t)(serial_block_start + serial_block_size - 1 -
                     suffix_position);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  UNUSED(thread_state);
  return libsais_count_and_gather_lms_suffixes_8u(text, SA, length, buckets, 0,
                                                  length);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 4 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = serial_block_start + serial_block_size - 1;

  if (serial_block_size > 0) {
    const fast_sint_t prefetch_distance = 64;

    fast_sint_t index = 0;
    fast_sint_t other_index = suffix_position + 1;
    fast_sint_t c0 = text[suffix_position];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = suffix_position - 1,
        other_index = serial_block_start + prefetch_distance +
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&text[index - (2 * prefetch_distance)]);

      libsais_prefetchw(
          &buckets[BUCKETS_INDEX4(text[index - prefetch_distance - 0], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX4(text[index - prefetch_distance - 1], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX4(text[index - prefetch_distance - 2], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX4(text[index - prefetch_distance - 3], 0)]);

      c1 = text[index - 0];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

      c0 = text[index - 1];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 0);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;

      c1 = text[index - 2];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index - 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

      c0 = text[index - 3];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 2);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
    }

    for (other_index -= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= 1) {
      c1 = c0;
      c0 = text[index];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
    }

    c1 = (index >= 0) ? text[index] : -1;
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = (sa_sint_t)(index + 1);
    suffix_position -= (fast_sint_t)(f1 & ~f0);
    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;
  }

  return (sa_sint_t)(serial_block_start + serial_block_size - 1 -
                     suffix_position);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = serial_block_start + serial_block_size - 1;

  if (serial_block_size > 0) {
    const fast_sint_t prefetch_distance = 64;

    fast_sint_t index = 0;
    fast_sint_t other_index = suffix_position + 1;
    fast_sint_t c0 = text[suffix_position];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = suffix_position - 1,
        other_index = serial_block_start + prefetch_distance +
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&text[index - (2 * prefetch_distance)]);

      libsais_prefetchw(
          &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 0], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 1], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 2], 0)]);
      libsais_prefetchw(
          &buckets[BUCKETS_INDEX2(text[index - prefetch_distance - 3], 0)]);

      c1 = text[index - 0];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

      c0 = text[index - 1];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 0);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;

      c1 = text[index - 2];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index - 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0);
      buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

      c0 = text[index - 3];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 2);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
    }

    for (other_index -= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= 1) {
      c1 = c0;
      c0 = text[index];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f0 & ~f1);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
    }

    c1 = (index >= 0) ? text[index] : -1;
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = (sa_sint_t)(index + 1);
    suffix_position -= (fast_sint_t)(f1 & ~f0);
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;
  }

  return (sa_sint_t)(serial_block_start + serial_block_size - 1 -
                     suffix_position);
}

static sa_sint_t libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = serial_block_start + serial_block_size - 1;

  if (serial_block_size > 0) {
    const fast_sint_t prefetch_distance = 64;

    fast_sint_t index = 0;
    fast_sint_t other_index = suffix_position + 1;
    fast_sint_t c0 = text[suffix_position];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = suffix_position - 1,
        other_index = serial_block_start + prefetch_distance +
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&text[index - (2 * prefetch_distance)]);

      libsais_prefetchw(&buckets[BUCKETS_INDEX2(
          libsais_sa_and(text[index - prefetch_distance - 0], SAINT_MAX), 0)]);
      libsais_prefetchw(&buckets[BUCKETS_INDEX2(
          libsais_sa_and(text[index - prefetch_distance - 1], SAINT_MAX), 0)]);
      libsais_prefetchw(&buckets[BUCKETS_INDEX2(
          libsais_sa_and(text[index - prefetch_distance - 2], SAINT_MAX), 0)]);
      libsais_prefetchw(&buckets[BUCKETS_INDEX2(
          libsais_sa_and(text[index - prefetch_distance - 3], SAINT_MAX), 0)]);

      c1 = text[index - 0];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0 & (fast_uint_t)(c0 >= 0));
      c0 = libsais_sa_and((sa_sint_t)c0, SAINT_MAX);
      buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

      c0 = text[index - 1];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 0);
      suffix_position -= (fast_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
      c1 = libsais_sa_and((sa_sint_t)c1, SAINT_MAX);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;

      c1 = text[index - 2];
      f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
      SA[suffix_position] = (sa_sint_t)(index - 1);
      suffix_position -= (fast_sint_t)(f1 & ~f0 & (fast_uint_t)(c0 >= 0));
      c0 = libsais_sa_and((sa_sint_t)c0, SAINT_MAX);
      buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

      c0 = text[index - 3];
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index - 2);
      suffix_position -= (fast_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
      c1 = libsais_sa_and((sa_sint_t)c1, SAINT_MAX);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
    }

    for (other_index -= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= 1) {
      c1 = c0;
      c0 = text[index];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      SA[suffix_position] = (sa_sint_t)(index + 1);
      suffix_position -= (fast_sint_t)(f0 & ~f1 & (fast_uint_t)(c1 >= 0));
      c1 = libsais_sa_and((sa_sint_t)c1, SAINT_MAX);
      buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
    }

    c1 = (index >= 0) ? text[index] : -1;
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    SA[suffix_position] = (sa_sint_t)(index + 1);
    suffix_position -= (fast_sint_t)(f1 & ~f0 & (fast_uint_t)(c0 >= 0));
    c0 = libsais_sa_and((sa_sint_t)c0, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;
  }

  return (sa_sint_t)(serial_block_start + serial_block_size - 1 -
                     suffix_position);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k_nofs_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  UNUSED(threads);
  return libsais_count_and_gather_lms_suffixes_32s_4k(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      buckets, 0, length);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k_nofs_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  UNUSED(threads);
  return libsais_count_and_gather_lms_suffixes_32s_2k(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      buckets, 0, length);
}

static sa_sint_t
libsais_count_and_gather_compacted_lms_suffixes_32s_2k_nofs_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  UNUSED(threads);
  return libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      buckets, 0, length);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

  sa_sint_t suffix_count = 0;

  UNUSED(local_buckets);
  UNUSED(thread_state);
  {
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k_nofs_serial(
        text, SA, length, alphabet_size, buckets, threads);
  }

  return suffix_count;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

  sa_sint_t suffix_count = 0;

  UNUSED(local_buckets);
  UNUSED(thread_state);
  {
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_nofs_serial(
        text, SA, length, alphabet_size, buckets, threads);
  }

  return suffix_count;
}

static void libsais_count_and_gather_compacted_lms_suffixes_32s_2k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

  UNUSED(local_buckets);
  UNUSED(thread_state);
  {
    libsais_count_and_gather_compacted_lms_suffixes_32s_2k_nofs_serial(
        text, SA, length, alphabet_size, buckets, threads);
  }
}

static void libsais_count_suffixes_32s(const sa_sint_t *RESTRICT text,
                                       LIBSAIS_TEXT_GEOMETRY geometry,
                                       sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = 0,
      other_index = (fast_sint_t)length - (LIBSAIS_UNROLLED_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_ITEMS) {
    libsais_prefetchr(&text[index + prefetch_distance]);

    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
    buckets[text[index + 0]]++;
    buckets[text[index + 1]]++;
    buckets[text[index + 2]]++;
    buckets[text[index + 3]]++;
    buckets[text[index + 4]]++;
    buckets[text[index + 5]]++;
    buckets[text[index + 6]]++;
    buckets[text[index + 7]]++;
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
  }

  for (other_index += LIBSAIS_UNROLLED_ITEMS - 1; index < other_index;
       index += 1) {
    buckets[text[index]]++;
  }
}

static sa_sint_t
libsais_initialize_buckets_start_and_end_8u(sa_sint_t *RESTRICT buckets) {
  sa_sint_t *RESTRICT bucket_start =
      &buckets[(size_t)LIBSAIS_8U_BUCKET_START_SLOT * ALPHABET_SIZE];
  sa_sint_t *RESTRICT bucket_end =
      &buckets[(size_t)LIBSAIS_8U_BUCKET_END_SLOT * ALPHABET_SIZE];

  fast_sint_t alphabet_size = -1;

  {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t sum = 0;
    for (index = BUCKETS_INDEX4(0, 0), other_index = 0;
         index <= BUCKETS_INDEX4(ALPHABET_SIZE - 1, 0);
         index += BUCKETS_INDEX4(1, 0), other_index += 1) {
      sa_sint_t total = buckets[index + BUCKETS_INDEX4(0, 0)] +
                        buckets[index + BUCKETS_INDEX4(0, 1)] +
                        buckets[index + BUCKETS_INDEX4(0, 2)] +
                        buckets[index + BUCKETS_INDEX4(0, 3)];

      bucket_start[other_index] = sum;
      sum += total;
      bucket_end[other_index] = sum;
      alphabet_size = total > 0 ? other_index : alphabet_size;
    }
  }

  return (sa_sint_t)(alphabet_size + 1);
}

static void
libsais_initialize_buckets_start_and_end_32s_6k(sa_sint_t alphabet_size,
                                                sa_sint_t *RESTRICT buckets) {
  sa_sint_t *RESTRICT bucket_start = &buckets[4 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT bucket_end =
      &buckets[LIBSAIS_32S_6K_BUCKET_END_SLOT * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t sum = 0;
  for (index = BUCKETS_INDEX4(0, 0), other_index = 0;
       index <= BUCKETS_INDEX4((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX4(1, 0), other_index += 1) {
    bucket_start[other_index] = sum;
    sum += buckets[index + BUCKETS_INDEX4(0, 0)] +
           buckets[index + BUCKETS_INDEX4(0, 1)] +
           buckets[index + BUCKETS_INDEX4(0, 2)] +
           buckets[index + BUCKETS_INDEX4(0, 3)];
    bucket_end[other_index] = sum;
  }
}

static void
libsais_initialize_buckets_start_and_end_32s_4k(sa_sint_t alphabet_size,
                                                sa_sint_t *RESTRICT buckets) {
  sa_sint_t *RESTRICT bucket_start = &buckets[2 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT bucket_end = &buckets[3 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t sum = 0;
  for (index = BUCKETS_INDEX2(0, 0), other_index = 0;
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0), other_index += 1) {
    bucket_start[other_index] = sum;
    sum += buckets[index + BUCKETS_INDEX2(0, 0)] +
           buckets[index + BUCKETS_INDEX2(0, 1)];
    bucket_end[other_index] = sum;
  }
}

static void libsais_initialize_buckets_end_32s_2k(sa_sint_t alphabet_size,
                                                  sa_sint_t *RESTRICT buckets) {
  fast_sint_t index = 0;
  sa_sint_t sum0 = 0;
  for (index = BUCKETS_INDEX2(0, 0);
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0)) {
    sum0 += buckets[index + BUCKETS_INDEX2(0, 0)] +
            buckets[index + BUCKETS_INDEX2(0, 1)];
    buckets[index + BUCKETS_INDEX2(0, 0)] = sum0;
  }
}

static void
libsais_initialize_buckets_start_and_end_32s_2k(sa_sint_t alphabet_size,
                                                sa_sint_t *RESTRICT buckets) {
  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = BUCKETS_INDEX2(0, 0), other_index = 0;
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0), other_index += 1) {
    buckets[other_index] = buckets[index];
  }

  buckets[alphabet_size] = 0;
  memcpy(&buckets[alphabet_size + 1], buckets,
         ((size_t)alphabet_size - 1) * sizeof(sa_sint_t));
}

static void
libsais_initialize_buckets_start_32s_1k(sa_sint_t alphabet_size,
                                        sa_sint_t *RESTRICT buckets) {
  fast_sint_t index = 0;
  sa_sint_t sum = 0;
  for (index = 0; index <= (fast_sint_t)alphabet_size - 1; index += 1) {
    sa_sint_t tmp = buckets[index];
    buckets[index] = sum;
    sum += tmp;
  }
}

static void libsais_initialize_buckets_end_32s_1k(sa_sint_t alphabet_size,
                                                  sa_sint_t *RESTRICT buckets) {
  fast_sint_t index = 0;
  sa_sint_t sum = 0;
  for (index = 0; index <= (fast_sint_t)alphabet_size - 1; index += 1) {
    sum += buckets[index];
    buckets[index] = sum;
  }
}

static sa_sint_t libsais_initialize_buckets_for_lms_suffixes_radix_sort_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT buckets,
    sa_sint_t first_lms_suffix) {
  {
    fast_uint_t f0 = 0;
    fast_uint_t f1 = 0;
    fast_sint_t c0 = text[first_lms_suffix];
    fast_sint_t c1 = 0;

    for (; --first_lms_suffix >= 0;) {
      c1 = c0;
      c0 = text[first_lms_suffix];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]--;
    }

    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0)]--;
  }

  {
    sa_sint_t *RESTRICT temp_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];

    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t sum = 0;
    for (index = BUCKETS_INDEX4(0, 0), other_index = BUCKETS_INDEX2(0, 0);
         index <= BUCKETS_INDEX4(ALPHABET_SIZE - 1, 0);
         index += BUCKETS_INDEX4(1, 0), other_index += BUCKETS_INDEX2(1, 0)) {
      temp_bucket[other_index + BUCKETS_INDEX2(0, 1)] = sum;
      sum += buckets[index + BUCKETS_INDEX4(0, 1)] +
             buckets[index + BUCKETS_INDEX4(0, 3)];
      temp_bucket[other_index] = sum;
    }

    return sum;
  }
}

static void libsais_initialize_buckets_for_lms_suffixes_radix_sort_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT buckets, sa_sint_t first_lms_suffix) {
  buckets[BUCKETS_INDEX2(text[first_lms_suffix], 0)]++;
  buckets[BUCKETS_INDEX2(text[first_lms_suffix], 1)]--;

  fast_sint_t index = 0;
  sa_sint_t sum0 = 0;
  sa_sint_t sum1 = 0;
  for (index = BUCKETS_INDEX2(0, 0);
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0)) {
    sum0 += buckets[index + BUCKETS_INDEX2(0, 0)] +
            buckets[index + BUCKETS_INDEX2(0, 1)];
    sum1 += buckets[index + BUCKETS_INDEX2(0, 1)];

    buckets[index + BUCKETS_INDEX2(0, 0)] = sum0;
    buckets[index + BUCKETS_INDEX2(0, 1)] = sum1;
  }
}

static sa_sint_t libsais_initialize_buckets_for_lms_suffixes_radix_sort_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT buckets, sa_sint_t first_lms_suffix) {
  {
    fast_uint_t f0 = 0;
    fast_uint_t f1 = 0;
    fast_sint_t c0 = text[first_lms_suffix];
    fast_sint_t c1 = 0;

    for (; --first_lms_suffix >= 0;) {
      c1 = c0;
      c0 = text[first_lms_suffix];
      f1 = f0;
      f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
      buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]--;
    }

    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0)]--;
  }

  {
    sa_sint_t *RESTRICT temp_bucket = &buckets[4 * (fast_sint_t)alphabet_size];

    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t sum = 0;
    for (index = BUCKETS_INDEX4(0, 0), other_index = 0;
         index <= BUCKETS_INDEX4((fast_sint_t)alphabet_size - 1, 0);
         index += BUCKETS_INDEX4(1, 0), other_index += 1) {
      sum += buckets[index + BUCKETS_INDEX4(0, 1)] +
             buckets[index + BUCKETS_INDEX4(0, 3)];
      temp_bucket[other_index] = sum;
    }

    return sum;
  }
}

static void libsais_initialize_buckets_for_radix_and_partial_sorting_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT buckets, sa_sint_t first_lms_suffix) {
  sa_sint_t *RESTRICT bucket_start = &buckets[2 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT bucket_end = &buckets[3 * (fast_sint_t)alphabet_size];

  buckets[BUCKETS_INDEX2(text[first_lms_suffix], 0)]++;
  buckets[BUCKETS_INDEX2(text[first_lms_suffix], 1)]--;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t sum0 = 0;
  sa_sint_t sum1 = 0;
  for (index = BUCKETS_INDEX2(0, 0), other_index = 0;
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0), other_index += 1) {
    bucket_start[other_index] = sum1;

    sum0 += buckets[index + BUCKETS_INDEX2(0, 1)];
    sum1 += buckets[index + BUCKETS_INDEX2(0, 0)] +
            buckets[index + BUCKETS_INDEX2(0, 1)];
    buckets[index + BUCKETS_INDEX2(0, 1)] = sum0;

    bucket_end[other_index] = sum1;
  }
}

static void libsais_radix_sort_lms_suffixes_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + prefetch_distance +
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index - (2 * prefetch_distance)]);

    libsais_prefetchr(&text[SA[index - prefetch_distance - 0]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 1]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 2]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 3]]);

    sa_sint_t p0 = SA[index - 0];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p0], 0)]] = p0;
    sa_sint_t p1 = SA[index - 1];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p1], 0)]] = p1;
    sa_sint_t p2 = SA[index - 2];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p2], 0)]] = p2;
    sa_sint_t p3 = SA[index - 3];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p3], 0)]] = p3;
  }

  for (other_index -= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[BUCKETS_INDEX2(text[suffix_position], 0)]] =
        suffix_position;
  }
}

static void libsais_radix_sort_lms_suffixes_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  UNUSED(thread_state);
  libsais_radix_sort_lms_suffixes_8u(
      text, SA, &buckets[(size_t)4 * ALPHABET_SIZE],
      (fast_sint_t)length - (fast_sint_t)suffix_count + 1,
      (fast_sint_t)suffix_count - 1);
}

static void libsais_radix_sort_lms_suffixes_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) +
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index - (3 * prefetch_distance)]);

    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 0]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 1]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 2]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 3]]);

    libsais_prefetchw(
        &induction_bucket[text[SA[index - prefetch_distance - 0]]]);
    libsais_prefetchw(
        &induction_bucket[text[SA[index - prefetch_distance - 1]]]);
    libsais_prefetchw(
        &induction_bucket[text[SA[index - prefetch_distance - 2]]]);
    libsais_prefetchw(
        &induction_bucket[text[SA[index - prefetch_distance - 3]]]);

    sa_sint_t p0 = SA[index - 0];
    SA[--induction_bucket[text[p0]]] = p0;
    sa_sint_t p1 = SA[index - 1];
    SA[--induction_bucket[text[p1]]] = p1;
    sa_sint_t p2 = SA[index - 2];
    SA[--induction_bucket[text[p2]]] = p2;
    sa_sint_t p3 = SA[index - 3];
    SA[--induction_bucket[text[p3]]] = p3;
  }

  for (other_index -=
       (2 * prefetch_distance) + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[text[suffix_position]]] = suffix_position;
  }
}

static void libsais_radix_sort_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) +
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index - (3 * prefetch_distance)]);

    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 0]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 1]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 2]]);
    libsais_prefetchr(&text[SA[index - (2 * prefetch_distance) - 3]]);

    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        text[SA[index - prefetch_distance - 0]], 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        text[SA[index - prefetch_distance - 1]], 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        text[SA[index - prefetch_distance - 2]], 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        text[SA[index - prefetch_distance - 3]], 0)]);

    sa_sint_t p0 = SA[index - 0];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p0], 0)]] = p0;
    sa_sint_t p1 = SA[index - 1];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p1], 0)]] = p1;
    sa_sint_t p2 = SA[index - 2];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p2], 0)]] = p2;
    sa_sint_t p3 = SA[index - 3];
    SA[--induction_bucket[BUCKETS_INDEX2(text[p3], 0)]] = p3;
  }

  for (other_index -=
       (2 * prefetch_distance) + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[BUCKETS_INDEX2(text[suffix_position], 0)]] =
        suffix_position;
  }
}

static void libsais_radix_sort_lms_suffixes_32s_6k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  {
    libsais_radix_sort_lms_suffixes_32s_6k(text, SA, induction_bucket,
                                           (fast_sint_t)length -
                                               (fast_sint_t)suffix_count + 1,
                                           (fast_sint_t)suffix_count - 1);
  }
  UNUSED(thread_state);
}

static void libsais_radix_sort_lms_suffixes_32s_2k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  {
    libsais_radix_sort_lms_suffixes_32s_2k(text, SA, induction_bucket,
                                           (fast_sint_t)length -
                                               (fast_sint_t)suffix_count + 1,
                                           (fast_sint_t)suffix_count - 1);
  }
  UNUSED(thread_state);
}

static sa_sint_t
libsais_radix_sort_lms_suffixes_32s_1k(const sa_sint_t *RESTRICT text,
                                       sa_sint_t *RESTRICT SA, sa_sint_t length,
                                       sa_sint_t *RESTRICT buckets) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t index = length - 2;
  sa_sint_t suffix_count = 0;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = text[length - 1];
  fast_sint_t c1 = 0;
  fast_sint_t c2 = 0;

  for (; index >= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&text[index - (2 * prefetch_distance)]);

    libsais_prefetchw(&buckets[text[index - prefetch_distance - 0]]);
    libsais_prefetchw(&buckets[text[index - prefetch_distance - 1]]);
    libsais_prefetchw(&buckets[text[index - prefetch_distance - 2]]);
    libsais_prefetchw(&buckets[text[index - prefetch_distance - 3]]);

    c1 = text[index - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    if (f1 & ~f0) {
      SA[--buckets[c2 = c0]] = index + 1;
      suffix_count++;
    }

    c0 = text[index - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    if (f0 & ~f1) {
      SA[--buckets[c2 = c1]] = index - 0;
      suffix_count++;
    }

    c1 = text[index - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)f0));
    if (f1 & ~f0) {
      SA[--buckets[c2 = c0]] = index - 1;
      suffix_count++;
    }

    c0 = text[index - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    if (f0 & ~f1) {
      SA[--buckets[c2 = c1]] = index - 2;
      suffix_count++;
    }
  }

  for (; index >= 0; index -= 1) {
    c1 = c0;
    c0 = text[index];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)f1));
    if (f0 & ~f1) {
      SA[--buckets[c2 = c1]] = index + 1;
      suffix_count++;
    }
  }

  if (suffix_count > 1) {
    SA[buckets[c2]] = 0;
  }

  return suffix_count;
}

static void libsais_radix_sort_set_markers_32s_6k(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size - prefetch_distance -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&induction_bucket[index + (2 * prefetch_distance)]);

    libsais_prefetchw(&SA[induction_bucket[index + prefetch_distance + 0]]);
    libsais_prefetchw(&SA[induction_bucket[index + prefetch_distance + 1]]);
    libsais_prefetchw(&SA[induction_bucket[index + prefetch_distance + 2]]);
    libsais_prefetchw(&SA[induction_bucket[index + prefetch_distance + 3]]);

    SA[induction_bucket[index + 0]] =
        libsais_sa_or(SA[induction_bucket[index + 0]], SAINT_MIN);
    SA[induction_bucket[index + 1]] =
        libsais_sa_or(SA[induction_bucket[index + 1]], SAINT_MIN);
    SA[induction_bucket[index + 2]] =
        libsais_sa_or(SA[induction_bucket[index + 2]], SAINT_MIN);
    SA[induction_bucket[index + 3]] =
        libsais_sa_or(SA[induction_bucket[index + 3]], SAINT_MIN);
  }

  for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    SA[induction_bucket[index]] =
        libsais_sa_or(SA[induction_bucket[index]], SAINT_MIN);
  }
}

static void libsais_radix_sort_set_markers_32s_4k(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size - prefetch_distance -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(
        &induction_bucket[BUCKETS_INDEX2(index + (2 * prefetch_distance), 0)]);

    libsais_prefetchw(&SA[induction_bucket[BUCKETS_INDEX2(
        index + prefetch_distance + 0, 0)]]);
    libsais_prefetchw(&SA[induction_bucket[BUCKETS_INDEX2(
        index + prefetch_distance + 1, 0)]]);
    libsais_prefetchw(&SA[induction_bucket[BUCKETS_INDEX2(
        index + prefetch_distance + 2, 0)]]);
    libsais_prefetchw(&SA[induction_bucket[BUCKETS_INDEX2(
        index + prefetch_distance + 3, 0)]]);

    SA[induction_bucket[BUCKETS_INDEX2(index + 0, 0)]] =
        libsais_sa_or(SA[induction_bucket[BUCKETS_INDEX2(index + 0, 0)]],
                      SUFFIX_GROUP_MARKER);
    SA[induction_bucket[BUCKETS_INDEX2(index + 1, 0)]] =
        libsais_sa_or(SA[induction_bucket[BUCKETS_INDEX2(index + 1, 0)]],
                      SUFFIX_GROUP_MARKER);
    SA[induction_bucket[BUCKETS_INDEX2(index + 2, 0)]] =
        libsais_sa_or(SA[induction_bucket[BUCKETS_INDEX2(index + 2, 0)]],
                      SUFFIX_GROUP_MARKER);
    SA[induction_bucket[BUCKETS_INDEX2(index + 3, 0)]] =
        libsais_sa_or(SA[induction_bucket[BUCKETS_INDEX2(index + 3, 0)]],
                      SUFFIX_GROUP_MARKER);
  }

  for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    SA[induction_bucket[BUCKETS_INDEX2(index, 0)]] = libsais_sa_or(
        SA[induction_bucket[BUCKETS_INDEX2(index, 0)]], SUFFIX_GROUP_MARKER);
  }
}

static void libsais_radix_sort_set_markers_32s_6k_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads) {
  {
    UNUSED(threads);

    fast_sint_t serial_block_start = 0;
    fast_sint_t serial_block_size = (fast_sint_t)alphabet_size - 1;

    libsais_radix_sort_set_markers_32s_6k(
        SA, induction_bucket, serial_block_start, serial_block_size);
  }
}

static void libsais_radix_sort_set_markers_32s_4k_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads) {
  {
    UNUSED(threads);

    fast_sint_t serial_block_start = 0;
    fast_sint_t serial_block_size = (fast_sint_t)alphabet_size - 1;

    libsais_radix_sort_set_markers_32s_4k(
        SA, induction_bucket, serial_block_start, serial_block_size);
  }
}

static void libsais_initialize_buckets_for_partial_sorting_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT buckets,
    LIBSAIS_LMS_PARTITION partition) {
  sa_sint_t first_lms_suffix = partition.first_lms_suffix;
  sa_sint_t left_suffixes_count = partition.left_suffixes_count;

  sa_sint_t *RESTRICT temp_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];

  buckets[BUCKETS_INDEX4((fast_uint_t)text[first_lms_suffix], 1)]++;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t sum0 = left_suffixes_count + 1;
  sa_sint_t sum1 = 0;
  for (index = BUCKETS_INDEX4(0, 0), other_index = BUCKETS_INDEX2(0, 0);
       index <= BUCKETS_INDEX4(ALPHABET_SIZE - 1, 0);
       index += BUCKETS_INDEX4(1, 0), other_index += BUCKETS_INDEX2(1, 0)) {
    temp_bucket[other_index + BUCKETS_INDEX2(0, 0)] = sum0;

    sum0 += buckets[index + BUCKETS_INDEX4(0, 0)] +
            buckets[index + BUCKETS_INDEX4(0, 2)];
    sum1 += buckets[index + BUCKETS_INDEX4(0, 1)];

    buckets[other_index + BUCKETS_INDEX2(0, 0)] = sum0;
    buckets[other_index + BUCKETS_INDEX2(0, 1)] = sum1;
  }
}

static void libsais_initialize_buckets_for_partial_sorting_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT buckets, LIBSAIS_LMS_PARTITION partition) {
  sa_sint_t first_lms_suffix = partition.first_lms_suffix;
  sa_sint_t left_suffixes_count = partition.left_suffixes_count;

  sa_sint_t *RESTRICT temp_bucket = &buckets[4 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t sum0 = left_suffixes_count + 1;
  sa_sint_t sum1 = 0;
  sa_sint_t sum2 = 0;
  for (first_lms_suffix = text[first_lms_suffix], index = BUCKETS_INDEX4(0, 0),
      other_index = BUCKETS_INDEX2(0, 0);
       index != BUCKETS_INDEX4((fast_sint_t)first_lms_suffix, 0);
       index += BUCKETS_INDEX4(1, 0), other_index += BUCKETS_INDEX2(1, 0)) {
    sa_sint_t SS = buckets[index + BUCKETS_INDEX4(0, 0)];
    sa_sint_t LS = buckets[index + BUCKETS_INDEX4(0, 1)];
    sa_sint_t SL = buckets[index + BUCKETS_INDEX4(0, 2)];
    sa_sint_t LL = buckets[index + BUCKETS_INDEX4(0, 3)];

    buckets[index + BUCKETS_INDEX4(0, 0)] = sum0;
    buckets[index + BUCKETS_INDEX4(0, 1)] = sum2;
    buckets[index + BUCKETS_INDEX4(0, 2)] = 0;
    buckets[index + BUCKETS_INDEX4(0, 3)] = 0;

    sum0 += SS + SL;
    sum1 += LS;
    sum2 += LS + LL;

    temp_bucket[other_index + BUCKETS_INDEX2(0, 0)] = sum0;
    temp_bucket[other_index + BUCKETS_INDEX2(0, 1)] = sum1;
  }

  for (sum1 += 1; index <= BUCKETS_INDEX4((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX4(1, 0), other_index += BUCKETS_INDEX2(1, 0)) {
    sa_sint_t SS = buckets[index + BUCKETS_INDEX4(0, 0)];
    sa_sint_t LS = buckets[index + BUCKETS_INDEX4(0, 1)];
    sa_sint_t SL = buckets[index + BUCKETS_INDEX4(0, 2)];
    sa_sint_t LL = buckets[index + BUCKETS_INDEX4(0, 3)];

    buckets[index + BUCKETS_INDEX4(0, 0)] = sum0;
    buckets[index + BUCKETS_INDEX4(0, 1)] = sum2;
    buckets[index + BUCKETS_INDEX4(0, 2)] = 0;
    buckets[index + BUCKETS_INDEX4(0, 3)] = 0;

    sum0 += SS + SL;
    sum1 += LS;
    sum2 += LS + LL;

    temp_bucket[other_index + BUCKETS_INDEX2(0, 0)] = sum0;
    temp_bucket[other_index + BUCKETS_INDEX2(0, 1)] = sum1;
  }
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_8u(
    const uint8_t *RESTRICT text, LIBSAIS_SORT_BUFFERS sort_buffers,
    sa_sint_t group_number, LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t *RESTRICT SA = sort_buffers.SA;
  sa_sint_t *RESTRICT buckets = sort_buffers.buckets;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - prefetch_distance - 1;
       index < other_index; index += 2) {
    libsais_prefetchr(&SA[index + (2 * prefetch_distance)]);

    libsais_prefetchr(
        &text[libsais_sa_and(SA[index + prefetch_distance + 0], SAINT_MAX)] -
        1);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index + prefetch_distance + 0], SAINT_MAX)] -
        2);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index + prefetch_distance + 1], SAINT_MAX)] -
        1);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index + prefetch_distance + 1], SAINT_MAX)] -
        2);

    sa_sint_t p0 = SA[index + 0];
    group_number += (p0 < 0);
    p0 = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t v0 = BUCKETS_INDEX2(text[p0 - 1], text[p0 - 2] >= text[p0 - 1]);
    SA[induction_bucket[v0]++] = libsais_sa_or(
        p0 - 1, libsais_sa_marker(distinct_names[v0] != group_number,
                                  (unsigned)(SAINT_BIT - 1)));
    distinct_names[v0] = group_number;

    sa_sint_t p1 = SA[index + 1];
    group_number += (p1 < 0);
    p1 = libsais_sa_and(p1, SAINT_MAX);
    sa_sint_t v1 = BUCKETS_INDEX2(text[p1 - 1], text[p1 - 2] >= text[p1 - 1]);
    SA[induction_bucket[v1]++] = libsais_sa_or(
        p1 - 1, libsais_sa_marker(distinct_names[v1] != group_number,
                                  (unsigned)(SAINT_BIT - 1)));
    distinct_names[v1] = group_number;
  }

  for (other_index += prefetch_distance + 1; index < other_index; index += 1) {
    sa_sint_t suffix_position = SA[index];
    group_number += (suffix_position < 0);
    suffix_position = libsais_sa_and(suffix_position, SAINT_MAX);
    sa_sint_t bucket_index =
        BUCKETS_INDEX2(text[suffix_position - 1],
                       text[suffix_position - 2] >= text[suffix_position - 1]);
    SA[induction_bucket[bucket_index]++] = libsais_sa_or(
        suffix_position - 1,
        libsais_sa_marker(distinct_names[bucket_index] != group_number,
                          (unsigned)(SAINT_BIT - 1)));
    distinct_names[bucket_index] = group_number;
  }

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    sa_sint_t left_suffixes_count, LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  SA[induction_bucket[BUCKETS_INDEX2(text[length - 1],
                                     text[length - 2] >= text[length - 1])]++] =
      libsais_sa_or(length - 1, SAINT_MIN);
  distinct_names[BUCKETS_INDEX2(
      text[length - 1], text[length - 2] >= text[length - 1])] = ++group_number;

  UNUSED(threads);
  {
    group_number = libsais_partial_sorting_scan_left_to_right_8u(
        text,
        (LIBSAIS_SORT_BUFFERS){
            .SA = SA,
            .buckets = buckets,
        },
        group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = left_suffixes_count,
        });
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t group_number,
    LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - (2 * prefetch_distance) - 1;
       index < other_index; index += 2) {
    libsais_prefetchr(&SA[index + (3 * prefetch_distance)]);

    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index + (2 * prefetch_distance) + 0], SAINT_MAX)] -
                      1);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index + (2 * prefetch_distance) + 0], SAINT_MAX)] -
                      2);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index + (2 * prefetch_distance) + 1], SAINT_MAX)] -
                      1);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index + (2 * prefetch_distance) + 1], SAINT_MAX)] -
                      2);

    sa_sint_t p0 = libsais_sa_and(SA[index + prefetch_distance + 0], SAINT_MAX);
    sa_sint_t v0 = BUCKETS_INDEX4(text[p0 - (p0 > 0)], 0);
    libsais_prefetchw(&buckets[v0]);
    sa_sint_t p1 = libsais_sa_and(SA[index + prefetch_distance + 1], SAINT_MAX);
    sa_sint_t v1 = BUCKETS_INDEX4(text[p1 - (p1 > 0)], 0);
    libsais_prefetchw(&buckets[v1]);

    sa_sint_t p2 = SA[index + 0];
    group_number += (p2 < 0);
    p2 = libsais_sa_and(p2, SAINT_MAX);
    sa_sint_t v2 = BUCKETS_INDEX4(text[p2 - 1], text[p2 - 2] >= text[p2 - 1]);
    SA[buckets[v2]++] =
        libsais_sa_or(p2 - 1, libsais_sa_marker(buckets[2 + v2] != group_number,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v2] = group_number;

    sa_sint_t p3 = SA[index + 1];
    group_number += (p3 < 0);
    p3 = libsais_sa_and(p3, SAINT_MAX);
    sa_sint_t v3 = BUCKETS_INDEX4(text[p3 - 1], text[p3 - 2] >= text[p3 - 1]);
    SA[buckets[v3]++] =
        libsais_sa_or(p3 - 1, libsais_sa_marker(buckets[2 + v3] != group_number,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v3] = group_number;
  }

  for (other_index += (2 * prefetch_distance) + 1; index < other_index;
       index += 1) {
    sa_sint_t suffix_position = SA[index];
    group_number += (suffix_position < 0);
    suffix_position = libsais_sa_and(suffix_position, SAINT_MAX);
    sa_sint_t bucket_index =
        BUCKETS_INDEX4(text[suffix_position - 1],
                       text[suffix_position - 2] >= text[suffix_position - 1]);
    SA[buckets[bucket_index]++] = libsais_sa_or(
        suffix_position - 1,
        libsais_sa_marker(buckets[2 + bucket_index] != group_number,
                          (unsigned)(SAINT_BIT - 1)));
    buckets[2 + bucket_index] = group_number;
  }

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    sa_sint_t group_number, LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket =
      &buckets[2 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - (2 * prefetch_distance) - 1;
       index < other_index; index += 2) {
    libsais_prefetchw(&SA[index + (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index + (2 * prefetch_distance) + 0];
    const sa_sint_t *Ts0 =
        &text[s0 > 0 ? libsais_sa_and(s0, libsais_sa_not(SUFFIX_GROUP_MARKER))
                     : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[index + (2 * prefetch_distance) + 1];
    const sa_sint_t *Ts1 =
        &text[s1 > 0 ? libsais_sa_and(s1, libsais_sa_not(SUFFIX_GROUP_MARKER))
                     : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);
    sa_sint_t s2 = SA[index + (1 * prefetch_distance) + 0];
    if (s2 > 0) {
      const fast_sint_t Ts2 =
          text[libsais_sa_and(s2, libsais_sa_not(SUFFIX_GROUP_MARKER)) - 1];
      libsais_prefetchw(&induction_bucket[Ts2]);
      libsais_prefetchw(&distinct_names[BUCKETS_INDEX2(Ts2, 0)]);
    }
    sa_sint_t s3 = SA[index + (1 * prefetch_distance) + 1];
    if (s3 > 0) {
      const fast_sint_t Ts3 =
          text[libsais_sa_and(s3, libsais_sa_not(SUFFIX_GROUP_MARKER)) - 1];
      libsais_prefetchw(&induction_bucket[Ts3]);
      libsais_prefetchw(&distinct_names[BUCKETS_INDEX2(Ts3, 0)]);
    }

    sa_sint_t p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      SA[index + 0] = 0;
      group_number +=
          (sa_sint_t)((sa_uint_t)p0 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      p0 = libsais_sa_and(p0, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t v0 = BUCKETS_INDEX2(text[p0 - 1], text[p0 - 2] < text[p0 - 1]);
      SA[induction_bucket[text[p0 - 1]]++] = libsais_sa_or(
          libsais_sa_or(p0 - 1, libsais_sa_marker(text[p0 - 2] < text[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[v0] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[v0] = group_number;
    }

    sa_sint_t p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      SA[index + 1] = 0;
      group_number +=
          (sa_sint_t)((sa_uint_t)p1 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      p1 = libsais_sa_and(p1, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t v1 = BUCKETS_INDEX2(text[p1 - 1], text[p1 - 2] < text[p1 - 1]);
      SA[induction_bucket[text[p1 - 1]]++] = libsais_sa_or(
          libsais_sa_or(p1 - 1, libsais_sa_marker(text[p1 - 2] < text[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[v1] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[v1] = group_number;
    }
  }

  for (other_index += (2 * prefetch_distance) + 1; index < other_index;
       index += 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      SA[index] = 0;
      group_number += (sa_sint_t)((sa_uint_t)suffix_position >>
                                  (unsigned)(SUFFIX_GROUP_BIT - 1));
      suffix_position =
          libsais_sa_and(suffix_position, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t bucket_index =
          BUCKETS_INDEX2(text[suffix_position - 1],
                         text[suffix_position - 2] < text[suffix_position - 1]);
      SA[induction_bucket[text[suffix_position - 1]]++] = libsais_sa_or(
          libsais_sa_or(suffix_position - 1,
                        libsais_sa_marker(text[suffix_position - 2] <
                                              text[suffix_position - 1],
                                          (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[bucket_index] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[bucket_index] = group_number;
    }
  }

  return group_number;
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - (2 * prefetch_distance) - 1;
       index < other_index; index += 2) {
    libsais_prefetchw(&SA[index + (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index + (2 * prefetch_distance) + 0];
    const sa_sint_t *Ts0 = &text[s0 > 0 ? s0 : 1];
    libsais_prefetchr(Ts0 - 1);
    sa_sint_t s1 = SA[index + (2 * prefetch_distance) + 1];
    const sa_sint_t *Ts1 = &text[s1 > 0 ? s1 : 1];
    libsais_prefetchr(Ts1 - 1);
    sa_sint_t s2 = SA[index + (1 * prefetch_distance) + 0];
    if (s2 > 0) {
      libsais_prefetchw(&induction_bucket[text[s2 - 1]]);
      libsais_prefetchr(&text[s2] - 2);
    }
    sa_sint_t s3 = SA[index + (1 * prefetch_distance) + 1];
    if (s3 > 0) {
      libsais_prefetchw(&induction_bucket[text[s3 - 1]]);
      libsais_prefetchr(&text[s3] - 2);
    }

    sa_sint_t p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      SA[index + 0] = 0;
      SA[induction_bucket[text[p0 - 1]]++] =
          libsais_sa_or(p0 - 1, libsais_sa_marker(text[p0 - 2] < text[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      SA[index + 1] = 0;
      SA[induction_bucket[text[p1 - 1]]++] =
          libsais_sa_or(p1 - 1, libsais_sa_marker(text[p1 - 2] < text[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index += (2 * prefetch_distance) + 1; index < other_index;
       index += 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      SA[index] = 0;
      SA[induction_bucket[text[suffix_position - 1]]++] = libsais_sa_or(
          suffix_position - 1, libsais_sa_marker(text[suffix_position - 2] <
                                                     text[suffix_position - 1],
                                                 (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t left_suffixes_count,
    LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  SA[buckets[BUCKETS_INDEX4(text[length - 1],
                            text[length - 2] >= text[length - 1])]++] =
      libsais_sa_or(length - 1, SAINT_MIN);
  buckets[2 + BUCKETS_INDEX4(text[length - 1],
                             text[length - 2] >= text[length - 1])] =
      ++group_number;

  UNUSED(threads);
  {
    group_number = libsais_partial_sorting_scan_left_to_right_32s_6k(
        text, SA, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = left_suffixes_count,
        });
  }
  UNUSED(thread_state);

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_4k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  sa_sint_t *RESTRICT induction_bucket =
      &buckets[2 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)alphabet_size];

  SA[induction_bucket[text[length - 1]]++] = libsais_sa_or(
      libsais_sa_or(length - 1,
                    libsais_sa_marker(text[length - 2] < text[length - 1],
                                      (unsigned)(SAINT_BIT - 1))),
      SUFFIX_GROUP_MARKER);
  distinct_names[BUCKETS_INDEX2(
      text[length - 1], text[length - 2] < text[length - 1])] = ++group_number;

  UNUSED(threads);
  {
    group_number = libsais_partial_sorting_scan_left_to_right_32s_4k(
        text, SA, alphabet_size, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = length,
        });
  }
  UNUSED(thread_state);

  return group_number;
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  SA[buckets[text[length - 1]]++] = libsais_sa_or(
      length - 1, libsais_sa_marker(text[length - 2] < text[length - 1],
                                    (unsigned)(SAINT_BIT - 1)));

  UNUSED(threads);
  {
    libsais_partial_sorting_scan_left_to_right_32s_1k(text, SA, buckets, 0,
                                                      length);
  }
  UNUSED(thread_state);
}

static void libsais_partial_sorting_shift_markers_8u_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, const sa_sint_t *RESTRICT buckets,
    sa_sint_t threads) {
  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT temp_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];

  fast_sint_t symbol = 0;

  UNUSED(threads);
  UNUSED(length);
  for (symbol = BUCKETS_INDEX2(ALPHABET_SIZE - 1, 0);
       symbol >= BUCKETS_INDEX2(1, 0); symbol -= BUCKETS_INDEX2(1, 0)) {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t suffix_marker = SAINT_MIN;
    for (index = (fast_sint_t)temp_bucket[symbol] - 1,
        other_index = (fast_sint_t)buckets[symbol - BUCKETS_INDEX2(1, 0)] +
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchw(&SA[index - prefetch_distance]);

      sa_sint_t p0 = SA[index - 0];
      sa_sint_t q0 =
          libsais_sa_xor(libsais_sa_and(p0, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q0);
      SA[index - 0] = libsais_sa_xor(p0, q0);
      sa_sint_t p1 = SA[index - 1];
      sa_sint_t q1 =
          libsais_sa_xor(libsais_sa_and(p1, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q1);
      SA[index - 1] = libsais_sa_xor(p1, q1);
      sa_sint_t p2 = SA[index - 2];
      sa_sint_t q2 =
          libsais_sa_xor(libsais_sa_and(p2, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q2);
      SA[index - 2] = libsais_sa_xor(p2, q2);
      sa_sint_t p3 = SA[index - 3];
      sa_sint_t q3 =
          libsais_sa_xor(libsais_sa_and(p3, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q3);
      SA[index - 3] = libsais_sa_xor(p3, q3);
    }

    for (other_index -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index >= other_index;
         index -= 1) {
      sa_sint_t suffix_position = SA[index];
      sa_sint_t other_suffix = libsais_sa_xor(
          libsais_sa_and(suffix_position, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, other_suffix);
      SA[index] = libsais_sa_xor(suffix_position, other_suffix);
    }
  }
}

static void libsais_partial_sorting_shift_markers_32s_6k_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    const sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT temp_bucket =
      &buckets[4 * (fast_sint_t)alphabet_size];

  fast_sint_t symbol = 0;

  UNUSED(threads);
  for (symbol = (fast_sint_t)alphabet_size - 1; symbol >= 1; symbol -= 1) {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t suffix_marker = SAINT_MIN;
    for (index = (fast_sint_t)buckets[BUCKETS_INDEX4(symbol, 0)] - 1,
        other_index = (fast_sint_t)temp_bucket[BUCKETS_INDEX2(symbol - 1, 0)] +
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchw(&SA[index - prefetch_distance]);

      sa_sint_t p0 = SA[index - 0];
      sa_sint_t q0 =
          libsais_sa_xor(libsais_sa_and(p0, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q0);
      SA[index - 0] = libsais_sa_xor(p0, q0);
      sa_sint_t p1 = SA[index - 1];
      sa_sint_t q1 =
          libsais_sa_xor(libsais_sa_and(p1, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q1);
      SA[index - 1] = libsais_sa_xor(p1, q1);
      sa_sint_t p2 = SA[index - 2];
      sa_sint_t q2 =
          libsais_sa_xor(libsais_sa_and(p2, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q2);
      SA[index - 2] = libsais_sa_xor(p2, q2);
      sa_sint_t p3 = SA[index - 3];
      sa_sint_t q3 =
          libsais_sa_xor(libsais_sa_and(p3, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, q3);
      SA[index - 3] = libsais_sa_xor(p3, q3);
    }

    for (other_index -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index >= other_index;
         index -= 1) {
      sa_sint_t suffix_position = SA[index];
      sa_sint_t other_suffix = libsais_sa_xor(
          libsais_sa_and(suffix_position, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, other_suffix);
      SA[index] = libsais_sa_xor(suffix_position, other_suffix);
    }
  }
}

static void libsais_partial_sorting_shift_markers_32s_4k(sa_sint_t *RESTRICT SA,
                                                         sa_sint_t length) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  sa_sint_t suffix_marker = SUFFIX_GROUP_MARKER;
  for (index = (fast_sint_t)length - 1;
       index >= (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchw(&SA[index - prefetch_distance]);

    sa_sint_t p0 = SA[index - 0];
    sa_sint_t q0 = libsais_sa_and(
        libsais_sa_xor(libsais_sa_and(p0, SUFFIX_GROUP_MARKER), suffix_marker),
        libsais_sa_marker(p0 > 0, (unsigned)(SUFFIX_GROUP_BIT - 1)));
    suffix_marker = libsais_sa_xor(suffix_marker, q0);
    SA[index - 0] = libsais_sa_xor(p0, q0);
    sa_sint_t p1 = SA[index - 1];
    sa_sint_t q1 = libsais_sa_and(
        libsais_sa_xor(libsais_sa_and(p1, SUFFIX_GROUP_MARKER), suffix_marker),
        libsais_sa_marker(p1 > 0, (unsigned)(SUFFIX_GROUP_BIT - 1)));
    suffix_marker = libsais_sa_xor(suffix_marker, q1);
    SA[index - 1] = libsais_sa_xor(p1, q1);
    sa_sint_t p2 = SA[index - 2];
    sa_sint_t q2 = libsais_sa_and(
        libsais_sa_xor(libsais_sa_and(p2, SUFFIX_GROUP_MARKER), suffix_marker),
        libsais_sa_marker(p2 > 0, (unsigned)(SUFFIX_GROUP_BIT - 1)));
    suffix_marker = libsais_sa_xor(suffix_marker, q2);
    SA[index - 2] = libsais_sa_xor(p2, q2);
    sa_sint_t p3 = SA[index - 3];
    sa_sint_t q3 = libsais_sa_and(
        libsais_sa_xor(libsais_sa_and(p3, SUFFIX_GROUP_MARKER), suffix_marker),
        libsais_sa_marker(p3 > 0, (unsigned)(SUFFIX_GROUP_BIT - 1)));
    suffix_marker = libsais_sa_xor(suffix_marker, q3);
    SA[index - 3] = libsais_sa_xor(p3, q3);
  }

  for (; index >= 0; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    sa_sint_t other_suffix = libsais_sa_and(
        libsais_sa_xor(libsais_sa_and(suffix_position, SUFFIX_GROUP_MARKER),
                       suffix_marker),
        libsais_sa_marker(suffix_position > 0,
                          (unsigned)(SUFFIX_GROUP_BIT - 1)));
    suffix_marker = libsais_sa_xor(suffix_marker, other_suffix);
    SA[index] = libsais_sa_xor(suffix_position, other_suffix);
  }
}

static void
libsais_partial_sorting_shift_buckets_32s_6k(sa_sint_t alphabet_size,
                                             sa_sint_t *RESTRICT buckets) {
  sa_sint_t *RESTRICT temp_bucket = &buckets[4 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  for (index = BUCKETS_INDEX2(0, 0);
       index <= BUCKETS_INDEX2((fast_sint_t)alphabet_size - 1, 0);
       index += BUCKETS_INDEX2(1, 0)) {
    buckets[(2 * index) + BUCKETS_INDEX4(0, 0)] =
        temp_bucket[index + BUCKETS_INDEX2(0, 0)];
    buckets[(2 * index) + BUCKETS_INDEX4(0, 1)] =
        temp_bucket[index + BUCKETS_INDEX2(0, 1)];
  }
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, LIBSAIS_SORT_BUFFERS sort_buffers,
    sa_sint_t group_number, LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t *RESTRICT SA = sort_buffers.SA;
  sa_sint_t *RESTRICT buckets = sort_buffers.buckets;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + prefetch_distance + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchr(&SA[index - (2 * prefetch_distance)]);

    libsais_prefetchr(
        &text[libsais_sa_and(SA[index - prefetch_distance - 0], SAINT_MAX)] -
        1);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index - prefetch_distance - 0], SAINT_MAX)] -
        2);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index - prefetch_distance - 1], SAINT_MAX)] -
        1);
    libsais_prefetchr(
        &text[libsais_sa_and(SA[index - prefetch_distance - 1], SAINT_MAX)] -
        2);

    sa_sint_t p0 = SA[index - 0];
    group_number += (p0 < 0);
    p0 = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t v0 = BUCKETS_INDEX2(text[p0 - 1], text[p0 - 2] > text[p0 - 1]);
    SA[--induction_bucket[v0]] = libsais_sa_or(
        p0 - 1, libsais_sa_marker(distinct_names[v0] != group_number,
                                  (unsigned)(SAINT_BIT - 1)));
    distinct_names[v0] = group_number;

    sa_sint_t p1 = SA[index - 1];
    group_number += (p1 < 0);
    p1 = libsais_sa_and(p1, SAINT_MAX);
    sa_sint_t v1 = BUCKETS_INDEX2(text[p1 - 1], text[p1 - 2] > text[p1 - 1]);
    SA[--induction_bucket[v1]] = libsais_sa_or(
        p1 - 1, libsais_sa_marker(distinct_names[v1] != group_number,
                                  (unsigned)(SAINT_BIT - 1)));
    distinct_names[v1] = group_number;
  }

  for (other_index -= prefetch_distance + 1; index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    group_number += (suffix_position < 0);
    suffix_position = libsais_sa_and(suffix_position, SAINT_MAX);
    sa_sint_t bucket_index =
        BUCKETS_INDEX2(text[suffix_position - 1],
                       text[suffix_position - 2] > text[suffix_position - 1]);
    SA[--induction_bucket[bucket_index]] = libsais_sa_or(
        suffix_position - 1,
        libsais_sa_marker(distinct_names[bucket_index] != group_number,
                          (unsigned)(SAINT_BIT - 1)));
    distinct_names[bucket_index] = group_number;
  }

  return group_number;
}

static void libsais_partial_sorting_scan_right_to_left_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    LIBSAIS_LMS_PARTITION partition, LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  sa_sint_t first_lms_suffix = partition.first_lms_suffix;
  sa_sint_t left_suffixes_count = partition.left_suffixes_count;

  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  fast_sint_t scan_start = (fast_sint_t)left_suffixes_count + 1;
  fast_sint_t scan_end = (fast_sint_t)length - (fast_sint_t)first_lms_suffix;

  UNUSED(threads);
  {
    libsais_partial_sorting_scan_right_to_left_8u(
        text,
        (LIBSAIS_SORT_BUFFERS){
            .SA = SA,
            .buckets = buckets,
        },
        group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = scan_start,
            .size = scan_end - scan_start,
        });
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t group_number,
    LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchr(&SA[index - (3 * prefetch_distance)]);

    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index - (2 * prefetch_distance) - 0], SAINT_MAX)] -
                      1);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index - (2 * prefetch_distance) - 0], SAINT_MAX)] -
                      2);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index - (2 * prefetch_distance) - 1], SAINT_MAX)] -
                      1);
    libsais_prefetchr(&text[libsais_sa_and(
                          SA[index - (2 * prefetch_distance) - 1], SAINT_MAX)] -
                      2);

    sa_sint_t p0 = libsais_sa_and(SA[index - prefetch_distance - 0], SAINT_MAX);
    sa_sint_t v0 = BUCKETS_INDEX4(text[p0 - (p0 > 0)], 0);
    libsais_prefetchw(&buckets[v0]);
    sa_sint_t p1 = libsais_sa_and(SA[index - prefetch_distance - 1], SAINT_MAX);
    sa_sint_t v1 = BUCKETS_INDEX4(text[p1 - (p1 > 0)], 0);
    libsais_prefetchw(&buckets[v1]);

    sa_sint_t p2 = SA[index - 0];
    group_number += (p2 < 0);
    p2 = libsais_sa_and(p2, SAINT_MAX);
    sa_sint_t v2 = BUCKETS_INDEX4(text[p2 - 1], text[p2 - 2] > text[p2 - 1]);
    SA[--buckets[v2]] =
        libsais_sa_or(p2 - 1, libsais_sa_marker(buckets[2 + v2] != group_number,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v2] = group_number;

    sa_sint_t p3 = SA[index - 1];
    group_number += (p3 < 0);
    p3 = libsais_sa_and(p3, SAINT_MAX);
    sa_sint_t v3 = BUCKETS_INDEX4(text[p3 - 1], text[p3 - 2] > text[p3 - 1]);
    SA[--buckets[v3]] =
        libsais_sa_or(p3 - 1, libsais_sa_marker(buckets[2 + v3] != group_number,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v3] = group_number;
  }

  for (other_index -= (2 * prefetch_distance) + 1; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    group_number += (suffix_position < 0);
    suffix_position = libsais_sa_and(suffix_position, SAINT_MAX);
    sa_sint_t bucket_index =
        BUCKETS_INDEX4(text[suffix_position - 1],
                       text[suffix_position - 2] > text[suffix_position - 1]);
    SA[--buckets[bucket_index]] = libsais_sa_or(
        suffix_position - 1,
        libsais_sa_marker(buckets[2 + bucket_index] != group_number,
                          (unsigned)(SAINT_BIT - 1)));
    buckets[2 + bucket_index] = group_number;
  }

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    sa_sint_t group_number, LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket =
      &buckets[3 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchw(&SA[index - (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index - (2 * prefetch_distance) - 0];
    const sa_sint_t *Ts0 =
        &text[s0 > 0 ? libsais_sa_and(s0, libsais_sa_not(SUFFIX_GROUP_MARKER))
                     : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[index - (2 * prefetch_distance) - 1];
    const sa_sint_t *Ts1 =
        &text[s1 > 0 ? libsais_sa_and(s1, libsais_sa_not(SUFFIX_GROUP_MARKER))
                     : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);
    sa_sint_t s2 = SA[index - (1 * prefetch_distance) - 0];
    if (s2 > 0) {
      const fast_sint_t Ts2 =
          text[libsais_sa_and(s2, libsais_sa_not(SUFFIX_GROUP_MARKER)) - 1];
      libsais_prefetchw(&induction_bucket[Ts2]);
      libsais_prefetchw(&distinct_names[BUCKETS_INDEX2(Ts2, 0)]);
    }
    sa_sint_t s3 = SA[index - (1 * prefetch_distance) - 1];
    if (s3 > 0) {
      const fast_sint_t Ts3 =
          text[libsais_sa_and(s3, libsais_sa_not(SUFFIX_GROUP_MARKER)) - 1];
      libsais_prefetchw(&induction_bucket[Ts3]);
      libsais_prefetchw(&distinct_names[BUCKETS_INDEX2(Ts3, 0)]);
    }

    sa_sint_t p0 = SA[index - 0];
    if (p0 > 0) {
      SA[index - 0] = 0;
      group_number +=
          (sa_sint_t)((sa_uint_t)p0 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      p0 = libsais_sa_and(p0, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t v0 = BUCKETS_INDEX2(text[p0 - 1], text[p0 - 2] > text[p0 - 1]);
      SA[--induction_bucket[text[p0 - 1]]] = libsais_sa_or(
          libsais_sa_or(p0 - 1, libsais_sa_marker(text[p0 - 2] > text[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[v0] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[v0] = group_number;
    }

    sa_sint_t p1 = SA[index - 1];
    if (p1 > 0) {
      SA[index - 1] = 0;
      group_number +=
          (sa_sint_t)((sa_uint_t)p1 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      p1 = libsais_sa_and(p1, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t v1 = BUCKETS_INDEX2(text[p1 - 1], text[p1 - 2] > text[p1 - 1]);
      SA[--induction_bucket[text[p1 - 1]]] = libsais_sa_or(
          libsais_sa_or(p1 - 1, libsais_sa_marker(text[p1 - 2] > text[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[v1] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[v1] = group_number;
    }
  }

  for (other_index -= (2 * prefetch_distance) + 1; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    if (suffix_position > 0) {
      SA[index] = 0;
      group_number += (sa_sint_t)((sa_uint_t)suffix_position >>
                                  (unsigned)(SUFFIX_GROUP_BIT - 1));
      suffix_position =
          libsais_sa_and(suffix_position, libsais_sa_not(SUFFIX_GROUP_MARKER));
      sa_sint_t bucket_index =
          BUCKETS_INDEX2(text[suffix_position - 1],
                         text[suffix_position - 2] > text[suffix_position - 1]);
      SA[--induction_bucket[text[suffix_position - 1]]] = libsais_sa_or(
          libsais_sa_or(suffix_position - 1,
                        libsais_sa_marker(text[suffix_position - 2] >
                                              text[suffix_position - 1],
                                          (unsigned)(SAINT_BIT - 1))),
          libsais_sa_marker(distinct_names[bucket_index] != group_number,
                            (unsigned)(SUFFIX_GROUP_BIT - 1)));
      distinct_names[bucket_index] = group_number;
    }
  }

  return group_number;
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchw(&SA[index - (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index - (2 * prefetch_distance) - 0];
    const sa_sint_t *Ts0 = &text[s0 > 0 ? s0 : 1];
    libsais_prefetchr(Ts0 - 1);
    sa_sint_t s1 = SA[index - (2 * prefetch_distance) - 1];
    const sa_sint_t *Ts1 = &text[s1 > 0 ? s1 : 1];
    libsais_prefetchr(Ts1 - 1);
    sa_sint_t s2 = SA[index - (1 * prefetch_distance) - 0];
    if (s2 > 0) {
      libsais_prefetchw(&induction_bucket[text[s2 - 1]]);
      libsais_prefetchr(&text[s2] - 2);
    }
    sa_sint_t s3 = SA[index - (1 * prefetch_distance) - 1];
    if (s3 > 0) {
      libsais_prefetchw(&induction_bucket[text[s3 - 1]]);
      libsais_prefetchr(&text[s3] - 2);
    }

    sa_sint_t p0 = SA[index - 0];
    if (p0 > 0) {
      SA[index - 0] = 0;
      SA[--induction_bucket[text[p0 - 1]]] =
          libsais_sa_or(p0 - 1, libsais_sa_marker(text[p0 - 2] > text[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index - 1];
    if (p1 > 0) {
      SA[index - 1] = 0;
      SA[--induction_bucket[text[p1 - 1]]] =
          libsais_sa_or(p1 - 1, libsais_sa_marker(text[p1 - 2] > text[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index -= (2 * prefetch_distance) + 1; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    if (suffix_position > 0) {
      SA[index] = 0;
      SA[--induction_bucket[text[suffix_position - 1]]] = libsais_sa_or(
          suffix_position - 1, libsais_sa_marker(text[suffix_position - 2] >
                                                     text[suffix_position - 1],
                                                 (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, LIBSAIS_LMS_PARTITION partition,
    LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  sa_sint_t first_lms_suffix = partition.first_lms_suffix;
  sa_sint_t left_suffixes_count = partition.left_suffixes_count;

  fast_sint_t scan_start = (fast_sint_t)left_suffixes_count + 1;
  fast_sint_t scan_end = (fast_sint_t)length - (fast_sint_t)first_lms_suffix;

  UNUSED(threads);
  {
    group_number = libsais_partial_sorting_scan_right_to_left_32s_6k(
        text, SA, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = scan_start,
            .size = scan_end - scan_start,
        });
  }
  UNUSED(thread_state);

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_4k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  UNUSED(threads);
  {
    group_number = libsais_partial_sorting_scan_right_to_left_32s_4k(
        text, SA, alphabet_size, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = length,
        });
  }
  UNUSED(thread_state);

  return group_number;
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  {
    libsais_partial_sorting_scan_right_to_left_32s_1k(text, SA, buckets, 0,
                                                      length);
  }
  UNUSED(thread_state);
}

static fast_sint_t libsais_partial_sorting_gather_lms_suffixes_32s_4k(
    sa_sint_t *RESTRICT SA, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  fast_sint_t span_length = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1),
      span_length = serial_block_start;
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index + prefetch_distance]);

    sa_uint_t s0 = (sa_uint_t)SA[index + 0];
    SA[span_length] = (sa_sint_t)((s0 - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                                  ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)s0 < 0);
    sa_uint_t s1 = (sa_uint_t)SA[index + 1];
    SA[span_length] = (sa_sint_t)((s1 - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                                  ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)s1 < 0);
    sa_uint_t s2 = (sa_uint_t)SA[index + 2];
    SA[span_length] = (sa_sint_t)((s2 - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                                  ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)s2 < 0);
    sa_uint_t s3 = (sa_uint_t)SA[index + 3];
    SA[span_length] = (sa_sint_t)((s3 - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                                  ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)s3 < 0);
  }

  for (other_index += LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index < other_index;
       index += 1) {
    sa_uint_t suffix_value = (sa_uint_t)SA[index];
    SA[span_length] =
        (sa_sint_t)((suffix_value - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                    ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)suffix_value < 0);
  }

  return span_length;
}

static fast_sint_t libsais_partial_sorting_gather_lms_suffixes_32s_1k(
    sa_sint_t *RESTRICT SA, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  fast_sint_t span_length = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1),
      span_length = serial_block_start;
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index + prefetch_distance]);

    sa_sint_t s0 = SA[index + 0];
    SA[span_length] = libsais_sa_and(s0, SAINT_MAX);
    span_length += (s0 < 0);
    sa_sint_t s1 = SA[index + 1];
    SA[span_length] = libsais_sa_and(s1, SAINT_MAX);
    span_length += (s1 < 0);
    sa_sint_t s2 = SA[index + 2];
    SA[span_length] = libsais_sa_and(s2, SAINT_MAX);
    span_length += (s2 < 0);
    sa_sint_t s3 = SA[index + 3];
    SA[span_length] = libsais_sa_and(s3, SAINT_MAX);
    span_length += (s3 < 0);
  }

  for (other_index += LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index < other_index;
       index += 1) {
    sa_sint_t suffix_value = SA[index];
    SA[span_length] = libsais_sa_and(suffix_value, SAINT_MAX);
    span_length += (suffix_value < 0);
  }

  return span_length;
}

static void libsais_partial_sorting_gather_lms_suffixes_32s_4k_serial(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(parallel_range.threads);
  UNUSED(thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_4k(SA, 0,
                                                     parallel_range.length);
}

static void libsais_partial_sorting_gather_lms_suffixes_32s_1k_serial(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(parallel_range.threads);
  UNUSED(thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_1k(SA, 0,
                                                     parallel_range.length);
}

static void libsais_induce_partial_order_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    sa_sint_t first_lms_suffix, sa_sint_t left_suffixes_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(&buckets[(size_t)2 * ALPHABET_SIZE], 0,
         (size_t)2 * ALPHABET_SIZE * sizeof(sa_sint_t));

  sa_sint_t group_number = libsais_partial_sorting_scan_left_to_right_8u_serial(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      buckets, left_suffixes_count,
      (LIBSAIS_PARALLEL_GROUP){
          .group_number = 0,
          .threads = threads,
      },
      thread_state);
  libsais_partial_sorting_shift_markers_8u_serial(SA, length, buckets, threads);

  libsais_partial_sorting_scan_right_to_left_8u_serial(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      buckets,
      (LIBSAIS_LMS_PARTITION){
          .first_lms_suffix = first_lms_suffix,
          .left_suffixes_count = left_suffixes_count,
      },
      (LIBSAIS_PARALLEL_GROUP){
          .group_number = group_number,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_6k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    sa_sint_t first_lms_suffix, sa_sint_t left_suffixes_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  sa_sint_t group_number =
      libsais_partial_sorting_scan_left_to_right_32s_6k_serial(
          text, SA, length, buckets, left_suffixes_count,
          (LIBSAIS_PARALLEL_GROUP){
              .group_number = 0,
              .threads = threads,
          },
          thread_state);
  libsais_partial_sorting_shift_markers_32s_6k_serial(SA, alphabet_size,
                                                      buckets, threads);
  libsais_partial_sorting_shift_buckets_32s_6k(alphabet_size, buckets);
  libsais_partial_sorting_scan_right_to_left_32s_6k_serial(
      text, SA, length, buckets,
      (LIBSAIS_LMS_PARTITION){
          .first_lms_suffix = first_lms_suffix,
          .left_suffixes_count = left_suffixes_count,
      },
      (LIBSAIS_PARALLEL_GROUP){
          .group_number = group_number,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_4k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  sa_sint_t group_number =
      libsais_partial_sorting_scan_left_to_right_32s_4k_serial(
          text, SA, length, alphabet_size, buckets,
          (LIBSAIS_PARALLEL_GROUP){
              .group_number = 0,
              .threads = threads,
          },
          thread_state);
  libsais_partial_sorting_shift_markers_32s_4k(SA, length);
  libsais_partial_sorting_scan_right_to_left_32s_4k_serial(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_GROUP){
          .group_number = group_number,
          .threads = threads,
      },
      thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_4k_serial(
      SA,
      (LIBSAIS_PARALLEL_RANGE){
          .length = length,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_2k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_partial_sorting_scan_left_to_right_32s_1k_serial(
      text, SA, length, &buckets[1 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_partial_sorting_scan_right_to_left_32s_1k_serial(
      text, SA, length, &buckets[0 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_1k_serial(
      SA,
      (LIBSAIS_PARALLEL_RANGE){
          .length = length,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_1k_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_start_32s_1k(alphabet_size, buckets);
  libsais_partial_sorting_scan_left_to_right_32s_1k_serial(
      text, SA, length, buckets, threads, thread_state);

  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);
  libsais_partial_sorting_scan_right_to_left_32s_1k_serial(
      text, SA, length, buckets, threads, thread_state);

  libsais_partial_sorting_gather_lms_suffixes_32s_1k_serial(
      SA,
      (LIBSAIS_PARALLEL_RANGE){
          .length = length,
          .threads = threads,
      },
      thread_state);
}

static sa_sint_t libsais_renumber_lms_suffixes_8u(sa_sint_t *RESTRICT SA,
                                                  LIBSAIS_NAMING_STATE naming,
                                                  LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t suffix_count = naming.suffix_count;
  sa_sint_t name = naming.name;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size - prefetch_distance -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index + (2 * prefetch_distance)]);

    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 0], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 1], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 2], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 3], SAINT_MAX) >>
                            1U)]);

    sa_sint_t p0 = SA[index + 0];
    SAm[((sa_uint_t)libsais_sa_and(p0, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += p0 < 0;
    sa_sint_t p1 = SA[index + 1];
    SAm[((sa_uint_t)libsais_sa_and(p1, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += p1 < 0;
    sa_sint_t p2 = SA[index + 2];
    SAm[((sa_uint_t)libsais_sa_and(p2, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += p2 < 0;
    sa_sint_t p3 = SA[index + 3];
    SAm[((sa_uint_t)libsais_sa_and(p3, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += p3 < 0;
  }

  for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    sa_sint_t suffix_position = SA[index];
    SAm[((sa_uint_t)libsais_sa_and(suffix_position, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += suffix_position < 0;
  }

  return name;
}

static fast_sint_t libsais_gather_marked_lms_suffixes(
    sa_sint_t *RESTRICT SA, LIBSAIS_MARKED_RANGE marked,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  sa_sint_t suffix_count = marked.suffix_count;
  fast_sint_t span_length = marked.span_length;

  const fast_sint_t prefetch_distance = 64;

  span_length -= 1;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = (fast_sint_t)suffix_count + serial_block_start +
               serial_block_size - 1,
      other_index = (fast_sint_t)suffix_count + serial_block_start +
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index >= other_index; index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index - prefetch_distance]);

    sa_sint_t s0 = SA[index - 0];
    SA[span_length] = libsais_sa_and(s0, SAINT_MAX);
    span_length -= s0 < 0;
    sa_sint_t s1 = SA[index - 1];
    SA[span_length] = libsais_sa_and(s1, SAINT_MAX);
    span_length -= s1 < 0;
    sa_sint_t s2 = SA[index - 2];
    SA[span_length] = libsais_sa_and(s2, SAINT_MAX);
    span_length -= s2 < 0;
    sa_sint_t s3 = SA[index - 3];
    SA[span_length] = libsais_sa_and(s3, SAINT_MAX);
    span_length -= s3 < 0;
  }

  for (other_index -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_value = SA[index];
    SA[span_length] = libsais_sa_and(suffix_value, SAINT_MAX);
    span_length -= suffix_value < 0;
  }

  span_length += 1;

  return span_length;
}

static sa_sint_t libsais_renumber_lms_suffixes_8u_serial(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  UNUSED(parallel_suffixes.threads);
  UNUSED(thread_state);
  return libsais_renumber_lms_suffixes_8u(SA,
                                          (LIBSAIS_NAMING_STATE){
                                              .suffix_count = suffix_count,
                                              .name = 0,
                                          },
                                          (LIBSAIS_BLOCK_RANGE){
                                              .start = 0,
                                              .size = suffix_count,
                                          });
}

static void libsais_gather_marked_lms_suffixes_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    LIBSAIS_PARALLEL_WORKSPACE parallel_workspace,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t fs = parallel_workspace.fs;
  UNUSED(parallel_workspace.threads);
  UNUSED(thread_state);
  libsais_gather_marked_lms_suffixes(
      SA,
      (LIBSAIS_MARKED_RANGE){
          .suffix_count = suffix_count,
          .span_length = (fast_sint_t)length + (fast_sint_t)fs,
      },
      0, (fast_sint_t)((fast_uint_t)length >> 1U));
}

static sa_sint_t libsais_renumber_and_gather_lms_suffixes_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t fs, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(&SA[suffix_count], 0, ((size_t)length >> 1U) * sizeof(sa_sint_t));

  sa_sint_t name =
      libsais_renumber_lms_suffixes_8u_serial(SA,
                                              (LIBSAIS_PARALLEL_SUFFIXES){
                                                  .suffix_count = suffix_count,
                                                  .threads = threads,
                                              },
                                              thread_state);
  if (name < suffix_count) {
    libsais_gather_marked_lms_suffixes_serial(SA, length, suffix_count,
                                              (LIBSAIS_PARALLEL_WORKSPACE){
                                                  .fs = fs,
                                                  .threads = threads,
                                              },
                                              thread_state);
  } else {
    fast_sint_t index = 0;
    for (index = 0; index < suffix_count; index += 1) {
      SA[index] = libsais_sa_and(SA[index], SAINT_MAX);
    }
  }

  return name;
}

static sa_sint_t
libsais_renumber_distinct_lms_suffixes_32s_4k(sa_sint_t *RESTRICT SA,
                                              LIBSAIS_NAMING_STATE naming,
                                              LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t suffix_count = naming.suffix_count;
  sa_sint_t name = naming.name;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t p0 = 0;
  sa_sint_t p1 = 0;
  sa_sint_t p2 = 0;
  sa_sint_t p3 = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size - prefetch_distance -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchw(&SA[index + (2 * prefetch_distance)]);

    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 0], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 1], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 2], SAINT_MAX) >>
                            1U)]);
    libsais_prefetchw(&SAm[((sa_uint_t)libsais_sa_and(
                                SA[index + prefetch_distance + 3], SAINT_MAX) >>
                            1U)]);

    p0 = SA[index + 0];
    SAm[((sa_uint_t)(SA[index + 0] = libsais_sa_and(p0, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p0, p3), SAINT_MIN));
    name += p0 < 0;
    p1 = SA[index + 1];
    SAm[((sa_uint_t)(SA[index + 1] = libsais_sa_and(p1, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p1, p0), SAINT_MIN));
    name += p1 < 0;
    p2 = SA[index + 2];
    SAm[((sa_uint_t)(SA[index + 2] = libsais_sa_and(p2, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p2, p1), SAINT_MIN));
    name += p2 < 0;
    p3 = SA[index + 3];
    SAm[((sa_uint_t)(SA[index + 3] = libsais_sa_and(p3, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p3, p2), SAINT_MIN));
    name += p3 < 0;
  }

  for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    p2 = p3;
    p3 = SA[index];
    SAm[((sa_uint_t)(SA[index] = libsais_sa_and(p3, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p3, p2), SAINT_MIN));
    name += p3 < 0;
  }

  return name;
}

static void libsais_mark_distinct_lms_suffixes_32s(
    sa_sint_t *RESTRICT SA, sa_sint_t suffix_count,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t p0 = 0;
  sa_sint_t p1 = 0;
  sa_sint_t p2 = 0;
  sa_sint_t p3 = 0;
  for (index = (fast_sint_t)suffix_count + serial_block_start,
      other_index = (fast_sint_t)suffix_count + serial_block_start +
                    serial_block_size - (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchw(&SA[index + prefetch_distance]);

    p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_and(p0, libsais_sa_or(p3, SAINT_MAX));
    p0 = (p0 == 0) ? p3 : p0;
    p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_and(p1, libsais_sa_or(p0, SAINT_MAX));
    p1 = (p1 == 0) ? p0 : p1;
    p2 = SA[index + 2];
    SA[index + 2] = libsais_sa_and(p2, libsais_sa_or(p1, SAINT_MAX));
    p2 = (p2 == 0) ? p1 : p2;
    p3 = SA[index + 3];
    SA[index + 3] = libsais_sa_and(p3, libsais_sa_or(p2, SAINT_MAX));
    p3 = (p3 == 0) ? p2 : p3;
  }

  for (other_index += LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index < other_index;
       index += 1) {
    p2 = p3;
    p3 = SA[index];
    SA[index] = libsais_sa_and(p3, libsais_sa_or(p2, SAINT_MAX));
    p3 = (p3 == 0) ? p2 : p3;
  }
}

static void libsais_clamp_lms_suffixes_length_32s(sa_sint_t *RESTRICT SA,
                                                  sa_sint_t suffix_count,
                                                  LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchw(&SAm[index + prefetch_distance]);

    SAm[index + 0] =
        libsais_sa_and((SAm[index + 0] < 0 ? SAm[index + 0] : 0), SAINT_MAX);
    SAm[index + 1] =
        libsais_sa_and((SAm[index + 1] < 0 ? SAm[index + 1] : 0), SAINT_MAX);
    SAm[index + 2] =
        libsais_sa_and((SAm[index + 2] < 0 ? SAm[index + 2] : 0), SAINT_MAX);
    SAm[index + 3] =
        libsais_sa_and((SAm[index + 3] < 0 ? SAm[index + 3] : 0), SAINT_MAX);
  }

  for (other_index += LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index < other_index;
       index += 1) {
    SAm[index] = libsais_sa_and((SAm[index] < 0 ? SAm[index] : 0), SAINT_MAX);
  }
}

static sa_sint_t libsais_renumber_distinct_lms_suffixes_32s_4k_serial(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  UNUSED(parallel_suffixes.threads);
  UNUSED(thread_state);
  return libsais_renumber_distinct_lms_suffixes_32s_4k(
             SA,
             (LIBSAIS_NAMING_STATE){
                 .suffix_count = suffix_count,
                 .name = 1,
             },
             (LIBSAIS_BLOCK_RANGE){
                 .start = 0,
                 .size = suffix_count,
             }) -
         1;
}

static void libsais_mark_distinct_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  {
    UNUSED(threads);

    fast_sint_t serial_block_start = 0;
    fast_sint_t serial_block_size = (fast_sint_t)((fast_uint_t)length >> 1U);
    libsais_mark_distinct_lms_suffixes_32s(SA, suffix_count, serial_block_start,
                                           serial_block_size);
  }
}

static void libsais_clamp_lms_suffixes_length_32s_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  {
    UNUSED(threads);

    fast_sint_t serial_block_start = 0;
    fast_sint_t serial_block_size = (fast_sint_t)((fast_uint_t)length >> 1U);
    libsais_clamp_lms_suffixes_length_32s(SA, suffix_count,
                                          (LIBSAIS_BLOCK_RANGE){
                                              .start = serial_block_start,
                                              .size = serial_block_size,
                                          });
  }
}

static sa_sint_t libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(&SA[suffix_count], 0, ((size_t)length >> 1U) * sizeof(sa_sint_t));

  sa_sint_t name = libsais_renumber_distinct_lms_suffixes_32s_4k_serial(
      SA,
      (LIBSAIS_PARALLEL_SUFFIXES){
          .suffix_count = suffix_count,
          .threads = threads,
      },
      thread_state);
  if (name < suffix_count) {
    libsais_mark_distinct_lms_suffixes_32s_serial(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count,
            .threads = threads,
        });
  }

  return name;
}

static sa_sint_t libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t threads) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  {
    libsais_gather_lms_suffixes_32s(text, SA, length);

    memset(&SA[suffix_count], 0,
           ((size_t)length - (size_t)suffix_count - (size_t)suffix_count) *
               sizeof(sa_sint_t));

    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    for (index = (fast_sint_t)length - (fast_sint_t)suffix_count,
        other_index = (fast_sint_t)length - 1 - prefetch_distance -
                      (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
      libsais_prefetchr(&SA[index + (2 * prefetch_distance)]);

      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 0] >> 1U)]);
      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 1] >> 1U)]);
      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 2] >> 1U)]);
      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 3] >> 1U)]);

      SAm[((sa_uint_t)SA[index + 0] >> 1U)] =
          SA[index + 1] - SA[index + 0] + 1 + SAINT_MIN;
      SAm[((sa_uint_t)SA[index + 1] >> 1U)] =
          SA[index + 2] - SA[index + 1] + 1 + SAINT_MIN;
      SAm[((sa_uint_t)SA[index + 2] >> 1U)] =
          SA[index + 3] - SA[index + 2] + 1 + SAINT_MIN;
      SAm[((sa_uint_t)SA[index + 3] >> 1U)] =
          SA[index + 4] - SA[index + 3] + 1 + SAINT_MIN;
    }

    for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
         index < other_index; index += 1) {
      SAm[((sa_uint_t)SA[index] >> 1U)] =
          SA[index + 1] - SA[index] + 1 + SAINT_MIN;
    }

    SAm[((sa_uint_t)SA[length - 1] >> 1U)] = 1 + SAINT_MIN;
  }

  {
    libsais_clamp_lms_suffixes_length_32s_serial(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count,
            .threads = threads,
        });
  }

  sa_sint_t name = 1;

  {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    fast_sint_t suffix_position = SA[0];
    fast_sint_t plen = SAm[((sa_uint_t)suffix_position >> 1U)];
    sa_sint_t pdiff = SAINT_MIN;
    for (index = 1, other_index = suffix_count - prefetch_distance - 1;
         index < other_index; index += 2) {
      libsais_prefetchr(&SA[index + (2 * prefetch_distance)]);

      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 0] >> 1U)]);
      libsais_prefetchr(&text[((sa_uint_t)SA[index + prefetch_distance + 0])]);
      libsais_prefetchw(
          &SAm[((sa_uint_t)SA[index + prefetch_distance + 1] >> 1U)]);
      libsais_prefetchr(&text[((sa_uint_t)SA[index + prefetch_distance + 1])]);

      fast_sint_t other_suffix = SA[index + 0];
      fast_sint_t qlen = SAm[((sa_uint_t)other_suffix >> 1U)];
      sa_sint_t qdiff = SAINT_MIN;
      if (plen == qlen) {
        fast_sint_t span_length = 0;
        do {
          if (text[suffix_position + span_length] !=
              text[other_suffix + span_length]) {
            break;
          }
        } while (++span_length < qlen);
        qdiff = libsais_sa_and((sa_sint_t)(span_length - qlen), SAINT_MIN);
      }
      SAm[((sa_uint_t)suffix_position >> 1U)] =
          libsais_sa_or(name, libsais_sa_and(pdiff, qdiff));
      name += (qdiff < 0);

      suffix_position = SA[index + 1];
      plen = SAm[((sa_uint_t)suffix_position >> 1U)];
      pdiff = SAINT_MIN;
      if (qlen == plen) {
        fast_sint_t span_length = 0;
        do {
          if (text[other_suffix + span_length] !=
              text[suffix_position + span_length]) {
            break;
          }
        } while (++span_length < plen);
        pdiff = libsais_sa_and((sa_sint_t)(span_length - plen), SAINT_MIN);
      }
      SAm[((sa_uint_t)other_suffix >> 1U)] =
          libsais_sa_or(name, libsais_sa_and(qdiff, pdiff));
      name += (pdiff < 0);
    }

    for (other_index += prefetch_distance + 1; index < other_index;
         index += 1) {
      fast_sint_t other_suffix = SA[index];
      fast_sint_t qlen = SAm[((sa_uint_t)other_suffix >> 1U)];
      sa_sint_t qdiff = SAINT_MIN;
      if (plen == qlen) {
        fast_sint_t span_length = 0;
        do {
          if (text[suffix_position + span_length] !=
              text[other_suffix + span_length]) {
            break;
          }
        } while (++span_length < plen);
        qdiff = libsais_sa_and((sa_sint_t)(span_length - plen), SAINT_MIN);
      }
      SAm[((sa_uint_t)suffix_position >> 1U)] =
          libsais_sa_or(name, libsais_sa_and(pdiff, qdiff));
      name += (qdiff < 0);

      suffix_position = other_suffix;
      plen = qlen;
      pdiff = qdiff;
    }

    SAm[((sa_uint_t)suffix_position >> 1U)] = libsais_sa_or(name, pdiff);
    name++;
  }

  if (name <= suffix_count) {
    libsais_mark_distinct_lms_suffixes_32s_serial(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count,
            .threads = threads,
        });
  }

  return name - 1;
}

static void libsais_reconstruct_lms_suffixes(sa_sint_t *RESTRICT SA,
                                             sa_sint_t length,
                                             sa_sint_t suffix_count,
                                             LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm = &SA[length - suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size - prefetch_distance -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchw(&SA[index + (2 * prefetch_distance)]);

    libsais_prefetchr(&SAnm[SA[index + prefetch_distance + 0]]);
    libsais_prefetchr(&SAnm[SA[index + prefetch_distance + 1]]);
    libsais_prefetchr(&SAnm[SA[index + prefetch_distance + 2]]);
    libsais_prefetchr(&SAnm[SA[index + prefetch_distance + 3]]);

    SA[index + 0] = SAnm[SA[index + 0]];
    SA[index + 1] = SAnm[SA[index + 1]];
    SA[index + 2] = SAnm[SA[index + 2]];
    SA[index + 3] = SAnm[SA[index + 3]];
  }

  for (other_index += prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    SA[index] = SAnm[SA[index]];
  }
}

static void libsais_reconstruct_lms_suffixes_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  {
    UNUSED(threads);

    fast_sint_t serial_block_start = 0;
    fast_sint_t serial_block_size = suffix_count;

    libsais_reconstruct_lms_suffixes(SA, length, suffix_count,
                                     (LIBSAIS_BLOCK_RANGE){
                                         .start = serial_block_start,
                                         .size = serial_block_size,
                                     });
  }
}

static void
libsais_place_lms_suffixes_interval_8u(sa_sint_t *RESTRICT SA,
                                       LIBSAIS_LMS_INTERVAL interval,
                                       const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = interval.length;
  sa_sint_t suffix_count = interval.suffix_count;
  {
    const sa_sint_t *RESTRICT bucket_end =
        &buckets[(size_t)LIBSAIS_8U_BUCKET_END_SLOT * ALPHABET_SIZE];

    fast_sint_t symbol = 0;
    fast_sint_t other_index = length;
    for (symbol = ALPHABET_SIZE - 2; symbol >= 0; --symbol) {
      fast_sint_t span_length =
          (fast_sint_t)
              buckets[BUCKETS_INDEX2(symbol, 1) + BUCKETS_INDEX2(1, 0)] -
          (fast_sint_t)buckets[BUCKETS_INDEX2(symbol, 1)];
      if (span_length > 0) {
        fast_sint_t index = bucket_end[symbol];
        if (other_index - index > 0) {
          memset(&SA[index], 0,
                 (size_t)(other_index - index) * sizeof(sa_sint_t));
        }

        memmove(&SA[other_index = (index - span_length)],
                &SA[suffix_count -= (sa_sint_t)span_length],
                (size_t)span_length * sizeof(sa_sint_t));
      }
    }

    memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
  }
}

static void libsais_place_lms_suffixes_interval_32s_4k(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    sa_sint_t suffix_count, const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const sa_sint_t *RESTRICT bucket_end =
      &buckets[3 * (fast_sint_t)alphabet_size];

  fast_sint_t symbol = 0;
  fast_sint_t other_index = length;
  for (symbol = (fast_sint_t)alphabet_size - 2; symbol >= 0; --symbol) {
    fast_sint_t span_length =
        (fast_sint_t)buckets[BUCKETS_INDEX2(symbol, 1) + BUCKETS_INDEX2(1, 0)] -
        (fast_sint_t)buckets[BUCKETS_INDEX2(symbol, 1)];
    if (span_length > 0) {
      fast_sint_t index = bucket_end[symbol];
      if (other_index - index > 0) {
        memset(&SA[index], 0,
               (size_t)(other_index - index) * sizeof(sa_sint_t));
      }

      memmove(&SA[other_index = (index - span_length)],
              &SA[suffix_count -= (sa_sint_t)span_length],
              (size_t)span_length * sizeof(sa_sint_t));
    }
  }

  memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
}

static void libsais_place_lms_suffixes_interval_32s_2k(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    sa_sint_t suffix_count, const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  fast_sint_t other_index = length;

  if (alphabet_size > 1) {
    fast_sint_t symbol = 0;
    for (symbol = BUCKETS_INDEX2((fast_sint_t)alphabet_size - 2, 0);
         symbol >= BUCKETS_INDEX2(0, 0); symbol -= BUCKETS_INDEX2(1, 0)) {
      fast_sint_t span_length =
          (fast_sint_t)buckets[symbol + BUCKETS_INDEX2(1, 1)] -
          (fast_sint_t)buckets[symbol + BUCKETS_INDEX2(0, 1)];
      if (span_length > 0) {
        fast_sint_t index = buckets[symbol];
        if (other_index - index > 0) {
          memset(&SA[index], 0,
                 (size_t)(other_index - index) * sizeof(sa_sint_t));
        }

        memmove(&SA[other_index = (index - span_length)],
                &SA[suffix_count -= (sa_sint_t)span_length],
                (size_t)span_length * sizeof(sa_sint_t));
      }
    }
  }

  memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
}

static void libsais_place_lms_suffixes_interval_32s_1k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_SUFFIX_ALPHABET suffix_alphabet,
    const sa_sint_t *RESTRICT buckets) {
  sa_sint_t alphabet_size = suffix_alphabet.alphabet_size;
  sa_sint_t suffix_count = suffix_alphabet.suffix_count;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t symbol = alphabet_size - 1;
  fast_sint_t index = 0;
  fast_sint_t bucket_cursor = buckets[symbol];
  for (index = (fast_sint_t)suffix_count - 1;
       index >= prefetch_distance + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index - (2 * prefetch_distance)]);

    libsais_prefetchr(&text[SA[index - prefetch_distance - 0]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 1]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 2]]);
    libsais_prefetchr(&text[SA[index - prefetch_distance - 3]]);

    sa_sint_t p0 = SA[index - 0];
    if (text[p0] != symbol) {
      symbol = text[p0];
      memset(&SA[buckets[symbol]], 0,
             (size_t)(bucket_cursor - buckets[symbol]) * sizeof(sa_sint_t));
      bucket_cursor = buckets[symbol];
    }
    SA[--bucket_cursor] = p0;
    sa_sint_t p1 = SA[index - 1];
    if (text[p1] != symbol) {
      symbol = text[p1];
      memset(&SA[buckets[symbol]], 0,
             (size_t)(bucket_cursor - buckets[symbol]) * sizeof(sa_sint_t));
      bucket_cursor = buckets[symbol];
    }
    SA[--bucket_cursor] = p1;
    sa_sint_t p2 = SA[index - 2];
    if (text[p2] != symbol) {
      symbol = text[p2];
      memset(&SA[buckets[symbol]], 0,
             (size_t)(bucket_cursor - buckets[symbol]) * sizeof(sa_sint_t));
      bucket_cursor = buckets[symbol];
    }
    SA[--bucket_cursor] = p2;
    sa_sint_t p3 = SA[index - 3];
    if (text[p3] != symbol) {
      symbol = text[p3];
      memset(&SA[buckets[symbol]], 0,
             (size_t)(bucket_cursor - buckets[symbol]) * sizeof(sa_sint_t));
      bucket_cursor = buckets[symbol];
    }
    SA[--bucket_cursor] = p3;
  }

  for (; index >= 0; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    if (text[suffix_position] != symbol) {
      symbol = text[suffix_position];
      memset(&SA[buckets[symbol]], 0,
             (size_t)(bucket_cursor - buckets[symbol]) * sizeof(sa_sint_t));
      bucket_cursor = buckets[symbol];
    }
    SA[--bucket_cursor] = suffix_position;
  }

  memset(&SA[0], 0, (size_t)bucket_cursor * sizeof(sa_sint_t));
}

static void libsais_place_lms_suffixes_histogram_32s_6k(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    sa_sint_t suffix_count, const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const sa_sint_t *RESTRICT bucket_end =
      &buckets[LIBSAIS_32S_6K_BUCKET_END_SLOT * (fast_sint_t)alphabet_size];

  fast_sint_t symbol = 0;
  fast_sint_t other_index = length;
  for (symbol = (fast_sint_t)alphabet_size - 2; symbol >= 0; --symbol) {
    fast_sint_t bucket_cursor = (fast_sint_t)buckets[BUCKETS_INDEX4(symbol, 1)];
    if (bucket_cursor > 0) {
      fast_sint_t index = bucket_end[symbol];
      if (other_index - index > 0) {
        memset(&SA[index], 0,
               (size_t)(other_index - index) * sizeof(sa_sint_t));
      }

      memmove(&SA[other_index = (index - bucket_cursor)],
              &SA[suffix_count -= (sa_sint_t)bucket_cursor],
              (size_t)bucket_cursor * sizeof(sa_sint_t));
    }
  }

  memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
}

static void libsais_place_lms_suffixes_histogram_32s_4k(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    sa_sint_t suffix_count, const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const sa_sint_t *RESTRICT bucket_end =
      &buckets[3 * (fast_sint_t)alphabet_size];

  fast_sint_t symbol = 0;
  fast_sint_t other_index = length;
  for (symbol = (fast_sint_t)alphabet_size - 2; symbol >= 0; --symbol) {
    fast_sint_t bucket_cursor = (fast_sint_t)buckets[BUCKETS_INDEX2(symbol, 1)];
    if (bucket_cursor > 0) {
      fast_sint_t index = bucket_end[symbol];
      if (other_index - index > 0) {
        memset(&SA[index], 0,
               (size_t)(other_index - index) * sizeof(sa_sint_t));
      }

      memmove(&SA[other_index = (index - bucket_cursor)],
              &SA[suffix_count -= (sa_sint_t)bucket_cursor],
              (size_t)bucket_cursor * sizeof(sa_sint_t));
    }
  }

  memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
}

static void libsais_place_lms_suffixes_histogram_32s_2k(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    sa_sint_t suffix_count, const sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  fast_sint_t other_index = length;

  if (alphabet_size > 1) {
    fast_sint_t symbol = 0;
    for (symbol = BUCKETS_INDEX2((fast_sint_t)alphabet_size - 2, 0);
         symbol >= BUCKETS_INDEX2(0, 0); symbol -= BUCKETS_INDEX2(1, 0)) {
      fast_sint_t span_length =
          (fast_sint_t)buckets[symbol + BUCKETS_INDEX2(0, 1)];
      if (span_length > 0) {
        fast_sint_t index = buckets[symbol];
        if (other_index - index > 0) {
          memset(&SA[index], 0,
                 (size_t)(other_index - index) * sizeof(sa_sint_t));
        }

        memmove(&SA[other_index = (index - span_length)],
                &SA[suffix_count -= (sa_sint_t)span_length],
                (size_t)span_length * sizeof(sa_sint_t));
      }
    }
  }

  memset(&SA[0], 0, (size_t)other_index * sizeof(sa_sint_t));
}

static void libsais_final_bwt_scan_left_to_right_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - prefetch_distance - 1;
       index < other_index; index += 2) {
    libsais_prefetchw(&SA[index + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[index + prefetch_distance + 0];
    const uint8_t *Ts0 = &text[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[index + prefetch_distance + 1];
    const uint8_t *Ts1 = &text[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      SA[index + 0] = libsais_sa_or((sa_sint_t)text[p0], SAINT_MIN);
      SA[induction_bucket[text[p0]]++] =
          libsais_sa_or(p0, libsais_sa_marker(text[p0 - (p0 > 0)] < text[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      SA[index + 1] = libsais_sa_or((sa_sint_t)text[p1], SAINT_MIN);
      SA[induction_bucket[text[p1]]++] =
          libsais_sa_or(p1, libsais_sa_marker(text[p1 - (p1 > 0)] < text[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index += prefetch_distance + 1; index < other_index; index += 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      suffix_position--;
      SA[index] = libsais_sa_or((sa_sint_t)text[suffix_position], SAINT_MIN);
      SA[induction_bucket[text[suffix_position]]++] = libsais_sa_or(
          suffix_position,
          libsais_sa_marker(text[suffix_position - (suffix_position > 0)] <
                                text[suffix_position],
                            (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static void libsais_final_bwt_aux_scan_left_to_right_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t rm,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - prefetch_distance - 1;
       index < other_index; index += 2) {
    libsais_prefetchw(&SA[index + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[index + prefetch_distance + 0];
    const uint8_t *Ts0 = &text[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[index + prefetch_distance + 1];
    const uint8_t *Ts1 = &text[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      SA[index + 0] = libsais_sa_or((sa_sint_t)text[p0], SAINT_MIN);
      SA[induction_bucket[text[p0]]++] =
          libsais_sa_or(p0, libsais_sa_marker(text[p0 - (p0 > 0)] < text[p0],
                                              (unsigned)(SAINT_BIT - 1)));
      if (libsais_sa_and(p0, rm) == 0) {
        sample_indices[p0 / (rm + 1)] = induction_bucket[text[p0]];
      }
    }
    sa_sint_t p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      SA[index + 1] = libsais_sa_or((sa_sint_t)text[p1], SAINT_MIN);
      SA[induction_bucket[text[p1]]++] =
          libsais_sa_or(p1, libsais_sa_marker(text[p1 - (p1 > 0)] < text[p1],
                                              (unsigned)(SAINT_BIT - 1)));
      if (libsais_sa_and(p1, rm) == 0) {
        sample_indices[p1 / (rm + 1)] = induction_bucket[text[p1]];
      }
    }
  }

  for (other_index += prefetch_distance + 1; index < other_index; index += 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      suffix_position--;
      SA[index] = libsais_sa_or((sa_sint_t)text[suffix_position], SAINT_MIN);
      SA[induction_bucket[text[suffix_position]]++] = libsais_sa_or(
          suffix_position,
          libsais_sa_marker(text[suffix_position - (suffix_position > 0)] <
                                text[suffix_position],
                            (unsigned)(SAINT_BIT - 1)));
      if (libsais_sa_and(suffix_position, rm) == 0) {
        sample_indices[suffix_position / (rm + 1)] =
            induction_bucket[text[suffix_position]];
      }
    }
  }
}

static void libsais_final_sorting_scan_left_to_right_32s(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start,
      other_index =
           serial_block_start + serial_block_size - (2 * prefetch_distance) - 1;
       index < other_index; index += 2) {
    libsais_prefetchw(&SA[index + (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index + (2 * prefetch_distance) + 0];
    const sa_sint_t *Ts0 = &text[s0 > 0 ? s0 : 1];
    libsais_prefetchr(Ts0 - 1);
    sa_sint_t s1 = SA[index + (2 * prefetch_distance) + 1];
    const sa_sint_t *Ts1 = &text[s1 > 0 ? s1 : 1];
    libsais_prefetchr(Ts1 - 1);
    sa_sint_t s2 = SA[index + (1 * prefetch_distance) + 0];
    if (s2 > 0) {
      libsais_prefetchw(&induction_bucket[text[s2 - 1]]);
      libsais_prefetchr(&text[s2] - 2);
    }
    sa_sint_t s3 = SA[index + (1 * prefetch_distance) + 1];
    if (s3 > 0) {
      libsais_prefetchw(&induction_bucket[text[s3 - 1]]);
      libsais_prefetchr(&text[s3] - 2);
    }

    sa_sint_t p0 = SA[index + 0];
    SA[index + 0] = libsais_sa_xor(p0, SAINT_MIN);
    if (p0 > 0) {
      p0--;
      SA[induction_bucket[text[p0]]++] =
          libsais_sa_or(p0, libsais_sa_marker(text[p0 - (p0 > 0)] < text[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index + 1];
    SA[index + 1] = libsais_sa_xor(p1, SAINT_MIN);
    if (p1 > 0) {
      p1--;
      SA[induction_bucket[text[p1]]++] =
          libsais_sa_or(p1, libsais_sa_marker(text[p1 - (p1 > 0)] < text[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index += (2 * prefetch_distance) + 1; index < other_index;
       index += 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_xor(suffix_position, SAINT_MIN);
    if (suffix_position > 0) {
      suffix_position--;
      SA[induction_bucket[text[suffix_position]]++] = libsais_sa_or(
          suffix_position,
          libsais_sa_marker(text[suffix_position - (suffix_position > 0)] <
                                text[suffix_position],
                            (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static void libsais_final_bwt_scan_left_to_right_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_FAST_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  SA[induction_bucket[text[(sa_sint_t)length - 1]]++] = libsais_sa_or(
      (sa_sint_t)length - 1, libsais_sa_marker(text[(sa_sint_t)length - 2] <
                                                   text[(sa_sint_t)length - 1],
                                               (unsigned)(SAINT_BIT - 1)));

  UNUSED(threads);
  {
    libsais_final_bwt_scan_left_to_right_8u(text, SA, induction_bucket, 0,
                                            length);
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);
}

static void libsais_final_bwt_aux_scan_left_to_right_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_FAST_TEXT_GEOMETRY geometry, sa_sint_t rm,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  SA[induction_bucket[text[(sa_sint_t)length - 1]]++] = libsais_sa_or(
      (sa_sint_t)length - 1, libsais_sa_marker(text[(sa_sint_t)length - 2] <
                                                   text[(sa_sint_t)length - 1],
                                               (unsigned)(SAINT_BIT - 1)));

  if (libsais_sa_and((sa_sint_t)length - 1, rm) == 0) {
    sample_indices[((sa_sint_t)length - 1) / (rm + 1)] =
        induction_bucket[text[(sa_sint_t)length - 1]];
  }

  UNUSED(threads);
  {
    libsais_final_bwt_aux_scan_left_to_right_8u(text, SA, rm, sample_indices,
                                                induction_bucket, 0, length);
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);
}

static void libsais_final_sorting_scan_left_to_right_32s_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  SA[induction_bucket[text[length - 1]]++] = libsais_sa_or(
      length - 1, libsais_sa_marker(text[length - 2] < text[length - 1],
                                    (unsigned)(SAINT_BIT - 1)));

  UNUSED(threads);
  {
    libsais_final_sorting_scan_left_to_right_32s(text, SA, induction_bucket, 0,
                                                 length);
  }
  UNUSED(thread_state);
}

static sa_sint_t libsais_final_bwt_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t scan_index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t index = -1;
  for (scan_index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + prefetch_distance + 1;
       scan_index >= other_index; scan_index -= 2) {
    libsais_prefetchw(&SA[scan_index - (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[scan_index - prefetch_distance - 0];
    const uint8_t *Ts0 = &text[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[scan_index - prefetch_distance - 1];
    const uint8_t *Ts1 = &text[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[scan_index - 0];
    index = (p0 == 0) ? (sa_sint_t)(scan_index - 0) : index;
    SA[scan_index - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      uint8_t c0 = text[p0 - (p0 > 0)];
      uint8_t c1 = text[p0];
      SA[scan_index - 0] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? p0 : marked_symbol;
    }

    sa_sint_t p1 = SA[scan_index - 1];
    index = (p1 == 0) ? (sa_sint_t)(scan_index - 1) : index;
    SA[scan_index - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      uint8_t c0 = text[p1 - (p1 > 0)];
      uint8_t c1 = text[p1];
      SA[scan_index - 1] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? p1 : marked_symbol;
    }
  }

  for (other_index -= prefetch_distance + 1; scan_index >= other_index;
       scan_index -= 1) {
    sa_sint_t suffix_position = SA[scan_index];
    index = (suffix_position == 0) ? (sa_sint_t)scan_index : index;
    SA[scan_index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      suffix_position--;
      uint8_t c0 = text[suffix_position - (suffix_position > 0)];
      uint8_t c1 = text[suffix_position];
      SA[scan_index] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? suffix_position : marked_symbol;
    }
  }

  return index;
}

static void libsais_final_bwt_aux_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t rm,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t serial_block_start, fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + prefetch_distance + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchw(&SA[index - (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[index - prefetch_distance - 0];
    const uint8_t *Ts0 = &text[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[index - prefetch_distance - 1];
    const uint8_t *Ts1 = &text[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[index - 0];
    SA[index - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      uint8_t c0 = text[p0 - (p0 > 0)];
      uint8_t c1 = text[p0];
      SA[index - 0] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? p0 : marked_symbol;
      if (libsais_sa_and(p0, rm) == 0) {
        sample_indices[p0 / (rm + 1)] = induction_bucket[text[p0]] + 1;
      }
    }

    sa_sint_t p1 = SA[index - 1];
    SA[index - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      uint8_t c0 = text[p1 - (p1 > 0)];
      uint8_t c1 = text[p1];
      SA[index - 1] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? p1 : marked_symbol;
      if (libsais_sa_and(p1, rm) == 0) {
        sample_indices[p1 / (rm + 1)] = induction_bucket[text[p1]] + 1;
      }
    }
  }

  for (other_index -= prefetch_distance + 1; index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      suffix_position--;
      uint8_t c0 = text[suffix_position - (suffix_position > 0)];
      uint8_t c1 = text[suffix_position];
      SA[index] = c1;
      sa_sint_t marked_symbol = c0 | SAINT_MIN;
      SA[--induction_bucket[c1]] = (c0 <= c1) ? suffix_position : marked_symbol;
      if (libsais_sa_and(suffix_position, rm) == 0) {
        sample_indices[suffix_position / (rm + 1)] =
            induction_bucket[text[suffix_position]] + 1;
      }
    }
  }
}

static void libsais_final_sorting_scan_right_to_left_32s(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = serial_block_start + serial_block_size - 1,
      other_index = serial_block_start + (2 * prefetch_distance) + 1;
       index >= other_index; index -= 2) {
    libsais_prefetchw(&SA[index - (3 * prefetch_distance)]);

    sa_sint_t s0 = SA[index - (2 * prefetch_distance) - 0];
    const sa_sint_t *Ts0 = &text[s0 > 0 ? s0 : 1];
    libsais_prefetchr(Ts0 - 1);
    sa_sint_t s1 = SA[index - (2 * prefetch_distance) - 1];
    const sa_sint_t *Ts1 = &text[s1 > 0 ? s1 : 1];
    libsais_prefetchr(Ts1 - 1);
    sa_sint_t s2 = SA[index - (1 * prefetch_distance) - 0];
    if (s2 > 0) {
      libsais_prefetchw(&induction_bucket[text[s2 - 1]]);
      libsais_prefetchr(&text[s2] - 2);
    }
    sa_sint_t s3 = SA[index - (1 * prefetch_distance) - 1];
    if (s3 > 0) {
      libsais_prefetchw(&induction_bucket[text[s3 - 1]]);
      libsais_prefetchr(&text[s3] - 2);
    }

    sa_sint_t p0 = SA[index - 0];
    SA[index - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      SA[--induction_bucket[text[p0]]] =
          libsais_sa_or(p0, libsais_sa_marker(text[p0 - (p0 > 0)] > text[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index - 1];
    SA[index - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      SA[--induction_bucket[text[p1]]] =
          libsais_sa_or(p1, libsais_sa_marker(text[p1 - (p1 > 0)] > text[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index -= (2 * prefetch_distance) + 1; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0) {
      suffix_position--;
      SA[--induction_bucket[text[suffix_position]]] = libsais_sa_or(
          suffix_position,
          libsais_sa_marker(text[suffix_position - (suffix_position > 0)] >
                                text[suffix_position],
                            (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static sa_sint_t libsais_final_bwt_scan_right_to_left_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  sa_sint_t index = -1;

  UNUSED(threads);
  {
    index = libsais_final_bwt_scan_right_to_left_8u(text, SA, induction_bucket,
                                                    0, length);
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);

  return index;
}

static void libsais_final_bwt_aux_scan_right_to_left_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t rm,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  UNUSED(threads);
  {
    libsais_final_bwt_aux_scan_right_to_left_8u(text, SA, rm, sample_indices,
                                                induction_bucket, 0, length);
  }
  UNUSED(alphabet_size);
  UNUSED(thread_state);
}

static void libsais_final_sorting_scan_right_to_left_32s_serial(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  UNUSED(threads);
  {
    libsais_final_sorting_scan_right_to_left_32s(text, SA, induction_bucket, 0,
                                                 length);
  }
  UNUSED(thread_state);
}

static sa_sint_t libsais_induce_final_order_8u_serial(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t sample_rate,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  if (sample_indices != NULL) {
    libsais_final_bwt_aux_scan_left_to_right_8u_serial(
        text, SA,
        (LIBSAIS_FAST_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        sample_rate - 1, sample_indices,
        &buckets[(size_t)LIBSAIS_8U_BUCKET_START_SLOT * ALPHABET_SIZE], threads,
        thread_state);
    libsais_final_bwt_aux_scan_right_to_left_8u_serial(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        sample_rate - 1, sample_indices,
        &buckets[(size_t)LIBSAIS_8U_BUCKET_END_SLOT * ALPHABET_SIZE], threads,
        thread_state);
    return 0;
  }
  libsais_final_bwt_scan_left_to_right_8u_serial(
      text, SA,
      (LIBSAIS_FAST_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      &buckets[(size_t)LIBSAIS_8U_BUCKET_START_SLOT * ALPHABET_SIZE], threads,
      thread_state);
  return libsais_final_bwt_scan_right_to_left_8u_serial(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      &buckets[(size_t)LIBSAIS_8U_BUCKET_END_SLOT * ALPHABET_SIZE], threads,
      thread_state);
}

static void libsais_induce_final_order_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_serial(
      text, SA, length, &buckets[4 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_serial(
      text, SA, length,
      &buckets[LIBSAIS_32S_6K_BUCKET_END_SLOT * (fast_sint_t)alphabet_size],
      threads, thread_state);
}

static void libsais_induce_final_order_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_serial(
      text, SA, length, &buckets[2 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_serial(
      text, SA, length, &buckets[3 * (fast_sint_t)alphabet_size], threads,
      thread_state);
}

static void libsais_induce_final_order_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_serial(
      text, SA, length, &buckets[1 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_serial(
      text, SA, length, &buckets[0 * (fast_sint_t)alphabet_size], threads,
      thread_state);
}

static void libsais_induce_final_order_32s_1k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_start_32s_1k(alphabet_size, buckets);
  libsais_final_sorting_scan_left_to_right_32s_serial(text, SA, length, buckets,
                                                      threads, thread_state);

  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);
  libsais_final_sorting_scan_right_to_left_32s_serial(text, SA, length, buckets,
                                                      threads, thread_state);
}

static sa_sint_t libsais_renumber_unique_and_nonunique_lms_suffixes_32s(
    LIBSAIS_TEXT_SUFFIX_BUFFERS text_buffers, LIBSAIS_SUFFIX_COUNTS counts,
    LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t suffix_count = counts.suffix_count;
  sa_sint_t unique_count = counts.unique_count;

  sa_sint_t *RESTRICT text = text_buffers.text;
  sa_sint_t *RESTRICT SA = text_buffers.SA;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  sa_sint_t index = 0;
  sa_sint_t other_index = 0;
  for (index = (sa_sint_t)serial_block_start,
      other_index = (sa_sint_t)serial_block_start +
                    (sa_sint_t)serial_block_size -
                    (2 * (sa_sint_t)prefetch_distance) -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index + (3 * prefetch_distance)]);

    libsais_prefetchw(
        &SAm[((sa_uint_t)SA[index + (2 * prefetch_distance) + 0] >> 1U)]);
    libsais_prefetchw(
        &SAm[((sa_uint_t)SA[index + (2 * prefetch_distance) + 1] >> 1U)]);
    libsais_prefetchw(
        &SAm[((sa_uint_t)SA[index + (2 * prefetch_distance) + 2] >> 1U)]);
    libsais_prefetchw(
        &SAm[((sa_uint_t)SA[index + (2 * prefetch_distance) + 3] >> 1U)]);

    sa_uint_t q0 = (sa_uint_t)SA[index + prefetch_distance + 0];
    sa_sint_t *RESTRICT Tq0 = &text[q0];
    libsais_prefetchw(SAm[(q0 >> 1U)] < 0 ? Tq0 : &SAm[(q0 >> 1U)]);
    sa_uint_t q1 = (sa_uint_t)SA[index + prefetch_distance + 1];
    sa_sint_t *RESTRICT Tq1 = &text[q1];
    libsais_prefetchw(SAm[(q1 >> 1U)] < 0 ? Tq1 : &SAm[(q1 >> 1U)]);
    sa_uint_t q2 = (sa_uint_t)SA[index + prefetch_distance + 2];
    sa_sint_t *RESTRICT Tq2 = &text[q2];
    libsais_prefetchw(SAm[(q2 >> 1U)] < 0 ? Tq2 : &SAm[(q2 >> 1U)]);
    sa_uint_t q3 = (sa_uint_t)SA[index + prefetch_distance + 3];
    sa_sint_t *RESTRICT Tq3 = &text[q3];
    libsais_prefetchw(SAm[(q3 >> 1U)] < 0 ? Tq3 : &SAm[(q3 >> 1U)]);

    sa_uint_t p0 = (sa_uint_t)SA[index + 0];
    sa_sint_t s0 = SAm[(p0 >> 1U)];
    if (s0 < 0) {
      text[p0] = libsais_sa_or(text[p0], SAINT_MIN);
      unique_count++;
      s0 = index + 0 + SAINT_MIN + unique_count;
    }
    SAm[(p0 >> 1U)] = s0 - unique_count;
    sa_uint_t p1 = (sa_uint_t)SA[index + 1];
    sa_sint_t s1 = SAm[(p1 >> 1U)];
    if (s1 < 0) {
      text[p1] = libsais_sa_or(text[p1], SAINT_MIN);
      unique_count++;
      s1 = index + 1 + SAINT_MIN + unique_count;
    }
    SAm[(p1 >> 1U)] = s1 - unique_count;
    sa_uint_t p2 = (sa_uint_t)SA[index + 2];
    sa_sint_t s2 = SAm[(p2 >> 1U)];
    if (s2 < 0) {
      text[p2] = libsais_sa_or(text[p2], SAINT_MIN);
      unique_count++;
      s2 = index + 2 + SAINT_MIN + unique_count;
    }
    SAm[(p2 >> 1U)] = s2 - unique_count;
    sa_uint_t p3 = (sa_uint_t)SA[index + 3];
    sa_sint_t s3 = SAm[(p3 >> 1U)];
    if (s3 < 0) {
      text[p3] = libsais_sa_or(text[p3], SAINT_MIN);
      unique_count++;
      s3 = index + 3 + SAINT_MIN + unique_count;
    }
    SAm[(p3 >> 1U)] = s3 - unique_count;
  }

  for (other_index +=
       (2 * (sa_sint_t)prefetch_distance) + (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += 1) {
    sa_uint_t suffix_position = (sa_uint_t)SA[index];
    sa_sint_t suffix_value = SAm[(suffix_position >> 1U)];
    if (suffix_value < 0) {
      text[suffix_position] = libsais_sa_or(text[suffix_position], SAINT_MIN);
      unique_count++;
      suffix_value = index + SAINT_MIN + unique_count;
    }
    SAm[(suffix_position >> 1U)] = suffix_value - unique_count;
  }

  return unique_count;
}

static void libsais_compact_unique_and_nonunique_lms_suffixes_32s(
    sa_sint_t *RESTRICT SA, sa_sint_t lms_count,
    LIBSAIS_BOUNDARY_POINTERS boundaries, fast_sint_t serial_block_start,
    fast_sint_t serial_block_size) {
  fast_sint_t *left_boundary = boundaries.left_boundary;
  fast_sint_t *right_boundary = boundaries.right_boundary;

  const fast_sint_t prefetch_distance = 64;

  sa_uint_t *RESTRICT SAl = (sa_uint_t *)&SA[0];
  sa_uint_t *RESTRICT SAr = (sa_uint_t *)&SA[0];

  fast_sint_t read_index = 0;
  fast_sint_t loop_limit = 0;
  fast_sint_t left_pos = *left_boundary - 1;
  fast_sint_t right_pos = *right_boundary - 1;
  for (read_index =
           (fast_sint_t)lms_count + serial_block_start + serial_block_size - 1,
      loop_limit = (fast_sint_t)lms_count + serial_block_start +
                   (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       read_index >= loop_limit; read_index -= LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[read_index - prefetch_distance]);

    sa_uint_t p0 = (sa_uint_t)SA[read_index - 0];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)p0, SAINT_MAX);
    left_pos -= (sa_sint_t)p0 < 0;
    SAr[right_pos] = p0 - 1;
    right_pos -= (sa_sint_t)p0 > 0;
    sa_uint_t p1 = (sa_uint_t)SA[read_index - 1];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)p1, SAINT_MAX);
    left_pos -= (sa_sint_t)p1 < 0;
    SAr[right_pos] = p1 - 1;
    right_pos -= (sa_sint_t)p1 > 0;
    sa_uint_t p2 = (sa_uint_t)SA[read_index - 2];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)p2, SAINT_MAX);
    left_pos -= (sa_sint_t)p2 < 0;
    SAr[right_pos] = p2 - 1;
    right_pos -= (sa_sint_t)p2 > 0;
    sa_uint_t p3 = (sa_uint_t)SA[read_index - 3];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)p3, SAINT_MAX);
    left_pos -= (sa_sint_t)p3 < 0;
    SAr[right_pos] = p3 - 1;
    right_pos -= (sa_sint_t)p3 > 0;
  }

  for (loop_limit -= LIBSAIS_UNROLLED_QUAD_ITEMS - 1; read_index >= loop_limit;
       read_index -= 1) {
    sa_uint_t value = (sa_uint_t)SA[read_index];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)value, SAINT_MAX);
    left_pos -= (sa_sint_t)value < 0;
    SAr[right_pos] = value - 1;
    right_pos -= (sa_sint_t)value > 0;
  }

  *left_boundary = left_pos + 1;
  *right_boundary = right_pos + 1;
}

static sa_sint_t libsais_renumber_unique_and_nonunique_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  UNUSED(parallel_suffixes.threads);
  UNUSED(thread_state);
  return libsais_renumber_unique_and_nonunique_lms_suffixes_32s(
      (LIBSAIS_TEXT_SUFFIX_BUFFERS){
          .text = text,
          .SA = SA,
      },
      (LIBSAIS_SUFFIX_COUNTS){
          .suffix_count = suffix_count,
          .unique_count = 0,
      },
      (LIBSAIS_BLOCK_RANGE){
          .start = 0,
          .size = suffix_count,
      });
}

static void libsais_compact_unique_and_nonunique_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t fs, LIBSAIS_PARALLEL_UNIQUE parallel_unique,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count = parallel_unique.unique_count;
  UNUSED(parallel_unique.threads);
  UNUSED(thread_state);
  fast_sint_t left_position = suffix_count;
  fast_sint_t right_position = (fast_sint_t)length + (fast_sint_t)fs;
  libsais_compact_unique_and_nonunique_lms_suffixes_32s(
      SA, suffix_count,
      (LIBSAIS_BOUNDARY_POINTERS){
          .left_boundary = &left_position,
          .right_boundary = &right_position,
      },
      0, (fast_sint_t)((fast_uint_t)length >> 1U));

  memcpy(&SA[(fast_sint_t)length + (fast_sint_t)fs - (fast_sint_t)suffix_count],
         &SA[(fast_sint_t)suffix_count - (fast_sint_t)unique_count],
         (size_t)unique_count * sizeof(sa_sint_t));
}

static sa_sint_t libsais_compact_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t fs, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count =
      libsais_renumber_unique_and_nonunique_lms_suffixes_32s_serial(
          text, SA,
          (LIBSAIS_PARALLEL_SUFFIXES){
              .suffix_count = suffix_count,
              .threads = threads,
          },
          thread_state);
  libsais_compact_unique_and_nonunique_lms_suffixes_32s_serial(
      SA, length, suffix_count, fs,
      (LIBSAIS_PARALLEL_UNIQUE){
          .unique_count = unique_count,
          .threads = threads,
      },
      thread_state);

  return unique_count;
}

static void
libsais_merge_unique_lms_suffixes_32s(LIBSAIS_TEXT_SUFFIX_BUFFERS text_buffers,
                                      sa_sint_t length, sa_sint_t suffix_count,
                                      fast_sint_t span_length,
                                      LIBSAIS_BLOCK_RANGE block) {
  enum { LIBSAIS_MERGE_UNROLL_SLACK = 6 };
  sa_sint_t *RESTRICT text = text_buffers.text;
  sa_sint_t *RESTRICT SA = text_buffers.SA;

  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm =
      &SA[(fast_sint_t)length - (fast_sint_t)suffix_count - 1 + span_length];

  sa_sint_t index = 0;
  sa_sint_t other_index = 0;
  fast_sint_t tmp = *SAnm++;
  for (index = (sa_sint_t)serial_block_start,
      other_index = (sa_sint_t)serial_block_start +
                    (sa_sint_t)serial_block_size - LIBSAIS_MERGE_UNROLL_SLACK;
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&text[index + prefetch_distance]);

    sa_sint_t c0 = text[index + 0];
    if (c0 < 0) {
      text[index + 0] = libsais_sa_and(c0, SAINT_MAX);
      SA[tmp] = index + 0;
      index++;
      tmp = *SAnm++;
    }
    sa_sint_t c1 = text[index + 1];
    if (c1 < 0) {
      text[index + 1] = libsais_sa_and(c1, SAINT_MAX);
      SA[tmp] = index + 1;
      index++;
      tmp = *SAnm++;
    }
    sa_sint_t c2 = text[index + 2];
    if (c2 < 0) {
      text[index + 2] = libsais_sa_and(c2, SAINT_MAX);
      SA[tmp] = index + 2;
      index++;
      tmp = *SAnm++;
    }
    sa_sint_t c3 = text[index + 3];
    if (c3 < 0) {
      text[index + 3] = libsais_sa_and(c3, SAINT_MAX);
      SA[tmp] = index + 3;
      index++;
      tmp = *SAnm++;
    }
  }

  for (other_index += LIBSAIS_MERGE_UNROLL_SLACK; index < other_index;
       index += 1) {
    sa_sint_t symbol = text[index];
    if (symbol < 0) {
      text[index] = libsais_sa_and(symbol, SAINT_MAX);
      SA[tmp] = index;
      index++;
      tmp = *SAnm++;
    }
  }
}

static void libsais_merge_nonunique_lms_suffixes_32s(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    fast_sint_t span_length, LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t serial_block_start = block.start;
  fast_sint_t serial_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm =
      &SA[(fast_sint_t)length - (fast_sint_t)suffix_count - 1 + span_length];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t tmp = *SAnm++;
  for (index = serial_block_start,
      other_index = serial_block_start + serial_block_size -
                    (LIBSAIS_UNROLLED_QUAD_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_QUAD_ITEMS) {
    libsais_prefetchr(&SA[index + prefetch_distance]);

    if (SA[index + 0] == 0) {
      SA[index + 0] = tmp;
      tmp = *SAnm++;
    }
    if (SA[index + 1] == 0) {
      SA[index + 1] = tmp;
      tmp = *SAnm++;
    }
    if (SA[index + 2] == 0) {
      SA[index + 2] = tmp;
      tmp = *SAnm++;
    }
    if (SA[index + 3] == 0) {
      SA[index + 3] = tmp;
      tmp = *SAnm++;
    }
  }

  for (other_index += LIBSAIS_UNROLLED_QUAD_ITEMS - 1; index < other_index;
       index += 1) {
    if (SA[index] == 0) {
      SA[index] = tmp;
      tmp = *SAnm++;
    }
  }
}

static void libsais_merge_unique_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  UNUSED(parallel_suffixes.threads);
  UNUSED(thread_state);
  libsais_merge_unique_lms_suffixes_32s(
      (LIBSAIS_TEXT_SUFFIX_BUFFERS){
          .text = text,
          .SA = SA,
      },
      length, suffix_count, 0,
      (LIBSAIS_BLOCK_RANGE){
          .start = 0,
          .size = length,
      });
}

static void libsais_merge_nonunique_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    LIBSAIS_PARALLEL_UNIQUE parallel_unique,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count = parallel_unique.unique_count;
  UNUSED(parallel_unique.threads);
  UNUSED(thread_state);
  libsais_merge_nonunique_lms_suffixes_32s(SA, length, suffix_count,
                                           unique_count,
                                           (LIBSAIS_BLOCK_RANGE){
                                               .start = 0,
                                               .size = suffix_count,
                                           });
}

static void libsais_merge_compacted_lms_suffixes_32s_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t unique_count, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_merge_unique_lms_suffixes_32s_serial(text, SA, length,
                                               (LIBSAIS_PARALLEL_SUFFIXES){
                                                   .suffix_count = suffix_count,
                                                   .threads = threads,
                                               },
                                               thread_state);
  libsais_merge_nonunique_lms_suffixes_32s_serial(
      SA, length, suffix_count,
      (LIBSAIS_PARALLEL_UNIQUE){
          .unique_count = unique_count,
          .threads = threads,
      },
      thread_state);
}

static void libsais_reconstruct_compacted_lms_suffixes_32s_2k_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t suffix_count, sa_sint_t fs,
    sa_sint_t unique_count, sa_sint_t *RESTRICT buckets,
    sa_sint_t local_buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  if (unique_count > 0) {
    memmove(&SA[length - suffix_count - 1], &SA[length + fs - suffix_count],
            (size_t)unique_count * sizeof(sa_sint_t));

    libsais_count_and_gather_compacted_lms_suffixes_32s_2k_serial(
        text, SA, length, alphabet_size, buckets,
        (LIBSAIS_PARALLEL_BUCKETS){
            .local_buckets = local_buckets,
            .threads = threads,
        },
        thread_state);
    libsais_reconstruct_lms_suffixes_serial(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count - unique_count,
            .threads = threads,
        });

    memcpy(&SA[length - suffix_count - 1 + unique_count], &SA[0],
           ((size_t)suffix_count - (size_t)unique_count) * sizeof(sa_sint_t));
    memset(&SA[0], 0, (size_t)suffix_count * sizeof(sa_sint_t));

    libsais_merge_compacted_lms_suffixes_32s_serial(
        text, SA, length, suffix_count, unique_count, threads, thread_state);
  } else {
    libsais_count_and_gather_lms_suffixes_32s_2k(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        buckets, 0, length);
    libsais_reconstruct_lms_suffixes_serial(SA, length,
                                            (LIBSAIS_PARALLEL_SUFFIXES){
                                                .suffix_count = suffix_count,
                                                .threads = threads,
                                            });
  }
}

static void libsais_reconstruct_compacted_lms_suffixes_32s_1k_serial(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t fs, sa_sint_t unique_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (unique_count > 0) {
    memmove(&SA[length - suffix_count - 1], &SA[length + fs - suffix_count],
            (size_t)unique_count * sizeof(sa_sint_t));

    libsais_gather_compacted_lms_suffixes_32s(text, SA, length);
    libsais_reconstruct_lms_suffixes_serial(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count - unique_count,
            .threads = threads,
        });

    memcpy(&SA[length - suffix_count - 1 + unique_count], &SA[0],
           ((size_t)suffix_count - (size_t)unique_count) * sizeof(sa_sint_t));
    memset(&SA[0], 0, (size_t)suffix_count * sizeof(sa_sint_t));

    libsais_merge_compacted_lms_suffixes_32s_serial(
        text, SA, length, suffix_count, unique_count, threads, thread_state);
  } else {
    libsais_gather_lms_suffixes_32s(text, SA, length);
    libsais_reconstruct_lms_suffixes_serial(SA, length,
                                            (LIBSAIS_PARALLEL_SUFFIXES){
                                                .suffix_count = suffix_count,
                                                .threads = threads,
                                            });
  }
}

typedef struct {
  sa_sint_t *text;
  sa_sint_t *SA;
  sa_sint_t length;
  sa_sint_t alphabet_size;
  sa_sint_t fs;
  sa_sint_t *buckets;
  sa_sint_t suffix_count;
  sa_sint_t unique_count;
  sa_sint_t names;
  int waiting;
} LIBSAIS_SORT_FRAME;

typedef struct {
  sa_sint_t threads;
  LIBSAIS_THREAD_STATE *thread_state;
  sa_sint_t *local_buffer;
} LIBSAIS_SORT_CONTEXT;

enum {
  LIBSAIS_SORT_COMPLETE = 0,
  LIBSAIS_SORT_DESCEND = 1,
  LIBSAIS_SORT_LARGE_ALIGNMENT = 1024,
  LIBSAIS_SORT_SMALL_ALIGNMENT = 16,
  LIBSAIS_ALLOCATION_ALIGNMENT = 4096,
  LIBSAIS_HISTOGRAM_MULTI_ACCUMULATOR_THRESHOLD = 1024,
  LIBSAIS_HISTOGRAM_PADDING = 16,
};

static sa_sint_t libsais_main_32s_6k(LIBSAIS_SORT_FRAME *frame,
                                     const LIBSAIS_SORT_CONTEXT *context) {
  sa_sint_t *RESTRICT text = frame->text;
  sa_sint_t *RESTRICT SA = frame->SA;
  sa_sint_t length = frame->length;
  sa_sint_t alphabet_size = frame->alphabet_size;
  sa_sint_t fs = frame->fs;
  sa_sint_t threads = context->threads;
  LIBSAIS_THREAD_STATE *RESTRICT thread_state = context->thread_state;
  sa_sint_t *RESTRICT local_buffer = context->local_buffer;
  if (frame->waiting) {
    goto child_completed;
  }

  sa_sint_t alignment = (fs - LIBSAIS_SORT_LARGE_ALIGNMENT) / alphabet_size >=
                                LIBSAIS_32S_6K_BUCKET_SLOT_COUNT
                            ? (sa_sint_t)LIBSAIS_SORT_LARGE_ALIGNMENT
                            : (sa_sint_t)LIBSAIS_SORT_SMALL_ALIGNMENT;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= LIBSAIS_32S_6K_BUCKET_SLOT_COUNT
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs -
                    (LIBSAIS_32S_6K_BUCKET_SLOT_COUNT *
                     (fast_sint_t)alphabet_size) -
                    alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs -
                (LIBSAIS_32S_6K_BUCKET_SLOT_COUNT *
                 (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k_serial(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_BUCKETS){
          .local_buckets = buckets == local_buffer,
          .threads = threads,
      },
      thread_state);
  if (suffix_count > 1) {
    memset(SA, 0, ((size_t)length - (size_t)suffix_count) * sizeof(sa_sint_t));

    sa_sint_t first_lms_suffix = SA[length - suffix_count];
    sa_sint_t left_suffixes_count =
        libsais_initialize_buckets_for_lms_suffixes_radix_sort_32s_6k(
            text, alphabet_size, buckets, first_lms_suffix);

    libsais_radix_sort_lms_suffixes_32s_6k_serial(
        text, SA, length, suffix_count,
        &buckets[4 * (fast_sint_t)alphabet_size], threads, thread_state);

    if ((length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size) {
      libsais_radix_sort_set_markers_32s_6k_serial(
          SA, alphabet_size, &buckets[4 * (fast_sint_t)alphabet_size], threads);
    }

    libsais_initialize_buckets_for_partial_sorting_32s_6k(
        text, alphabet_size, buckets,
        (LIBSAIS_LMS_PARTITION){
            .first_lms_suffix = first_lms_suffix,
            .left_suffixes_count = left_suffixes_count,
        });
    libsais_induce_partial_order_32s_6k_serial(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        buckets, first_lms_suffix, left_suffixes_count, threads, thread_state);

    sa_sint_t names =
        (length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size
            ? libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_serial(
                  SA, length, suffix_count, threads, thread_state)
            : libsais_renumber_and_gather_lms_suffixes_serial(
                  SA, length, suffix_count, fs, threads, thread_state);

    if (names < suffix_count) {
      sa_sint_t unique_count =
          (length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size
              ? libsais_compact_lms_suffixes_32s_serial(
                    text, SA, length, suffix_count, fs, threads, thread_state)
              : 0;

      frame->suffix_count = suffix_count;
      frame->unique_count = unique_count;
      frame->names = names;
      frame->buckets = buckets;
      return LIBSAIS_SORT_DESCEND;

    child_completed:
      buckets = frame->buckets;
      suffix_count = frame->suffix_count;
      unique_count = frame->unique_count;

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_serial(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    }
    libsais_count_lms_suffixes_32s_2k(text,
                                      (LIBSAIS_TEXT_GEOMETRY){
                                          .length = length,
                                          .alphabet_size = alphabet_size,
                                      },
                                      buckets);

    libsais_initialize_buckets_start_and_end_32s_4k(alphabet_size, buckets);
    libsais_place_lms_suffixes_histogram_32s_4k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count, buckets);
    libsais_induce_final_order_32s_4k(text, SA, length, alphabet_size, buckets,
                                      threads, thread_state);
  } else {
    SA[0] = SA[length - 1];

    libsais_initialize_buckets_start_and_end_32s_6k(alphabet_size, buckets);
    libsais_place_lms_suffixes_histogram_32s_6k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count, buckets);
    libsais_induce_final_order_32s_6k(text, SA, length, alphabet_size, buckets,
                                      threads, thread_state);
  }

  return 0;
}

static sa_sint_t libsais_main_32s_4k(LIBSAIS_SORT_FRAME *frame,
                                     const LIBSAIS_SORT_CONTEXT *context) {
  sa_sint_t *RESTRICT text = frame->text;
  sa_sint_t *RESTRICT SA = frame->SA;
  sa_sint_t length = frame->length;
  sa_sint_t alphabet_size = frame->alphabet_size;
  sa_sint_t fs = frame->fs;
  sa_sint_t threads = context->threads;
  LIBSAIS_THREAD_STATE *RESTRICT thread_state = context->thread_state;
  sa_sint_t *RESTRICT local_buffer = context->local_buffer;
  if (frame->waiting) {
    goto child_completed;
  }

  sa_sint_t alignment = (fs - LIBSAIS_SORT_LARGE_ALIGNMENT) / alphabet_size >= 4
                            ? (sa_sint_t)LIBSAIS_SORT_LARGE_ALIGNMENT
                            : (sa_sint_t)LIBSAIS_SORT_SMALL_ALIGNMENT;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= 4
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs - (4 * (fast_sint_t)alphabet_size) - alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs - (4 * (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_serial(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_BUCKETS){
          .local_buckets = buckets == local_buffer,
          .threads = threads,
      },
      thread_state);
  if (suffix_count > 1) {
    libsais_initialize_buckets_for_radix_and_partial_sorting_32s_4k(
        text, alphabet_size, buckets, SA[length - suffix_count]);

    libsais_radix_sort_lms_suffixes_32s_2k_serial(
        text, SA, length, suffix_count, &buckets[1], threads, thread_state);
    libsais_radix_sort_set_markers_32s_4k_serial(SA, alphabet_size, &buckets[1],
                                                 threads);

    libsais_place_lms_suffixes_interval_32s_4k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count - 1, buckets);
    libsais_induce_partial_order_32s_4k_serial(text, SA, length, alphabet_size,
                                               buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_serial(
            SA, length, suffix_count, threads, thread_state);
    if (names < suffix_count) {
      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_serial(
          text, SA, length, suffix_count, fs, threads, thread_state);

      frame->suffix_count = suffix_count;
      frame->unique_count = unique_count;
      frame->names = names;
      frame->buckets = buckets;
      return LIBSAIS_SORT_DESCEND;

    child_completed:
      buckets = frame->buckets;
      suffix_count = frame->suffix_count;
      unique_count = frame->unique_count;

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_serial(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    }
    libsais_count_lms_suffixes_32s_2k(text,
                                      (LIBSAIS_TEXT_GEOMETRY){
                                          .length = length,
                                          .alphabet_size = alphabet_size,
                                      },
                                      buckets);

  } else {
    SA[0] = SA[length - 1];
  }

  libsais_initialize_buckets_start_and_end_32s_4k(alphabet_size, buckets);
  libsais_place_lms_suffixes_histogram_32s_4k(
      SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      suffix_count, buckets);
  libsais_induce_final_order_32s_4k(text, SA, length, alphabet_size, buckets,
                                    threads, thread_state);

  return 0;
}

static sa_sint_t libsais_main_32s_2k(LIBSAIS_SORT_FRAME *frame,
                                     const LIBSAIS_SORT_CONTEXT *context) {
  sa_sint_t *RESTRICT text = frame->text;
  sa_sint_t *RESTRICT SA = frame->SA;
  sa_sint_t length = frame->length;
  sa_sint_t alphabet_size = frame->alphabet_size;
  sa_sint_t fs = frame->fs;
  sa_sint_t threads = context->threads;
  LIBSAIS_THREAD_STATE *RESTRICT thread_state = context->thread_state;
  sa_sint_t *RESTRICT local_buffer = context->local_buffer;
  if (frame->waiting) {
    goto child_completed;
  }

  sa_sint_t alignment = (fs - LIBSAIS_SORT_LARGE_ALIGNMENT) / alphabet_size >= 2
                            ? (sa_sint_t)LIBSAIS_SORT_LARGE_ALIGNMENT
                            : (sa_sint_t)LIBSAIS_SORT_SMALL_ALIGNMENT;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= 2
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs - (2 * (fast_sint_t)alphabet_size) - alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs - (2 * (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_serial(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_BUCKETS){
          .local_buckets = buckets == local_buffer,
          .threads = threads,
      },
      thread_state);
  if (suffix_count > 1) {
    libsais_initialize_buckets_for_lms_suffixes_radix_sort_32s_2k(
        text, alphabet_size, buckets, SA[length - suffix_count]);

    libsais_radix_sort_lms_suffixes_32s_2k_serial(
        text, SA, length, suffix_count, &buckets[1], threads, thread_state);
    libsais_place_lms_suffixes_interval_32s_2k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count - 1, buckets);

    libsais_initialize_buckets_start_and_end_32s_2k(alphabet_size, buckets);
    libsais_induce_partial_order_32s_2k_serial(text, SA, length, alphabet_size,
                                               buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_serial(
            text, SA, length, suffix_count, threads);
    if (names < suffix_count) {
      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_serial(
          text, SA, length, suffix_count, fs, threads, thread_state);

      frame->suffix_count = suffix_count;
      frame->unique_count = unique_count;
      frame->names = names;
      frame->buckets = buckets;
      return LIBSAIS_SORT_DESCEND;

    child_completed:
      buckets = frame->buckets;
      suffix_count = frame->suffix_count;
      unique_count = frame->unique_count;

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_serial(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    }
    libsais_count_lms_suffixes_32s_2k(text,
                                      (LIBSAIS_TEXT_GEOMETRY){
                                          .length = length,
                                          .alphabet_size = alphabet_size,
                                      },
                                      buckets);

  } else {
    SA[0] = SA[length - 1];
  }

  libsais_initialize_buckets_end_32s_2k(alphabet_size, buckets);
  libsais_place_lms_suffixes_histogram_32s_2k(
      SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      suffix_count, buckets);

  libsais_initialize_buckets_start_and_end_32s_2k(alphabet_size, buckets);
  libsais_induce_final_order_32s_2k(text, SA, length, alphabet_size, buckets,
                                    threads, thread_state);

  return 0;
}

static sa_sint_t libsais_main_32s_1k(LIBSAIS_SORT_FRAME *frame,
                                     const LIBSAIS_SORT_CONTEXT *context) {
  sa_sint_t *RESTRICT text = frame->text;
  sa_sint_t *RESTRICT SA = frame->SA;
  sa_sint_t length = frame->length;
  sa_sint_t alphabet_size = frame->alphabet_size;
  sa_sint_t fs = frame->fs;
  sa_sint_t threads = context->threads;
  LIBSAIS_THREAD_STATE *RESTRICT thread_state = context->thread_state;
  if (frame->waiting) {
    goto child_completed;
  }

  sa_sint_t *buffer = fs < alphabet_size
                          ? (sa_sint_t *)libsais_alloc_aligned(
                                (size_t)alphabet_size * sizeof(sa_sint_t),
                                LIBSAIS_ALLOCATION_ALIGNMENT)
                          : (sa_sint_t *)NULL;

  sa_sint_t alignment = fs - LIBSAIS_SORT_LARGE_ALIGNMENT >= alphabet_size
                            ? (sa_sint_t)LIBSAIS_SORT_LARGE_ALIGNMENT
                            : (sa_sint_t)LIBSAIS_SORT_SMALL_ALIGNMENT;
  sa_sint_t *RESTRICT buckets = buffer;
  if (fs - alignment >= alphabet_size) {
    buckets = (sa_sint_t *)libsais_align_up(
        &SA[length + fs - alphabet_size - alignment],
        (size_t)alignment * sizeof(sa_sint_t));
  } else if (fs >= alphabet_size) {
    buckets = &SA[length + fs - alphabet_size];
  }

  if (buckets == NULL) {
    return -2;
  }

  memset(SA, 0, (size_t)length * sizeof(sa_sint_t));

  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);

  sa_sint_t suffix_count =
      libsais_radix_sort_lms_suffixes_32s_1k(text, SA, length, buckets);
  if (suffix_count > 1) {
    libsais_induce_partial_order_32s_1k_serial(text, SA, length, alphabet_size,
                                               buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_serial(
            text, SA, length, suffix_count, threads);
    if (names < suffix_count) {
      if (buffer != NULL) {
        libsais_free_aligned(buffer);
        buckets = NULL;
      }

      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_serial(
          text, SA, length, suffix_count, fs, threads, thread_state);

      frame->suffix_count = suffix_count;
      frame->unique_count = unique_count;
      frame->names = names;
      frame->buckets = buckets;
      return LIBSAIS_SORT_DESCEND;

    child_completed:
      buckets = frame->buckets;
      suffix_count = frame->suffix_count;
      unique_count = frame->unique_count;
      buffer = NULL;

      libsais_reconstruct_compacted_lms_suffixes_32s_1k_serial(
          text, SA, length, suffix_count, fs, unique_count, threads,
          thread_state);

      if (buckets == NULL) {
        buckets = buffer = (sa_sint_t *)libsais_alloc_aligned(
            (size_t)alphabet_size * sizeof(sa_sint_t),
            LIBSAIS_ALLOCATION_ALIGNMENT);
      }
      if (buckets == NULL) {
        return -2;
      }
    }

    libsais_count_suffixes_32s(text,
                               (LIBSAIS_TEXT_GEOMETRY){
                                   .length = length,
                                   .alphabet_size = alphabet_size,
                               },
                               buckets);
    libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);
    libsais_place_lms_suffixes_interval_32s_1k(
        text, SA,
        (LIBSAIS_SUFFIX_ALPHABET){
            .alphabet_size = alphabet_size,
            .suffix_count = suffix_count,
        },
        buckets);
  }

  libsais_induce_final_order_32s_1k(text, SA, length, alphabet_size, buckets,
                                    threads, thread_state);
  libsais_free_aligned(buffer);

  return 0;
}
static sa_sint_t
libsais_main_32s_iterative(LIBSAIS_SORT_FRAME initial,
                           const LIBSAIS_SORT_CONTEXT *context) {
  /* LMS positions are nonadjacent, so each child is at most half as long. */
  LIBSAIS_SORT_FRAME frames[SAINT_BIT];
  frames[0] = initial;
  size_t depth = 0;

  for (;;) {
    LIBSAIS_SORT_FRAME *frame = &frames[depth];
    sa_sint_t length = frame->length;
    sa_sint_t alphabet_size = frame->alphabet_size;
    sa_sint_t fs = frame->fs;
    fs = fs < (SAINT_MAX - length) ? fs : (SAINT_MAX - length);
    frame->fs = fs;

    sa_sint_t result = LIBSAIS_SORT_COMPLETE;
    if (alphabet_size > 0 &&
        ((fs / alphabet_size >= LIBSAIS_32S_6K_BUCKET_SLOT_COUNT) ||
         (LIBSAIS_LOCAL_BUFFER_SIZE / alphabet_size >=
          LIBSAIS_32S_6K_BUCKET_SLOT_COUNT))) {
      result = libsais_main_32s_6k(frame, context);
    } else if (alphabet_size > 0 && length <= SAINT_MAX / 2 &&
               ((fs / alphabet_size >= 4) ||
                (LIBSAIS_LOCAL_BUFFER_SIZE / alphabet_size >= 4))) {
      result = libsais_main_32s_4k(frame, context);
    } else if (alphabet_size > 0 &&
               ((fs / alphabet_size >= 2) ||
                (LIBSAIS_LOCAL_BUFFER_SIZE / alphabet_size >= 2))) {
      result = libsais_main_32s_2k(frame, context);
    } else {
      result = libsais_main_32s_1k(frame, context);
    }

    if (result < 0) {
      return result;
    }
    if (result == LIBSAIS_SORT_COMPLETE) {
      if (depth == 0) {
        return 0;
      }
      --depth;
      frames[depth].waiting = 1;
    } else {
      if (depth + 1 >= SAINT_BIT) {
        return -2;
      }
      sa_sint_t suffix_count = frame->suffix_count;
      sa_sint_t unique_count = frame->unique_count;
      frames[depth + 1] = (LIBSAIS_SORT_FRAME){
          .text = frame->SA + length + fs - suffix_count + unique_count,
          .SA = frame->SA,
          .length = suffix_count - unique_count,
          .alphabet_size = frame->names - unique_count,
          .fs = fs + length - (2 * suffix_count) + unique_count,
      };
      ++depth;
    }
  }
}

static sa_sint_t
libsais_main_32s_entry(sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
                       sa_sint_t length, sa_sint_t alphabet_size,
                       LIBSAIS_PARALLEL_WORKSPACE workspace,
                       LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buffer[2 * LIBSAIS_LOCAL_BUFFER_SIZE];

  const LIBSAIS_SORT_CONTEXT context = {
      .threads = workspace.threads,
      .thread_state = thread_state,
      .local_buffer = local_buffer + LIBSAIS_LOCAL_BUFFER_SIZE,
  };
  return libsais_main_32s_iterative(
      (LIBSAIS_SORT_FRAME){
          .text = text,
          .SA = SA,
          .length = length,
          .alphabet_size = alphabet_size,
          .fs = workspace.fs,
      },
      &context);
}

static sa_sint_t libsais_main_8u(const uint8_t *text, sa_sint_t *SA,
                                 sa_sint_t length, sa_sint_t *RESTRICT buckets,
                                 sa_sint_t sample_rate,
                                 sa_sint_t *RESTRICT sample_indices,
                                 sa_sint_t threads,
                                 LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_8u_serial(
      text, SA, length, buckets, threads, thread_state);
  sa_sint_t alphabet_size =
      libsais_initialize_buckets_start_and_end_8u(buckets);

  if (suffix_count > 0) {
    sa_sint_t first_lms_suffix = SA[length - suffix_count];
    sa_sint_t left_suffixes_count =
        libsais_initialize_buckets_for_lms_suffixes_radix_sort_8u(
            text, buckets, first_lms_suffix);

    libsais_radix_sort_lms_suffixes_8u_serial(text, SA, length, suffix_count,
                                              buckets, threads, thread_state);

    libsais_initialize_buckets_for_partial_sorting_8u(
        text, buckets,
        (LIBSAIS_LMS_PARTITION){
            .first_lms_suffix = first_lms_suffix,
            .left_suffixes_count = left_suffixes_count,
        });
    libsais_induce_partial_order_8u_serial(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        buckets, first_lms_suffix, left_suffixes_count, threads, thread_state);

    sa_sint_t names = libsais_renumber_and_gather_lms_suffixes_serial(
        SA, length, suffix_count, 0, threads, thread_state);
    if (names < suffix_count) {
      if (libsais_main_32s_entry(SA + length - suffix_count, SA, suffix_count,
                                 names,
                                 (LIBSAIS_PARALLEL_WORKSPACE){
                                     .fs = length - (2 * suffix_count),
                                     .threads = threads,
                                 },
                                 thread_state) != 0) {
        return -2;
      }

      libsais_gather_lms_suffixes_8u_serial(text, SA,
                                            (LIBSAIS_PARALLEL_RANGE){
                                                .length = length,
                                                .threads = threads,
                                            },
                                            thread_state);
      libsais_reconstruct_lms_suffixes_serial(SA, length,
                                              (LIBSAIS_PARALLEL_SUFFIXES){
                                                  .suffix_count = suffix_count,
                                                  .threads = threads,
                                              });
    }

    libsais_place_lms_suffixes_interval_8u(SA,
                                           (LIBSAIS_LMS_INTERVAL){
                                               .length = length,
                                               .suffix_count = suffix_count,
                                           },
                                           buckets);
  } else {
    memset(SA, 0, (size_t)length * sizeof(sa_sint_t));
  }

  return libsais_induce_final_order_8u_serial(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      sample_rate, sample_indices, buckets, threads, thread_state);
}

static sa_sint_t libsais_main(const uint8_t *text, sa_sint_t *SA,
                              sa_sint_t length, sa_sint_t sample_rate,
                              sa_sint_t *sample_indices) {
  sa_sint_t *RESTRICT buckets = (sa_sint_t *)libsais_alloc_aligned(
      (size_t)LIBSAIS_8U_BUCKET_SLOT_COUNT * ALPHABET_SIZE * sizeof(sa_sint_t),
      LIBSAIS_ALLOCATION_ALIGNMENT);

  sa_sint_t index = buckets != NULL
                        ? libsais_main_8u(text, SA, length, buckets,
                                          sample_rate, sample_indices, 1, NULL)
                        : -2;

  libsais_free_aligned(buckets);

  return index;
}

static void libsais_bwt_copy_8u(uint8_t *RESTRICT output,
                                sa_sint_t *RESTRICT workspace,
                                sa_sint_t length) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = 0,
      other_index = (fast_sint_t)length - (LIBSAIS_UNROLLED_ITEMS - 1);
       index < other_index; index += LIBSAIS_UNROLLED_ITEMS) {
    libsais_prefetchr(&workspace[index + prefetch_distance]);

    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
    output[index + 0] = (uint8_t)workspace[index + 0];
    output[index + 1] = (uint8_t)workspace[index + 1];
    output[index + 2] = (uint8_t)workspace[index + 2];
    output[index + 3] = (uint8_t)workspace[index + 3];
    output[index + 4] = (uint8_t)workspace[index + 4];
    output[index + 5] = (uint8_t)workspace[index + 5];
    output[index + 6] = (uint8_t)workspace[index + 6];
    output[index + 7] = (uint8_t)workspace[index + 7];
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
  }

  for (other_index += LIBSAIS_UNROLLED_ITEMS - 1; index < other_index;
       index += 1) {
    output[index] = (uint8_t)workspace[index];
  }
}

int32_t libsais_bwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                    int32_t length) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0)) {
    return -1;
  }
  if (length <= 1) {
    if (length == 1) {
      output[0] = text[0];
    }
    return length;
  }

  sa_sint_t index = libsais_main(text, workspace, length, 0, NULL);
  if (index >= 0) {
    index++;

    output[0] = text[length - 1];
    libsais_bwt_copy_8u(output + 1, workspace, index - 1);
    libsais_bwt_copy_8u(output + index, workspace + index, length - index);
  }

  return index;
}

int32_t libsais_bwt_aux(const uint8_t *text, uint8_t *output,
                        int32_t *workspace, int32_t length, int32_t sample_rate,
                        int32_t *sample_indices) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) || (sample_rate < 2) ||
      (((sa_uint_t)sample_rate & ((sa_uint_t)sample_rate - 1U)) != 0) ||
      (sample_indices == NULL)) {
    return -1;
  }
  if (length <= 1) {
    if (length == 1) {
      output[0] = text[0];
    }
    sample_indices[0] = length;
    return 0;
  }

  sa_sint_t index =
      libsais_main(text, workspace, length, sample_rate, sample_indices);
  if (index == 0) {
    output[0] = text[length - 1];
    libsais_bwt_copy_8u(output + 1, workspace, sample_indices[0] - 1);
    libsais_bwt_copy_8u(output + sample_indices[0],
                        workspace + sample_indices[0],
                        length - sample_indices[0]);
  }

  return index;
}

static void libsais_unbwt_compute_histogram(const uint8_t *RESTRICT text,
                                            fast_sint_t length,
                                            sa_uint_t *RESTRICT count) {
  const fast_sint_t prefetch_distance = 256;

  const uint8_t *RESTRICT T_p = text;

  if (length >= LIBSAIS_HISTOGRAM_MULTI_ACCUMULATOR_THRESHOLD) {
    sa_uint_t copy[4 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING)];

    memset(copy, 0,
           (size_t)4 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING) *
               sizeof(sa_uint_t));

    sa_uint_t *RESTRICT copy0 =
        copy + ((size_t)0 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING));
    sa_uint_t *RESTRICT copy1 =
        copy + ((size_t)1 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING));
    sa_uint_t *RESTRICT copy2 =
        copy + ((size_t)2 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING));
    sa_uint_t *RESTRICT copy3 =
        copy + ((size_t)3 * (ALPHABET_SIZE + LIBSAIS_HISTOGRAM_PADDING));

    for (;
         T_p < (const uint8_t *)libsais_align_up(text, LIBSAIS_CACHE_LINE_SIZE);
         T_p += 1) {
      copy0[T_p[0]]++;
    }

    fast_uint_t word0 = ((const uint32_t *)(const void *)T_p)[0];
    fast_uint_t word1 = ((const uint32_t *)(const void *)T_p)[1];

    const uint8_t *unaligned_end = text + length - (2 * sizeof(uint32_t));
    const uint8_t *aligned_end =
        unaligned_end -
        ((uintptr_t)unaligned_end & (uintptr_t)(LIBSAIS_CACHE_LINE_SIZE - 1));
    for (; T_p < aligned_end; T_p += LIBSAIS_CACHE_LINE_SIZE) {
      libsais_prefetchr(&T_p[prefetch_distance]);

      fast_uint_t word2 = ((const uint32_t *)(const void *)T_p)[2];
      fast_uint_t word3 = ((const uint32_t *)(const void *)T_p)[3];
      copy0[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy1[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy2[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy1[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy2[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy3[word1]++;

      // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
      word0 = ((const uint32_t *)(const void *)T_p)[4];
      word1 = ((const uint32_t *)(const void *)T_p)[5];
      copy0[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy1[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy2[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy1[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy2[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[6];
      word3 = ((const uint32_t *)(const void *)T_p)[7];
      copy0[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy1[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy2[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy1[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy2[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[8];
      word1 = ((const uint32_t *)(const void *)T_p)[9];
      copy0[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy1[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy2[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy1[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy2[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[10];
      word3 = ((const uint32_t *)(const void *)T_p)[11];
      copy0[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy1[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy2[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy1[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy2[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[12];
      word1 = ((const uint32_t *)(const void *)T_p)[13];
      copy0[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy1[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy2[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy1[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy2[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[14];
      word3 = ((const uint32_t *)(const void *)T_p)[15];
      copy0[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy1[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy2[(uint8_t)word0]++;
      word0 >>= CHAR_BIT;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy1[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy2[(uint8_t)word1]++;
      word1 >>= CHAR_BIT;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[16];
      word1 = ((const uint32_t *)(const void *)T_p)[17];
      // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
      copy0[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy1[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy2[(uint8_t)word2]++;
      word2 >>= CHAR_BIT;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy1[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy2[(uint8_t)word3]++;
      word3 >>= CHAR_BIT;
      copy3[word3]++;
    }

    copy0[(uint8_t)word0]++;
    word0 >>= CHAR_BIT;
    copy1[(uint8_t)word0]++;
    word0 >>= CHAR_BIT;
    copy2[(uint8_t)word0]++;
    word0 >>= CHAR_BIT;
    copy3[word0]++;
    copy0[(uint8_t)word1]++;
    word1 >>= CHAR_BIT;
    copy1[(uint8_t)word1]++;
    word1 >>= CHAR_BIT;
    copy2[(uint8_t)word1]++;
    word1 >>= CHAR_BIT;
    copy3[word1]++;

    T_p += 2 * sizeof(uint32_t);

    fast_uint_t index = 0;
    for (index = 0; index < ALPHABET_SIZE; index++) {
      count[index] += copy0[index] + copy1[index] + copy2[index] + copy3[index];
    }
  }

  for (; T_p < text + length; T_p += 1) {
    count[T_p[0]]++;
  }
}

static void libsais_unbwt_transpose_bucket2(sa_uint_t *RESTRICT bucket2) {
  enum { LIBSAIS_TRANSPOSE_TILE_SYMBOLS = 16 };
  fast_uint_t first_word = 0;
  fast_uint_t second_word = 0;
  fast_uint_t symbol = 0;
  fast_uint_t group_number = 0;
  for (first_word = 0; first_word != ALPHABET_SIZE;
       first_word += LIBSAIS_TRANSPOSE_TILE_SYMBOLS) {
    for (symbol = first_word;
         symbol != first_word + LIBSAIS_TRANSPOSE_TILE_SYMBOLS; ++symbol) {
      for (group_number = symbol + 1;
           group_number != first_word + LIBSAIS_TRANSPOSE_TILE_SYMBOLS;
           ++group_number) {
        sa_uint_t tmp = bucket2[(group_number * ALPHABET_SIZE) + symbol];
        bucket2[(group_number * ALPHABET_SIZE) + symbol] =
            bucket2[(symbol * ALPHABET_SIZE) + group_number];
        bucket2[(symbol * ALPHABET_SIZE) + group_number] = tmp;
      }
    }

    for (second_word = first_word + LIBSAIS_TRANSPOSE_TILE_SYMBOLS;
         second_word != ALPHABET_SIZE;
         second_word += LIBSAIS_TRANSPOSE_TILE_SYMBOLS) {
      for (symbol = first_word;
           symbol != first_word + LIBSAIS_TRANSPOSE_TILE_SYMBOLS; ++symbol) {
        sa_uint_t *bucket2_yc =
            &bucket2[(second_word * ALPHABET_SIZE) + symbol];
        sa_uint_t *bucket2_cy =
            &bucket2[(symbol * ALPHABET_SIZE) + second_word];

        // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
        sa_uint_t tmp00 = bucket2_yc[(size_t)0 * ALPHABET_SIZE];
        bucket2_yc[(size_t)0 * ALPHABET_SIZE] = bucket2_cy[0];
        bucket2_cy[0] = tmp00;
        sa_uint_t tmp01 = bucket2_yc[(size_t)1 * ALPHABET_SIZE];
        bucket2_yc[(size_t)1 * ALPHABET_SIZE] = bucket2_cy[1];
        bucket2_cy[1] = tmp01;
        sa_uint_t tmp02 = bucket2_yc[(size_t)2 * ALPHABET_SIZE];
        bucket2_yc[(size_t)2 * ALPHABET_SIZE] = bucket2_cy[2];
        bucket2_cy[2] = tmp02;
        sa_uint_t tmp03 = bucket2_yc[(size_t)3 * ALPHABET_SIZE];
        bucket2_yc[(size_t)3 * ALPHABET_SIZE] = bucket2_cy[3];
        bucket2_cy[3] = tmp03;
        sa_uint_t tmp04 = bucket2_yc[(size_t)4 * ALPHABET_SIZE];
        bucket2_yc[(size_t)4 * ALPHABET_SIZE] = bucket2_cy[4];
        bucket2_cy[4] = tmp04;
        sa_uint_t tmp05 = bucket2_yc[(size_t)5 * ALPHABET_SIZE];
        bucket2_yc[(size_t)5 * ALPHABET_SIZE] = bucket2_cy[5];
        bucket2_cy[5] = tmp05;
        sa_uint_t tmp06 = bucket2_yc[(size_t)6 * ALPHABET_SIZE];
        bucket2_yc[(size_t)6 * ALPHABET_SIZE] = bucket2_cy[6];
        bucket2_cy[6] = tmp06;
        sa_uint_t tmp07 = bucket2_yc[(size_t)7 * ALPHABET_SIZE];
        bucket2_yc[(size_t)7 * ALPHABET_SIZE] = bucket2_cy[7];
        bucket2_cy[7] = tmp07;
        sa_uint_t tmp08 = bucket2_yc[(size_t)8 * ALPHABET_SIZE];
        bucket2_yc[(size_t)8 * ALPHABET_SIZE] = bucket2_cy[8];
        bucket2_cy[8] = tmp08;
        sa_uint_t tmp09 = bucket2_yc[(size_t)9 * ALPHABET_SIZE];
        bucket2_yc[(size_t)9 * ALPHABET_SIZE] = bucket2_cy[9];
        bucket2_cy[9] = tmp09;
        sa_uint_t tmp10 = bucket2_yc[(size_t)10 * ALPHABET_SIZE];
        bucket2_yc[(size_t)10 * ALPHABET_SIZE] = bucket2_cy[10];
        bucket2_cy[10] = tmp10;
        sa_uint_t tmp11 = bucket2_yc[(size_t)11 * ALPHABET_SIZE];
        bucket2_yc[(size_t)11 * ALPHABET_SIZE] = bucket2_cy[11];
        bucket2_cy[11] = tmp11;
        sa_uint_t tmp12 = bucket2_yc[(size_t)12 * ALPHABET_SIZE];
        bucket2_yc[(size_t)12 * ALPHABET_SIZE] = bucket2_cy[12];
        bucket2_cy[12] = tmp12;
        sa_uint_t tmp13 = bucket2_yc[(size_t)13 * ALPHABET_SIZE];
        bucket2_yc[(size_t)13 * ALPHABET_SIZE] = bucket2_cy[13];
        bucket2_cy[13] = tmp13;
        sa_uint_t tmp14 = bucket2_yc[(size_t)14 * ALPHABET_SIZE];
        bucket2_yc[(size_t)14 * ALPHABET_SIZE] = bucket2_cy[14];
        bucket2_cy[14] = tmp14;
        sa_uint_t tmp15 = bucket2_yc[(size_t)15 * ALPHABET_SIZE];
        bucket2_yc[(size_t)15 * ALPHABET_SIZE] = bucket2_cy[15];
        bucket2_cy[15] = tmp15;
        // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
      }
    }
  }
}

static void libsais_unbwt_compute_bigram_histogram_single(
    const uint8_t *RESTRICT text, sa_uint_t *RESTRICT bucket1,
    sa_uint_t *RESTRICT bucket2, fast_uint_t index) {
  fast_uint_t sum = 0;
  fast_uint_t symbol = 0;
  for (sum = 1, symbol = 0; symbol < ALPHABET_SIZE; ++symbol) {
    fast_uint_t prev = sum;
    sum += bucket1[symbol];
    bucket1[symbol] = (sa_uint_t)prev;
    if (prev != sum) {
      sa_uint_t *RESTRICT bucket2_p = &bucket2[symbol << CHAR_BIT];

      {
        fast_uint_t hi = index;
        if (sum < hi) {
          hi = sum;
        }
        libsais_unbwt_compute_histogram(&text[prev], (fast_sint_t)(hi - prev),
                                        bucket2_p);
      }

      {
        fast_uint_t lo = index + 1;
        if (prev > lo) {
          lo = prev;
        }
        libsais_unbwt_compute_histogram(&text[lo - 1], (fast_sint_t)(sum - lo),
                                        bucket2_p);
      }
    }
  }

  libsais_unbwt_transpose_bucket2(bucket2);
}

static void libsais_unbwt_calculate_fastbits(
    sa_uint_t *RESTRICT bucket2, uint16_t *RESTRICT fastbits,
    LIBSAIS_FASTBIT_PARAMETERS fastbit_parameters) {
  fast_uint_t lastc = fastbit_parameters.lastc;
  fast_uint_t shift = fastbit_parameters.shift;

  fast_uint_t fastbit_index = 0;
  fast_uint_t pair_index = 0;
  fast_uint_t sum = 0;
  fast_uint_t symbol = 0;
  fast_uint_t second_symbol = 0;
  for (fastbit_index = 0, pair_index = 0, sum = 1, symbol = 0;
       symbol < ALPHABET_SIZE; ++symbol) {
    if (symbol == lastc) {
      sum += 1;
    }

    for (second_symbol = 0; second_symbol < ALPHABET_SIZE;
         ++second_symbol, ++pair_index) {
      fast_uint_t prev = sum;
      sum += bucket2[pair_index];
      bucket2[pair_index] = (sa_uint_t)prev;
      if (prev != sum) {
        for (; fastbit_index <= ((sum - 1) >> shift); ++fastbit_index) {
          fastbits[fastbit_index] = (uint16_t)pair_index;
        }
      }
    }
  }
}

static void libsais_unbwt_calculate_biPSI(const uint8_t *RESTRICT text,
                                          sa_uint_t *RESTRICT permutation,
                                          LIBSAIS_UNBWT_BUCKETS bucket_buffers,
                                          fast_uint_t index,
                                          LIBSAIS_BLOCK_BOUNDS bounds) {
  fast_sint_t serial_block_start = bounds.start;
  fast_sint_t serial_block_end = bounds.end;

  sa_uint_t *RESTRICT bucket1 = bucket_buffers.bucket1;
  sa_uint_t *RESTRICT bucket2 = bucket_buffers.bucket2;

  {
    fast_sint_t scan_index = serial_block_start;
    fast_sint_t other_index = (fast_sint_t)index;
    if (serial_block_end < other_index) {
      other_index = serial_block_end;
    }
    for (; scan_index < other_index; ++scan_index) {
      fast_uint_t symbol = text[scan_index];
      fast_uint_t bucket_position = bucket1[symbol]++;
      fast_sint_t offset = (fast_sint_t)(index - bucket_position);

      if (offset != 0) {
        fast_uint_t pair_index =
            (((fast_uint_t)text[bucket_position +
                                ((fast_uint_t)0 - (fast_uint_t)(offset < 0))])
             << CHAR_BIT) +
            symbol;
        permutation[bucket2[pair_index]++] = (sa_uint_t)scan_index;
      }
    }
  }

  {
    fast_sint_t scan_index = (fast_sint_t)index;
    fast_sint_t other_index = serial_block_end;
    if (serial_block_start > scan_index) {
      scan_index = serial_block_start;
    }
    for (scan_index += 1; scan_index <= other_index; ++scan_index) {
      fast_uint_t symbol = text[scan_index - 1];
      fast_uint_t bucket_position = bucket1[symbol]++;
      fast_sint_t offset = (fast_sint_t)(index - bucket_position);

      if (offset != 0) {
        fast_uint_t pair_index =
            (((fast_uint_t)text[bucket_position +
                                ((fast_uint_t)0 - (fast_uint_t)(offset < 0))])
             << CHAR_BIT) +
            symbol;
        permutation[bucket2[pair_index]++] = (sa_uint_t)scan_index;
      }
    }
  }
}

static void libsais_unbwt_init_single(const uint8_t *RESTRICT text,
                                      sa_uint_t *RESTRICT permutation,
                                      sa_sint_t length,
                                      const sa_uint_t *RESTRICT sample_indices,
                                      sa_uint_t *RESTRICT bucket2,
                                      uint16_t *RESTRICT fastbits) {
  sa_uint_t bucket1[ALPHABET_SIZE];

  fast_uint_t index = sample_indices[0];
  fast_uint_t lastc = text[0];
  fast_uint_t shift = 0;
  while (((sa_uint_t)length >> shift) >
         ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
    shift++;
  }

  /* The primary LF row is not written by biPSI; initialize the full workspace
     so malformed or stale permutation rows cannot become valid-looking indices.
   */
  memset(permutation, 0, ((size_t)length + 1U) * sizeof(sa_uint_t));

  memset(bucket1, 0, ALPHABET_SIZE * sizeof(sa_uint_t));
  libsais_unbwt_compute_histogram(text, length, bucket1);

  memset(bucket2, 0, (size_t)ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t));
  libsais_unbwt_compute_bigram_histogram_single(text, bucket1, bucket2, index);

  permutation[bucket1[lastc]] = 0;
  libsais_unbwt_calculate_fastbits(bucket2, fastbits,
                                   (LIBSAIS_FASTBIT_PARAMETERS){
                                       .lastc = lastc,
                                       .shift = shift,
                                   });
  libsais_unbwt_calculate_biPSI(text, permutation,
                                (LIBSAIS_UNBWT_BUCKETS){
                                    .bucket1 = bucket1,
                                    .bucket2 = bucket2,
                                },
                                index,
                                (LIBSAIS_BLOCK_BOUNDS){
                                    .start = 0,
                                    .end = length,
                                });
}

typedef struct {
  const sa_uint_t *permutation;
  const sa_uint_t *bucket2;
  const uint16_t *fastbits;
  fast_uint_t shift;
  fast_uint_t block_stride;
} LIBSAIS_UNBWT_DECODE_PARAMS;

static void libsais_unbwt_decode_1(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
  }

  *i0 = p0;
}

static void libsais_unbwt_decode_2(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
  }

  *i0 = p0;
  *i1 = p1;
}

static void libsais_unbwt_decode_3(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
}

static void libsais_unbwt_decode_4(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t *i3,
                                   fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);
  uint16_t *RESTRICT U3 = (uint16_t *)(void *)(((uint8_t *)U2) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;
  fast_uint_t p3 = *i3;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
    uint16_t c3 = fastbits[p3 >> shift];
    if (bucket2[c3] <= p3) {
      do {
        c3++;
      } while (bucket2[c3] <= p3);
    }
    p3 = permutation[p3];
    U3[pair_index] = libsais_bswap16(c3);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
  *i3 = p3;
}

static void libsais_unbwt_decode_5(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t *i3,
                                   fast_uint_t *i4, fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);
  uint16_t *RESTRICT U3 = (uint16_t *)(void *)(((uint8_t *)U2) + block_stride);
  uint16_t *RESTRICT U4 = (uint16_t *)(void *)(((uint8_t *)U3) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;
  fast_uint_t p3 = *i3;
  fast_uint_t p4 = *i4;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
    uint16_t c3 = fastbits[p3 >> shift];
    if (bucket2[c3] <= p3) {
      do {
        c3++;
      } while (bucket2[c3] <= p3);
    }
    p3 = permutation[p3];
    U3[pair_index] = libsais_bswap16(c3);
    uint16_t c4 = fastbits[p4 >> shift];
    if (bucket2[c4] <= p4) {
      do {
        c4++;
      } while (bucket2[c4] <= p4);
    }
    p4 = permutation[p4];
    U4[pair_index] = libsais_bswap16(c4);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
  *i3 = p3;
  *i4 = p4;
}

static void libsais_unbwt_decode_6(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t *i3,
                                   fast_uint_t *i4, fast_uint_t *i5,
                                   fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);
  uint16_t *RESTRICT U3 = (uint16_t *)(void *)(((uint8_t *)U2) + block_stride);
  uint16_t *RESTRICT U4 = (uint16_t *)(void *)(((uint8_t *)U3) + block_stride);
  uint16_t *RESTRICT U5 = (uint16_t *)(void *)(((uint8_t *)U4) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;
  fast_uint_t p3 = *i3;
  fast_uint_t p4 = *i4;
  fast_uint_t p5 = *i5;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
    uint16_t c3 = fastbits[p3 >> shift];
    if (bucket2[c3] <= p3) {
      do {
        c3++;
      } while (bucket2[c3] <= p3);
    }
    p3 = permutation[p3];
    U3[pair_index] = libsais_bswap16(c3);
    uint16_t c4 = fastbits[p4 >> shift];
    if (bucket2[c4] <= p4) {
      do {
        c4++;
      } while (bucket2[c4] <= p4);
    }
    p4 = permutation[p4];
    U4[pair_index] = libsais_bswap16(c4);
    uint16_t c5 = fastbits[p5 >> shift];
    if (bucket2[c5] <= p5) {
      do {
        c5++;
      } while (bucket2[c5] <= p5);
    }
    p5 = permutation[p5];
    U5[pair_index] = libsais_bswap16(c5);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
  *i3 = p3;
  *i4 = p4;
  *i5 = p5;
}

static void libsais_unbwt_decode_7(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t *i3,
                                   fast_uint_t *i4, fast_uint_t *i5,
                                   fast_uint_t *i6, fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);
  uint16_t *RESTRICT U3 = (uint16_t *)(void *)(((uint8_t *)U2) + block_stride);
  uint16_t *RESTRICT U4 = (uint16_t *)(void *)(((uint8_t *)U3) + block_stride);
  uint16_t *RESTRICT U5 = (uint16_t *)(void *)(((uint8_t *)U4) + block_stride);
  uint16_t *RESTRICT U6 = (uint16_t *)(void *)(((uint8_t *)U5) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;
  fast_uint_t p3 = *i3;
  fast_uint_t p4 = *i4;
  fast_uint_t p5 = *i5;
  fast_uint_t p6 = *i6;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
    uint16_t c3 = fastbits[p3 >> shift];
    if (bucket2[c3] <= p3) {
      do {
        c3++;
      } while (bucket2[c3] <= p3);
    }
    p3 = permutation[p3];
    U3[pair_index] = libsais_bswap16(c3);
    uint16_t c4 = fastbits[p4 >> shift];
    if (bucket2[c4] <= p4) {
      do {
        c4++;
      } while (bucket2[c4] <= p4);
    }
    p4 = permutation[p4];
    U4[pair_index] = libsais_bswap16(c4);
    uint16_t c5 = fastbits[p5 >> shift];
    if (bucket2[c5] <= p5) {
      do {
        c5++;
      } while (bucket2[c5] <= p5);
    }
    p5 = permutation[p5];
    U5[pair_index] = libsais_bswap16(c5);
    uint16_t c6 = fastbits[p6 >> shift];
    if (bucket2[c6] <= p6) {
      do {
        c6++;
      } while (bucket2[c6] <= p6);
    }
    p6 = permutation[p6];
    U6[pair_index] = libsais_bswap16(c6);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
  *i3 = p3;
  *i4 = p4;
  *i5 = p5;
  *i6 = p6;
}

static void libsais_unbwt_decode_8(uint8_t *RESTRICT output_bytes,
                                   const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                   fast_uint_t *i0, fast_uint_t *i1,
                                   fast_uint_t *i2, fast_uint_t *i3,
                                   fast_uint_t *i4, fast_uint_t *i5,
                                   fast_uint_t *i6, fast_uint_t *i7,
                                   fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  fast_uint_t shift = params->shift;
  fast_uint_t block_stride = params->block_stride;

  uint16_t *RESTRICT U0 = (uint16_t *)(void *)output_bytes;
  uint16_t *RESTRICT U1 = (uint16_t *)(void *)(((uint8_t *)U0) + block_stride);
  uint16_t *RESTRICT U2 = (uint16_t *)(void *)(((uint8_t *)U1) + block_stride);
  uint16_t *RESTRICT U3 = (uint16_t *)(void *)(((uint8_t *)U2) + block_stride);
  uint16_t *RESTRICT U4 = (uint16_t *)(void *)(((uint8_t *)U3) + block_stride);
  uint16_t *RESTRICT U5 = (uint16_t *)(void *)(((uint8_t *)U4) + block_stride);
  uint16_t *RESTRICT U6 = (uint16_t *)(void *)(((uint8_t *)U5) + block_stride);
  uint16_t *RESTRICT U7 = (uint16_t *)(void *)(((uint8_t *)U6) + block_stride);

  fast_uint_t pair_index = 0;
  fast_uint_t p0 = *i0;
  fast_uint_t p1 = *i1;
  fast_uint_t p2 = *i2;
  fast_uint_t p3 = *i3;
  fast_uint_t p4 = *i4;
  fast_uint_t p5 = *i5;
  fast_uint_t p6 = *i6;
  fast_uint_t p7 = *i7;

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
    uint16_t c0 = fastbits[p0 >> shift];
    if (bucket2[c0] <= p0) {
      do {
        c0++;
      } while (bucket2[c0] <= p0);
    }
    p0 = permutation[p0];
    U0[pair_index] = libsais_bswap16(c0);
    uint16_t c1 = fastbits[p1 >> shift];
    if (bucket2[c1] <= p1) {
      do {
        c1++;
      } while (bucket2[c1] <= p1);
    }
    p1 = permutation[p1];
    U1[pair_index] = libsais_bswap16(c1);
    uint16_t c2 = fastbits[p2 >> shift];
    if (bucket2[c2] <= p2) {
      do {
        c2++;
      } while (bucket2[c2] <= p2);
    }
    p2 = permutation[p2];
    U2[pair_index] = libsais_bswap16(c2);
    uint16_t c3 = fastbits[p3 >> shift];
    if (bucket2[c3] <= p3) {
      do {
        c3++;
      } while (bucket2[c3] <= p3);
    }
    p3 = permutation[p3];
    U3[pair_index] = libsais_bswap16(c3);
    uint16_t c4 = fastbits[p4 >> shift];
    if (bucket2[c4] <= p4) {
      do {
        c4++;
      } while (bucket2[c4] <= p4);
    }
    p4 = permutation[p4];
    U4[pair_index] = libsais_bswap16(c4);
    uint16_t c5 = fastbits[p5 >> shift];
    if (bucket2[c5] <= p5) {
      do {
        c5++;
      } while (bucket2[c5] <= p5);
    }
    p5 = permutation[p5];
    U5[pair_index] = libsais_bswap16(c5);
    uint16_t c6 = fastbits[p6 >> shift];
    if (bucket2[c6] <= p6) {
      do {
        c6++;
      } while (bucket2[c6] <= p6);
    }
    p6 = permutation[p6];
    U6[pair_index] = libsais_bswap16(c6);
    uint16_t c7 = fastbits[p7 >> shift];
    if (bucket2[c7] <= p7) {
      do {
        c7++;
      } while (bucket2[c7] <= p7);
    }
    p7 = permutation[p7];
    U7[pair_index] = libsais_bswap16(c7);
  }

  *i0 = p0;
  *i1 = p1;
  *i2 = p2;
  *i3 = p3;
  *i4 = p4;
  *i5 = p5;
  *i6 = p6;
  *i7 = p7;
}

typedef struct {
  sa_sint_t length;
  sa_sint_t sample_rate;
  const sa_uint_t *samples;
  const sa_uint_t *bucket2;
  const uint16_t *fastbits;
  fast_sint_t blocks;
  fast_uint_t remainder;
} LIBSAIS_UNBWT_DECODE_RANGE;

enum { UNBWT_SPECIALIZED_MAX_CHAINS = 8, UNBWT_MAX_CHAINS = 16 };

#if defined(__GNUC__) || defined(__clang__)
#define LIBSAIS_FORCE_INLINE static inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#define LIBSAIS_FORCE_INLINE static __forceinline
#else
#define LIBSAIS_FORCE_INLINE static inline
#endif

/*
 * Decodes `chains` interleaved blocks at once. Every chain step is a
 * dependent chain of cache misses, so the more independent chains are in
 * flight the better the misses overlap; a block count between 9 and 16 used
 * to be split into an 8-way pass followed by a narrower one. `chains` is a
 * compile-time constant at every call site, so the inner loop fully unrolls.
 */
LIBSAIS_FORCE_INLINE void
libsais_unbwt_decode_chains(uint8_t *RESTRICT output_bytes,
                            const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                            fast_uint_t *RESTRICT chain_state,
                            const fast_uint_t chains, fast_uint_t pair_count) {
  const sa_uint_t *RESTRICT permutation = params->permutation;
  const sa_uint_t *RESTRICT bucket2 = params->bucket2;
  const uint16_t *RESTRICT fastbits = params->fastbits;
  const fast_uint_t shift = params->shift;
  const fast_uint_t block_stride = params->block_stride;

  fast_uint_t position[UNBWT_MAX_CHAINS];
  uint16_t *RESTRICT out_chain[UNBWT_MAX_CHAINS];
  fast_uint_t chain = 0;
  fast_uint_t pair_index = 0;

  for (chain = 0; chain < chains; ++chain) {
    position[chain] = chain_state[chain];
    out_chain[chain] =
        (uint16_t *)(void *)(output_bytes + (chain * block_stride));
  }

  for (pair_index = 0; pair_index != pair_count; ++pair_index) {
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC unroll 16
#endif
    for (chain = 0; chain < chains; ++chain) {
      fast_uint_t chain_position = position[chain];
      uint16_t symbol_pair = fastbits[chain_position >> shift];
      if (bucket2[symbol_pair] <= chain_position) {
        do {
          symbol_pair++;
        } while (bucket2[symbol_pair] <= chain_position);
      }
      position[chain] = permutation[chain_position];
      out_chain[chain][pair_index] = libsais_bswap16(symbol_pair);
    }
  }

  for (chain = 0; chain < chains; ++chain) {
    chain_state[chain] = position[chain];
  }
}

#define LIBSAIS_UNBWT_DECODE_CASE(count)                                       \
  case count:                                                                  \
    libsais_unbwt_decode_chains(output_bytes, params, chain_state, count,      \
                                pair_count);                                   \
    break

static void libsais_unbwt_decode_many(uint8_t *RESTRICT output_bytes,
                                      const LIBSAIS_UNBWT_DECODE_PARAMS *params,
                                      fast_uint_t *RESTRICT chain_state,
                                      const fast_uint_t chains,
                                      fast_uint_t pair_count) {
  switch (chains) {
    LIBSAIS_UNBWT_DECODE_CASE(1);
    LIBSAIS_UNBWT_DECODE_CASE(2);
    LIBSAIS_UNBWT_DECODE_CASE(3);
    LIBSAIS_UNBWT_DECODE_CASE(4);
    LIBSAIS_UNBWT_DECODE_CASE(5);
    LIBSAIS_UNBWT_DECODE_CASE(6);
    LIBSAIS_UNBWT_DECODE_CASE(7);
    LIBSAIS_UNBWT_DECODE_CASE(8);
    LIBSAIS_UNBWT_DECODE_CASE(9);
    LIBSAIS_UNBWT_DECODE_CASE(10);
    LIBSAIS_UNBWT_DECODE_CASE(11);
    LIBSAIS_UNBWT_DECODE_CASE(12);
    LIBSAIS_UNBWT_DECODE_CASE(13);
    LIBSAIS_UNBWT_DECODE_CASE(14);
    LIBSAIS_UNBWT_DECODE_CASE(15);
    LIBSAIS_UNBWT_DECODE_CASE(16);
  default:
    break;
  }
}

#undef LIBSAIS_UNBWT_DECODE_CASE

static void libsais_unbwt_decode(uint8_t *RESTRICT output,
                                 const sa_uint_t *RESTRICT permutation,
                                 const LIBSAIS_UNBWT_DECODE_RANGE *range) {
  sa_sint_t length = range->length;
  sa_sint_t sample_rate = range->sample_rate;
  const sa_uint_t *RESTRICT samples = range->samples;
  const sa_uint_t *RESTRICT bucket2 = range->bucket2;
  const uint16_t *RESTRICT fastbits = range->fastbits;
  fast_sint_t blocks = range->blocks;
  fast_uint_t remainder = range->remainder;
  fast_uint_t shift = 0;
  while (((sa_uint_t)length >> shift) >
         ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
    shift++;
  }
  const LIBSAIS_UNBWT_DECODE_PARAMS params = {
      permutation, bucket2, fastbits, shift, (fast_uint_t)sample_rate,
  };
  fast_uint_t offset = 0;
  fast_uint_t chain_state[UNBWT_MAX_CHAINS];
  fast_sint_t chain = 0;

  while (blocks > UNBWT_MAX_CHAINS) {
    for (chain = 0; chain < UNBWT_MAX_CHAINS; ++chain) {
      chain_state[chain] = samples[chain];
    }
    libsais_unbwt_decode_many(output + offset, &params, chain_state,
                              UNBWT_MAX_CHAINS, (fast_uint_t)sample_rate >> 1U);
    samples += UNBWT_MAX_CHAINS;
    blocks -= UNBWT_MAX_CHAINS;
    offset += UNBWT_MAX_CHAINS * (fast_uint_t)sample_rate;
  }

  if (blocks > UNBWT_SPECIALIZED_MAX_CHAINS) {
    for (chain = 0; chain < blocks; ++chain) {
      chain_state[chain] = samples[chain];
    }
    libsais_unbwt_decode_many(output + offset, &params, chain_state,
                              (fast_uint_t)blocks, remainder >> 1U);
    libsais_unbwt_decode_many(output + offset + (2 * (remainder >> 1U)),
                              &params, chain_state, (fast_uint_t)blocks - 1U,
                              ((fast_uint_t)sample_rate >> 1U) -
                                  (remainder >> 1U));
    return;
  }
  if (blocks == 1) {
    fast_uint_t i0 = samples[0];
    libsais_unbwt_decode_1(output + offset, &params, &i0, remainder >> 1U);
  } else if (blocks == 2) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    libsais_unbwt_decode_2(output + offset, &params, &i0, &i1, remainder >> 1U);
    libsais_unbwt_decode_1(
        output + offset + (2 * (remainder >> 1U)), &params, &i0,
        ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  } else if (blocks == 3) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    libsais_unbwt_decode_3(output + offset, &params, &i0, &i1, &i2,
                           remainder >> 1U);
    libsais_unbwt_decode_2(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1,
        ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  } else if (blocks == 4) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    libsais_unbwt_decode_4(output + offset, &params, &i0, &i1, &i2, &i3,
                           remainder >> 1U);
    libsais_unbwt_decode_3(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1, &i2,
        ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
  } else if (blocks == 5) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    fast_uint_t i4 = samples[4];
    libsais_unbwt_decode_5(output + offset, &params, &i0, &i1, &i2, &i3, &i4,
                           remainder >> 1U);
    libsais_unbwt_decode_4(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1, &i2, &i3,
        ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  } else if (blocks == 6) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    fast_uint_t i4 = samples[4];
    fast_uint_t i5 = samples[5];
    libsais_unbwt_decode_6(output + offset, &params, &i0, &i1, &i2, &i3, &i4,
                           &i5, remainder >> 1U);
    libsais_unbwt_decode_5(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1, &i2, &i3,
        &i4, ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  } else if (blocks == 7) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    fast_uint_t i4 = samples[4];
    fast_uint_t i5 = samples[5];
    fast_uint_t i6 = samples[6];
    libsais_unbwt_decode_7(output + offset, &params, &i0, &i1, &i2, &i3, &i4,
                           &i5, &i6, remainder >> 1U);
    libsais_unbwt_decode_6(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1, &i2, &i3,
        &i4, &i5, ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  } else {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    fast_uint_t i4 = samples[4];
    fast_uint_t i5 = samples[5];
    fast_uint_t i6 = samples[6];
    fast_uint_t i7 = samples[7];
    libsais_unbwt_decode_8(output + offset, &params, &i0, &i1, &i2, &i3, &i4,
                           &i5, &i6, &i7, remainder >> 1U);
    libsais_unbwt_decode_7(
        output + offset + (2 * (remainder >> 1U)), &params, &i0, &i1, &i2, &i3,
        &i4, &i5, &i6, ((fast_uint_t)sample_rate >> 1U) - (remainder >> 1U));
  }
  // NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
}

static void libsais_unbwt_decode_serial(const uint8_t *RESTRICT text,
                                        uint8_t *RESTRICT output,
                                        const sa_uint_t *RESTRICT permutation,
                                        sa_sint_t length, sa_sint_t sample_rate,
                                        const sa_uint_t *RESTRICT samples,
                                        const sa_uint_t *RESTRICT bucket2,
                                        const uint16_t *RESTRICT fastbits) {
  fast_uint_t lastc = text[0];
  if (sample_rate >= length) {
    fast_uint_t shift = 0;
    while (((sa_uint_t)length >> shift) >
           ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
      shift++;
    }
    const LIBSAIS_UNBWT_DECODE_PARAMS params = {
        permutation, bucket2, fastbits, shift, 0,
    };
    fast_uint_t index = samples[0];
    libsais_unbwt_decode_1(output, &params, &index, (fast_uint_t)length >> 1U);
    output[length - 1] = (uint8_t)lastc;
    return;
  }
  fast_sint_t blocks =
      1 + (((fast_sint_t)length - 1) / (fast_sint_t)sample_rate);
  fast_uint_t remainder = (fast_uint_t)length - ((fast_uint_t)sample_rate *
                                                 ((fast_uint_t)blocks - 1));

  const LIBSAIS_UNBWT_DECODE_RANGE range = {
      .length = length,
      .sample_rate = sample_rate,
      .samples = samples,
      .bucket2 = bucket2,
      .fastbits = fastbits,
      .blocks = blocks,
      .remainder = remainder,
  };
  libsais_unbwt_decode(output, permutation, &range);

  output[length - 1] = (uint8_t)lastc;
}

static sa_sint_t
libsais_unbwt_core(const uint8_t *RESTRICT text, uint8_t *RESTRICT output,
                   sa_uint_t *RESTRICT permutation, sa_sint_t length,
                   sa_sint_t sample_rate, const sa_uint_t *RESTRICT samples,
                   sa_uint_t *RESTRICT bucket2, uint16_t *RESTRICT fastbits) {
  {
    libsais_unbwt_init_single(text, permutation, length, samples, bucket2,
                              fastbits);
  }

  libsais_unbwt_decode_serial(text, output, permutation, length, sample_rate,
                              samples, bucket2, fastbits);
  return 0;
}

static sa_sint_t libsais_unbwt_main(const uint8_t *text, uint8_t *output,
                                    sa_uint_t *permutation, sa_sint_t length,
                                    sa_sint_t sample_rate,
                                    const sa_uint_t *samples) {
  fast_uint_t shift = 0;
  while (((sa_uint_t)length >> shift) >
         ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
    shift++;
  }

  sa_uint_t *RESTRICT bucket2 = (sa_uint_t *)libsais_alloc_aligned(
      (size_t)ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t),
      LIBSAIS_ALLOCATION_ALIGNMENT);
  uint16_t *RESTRICT fastbits = (uint16_t *)libsais_alloc_aligned(
      ((size_t)1 + (size_t)((sa_uint_t)length >> shift)) * sizeof(uint16_t),
      LIBSAIS_ALLOCATION_ALIGNMENT);
  sa_sint_t index =
      bucket2 != NULL && fastbits != NULL
          ? libsais_unbwt_core(text, output, permutation, length, sample_rate,
                               samples, bucket2, fastbits)
          : -2;

  libsais_free_aligned(fastbits);
  libsais_free_aligned(bucket2);

  return index;
}

int32_t libsais_unbwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                      int32_t length, int32_t index) {
  return libsais_unbwt_aux(text, output, workspace, length, length, &index);
}

int32_t libsais_unbwt_aux(const uint8_t *text, uint8_t *output,
                          int32_t *workspace, int32_t length,
                          int32_t sample_rate, const int32_t *sample_indices) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) ||
      ((sample_rate != length) &&
       ((sample_rate < 2) ||
        (((sa_uint_t)sample_rate & ((sa_uint_t)sample_rate - 1U)) != 0))) ||
      (sample_indices == NULL)) {
    return -1;
  }
  if (length <= 1) {
    if (sample_indices[0] != length) {
      return -1;
    }
    if (length == 1) {
      output[0] = text[0];
    }
    return 0;
  }

  if (sample_rate >= length) {
    if (sample_indices[0] <= 0 || sample_indices[0] > length) {
      return -1;
    }
  } else {
    for (fast_sint_t offset = 0; offset <= (length - 1) / sample_rate;
         ++offset) {
      if (sample_indices[offset] <= 0 || sample_indices[offset] > length) {
        return -1;
      }
    }
  }

  return libsais_unbwt_main(text, output, (sa_uint_t *)workspace, length,
                            sample_rate, (const sa_uint_t *)sample_indices);
}
