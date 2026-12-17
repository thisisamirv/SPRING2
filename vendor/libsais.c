// vendor compression/C code â€” rewrite would break hot paths / ABI
/* The LICENSE reference below refers to LICENSE_libsais. */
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

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#include <vcruntime.h>
#endif

/* SPRING2: public API limited to BWT/unbwt (SA/GSA/int/ctx wrappers removed).
 */
#include "libsais.h"
#define LIBBSC_INTERNAL
#include "libbsc.h"
#undef LIBBSC_INTERNAL

#undef INLINE
#undef RESTRICT
#undef ALPHABET_SIZE

#ifdef LIBSAIS_OPENMP
#include <omp.h>
#if defined(_OPENMP) && (_OPENMP >= 202011)
#define LIBSAIS_OMP_MASTER _Pragma("omp masked")
#else
#define LIBSAIS_OMP_MASTER _Pragma("omp master")
#endif
#else
#define LIBSAIS_OMP_MASTER
#define UNUSED(_x) (void)(_x)
#endif

typedef int32_t sa_sint_t;
typedef uint32_t sa_uint_t;
typedef ptrdiff_t fast_sint_t;
typedef size_t fast_uint_t;

typedef struct {
  sa_sint_t span_length;
  sa_sint_t threads;
} LIBSAIS_PARALLEL_SPAN;

typedef struct {
  sa_sint_t length;
  fast_sint_t suffix_cursor;
} LIBSAIS_GATHER_RANGE;

typedef struct {
  sa_sint_t *buckets;
  sa_sint_t *freq;
} LIBSAIS_BUCKET_FREQUENCIES;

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
  sa_sint_t flags;
  sa_sint_t sample_rate;
} LIBSAIS_BWT_SAMPLING;

typedef struct {
  sa_sint_t *text;
  sa_sint_t *SA;
} LIBSAIS_TEXT_SUFFIX_BUFFERS;

typedef struct {
  sa_sint_t suffix_count;
  sa_sint_t unique_count;
} LIBSAIS_SUFFIX_COUNTS;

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
  sa_sint_t flags;
} LIBSAIS_SUFFIX_OPTIONS;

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

static inline fast_sint_t libsais_fast_round_down_16(fast_sint_t value) {
  return (fast_sint_t)((fast_uint_t)value & ~(fast_uint_t)15U);
}

#define SAINT_MAX INT32_MAX
#define SAINT_MIN INT32_MIN

#define ALPHABET_SIZE (1U << (unsigned)CHAR_BIT)

enum {
  SAINT_BIT = 32,
  UNBWT_FASTBITS = 17,
  LIBSAIS_LOCAL_BUFFER_SIZE = 2000,
  LIBSAIS_PER_THREAD_CACHE_SIZE = 24576,
  LIBSAIS_RECURSION_BUCKET_FACTOR = 8192,
  LIBSAIS_CACHE_LINE_SIZE = 64,
  LIBSAIS_PARALLEL_UNBWT_THRESHOLD = 262144,
  LIBSAIS_FLAGS_NONE = 0,
  LIBSAIS_FLAGS_BWT = 1,
  LIBSAIS_FLAGS_GSA = 2,
};

#define SUFFIX_GROUP_BIT (SAINT_BIT - 1)
#define SUFFIX_GROUP_MARKER                                                    \
  ((sa_sint_t)(UINT32_C(1) << (unsigned)(SUFFIX_GROUP_BIT - 1)))

#define BUCKETS_INDEX2(_c, _s)                                                 \
  ((fast_sint_t)(((fast_uint_t)(_c) << 1U) + (fast_uint_t)(_s)))
#define BUCKETS_INDEX4(_c, _s)                                                 \
  ((fast_sint_t)(((fast_uint_t)(_c) << 2U) + (fast_uint_t)(_s)))

typedef struct LIBSAIS_THREAD_CACHE {
  sa_sint_t symbol;
  sa_sint_t index;
} LIBSAIS_THREAD_CACHE;

typedef union LIBSAIS_THREAD_STATE {
  struct {
    fast_sint_t position;
    fast_sint_t count;

    fast_sint_t m;
    fast_sint_t last_lms_suffix;

    sa_sint_t *buckets;
    LIBSAIS_THREAD_CACHE *cache;
  } state;

  uint8_t padding[64];
} LIBSAIS_THREAD_STATE;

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

static LIBSAIS_THREAD_STATE *libsais_alloc_thread_state(sa_sint_t threads) {
  LIBSAIS_THREAD_STATE *RESTRICT thread_state =
      (LIBSAIS_THREAD_STATE *)libsais_alloc_aligned(
          (size_t)threads * sizeof(LIBSAIS_THREAD_STATE), 4096);
  sa_sint_t *RESTRICT thread_buckets = (sa_sint_t *)libsais_alloc_aligned(
      (size_t)threads * 4 * ALPHABET_SIZE * sizeof(sa_sint_t), 4096);
  LIBSAIS_THREAD_CACHE *RESTRICT thread_cache =
      (LIBSAIS_THREAD_CACHE *)libsais_alloc_aligned(
          (size_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE *
              sizeof(LIBSAIS_THREAD_CACHE),
          4096);

  if (thread_state != NULL && thread_buckets != NULL && thread_cache != NULL) {
    fast_sint_t thread_index = 0;
    for (thread_index = 0; thread_index < threads; ++thread_index) {
      thread_state[thread_index].state.buckets = thread_buckets;
      thread_buckets += (size_t)4 * ALPHABET_SIZE;
      thread_state[thread_index].state.cache = thread_cache;
      thread_cache += LIBSAIS_PER_THREAD_CACHE_SIZE;
    }

    return thread_state;
  }

  libsais_free_aligned(thread_cache);
  libsais_free_aligned(thread_buckets);
  libsais_free_aligned(thread_state);
  return NULL;
}

static void libsais_free_thread_state(LIBSAIS_THREAD_STATE *thread_state) {
  if (thread_state != NULL) {
    libsais_free_aligned(thread_state[0].state.cache);
    libsais_free_aligned(thread_state[0].state.buckets);
    libsais_free_aligned(thread_state);
  }
}

#ifdef LIBSAIS_OPENMP

static sa_sint_t
libsais_count_negative_marked_suffixes(sa_sint_t *RESTRICT SA,
                                       fast_sint_t omp_block_start,
                                       fast_sint_t omp_block_size) {
  sa_sint_t count = 0;

  fast_sint_t i;
  for (i = omp_block_start; i < omp_block_start + omp_block_size; ++i) {
    count += (SA[i] < 0);
  }

  return count;
}

static sa_sint_t
libsais_count_zero_marked_suffixes(sa_sint_t *RESTRICT SA,
                                   fast_sint_t omp_block_start,
                                   fast_sint_t omp_block_size) {
  sa_sint_t count = 0;

  fast_sint_t i;
  for (i = omp_block_start; i < omp_block_start + omp_block_size; ++i) {
    count += (SA[i] == 0);
  }

  return count;
}

static void libsais_place_cached_suffixes(sa_sint_t *RESTRICT SA,
                                          LIBSAIS_THREAD_CACHE *RESTRICT cache,
                                          fast_sint_t omp_block_start,
                                          fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 3;
       i < j; i += 4) {
    libsais_prefetchr(&cache[i + (2 * prefetch_distance)]);

    libsais_prefetchw(&SA[cache[i + prefetch_distance + 0].symbol]);
    libsais_prefetchw(&SA[cache[i + prefetch_distance + 1].symbol]);
    libsais_prefetchw(&SA[cache[i + prefetch_distance + 2].symbol]);
    libsais_prefetchw(&SA[cache[i + prefetch_distance + 3].symbol]);

    SA[cache[i + 0].symbol] = cache[i + 0].index;
    SA[cache[i + 1].symbol] = cache[i + 1].index;
    SA[cache[i + 2].symbol] = cache[i + 2].index;
    SA[cache[i + 3].symbol] = cache[i + 3].index;
  }

  for (j += prefetch_distance + 3; i < j; i += 1) {
    SA[cache[i].symbol] = cache[i].index;
  }
}

static void libsais_compact_and_place_cached_suffixes(
    sa_sint_t *RESTRICT SA, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j, l;
  for (i = omp_block_start, j = omp_block_start + omp_block_size - 3,
      l = omp_block_start;
       i < j; i += 4) {
    libsais_prefetchw(&cache[i + prefetch_distance]);

    cache[l] = cache[i + 0];
    l += cache[l].symbol >= 0;
    cache[l] = cache[i + 1];
    l += cache[l].symbol >= 0;
    cache[l] = cache[i + 2];
    l += cache[l].symbol >= 0;
    cache[l] = cache[i + 3];
    l += cache[l].symbol >= 0;
  }

  for (j += 3; i < j; i += 1) {
    cache[l] = cache[i];
    l += cache[l].symbol >= 0;
  }

  libsais_place_cached_suffixes(SA, cache, omp_block_start,
                                l - omp_block_start);
}

static void libsais_accumulate_counts_s32_2(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s];
  }
}

static void libsais_accumulate_counts_s32_3(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s];
  }
}

static void libsais_accumulate_counts_s32_4(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s];
  }
}

static void libsais_accumulate_counts_s32_5(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  sa_sint_t *RESTRICT bucket04 = bucket03 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] =
        bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s] + bucket04[s];
  }
}

static void libsais_accumulate_counts_s32_6(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  sa_sint_t *RESTRICT bucket04 = bucket03 - bucket_stride;
  sa_sint_t *RESTRICT bucket05 = bucket04 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s] +
                  bucket04[s] + bucket05[s];
  }
}

static void libsais_accumulate_counts_s32_7(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  sa_sint_t *RESTRICT bucket04 = bucket03 - bucket_stride;
  sa_sint_t *RESTRICT bucket05 = bucket04 - bucket_stride;
  sa_sint_t *RESTRICT bucket06 = bucket05 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s] +
                  bucket04[s] + bucket05[s] + bucket06[s];
  }
}

static void libsais_accumulate_counts_s32_8(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  sa_sint_t *RESTRICT bucket04 = bucket03 - bucket_stride;
  sa_sint_t *RESTRICT bucket05 = bucket04 - bucket_stride;
  sa_sint_t *RESTRICT bucket06 = bucket05 - bucket_stride;
  sa_sint_t *RESTRICT bucket07 = bucket06 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s] +
                  bucket04[s] + bucket05[s] + bucket06[s] + bucket07[s];
  }
}

static void libsais_accumulate_counts_s32_9(sa_sint_t *RESTRICT bucket00,
                                            fast_sint_t bucket_size,
                                            fast_sint_t bucket_stride) {
  sa_sint_t *RESTRICT bucket01 = bucket00 - bucket_stride;
  sa_sint_t *RESTRICT bucket02 = bucket01 - bucket_stride;
  sa_sint_t *RESTRICT bucket03 = bucket02 - bucket_stride;
  sa_sint_t *RESTRICT bucket04 = bucket03 - bucket_stride;
  sa_sint_t *RESTRICT bucket05 = bucket04 - bucket_stride;
  sa_sint_t *RESTRICT bucket06 = bucket05 - bucket_stride;
  sa_sint_t *RESTRICT bucket07 = bucket06 - bucket_stride;
  sa_sint_t *RESTRICT bucket08 = bucket07 - bucket_stride;
  fast_sint_t s;
  for (s = 0; s < bucket_size; s += 1) {
    bucket00[s] = bucket00[s] + bucket01[s] + bucket02[s] + bucket03[s] +
                  bucket04[s] + bucket05[s] + bucket06[s] + bucket07[s] +
                  bucket08[s];
  }
}

static void libsais_accumulate_counts_s32(sa_sint_t *RESTRICT buckets,
                                          fast_sint_t bucket_size,
                                          fast_sint_t bucket_stride,
                                          fast_sint_t num_buckets) {
  while (num_buckets >= 9) {
    libsais_accumulate_counts_s32_9(buckets - (num_buckets - 9) * bucket_stride,
                                    bucket_size, bucket_stride);
    num_buckets -= 8;
  }

  switch (num_buckets) {
  case 1:
    break;
  case 2:
    libsais_accumulate_counts_s32_2(buckets, bucket_size, bucket_stride);
    break;
  case 3:
    libsais_accumulate_counts_s32_3(buckets, bucket_size, bucket_stride);
    break;
  case 4:
    libsais_accumulate_counts_s32_4(buckets, bucket_size, bucket_stride);
    break;
  case 5:
    libsais_accumulate_counts_s32_5(buckets, bucket_size, bucket_stride);
    break;
  case 6:
    libsais_accumulate_counts_s32_6(buckets, bucket_size, bucket_stride);
    break;
  case 7:
    libsais_accumulate_counts_s32_7(buckets, bucket_size, bucket_stride);
    break;
  case 8:
    libsais_accumulate_counts_s32_8(buckets, bucket_size, bucket_stride);
    break;
  default:
    break;
  }
}

#endif

static void libsais_flip_suffix_markers_omp(sa_sint_t *RESTRICT SA,
                                            LIBSAIS_PARALLEL_SPAN span) {
  sa_sint_t span_length = span.span_length;
  sa_sint_t threads = span.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  span_length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(span_length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : span_length - omp_block_start;

    fast_sint_t index = 0;
    for (index = omp_block_start; index < omp_block_start + omp_block_size;
         ++index) {
      SA[index] = (sa_sint_t)((sa_uint_t)SA[index] ^ (sa_uint_t)SAINT_MIN);
    }
  }
}

static void libsais_gather_lms_suffixes_8u(const uint8_t *RESTRICT text,
                                           sa_sint_t *RESTRICT SA,
                                           LIBSAIS_GATHER_RANGE gather,
                                           LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t length = gather.length;
  fast_sint_t suffix_cursor = gather.suffix_cursor;

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  if (omp_block_size > 0) {
    const fast_sint_t prefetch_distance = 256;

    fast_sint_t index = 0;
    fast_sint_t other_index = omp_block_start + omp_block_size;
    fast_sint_t c0 = text[omp_block_start + omp_block_size - 1];
    fast_sint_t c1 = -1;

    while (other_index < length && (c1 = text[other_index]) == c0) {
      ++other_index;
    }

    fast_uint_t f0 = c0 >= c1;
    fast_uint_t f1 = 0;

    for (index = omp_block_start + omp_block_size - 2,
        other_index = omp_block_start + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= 3; index >= other_index; index -= 1) {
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

static void libsais_gather_lms_suffixes_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = parallel_range.length;
  sa_sint_t threads = parallel_range.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && length >= 65536 && omp_get_dynamic() == 0)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : length - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_gather_lms_suffixes_8u(
          text, SA,
          (LIBSAIS_GATHER_RANGE){
              .length = length,
              .suffix_cursor = (fast_sint_t)length - 1,
          },
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#ifdef LIBSAIS_OPENMP
    else {
      fast_sint_t t, m = 0;
      for (t = omp_num_threads - 1; t > omp_thread_num; --t) {
        m += thread_state[t].state.m;
      }

      libsais_gather_lms_suffixes_8u(
          text, SA,
          (LIBSAIS_GATHER_RANGE){
              .length = length,
              .suffix_cursor = (fast_sint_t)length - 1 - m,
          },
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });

#pragma omp barrier

      if (thread_state[omp_thread_num].state.m > 0) {
        SA[(fast_sint_t)length - 1 - m] =
            (sa_sint_t)thread_state[omp_thread_num].state.last_lms_suffix;
      }
    }
#endif
  }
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

  for (; index >= 3; index -= 4) {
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

  for (; index >= 3; index -= 4) {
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

#ifdef LIBSAIS_OPENMP

static void libsais_count_lms_suffixes_32s_4k(const sa_sint_t *RESTRICT T,
                                              sa_sint_t n, sa_sint_t k,
                                              sa_sint_t *RESTRICT buckets) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, 4 * (size_t)k * sizeof(sa_sint_t));

  sa_sint_t i = n - 2;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = T[n - 1];
  fast_sint_t c1 = 0;

  for (; i >= prefetch_distance + 3; i -= 4) {
    libsais_prefetchr(&T[i - (2 * prefetch_distance)]);

    libsais_prefetchw(
        &buckets[BUCKETS_INDEX4(T[i - prefetch_distance - 0], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX4(T[i - prefetch_distance - 1], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX4(T[i - prefetch_distance - 2], 0)]);
    libsais_prefetchw(
        &buckets[BUCKETS_INDEX4(T[i - prefetch_distance - 3], 0)]);

    c1 = T[i - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)(f0)));
    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

    c0 = T[i - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;

    c1 = T[i - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)(f0)));
    buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0 + f1)]++;

    c0 = T[i - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
  }

  for (; i >= 0; i -= 1) {
    c1 = c0;
    c0 = T[i];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    buckets[BUCKETS_INDEX4((fast_uint_t)c1, f1 + f1 + f0)]++;
  }

  buckets[BUCKETS_INDEX4((fast_uint_t)c0, f0 + f0)]++;
}

#endif

static void libsais_count_lms_suffixes_32s_2k(const sa_sint_t *RESTRICT text,
                                              LIBSAIS_TEXT_GEOMETRY geometry,
                                              sa_sint_t *RESTRICT buckets) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  sa_sint_t index = length - 2;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = text[length - 1];
  fast_sint_t c1 = 0;

  for (; index >= prefetch_distance + 3; index -= 4) {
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

#ifdef LIBSAIS_OPENMP

static void
libsais_count_compacted_lms_suffixes_32s_2k(const sa_sint_t *RESTRICT T,
                                            sa_sint_t n, sa_sint_t k,
                                            sa_sint_t *RESTRICT buckets) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, 2 * (size_t)k * sizeof(sa_sint_t));

  sa_sint_t i = n - 2;
  fast_uint_t f0 = 1;
  fast_uint_t f1 = 0;
  fast_sint_t c0 = T[n - 1];
  fast_sint_t c1 = 0;

  for (; i >= prefetch_distance + 3; i -= 4) {
    libsais_prefetchr(&T[i - (2 * prefetch_distance)]);

    libsais_prefetchw(&buckets[BUCKETS_INDEX2(
        libsais_sa_and(T[i - prefetch_distance - 0], SAINT_MAX), 0)]);
    libsais_prefetchw(&buckets[BUCKETS_INDEX2(
        libsais_sa_and(T[i - prefetch_distance - 1], SAINT_MAX), 0)]);
    libsais_prefetchw(&buckets[BUCKETS_INDEX2(
        libsais_sa_and(T[i - prefetch_distance - 2], SAINT_MAX), 0)]);
    libsais_prefetchw(&buckets[BUCKETS_INDEX2(
        libsais_sa_and(T[i - prefetch_distance - 3], SAINT_MAX), 0)]);

    c1 = T[i - 0];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)(f0)));
    c0 = libsais_sa_and(c0, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

    c0 = T[i - 1];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    c1 = libsais_sa_and(c1, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;

    c1 = T[i - 2];
    f1 = (fast_uint_t)(c1 > (c0 - (fast_sint_t)(f0)));
    c0 = libsais_sa_and(c0, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c0, (f1 & ~f0))]++;

    c0 = T[i - 3];
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    c1 = libsais_sa_and(c1, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
  }

  for (; i >= 0; i -= 1) {
    c1 = c0;
    c0 = T[i];
    f1 = f0;
    f0 = (fast_uint_t)(c0 > (c1 - (fast_sint_t)(f1)));
    c1 = libsais_sa_and(c1, SAINT_MAX);
    buckets[BUCKETS_INDEX2((fast_uint_t)c1, (f0 & ~f1))]++;
  }

  c0 = libsais_sa_and(c0, SAINT_MAX);
  buckets[BUCKETS_INDEX2((fast_uint_t)c0, 0)]++;
}

#endif

static sa_sint_t libsais_count_and_gather_lms_suffixes_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  memset(buckets, 0, (size_t)4 * ALPHABET_SIZE * sizeof(sa_sint_t));

  fast_sint_t suffix_position = omp_block_start + omp_block_size - 1;

  if (omp_block_size > 0) {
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

    for (index = suffix_position - 1, other_index = omp_block_start + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= 3; index >= other_index; index -= 1) {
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

  return (sa_sint_t)(omp_block_start + omp_block_size - 1 - suffix_position);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && length >= 65536 && omp_get_dynamic() == 0)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : length - omp_block_start;

    if (omp_num_threads == 1) {
      suffix_count = libsais_count_and_gather_lms_suffixes_8u(
          text, SA, length, buckets, omp_block_start, omp_block_size);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.position =
            omp_block_start + omp_block_size;
        thread_state[omp_thread_num].state.m =
            libsais_count_and_gather_lms_suffixes_8u(
                text, SA, length, thread_state[omp_thread_num].state.buckets,
                omp_block_start, omp_block_size);

        if (thread_state[omp_thread_num].state.m > 0) {
          thread_state[omp_thread_num].state.last_lms_suffix =
              SA[thread_state[omp_thread_num].state.position - 1];
        }
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        memset(buckets, 0, (size_t)4 * ALPHABET_SIZE * sizeof(sa_sint_t));

        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          suffix_count += (sa_sint_t)thread_state[t].state.m;

          if (t != omp_num_threads - 1 && thread_state[t].state.m > 0) {
            memcpy(
                &SA[length - suffix_count],
                &SA[thread_state[t].state.position - thread_state[t].state.m],
                (size_t)thread_state[t].state.m * sizeof(sa_sint_t));
          }

          {
            sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
            fast_sint_t s;
            for (s = 0; s < 4 * ALPHABET_SIZE; s += 1) {
              sa_sint_t A = buckets[s], B = temp_bucket[s];
              buckets[s] = A + B;
              temp_bucket[s] = A;
            }
          }
        }
      }
    }
#endif
  }

  return suffix_count;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 4 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = omp_block_start + omp_block_size - 1;

  if (omp_block_size > 0) {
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
        other_index = omp_block_start + prefetch_distance + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= prefetch_distance + 3; index >= other_index;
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

  return (sa_sint_t)(omp_block_start + omp_block_size - 1 - suffix_position);
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = omp_block_start + omp_block_size - 1;

  if (omp_block_size > 0) {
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
        other_index = omp_block_start + prefetch_distance + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= prefetch_distance + 3; index >= other_index;
         index -= 1) {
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

  return (sa_sint_t)(omp_block_start + omp_block_size - 1 - suffix_position);
}

static sa_sint_t libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  fast_sint_t suffix_position = omp_block_start + omp_block_size - 1;

  if (omp_block_size > 0) {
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
        other_index = omp_block_start + prefetch_distance + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= prefetch_distance + 3; index >= other_index;
         index -= 1) {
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

  return (sa_sint_t)(omp_block_start + omp_block_size - 1 - suffix_position);
}

#ifdef LIBSAIS_OPENMP

static fast_sint_t libsais_get_bucket_stride(fast_sint_t free_space,
                                             fast_sint_t bucket_size,
                                             fast_sint_t num_buckets) {
  fast_sint_t bucket_size_1024 = (bucket_size + 1023) & (-1024);
  if (free_space / (num_buckets - 1) >= bucket_size_1024) {
    return bucket_size_1024;
  }
  fast_sint_t bucket_size_16 = (bucket_size + 15) & (-16);
  if (free_space / (num_buckets - 1) >= bucket_size_16) {
    return bucket_size_16;
  }

  return bucket_size;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k_fs_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t n,
    sa_sint_t k, sa_sint_t *RESTRICT buckets, sa_sint_t local_buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t m = 0;

#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 && n >= 65536)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(local_buckets);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(n / omp_num_threads) & ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : n - omp_block_start;

    if (omp_num_threads == 1) {
      m = libsais_count_and_gather_lms_suffixes_32s_4k(T, SA,
                                                       (LIBSAIS_TEXT_GEOMETRY){
                                                           .length = n,
                                                           .alphabet_size = k,
                                                       },
                                                       buckets, omp_block_start,
                                                       omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      fast_sint_t bucket_size = 4 * (fast_sint_t)k;
      fast_sint_t free_space =
          local_buckets ? LIBSAIS_LOCAL_BUFFER_SIZE : (buckets - &SA[n]);
      fast_sint_t bucket_stride =
          libsais_get_bucket_stride(free_space, bucket_size, omp_num_threads);

      {
        thread_state[omp_thread_num].state.position =
            omp_block_start + omp_block_size;
        thread_state[omp_thread_num].state.count =
            libsais_count_and_gather_lms_suffixes_32s_4k(
                T, SA,
                (LIBSAIS_TEXT_GEOMETRY){
                    .length = n,
                    .alphabet_size = k,
                },
                buckets - (omp_thread_num * bucket_stride), omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      if (omp_thread_num == omp_num_threads - 1) {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          m += (sa_sint_t)thread_state[t].state.count;

          if (t != omp_num_threads - 1 && thread_state[t].state.count > 0) {
            memcpy(&SA[n - m],
                   &SA[thread_state[t].state.position -
                       thread_state[t].state.count],
                   (size_t)thread_state[t].state.count * sizeof(sa_sint_t));
          }
        }
      } else {
        omp_num_threads = omp_num_threads - 1;
        omp_block_stride = (bucket_size / omp_num_threads) & (-16);
        omp_block_start = omp_thread_num * omp_block_stride;
        omp_block_size = omp_thread_num < omp_num_threads - 1
                             ? omp_block_stride
                             : bucket_size - omp_block_start;

        libsais_accumulate_counts_s32(buckets + omp_block_start, omp_block_size,
                                      bucket_stride, omp_num_threads + 1);
      }
    }
#endif
  }

  return m;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k_fs_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t n,
    sa_sint_t k, sa_sint_t *RESTRICT buckets, sa_sint_t local_buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t m = 0;

#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 && n >= 65536)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(local_buckets);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(n / omp_num_threads) & ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : n - omp_block_start;

    if (omp_num_threads == 1) {
      m = libsais_count_and_gather_lms_suffixes_32s_2k(T, SA,
                                                       (LIBSAIS_TEXT_GEOMETRY){
                                                           .length = n,
                                                           .alphabet_size = k,
                                                       },
                                                       buckets, omp_block_start,
                                                       omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      fast_sint_t bucket_size = 2 * (fast_sint_t)k;
      fast_sint_t free_space =
          local_buckets ? LIBSAIS_LOCAL_BUFFER_SIZE : (buckets - &SA[n]);
      fast_sint_t bucket_stride =
          libsais_get_bucket_stride(free_space, bucket_size, omp_num_threads);

      {
        thread_state[omp_thread_num].state.position =
            omp_block_start + omp_block_size;
        thread_state[omp_thread_num].state.count =
            libsais_count_and_gather_lms_suffixes_32s_2k(
                T, SA,
                (LIBSAIS_TEXT_GEOMETRY){
                    .length = n,
                    .alphabet_size = k,
                },
                buckets - (omp_thread_num * bucket_stride), omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      if (omp_thread_num == omp_num_threads - 1) {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          m += (sa_sint_t)thread_state[t].state.count;

          if (t != omp_num_threads - 1 && thread_state[t].state.count > 0) {
            memcpy(&SA[n - m],
                   &SA[thread_state[t].state.position -
                       thread_state[t].state.count],
                   (size_t)thread_state[t].state.count * sizeof(sa_sint_t));
          }
        }
      } else {
        omp_num_threads = omp_num_threads - 1;
        omp_block_stride = (bucket_size / omp_num_threads) & (-16);
        omp_block_start = omp_thread_num * omp_block_stride;
        omp_block_size = omp_thread_num < omp_num_threads - 1
                             ? omp_block_stride
                             : bucket_size - omp_block_start;

        libsais_accumulate_counts_s32(buckets + omp_block_start, omp_block_size,
                                      bucket_stride, omp_num_threads + 1);
      }
    }
#endif
  }

  return m;
}

static void libsais_count_and_gather_compacted_lms_suffixes_32s_2k_fs_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t n,
    sa_sint_t k, sa_sint_t *RESTRICT buckets, sa_sint_t local_buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 && n >= 65536)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(local_buckets);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(n / omp_num_threads) & ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : n - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
          T, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = n,
              .alphabet_size = k,
          },
          buckets, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      fast_sint_t bucket_size = 2 * (fast_sint_t)k;
      fast_sint_t free_space =
          local_buckets ? LIBSAIS_LOCAL_BUFFER_SIZE
                        : (buckets - &SA[(fast_sint_t)n + (fast_sint_t)n]);
      fast_sint_t bucket_stride =
          libsais_get_bucket_stride(free_space, bucket_size, omp_num_threads);

      {
        thread_state[omp_thread_num].state.position =
            omp_block_start + omp_block_size;
        thread_state[omp_thread_num].state.count =
            libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
                T, SA + n,
                (LIBSAIS_TEXT_GEOMETRY){
                    .length = n,
                    .alphabet_size = k,
                },
                buckets - (omp_thread_num * bucket_stride), omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, m = 0;
        for (t = omp_num_threads - 1; t >= omp_thread_num; --t) {
          m += (sa_sint_t)thread_state[t].state.count;
        }

        if (thread_state[omp_thread_num].state.count > 0) {
          memcpy(&SA[n - m],
                 &SA[n + thread_state[omp_thread_num].state.position -
                     thread_state[omp_thread_num].state.count],
                 (size_t)thread_state[omp_thread_num].state.count *
                     sizeof(sa_sint_t));
        }
      }

      {
        omp_block_stride = (bucket_size / omp_num_threads) & (-16);
        omp_block_start = omp_thread_num * omp_block_stride;
        omp_block_size = omp_thread_num < omp_num_threads - 1
                             ? omp_block_stride
                             : bucket_size - omp_block_start;

        libsais_accumulate_counts_s32(buckets + omp_block_start, omp_block_size,
                                      bucket_stride, omp_num_threads);
      }
    }
