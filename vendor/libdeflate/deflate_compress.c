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

#include "lib_common.h"

#include "common_defs.h"
#include "deflate_compress.h"
#include "deflate_constants.h"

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
#include "hc_matchfinder.h"
#include "ht_matchfinder.h"
#include "matchfinder_defs.h"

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