#endif
  }
}

#endif

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k_nofs_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(2) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);

    fast_sint_t omp_num_threads = 1;
#endif
    if (omp_num_threads == 1) {
      suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          buckets, 0, length);
    }
#ifdef LIBSAIS_OPENMP
    else if (omp_thread_num == 0) {
      libsais_count_lms_suffixes_32s_4k(text, length, alphabet_size, buckets);
    } else {
      suffix_count = libsais_gather_lms_suffixes_32s(text, SA, length);
    }
#endif
  }

  return suffix_count;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k_nofs_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(2) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);

    fast_sint_t omp_num_threads = 1;
#endif
    if (omp_num_threads == 1) {
      suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          buckets, 0, length);
    }
#ifdef LIBSAIS_OPENMP
    else if (omp_thread_num == 0) {
      libsais_count_lms_suffixes_32s_2k(text,
                                        (LIBSAIS_TEXT_GEOMETRY){
                                            .length = length,
                                            .alphabet_size = alphabet_size,
                                        },
                                        buckets);
    } else {
      suffix_count = libsais_gather_lms_suffixes_32s(text, SA, length);
    }
#endif
  }

  return suffix_count;
}

static sa_sint_t
libsais_count_and_gather_compacted_lms_suffixes_32s_2k_nofs_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(2) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);

    fast_sint_t omp_num_threads = 1;
#endif
    if (omp_num_threads == 1) {
      suffix_count = libsais_count_and_gather_compacted_lms_suffixes_32s_2k(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          buckets, 0, length);
    }
#ifdef LIBSAIS_OPENMP
    else if (omp_thread_num == 0) {
      libsais_count_compacted_lms_suffixes_32s_2k(text, length, alphabet_size,
                                                  buckets);
    } else {
      suffix_count =
          libsais_gather_compacted_lms_suffixes_32s(text, SA, length);
    }
#endif
  }

  return suffix_count;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_4k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
  fast_sint_t free_space =
      local_buckets ? LIBSAIS_LOCAL_BUFFER_SIZE : (buckets - &SA[length]);
  sa_sint_t max_threads =
      (sa_sint_t)(free_space / ((4 * (fast_sint_t)alphabet_size + 15) & (-16)));
  if (max_threads > threads) {
    max_threads = threads;
  }

  if (max_threads > 1 && length >= 65536 && length / alphabet_size >= 2) {
    if (max_threads > length / 16 / alphabet_size) {
      max_threads = length / 16 / alphabet_size;
    }
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k_fs_omp(
        text, SA, length, alphabet_size, buckets, local_buckets,
        max_threads > 2 ? max_threads : 2, thread_state);
  } else
#else
  UNUSED(local_buckets);
  UNUSED(thread_state);
#endif
  {
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k_nofs_omp(
        text, SA, length, alphabet_size, buckets, threads);
  }

  return suffix_count;
}

static sa_sint_t libsais_count_and_gather_lms_suffixes_32s_2k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

  sa_sint_t suffix_count = 0;

#ifdef LIBSAIS_OPENMP
  fast_sint_t free_space =
      local_buckets ? LIBSAIS_LOCAL_BUFFER_SIZE : (buckets - &SA[length]);
  sa_sint_t max_threads =
      (sa_sint_t)(free_space / ((2 * (fast_sint_t)alphabet_size + 15) & (-16)));
  if (max_threads > threads) {
    max_threads = threads;
  }

  if (max_threads > 1 && length >= 65536 && length / alphabet_size >= 2) {
    if (max_threads > length / 8 / alphabet_size) {
      max_threads = length / 8 / alphabet_size;
    }
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_fs_omp(
        text, SA, length, alphabet_size, buckets, local_buckets,
        max_threads > 2 ? max_threads : 2, thread_state);
  } else
#else
  UNUSED(local_buckets);
  UNUSED(thread_state);
#endif
  {
    suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_nofs_omp(
        text, SA, length, alphabet_size, buckets, threads);
  }

  return suffix_count;
}

static void libsais_count_and_gather_compacted_lms_suffixes_32s_2k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_BUCKETS parallel_buckets,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t local_buckets = parallel_buckets.local_buckets;
  sa_sint_t threads = parallel_buckets.threads;

#ifdef LIBSAIS_OPENMP
  fast_sint_t free_space =
      local_buckets
          ? LIBSAIS_LOCAL_BUFFER_SIZE
          : (buckets - &SA[(fast_sint_t)length + (fast_sint_t)length]);
  sa_sint_t max_threads =
      (sa_sint_t)(free_space / ((2 * (fast_sint_t)alphabet_size + 15) & (-16)));
  if (max_threads > threads) {
    max_threads = threads;
  }

  if (!local_buckets && max_threads > 1 && length >= 65536 &&
      length / alphabet_size >= 2) {
    if (max_threads > length / 8 / alphabet_size) {
      max_threads = length / 8 / alphabet_size;
    }
    libsais_count_and_gather_compacted_lms_suffixes_32s_2k_fs_omp(
        text, SA, length, alphabet_size, buckets, local_buckets,
        max_threads > 2 ? max_threads : 2, thread_state);
  } else
#else
  UNUSED(local_buckets);
  UNUSED(thread_state);
#endif
  {
    libsais_count_and_gather_compacted_lms_suffixes_32s_2k_nofs_omp(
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
  for (index = 0, other_index = (fast_sint_t)length - 7; index < other_index;
       index += 8) {
    libsais_prefetchr(&text[index + prefetch_distance]);

    buckets[text[index + 0]]++;
    buckets[text[index + 1]]++;
    buckets[text[index + 2]]++;
    buckets[text[index + 3]]++;
    buckets[text[index + 4]]++;
    buckets[text[index + 5]]++;
    buckets[text[index + 6]]++;
    buckets[text[index + 7]]++;
  }

  for (other_index += 7; index < other_index; index += 1) {
    buckets[text[index]]++;
  }
}

static sa_sint_t libsais_initialize_buckets_start_and_end_8u(
    LIBSAIS_BUCKET_FREQUENCIES buffer_pair) {
  sa_sint_t *RESTRICT buckets = buffer_pair.buckets;
  sa_sint_t *RESTRICT freq = buffer_pair.freq;

  sa_sint_t *RESTRICT bucket_start = &buckets[(size_t)6 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT bucket_end = &buckets[(size_t)7 * ALPHABET_SIZE];

  fast_sint_t alphabet_size = -1;

  if (freq != NULL) {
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
      freq[other_index] = total;
    }
  } else {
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
  sa_sint_t *RESTRICT bucket_end = &buckets[5 * (fast_sint_t)alphabet_size];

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
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 3;
       index >= other_index; index -= 4) {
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

  for (other_index -= prefetch_distance + 3; index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[BUCKETS_INDEX2(text[suffix_position], 0)]] =
        suffix_position;
  }
}

static void libsais_radix_sort_lms_suffixes_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_SUFFIX_OPTIONS suffix_options, sa_sint_t *RESTRICT buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = suffix_options.suffix_count;
  sa_sint_t flags = suffix_options.flags;

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
    buckets[(size_t)4 * ALPHABET_SIZE]--;
  }

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && length >= 65536 &&                         \
                         suffix_count >= 65536 && omp_get_dynamic() == 0)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_num_threads = 1;
#endif
    if (omp_num_threads == 1) {
      libsais_radix_sort_lms_suffixes_8u(
          text, SA, &buckets[(size_t)4 * ALPHABET_SIZE],
          (fast_sint_t)length - (fast_sint_t)suffix_count + 1,
          (fast_sint_t)suffix_count - 1);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        sa_sint_t *RESTRICT src_bucket = &buckets[4 * ALPHABET_SIZE];
        sa_sint_t *RESTRICT dst_bucket =
            thread_state[omp_thread_num].state.buckets;

        fast_sint_t i, j;
        for (i = BUCKETS_INDEX2(0, 0), j = BUCKETS_INDEX4(0, 1);
             i <= BUCKETS_INDEX2(ALPHABET_SIZE - 1, 0);
             i += BUCKETS_INDEX2(1, 0), j += BUCKETS_INDEX4(1, 0)) {
          dst_bucket[i] = src_bucket[i] - dst_bucket[j];
        }
      }

      {
        fast_sint_t t, omp_block_start = 0,
                       omp_block_size = thread_state[omp_thread_num].state.m;
        for (t = omp_num_threads - 1; t >= omp_thread_num; --t)
          omp_block_start += thread_state[t].state.m;

        if (omp_block_start == (fast_sint_t)suffix_count &&
            omp_block_size > 0) {
          omp_block_start -= 1;
          omp_block_size -= 1;
        }

        libsais_radix_sort_lms_suffixes_8u(
            text, SA, thread_state[omp_thread_num].state.buckets,
            (fast_sint_t)length - omp_block_start, omp_block_size);
      }
    }
#endif
  }
}

static void libsais_radix_sort_lms_suffixes_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 3;
       index >= other_index; index -= 4) {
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

  for (other_index -= (2 * prefetch_distance) + 3; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[text[suffix_position]]] = suffix_position;
  }
}

static void libsais_radix_sort_lms_suffixes_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 3;
       index >= other_index; index -= 4) {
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

  for (other_index -= (2 * prefetch_distance) + 3; index >= other_index;
       index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[--induction_bucket[BUCKETS_INDEX2(text[suffix_position], 0)]] =
        suffix_position;
  }
}

#ifdef LIBSAIS_OPENMP

static void libsais_radix_sort_lms_suffixes_32s_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 3;
       i < j; i += 4) {
    libsais_prefetchr(&SA[i + (2 * prefetch_distance)]);

    libsais_prefetchr(&T[SA[i + prefetch_distance + 0]]);
    libsais_prefetchr(&T[SA[i + prefetch_distance + 1]]);
    libsais_prefetchr(&T[SA[i + prefetch_distance + 2]]);
    libsais_prefetchr(&T[SA[i + prefetch_distance + 3]]);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    cache[i + 0].symbol = T[cache[i + 0].index = SA[i + 0]];
    cache[i + 1].symbol = T[cache[i + 1].index = SA[i + 1]];
    cache[i + 2].symbol = T[cache[i + 2].index = SA[i + 2]];
    cache[i + 3].symbol = T[cache[i + 3].index = SA[i + 3]];
  }

  for (j += prefetch_distance + 3; i < j; i += 1) {
    cache[i].symbol = T[cache[i].index = SA[i]];
  }
}

static void libsais_radix_sort_lms_suffixes_32s_6k_block_sort(
    sa_sint_t *RESTRICT induction_bucket, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 3;
       i >= j; i -= 4) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    libsais_prefetchw(
        &induction_bucket[cache[i - prefetch_distance - 0].symbol]);
    libsais_prefetchw(
        &induction_bucket[cache[i - prefetch_distance - 1].symbol]);
    libsais_prefetchw(
        &induction_bucket[cache[i - prefetch_distance - 2].symbol]);
    libsais_prefetchw(
        &induction_bucket[cache[i - prefetch_distance - 3].symbol]);

    cache[i - 0].symbol = --induction_bucket[cache[i - 0].symbol];
    cache[i - 1].symbol = --induction_bucket[cache[i - 1].symbol];
    cache[i - 2].symbol = --induction_bucket[cache[i - 2].symbol];
    cache[i - 3].symbol = --induction_bucket[cache[i - 3].symbol];
  }

  for (j -= prefetch_distance + 3; i >= j; i -= 1) {
    cache[i].symbol = --induction_bucket[cache[i].symbol];
  }
}

static void libsais_radix_sort_lms_suffixes_32s_2k_block_sort(
    sa_sint_t *RESTRICT induction_bucket, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 3;
       i >= j; i -= 4) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        cache[i - prefetch_distance - 0].symbol, 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        cache[i - prefetch_distance - 1].symbol, 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        cache[i - prefetch_distance - 2].symbol, 0)]);
    libsais_prefetchw(&induction_bucket[BUCKETS_INDEX2(
        cache[i - prefetch_distance - 3].symbol, 0)]);

    cache[i - 0].symbol =
        --induction_bucket[BUCKETS_INDEX2(cache[i - 0].symbol, 0)];
    cache[i - 1].symbol =
        --induction_bucket[BUCKETS_INDEX2(cache[i - 1].symbol, 0)];
    cache[i - 2].symbol =
        --induction_bucket[BUCKETS_INDEX2(cache[i - 2].symbol, 0)];
    cache[i - 3].symbol =
        --induction_bucket[BUCKETS_INDEX2(cache[i - 3].symbol, 0)];
  }

  for (j -= prefetch_distance + 3; i >= j; i -= 1) {
    cache[i].symbol = --induction_bucket[BUCKETS_INDEX2(cache[i].symbol, 0)];
  }
}

static void libsais_radix_sort_lms_suffixes_32s_6k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_radix_sort_lms_suffixes_32s_6k(T, SA, induction_bucket,
                                             omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_radix_sort_lms_suffixes_32s_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_radix_sort_lms_suffixes_32s_6k_block_sort(
            induction_bucket, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_place_cached_suffixes(SA, cache - block_start, omp_block_start,
                                      omp_block_size);
      }
    }
#endif
  }
}

static void libsais_radix_sort_lms_suffixes_32s_2k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_radix_sort_lms_suffixes_32s_2k(T, SA, induction_bucket,
                                             omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_radix_sort_lms_suffixes_32s_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_radix_sort_lms_suffixes_32s_2k_block_sort(
            induction_bucket, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_place_cached_suffixes(SA, cache - block_start, omp_block_start,
                                      omp_block_size);
      }
    }
#endif
  }
}

#endif

static void libsais_radix_sort_lms_suffixes_32s_6k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (threads == 1 || suffix_count < 65536) {
    libsais_radix_sort_lms_suffixes_32s_6k(text, SA, induction_bucket,
                                           (fast_sint_t)length -
                                               (fast_sint_t)suffix_count + 1,
                                           (fast_sint_t)suffix_count - 1);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < (fast_sint_t)suffix_count - 1;
         block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end >= suffix_count) {
        block_end = (fast_sint_t)suffix_count - 1;
      }

      libsais_radix_sort_lms_suffixes_32s_6k_block_omp(
          text, SA, induction_bucket, thread_state[0].state.cache,
          (fast_sint_t)length - block_end, block_end - block_start, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
}

static void libsais_radix_sort_lms_suffixes_32s_2k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (threads == 1 || suffix_count < 65536) {
    libsais_radix_sort_lms_suffixes_32s_2k(text, SA, induction_bucket,
                                           (fast_sint_t)length -
                                               (fast_sint_t)suffix_count + 1,
                                           (fast_sint_t)suffix_count - 1);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < (fast_sint_t)suffix_count - 1;
         block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end >= suffix_count) {
        block_end = (fast_sint_t)suffix_count - 1;
      }

      libsais_radix_sort_lms_suffixes_32s_2k_block_omp(
          text, SA, induction_bucket, thread_state[0].state.cache,
          (fast_sint_t)length - block_end, block_end - block_start, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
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

  for (; index >= prefetch_distance + 3; index -= 4) {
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
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 3;
       index < other_index; index += 4) {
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

  for (other_index += prefetch_distance + 3; index < other_index; index += 1) {
    SA[induction_bucket[index]] =
        libsais_sa_or(SA[induction_bucket[index]], SAINT_MIN);
  }
}

static void libsais_radix_sort_set_markers_32s_4k(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 3;
       index < other_index; index += 4) {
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

  for (other_index += prefetch_distance + 3; index < other_index; index += 1) {
    SA[induction_bucket[BUCKETS_INDEX2(index, 0)]] = libsais_sa_or(
        SA[induction_bucket[BUCKETS_INDEX2(index, 0)]], SUFFIX_GROUP_MARKER);
  }
}

static void libsais_radix_sort_set_markers_32s_6k_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads) {
#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  alphabet_size >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride =
        (((fast_sint_t)alphabet_size - 1) / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : (fast_sint_t)alphabet_size - 1 - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = (fast_sint_t)alphabet_size - 1;
#endif

    libsais_radix_sort_set_markers_32s_6k(SA, induction_bucket, omp_block_start,
                                          omp_block_size);
  }
}

static void libsais_radix_sort_set_markers_32s_4k_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads) {
#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  alphabet_size >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride =
        (((fast_sint_t)alphabet_size - 1) / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : (fast_sint_t)alphabet_size - 1 - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = (fast_sint_t)alphabet_size - 1;
#endif

    libsais_radix_sort_set_markers_32s_4k(SA, induction_bucket, omp_block_start,
                                          omp_block_size);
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

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 1;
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

#ifdef LIBSAIS_OPENMP

static void libsais_partial_sorting_scan_left_to_right_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size,
    LIBSAIS_THREAD_STATE *RESTRICT state) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

  memset(induction_bucket, 0, (size_t)2 * (size_t)k * sizeof(sa_sint_t));
  memset(distinct_names, 0, (size_t)2 * (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  sa_sint_t d = 1;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchr(&SA[i + (2 * prefetch_distance)]);

    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 2);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 2);

    sa_sint_t p0 = cache[count].index = SA[i + 0];
    d += (p0 < 0);
    p0 = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t v0 = cache[count++].symbol =
        BUCKETS_INDEX2(T[p0 - 1], T[p0 - 2] >= T[p0 - 1]);
    induction_bucket[v0]++;
    distinct_names[v0] = d;
    sa_sint_t p1 = cache[count].index = SA[i + 1];
    d += (p1 < 0);
    p1 = libsais_sa_and(p1, SAINT_MAX);
    sa_sint_t v1 = cache[count++].symbol =
        BUCKETS_INDEX2(T[p1 - 1], T[p1 - 2] >= T[p1 - 1]);
    induction_bucket[v1]++;
    distinct_names[v1] = d;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t p = cache[count].index = SA[i];
    d += (p < 0);
    p = libsais_sa_and(p, SAINT_MAX);
    sa_sint_t v = cache[count++].symbol =
        BUCKETS_INDEX2(T[p - 1], T[p - 2] >= T[p - 1]);
    induction_bucket[v]++;
    distinct_names[v] = d;
  }

  state[0].state.position = (fast_sint_t)d - 1;
  state[0].state.count = count;
}

static void libsais_partial_sorting_scan_left_to_right_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count, sa_sint_t d) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

  fast_sint_t i, j;
  for (i = 0, j = count - 1; i < j; i += 2) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    sa_sint_t p0 = cache[i + 0].index;
    d += (p0 < 0);
    sa_sint_t v0 = cache[i + 0].symbol;
    SA[induction_bucket[v0]++] =
        libsais_sa_or(p0 - 1, libsais_sa_marker(distinct_names[v0] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    distinct_names[v0] = d;

    sa_sint_t p1 = cache[i + 1].index;
    d += (p1 < 0);
    sa_sint_t v1 = cache[i + 1].symbol;
    SA[induction_bucket[v1]++] =
        libsais_sa_or(p1 - 1, libsais_sa_marker(distinct_names[v1] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    distinct_names[v1] = d;
  }

  for (j += 1; i < j; i += 1) {
    sa_sint_t p = cache[i].index;
    d += (p < 0);
    sa_sint_t v = cache[i].symbol;
    SA[induction_bucket[v]++] =
        libsais_sa_or(p - 1, libsais_sa_marker(distinct_names[v] != d,
                                               (unsigned)(SAINT_BIT - 1)));
    distinct_names[v] = d;
  }
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, sa_sint_t d, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_left_to_right_8u(
          T,
          (LIBSAIS_SORT_BUFFERS){
              .SA = SA,
              .buckets = buckets,
          },
          d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_left_to_right_8u_block_prepare(
            T, SA, k, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache, omp_block_start,
            omp_block_size, &thread_state[omp_thread_num]);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        sa_sint_t *RESTRICT induction_bucket = &buckets[4 * ALPHABET_SIZE];
        sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

        fast_sint_t t;
        for (t = 0; t < omp_num_threads; ++t) {
          sa_sint_t *RESTRICT temp_induction_bucket =
              &thread_state[t].state.buckets[0 * ALPHABET_SIZE];
          sa_sint_t *RESTRICT temp_distinct_names =
              &thread_state[t].state.buckets[2 * ALPHABET_SIZE];

          fast_sint_t c;
          for (c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_induction_bucket[c];
            induction_bucket[c] = A + B;
            temp_induction_bucket[c] = A;
          }

          for (d -= 1, c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = distinct_names[c], B = temp_distinct_names[c],
                      D = B + d;
            distinct_names[c] = B > 0 ? D : A;
            temp_distinct_names[c] = A;
          }
          d += 1 + (sa_sint_t)thread_state[t].state.position;
          thread_state[t].state.position =
              (fast_sint_t)d - thread_state[t].state.position;
        }
      }

#pragma omp barrier

      {
        libsais_partial_sorting_scan_left_to_right_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count,
            (sa_sint_t)thread_state[omp_thread_num].state.position);
      }
    }
#endif
  }

  return d;
}

#endif

static sa_sint_t libsais_partial_sorting_scan_left_to_right_8u_omp(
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

  if (threads == 1 || left_suffixes_count < 65536) {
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
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = 0; block_start < left_suffixes_count;) {
      if (SA[block_start] == 0) {
        block_start++;
      } else {
        fast_sint_t block_max_end =
            block_start +
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end > left_suffixes_count) {
          block_max_end = left_suffixes_count;
        }
        fast_sint_t block_end = block_start + 1;
        while (block_end < block_max_end && SA[block_end] != 0) {
          block_end++;
        }
        fast_sint_t block_size = block_end - block_start;

        if (block_size < 32) {
          for (; block_start < block_end; block_start += 1) {
            sa_sint_t p = SA[block_start];
            group_number += (p < 0);
            p = libsais_sa_and(p, SAINT_MAX);
            sa_sint_t v =
                BUCKETS_INDEX2(text[p - 1], text[p - 2] >= text[p - 1]);
            SA[induction_bucket[v]++] = libsais_sa_or(
                p - 1, libsais_sa_marker(distinct_names[v] != group_number,
                                         (unsigned)(SAINT_BIT - 1)));
            distinct_names[v] = group_number;
          }
        } else {
          group_number =
              libsais_partial_sorting_scan_left_to_right_8u_block_omp(
                  text, SA, alphabet_size, buckets, group_number, block_start,
                  block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t group_number,
    LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start, other_index = omp_block_start + omp_block_size -
                                              (2 * prefetch_distance) - 1;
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
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket =
      &buckets[2 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start, other_index = omp_block_start + omp_block_size -
                                              (2 * prefetch_distance) - 1;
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
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start, other_index = omp_block_start + omp_block_size -
                                              (2 * prefetch_distance) - 1;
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

#ifdef LIBSAIS_OPENMP

static void libsais_partial_sorting_scan_left_to_right_32s_6k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchr(&SA[i + (2 * prefetch_distance)]);

    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 2);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t p0 = cache[i + 0].index = SA[i + 0];
    sa_sint_t symbol0 = 0;
    p0 = libsais_sa_and(p0, SAINT_MAX);
    if (p0 != 0) {
      symbol0 = BUCKETS_INDEX4(T[p0 - 1], T[p0 - 2] >= T[p0 - 1]);
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t p1 = cache[i + 1].index = SA[i + 1];
    sa_sint_t symbol1 = 0;
    p1 = libsais_sa_and(p1, SAINT_MAX);
    if (p1 != 0) {
      symbol1 = BUCKETS_INDEX4(T[p1 - 1], T[p1 - 2] >= T[p1 - 1]);
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t p = cache[i].index = SA[i];
    sa_sint_t symbol = 0;
    p = libsais_sa_and(p, SAINT_MAX);
    if (p != 0) {
      symbol = BUCKETS_INDEX4(T[p - 1], T[p - 2] >= T[p - 1]);
    }
    cache[i].symbol = symbol;
  }
}

static void libsais_partial_sorting_scan_left_to_right_32s_4k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 =
        &T[s0 > 0 ? libsais_sa_and(s0, libsais_sa_not(SUFFIX_GROUP_MARKER))
                  : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 =
        &T[s1 > 0 ? libsais_sa_and(s1, libsais_sa_not(SUFFIX_GROUP_MARKER))
                  : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    if (p0 > 0) {
      cache[i + 0].index = p0;
      p0 = libsais_sa_and(p0, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol0 = BUCKETS_INDEX2(T[p0 - 1], T[p0 - 2] < T[p0 - 1]);
      p0 = 0;
    }
    cache[i + 0].symbol = symbol0;
    SA[i + 0] = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    if (p1 > 0) {
      cache[i + 1].index = p1;
      p1 = libsais_sa_and(p1, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol1 = BUCKETS_INDEX2(T[p1 - 1], T[p1 - 2] < T[p1 - 1]);
      p1 = 0;
    }
    cache[i + 1].symbol = symbol1;
    SA[i + 1] = libsais_sa_and(p1, SAINT_MAX);
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    if (p > 0) {
      cache[i].index = p;
      p = libsais_sa_and(p, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol = BUCKETS_INDEX2(T[p - 1], T[p - 2] < T[p - 1]);
      p = 0;
    }
    cache[i].symbol = symbol;
    SA[i] = libsais_sa_and(p, SAINT_MAX);
  }
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    if (p0 > 0) {
      cache[i + 0].index =
          libsais_sa_or(p0 - 1, libsais_sa_marker(T[p0 - 2] < T[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
      symbol0 = T[p0 - 1];
      p0 = 0;
    }
    cache[i + 0].symbol = symbol0;
    SA[i + 0] = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    if (p1 > 0) {
      cache[i + 1].index =
          libsais_sa_or(p1 - 1, libsais_sa_marker(T[p1 - 2] < T[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
      symbol1 = T[p1 - 1];
      p1 = 0;
    }
    cache[i + 1].symbol = symbol1;
    SA[i + 1] = libsais_sa_and(p1, SAINT_MAX);
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    if (p > 0) {
      cache[i].index =
          libsais_sa_or(p - 1, libsais_sa_marker(T[p - 2] < T[p - 1],
                                                 (unsigned)(SAINT_BIT - 1)));
      symbol = T[p - 1];
      p = 0;
    }
    cache[i].symbol = symbol;
    SA[i] = libsais_sa_and(p, SAINT_MAX);
  }
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j, omp_block_end = omp_block_start + omp_block_size;
  for (i = omp_block_start, j = omp_block_end - prefetch_distance - 1; i < j;
       i += 2) {
    libsais_prefetchw(&cache[i + (2 * prefetch_distance)]);

    libsais_prefetchw(&buckets[cache[i + prefetch_distance + 0].symbol]);
    libsais_prefetchw(&buckets[cache[i + prefetch_distance + 1].symbol]);

    sa_sint_t v0 = cache[i + 0].symbol, p0 = cache[i + 0].index;
    d += (p0 < 0);
    cache[i + 0].symbol = buckets[v0]++;
    cache[i + 0].index =
        libsais_sa_or(p0 - 1, libsais_sa_marker(buckets[2 + v0] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v0] = d;
    if (cache[i + 0].symbol < omp_block_end) {
      sa_sint_t s = cache[i + 0].symbol,
                q = (cache[s].index = cache[i + 0].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] >= T[q - 1]);
    }

    sa_sint_t v1 = cache[i + 1].symbol, p1 = cache[i + 1].index;
    d += (p1 < 0);
    cache[i + 1].symbol = buckets[v1]++;
    cache[i + 1].index =
        libsais_sa_or(p1 - 1, libsais_sa_marker(buckets[2 + v1] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v1] = d;
    if (cache[i + 1].symbol < omp_block_end) {
      sa_sint_t s = cache[i + 1].symbol,
                q = (cache[s].index = cache[i + 1].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] >= T[q - 1]);
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t v = cache[i].symbol, p = cache[i].index;
    d += (p < 0);
    cache[i].symbol = buckets[v]++;
    cache[i].index =
        libsais_sa_or(p - 1, libsais_sa_marker(buckets[2 + v] != d,
                                               (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v] = d;
    if (cache[i].symbol < omp_block_end) {
      sa_sint_t s = cache[i].symbol,
                q = (cache[s].index = cache[i].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] >= T[q - 1]);
    }
  }

  return d;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_4k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t k, sa_sint_t *RESTRICT buckets,
    sa_sint_t d, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[2 * (fast_sint_t)k];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)k];

  fast_sint_t i, j, omp_block_end = omp_block_start + omp_block_size;
  for (i = omp_block_start, j = omp_block_end - prefetch_distance - 1; i < j;
       i += 2) {
    libsais_prefetchw(&cache[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i + prefetch_distance + 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 >> 1 : 0];
    libsais_prefetchw(Is0);
    const sa_sint_t *Ds0 = &distinct_names[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Ds0);
    sa_sint_t s1 = cache[i + prefetch_distance + 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 >> 1 : 0];
    libsais_prefetchw(Is1);
    const sa_sint_t *Ds1 = &distinct_names[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Ds1);

    sa_sint_t v0 = cache[i + 0].symbol;
    if (v0 >= 0) {
      sa_sint_t p0 = cache[i + 0].index;
      d += (sa_sint_t)((sa_uint_t)p0 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i + 0].symbol = induction_bucket[v0 >> 1U]++;
      cache[i + 0].index =
          (p0 - 1) | (sa_sint_t)((sa_uint_t)v0 << (unsigned)(SAINT_BIT - 1)) |
          libsais_sa_marker(distinct_names[v0] != d,
                            (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v0] = d;
      if (cache[i + 0].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 0].symbol, np = cache[i + 0].index;
        if (np > 0) {
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] < T[np - 1]);
          np = 0;
        }
        cache[i + 0].index = libsais_sa_and(np, SAINT_MAX);
      }
    }

    sa_sint_t v1 = cache[i + 1].symbol;
    if (v1 >= 0) {
      sa_sint_t p1 = cache[i + 1].index;
      d += (sa_sint_t)((sa_uint_t)p1 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i + 1].symbol = induction_bucket[v1 >> 1U]++;
      cache[i + 1].index =
          (p1 - 1) | (sa_sint_t)((sa_uint_t)v1 << (unsigned)(SAINT_BIT - 1)) |
          libsais_sa_marker(distinct_names[v1] != d,
                            (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v1] = d;
      if (cache[i + 1].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 1].symbol, np = cache[i + 1].index;
        if (np > 0) {
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] < T[np - 1]);
          np = 0;
        }
        cache[i + 1].index = libsais_sa_and(np, SAINT_MAX);
      }
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      sa_sint_t p = cache[i].index;
      d += (sa_sint_t)((sa_uint_t)p >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i].symbol = induction_bucket[v >> 1U]++;
      cache[i].index = (p - 1) |
                       (sa_sint_t)((sa_uint_t)v << (unsigned)(SAINT_BIT - 1)) |
                       libsais_sa_marker(distinct_names[v] != d,
                                         (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v] = d;
      if (cache[i].symbol < omp_block_end) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        if (np > 0) {
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] < T[np - 1]);
          np = 0;
        }
        cache[i].index = libsais_sa_and(np, SAINT_MAX);
      }
    }
  }

  return d;
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT induction_bucket,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j, omp_block_end = omp_block_start + omp_block_size;
  for (i = omp_block_start, j = omp_block_end - prefetch_distance - 1; i < j;
       i += 2) {
    libsais_prefetchw(&cache[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i + prefetch_distance + 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Is0);
    sa_sint_t s1 = cache[i + prefetch_distance + 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Is1);

    sa_sint_t v0 = cache[i + 0].symbol;
    if (v0 >= 0) {
      cache[i + 0].symbol = induction_bucket[v0]++;
      if (cache[i + 0].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 0].symbol, np = cache[i + 0].index;
        if (np > 0) {
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] < T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
          np = 0;
        }
        cache[i + 0].index = libsais_sa_and(np, SAINT_MAX);
      }
    }

    sa_sint_t v1 = cache[i + 1].symbol;
    if (v1 >= 0) {
      cache[i + 1].symbol = induction_bucket[v1]++;
      if (cache[i + 1].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 1].symbol, np = cache[i + 1].index;
        if (np > 0) {
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] < T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
          np = 0;
        }
        cache[i + 1].index = libsais_sa_and(np, SAINT_MAX);
      }
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      cache[i].symbol = induction_bucket[v]++;
      if (cache[i].symbol < omp_block_end) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        if (np > 0) {
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] < T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
          np = 0;
        }
        cache[i].index = libsais_sa_and(np, SAINT_MAX);
      }
    }
  }
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_left_to_right_32s_6k(
          T, SA, buckets, d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_left_to_right_32s_6k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        d = libsais_partial_sorting_scan_left_to_right_32s_6k_block_sort(
            T, buckets, d, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_place_cached_suffixes(SA, cache - block_start, omp_block_start,
                                      omp_block_size);
      }
    }
#endif
  }

  return d;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_4k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_left_to_right_32s_4k(
          T, SA, k, buckets, d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_left_to_right_32s_4k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        d = libsais_partial_sorting_scan_left_to_right_32s_4k_block_sort(
            T, k, buckets, d, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }

  return d;
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_partial_sorting_scan_left_to_right_32s_1k(
          T, SA, buckets, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_left_to_right_32s_1k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_partial_sorting_scan_left_to_right_32s_1k_block_sort(
            T, buckets, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }
}

#endif

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_6k_omp(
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

  if (threads == 1 || left_suffixes_count < 65536) {
    group_number = libsais_partial_sorting_scan_left_to_right_32s_6k(
        text, SA, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = left_suffixes_count,
        });
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < left_suffixes_count;
         block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end > left_suffixes_count) {
        block_end = left_suffixes_count;
      }

      group_number =
          libsais_partial_sorting_scan_left_to_right_32s_6k_block_omp(
              text, SA, buckets, group_number, thread_state[0].state.cache,
              block_start, block_end - block_start, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_left_to_right_32s_4k_omp(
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

  if (threads == 1 || length < 65536) {
    group_number = libsais_partial_sorting_scan_left_to_right_32s_4k(
        text, SA, alphabet_size, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = length,
        });
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < length; block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end > length) {
        block_end = length;
      }

      group_number =
          libsais_partial_sorting_scan_left_to_right_32s_4k_block_omp(
              text, SA, alphabet_size, buckets, group_number,
              thread_state[0].state.cache, block_start, block_end - block_start,
              threads);
    }
  }
#else
  UNUSED(thread_state);
#endif

  return group_number;
}

static void libsais_partial_sorting_scan_left_to_right_32s_1k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  SA[buckets[text[length - 1]]++] = libsais_sa_or(
      length - 1, libsais_sa_marker(text[length - 2] < text[length - 1],
                                    (unsigned)(SAINT_BIT - 1)));

  if (threads == 1 || length < 65536) {
    libsais_partial_sorting_scan_left_to_right_32s_1k(text, SA, buckets, 0,
                                                      length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < length; block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end > length) {
        block_end = length;
      }

      libsais_partial_sorting_scan_left_to_right_32s_1k_block_omp(
          text, SA, buckets, thread_state[0].state.cache, block_start,
          block_end - block_start, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
}

static void libsais_partial_sorting_shift_markers_8u_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, const sa_sint_t *RESTRICT buckets,
    sa_sint_t threads) {
  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT temp_bucket = &buckets[(size_t)4 * ALPHABET_SIZE];

  fast_sint_t symbol = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel for schedule(static, 1)                                   \
    num_threads(threads) if (threads > 1 && length >= 65536)
#else
  UNUSED(threads);
  UNUSED(length);
#endif
  for (symbol = BUCKETS_INDEX2(ALPHABET_SIZE - 1, 0);
       symbol >= BUCKETS_INDEX2(1, 0); symbol -= BUCKETS_INDEX2(1, 0)) {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t suffix_marker = SAINT_MIN;
    for (index = (fast_sint_t)temp_bucket[symbol] - 1,
        other_index = (fast_sint_t)buckets[symbol - BUCKETS_INDEX2(1, 0)] + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= 3; index >= other_index; index -= 1) {
      sa_sint_t suffix_position = SA[index];
      sa_sint_t other_suffix = libsais_sa_xor(
          libsais_sa_and(suffix_position, SAINT_MIN), suffix_marker);
      suffix_marker = libsais_sa_xor(suffix_marker, other_suffix);
      SA[index] = libsais_sa_xor(suffix_position, other_suffix);
    }
  }
}

static void libsais_partial_sorting_shift_markers_32s_6k_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t alphabet_size,
    const sa_sint_t *RESTRICT buckets, sa_sint_t threads) {
  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT temp_bucket =
      &buckets[4 * (fast_sint_t)alphabet_size];

  fast_sint_t symbol = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel for schedule(static, 1)                                   \
    num_threads(threads) if (threads > 1 && alphabet_size >= 65536)
#else
  UNUSED(threads);
#endif
  for (symbol = (fast_sint_t)alphabet_size - 1; symbol >= 1; symbol -= 1) {
    fast_sint_t index = 0;
    fast_sint_t other_index = 0;
    sa_sint_t suffix_marker = SAINT_MIN;
    for (index = (fast_sint_t)buckets[BUCKETS_INDEX4(symbol, 0)] - 1,
        other_index =
             (fast_sint_t)temp_bucket[BUCKETS_INDEX2(symbol - 1, 0)] + 3;
         index >= other_index; index -= 4) {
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

    for (other_index -= 3; index >= other_index; index -= 1) {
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
  for (index = (fast_sint_t)length - 1; index >= 3; index -= 4) {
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

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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

static sa_sint_t libsais_partial_gsa_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, LIBSAIS_SORT_BUFFERS sort_buffers,
    sa_sint_t group_number, LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t *RESTRICT SA = sort_buffers.SA;
  sa_sint_t *RESTRICT buckets = sort_buffers.buckets;

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[(size_t)0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[(size_t)2 * ALPHABET_SIZE];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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
    if (v0 != 1) {
      SA[--induction_bucket[v0]] = libsais_sa_or(
          p0 - 1, libsais_sa_marker(distinct_names[v0] != group_number,
                                    (unsigned)(SAINT_BIT - 1)));
      distinct_names[v0] = group_number;
    }

    sa_sint_t p1 = SA[index - 1];
    group_number += (p1 < 0);
    p1 = libsais_sa_and(p1, SAINT_MAX);
    sa_sint_t v1 = BUCKETS_INDEX2(text[p1 - 1], text[p1 - 2] > text[p1 - 1]);
    if (v1 != 1) {
      SA[--induction_bucket[v1]] = libsais_sa_or(
          p1 - 1, libsais_sa_marker(distinct_names[v1] != group_number,
                                    (unsigned)(SAINT_BIT - 1)));
      distinct_names[v1] = group_number;
    }
  }

  for (other_index -= prefetch_distance + 1; index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    group_number += (suffix_position < 0);
    suffix_position = libsais_sa_and(suffix_position, SAINT_MAX);
    sa_sint_t bucket_index =
        BUCKETS_INDEX2(text[suffix_position - 1],
                       text[suffix_position - 2] > text[suffix_position - 1]);
    if (bucket_index != 1) {
      SA[--induction_bucket[bucket_index]] = libsais_sa_or(
          suffix_position - 1,
          libsais_sa_marker(distinct_names[bucket_index] != group_number,
                            (unsigned)(SAINT_BIT - 1)));
      distinct_names[bucket_index] = group_number;
    }
  }

  return group_number;
}

#ifdef LIBSAIS_OPENMP

static void libsais_partial_sorting_scan_right_to_left_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size,
    LIBSAIS_THREAD_STATE *RESTRICT state) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

  memset(induction_bucket, 0, (size_t)2 * (size_t)k * sizeof(sa_sint_t));
  memset(distinct_names, 0, (size_t)2 * (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  sa_sint_t d = 1;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchr(&SA[i - (2 * prefetch_distance)]);

    libsais_prefetchr(
        &T[libsais_sa_and(SA[i - prefetch_distance - 0], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i - prefetch_distance - 0], SAINT_MAX)] - 2);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i - prefetch_distance - 1], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i - prefetch_distance - 1], SAINT_MAX)] - 2);

    sa_sint_t p0 = cache[count].index = SA[i - 0];
    d += (p0 < 0);
    p0 = libsais_sa_and(p0, SAINT_MAX);
    sa_sint_t v0 = cache[count++].symbol =
        BUCKETS_INDEX2(T[p0 - 1], T[p0 - 2] > T[p0 - 1]);
    induction_bucket[v0]++;
    distinct_names[v0] = d;
    sa_sint_t p1 = cache[count].index = SA[i - 1];
    d += (p1 < 0);
    p1 = libsais_sa_and(p1, SAINT_MAX);
    sa_sint_t v1 = cache[count++].symbol =
        BUCKETS_INDEX2(T[p1 - 1], T[p1 - 2] > T[p1 - 1]);
    induction_bucket[v1]++;
    distinct_names[v1] = d;
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t p = cache[count].index = SA[i];
    d += (p < 0);
    p = libsais_sa_and(p, SAINT_MAX);
    sa_sint_t v = cache[count++].symbol =
        BUCKETS_INDEX2(T[p - 1], T[p - 2] > T[p - 1]);
    induction_bucket[v]++;
    distinct_names[v] = d;
  }

  state[0].state.position = (fast_sint_t)d - 1;
  state[0].state.count = count;
}

static void libsais_partial_sorting_scan_right_to_left_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count, sa_sint_t d) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

  fast_sint_t i, j;
  for (i = 0, j = count - 1; i < j; i += 2) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    sa_sint_t p0 = cache[i + 0].index;
    d += (p0 < 0);
    sa_sint_t v0 = cache[i + 0].symbol;
    SA[--induction_bucket[v0]] =
        libsais_sa_or(p0 - 1, libsais_sa_marker(distinct_names[v0] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    distinct_names[v0] = d;

    sa_sint_t p1 = cache[i + 1].index;
    d += (p1 < 0);
    sa_sint_t v1 = cache[i + 1].symbol;
    SA[--induction_bucket[v1]] =
        libsais_sa_or(p1 - 1, libsais_sa_marker(distinct_names[v1] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    distinct_names[v1] = d;
  }

  for (j += 1; i < j; i += 1) {
    sa_sint_t p = cache[i].index;
    d += (p < 0);
    sa_sint_t v = cache[i].symbol;
    SA[--induction_bucket[v]] =
        libsais_sa_or(p - 1, libsais_sa_marker(distinct_names[v] != d,
                                               (unsigned)(SAINT_BIT - 1)));
    distinct_names[v] = d;
  }
}

static void libsais_partial_gsa_scan_right_to_left_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count, sa_sint_t d) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
  sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

  fast_sint_t i, j;
  for (i = 0, j = count - 1; i < j; i += 2) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    sa_sint_t p0 = cache[i + 0].index;
    d += (p0 < 0);
    sa_sint_t v0 = cache[i + 0].symbol;
    if (v0 != 1) {
      SA[--induction_bucket[v0]] =
          libsais_sa_or(p0 - 1, libsais_sa_marker(distinct_names[v0] != d,
                                                  (unsigned)(SAINT_BIT - 1)));
      distinct_names[v0] = d;
    }

    sa_sint_t p1 = cache[i + 1].index;
    d += (p1 < 0);
    sa_sint_t v1 = cache[i + 1].symbol;
    if (v1 != 1) {
      SA[--induction_bucket[v1]] =
          libsais_sa_or(p1 - 1, libsais_sa_marker(distinct_names[v1] != d,
                                                  (unsigned)(SAINT_BIT - 1)));
      distinct_names[v1] = d;
    }
  }

  for (j += 1; i < j; i += 1) {
    sa_sint_t p = cache[i].index;
    d += (p < 0);
    sa_sint_t v = cache[i].symbol;
    if (v != 1) {
      SA[--induction_bucket[v]] =
          libsais_sa_or(p - 1, libsais_sa_marker(distinct_names[v] != d,
                                                 (unsigned)(SAINT_BIT - 1)));
      distinct_names[v] = d;
    }
  }
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, sa_sint_t d, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_right_to_left_8u(
          T,
          (LIBSAIS_SORT_BUFFERS){
              .SA = SA,
              .buckets = buckets,
          },
          d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_right_to_left_8u_block_prepare(
            T, SA, k, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache, omp_block_start,
            omp_block_size, &thread_state[omp_thread_num]);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
        sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_induction_bucket =
              &thread_state[t].state.buckets[0 * ALPHABET_SIZE];
          sa_sint_t *RESTRICT temp_distinct_names =
              &thread_state[t].state.buckets[2 * ALPHABET_SIZE];

          fast_sint_t c;
          for (c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_induction_bucket[c];
            induction_bucket[c] = A - B;
            temp_induction_bucket[c] = A;
          }

          for (d -= 1, c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = distinct_names[c], B = temp_distinct_names[c],
                      D = B + d;
            distinct_names[c] = B > 0 ? D : A;
            temp_distinct_names[c] = A;
          }
          d += 1 + (sa_sint_t)thread_state[t].state.position;
          thread_state[t].state.position =
              (fast_sint_t)d - thread_state[t].state.position;
        }
      }

#pragma omp barrier

      {
        libsais_partial_sorting_scan_right_to_left_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count,
            (sa_sint_t)thread_state[omp_thread_num].state.position);
      }
    }
#endif
  }

  return d;
}

static sa_sint_t libsais_partial_gsa_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, sa_sint_t d, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_gsa_scan_right_to_left_8u(
          T,
          (LIBSAIS_SORT_BUFFERS){
              .SA = SA,
              .buckets = buckets,
          },
          d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_right_to_left_8u_block_prepare(
            T, SA, k, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache, omp_block_start,
            omp_block_size, &thread_state[omp_thread_num]);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
        sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_induction_bucket =
              &thread_state[t].state.buckets[0 * ALPHABET_SIZE];
          sa_sint_t *RESTRICT temp_distinct_names =
              &thread_state[t].state.buckets[2 * ALPHABET_SIZE];

          fast_sint_t c;
          for (c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_induction_bucket[c];
            induction_bucket[c] = A - B;
            temp_induction_bucket[c] = A;
          }

          for (d -= 1, c = 0; c < 2 * k; c += 1) {
            sa_sint_t A = distinct_names[c], B = temp_distinct_names[c],
                      D = B + d;
            distinct_names[c] = B > 0 ? D : A;
            temp_distinct_names[c] = A;
          }
          d += 1 + (sa_sint_t)thread_state[t].state.position;
          thread_state[t].state.position =
              (fast_sint_t)d - thread_state[t].state.position;
        }
      }

#pragma omp barrier

      {
        libsais_partial_gsa_scan_right_to_left_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count,
            (sa_sint_t)thread_state[omp_thread_num].state.position);
      }
    }
#endif
  }

  return d;
}

#endif

static void libsais_partial_sorting_scan_right_to_left_8u_omp(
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

  if (threads == 1 || (scan_end - scan_start) < 65536) {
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
#ifdef LIBSAIS_OPENMP
  else {
    sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
    sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

    fast_sint_t block_start;
    for (block_start = scan_end - 1; block_start >= scan_start;) {
      if (SA[block_start] == 0) {
        block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end < scan_start) {
          block_max_end = scan_start - 1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            group_number += (p < 0);
            p = libsais_sa_and(p, SAINT_MAX);
            sa_sint_t v =
                BUCKETS_INDEX2(text[p - 1], text[p - 2] > text[p - 1]);
            SA[--induction_bucket[v]] = libsais_sa_or(
                p - 1, libsais_sa_marker(distinct_names[v] != group_number,
                                         (unsigned)(SAINT_BIT - 1)));
            distinct_names[v] = group_number;
          }
        } else {
          group_number =
              libsais_partial_sorting_scan_right_to_left_8u_block_omp(
                  text, SA, alphabet_size, buckets, group_number, block_end + 1,
                  block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_partial_gsa_scan_right_to_left_8u_omp(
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

  if (threads == 1 || (scan_end - scan_start) < 65536) {
    libsais_partial_gsa_scan_right_to_left_8u(text,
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
#ifdef LIBSAIS_OPENMP
  else {
    sa_sint_t *RESTRICT induction_bucket = &buckets[0 * ALPHABET_SIZE];
    sa_sint_t *RESTRICT distinct_names = &buckets[2 * ALPHABET_SIZE];

    fast_sint_t block_start;
    for (block_start = scan_end - 1; block_start >= scan_start;) {
      if (SA[block_start] == 0) {
        block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end < scan_start) {
          block_max_end = scan_start - 1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            group_number += (p < 0);
            p = libsais_sa_and(p, SAINT_MAX);
            sa_sint_t v =
                BUCKETS_INDEX2(text[p - 1], text[p - 2] > text[p - 1]);
            if (v != 1) {
              SA[--induction_bucket[v]] = libsais_sa_or(
                  p - 1, libsais_sa_marker(distinct_names[v] != group_number,
                                           (unsigned)(SAINT_BIT - 1)));
              distinct_names[v] = group_number;
            }
          }
        } else {
          group_number = libsais_partial_gsa_scan_right_to_left_8u_block_omp(
              text, SA, alphabet_size, buckets, group_number, block_end + 1,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t group_number,
    LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 1;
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
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket =
      &buckets[3 * (fast_sint_t)alphabet_size];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)alphabet_size];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 1;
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
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 1;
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

#ifdef LIBSAIS_OPENMP

static void libsais_partial_sorting_scan_right_to_left_32s_6k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchr(&SA[i + (2 * prefetch_distance)]);

    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 0], SAINT_MAX)] - 2);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 1);
    libsais_prefetchr(
        &T[libsais_sa_and(SA[i + prefetch_distance + 1], SAINT_MAX)] - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t p0 = cache[i + 0].index = SA[i + 0];
    sa_sint_t symbol0 = 0;
    p0 = libsais_sa_and(p0, SAINT_MAX);
    if (p0 != 0) {
      symbol0 = BUCKETS_INDEX4(T[p0 - 1], T[p0 - 2] > T[p0 - 1]);
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t p1 = cache[i + 1].index = SA[i + 1];
    sa_sint_t symbol1 = 0;
    p1 = libsais_sa_and(p1, SAINT_MAX);
    if (p1 != 0) {
      symbol1 = BUCKETS_INDEX4(T[p1 - 1], T[p1 - 2] > T[p1 - 1]);
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t p = cache[i].index = SA[i];
    sa_sint_t symbol = 0;
    p = libsais_sa_and(p, SAINT_MAX);
    if (p != 0) {
      symbol = BUCKETS_INDEX4(T[p - 1], T[p - 2] > T[p - 1]);
    }
    cache[i].symbol = symbol;
  }
}

static void libsais_partial_sorting_scan_right_to_left_32s_4k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 =
        &T[s0 > 0 ? libsais_sa_and(s0, libsais_sa_not(SUFFIX_GROUP_MARKER))
                  : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 =
        &T[s1 > 0 ? libsais_sa_and(s1, libsais_sa_not(SUFFIX_GROUP_MARKER))
                  : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    if (p0 > 0) {
      SA[i + 0] = 0;
      cache[i + 0].index = p0;
      p0 = libsais_sa_and(p0, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol0 = BUCKETS_INDEX2(T[p0 - 1], T[p0 - 2] > T[p0 - 1]);
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    if (p1 > 0) {
      SA[i + 1] = 0;
      cache[i + 1].index = p1;
      p1 = libsais_sa_and(p1, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol1 = BUCKETS_INDEX2(T[p1 - 1], T[p1 - 2] > T[p1 - 1]);
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    if (p > 0) {
      SA[i] = 0;
      cache[i].index = p;
      p = libsais_sa_and(p, libsais_sa_not(SUFFIX_GROUP_MARKER));
      symbol = BUCKETS_INDEX2(T[p - 1], T[p - 2] > T[p - 1]);
    }
    cache[i].symbol = symbol;
  }
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    if (p0 > 0) {
      SA[i + 0] = 0;
      cache[i + 0].index =
          libsais_sa_or(p0 - 1, libsais_sa_marker(T[p0 - 2] > T[p0 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
      symbol0 = T[p0 - 1];
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    if (p1 > 0) {
      SA[i + 1] = 0;
      cache[i + 1].index =
          libsais_sa_or(p1 - 1, libsais_sa_marker(T[p1 - 2] > T[p1 - 1],
                                                  (unsigned)(SAINT_BIT - 1)));
      symbol1 = T[p1 - 1];
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    if (p > 0) {
      SA[i] = 0;
      cache[i].index =
          libsais_sa_or(p - 1, libsais_sa_marker(T[p - 2] > T[p - 1],
                                                 (unsigned)(SAINT_BIT - 1)));
      symbol = T[p - 1];
    }
    cache[i].symbol = symbol;
  }
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    libsais_prefetchw(&buckets[cache[i - prefetch_distance - 0].symbol]);
    libsais_prefetchw(&buckets[cache[i - prefetch_distance - 1].symbol]);

    sa_sint_t v0 = cache[i - 0].symbol, p0 = cache[i - 0].index;
    d += (p0 < 0);
    cache[i - 0].symbol = --buckets[v0];
    cache[i - 0].index =
        libsais_sa_or(p0 - 1, libsais_sa_marker(buckets[2 + v0] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v0] = d;
    if (cache[i - 0].symbol >= omp_block_start) {
      sa_sint_t s = cache[i - 0].symbol,
                q = (cache[s].index = cache[i - 0].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] > T[q - 1]);
    }

    sa_sint_t v1 = cache[i - 1].symbol, p1 = cache[i - 1].index;
    d += (p1 < 0);
    cache[i - 1].symbol = --buckets[v1];
    cache[i - 1].index =
        libsais_sa_or(p1 - 1, libsais_sa_marker(buckets[2 + v1] != d,
                                                (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v1] = d;
    if (cache[i - 1].symbol >= omp_block_start) {
      sa_sint_t s = cache[i - 1].symbol,
                q = (cache[s].index = cache[i - 1].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] > T[q - 1]);
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t v = cache[i].symbol, p = cache[i].index;
    d += (p < 0);
    cache[i].symbol = --buckets[v];
    cache[i].index =
        libsais_sa_or(p - 1, libsais_sa_marker(buckets[2 + v] != d,
                                               (unsigned)(SAINT_BIT - 1)));
    buckets[2 + v] = d;
    if (cache[i].symbol >= omp_block_start) {
      sa_sint_t s = cache[i].symbol,
                q = (cache[s].index = cache[i].index) & SAINT_MAX;
      cache[s].symbol = BUCKETS_INDEX4(T[q - 1], T[q - 2] > T[q - 1]);
    }
  }

  return d;
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_4k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t k, sa_sint_t *RESTRICT buckets,
    sa_sint_t d, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT induction_bucket = &buckets[3 * (fast_sint_t)k];
  sa_sint_t *RESTRICT distinct_names = &buckets[0 * (fast_sint_t)k];

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i - prefetch_distance - 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 >> 1 : 0];
    libsais_prefetchw(Is0);
    const sa_sint_t *Ds0 = &distinct_names[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Ds0);
    sa_sint_t s1 = cache[i - prefetch_distance - 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 >> 1 : 0];
    libsais_prefetchw(Is1);
    const sa_sint_t *Ds1 = &distinct_names[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Ds1);

    sa_sint_t v0 = cache[i - 0].symbol;
    if (v0 >= 0) {
      sa_sint_t p0 = cache[i - 0].index;
      d += (sa_sint_t)((sa_uint_t)p0 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i - 0].symbol = --induction_bucket[v0 >> 1U];
      cache[i - 0].index =
          (p0 - 1) | (sa_sint_t)((sa_uint_t)v0 << (unsigned)(SAINT_BIT - 1)) |
          libsais_sa_marker(distinct_names[v0] != d,
                            (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v0] = d;
      if (cache[i - 0].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 0].symbol, np = cache[i - 0].index;
        if (np > 0) {
          cache[i - 0].index = 0;
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] > T[np - 1]);
        }
      }
    }

    sa_sint_t v1 = cache[i - 1].symbol;
    if (v1 >= 0) {
      sa_sint_t p1 = cache[i - 1].index;
      d += (sa_sint_t)((sa_uint_t)p1 >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i - 1].symbol = --induction_bucket[v1 >> 1U];
      cache[i - 1].index =
          (p1 - 1) | (sa_sint_t)((sa_uint_t)v1 << (unsigned)(SAINT_BIT - 1)) |
          libsais_sa_marker(distinct_names[v1] != d,
                            (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v1] = d;
      if (cache[i - 1].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 1].symbol, np = cache[i - 1].index;
        if (np > 0) {
          cache[i - 1].index = 0;
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] > T[np - 1]);
        }
      }
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      sa_sint_t p = cache[i].index;
      d += (sa_sint_t)((sa_uint_t)p >> (unsigned)(SUFFIX_GROUP_BIT - 1));
      cache[i].symbol = --induction_bucket[v >> 1U];
      cache[i].index = (p - 1) |
                       (sa_sint_t)((sa_uint_t)v << (unsigned)(SAINT_BIT - 1)) |
                       libsais_sa_marker(distinct_names[v] != d,
                                         (unsigned)(SUFFIX_GROUP_BIT - 1));
      distinct_names[v] = d;
      if (cache[i].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        if (np > 0) {
          cache[i].index = 0;
          cache[ni].index = np;
          np = libsais_sa_and(np, libsais_sa_not(SUFFIX_GROUP_MARKER));
          cache[ni].symbol = BUCKETS_INDEX2(T[np - 1], T[np - 2] > T[np - 1]);
        }
      }
    }
  }

  return d;
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT induction_bucket,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i - prefetch_distance - 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Is0);
    sa_sint_t s1 = cache[i - prefetch_distance - 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Is1);

    sa_sint_t v0 = cache[i - 0].symbol;
    if (v0 >= 0) {
      cache[i - 0].symbol = --induction_bucket[v0];
      if (cache[i - 0].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 0].symbol, np = cache[i - 0].index;
        if (np > 0) {
          cache[i - 0].index = 0;
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] > T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
        }
      }
    }

    sa_sint_t v1 = cache[i - 1].symbol;
    if (v1 >= 0) {
      cache[i - 1].symbol = --induction_bucket[v1];
      if (cache[i - 1].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 1].symbol, np = cache[i - 1].index;
        if (np > 0) {
          cache[i - 1].index = 0;
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] > T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
        }
      }
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      cache[i].symbol = --induction_bucket[v];
      if (cache[i].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        if (np > 0) {
          cache[i].index = 0;
          cache[ni].index =
              (np - 1) | (sa_sint_t)((sa_uint_t)(T[np - 2] > T[np - 1])
                                     << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np - 1];
        }
      }
    }
  }
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_right_to_left_32s_6k(
          T, SA, buckets, d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_right_to_left_32s_6k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        d = libsais_partial_sorting_scan_right_to_left_32s_6k_block_sort(
            T, buckets, d, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_place_cached_suffixes(SA, cache - block_start, omp_block_start,
                                      omp_block_size);
      }
    }
#endif
  }

  return d;
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_4k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, sa_sint_t d,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      d = libsais_partial_sorting_scan_right_to_left_32s_4k(
          T, SA, k, buckets, d,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_right_to_left_32s_4k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        d = libsais_partial_sorting_scan_right_to_left_32s_4k_block_sort(
            T, k, buckets, d, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }

  return d;
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_partial_sorting_scan_right_to_left_32s_1k(
          T, SA, buckets, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_partial_sorting_scan_right_to_left_32s_1k_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_partial_sorting_scan_right_to_left_32s_1k_block_sort(
            T, buckets, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }
}

#endif

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_6k_omp(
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

  if (threads == 1 || (scan_end - scan_start) < 65536) {
    group_number = libsais_partial_sorting_scan_right_to_left_32s_6k(
        text, SA, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = scan_start,
            .size = scan_end - scan_start,
        });
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = scan_end - 1; block_start >= scan_start;
         block_start = block_end) {
      block_end =
          block_start - (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end < scan_start) {
        block_end = scan_start - 1;
      }

      group_number =
          libsais_partial_sorting_scan_right_to_left_32s_6k_block_omp(
              text, SA, buckets, group_number, thread_state[0].state.cache,
              block_end + 1, block_start - block_end, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif

  return group_number;
}

static sa_sint_t libsais_partial_sorting_scan_right_to_left_32s_4k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets,
    LIBSAIS_PARALLEL_GROUP parallel_group,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t group_number = parallel_group.group_number;
  sa_sint_t threads = parallel_group.threads;

  if (threads == 1 || length < 65536) {
    group_number = libsais_partial_sorting_scan_right_to_left_32s_4k(
        text, SA, alphabet_size, buckets, group_number,
        (LIBSAIS_BLOCK_RANGE){
            .start = 0,
            .size = length,
        });
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = (fast_sint_t)length - 1; block_start >= 0;
         block_start = block_end) {
      block_end =
          block_start - (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end < 0) {
        block_end = -1;
      }

      group_number =
          libsais_partial_sorting_scan_right_to_left_32s_4k_block_omp(
              text, SA, alphabet_size, buckets, group_number,
              thread_state[0].state.cache, block_end + 1,
              block_start - block_end, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif

  return group_number;
}

static void libsais_partial_sorting_scan_right_to_left_32s_1k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (threads == 1 || length < 65536) {
    libsais_partial_sorting_scan_right_to_left_32s_1k(text, SA, buckets, 0,
                                                      length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = (fast_sint_t)length - 1; block_start >= 0;
         block_start = block_end) {
      block_end =
          block_start - (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end < 0) {
        block_end = -1;
      }

      libsais_partial_sorting_scan_right_to_left_32s_1k_block_omp(
          text, SA, buckets, thread_state[0].state.cache, block_end + 1,
          block_start - block_end, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
}

static fast_sint_t
libsais_partial_sorting_gather_lms_suffixes_32s_4k(sa_sint_t *RESTRICT SA,
                                                   fast_sint_t omp_block_start,
                                                   fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  fast_sint_t span_length = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - 3,
      span_length = omp_block_start;
       index < other_index; index += 4) {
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

  for (other_index += 3; index < other_index; index += 1) {
    sa_uint_t suffix_value = (sa_uint_t)SA[index];
    SA[span_length] =
        (sa_sint_t)((suffix_value - (sa_uint_t)SUFFIX_GROUP_MARKER) &
                    ~(sa_uint_t)SUFFIX_GROUP_MARKER);
    span_length += ((sa_sint_t)suffix_value < 0);
  }

  return span_length;
}

static fast_sint_t
libsais_partial_sorting_gather_lms_suffixes_32s_1k(sa_sint_t *RESTRICT SA,
                                                   fast_sint_t omp_block_start,
                                                   fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  fast_sint_t span_length = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - 3,
      span_length = omp_block_start;
       index < other_index; index += 4) {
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

  for (other_index += 3; index < other_index; index += 1) {
    sa_sint_t suffix_value = SA[index];
    SA[span_length] = libsais_sa_and(suffix_value, SAINT_MAX);
    span_length += (suffix_value < 0);
  }

  return span_length;
}

static void libsais_partial_sorting_gather_lms_suffixes_32s_4k_omp(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = parallel_range.length;
  sa_sint_t threads = parallel_range.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : length - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_partial_sorting_gather_lms_suffixes_32s_4k(SA, omp_block_start,
                                                         omp_block_size);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.position = omp_block_start;
        thread_state[omp_thread_num].state.count =
            libsais_partial_sorting_gather_lms_suffixes_32s_4k(
                SA, omp_block_start, omp_block_size) -
            omp_block_start;
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t, position = 0;
        for (t = 0; t < omp_num_threads; ++t) {
          if (t > 0 && thread_state[t].state.count > 0) {
            memmove(&SA[position], &SA[thread_state[t].state.position],
                    (size_t)thread_state[t].state.count * sizeof(sa_sint_t));
          }

          position += thread_state[t].state.count;
        }
      }
    }
#endif
  }
}

static void libsais_partial_sorting_gather_lms_suffixes_32s_1k_omp(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_RANGE parallel_range,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = parallel_range.length;
  sa_sint_t threads = parallel_range.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : length - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_partial_sorting_gather_lms_suffixes_32s_1k(SA, omp_block_start,
                                                         omp_block_size);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.position = omp_block_start;
        thread_state[omp_thread_num].state.count =
            libsais_partial_sorting_gather_lms_suffixes_32s_1k(
                SA, omp_block_start, omp_block_size) -
            omp_block_start;
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t, position = 0;
        for (t = 0; t < omp_num_threads; ++t) {
          if (t > 0 && thread_state[t].state.count > 0) {
            memmove(&SA[position], &SA[thread_state[t].state.position],
                    (size_t)thread_state[t].state.count * sizeof(sa_sint_t));
          }

          position += thread_state[t].state.count;
        }
      }
    }
#endif
  }
}

static void libsais_induce_partial_order_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t flags,
    sa_sint_t *RESTRICT buckets, sa_sint_t first_lms_suffix,
    sa_sint_t left_suffixes_count, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  memset(&buckets[(size_t)2 * ALPHABET_SIZE], 0,
         (size_t)2 * ALPHABET_SIZE * sizeof(sa_sint_t));

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
    buckets[((size_t)4 * ALPHABET_SIZE) + BUCKETS_INDEX2(0, 1)] =
        buckets[((size_t)4 * ALPHABET_SIZE) + BUCKETS_INDEX2(1, 1)] - 1;
    libsais_flip_suffix_markers_omp(
        SA, (LIBSAIS_PARALLEL_SPAN){
                .span_length =
                    buckets[((size_t)4 * ALPHABET_SIZE) + BUCKETS_INDEX2(0, 1)],
                .threads = threads,
            });
  }

  sa_sint_t group_number = libsais_partial_sorting_scan_left_to_right_8u_omp(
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
  libsais_partial_sorting_shift_markers_8u_omp(SA, length, buckets, threads);

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
    libsais_partial_gsa_scan_right_to_left_8u_omp(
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

    if (text[first_lms_suffix] == 0) {
      memmove(&SA[1], &SA[0],
              (size_t)(buckets[BUCKETS_INDEX2(1, 1)] - 1) * sizeof(sa_sint_t));
      SA[0] = libsais_sa_or(first_lms_suffix, SAINT_MIN);
    }

    buckets[BUCKETS_INDEX2(0, 1)] = 0;
  } else {
    libsais_partial_sorting_scan_right_to_left_8u_omp(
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
}

static void libsais_induce_partial_order_32s_6k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT buckets,
    sa_sint_t first_lms_suffix, sa_sint_t left_suffixes_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  sa_sint_t group_number =
      libsais_partial_sorting_scan_left_to_right_32s_6k_omp(
          text, SA, length, buckets, left_suffixes_count,
          (LIBSAIS_PARALLEL_GROUP){
              .group_number = 0,
              .threads = threads,
          },
          thread_state);
  libsais_partial_sorting_shift_markers_32s_6k_omp(SA, alphabet_size, buckets,
                                                   threads);
  libsais_partial_sorting_shift_buckets_32s_6k(alphabet_size, buckets);
  libsais_partial_sorting_scan_right_to_left_32s_6k_omp(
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

static void libsais_induce_partial_order_32s_4k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(buckets, 0, 2 * (size_t)alphabet_size * sizeof(sa_sint_t));

  sa_sint_t group_number =
      libsais_partial_sorting_scan_left_to_right_32s_4k_omp(
          text, SA, length, alphabet_size, buckets,
          (LIBSAIS_PARALLEL_GROUP){
              .group_number = 0,
              .threads = threads,
          },
          thread_state);
  libsais_partial_sorting_shift_markers_32s_4k(SA, length);
  libsais_partial_sorting_scan_right_to_left_32s_4k_omp(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_GROUP){
          .group_number = group_number,
          .threads = threads,
      },
      thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_4k_omp(
      SA,
      (LIBSAIS_PARALLEL_RANGE){
          .length = length,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_2k_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_partial_sorting_scan_left_to_right_32s_1k_omp(
      text, SA, length, &buckets[1 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_partial_sorting_scan_right_to_left_32s_1k_omp(
      text, SA, length, &buckets[0 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_partial_sorting_gather_lms_suffixes_32s_1k_omp(
      SA,
      (LIBSAIS_PARALLEL_RANGE){
          .length = length,
          .threads = threads,
      },
      thread_state);
}

static void libsais_induce_partial_order_32s_1k_omp(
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
  libsais_partial_sorting_scan_left_to_right_32s_1k_omp(
      text, SA, length, buckets, threads, thread_state);

  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);
  libsais_partial_sorting_scan_right_to_left_32s_1k_omp(
      text, SA, length, buckets, threads, thread_state);

  libsais_partial_sorting_gather_lms_suffixes_32s_1k_omp(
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

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 3;
       index < other_index; index += 4) {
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

  for (other_index += prefetch_distance + 3; index < other_index; index += 1) {
    sa_sint_t suffix_position = SA[index];
    SAm[((sa_uint_t)libsais_sa_and(suffix_position, SAINT_MAX) >> 1U)] =
        libsais_sa_or(name, SAINT_MIN);
    name += suffix_position < 0;
  }

  return name;
}

static fast_sint_t libsais_gather_marked_lms_suffixes(
    sa_sint_t *RESTRICT SA, LIBSAIS_MARKED_RANGE marked,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  sa_sint_t suffix_count = marked.suffix_count;
  fast_sint_t span_length = marked.span_length;

  const fast_sint_t prefetch_distance = 64;

  span_length -= 1;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = (fast_sint_t)suffix_count + omp_block_start + omp_block_size - 1,
      other_index = (fast_sint_t)suffix_count + omp_block_start + 3;
       index >= other_index; index -= 4) {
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

  for (other_index -= 3; index >= other_index; index -= 1) {
    sa_sint_t suffix_value = SA[index];
    SA[span_length] = libsais_sa_and(suffix_value, SAINT_MAX);
    span_length -= suffix_value < 0;
  }

  span_length += 1;

  return span_length;
}

static sa_sint_t libsais_renumber_lms_suffixes_8u_omp(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  sa_sint_t name = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  suffix_count >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        libsais_fast_round_down_16(suffix_count / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : suffix_count - omp_block_start;

    if (omp_num_threads == 1) {
      name = libsais_renumber_lms_suffixes_8u(SA,
                                              (LIBSAIS_NAMING_STATE){
                                                  .suffix_count = suffix_count,
                                                  .name = 0,
                                              },
                                              (LIBSAIS_BLOCK_RANGE){
                                                  .start = omp_block_start,
                                                  .size = omp_block_size,
                                              });
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_count_negative_marked_suffixes(SA, omp_block_start,
                                                   omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, count = 0;
        for (t = 0; t < omp_thread_num; ++t) {
          count += thread_state[t].state.count;
        }

        if (omp_thread_num == omp_num_threads - 1) {
          name = (sa_sint_t)(count + thread_state[omp_thread_num].state.count);
        }

        libsais_renumber_lms_suffixes_8u(SA,
                                         (LIBSAIS_NAMING_STATE){
                                             .suffix_count = suffix_count,
                                             .name = (sa_sint_t)count,
                                         },
                                         (LIBSAIS_BLOCK_RANGE){
                                             .start = omp_block_start,
                                             .size = omp_block_size,
                                         });
      }
    }
#endif
  }

  return name;
}

static void libsais_gather_marked_lms_suffixes_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    LIBSAIS_PARALLEL_WORKSPACE parallel_workspace,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t fs = parallel_workspace.fs;
  sa_sint_t threads = parallel_workspace.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 131072)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = libsais_fast_round_down_16(
        (fast_sint_t)((fast_uint_t)length >> 1U) / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : ((fast_sint_t)((fast_uint_t)length >> 1U)) - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_gather_marked_lms_suffixes(
          SA,
          (LIBSAIS_MARKED_RANGE){
              .suffix_count = suffix_count,
              .span_length = (fast_sint_t)length + (fast_sint_t)fs,
          },
          omp_block_start, omp_block_size);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        if (omp_thread_num < omp_num_threads - 1) {
          thread_state[omp_thread_num].state.position =
              libsais_gather_marked_lms_suffixes(
                  SA,
                  (LIBSAIS_MARKED_RANGE){
                      .suffix_count = suffix_count,
                      .span_length = (fast_sint_t)suffix_count +
                                     omp_block_start + omp_block_size,
                  },
                  omp_block_start, omp_block_size);
          thread_state[omp_thread_num].state.count =
              (fast_sint_t)suffix_count + omp_block_start + omp_block_size -
              thread_state[omp_thread_num].state.position;
        } else {
          thread_state[omp_thread_num].state.position =
              libsais_gather_marked_lms_suffixes(
                  SA,
                  (LIBSAIS_MARKED_RANGE){
                      .suffix_count = suffix_count,
                      .span_length = (fast_sint_t)length + (fast_sint_t)fs,
                  },
                  omp_block_start, omp_block_size);
          thread_state[omp_thread_num].state.count =
              (fast_sint_t)length + (fast_sint_t)fs -
              thread_state[omp_thread_num].state.position;
        }
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t, position = (fast_sint_t)length + (fast_sint_t)fs;

        for (t = omp_num_threads - 1; t >= 0; --t) {
          position -= thread_state[t].state.count;
          if (t != omp_num_threads - 1 && thread_state[t].state.count > 0) {
            memmove(&SA[position], &SA[thread_state[t].state.position],
                    (size_t)thread_state[t].state.count * sizeof(sa_sint_t));
          }
        }
      }
    }
#endif
  }
}

static sa_sint_t libsais_renumber_and_gather_lms_suffixes_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t fs, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(&SA[suffix_count], 0, ((size_t)length >> 1U) * sizeof(sa_sint_t));

  sa_sint_t name =
      libsais_renumber_lms_suffixes_8u_omp(SA,
                                           (LIBSAIS_PARALLEL_SUFFIXES){
                                               .suffix_count = suffix_count,
                                               .threads = threads,
                                           },
                                           thread_state);
  if (name < suffix_count) {
    libsais_gather_marked_lms_suffixes_omp(SA, length, suffix_count,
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

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t p0 = 0;
  sa_sint_t p1 = 0;
  sa_sint_t p2 = 0;
  sa_sint_t p3 = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 3;
       index < other_index; index += 4) {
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

  for (other_index += prefetch_distance + 3; index < other_index; index += 1) {
    p2 = p3;
    p3 = SA[index];
    SAm[((sa_uint_t)(SA[index] = libsais_sa_and(p3, SAINT_MAX)) >> 1U)] =
        libsais_sa_or(name, libsais_sa_and(libsais_sa_and(p3, p2), SAINT_MIN));
    name += p3 < 0;
  }

  return name;
}

static void libsais_mark_distinct_lms_suffixes_32s(sa_sint_t *RESTRICT SA,
                                                   sa_sint_t suffix_count,
                                                   fast_sint_t omp_block_start,
                                                   fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t p0 = 0;
  sa_sint_t p1 = 0;
  sa_sint_t p2 = 0;
  sa_sint_t p3 = 0;
  for (index = (fast_sint_t)suffix_count + omp_block_start,
      other_index =
           (fast_sint_t)suffix_count + omp_block_start + omp_block_size - 3;
       index < other_index; index += 4) {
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

  for (other_index += 3; index < other_index; index += 1) {
    p2 = p3;
    p3 = SA[index];
    SA[index] = libsais_sa_and(p3, libsais_sa_or(p2, SAINT_MAX));
    p3 = (p3 == 0) ? p2 : p3;
  }
}

static void libsais_clamp_lms_suffixes_length_32s(sa_sint_t *RESTRICT SA,
                                                  sa_sint_t suffix_count,
                                                  LIBSAIS_BLOCK_RANGE block) {
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - 3;
       index < other_index; index += 4) {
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

  for (other_index += 3; index < other_index; index += 1) {
    SAm[index] = libsais_sa_and((SAm[index] < 0 ? SAm[index] : 0), SAINT_MAX);
  }
}

static sa_sint_t libsais_renumber_distinct_lms_suffixes_32s_4k_omp(
    sa_sint_t *RESTRICT SA, LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  sa_sint_t name = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  suffix_count >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        libsais_fast_round_down_16(suffix_count / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : suffix_count - omp_block_start;

    if (omp_num_threads == 1) {
      name = libsais_renumber_distinct_lms_suffixes_32s_4k(
          SA,
          (LIBSAIS_NAMING_STATE){
              .suffix_count = suffix_count,
              .name = 1,
          },
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_count_negative_marked_suffixes(SA, omp_block_start,
                                                   omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, count = 1;
        for (t = 0; t < omp_thread_num; ++t) {
          count += thread_state[t].state.count;
        }

        if (omp_thread_num == omp_num_threads - 1) {
          name = (sa_sint_t)(count + thread_state[omp_thread_num].state.count);
        }

        libsais_renumber_distinct_lms_suffixes_32s_4k(
            SA,
            (LIBSAIS_NAMING_STATE){
                .suffix_count = suffix_count,
                .name = (sa_sint_t)count,
            },
            (LIBSAIS_BLOCK_RANGE){
                .start = omp_block_start,
                .size = omp_block_size,
            });
      }
    }
#endif
  }

  return name - 1;
}

static void libsais_mark_distinct_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 131072)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride = libsais_fast_round_down_16(
        (fast_sint_t)((fast_uint_t)length >> 1U) / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : ((fast_sint_t)((fast_uint_t)length >> 1U)) - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = (fast_sint_t)((fast_uint_t)length >> 1U);
#endif
    libsais_mark_distinct_lms_suffixes_32s(SA, suffix_count, omp_block_start,
                                           omp_block_size);
  }
}

static void libsais_clamp_lms_suffixes_length_32s_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 131072)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride = libsais_fast_round_down_16(
        (fast_sint_t)((fast_uint_t)length >> 1U) / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : ((fast_sint_t)((fast_uint_t)length >> 1U)) - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = (fast_sint_t)((fast_uint_t)length >> 1U);
#endif
    libsais_clamp_lms_suffixes_length_32s(SA, suffix_count,
                                          (LIBSAIS_BLOCK_RANGE){
                                              .start = omp_block_start,
                                              .size = omp_block_size,
                                          });
  }
}

static sa_sint_t libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  memset(&SA[suffix_count], 0, ((size_t)length >> 1U) * sizeof(sa_sint_t));

  sa_sint_t name = libsais_renumber_distinct_lms_suffixes_32s_4k_omp(
      SA,
      (LIBSAIS_PARALLEL_SUFFIXES){
          .suffix_count = suffix_count,
          .threads = threads,
      },
      thread_state);
  if (name < suffix_count) {
    libsais_mark_distinct_lms_suffixes_32s_omp(SA, length,
                                               (LIBSAIS_PARALLEL_SUFFIXES){
                                                   .suffix_count = suffix_count,
                                                   .threads = threads,
                                               });
  }

  return name;
}

static sa_sint_t libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_omp(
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
        other_index = (fast_sint_t)length - 1 - prefetch_distance - 3;
         index < other_index; index += 4) {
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

    for (other_index += prefetch_distance + 3; index < other_index;
         index += 1) {
      SAm[((sa_uint_t)SA[index] >> 1U)] =
          SA[index + 1] - SA[index] + 1 + SAINT_MIN;
    }

    SAm[((sa_uint_t)SA[length - 1] >> 1U)] = 1 + SAINT_MIN;
  }

  {
    libsais_clamp_lms_suffixes_length_32s_omp(SA, length,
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
    libsais_mark_distinct_lms_suffixes_32s_omp(SA, length,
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
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm = &SA[length - suffix_count];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 3;
       index < other_index; index += 4) {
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

  for (other_index += prefetch_distance + 3; index < other_index; index += 1) {
    SA[index] = SAnm[SA[index]];
  }
}

static void libsais_reconstruct_lms_suffixes_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  suffix_count >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride =
        libsais_fast_round_down_16(suffix_count / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : suffix_count - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = suffix_count;
#endif

    libsais_reconstruct_lms_suffixes(SA, length, suffix_count,
                                     (LIBSAIS_BLOCK_RANGE){
                                         .start = omp_block_start,
                                         .size = omp_block_size,
                                     });
  }
}

static void
libsais_place_lms_suffixes_interval_8u(sa_sint_t *RESTRICT SA, sa_sint_t length,
                                       LIBSAIS_SUFFIX_OPTIONS suffix_options,
                                       sa_sint_t *RESTRICT buckets) {
  sa_sint_t suffix_count = suffix_options.suffix_count;
  sa_sint_t flags = suffix_options.flags;

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
    buckets[(size_t)7 * ALPHABET_SIZE]--;
  }

  {
    const sa_sint_t *RESTRICT bucket_end = &buckets[(size_t)7 * ALPHABET_SIZE];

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

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
    buckets[(size_t)7 * ALPHABET_SIZE]++;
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
  for (index = (fast_sint_t)suffix_count - 1; index >= prefetch_distance + 3;
       index -= 4) {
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
      &buckets[5 * (fast_sint_t)alphabet_size];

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
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 1;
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
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 1;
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

static void libsais_final_sorting_scan_left_to_right_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - prefetch_distance - 1;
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

  for (other_index += prefetch_distance + 1; index < other_index; index += 1) {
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

static void libsais_final_sorting_scan_left_to_right_32s(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start, other_index = omp_block_start + omp_block_size -
                                              (2 * prefetch_distance) - 1;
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

#ifdef LIBSAIS_OPENMP

static fast_sint_t libsais_final_bwt_scan_left_to_right_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const uint8_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const uint8_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[i + 0];
    SA[i + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      SA[i + 0] = libsais_sa_or((sa_sint_t)T[p0], SAINT_MIN);
      buckets[cache[count].symbol = T[p0]]++;
      cache[count++].index =
          libsais_sa_or(p0, libsais_sa_marker(T[p0 - (p0 > 0)] < T[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[i + 1];
    SA[i + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      SA[i + 1] = libsais_sa_or((sa_sint_t)T[p1], SAINT_MIN);
      buckets[cache[count].symbol = T[p1]]++;
      cache[count++].index =
          libsais_sa_or(p1, libsais_sa_marker(T[p1 - (p1 > 0)] < T[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t p = SA[i];
    SA[i] = libsais_sa_and(p, SAINT_MAX);
    if (p > 0) {
      p--;
      SA[i] = libsais_sa_or((sa_sint_t)T[p], SAINT_MIN);
      buckets[cache[count].symbol = T[p]]++;
      cache[count++].index = p | (sa_sint_t)((sa_uint_t)(T[p - (p > 0)] < T[p])
                                             << (unsigned)(SAINT_BIT - 1));
    }
  }

  return count;
}

static fast_sint_t libsais_final_sorting_scan_left_to_right_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const uint8_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const uint8_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[i + 0];
    SA[i + 0] = libsais_sa_xor(p0, SAINT_MIN);
    if (p0 > 0) {
      p0--;
      buckets[cache[count].symbol = T[p0]]++;
      cache[count++].index =
          libsais_sa_or(p0, libsais_sa_marker(T[p0 - (p0 > 0)] < T[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[i + 1];
    SA[i + 1] = libsais_sa_xor(p1, SAINT_MIN);
    if (p1 > 0) {
      p1--;
      buckets[cache[count].symbol = T[p1]]++;
      cache[count++].index =
          libsais_sa_or(p1, libsais_sa_marker(T[p1 - (p1 > 0)] < T[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t p = SA[i];
    SA[i] = libsais_sa_xor(p, SAINT_MIN);
    if (p > 0) {
      p--;
      buckets[cache[count].symbol = T[p]]++;
      cache[count++].index = p | (sa_sint_t)((sa_uint_t)(T[p - (p > 0)] < T[p])
                                             << (unsigned)(SAINT_BIT - 1));
    }
  }

  return count;
}

static void libsais_final_order_scan_left_to_right_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = 0, j = count - 3; i < j; i += 4) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    SA[buckets[cache[i + 0].symbol]++] = cache[i + 0].index;
    SA[buckets[cache[i + 1].symbol]++] = cache[i + 1].index;
    SA[buckets[cache[i + 2].symbol]++] = cache[i + 2].index;
    SA[buckets[cache[i + 3].symbol]++] = cache[i + 3].index;
  }

  for (j += 3; i < j; i += 1) {
    SA[buckets[cache[i].symbol]++] = cache[i].index;
  }
}

static void libsais_final_bwt_aux_scan_left_to_right_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t rm, sa_sint_t *RESTRICT I,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t count) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = 0, j = count - 3; i < j; i += 4) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    SA[buckets[cache[i + 0].symbol]++] = cache[i + 0].index;
    if ((cache[i + 0].index & rm) == 0) {
      I[(cache[i + 0].index & SAINT_MAX) / (rm + 1)] =
          buckets[cache[i + 0].symbol];
    }
    SA[buckets[cache[i + 1].symbol]++] = cache[i + 1].index;
    if ((cache[i + 1].index & rm) == 0) {
      I[(cache[i + 1].index & SAINT_MAX) / (rm + 1)] =
          buckets[cache[i + 1].symbol];
    }
    SA[buckets[cache[i + 2].symbol]++] = cache[i + 2].index;
    if ((cache[i + 2].index & rm) == 0) {
      I[(cache[i + 2].index & SAINT_MAX) / (rm + 1)] =
          buckets[cache[i + 2].symbol];
    }
    SA[buckets[cache[i + 3].symbol]++] = cache[i + 3].index;
    if ((cache[i + 3].index & rm) == 0) {
      I[(cache[i + 3].index & SAINT_MAX) / (rm + 1)] =
          buckets[cache[i + 3].symbol];
    }
  }

  for (j += 3; i < j; i += 1) {
    SA[buckets[cache[i].symbol]++] = cache[i].index;
    if ((cache[i].index & rm) == 0) {
      I[(cache[i].index & SAINT_MAX) / (rm + 1)] = buckets[cache[i].symbol];
    }
  }
}

static void libsais_final_sorting_scan_left_to_right_32s_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    SA[i + 0] = libsais_sa_xor(p0, SAINT_MIN);
    if (p0 > 0) {
      p0--;
      cache[i + 0].index =
          libsais_sa_or(p0, libsais_sa_marker(T[p0 - (p0 > 0)] < T[p0],
                                              (unsigned)(SAINT_BIT - 1)));
      symbol0 = T[p0];
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    SA[i + 1] = libsais_sa_xor(p1, SAINT_MIN);
    if (p1 > 0) {
      p1--;
      cache[i + 1].index =
          libsais_sa_or(p1, libsais_sa_marker(T[p1 - (p1 > 0)] < T[p1],
                                              (unsigned)(SAINT_BIT - 1)));
      symbol1 = T[p1];
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    SA[i] = libsais_sa_xor(p, SAINT_MIN);
    if (p > 0) {
      p--;
      cache[i].index = p | (sa_sint_t)((sa_uint_t)(T[p - (p > 0)] < T[p])
                                       << (unsigned)(SAINT_BIT - 1));
      symbol = T[p];
    }
    cache[i].symbol = symbol;
  }
}

static void libsais_final_sorting_scan_left_to_right_32s_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT induction_bucket,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j, omp_block_end = omp_block_start + omp_block_size;
  for (i = omp_block_start, j = omp_block_end - prefetch_distance - 1; i < j;
       i += 2) {
    libsais_prefetchw(&cache[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i + prefetch_distance + 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Is0);
    sa_sint_t s1 = cache[i + prefetch_distance + 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Is1);

    sa_sint_t v0 = cache[i + 0].symbol;
    if (v0 >= 0) {
      cache[i + 0].symbol = induction_bucket[v0]++;
      if (cache[i + 0].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 0].symbol, np = cache[i + 0].index;
        cache[i + 0].index = libsais_sa_xor(np, SAINT_MIN);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] < T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }

    sa_sint_t v1 = cache[i + 1].symbol;
    if (v1 >= 0) {
      cache[i + 1].symbol = induction_bucket[v1]++;
      if (cache[i + 1].symbol < omp_block_end) {
        sa_sint_t ni = cache[i + 1].symbol, np = cache[i + 1].index;
        cache[i + 1].index = libsais_sa_xor(np, SAINT_MIN);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] < T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      cache[i].symbol = induction_bucket[v]++;
      if (cache[i].symbol < omp_block_end) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        cache[i].index = libsais_sa_xor(np, SAINT_MIN);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] < T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }
  }
}

static void libsais_final_bwt_scan_left_to_right_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_bwt_scan_left_to_right_8u(T, SA, induction_bucket,
                                              omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_bwt_scan_left_to_right_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = 0; t < omp_num_threads; ++t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A + B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_order_scan_left_to_right_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_bwt_aux_scan_left_to_right_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t rm, sa_sint_t *RESTRICT I, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_bwt_aux_scan_left_to_right_8u(
          T, SA, rm, I, induction_bucket, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_bwt_scan_left_to_right_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = 0; t < omp_num_threads; ++t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A + B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_bwt_aux_scan_left_to_right_8u_block_place(
            SA, rm, I, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_sorting_scan_left_to_right_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_sorting_scan_left_to_right_8u(
          T, SA, induction_bucket, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_sorting_scan_left_to_right_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = 0; t < omp_num_threads; ++t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A + B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_order_scan_left_to_right_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_sorting_scan_left_to_right_32s_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_sorting_scan_left_to_right_32s(
          T, SA, buckets, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_final_sorting_scan_left_to_right_32s_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_final_sorting_scan_left_to_right_32s_block_sort(
            T, buckets, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }
}

#endif

static void libsais_final_bwt_scan_left_to_right_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_FAST_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  SA[induction_bucket[text[(sa_sint_t)length - 1]]++] = libsais_sa_or(
      (sa_sint_t)length - 1, libsais_sa_marker(text[(sa_sint_t)length - 2] <
                                                   text[(sa_sint_t)length - 1],
                                               (unsigned)(SAINT_BIT - 1)));

  if (threads == 1 || length < 65536) {
    libsais_final_bwt_scan_left_to_right_8u(text, SA, induction_bucket, 0,
                                            length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = 0; block_start < length;) {
      if (SA[block_start] == 0) {
        block_start++;
      } else {
        fast_sint_t block_max_end =
            block_start +
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end > length) {
          block_max_end = length;
        }
        fast_sint_t block_end = block_start + 1;
        while (block_end < block_max_end && SA[block_end] != 0) {
          block_end++;
        }
        fast_sint_t block_size = block_end - block_start;

        if (block_size < 32) {
          for (; block_start < block_end; block_start += 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0) {
              p--;
              SA[block_start] = libsais_sa_or((sa_sint_t)text[p], SAINT_MIN);
              SA[induction_bucket[text[p]]++] =
                  p | (sa_sint_t)((sa_uint_t)(text[p - (p > 0)] < text[p])
                                  << (unsigned)(SAINT_BIT - 1));
            }
          }
        } else {
          libsais_final_bwt_scan_left_to_right_8u_block_omp(
              text, SA, alphabet_size, induction_bucket, block_start,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_bwt_aux_scan_left_to_right_8u_omp(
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

  if (threads == 1 || length < 65536) {
    libsais_final_bwt_aux_scan_left_to_right_8u(text, SA, rm, sample_indices,
                                                induction_bucket, 0, length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = 0; block_start < length;) {
      if (SA[block_start] == 0) {
        block_start++;
      } else {
        fast_sint_t block_max_end =
            block_start +
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end > length) {
          block_max_end = length;
        }
        fast_sint_t block_end = block_start + 1;
        while (block_end < block_max_end && SA[block_end] != 0) {
          block_end++;
        }
        fast_sint_t block_size = block_end - block_start;

        if (block_size < 32) {
          for (; block_start < block_end; block_start += 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0) {
              p--;
              SA[block_start] = libsais_sa_or((sa_sint_t)text[p], SAINT_MIN);
              SA[induction_bucket[text[p]]++] =
                  p | (sa_sint_t)((sa_uint_t)(text[p - (p > 0)] < text[p])
                                  << (unsigned)(SAINT_BIT - 1));
              if (libsais_sa_and(p, rm) == 0) {
                sample_indices[p / (rm + 1)] = induction_bucket[text[p]];
              }
            }
          }
        } else {
          libsais_final_bwt_aux_scan_left_to_right_8u_block_omp(
              text, SA, alphabet_size, rm, sample_indices, induction_bucket,
              block_start, block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_sorting_scan_left_to_right_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_FAST_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  SA[induction_bucket[text[(sa_sint_t)length - 1]]++] = libsais_sa_or(
      (sa_sint_t)length - 1, libsais_sa_marker(text[(sa_sint_t)length - 2] <
                                                   text[(sa_sint_t)length - 1],
                                               (unsigned)(SAINT_BIT - 1)));

  if (threads == 1 || length < 65536) {
    libsais_final_sorting_scan_left_to_right_8u(text, SA, induction_bucket, 0,
                                                length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = 0; block_start < length;) {
      if (SA[block_start] == 0) {
        block_start++;
      } else {
        fast_sint_t block_max_end =
            block_start +
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end > length) {
          block_max_end = length;
        }
        fast_sint_t block_end = block_start + 1;
        while (block_end < block_max_end && SA[block_end] != 0) {
          block_end++;
        }
        fast_sint_t block_size = block_end - block_start;

        if (block_size < 32) {
          for (; block_start < block_end; block_start += 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_xor(p, SAINT_MIN);
            if (p > 0) {
              p--;
              SA[induction_bucket[text[p]]++] =
                  p | (sa_sint_t)((sa_uint_t)(text[p - (p > 0)] < text[p])
                                  << (unsigned)(SAINT_BIT - 1));
            }
          }
        } else {
          libsais_final_sorting_scan_left_to_right_8u_block_omp(
              text, SA, alphabet_size, induction_bucket, block_start,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_sorting_scan_left_to_right_32s_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  SA[induction_bucket[text[length - 1]]++] = libsais_sa_or(
      length - 1, libsais_sa_marker(text[length - 2] < text[length - 1],
                                    (unsigned)(SAINT_BIT - 1)));

  if (threads == 1 || length < 65536) {
    libsais_final_sorting_scan_left_to_right_32s(text, SA, induction_bucket, 0,
                                                 length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = 0; block_start < length; block_start = block_end) {
      block_end =
          block_start + (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end > length) {
        block_end = length;
      }

      libsais_final_sorting_scan_left_to_right_32s_block_omp(
          text, SA, induction_bucket, thread_state[0].state.cache, block_start,
          block_end - block_start, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
}

static sa_sint_t libsais_final_bwt_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t scan_index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t index = -1;
  for (scan_index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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

static void libsais_final_sorting_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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

  for (other_index -= prefetch_distance + 1; index >= other_index; index -= 1) {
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

static void libsais_final_gsa_scan_right_to_left_8u(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + prefetch_distance + 1;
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
    if (p0 > 0 && text[p0 - 1] > 0) {
      p0--;
      SA[--induction_bucket[text[p0]]] =
          libsais_sa_or(p0, libsais_sa_marker(text[p0 - (p0 > 0)] > text[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[index - 1];
    SA[index - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0 && text[p1 - 1] > 0) {
      p1--;
      SA[--induction_bucket[text[p1]]] =
          libsais_sa_or(p1, libsais_sa_marker(text[p1 - (p1 > 0)] > text[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (other_index -= prefetch_distance + 1; index >= other_index; index -= 1) {
    sa_sint_t suffix_position = SA[index];
    SA[index] = libsais_sa_and(suffix_position, SAINT_MAX);
    if (suffix_position > 0 && text[suffix_position - 1] > 0) {
      suffix_position--;
      SA[--induction_bucket[text[suffix_position]]] = libsais_sa_or(
          suffix_position,
          libsais_sa_marker(text[suffix_position - (suffix_position > 0)] >
                                text[suffix_position],
                            (unsigned)(SAINT_BIT - 1)));
    }
  }
}

static void libsais_final_sorting_scan_right_to_left_32s(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = omp_block_start + omp_block_size - 1,
      other_index = omp_block_start + (2 * prefetch_distance) + 1;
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

#ifdef LIBSAIS_OPENMP

static fast_sint_t libsais_final_bwt_scan_right_to_left_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&SA[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i - prefetch_distance - 0];
    const uint8_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i - prefetch_distance - 1];
    const uint8_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[i - 0];
    SA[i - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      uint8_t c0 = T[p0 - (p0 > 0)], c1 = T[p0];
      SA[i - 0] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count++].index = (c0 <= c1) ? p0 : t;
    }
    sa_sint_t p1 = SA[i - 1];
    SA[i - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      uint8_t c0 = T[p1 - (p1 > 0)], c1 = T[p1];
      SA[i - 1] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count++].index = (c0 <= c1) ? p1 : t;
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t p = SA[i];
    SA[i] = libsais_sa_and(p, SAINT_MAX);
    if (p > 0) {
      p--;
      uint8_t c0 = T[p - (p > 0)], c1 = T[p];
      SA[i] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count++].index = (c0 <= c1) ? p : t;
    }
  }

  return count;
}

static fast_sint_t libsais_final_bwt_aux_scan_right_to_left_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&SA[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i - prefetch_distance - 0];
    const uint8_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i - prefetch_distance - 1];
    const uint8_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[i - 0];
    SA[i - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      uint8_t c0 = T[p0 - (p0 > 0)], c1 = T[p0];
      SA[i - 0] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count].index = (c0 <= c1) ? p0 : t;
      cache[count + 1].index = p0;
      count += 2;
    }
    sa_sint_t p1 = SA[i - 1];
    SA[i - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      uint8_t c0 = T[p1 - (p1 > 0)], c1 = T[p1];
      SA[i - 1] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count].index = (c0 <= c1) ? p1 : t;
      cache[count + 1].index = p1;
      count += 2;
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t p = SA[i];
    SA[i] = libsais_sa_and(p, SAINT_MAX);
    if (p > 0) {
      p--;
      uint8_t c0 = T[p - (p > 0)], c1 = T[p];
      SA[i] = c1;
      sa_sint_t t = c0 | SAINT_MIN;
      buckets[cache[count].symbol = c1]++;
      cache[count].index = (c0 <= c1) ? p : t;
      cache[count + 1].index = p;
      count += 2;
    }
  }

  return count;
}

static fast_sint_t libsais_final_sorting_scan_right_to_left_8u_block_prepare(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t omp_block_start, fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  memset(buckets, 0, (size_t)k * sizeof(sa_sint_t));

  fast_sint_t i, j, count = 0;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&SA[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i - prefetch_distance - 0];
    const uint8_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i - prefetch_distance - 1];
    const uint8_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    sa_sint_t p0 = SA[i - 0];
    SA[i - 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      buckets[cache[count].symbol = T[p0]]++;
      cache[count++].index =
          libsais_sa_or(p0, libsais_sa_marker(T[p0 - (p0 > 0)] > T[p0],
                                              (unsigned)(SAINT_BIT - 1)));
    }
    sa_sint_t p1 = SA[i - 1];
    SA[i - 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      buckets[cache[count].symbol = T[p1]]++;
      cache[count++].index =
          libsais_sa_or(p1, libsais_sa_marker(T[p1 - (p1 > 0)] > T[p1],
                                              (unsigned)(SAINT_BIT - 1)));
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t p = SA[i];
    SA[i] = libsais_sa_and(p, SAINT_MAX);
    if (p > 0) {
      p--;
      buckets[cache[count].symbol = T[p]]++;
      cache[count++].index = p | (sa_sint_t)((sa_uint_t)(T[p - (p > 0)] > T[p])
                                             << (unsigned)(SAINT_BIT - 1));
    }
  }

  return count;
}

static void libsais_final_order_scan_right_to_left_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = 0, j = count - 3; i < j; i += 4) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    SA[--buckets[cache[i + 0].symbol]] = cache[i + 0].index;
    SA[--buckets[cache[i + 1].symbol]] = cache[i + 1].index;
    SA[--buckets[cache[i + 2].symbol]] = cache[i + 2].index;
    SA[--buckets[cache[i + 3].symbol]] = cache[i + 3].index;
  }

  for (j += 3; i < j; i += 1) {
    SA[--buckets[cache[i].symbol]] = cache[i].index;
  }
}

static void libsais_final_gsa_scan_right_to_left_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t *RESTRICT buckets,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t count) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = 0, j = count - 3; i < j; i += 4) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    if (cache[i + 0].symbol > 0) {
      SA[--buckets[cache[i + 0].symbol]] = cache[i + 0].index;
    }
    if (cache[i + 1].symbol > 0) {
      SA[--buckets[cache[i + 1].symbol]] = cache[i + 1].index;
    }
    if (cache[i + 2].symbol > 0) {
      SA[--buckets[cache[i + 2].symbol]] = cache[i + 2].index;
    }
    if (cache[i + 3].symbol > 0) {
      SA[--buckets[cache[i + 3].symbol]] = cache[i + 3].index;
    }
  }

  for (j += 3; i < j; i += 1) {
    if (cache[i].symbol > 0) {
      SA[--buckets[cache[i].symbol]] = cache[i].index;
    }
  }
}

static void libsais_final_bwt_aux_scan_right_to_left_8u_block_place(
    sa_sint_t *RESTRICT SA, sa_sint_t rm, sa_sint_t *RESTRICT I,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t count) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = 0, j = count - 6; i < j; i += 8) {
    libsais_prefetchr(&cache[i + prefetch_distance]);

    SA[--buckets[cache[i + 0].symbol]] = cache[i + 0].index;
    if ((cache[i + 1].index & rm) == 0) {
      I[cache[i + 1].index / (rm + 1)] = buckets[cache[i + 0].symbol] + 1;
    }
    SA[--buckets[cache[i + 2].symbol]] = cache[i + 2].index;
    if ((cache[i + 3].index & rm) == 0) {
      I[cache[i + 3].index / (rm + 1)] = buckets[cache[i + 2].symbol] + 1;
    }
    SA[--buckets[cache[i + 4].symbol]] = cache[i + 4].index;
    if ((cache[i + 5].index & rm) == 0) {
      I[cache[i + 5].index / (rm + 1)] = buckets[cache[i + 4].symbol] + 1;
    }
    SA[--buckets[cache[i + 6].symbol]] = cache[i + 6].index;
    if ((cache[i + 7].index & rm) == 0) {
      I[cache[i + 7].index / (rm + 1)] = buckets[cache[i + 6].symbol] + 1;
    }
  }

  for (j += 6; i < j; i += 2) {
    SA[--buckets[cache[i].symbol]] = cache[i].index;
    if ((cache[i + 1].index & rm) == 0) {
      I[(cache[i + 1].index & SAINT_MAX) / (rm + 1)] =
          buckets[cache[i].symbol] + 1;
    }
  }
}

static void libsais_final_sorting_scan_right_to_left_32s_block_gather(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 1;
       i < j; i += 2) {
    libsais_prefetchw(&SA[i + (2 * prefetch_distance)]);

    sa_sint_t s0 = SA[i + prefetch_distance + 0];
    const sa_sint_t *Ts0 = &T[s0 > 0 ? s0 : 2];
    libsais_prefetchr(Ts0 - 1);
    libsais_prefetchr(Ts0 - 2);
    sa_sint_t s1 = SA[i + prefetch_distance + 1];
    const sa_sint_t *Ts1 = &T[s1 > 0 ? s1 : 2];
    libsais_prefetchr(Ts1 - 1);
    libsais_prefetchr(Ts1 - 2);

    libsais_prefetchw(&cache[i + prefetch_distance]);

    sa_sint_t symbol0 = SAINT_MIN, p0 = SA[i + 0];
    SA[i + 0] = libsais_sa_and(p0, SAINT_MAX);
    if (p0 > 0) {
      p0--;
      cache[i + 0].index =
          libsais_sa_or(p0, libsais_sa_marker(T[p0 - (p0 > 0)] > T[p0],
                                              (unsigned)(SAINT_BIT - 1)));
      symbol0 = T[p0];
    }
    cache[i + 0].symbol = symbol0;
    sa_sint_t symbol1 = SAINT_MIN, p1 = SA[i + 1];
    SA[i + 1] = libsais_sa_and(p1, SAINT_MAX);
    if (p1 > 0) {
      p1--;
      cache[i + 1].index =
          libsais_sa_or(p1, libsais_sa_marker(T[p1 - (p1 > 0)] > T[p1],
                                              (unsigned)(SAINT_BIT - 1)));
      symbol1 = T[p1];
    }
    cache[i + 1].symbol = symbol1;
  }

  for (j += prefetch_distance + 1; i < j; i += 1) {
    sa_sint_t symbol = SAINT_MIN, p = SA[i];
    SA[i] = libsais_sa_and(p, SAINT_MAX);
    if (p > 0) {
      p--;
      cache[i].index = p | (sa_sint_t)((sa_uint_t)(T[p - (p > 0)] > T[p])
                                       << (unsigned)(SAINT_BIT - 1));
      symbol = T[p];
    }
    cache[i].symbol = symbol;
  }
}

static void libsais_final_sorting_scan_right_to_left_32s_block_sort(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT induction_bucket,
    LIBSAIS_THREAD_CACHE *RESTRICT cache, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t i, j;
  for (i = omp_block_start + omp_block_size - 1,
      j = omp_block_start + prefetch_distance + 1;
       i >= j; i -= 2) {
    libsais_prefetchw(&cache[i - (2 * prefetch_distance)]);

    sa_sint_t s0 = cache[i - prefetch_distance - 0].symbol;
    const sa_sint_t *Is0 = &induction_bucket[s0 > 0 ? s0 : 0];
    libsais_prefetchw(Is0);
    sa_sint_t s1 = cache[i - prefetch_distance - 1].symbol;
    const sa_sint_t *Is1 = &induction_bucket[s1 > 0 ? s1 : 0];
    libsais_prefetchw(Is1);

    sa_sint_t v0 = cache[i - 0].symbol;
    if (v0 >= 0) {
      cache[i - 0].symbol = --induction_bucket[v0];
      if (cache[i - 0].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 0].symbol, np = cache[i - 0].index;
        cache[i - 0].index = libsais_sa_and(np, SAINT_MAX);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] > T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }

    sa_sint_t v1 = cache[i - 1].symbol;
    if (v1 >= 0) {
      cache[i - 1].symbol = --induction_bucket[v1];
      if (cache[i - 1].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i - 1].symbol, np = cache[i - 1].index;
        cache[i - 1].index = libsais_sa_and(np, SAINT_MAX);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] > T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }
  }

  for (j -= prefetch_distance + 1; i >= j; i -= 1) {
    sa_sint_t v = cache[i].symbol;
    if (v >= 0) {
      cache[i].symbol = --induction_bucket[v];
      if (cache[i].symbol >= omp_block_start) {
        sa_sint_t ni = cache[i].symbol, np = cache[i].index;
        cache[i].index = libsais_sa_and(np, SAINT_MAX);
        if (np > 0) {
          np--;
          cache[ni].index =
              np | (sa_sint_t)((sa_uint_t)(T[np - (np > 0)] > T[np])
                               << (unsigned)(SAINT_BIT - 1));
          cache[ni].symbol = T[np];
        }
      }
    }
  }
}

static void libsais_final_bwt_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_bwt_scan_right_to_left_8u(T, SA, induction_bucket,
                                              omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_bwt_scan_right_to_left_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A - B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_order_scan_right_to_left_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_bwt_aux_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t rm, sa_sint_t *RESTRICT I, sa_sint_t *RESTRICT induction_bucket,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_bwt_aux_scan_right_to_left_8u(
          T, SA, rm, I, induction_bucket, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_bwt_aux_scan_right_to_left_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A - B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_bwt_aux_scan_right_to_left_8u_block_place(
            SA, rm, I, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_sorting_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_sorting_scan_right_to_left_8u(
          T, SA, induction_bucket, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_sorting_scan_right_to_left_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A - B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_order_scan_right_to_left_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_gsa_scan_right_to_left_8u_block_omp(
    const uint8_t *RESTRICT T, sa_sint_t *RESTRICT SA, sa_sint_t k,
    sa_sint_t *RESTRICT induction_bucket, fast_sint_t block_start,
    fast_sint_t block_size, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && block_size >= 64 * (k > 256 ? k : 256) &&  \
                         omp_get_dynamic() == 0)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(k);
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_gsa_scan_right_to_left_8u(T, SA, induction_bucket,
                                              omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_final_sorting_scan_right_to_left_8u_block_prepare(
                T, SA, k, thread_state[omp_thread_num].state.buckets,
                thread_state[omp_thread_num].state.cache, omp_block_start,
                omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t;
        for (t = omp_num_threads - 1; t >= 0; --t) {
          sa_sint_t *RESTRICT temp_bucket = thread_state[t].state.buckets;
          fast_sint_t c;
          for (c = 0; c < k; c += 1) {
            sa_sint_t A = induction_bucket[c], B = temp_bucket[c];
            induction_bucket[c] = A - B;
            temp_bucket[c] = A;
          }
        }
      }

#pragma omp barrier

      {
        libsais_final_gsa_scan_right_to_left_8u_block_place(
            SA, thread_state[omp_thread_num].state.buckets,
            thread_state[omp_thread_num].state.cache,
            thread_state[omp_thread_num].state.count);
      }
    }
#endif
  }
}

static void libsais_final_sorting_scan_right_to_left_32s_block_omp(
    const sa_sint_t *RESTRICT T, sa_sint_t *RESTRICT SA,
    sa_sint_t *RESTRICT buckets, LIBSAIS_THREAD_CACHE *RESTRICT cache,
    fast_sint_t block_start, fast_sint_t block_size, sa_sint_t threads) {
#if defined(LIBSAIS_OPENMP)
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  block_size >= 16384)
#endif
  {
#if defined(LIBSAIS_OPENMP)
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(cache);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = (block_size / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : block_size - omp_block_start;

    omp_block_start += block_start;

    if (omp_num_threads == 1) {
      libsais_final_sorting_scan_right_to_left_32s(
          T, SA, buckets, omp_block_start, omp_block_size);
    }
#if defined(LIBSAIS_OPENMP)
    else {
      {
        libsais_final_sorting_scan_right_to_left_32s_block_gather(
            T, SA, cache - block_start, omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        libsais_final_sorting_scan_right_to_left_32s_block_sort(
            T, buckets, cache - block_start, block_start, block_size);
      }

#pragma omp barrier

      {
        libsais_compact_and_place_cached_suffixes(
            SA, cache - block_start, omp_block_start, omp_block_size);
      }
    }
#endif
  }
}

#endif

static sa_sint_t libsais_final_bwt_scan_right_to_left_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  sa_sint_t index = -1;

  if (threads == 1 || length < 65536) {
    index = libsais_final_bwt_scan_right_to_left_8u(text, SA, induction_bucket,
                                                    0, length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = (fast_sint_t)length - 1; block_start >= 0;) {
      if (SA[block_start] == 0) {
        index = (sa_sint_t)block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end < 0) {
          block_max_end = -1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0) {
              p--;
              uint8_t c0 = text[p - (p > 0)], c1 = text[p];
              SA[block_start] = c1;
              sa_sint_t t = c0 | SAINT_MIN;
              SA[--induction_bucket[c1]] = (c0 <= c1) ? p : t;
            }
          }
        } else {
          libsais_final_bwt_scan_right_to_left_8u_block_omp(
              text, SA, alphabet_size, induction_bucket, block_end + 1,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif

  return index;
}

static void libsais_final_bwt_aux_scan_right_to_left_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, sa_sint_t rm,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT induction_bucket,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  if (threads == 1 || length < 65536) {
    libsais_final_bwt_aux_scan_right_to_left_8u(text, SA, rm, sample_indices,
                                                induction_bucket, 0, length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = (fast_sint_t)length - 1; block_start >= 0;) {
      if (SA[block_start] == 0) {
        block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                ((LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads) /
                 2);
        if (block_max_end < 0) {
          block_max_end = -1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0) {
              p--;
              uint8_t c0 = text[p - (p > 0)], c1 = text[p];
              SA[block_start] = c1;
              sa_sint_t t = c0 | SAINT_MIN;
              SA[--induction_bucket[c1]] = (c0 <= c1) ? p : t;
              if (libsais_sa_and(p, rm) == 0) {
                sample_indices[p / (rm + 1)] = induction_bucket[text[p]] + 1;
              }
            }
          }
        } else {
          libsais_final_bwt_aux_scan_right_to_left_8u_block_omp(
              text, SA, alphabet_size, rm, sample_indices, induction_bucket,
              block_end + 1, block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_sorting_scan_right_to_left_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_BLOCK_RANGE block, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  if (threads == 1 || omp_block_size < 65536) {
    libsais_final_sorting_scan_right_to_left_8u(
        text, SA, induction_bucket, omp_block_start, omp_block_size);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = omp_block_start + omp_block_size - 1;
         block_start >= omp_block_start;) {
      if (SA[block_start] == 0) {
        block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end < omp_block_start) {
          block_max_end = omp_block_start - 1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0) {
              p--;
              SA[--induction_bucket[text[p]]] =
                  p | (sa_sint_t)((sa_uint_t)(text[p - (p > 0)] > text[p])
                                  << (unsigned)(SAINT_BIT - 1));
            }
          }
        } else {
          libsais_final_sorting_scan_right_to_left_8u_block_omp(
              text, SA, alphabet_size, induction_bucket, block_end + 1,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_gsa_scan_right_to_left_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_BLOCK_RANGE block, sa_sint_t alphabet_size,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  if (threads == 1 || omp_block_size < 65536) {
    libsais_final_gsa_scan_right_to_left_8u(text, SA, induction_bucket,
                                            omp_block_start, omp_block_size);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start;
    for (block_start = omp_block_start + omp_block_size - 1;
         block_start >= omp_block_start;) {
      if (SA[block_start] == 0) {
        block_start--;
      } else {
        fast_sint_t block_max_end =
            block_start -
            ((fast_sint_t)threads) *
                (LIBSAIS_PER_THREAD_CACHE_SIZE - 16 * (fast_sint_t)threads);
        if (block_max_end < omp_block_start) {
          block_max_end = omp_block_start - 1;
        }
        fast_sint_t block_end = block_start - 1;
        while (block_end > block_max_end && SA[block_end] != 0) {
          block_end--;
        }
        fast_sint_t block_size = block_start - block_end;

        if (block_size < 32) {
          for (; block_start > block_end; block_start -= 1) {
            sa_sint_t p = SA[block_start];
            SA[block_start] = libsais_sa_and(p, SAINT_MAX);
            if (p > 0 && text[p - 1] > 0) {
              p--;
              SA[--induction_bucket[text[p]]] =
                  p | (sa_sint_t)((sa_uint_t)(text[p - (p > 0)] > text[p])
                                  << (unsigned)(SAINT_BIT - 1));
            }
          }
        } else {
          libsais_final_gsa_scan_right_to_left_8u_block_omp(
              text, SA, alphabet_size, induction_bucket, block_end + 1,
              block_size, threads, thread_state);
          block_start = block_end;
        }
      }
    }
  }
#else
  UNUSED(alphabet_size);
  UNUSED(thread_state);
#endif
}

static void libsais_final_sorting_scan_right_to_left_32s_omp(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t *RESTRICT induction_bucket, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (threads == 1 || length < 65536) {
    libsais_final_sorting_scan_right_to_left_32s(text, SA, induction_bucket, 0,
                                                 length);
  }
#ifdef LIBSAIS_OPENMP
  else {
    fast_sint_t block_start, block_end;
    for (block_start = (fast_sint_t)length - 1; block_start >= 0;
         block_start = block_end) {
      block_end =
          block_start - (fast_sint_t)threads * LIBSAIS_PER_THREAD_CACHE_SIZE;
      if (block_end < 0) {
        block_end = -1;
      }

      libsais_final_sorting_scan_right_to_left_32s_block_omp(
          text, SA, induction_bucket, thread_state[0].state.cache,
          block_end + 1, block_start - block_end, threads);
    }
  }
#else
  UNUSED(thread_state);
#endif
}

static void libsais_clear_lms_suffixes_omp(
    sa_sint_t *RESTRICT SA, LIBSAIS_TEXT_GEOMETRY geometry,
    const sa_sint_t *RESTRICT bucket_start,
    const sa_sint_t *RESTRICT bucket_end, sa_sint_t threads) {
  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  fast_sint_t symbol = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel for schedule(static, 1)                                   \
    num_threads(threads) if (threads > 1 && length >= 65536)
#else
  UNUSED(threads);
  UNUSED(length);
#endif
  for (symbol = 0; symbol < alphabet_size; ++symbol) {
    if (bucket_end[symbol] > bucket_start[symbol]) {
      memset(&SA[bucket_start[symbol]], 0,
             ((size_t)bucket_end[symbol] - (size_t)bucket_start[symbol]) *
                 sizeof(sa_sint_t));
    }
  }
}

static sa_sint_t libsais_induce_final_order_8u_omp(
    const uint8_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_TEXT_GEOMETRY geometry, LIBSAIS_BWT_SAMPLING sampling,
    sa_sint_t *RESTRICT sample_indices, sa_sint_t *RESTRICT buckets,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t flags = sampling.flags;
  sa_sint_t sample_rate = sampling.sample_rate;

  sa_sint_t length = geometry.length;
  sa_sint_t alphabet_size = geometry.alphabet_size;

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_BWT) == 0U) {
    if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
      buckets[(size_t)6 * ALPHABET_SIZE] =
          buckets[(size_t)7 * ALPHABET_SIZE] - 1;
    }

    libsais_final_sorting_scan_left_to_right_8u_omp(
        text, SA,
        (LIBSAIS_FAST_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        &buckets[(size_t)6 * ALPHABET_SIZE], threads, thread_state);
    if (threads > 1 && length >= 65536) {
      libsais_clear_lms_suffixes_omp(SA,
                                     (LIBSAIS_TEXT_GEOMETRY){
                                         .length = length,
                                         .alphabet_size = ALPHABET_SIZE,
                                     },
                                     &buckets[(size_t)6 * ALPHABET_SIZE],
                                     &buckets[(size_t)7 * ALPHABET_SIZE],
                                     threads);
    }

    if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U) {
      libsais_flip_suffix_markers_omp(
          SA, (LIBSAIS_PARALLEL_SPAN){
                  .span_length = buckets[(size_t)7 * ALPHABET_SIZE],
                  .threads = threads,
              });
      libsais_final_gsa_scan_right_to_left_8u_omp(
          text, SA,
          (LIBSAIS_BLOCK_RANGE){
              .start = buckets[(size_t)7 * ALPHABET_SIZE],
              .size = (fast_sint_t)length - buckets[(size_t)7 * ALPHABET_SIZE],
          },
          alphabet_size, &buckets[(size_t)7 * ALPHABET_SIZE], threads,
          thread_state);
    } else {
      libsais_final_sorting_scan_right_to_left_8u_omp(
          text, SA,
          (LIBSAIS_BLOCK_RANGE){
              .start = 0,
              .size = length,
          },
          alphabet_size, &buckets[(size_t)7 * ALPHABET_SIZE], threads,
          thread_state);
    }

    return 0;
  }
  if (sample_indices != NULL) {
    libsais_final_bwt_aux_scan_left_to_right_8u_omp(
        text, SA,
        (LIBSAIS_FAST_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        sample_rate - 1, sample_indices, &buckets[(size_t)6 * ALPHABET_SIZE],
        threads, thread_state);
    if (threads > 1 && length >= 65536) {
      libsais_clear_lms_suffixes_omp(SA,
                                     (LIBSAIS_TEXT_GEOMETRY){
                                         .length = length,
                                         .alphabet_size = ALPHABET_SIZE,
                                     },
                                     &buckets[(size_t)6 * ALPHABET_SIZE],
                                     &buckets[(size_t)7 * ALPHABET_SIZE],
                                     threads);
    }
    libsais_final_bwt_aux_scan_right_to_left_8u_omp(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        sample_rate - 1, sample_indices, &buckets[(size_t)7 * ALPHABET_SIZE],
        threads, thread_state);
    return 0;
  }
  libsais_final_bwt_scan_left_to_right_8u_omp(
      text, SA,
      (LIBSAIS_FAST_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      &buckets[(size_t)6 * ALPHABET_SIZE], threads, thread_state);
  if (threads > 1 && length >= 65536) {
    libsais_clear_lms_suffixes_omp(SA,
                                   (LIBSAIS_TEXT_GEOMETRY){
                                       .length = length,
                                       .alphabet_size = ALPHABET_SIZE,
                                   },
                                   &buckets[(size_t)6 * ALPHABET_SIZE],
                                   &buckets[(size_t)7 * ALPHABET_SIZE],
                                   threads);
  }
  return libsais_final_bwt_scan_right_to_left_8u_omp(
      text, SA,
      (LIBSAIS_TEXT_GEOMETRY){
          .length = length,
          .alphabet_size = alphabet_size,
      },
      &buckets[(size_t)7 * ALPHABET_SIZE], threads, thread_state);
}

static void libsais_induce_final_order_32s_6k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_omp(
      text, SA, length, &buckets[4 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_omp(
      text, SA, length, &buckets[5 * (fast_sint_t)alphabet_size], threads,
      thread_state);
}

static void libsais_induce_final_order_32s_4k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_omp(
      text, SA, length, &buckets[2 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_omp(
      text, SA, length, &buckets[3 * (fast_sint_t)alphabet_size], threads,
      thread_state);
}

static void libsais_induce_final_order_32s_2k(
    const sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t alphabet_size, sa_sint_t *RESTRICT buckets, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_final_sorting_scan_left_to_right_32s_omp(
      text, SA, length, &buckets[1 * (fast_sint_t)alphabet_size], threads,
      thread_state);
  libsais_final_sorting_scan_right_to_left_32s_omp(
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
  libsais_final_sorting_scan_left_to_right_32s_omp(text, SA, length, buckets,
                                                   threads, thread_state);

  libsais_count_suffixes_32s(text,
                             (LIBSAIS_TEXT_GEOMETRY){
                                 .length = length,
                                 .alphabet_size = alphabet_size,
                             },
                             buckets);
  libsais_initialize_buckets_end_32s_1k(alphabet_size, buckets);
  libsais_final_sorting_scan_right_to_left_32s_omp(text, SA, length, buckets,
                                                   threads, thread_state);
}

static sa_sint_t libsais_renumber_unique_and_nonunique_lms_suffixes_32s(
    LIBSAIS_TEXT_SUFFIX_BUFFERS text_buffers, LIBSAIS_SUFFIX_COUNTS counts,
    LIBSAIS_BLOCK_RANGE block) {
  sa_sint_t suffix_count = counts.suffix_count;
  sa_sint_t unique_count = counts.unique_count;

  sa_sint_t *RESTRICT text = text_buffers.text;
  sa_sint_t *RESTRICT SA = text_buffers.SA;

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[suffix_count];

  sa_sint_t index = 0;
  sa_sint_t other_index = 0;
  for (index = (sa_sint_t)omp_block_start,
      other_index = (sa_sint_t)omp_block_start + (sa_sint_t)omp_block_size -
                    (2 * (sa_sint_t)prefetch_distance) - 3;
       index < other_index; index += 4) {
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

  for (other_index += (2 * (sa_sint_t)prefetch_distance) + 3;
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
    LIBSAIS_BOUNDARY_POINTERS boundaries, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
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
           (fast_sint_t)lms_count + omp_block_start + omp_block_size - 1,
      loop_limit = (fast_sint_t)lms_count + omp_block_start + 3;
       read_index >= loop_limit; read_index -= 4) {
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

  for (loop_limit -= 3; read_index >= loop_limit; read_index -= 1) {
    sa_uint_t value = (sa_uint_t)SA[read_index];
    SAl[left_pos] = libsais_sa_and((sa_sint_t)value, SAINT_MAX);
    left_pos -= (sa_sint_t)value < 0;
    SAr[right_pos] = value - 1;
    right_pos -= (sa_sint_t)value > 0;
  }

  *left_boundary = left_pos + 1;
  *right_boundary = right_pos + 1;
}

#ifdef LIBSAIS_OPENMP

static sa_sint_t libsais_count_unique_suffixes(sa_sint_t *RESTRICT SA,
                                               sa_sint_t m,
                                               fast_sint_t omp_block_start,
                                               fast_sint_t omp_block_size) {
  const fast_sint_t prefetch_distance = 64;

  sa_sint_t *RESTRICT SAm = &SA[m];

  fast_sint_t i, j;
  sa_sint_t f0 = 0, f1 = 0, f2 = 0, f3 = 0;
  for (i = omp_block_start,
      j = omp_block_start + omp_block_size - prefetch_distance - 3;
       i < j; i += 4) {
    libsais_prefetchr(&SA[i + (2 * prefetch_distance)]);

    libsais_prefetchr(&SAm[((sa_uint_t)SA[i + prefetch_distance + 0] >> 1U)]);
    libsais_prefetchr(&SAm[((sa_uint_t)SA[i + prefetch_distance + 1] >> 1U)]);
    libsais_prefetchr(&SAm[((sa_uint_t)SA[i + prefetch_distance + 2] >> 1U)]);
    libsais_prefetchr(&SAm[((sa_uint_t)SA[i + prefetch_distance + 3] >> 1U)]);

    f0 += SAm[((sa_uint_t)SA[i + 0] >> 1U)] < 0;
    f1 += SAm[((sa_uint_t)SA[i + 1] >> 1U)] < 0;
    f2 += SAm[((sa_uint_t)SA[i + 2] >> 1U)] < 0;
    f3 += SAm[((sa_uint_t)SA[i + 3] >> 1U)] < 0;
  }

  for (j += prefetch_distance + 3; i < j; i += 1) {
    f0 += SAm[((sa_uint_t)SA[i] >> 1U)] < 0;
  }

  return f0 + f1 + f2 + f3;
}

#endif

static sa_sint_t libsais_renumber_unique_and_nonunique_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

  sa_sint_t unique_count = 0;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  suffix_count >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        libsais_fast_round_down_16(suffix_count / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : suffix_count - omp_block_start;

    if (omp_num_threads == 1) {
      unique_count = libsais_renumber_unique_and_nonunique_lms_suffixes_32s(
          (LIBSAIS_TEXT_SUFFIX_BUFFERS){
              .text = text,
              .SA = SA,
          },
          (LIBSAIS_SUFFIX_COUNTS){
              .suffix_count = suffix_count,
              .unique_count = 0,
          },
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_count_unique_suffixes(SA, suffix_count, omp_block_start,
                                          omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, count = 0;
        for (t = 0; t < omp_thread_num; ++t) {
          count += thread_state[t].state.count;
        }

        if (omp_thread_num == omp_num_threads - 1) {
          unique_count =
              (sa_sint_t)(count + thread_state[omp_thread_num].state.count);
        }

        libsais_renumber_unique_and_nonunique_lms_suffixes_32s(
            (LIBSAIS_TEXT_SUFFIX_BUFFERS){
                .text = text,
                .SA = SA,
            },
            (LIBSAIS_SUFFIX_COUNTS){
                .suffix_count = suffix_count,
                .unique_count = (sa_sint_t)count,
            },
            (LIBSAIS_BLOCK_RANGE){
                .start = omp_block_start,
                .size = omp_block_size,
            });
      }
    }
#endif
  }

  return unique_count;
}

static void libsais_compact_unique_and_nonunique_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    sa_sint_t fs, LIBSAIS_PARALLEL_UNIQUE parallel_unique,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count = parallel_unique.unique_count;
  sa_sint_t threads = parallel_unique.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(                                              \
        threads) if (threads > 1 && length >= 131072 && suffix_count < fs)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride = libsais_fast_round_down_16(
        (fast_sint_t)((fast_uint_t)length >> 1U) / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_block_stride
            : ((fast_sint_t)((fast_uint_t)length >> 1U)) - omp_block_start;

    if (omp_num_threads == 1) {
      fast_sint_t left_position = suffix_count;
      fast_sint_t right_position = (fast_sint_t)length + (fast_sint_t)fs;
      libsais_compact_unique_and_nonunique_lms_suffixes_32s(
          SA, suffix_count,
          (LIBSAIS_BOUNDARY_POINTERS){
              .left_boundary = &left_position,
              .right_boundary = &right_position,
          },
          omp_block_start, omp_block_size);
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.position =
            (fast_sint_t)suffix_count +
            ((fast_sint_t)((fast_uint_t)length >> 1U)) + omp_block_start +
            omp_block_size;
        thread_state[omp_thread_num].state.count =
            (fast_sint_t)suffix_count + omp_block_start + omp_block_size;

        libsais_compact_unique_and_nonunique_lms_suffixes_32s(
            SA, suffix_count,
            (LIBSAIS_BOUNDARY_POINTERS){
                .left_boundary = &thread_state[omp_thread_num].state.position,
                .right_boundary = &thread_state[omp_thread_num].state.count,
            },
            omp_block_start, omp_block_size);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER {
        fast_sint_t t, position;

        for (position = suffix_count, t = omp_num_threads - 1; t >= 0; --t) {
          fast_sint_t omp_block_end =
              t < omp_num_threads - 1
                  ? omp_block_stride * (t + 1)
                  : ((fast_sint_t)((fast_uint_t)length >> 1U));
          fast_sint_t count = ((fast_sint_t)suffix_count +
                               ((fast_sint_t)((fast_uint_t)length >> 1U)) +
                               omp_block_end - thread_state[t].state.position);

          if (count > 0) {
            position -= count;
            memcpy(&SA[position], &SA[thread_state[t].state.position],
                   (size_t)count * sizeof(sa_sint_t));
          }
        }

        for (position = (fast_sint_t)length + (fast_sint_t)fs,
            t = omp_num_threads - 1;
             t >= 0; --t) {
          fast_sint_t omp_block_end =
              t < omp_num_threads - 1
                  ? omp_block_stride * (t + 1)
                  : ((fast_sint_t)((fast_uint_t)length >> 1U));
          fast_sint_t count = ((fast_sint_t)suffix_count + omp_block_end -
                               thread_state[t].state.count);

          if (count > 0) {
            position -= count;
            memcpy(&SA[position], &SA[thread_state[t].state.count],
                   (size_t)count * sizeof(sa_sint_t));
          }
        }
      }
    }
#endif
  }

  memcpy(&SA[(fast_sint_t)length + (fast_sint_t)fs - (fast_sint_t)suffix_count],
         &SA[(fast_sint_t)suffix_count - (fast_sint_t)unique_count],
         (size_t)unique_count * sizeof(sa_sint_t));
}

static sa_sint_t libsais_compact_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t fs, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count =
      libsais_renumber_unique_and_nonunique_lms_suffixes_32s_omp(
          text, SA,
          (LIBSAIS_PARALLEL_SUFFIXES){
              .suffix_count = suffix_count,
              .threads = threads,
          },
          thread_state);
  libsais_compact_unique_and_nonunique_lms_suffixes_32s_omp(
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
  sa_sint_t *RESTRICT text = text_buffers.text;
  sa_sint_t *RESTRICT SA = text_buffers.SA;

  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm =
      &SA[(fast_sint_t)length - (fast_sint_t)suffix_count - 1 + span_length];

  sa_sint_t index = 0;
  sa_sint_t other_index = 0;
  fast_sint_t tmp = *SAnm++;
  for (index = (sa_sint_t)omp_block_start,
      other_index = (sa_sint_t)omp_block_start + (sa_sint_t)omp_block_size - 6;
       index < other_index; index += 4) {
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

  for (other_index += 6; index < other_index; index += 1) {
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
  fast_sint_t omp_block_start = block.start;
  fast_sint_t omp_block_size = block.size;

  const fast_sint_t prefetch_distance = 64;

  const sa_sint_t *RESTRICT SAnm =
      &SA[(fast_sint_t)length - (fast_sint_t)suffix_count - 1 + span_length];

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  sa_sint_t tmp = *SAnm++;
  for (index = omp_block_start,
      other_index = omp_block_start + omp_block_size - 3;
       index < other_index; index += 4) {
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

  for (other_index += 3; index < other_index; index += 1) {
    if (SA[index] == 0) {
      SA[index] = tmp;
      tmp = *SAnm++;
    }
  }
}

static void libsais_merge_unique_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    LIBSAIS_PARALLEL_SUFFIXES parallel_suffixes,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t suffix_count = parallel_suffixes.suffix_count;
  sa_sint_t threads = parallel_suffixes.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        (fast_sint_t)((fast_uint_t)(length / omp_num_threads) &
                      ~(fast_uint_t)15U);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : length - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_merge_unique_lms_suffixes_32s(
          (LIBSAIS_TEXT_SUFFIX_BUFFERS){
              .text = text,
              .SA = SA,
          },
          length, suffix_count, 0,
          (LIBSAIS_BLOCK_RANGE){
              .start = omp_block_start,
              .size = omp_block_size,
          });
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_count_negative_marked_suffixes(text, omp_block_start,
                                                   omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, count = 0;
        for (t = 0; t < omp_thread_num; ++t) {
          count += thread_state[t].state.count;
        }

        libsais_merge_unique_lms_suffixes_32s(
            (LIBSAIS_TEXT_SUFFIX_BUFFERS){
                .text = text,
                .SA = SA,
            },
            length, suffix_count, count,
            (LIBSAIS_BLOCK_RANGE){
                .start = omp_block_start,
                .size = omp_block_size,
            });
      }
    }
#endif
  }
}

static void libsais_merge_nonunique_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT SA, sa_sint_t length, sa_sint_t suffix_count,
    LIBSAIS_PARALLEL_UNIQUE parallel_unique,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  sa_sint_t unique_count = parallel_unique.unique_count;
  sa_sint_t threads = parallel_unique.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 &&                   \
                                                  suffix_count >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);
    UNUSED(thread_state);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif
    fast_sint_t omp_block_stride =
        libsais_fast_round_down_16(suffix_count / omp_num_threads);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : suffix_count - omp_block_start;

    if (omp_num_threads == 1) {
      libsais_merge_nonunique_lms_suffixes_32s(SA, length, suffix_count,
                                               unique_count,
                                               (LIBSAIS_BLOCK_RANGE){
                                                   .start = omp_block_start,
                                                   .size = omp_block_size,
                                               });
    }
#ifdef LIBSAIS_OPENMP
    else {
      {
        thread_state[omp_thread_num].state.count =
            libsais_count_zero_marked_suffixes(SA, omp_block_start,
                                               omp_block_size);
      }

#pragma omp barrier

      {
        fast_sint_t t, count = unique_count;
        for (t = 0; t < omp_thread_num; ++t) {
          count += thread_state[t].state.count;
        }

        libsais_merge_nonunique_lms_suffixes_32s(SA, length, suffix_count,
                                                 count,
                                                 (LIBSAIS_BLOCK_RANGE){
                                                     .start = omp_block_start,
                                                     .size = omp_block_size,
                                                 });
      }
    }
#endif
  }
}

static void libsais_merge_compacted_lms_suffixes_32s_omp(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t unique_count, sa_sint_t threads,
    LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  libsais_merge_unique_lms_suffixes_32s_omp(text, SA, length,
                                            (LIBSAIS_PARALLEL_SUFFIXES){
                                                .suffix_count = suffix_count,
                                                .threads = threads,
                                            },
                                            thread_state);
  libsais_merge_nonunique_lms_suffixes_32s_omp(SA, length, suffix_count,
                                               (LIBSAIS_PARALLEL_UNIQUE){
                                                   .unique_count = unique_count,
                                                   .threads = threads,
                                               },
                                               thread_state);
}

static void libsais_reconstruct_compacted_lms_suffixes_32s_2k_omp(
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

    libsais_count_and_gather_compacted_lms_suffixes_32s_2k_omp(
        text, SA, length, alphabet_size, buckets,
        (LIBSAIS_PARALLEL_BUCKETS){
            .local_buckets = local_buckets,
            .threads = threads,
        },
        thread_state);
    libsais_reconstruct_lms_suffixes_omp(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count - unique_count,
            .threads = threads,
        });

    memcpy(&SA[length - suffix_count - 1 + unique_count], &SA[0],
           ((size_t)suffix_count - (size_t)unique_count) * sizeof(sa_sint_t));
    memset(&SA[0], 0, (size_t)suffix_count * sizeof(sa_sint_t));

    libsais_merge_compacted_lms_suffixes_32s_omp(
        text, SA, length, suffix_count, unique_count, threads, thread_state);
  } else {
    libsais_count_and_gather_lms_suffixes_32s_2k(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        buckets, 0, length);
    libsais_reconstruct_lms_suffixes_omp(SA, length,
                                         (LIBSAIS_PARALLEL_SUFFIXES){
                                             .suffix_count = suffix_count,
                                             .threads = threads,
                                         });
  }
}

static void libsais_reconstruct_compacted_lms_suffixes_32s_1k_omp(
    sa_sint_t *RESTRICT text, sa_sint_t *RESTRICT SA, sa_sint_t length,
    sa_sint_t suffix_count, sa_sint_t fs, sa_sint_t unique_count,
    sa_sint_t threads, LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  if (unique_count > 0) {
    memmove(&SA[length - suffix_count - 1], &SA[length + fs - suffix_count],
            (size_t)unique_count * sizeof(sa_sint_t));

    libsais_gather_compacted_lms_suffixes_32s(text, SA, length);
    libsais_reconstruct_lms_suffixes_omp(
        SA, length,
        (LIBSAIS_PARALLEL_SUFFIXES){
            .suffix_count = suffix_count - unique_count,
            .threads = threads,
        });

    memcpy(&SA[length - suffix_count - 1 + unique_count], &SA[0],
           ((size_t)suffix_count - (size_t)unique_count) * sizeof(sa_sint_t));
    memset(&SA[0], 0, (size_t)suffix_count * sizeof(sa_sint_t));

    libsais_merge_compacted_lms_suffixes_32s_omp(
        text, SA, length, suffix_count, unique_count, threads, thread_state);
  } else {
    libsais_gather_lms_suffixes_32s(text, SA, length);
    libsais_reconstruct_lms_suffixes_omp(SA, length,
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

  sa_sint_t alignment =
      (fs - 1024) / alphabet_size >= 6 ? (sa_sint_t)1024 : (sa_sint_t)16;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= 6
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs - (6 * (fast_sint_t)alphabet_size) - alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs - (6 * (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_4k_omp(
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

    libsais_radix_sort_lms_suffixes_32s_6k_omp(
        text, SA, length, suffix_count,
        &buckets[4 * (fast_sint_t)alphabet_size], threads, thread_state);

    if ((length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size) {
      libsais_radix_sort_set_markers_32s_6k_omp(
          SA, alphabet_size, &buckets[4 * (fast_sint_t)alphabet_size], threads);
    }
    if (threads > 1 && length >= 65536) {
      memset(&SA[(fast_sint_t)length - (fast_sint_t)suffix_count], 0,
             (size_t)suffix_count * sizeof(sa_sint_t));
    }

    libsais_initialize_buckets_for_partial_sorting_32s_6k(
        text, alphabet_size, buckets,
        (LIBSAIS_LMS_PARTITION){
            .first_lms_suffix = first_lms_suffix,
            .left_suffixes_count = left_suffixes_count,
        });
    libsais_induce_partial_order_32s_6k_omp(
        text, SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        buckets, first_lms_suffix, left_suffixes_count, threads, thread_state);

    sa_sint_t names =
        (length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size
            ? libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_omp(
                  SA, length, suffix_count, threads, thread_state)
            : libsais_renumber_and_gather_lms_suffixes_omp(
                  SA, length, suffix_count, fs, threads, thread_state);

    if (names < suffix_count) {
      sa_sint_t unique_count =
          (length / LIBSAIS_RECURSION_BUCKET_FACTOR) < alphabet_size
              ? libsais_compact_lms_suffixes_32s_omp(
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

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_omp(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    } else {
      libsais_count_lms_suffixes_32s_2k(text,
                                        (LIBSAIS_TEXT_GEOMETRY){
                                            .length = length,
                                            .alphabet_size = alphabet_size,
                                        },
                                        buckets);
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

  sa_sint_t alignment =
      (fs - 1024) / alphabet_size >= 4 ? (sa_sint_t)1024 : (sa_sint_t)16;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= 4
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs - (4 * (fast_sint_t)alphabet_size) - alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs - (4 * (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_omp(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_BUCKETS){
          .local_buckets = buckets == local_buffer,
          .threads = threads,
      },
      thread_state);
  if (suffix_count > 1) {
    libsais_initialize_buckets_for_radix_and_partial_sorting_32s_4k(
        text, alphabet_size, buckets, SA[length - suffix_count]);

    libsais_radix_sort_lms_suffixes_32s_2k_omp(
        text, SA, length, suffix_count, &buckets[1], threads, thread_state);
    libsais_radix_sort_set_markers_32s_4k_omp(SA, alphabet_size, &buckets[1],
                                              threads);

    libsais_place_lms_suffixes_interval_32s_4k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count - 1, buckets);
    libsais_induce_partial_order_32s_4k_omp(text, SA, length, alphabet_size,
                                            buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_4k_omp(
            SA, length, suffix_count, threads, thread_state);
    if (names < suffix_count) {
      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_omp(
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

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_omp(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    } else {
      libsais_count_lms_suffixes_32s_2k(text,
                                        (LIBSAIS_TEXT_GEOMETRY){
                                            .length = length,
                                            .alphabet_size = alphabet_size,
                                        },
                                        buckets);
    }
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

  sa_sint_t alignment =
      (fs - 1024) / alphabet_size >= 2 ? (sa_sint_t)1024 : (sa_sint_t)16;
  sa_sint_t *RESTRICT buckets =
      (fs - alignment) / alphabet_size >= 2
          ? (sa_sint_t *)libsais_align_up(
                &SA[length + fs - (2 * (fast_sint_t)alphabet_size) - alignment],
                (size_t)alignment * sizeof(sa_sint_t))
          : &SA[length + fs - (2 * (fast_sint_t)alphabet_size)];
  buckets = (LIBSAIS_LOCAL_BUFFER_SIZE > fs) ? local_buffer : buckets;

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_32s_2k_omp(
      text, SA, length, alphabet_size, buckets,
      (LIBSAIS_PARALLEL_BUCKETS){
          .local_buckets = buckets == local_buffer,
          .threads = threads,
      },
      thread_state);
  if (suffix_count > 1) {
    libsais_initialize_buckets_for_lms_suffixes_radix_sort_32s_2k(
        text, alphabet_size, buckets, SA[length - suffix_count]);

    libsais_radix_sort_lms_suffixes_32s_2k_omp(
        text, SA, length, suffix_count, &buckets[1], threads, thread_state);
    libsais_place_lms_suffixes_interval_32s_2k(
        SA,
        (LIBSAIS_TEXT_GEOMETRY){
            .length = length,
            .alphabet_size = alphabet_size,
        },
        suffix_count - 1, buckets);

    libsais_initialize_buckets_start_and_end_32s_2k(alphabet_size, buckets);
    libsais_induce_partial_order_32s_2k_omp(text, SA, length, alphabet_size,
                                            buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_omp(
            text, SA, length, suffix_count, threads);
    if (names < suffix_count) {
      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_omp(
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

      libsais_reconstruct_compacted_lms_suffixes_32s_2k_omp(
          text, SA,
          (LIBSAIS_TEXT_GEOMETRY){
              .length = length,
              .alphabet_size = alphabet_size,
          },
          suffix_count, fs, unique_count, buckets, buckets == local_buffer,
          threads, thread_state);
    } else {
      libsais_count_lms_suffixes_32s_2k(text,
                                        (LIBSAIS_TEXT_GEOMETRY){
                                            .length = length,
                                            .alphabet_size = alphabet_size,
                                        },
                                        buckets);
    }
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
                                (size_t)alphabet_size * sizeof(sa_sint_t), 4096)
                          : (sa_sint_t *)NULL;

  sa_sint_t alignment =
      fs - 1024 >= alphabet_size ? (sa_sint_t)1024 : (sa_sint_t)16;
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
    libsais_induce_partial_order_32s_1k_omp(text, SA, length, alphabet_size,
                                            buckets, threads, thread_state);

    sa_sint_t names =
        libsais_renumber_and_mark_distinct_lms_suffixes_32s_1k_omp(
            text, SA, length, suffix_count, threads);
    if (names < suffix_count) {
      if (buffer != NULL) {
        libsais_free_aligned(buffer);
        buckets = NULL;
      }

      sa_sint_t unique_count = libsais_compact_lms_suffixes_32s_omp(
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

      libsais_reconstruct_compacted_lms_suffixes_32s_1k_omp(
          text, SA, length, suffix_count, fs, unique_count, threads,
          thread_state);

      if (buckets == NULL) {
        buckets = buffer = (sa_sint_t *)libsais_alloc_aligned(
            (size_t)alphabet_size * sizeof(sa_sint_t), 4096);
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
        ((fs / alphabet_size >= 6) ||
         (LIBSAIS_LOCAL_BUFFER_SIZE / alphabet_size >= 6))) {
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
                                 sa_sint_t flags, sa_sint_t sample_rate,
                                 sa_sint_t *RESTRICT sample_indices,
                                 sa_sint_t fs, sa_sint_t *freq,
                                 sa_sint_t threads,
                                 LIBSAIS_THREAD_STATE *RESTRICT thread_state) {
  fs = fs < (SAINT_MAX - length) ? fs : (SAINT_MAX - length);

  sa_sint_t suffix_count = libsais_count_and_gather_lms_suffixes_8u_omp(
      text, SA, length, buckets, threads, thread_state);
  sa_sint_t alphabet_size =
      libsais_initialize_buckets_start_and_end_8u((LIBSAIS_BUCKET_FREQUENCIES){
          .buckets = buckets,
          .freq = freq,
      });

  if (((unsigned)flags & (unsigned)LIBSAIS_FLAGS_GSA) != 0U &&
      (buckets[0] != 0 || buckets[2] != 0 || buckets[3] != 1)) {
    return -1;
  }

  if (suffix_count > 0) {
    sa_sint_t first_lms_suffix = SA[length - suffix_count];
    sa_sint_t left_suffixes_count =
        libsais_initialize_buckets_for_lms_suffixes_radix_sort_8u(
            text, buckets, first_lms_suffix);

    if (threads > 1 && length >= 65536) {
      memset(SA, 0,
             ((size_t)length - (size_t)suffix_count) * sizeof(sa_sint_t));
    }
    libsais_radix_sort_lms_suffixes_8u_omp(text, SA, length,
                                           (LIBSAIS_SUFFIX_OPTIONS){
                                               .suffix_count = suffix_count,
                                               .flags = flags,
                                           },
                                           buckets, threads, thread_state);
    if (threads > 1 && length >= 65536) {
      memset(&SA[(fast_sint_t)length - (fast_sint_t)suffix_count], 0,
             (size_t)suffix_count * sizeof(sa_sint_t));
    }

    libsais_initialize_buckets_for_partial_sorting_8u(
        text, buckets,
        (LIBSAIS_LMS_PARTITION){
            .first_lms_suffix = first_lms_suffix,
            .left_suffixes_count = left_suffixes_count,
        });
    libsais_induce_partial_order_8u_omp(text, SA,
                                        (LIBSAIS_TEXT_GEOMETRY){
                                            .length = length,
                                            .alphabet_size = alphabet_size,
                                        },
                                        flags, buckets, first_lms_suffix,
                                        left_suffixes_count, threads,
                                        thread_state);

    sa_sint_t names = libsais_renumber_and_gather_lms_suffixes_omp(
        SA, length, suffix_count, fs, threads, thread_state);
    if (names < suffix_count) {
      if (libsais_main_32s_entry(SA + length + fs - suffix_count, SA,
                                 suffix_count, names,
                                 (LIBSAIS_PARALLEL_WORKSPACE){
                                     .fs = fs + length - (2 * suffix_count),
                                     .threads = threads,
                                 },
                                 thread_state) != 0) {
        return -2;
      }

      libsais_gather_lms_suffixes_8u_omp(text, SA,
                                         (LIBSAIS_PARALLEL_RANGE){
                                             .length = length,
                                             .threads = threads,
                                         },
                                         thread_state);
      libsais_reconstruct_lms_suffixes_omp(SA, length,
                                           (LIBSAIS_PARALLEL_SUFFIXES){
                                               .suffix_count = suffix_count,
                                               .threads = threads,
                                           });
    }

    libsais_place_lms_suffixes_interval_8u(SA, length,
                                           (LIBSAIS_SUFFIX_OPTIONS){
                                               .suffix_count = suffix_count,
                                               .flags = flags,
                                           },
                                           buckets);
  } else {
    memset(SA, 0, (size_t)length * sizeof(sa_sint_t));
  }

  return libsais_induce_final_order_8u_omp(text, SA,
                                           (LIBSAIS_TEXT_GEOMETRY){
                                               .length = length,
                                               .alphabet_size = alphabet_size,
                                           },
                                           (LIBSAIS_BWT_SAMPLING){
                                               .flags = flags,
                                               .sample_rate = sample_rate,
                                           },
                                           sample_indices, buckets, threads,
                                           thread_state);
}

static sa_sint_t libsais_main(const uint8_t *text, sa_sint_t *SA,
                              sa_sint_t length, sa_sint_t flags,
                              sa_sint_t sample_rate, sa_sint_t *sample_indices,
                              sa_sint_t fs, sa_sint_t *freq,
                              sa_sint_t threads) {
  LIBSAIS_THREAD_STATE *RESTRICT thread_state =
      threads > 1 ? libsais_alloc_thread_state(threads) : NULL;
  sa_sint_t *RESTRICT buckets = (sa_sint_t *)libsais_alloc_aligned(
      (size_t)8 * ALPHABET_SIZE * sizeof(sa_sint_t), 4096);

  sa_sint_t index =
      buckets != NULL && (thread_state != NULL || threads == 1)
          ? libsais_main_8u(text, SA, length, buckets, flags, sample_rate,
                            sample_indices, fs, freq, threads, thread_state)
          : -2;

  libsais_free_aligned(buckets);
  libsais_free_thread_state(thread_state);

  return index;
}

static void libsais_bwt_copy_8u(uint8_t *RESTRICT output,
                                sa_sint_t *RESTRICT workspace,
                                sa_sint_t length) {
  const fast_sint_t prefetch_distance = 64;

  fast_sint_t index = 0;
  fast_sint_t other_index = 0;
  for (index = 0, other_index = (fast_sint_t)length - 7; index < other_index;
       index += 8) {
    libsais_prefetchr(&workspace[index + prefetch_distance]);

    output[index + 0] = (uint8_t)workspace[index + 0];
    output[index + 1] = (uint8_t)workspace[index + 1];
    output[index + 2] = (uint8_t)workspace[index + 2];
    output[index + 3] = (uint8_t)workspace[index + 3];
    output[index + 4] = (uint8_t)workspace[index + 4];
    output[index + 5] = (uint8_t)workspace[index + 5];
    output[index + 6] = (uint8_t)workspace[index + 6];
    output[index + 7] = (uint8_t)workspace[index + 7];
  }

  for (other_index += 7; index < other_index; index += 1) {
    output[index] = (uint8_t)workspace[index];
  }
}

static void libsais_bwt_copy_8u_omp(uint8_t *RESTRICT output,
                                    sa_sint_t *RESTRICT workspace,
                                    LIBSAIS_PARALLEL_RANGE parallel_range) {
  sa_sint_t length = parallel_range.length;
  sa_sint_t threads = parallel_range.threads;

#ifdef LIBSAIS_OPENMP
#pragma omp parallel num_threads(threads) if (threads > 1 && length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
    fast_sint_t omp_block_stride =
        ((fast_sint_t)length / omp_num_threads) & (-16);
    fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
    fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                     ? omp_block_stride
                                     : (fast_sint_t)length - omp_block_start;
#else
    UNUSED(threads);

    fast_sint_t omp_block_start = 0;
    fast_sint_t omp_block_size = (fast_sint_t)length;
#endif

    libsais_bwt_copy_8u(output + omp_block_start, workspace + omp_block_start,
                        (sa_sint_t)omp_block_size);
  }
}

int32_t libsais_bwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                    int32_t length, int32_t fs, int32_t *freq) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) || (fs < 0)) {
    return -1;
  }
  if (length <= 1) {
    if (freq != NULL) {
      memset(freq, 0, ALPHABET_SIZE * sizeof(int32_t));
    }
    if (length == 1) {
      output[0] = text[0];
      if (freq != NULL) {
        freq[text[0]]++;
      }
    }
    return length;
  }

  sa_sint_t index = libsais_main(text, workspace, length, LIBSAIS_FLAGS_BWT, 0,
                                 NULL, fs, freq, 1);
  if (index >= 0) {
    index++;

    output[0] = text[length - 1];
    libsais_bwt_copy_8u_omp(output + 1, workspace,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = index - 1,
                                .threads = 1,
                            });
    libsais_bwt_copy_8u_omp(output + index, workspace + index,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = length - index,
                                .threads = 1,
                            });
  }

  return index;
}

int32_t libsais_bwt_aux(const uint8_t *text, uint8_t *output,
                        int32_t *workspace, int32_t length, int32_t fs,
                        int32_t *freq, int32_t sample_rate,
                        int32_t *sample_indices) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) || (fs < 0) || (sample_rate < 2) ||
      (((sa_uint_t)sample_rate & ((sa_uint_t)sample_rate - 1U)) != 0) ||
      (sample_indices == NULL)) {
    return -1;
  }
  if (length <= 1) {
    if (freq != NULL) {
      memset(freq, 0, ALPHABET_SIZE * sizeof(int32_t));
    }
    if (length == 1) {
      output[0] = text[0];
      if (freq != NULL) {
        freq[text[0]]++;
      }
    }
    sample_indices[0] = length;
    return 0;
  }

  sa_sint_t index = libsais_main(text, workspace, length, LIBSAIS_FLAGS_BWT,
                                 sample_rate, sample_indices, fs, freq, 1);
  if (index == 0) {
    output[0] = text[length - 1];
    libsais_bwt_copy_8u_omp(output + 1, workspace,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = sample_indices[0] - 1,
                                .threads = 1,
                            });
    libsais_bwt_copy_8u_omp(output + sample_indices[0],
                            workspace + sample_indices[0],
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = length - sample_indices[0],
                                .threads = 1,
                            });
  }

  return index;
}

#ifdef LIBSAIS_OPENMP

int32_t libsais_bwt_omp(const uint8_t *text, uint8_t *output,
                        int32_t *workspace, int32_t length, int32_t fs,
                        int32_t *freq, int32_t threads) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) || (fs < 0) || (threads < 0)) {
    return -1;
  } else if (length <= 1) {
    if (freq != NULL) {
      memset(freq, 0, ALPHABET_SIZE * sizeof(int32_t));
    }
    if (length == 1) {
      output[0] = text[0];
      if (freq != NULL) {
        freq[text[0]]++;
      }
    }
    return length;
  }

  threads =
      threads > 0 ? threads : (omp_get_max_threads() / omp_get_num_threads());
  threads = threads > 0 ? threads : 1;

  sa_sint_t index = libsais_main(text, workspace, length, LIBSAIS_FLAGS_BWT, 0,
                                 NULL, fs, freq, threads);
  if (index >= 0) {
    index++;

    output[0] = text[length - 1];
    libsais_bwt_copy_8u_omp(output + 1, workspace,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = index - 1,
                                .threads = threads,
                            });
    libsais_bwt_copy_8u_omp(output + index, workspace + index,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = length - index,
                                .threads = threads,
                            });
  }

  return index;
}

int32_t libsais_bwt_aux_omp(const uint8_t *text, uint8_t *output,
                            int32_t *workspace, int32_t length, int32_t fs,
                            int32_t *freq, int32_t sample_rate,
                            int32_t *sample_indices, int32_t threads) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) || (fs < 0) || (sample_rate < 2) ||
      (((sa_uint_t)sample_rate & ((sa_uint_t)sample_rate - 1U)) != 0) ||
      (sample_indices == NULL) || (threads < 0)) {
    return -1;
  } else if (length <= 1) {
    if (freq != NULL) {
      memset(freq, 0, ALPHABET_SIZE * sizeof(int32_t));
    }
    if (length == 1) {
      output[0] = text[0];
      if (freq != NULL) {
        freq[text[0]]++;
      }
    }
    sample_indices[0] = length;
    return 0;
  }

  threads =
      threads > 0 ? threads : (omp_get_max_threads() / omp_get_num_threads());
  threads = threads > 0 ? threads : 1;

  sa_sint_t index =
      libsais_main(text, workspace, length, LIBSAIS_FLAGS_BWT, sample_rate,
                   sample_indices, fs, freq, threads);
  if (index == 0) {
    output[0] = text[length - 1];
    libsais_bwt_copy_8u_omp(output + 1, workspace,
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = sample_indices[0] - 1,
                                .threads = threads,
                            });
    libsais_bwt_copy_8u_omp(output + sample_indices[0],
                            workspace + sample_indices[0],
                            (LIBSAIS_PARALLEL_RANGE){
                                .length = length - sample_indices[0],
                                .threads = threads,
                            });
  }

  return index;
}

#endif

static void libsais_unbwt_compute_histogram(const uint8_t *RESTRICT text,
                                            fast_sint_t length,
                                            sa_uint_t *RESTRICT count) {
  const fast_sint_t prefetch_distance = 256;

  const uint8_t *RESTRICT T_p = text;

  if (length >= 1024) {
    sa_uint_t copy[4 * (ALPHABET_SIZE + 16)];

    memset(copy, 0, (size_t)4 * (ALPHABET_SIZE + 16) * sizeof(sa_uint_t));

    sa_uint_t *RESTRICT copy0 = copy + ((size_t)0 * (ALPHABET_SIZE + 16));
    sa_uint_t *RESTRICT copy1 = copy + ((size_t)1 * (ALPHABET_SIZE + 16));
    sa_uint_t *RESTRICT copy2 = copy + ((size_t)2 * (ALPHABET_SIZE + 16));
    sa_uint_t *RESTRICT copy3 = copy + ((size_t)3 * (ALPHABET_SIZE + 16));

    for (;
         T_p < (const uint8_t *)libsais_align_up(text, LIBSAIS_CACHE_LINE_SIZE);
         T_p += 1) {
      copy0[T_p[0]]++;
    }

    fast_uint_t word0 = ((const uint32_t *)(const void *)T_p)[0];
    fast_uint_t word1 = ((const uint32_t *)(const void *)T_p)[1];

    const uint8_t *unaligned_end = text + length - 8;
    const uint8_t *aligned_end =
        unaligned_end -
        ((uintptr_t)unaligned_end & (uintptr_t)(LIBSAIS_CACHE_LINE_SIZE - 1));
    for (; T_p < aligned_end; T_p += 64) {
      libsais_prefetchr(&T_p[prefetch_distance]);

      fast_uint_t word2 = ((const uint32_t *)(const void *)T_p)[2];
      fast_uint_t word3 = ((const uint32_t *)(const void *)T_p)[3];
      copy0[(uint8_t)word0]++;
      word0 >>= 8U;
      copy1[(uint8_t)word0]++;
      word0 >>= 8U;
      copy2[(uint8_t)word0]++;
      word0 >>= 8U;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= 8U;
      copy1[(uint8_t)word1]++;
      word1 >>= 8U;
      copy2[(uint8_t)word1]++;
      word1 >>= 8U;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[4];
      word1 = ((const uint32_t *)(const void *)T_p)[5];
      copy0[(uint8_t)word2]++;
      word2 >>= 8U;
      copy1[(uint8_t)word2]++;
      word2 >>= 8U;
      copy2[(uint8_t)word2]++;
      word2 >>= 8U;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= 8U;
      copy1[(uint8_t)word3]++;
      word3 >>= 8U;
      copy2[(uint8_t)word3]++;
      word3 >>= 8U;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[6];
      word3 = ((const uint32_t *)(const void *)T_p)[7];
      copy0[(uint8_t)word0]++;
      word0 >>= 8U;
      copy1[(uint8_t)word0]++;
      word0 >>= 8U;
      copy2[(uint8_t)word0]++;
      word0 >>= 8U;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= 8U;
      copy1[(uint8_t)word1]++;
      word1 >>= 8U;
      copy2[(uint8_t)word1]++;
      word1 >>= 8U;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[8];
      word1 = ((const uint32_t *)(const void *)T_p)[9];
      copy0[(uint8_t)word2]++;
      word2 >>= 8U;
      copy1[(uint8_t)word2]++;
      word2 >>= 8U;
      copy2[(uint8_t)word2]++;
      word2 >>= 8U;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= 8U;
      copy1[(uint8_t)word3]++;
      word3 >>= 8U;
      copy2[(uint8_t)word3]++;
      word3 >>= 8U;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[10];
      word3 = ((const uint32_t *)(const void *)T_p)[11];
      copy0[(uint8_t)word0]++;
      word0 >>= 8U;
      copy1[(uint8_t)word0]++;
      word0 >>= 8U;
      copy2[(uint8_t)word0]++;
      word0 >>= 8U;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= 8U;
      copy1[(uint8_t)word1]++;
      word1 >>= 8U;
      copy2[(uint8_t)word1]++;
      word1 >>= 8U;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[12];
      word1 = ((const uint32_t *)(const void *)T_p)[13];
      copy0[(uint8_t)word2]++;
      word2 >>= 8U;
      copy1[(uint8_t)word2]++;
      word2 >>= 8U;
      copy2[(uint8_t)word2]++;
      word2 >>= 8U;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= 8U;
      copy1[(uint8_t)word3]++;
      word3 >>= 8U;
      copy2[(uint8_t)word3]++;
      word3 >>= 8U;
      copy3[word3]++;

      word2 = ((const uint32_t *)(const void *)T_p)[14];
      word3 = ((const uint32_t *)(const void *)T_p)[15];
      copy0[(uint8_t)word0]++;
      word0 >>= 8U;
      copy1[(uint8_t)word0]++;
      word0 >>= 8U;
      copy2[(uint8_t)word0]++;
      word0 >>= 8U;
      copy3[word0]++;
      copy0[(uint8_t)word1]++;
      word1 >>= 8U;
      copy1[(uint8_t)word1]++;
      word1 >>= 8U;
      copy2[(uint8_t)word1]++;
      word1 >>= 8U;
      copy3[word1]++;

      word0 = ((const uint32_t *)(const void *)T_p)[16];
      word1 = ((const uint32_t *)(const void *)T_p)[17];
      copy0[(uint8_t)word2]++;
      word2 >>= 8U;
      copy1[(uint8_t)word2]++;
      word2 >>= 8U;
      copy2[(uint8_t)word2]++;
      word2 >>= 8U;
      copy3[word2]++;
      copy0[(uint8_t)word3]++;
      word3 >>= 8U;
      copy1[(uint8_t)word3]++;
      word3 >>= 8U;
      copy2[(uint8_t)word3]++;
      word3 >>= 8U;
      copy3[word3]++;
    }

    copy0[(uint8_t)word0]++;
    word0 >>= 8U;
    copy1[(uint8_t)word0]++;
    word0 >>= 8U;
    copy2[(uint8_t)word0]++;
    word0 >>= 8U;
    copy3[word0]++;
    copy0[(uint8_t)word1]++;
    word1 >>= 8U;
    copy1[(uint8_t)word1]++;
    word1 >>= 8U;
    copy2[(uint8_t)word1]++;
    word1 >>= 8U;
    copy3[word1]++;

    T_p += 8;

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
  fast_uint_t first_word = 0;
  fast_uint_t second_word = 0;
  fast_uint_t symbol = 0;
  fast_uint_t group_number = 0;
  for (first_word = 0; first_word != ALPHABET_SIZE; first_word += 16) {
    for (symbol = first_word; symbol != first_word + 16; ++symbol) {
      for (group_number = symbol + 1; group_number != first_word + 16;
           ++group_number) {
        sa_uint_t tmp = bucket2[(group_number << 8U) + symbol];
        bucket2[(group_number << 8U) + symbol] =
            bucket2[(symbol << 8U) + group_number];
        bucket2[(symbol << 8U) + group_number] = tmp;
      }
    }

    for (second_word = first_word + 16; second_word != ALPHABET_SIZE;
         second_word += 16) {
      for (symbol = first_word; symbol != first_word + 16; ++symbol) {
        sa_uint_t *bucket2_yc = &bucket2[(second_word << 8U) + symbol];
        sa_uint_t *bucket2_cy = &bucket2[(symbol << 8U) + second_word];

        sa_uint_t tmp00 = bucket2_yc[(size_t)0 * 256];
        bucket2_yc[(size_t)0 * 256] = bucket2_cy[0];
        bucket2_cy[0] = tmp00;
        sa_uint_t tmp01 = bucket2_yc[(size_t)1 * 256];
        bucket2_yc[(size_t)1 * 256] = bucket2_cy[1];
        bucket2_cy[1] = tmp01;
        sa_uint_t tmp02 = bucket2_yc[(size_t)2 * 256];
        bucket2_yc[(size_t)2 * 256] = bucket2_cy[2];
        bucket2_cy[2] = tmp02;
        sa_uint_t tmp03 = bucket2_yc[(size_t)3 * 256];
        bucket2_yc[(size_t)3 * 256] = bucket2_cy[3];
        bucket2_cy[3] = tmp03;
        sa_uint_t tmp04 = bucket2_yc[(size_t)4 * 256];
        bucket2_yc[(size_t)4 * 256] = bucket2_cy[4];
        bucket2_cy[4] = tmp04;
        sa_uint_t tmp05 = bucket2_yc[(size_t)5 * 256];
        bucket2_yc[(size_t)5 * 256] = bucket2_cy[5];
        bucket2_cy[5] = tmp05;
        sa_uint_t tmp06 = bucket2_yc[(size_t)6 * 256];
        bucket2_yc[(size_t)6 * 256] = bucket2_cy[6];
        bucket2_cy[6] = tmp06;
        sa_uint_t tmp07 = bucket2_yc[(size_t)7 * 256];
        bucket2_yc[(size_t)7 * 256] = bucket2_cy[7];
        bucket2_cy[7] = tmp07;
        sa_uint_t tmp08 = bucket2_yc[(size_t)8 * 256];
        bucket2_yc[(size_t)8 * 256] = bucket2_cy[8];
        bucket2_cy[8] = tmp08;
        sa_uint_t tmp09 = bucket2_yc[(size_t)9 * 256];
        bucket2_yc[(size_t)9 * 256] = bucket2_cy[9];
        bucket2_cy[9] = tmp09;
        sa_uint_t tmp10 = bucket2_yc[(size_t)10 * 256];
        bucket2_yc[(size_t)10 * 256] = bucket2_cy[10];
        bucket2_cy[10] = tmp10;
        sa_uint_t tmp11 = bucket2_yc[(size_t)11 * 256];
        bucket2_yc[(size_t)11 * 256] = bucket2_cy[11];
        bucket2_cy[11] = tmp11;
        sa_uint_t tmp12 = bucket2_yc[(size_t)12 * 256];
        bucket2_yc[(size_t)12 * 256] = bucket2_cy[12];
        bucket2_cy[12] = tmp12;
        sa_uint_t tmp13 = bucket2_yc[(size_t)13 * 256];
        bucket2_yc[(size_t)13 * 256] = bucket2_cy[13];
        bucket2_cy[13] = tmp13;
        sa_uint_t tmp14 = bucket2_yc[(size_t)14 * 256];
        bucket2_yc[(size_t)14 * 256] = bucket2_cy[14];
        bucket2_cy[14] = tmp14;
        sa_uint_t tmp15 = bucket2_yc[(size_t)15 * 256];
        bucket2_yc[(size_t)15 * 256] = bucket2_cy[15];
        bucket2_cy[15] = tmp15;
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
      sa_uint_t *RESTRICT bucket2_p = &bucket2[symbol << 8U];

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
  fast_sint_t omp_block_start = bounds.start;
  fast_sint_t omp_block_end = bounds.end;

  sa_uint_t *RESTRICT bucket1 = bucket_buffers.bucket1;
  sa_uint_t *RESTRICT bucket2 = bucket_buffers.bucket2;

  {
    fast_sint_t scan_index = omp_block_start;
    fast_sint_t other_index = (fast_sint_t)index;
    if (omp_block_end < other_index) {
      other_index = omp_block_end;
    }
    for (; scan_index < other_index; ++scan_index) {
      fast_uint_t symbol = text[scan_index];
      fast_uint_t bucket_position = bucket1[symbol]++;
      fast_sint_t offset = (fast_sint_t)(index - bucket_position);

      if (offset != 0) {
        fast_uint_t pair_index =
            (((fast_uint_t)text[bucket_position +
                                ((fast_uint_t)0 - (fast_uint_t)(offset < 0))])
             << 8U) +
            symbol;
        permutation[bucket2[pair_index]++] = (sa_uint_t)scan_index;
      }
    }
  }

  {
    fast_sint_t scan_index = (fast_sint_t)index;
    fast_sint_t other_index = omp_block_end;
    if (omp_block_start > scan_index) {
      scan_index = omp_block_start;
    }
    for (scan_index += 1; scan_index <= other_index; ++scan_index) {
      fast_uint_t symbol = text[scan_index - 1];
      fast_uint_t bucket_position = bucket1[symbol]++;
      fast_sint_t offset = (fast_sint_t)(index - bucket_position);

      if (offset != 0) {
        fast_uint_t pair_index =
            (((fast_uint_t)text[bucket_position +
                                ((fast_uint_t)0 - (fast_uint_t)(offset < 0))])
             << 8U) +
            symbol;
        permutation[bucket2[pair_index]++] = (sa_uint_t)scan_index;
      }
    }
  }
}

static void libsais_unbwt_init_single(const uint8_t *RESTRICT text,
                                      sa_uint_t *RESTRICT permutation,
                                      sa_sint_t length, const sa_sint_t *freq,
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

  if (freq != NULL) {
    memcpy(bucket1, freq, ALPHABET_SIZE * sizeof(sa_uint_t));
  } else {
    memset(bucket1, 0, ALPHABET_SIZE * sizeof(sa_uint_t));
    libsais_unbwt_compute_histogram(text, length, bucket1);
  }

  memset(bucket2, 0, (size_t)ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t));
  libsais_unbwt_compute_bigram_histogram_single(text, bucket1, bucket2, index);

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

#ifdef LIBSAIS_OPENMP

static void libsais_unbwt_compute_bigram_histogram_parallel(
    const uint8_t *RESTRICT T, fast_uint_t index, sa_uint_t *RESTRICT bucket1,
    sa_uint_t *RESTRICT bucket2, fast_sint_t omp_block_start,
    fast_sint_t omp_block_size) {
  fast_sint_t i;
  for (i = omp_block_start; i < omp_block_start + omp_block_size; ++i) {
    fast_uint_t c = T[i];
    fast_uint_t p = bucket1[c]++;
    fast_sint_t t = (fast_sint_t)(index - p);

    if (t != 0) {
      fast_uint_t w =
          (((fast_uint_t)T[p + ((fast_uint_t)0 - (fast_uint_t)(t < 0))])
           << 8U) +
          c;
      bucket2[w]++;
    }
  }
}

static void libsais_unbwt_init_parallel(
    const uint8_t *RESTRICT T, sa_uint_t *RESTRICT P, sa_sint_t n,
    const sa_sint_t *freq, const sa_uint_t *RESTRICT I,
    sa_uint_t *RESTRICT bucket2, uint16_t *RESTRICT fastbits,
    sa_uint_t *RESTRICT buckets, sa_sint_t threads) {
  sa_uint_t bucket1[ALPHABET_SIZE];

  fast_uint_t index = I[0];
  fast_uint_t lastc = T[0];
  fast_uint_t shift = 0;
  while (((sa_uint_t)n >> shift) >
         ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
    shift++;
  }

  memset(bucket1, 0, ALPHABET_SIZE * sizeof(sa_uint_t));
  memset(bucket2, 0, ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t));

#pragma omp parallel num_threads(threads) if (threads > 1 && n >= 65536)
  {
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();

    if (omp_num_threads == 1) {
      libsais_unbwt_init_single(T, P, n, freq, I, bucket2, fastbits);
    } else {
      sa_uint_t *RESTRICT bucket1_local =
          buckets +
          omp_thread_num * (ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE));
      sa_uint_t *RESTRICT bucket2_local = bucket1_local + ALPHABET_SIZE;

      fast_sint_t omp_block_stride =
          (fast_sint_t)((fast_uint_t)(n / omp_num_threads) & ~(fast_uint_t)15U);
      fast_sint_t omp_block_start = omp_thread_num * omp_block_stride;
      fast_sint_t omp_block_size = omp_thread_num < omp_num_threads - 1
                                       ? omp_block_stride
                                       : n - omp_block_start;

      {
        memset(bucket1_local, 0, ALPHABET_SIZE * sizeof(sa_uint_t));
        libsais_unbwt_compute_histogram(T + omp_block_start, omp_block_size,
                                        bucket1_local);
      }

#pragma omp barrier

      LIBSAIS_OMP_MASTER{{sa_uint_t *RESTRICT bucket1_temp = buckets;

      fast_sint_t t;
      for (t = 0; t < omp_num_threads; ++t,
          bucket1_temp += ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE)) {
        fast_sint_t c;
        for (c = 0; c < ALPHABET_SIZE; c += 1) {
          sa_uint_t A = bucket1[c], B = bucket1_temp[c];
          bucket1[c] = A + B;
          bucket1_temp[c] = A;
        }
      }
    }

    {
      fast_uint_t sum, c;
      for (sum = 1, c = 0; c < ALPHABET_SIZE; ++c) {
        fast_uint_t prev = sum;
        sum += bucket1[c];
        bucket1[c] = (sa_uint_t)prev;
      }
    }
  }

#pragma omp barrier

  {
    fast_sint_t c;
    for (c = 0; c < ALPHABET_SIZE; c += 1) {
      sa_uint_t A = bucket1[c], B = bucket1_local[c];
      bucket1_local[c] = A + B;
    }

    memset(bucket2_local, 0, ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t));
    libsais_unbwt_compute_bigram_histogram_parallel(
        T, index, bucket1_local, bucket2_local, omp_block_start,
        omp_block_size);
  }

#pragma omp barrier

  {
    fast_sint_t omp_bucket2_stride =
        ((ALPHABET_SIZE * ALPHABET_SIZE) / omp_num_threads) & (-16);
    fast_sint_t omp_bucket2_start = omp_thread_num * omp_bucket2_stride;
    fast_sint_t omp_bucket2_size =
        omp_thread_num < omp_num_threads - 1
            ? omp_bucket2_stride
            : (ALPHABET_SIZE * ALPHABET_SIZE) - omp_bucket2_start;

    sa_uint_t *RESTRICT bucket2_temp = buckets + ALPHABET_SIZE;

    fast_sint_t t;
    for (t = 0; t < omp_num_threads;
         ++t, bucket2_temp += ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE)) {
      fast_sint_t c;
      for (c = omp_bucket2_start; c < omp_bucket2_start + omp_bucket2_size;
           c += 1) {
        sa_uint_t A = bucket2[c], B = bucket2_temp[c];
        bucket2[c] = A + B;
        bucket2_temp[c] = A;
      }
    }
  }

#pragma omp barrier

  LIBSAIS_OMP_MASTER {

    libsais_unbwt_calculate_fastbits(bucket2, fastbits,
                                     (LIBSAIS_FASTBIT_PARAMETERS){
                                         .lastc = lastc,
                                         .shift = shift,
                                     });

    {
      fast_sint_t t;
      for (t = omp_num_threads - 1; t >= 1; --t) {
        sa_uint_t *RESTRICT dst_bucket1 =
            buckets + t * (ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE));
        sa_uint_t *RESTRICT src_bucket1 =
            dst_bucket1 - (ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE));

        memcpy(dst_bucket1, src_bucket1, ALPHABET_SIZE * sizeof(sa_uint_t));
      }

      memcpy(buckets, bucket1, ALPHABET_SIZE * sizeof(sa_uint_t));
    }
  }

#pragma omp barrier

  {
    fast_sint_t c;
    for (c = 0; c < ALPHABET_SIZE * ALPHABET_SIZE; c += 1) {
      sa_uint_t A = bucket2[c], B = bucket2_local[c];
      bucket2_local[c] = A + B;
    }

    libsais_unbwt_calculate_biPSI(T, P,
                                  (LIBSAIS_UNBWT_BUCKETS){
                                      .bucket1 = bucket1_local,
                                      .bucket2 = bucket2_local,
                                  },
                                  index,
                                  (LIBSAIS_BLOCK_BOUNDS){
                                      .start = omp_block_start,
                                      .end = omp_block_start + omp_block_size,
                                  });
  }

#pragma omp barrier

  LIBSAIS_OMP_MASTER {
    memcpy(bucket2,
           buckets + ALPHABET_SIZE +
               (omp_num_threads - 1) *
                   (ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE)),
           ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t));
  }
}
}
}

#endif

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

  while (blocks > 8) {
    fast_uint_t i0 = samples[0];
    fast_uint_t i1 = samples[1];
    fast_uint_t i2 = samples[2];
    fast_uint_t i3 = samples[3];
    fast_uint_t i4 = samples[4];
    fast_uint_t i5 = samples[5];
    fast_uint_t i6 = samples[6];
    fast_uint_t i7 = samples[7];
    libsais_unbwt_decode_8(output + offset, &params, &i0, &i1, &i2, &i3, &i4,
                           &i5, &i6, &i7, (fast_uint_t)sample_rate >> 1U);
    samples += 8;
    blocks -= 8;
    offset += 8 * (fast_uint_t)sample_rate;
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
}

static void libsais_unbwt_decode_omp(const uint8_t *RESTRICT text,
                                     uint8_t *RESTRICT output,
                                     const sa_uint_t *RESTRICT permutation,
                                     sa_sint_t length, sa_sint_t sample_rate,
                                     const sa_uint_t *RESTRICT samples,
                                     const sa_uint_t *RESTRICT bucket2,
                                     const uint16_t *RESTRICT fastbits,
                                     sa_sint_t threads) {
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

#ifdef LIBSAIS_OPENMP
  fast_sint_t max_threads = blocks < threads ? blocks : threads;
#pragma omp parallel num_threads(max_threads) if (max_threads > 1 &&           \
                                                      length >= 65536)
#endif
  {
#ifdef LIBSAIS_OPENMP
    fast_sint_t omp_thread_num = omp_get_thread_num();
    fast_sint_t omp_num_threads = omp_get_num_threads();
#else
    UNUSED(threads);

    fast_sint_t omp_thread_num = 0;
    fast_sint_t omp_num_threads = 1;
#endif

    fast_sint_t omp_block_stride = blocks / omp_num_threads;
    fast_sint_t omp_block_remainder = blocks % omp_num_threads;
    fast_sint_t omp_block_size =
        omp_block_stride + (omp_thread_num < omp_block_remainder);
    fast_sint_t omp_block_start =
        (omp_block_stride * omp_thread_num) +
        (omp_thread_num < omp_block_remainder ? omp_thread_num
                                              : omp_block_remainder);

    const LIBSAIS_UNBWT_DECODE_RANGE range = {
        .length = length,
        .sample_rate = sample_rate,
        .samples = samples + omp_block_start,
        .bucket2 = bucket2,
        .fastbits = fastbits,
        .blocks = omp_block_size,
        .remainder = omp_thread_num < omp_num_threads - 1
                         ? (fast_uint_t)sample_rate
                         : remainder,
    };
    libsais_unbwt_decode(output + (sample_rate * omp_block_start), permutation,
                         &range);
  }

  output[length - 1] = (uint8_t)lastc;
}

static sa_sint_t
libsais_unbwt_core(const uint8_t *RESTRICT text, uint8_t *RESTRICT output,
                   sa_uint_t *RESTRICT permutation, sa_sint_t length,
                   const sa_sint_t *freq, sa_sint_t sample_rate,
                   const sa_uint_t *RESTRICT samples,
                   sa_uint_t *RESTRICT bucket2, uint16_t *RESTRICT fastbits,
#ifdef LIBSAIS_OPENMP
                   sa_uint_t *RESTRICT buckets,
#else
                   const sa_uint_t *RESTRICT buckets,
#endif
                   sa_sint_t threads) {
#ifdef LIBSAIS_OPENMP
  if (threads > 1 && length >= LIBSAIS_PARALLEL_UNBWT_THRESHOLD) {
    libsais_unbwt_init_parallel(text, permutation, length, freq, samples,
                                bucket2, fastbits, buckets, threads);
  } else
#else
  UNUSED(buckets);
#endif
  {
    libsais_unbwt_init_single(text, permutation, length, freq, samples, bucket2,
                              fastbits);
  }

  libsais_unbwt_decode_omp(text, output, permutation, length, sample_rate,
                           samples, bucket2, fastbits, threads);
  return 0;
}

static sa_sint_t libsais_unbwt_main(const uint8_t *text, uint8_t *output,
                                    sa_uint_t *permutation, sa_sint_t length,
                                    const sa_sint_t *freq,
                                    sa_sint_t sample_rate,
                                    const sa_uint_t *samples,
                                    sa_sint_t threads) {
  fast_uint_t shift = 0;
  while (((sa_uint_t)length >> shift) >
         ((sa_uint_t)1U << (unsigned)UNBWT_FASTBITS)) {
    shift++;
  }

  sa_uint_t *RESTRICT bucket2 = (sa_uint_t *)libsais_alloc_aligned(
      (size_t)ALPHABET_SIZE * ALPHABET_SIZE * sizeof(sa_uint_t), 4096);
  uint16_t *RESTRICT fastbits = (uint16_t *)libsais_alloc_aligned(
      ((size_t)1 + (size_t)((sa_uint_t)length >> shift)) * sizeof(uint16_t),
      4096);
  sa_uint_t *RESTRICT buckets =
      threads > 1 && length >= LIBSAIS_PARALLEL_UNBWT_THRESHOLD
          ? (sa_uint_t *)libsais_alloc_aligned(
                (size_t)threads *
                    (ALPHABET_SIZE + (ALPHABET_SIZE * ALPHABET_SIZE)) *
                    sizeof(sa_uint_t),
                4096)
          : NULL;

  sa_sint_t index =
      bucket2 != NULL && fastbits != NULL &&
              (buckets != NULL || threads == 1 ||
               length < LIBSAIS_PARALLEL_UNBWT_THRESHOLD)
          ? libsais_unbwt_core(text, output, permutation, length, freq,
                               sample_rate, samples, bucket2, fastbits, buckets,
                               threads)
          : -2;

  libsais_free_aligned(buckets);
  libsais_free_aligned(fastbits);
  libsais_free_aligned(bucket2);

  return index;
}

int32_t libsais_unbwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                      int32_t length, const int32_t *freq, int32_t index) {
  return libsais_unbwt_aux(text, output, workspace, length, freq, length,
                           &index);
}

int32_t libsais_unbwt_aux(const uint8_t *text, uint8_t *output,
                          int32_t *workspace, int32_t length,
                          const int32_t *freq, int32_t sample_rate,
                          const int32_t *sample_indices) {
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

  return libsais_unbwt_main(text, output, (sa_uint_t *)workspace, length, freq,
                            sample_rate, (const sa_uint_t *)sample_indices, 1);
}

#ifdef LIBSAIS_OPENMP

int32_t libsais_unbwt_omp(const uint8_t *text, uint8_t *output,
                          int32_t *workspace, int32_t length,
                          const int32_t *freq, int32_t index, int32_t threads) {
  return libsais_unbwt_aux_omp(text, output, workspace, length, freq, length,
                               &index, threads);
}

int32_t libsais_unbwt_aux_omp(const uint8_t *text, uint8_t *output,
                              int32_t *workspace, int32_t length,
                              const int32_t *freq, int32_t sample_rate,
                              const int32_t *sample_indices, int32_t threads) {
  if ((text == NULL) || (output == NULL) || (workspace == NULL) ||
      (length < 0) ||
      ((sample_rate != length) &&
       ((sample_rate < 2) ||
        (((sa_uint_t)sample_rate & ((sa_uint_t)sample_rate - 1U)) != 0))) ||
      (sample_indices == NULL) || (threads < 0)) {
    return -1;
  } else if (length <= 1) {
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

  threads =
      threads > 0 ? threads : (omp_get_max_threads() / omp_get_num_threads());
  threads = threads > 0 ? threads : 1;

  return libsais_unbwt_main(text, output, (sa_uint_t *)workspace, length, freq,
                            sample_rate, (const sa_uint_t *)sample_indices,
                            threads);
}

#endif
