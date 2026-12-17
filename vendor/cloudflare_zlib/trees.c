/* trees.c -- output deflated data using Huffman coding
 * Copyright (C) 1995-2021 Jean-loup Gailly
 * detect_data_type() function provided freely by Cosmin Truta, 2006
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "deflate.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"
#include <stdint.h>

#ifdef ZLIB_DEBUG
#include <ctype.h>
#include <inttypes.h>
#endif

enum {
  MAX_BL_BITS = 7,
};

enum {
  END_BLOCK = 256,
};

enum {
  REP_3_6 = 16,
};

enum {
  REPZ_3_10 = 17,
};

enum {
  REPZ_11_138 = 18,
};

static const int extra_lbits[LENGTH_CODES] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};

static const int extra_dbits[D_CODES] = {
    0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

static const int extra_blbits[BL_CODES] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 7,
};

static const uint8_t bl_order[BL_CODES] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
};

enum {
  DIST_CODE_LEN = 512,
};

enum { MAX_BL_CODE_RUN = 138 };
static const uint32_t binary_block_mask = UINT32_C(0xf3ffc07f);

#if defined(GEN_TREES_H) || !defined(STDC)

static ct_data static_ltree[L_CODES + 2];

static ct_data static_dtree[D_CODES];

uint8_t _dist_code[DIST_CODE_LEN];

uint8_t _length_code[MAX_MATCH - MIN_MATCH + 1];

static int base_length[LENGTH_CODES];

static int base_dist[D_CODES];

#else
#include "trees.h"
#endif

struct static_tree_desc_s {
  const ct_data *static_tree;
  const int *extra_bits;
  int extra_base;
  int elems;
  int max_length;
};

#ifdef NO_INIT_GLOBAL_POINTERS
static static_tree_desc static_l_desc = {
    static_ltree, extra_lbits, LITERALS + 1, L_CODES, MAX_BITS,
};
static static_tree_desc static_d_desc = {
    static_dtree, extra_dbits, 0, D_CODES, MAX_BITS,
};
static static_tree_desc static_bl_desc = {
    (const ct_data *)0, extra_blbits, 0, BL_CODES, MAX_BL_BITS,
};
#else
static const static_tree_desc static_l_desc = {
    static_ltree, extra_lbits, LITERALS + 1, L_CODES, MAX_BITS,
};
static const static_tree_desc static_d_desc = {
    static_dtree, extra_dbits, 0, D_CODES, MAX_BITS,
};
static const static_tree_desc static_bl_desc = {
    (const ct_data *)0, extra_blbits, 0, BL_CODES, MAX_BL_BITS,
};
#endif

static void tr_static_init(void);
static void init_block(deflate_state *stream_state);
static void pqdownheap(deflate_state *stream_state, ct_data *tree,
                       int heap_index);
static void gen_bitlen(deflate_state *stream_state, tree_desc *desc);
static void gen_codes(ct_data *tree, int max_code, const uint16_t *bl_count);
static void build_tree(deflate_state *stream_state, tree_desc *desc);
static void scan_tree(deflate_state *stream_state, ct_data *tree, int max_code);
static void send_tree(deflate_state *stream_state, ct_data *tree, int max_code);
static int build_bl_tree(deflate_state *stream_state);
typedef struct {
  int lcodes;
  int dcodes;
  int blcodes;
} tree_counts;
static void send_all_trees(deflate_state *stream_state, tree_counts counts);
static void compress_block(deflate_state *stream_state, const ct_data *ltree,
                           const ct_data *dtree);
static int detect_data_type(deflate_state *stream_state);
typedef struct {
  unsigned code;
  int length;
} reverse_args;
static unsigned bi_reverse(reverse_args args);
static void bi_windup(deflate_state *stream_state);
static void bi_flush(deflate_state *stream_state);
typedef struct {
  unsigned len;
  int header;
} block_copy_args;
static void copy_block(deflate_state *stream_state, uint8_t *buf,
                       block_copy_args args);

#ifdef GEN_TREES_H
static void gen_trees_header OF(void);
#endif

#ifndef ZLIB_DEBUG
#define send_code(stream_state, c, tree)                                       \
  send_bits(stream_state, (tree)[c].Code, (tree)[c].Len)

#else
#define send_code(stream_state, c, tree)                                       \
  {                                                                            \
    if (z_verbose > 2)                                                         \
      fprintf(stderr, "\ncd %3d ", (c));                                       \
    send_bits(stream_state, tree[c].Code, tree[c].Len);                        \
  }
#endif

static void send_bits(deflate_state *stream_state, uint64_t val, int len) {
#ifdef ZLIB_DEBUG
  Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
  Assert(len > 0 && len <= 64, "invalid length");
  stream_state->bits_sent += len;
#endif

  stream_state->bi_buf ^= (val << (unsigned)stream_state->bi_valid);
  stream_state->bi_valid += len;
  if (stream_state->bi_valid >= 64) {
    *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
        stream_state->bi_buf;
    stream_state->pending += 8;
    stream_state->bi_valid -= 64;
    stream_state->bi_buf = val >> (unsigned)(len - stream_state->bi_valid);
  }
}

static void tr_static_init() {
#if defined(GEN_TREES_H) || !defined(STDC)
  static int static_init_done = 0;
  int n_count;
  int bits;
  int length;
  int code;
  int dist;
  uint16_t bl_count[MAX_BITS + 1];

  if (static_init_done)
    return;

#ifdef NO_INIT_GLOBAL_POINTERS
  static_l_desc.static_tree = static_ltree;
  static_l_desc.extra_bits = extra_lbits;
  static_d_desc.static_tree = static_dtree;
  static_d_desc.extra_bits = extra_dbits;
  static_bl_desc.extra_bits = extra_blbits;
#endif

  length = 0;
  for (code = 0; code < LENGTH_CODES - 1; code++) {
    base_length[code] = length;
    for (n_count = 0U; n_count < (1U << extra_lbits[code]); n_count++) {
      _length_code[length++] = (uint8_t)code;
    }
  }
  Assert(length == 256, "tr_static_init: length != 256");

  _length_code[length - 1] = (uint8_t)code;

  dist = 0;
  for (code = 0; code < 16; code++) {
    base_dist[code] = dist;
    for (n_count = 0U; n_count < (1U << extra_dbits[code]); n_count++) {
      _dist_code[dist++] = (uint8_t)code;
    }
  }
  Assert(dist == 256, "tr_static_init: dist != 256");
  dist >>= 7U;
  for (; code < D_CODES; code++) {
    base_dist[code] = dist << 7U;
    for (n_count = 0U; n_count < (1U << (extra_dbits[code] - 7)); n_count++) {
      _dist_code[256 + dist++] = (uint8_t)code;
    }
  }
  Assert(dist == 256, "tr_static_init: 256+dist != 512");

  for (bits = 0; bits <= MAX_BITS; bits++)
    bl_count[bits] = 0;
  n_count = 0;
  while (n_count <= 143)
    static_ltree[n_count++].Len = 8, bl_count[8]++;
  while (n_count <= 255)
    static_ltree[n_count++].Len = 9, bl_count[9]++;
  while (n_count <= 279)
    static_ltree[n_count++].Len = 7, bl_count[7]++;
  while (n_count <= 287)
    static_ltree[n_count++].Len = 8, bl_count[8]++;

  gen_codes(static_ltree, L_CODES + 1, bl_count);

  for (n_count = 0; n_count < D_CODES; n_count++) {
    static_dtree[n_count].Len = 5;
    static_dtree[n_count].Code =
        bi_reverse((reverse_args){(unsigned)n_count, 5});
  }
  static_init_done = 1;

#ifdef GEN_TREES_H
  gen_trees_header();
#endif
#endif
}

#ifdef GEN_TREES_H
#ifndef ZLIB_DEBUG
#include <stdio.h>
#endif

#define SEPARATOR(i, last, width)                                              \
  ((i) == (last) ? "\n};\n\n" : ((i) % (width) == (width) - 1 ? ",\n" : ", "))

void gen_trees_header(void) {
  FILE *header = fopen("trees.h", "w");
  int i;

  Assert(header != 0, "Can't open trees.h");
  if (header == 0)
    return;
  fprintf(header, "/* header created automatically with -DGEN_TREES_H */\n\n");

  fprintf(header, "static const ct_data static_ltree[L_CODES+2] = {\n");
  for (i = 0; i < L_CODES + 2; i++) {
    fprintf(header, "{{%3u},{%3u}}%s", static_ltree[i].Code,
            static_ltree[i].Len, SEPARATOR(i, L_CODES + 1, 5));
  }

  fprintf(header, "static const ct_data static_dtree[D_CODES] = {\n");
  for (i = 0; i < D_CODES; i++) {
    fprintf(header, "{{%2u},{%2u}}%s", static_dtree[i].Code,
            static_dtree[i].Len, SEPARATOR(i, D_CODES - 1, 5));
  }

  fprintf(header,
          "const uint8_t ZLIB_INTERNAL _dist_code[DIST_CODE_LEN] = {\n");
  for (i = 0; i < DIST_CODE_LEN; i++) {
    fprintf(header, "%2u%s", _dist_code[i],
            SEPARATOR(i, DIST_CODE_LEN - 1, 20));
  }

  fprintf(
      header,
      "const uint8_t ZLIB_INTERNAL _length_code[MAX_MATCH-MIN_MATCH+1]= {\n");
  for (i = 0; i < MAX_MATCH - MIN_MATCH + 1; i++) {
    fprintf(header, "%2u%s", _length_code[i],
            SEPARATOR(i, MAX_MATCH - MIN_MATCH, 20));
  }

  fprintf(header, "static const int base_length[LENGTH_CODES] = {\n");
  for (i = 0; i < LENGTH_CODES; i++) {
    fprintf(header, "%1d%s", base_length[i],
            SEPARATOR(i, LENGTH_CODES - 1, 20));
  }

  fprintf(header, "static const int base_dist[D_CODES] = {\n");
  for (i = 0; i < D_CODES; i++) {
    fprintf(header, "%5d%s", base_dist[i], SEPARATOR(i, D_CODES - 1, 10));
  }

  fclose(header);
}
#endif

void ZLIB_INTERNAL _tr_init(deflate_state *stream_state) {
  tr_static_init();

  stream_state->l_desc.dyn_tree = stream_state->dyn_ltree;
  stream_state->l_desc.stat_desc = &static_l_desc;

  stream_state->d_desc.dyn_tree = stream_state->dyn_dtree;
  stream_state->d_desc.stat_desc = &static_d_desc;

  stream_state->bl_desc.dyn_tree = stream_state->bl_tree;
  stream_state->bl_desc.stat_desc = &static_bl_desc;

  stream_state->bi_buf = 0;
  stream_state->bi_valid = 0;
#ifdef ZLIB_DEBUG
  stream_state->compressed_len = 0L;
  stream_state->bits_sent = 0L;
#endif

  init_block(stream_state);
}

static void init_block(deflate_state *stream_state) {
  int n_count = 0;

  for (n_count = 0; n_count < L_CODES; n_count++) {
    stream_state->dyn_ltree[n_count].Freq = 0;
  }
  for (n_count = 0; n_count < D_CODES; n_count++) {
    stream_state->dyn_dtree[n_count].Freq = 0;
  }
  for (n_count = 0; n_count < BL_CODES; n_count++) {
    stream_state->bl_tree[n_count].Freq = 0;
  }

  stream_state->dyn_ltree[END_BLOCK].Freq = 1;
  stream_state->opt_len = stream_state->static_len = 0L;
  stream_state->sym_next = stream_state->matches = 0;
}

#define SMALLEST 1

#define pqremove(stream_state, tree, top)                                      \
  {                                                                            \
    (top) = (stream_state)->heap[SMALLEST];                                    \
    (stream_state)->heap[SMALLEST] =                                           \
        (stream_state)->heap[(stream_state)->heap_len--];                      \
    pqdownheap(stream_state, tree, SMALLEST);                                  \
  }

#define smaller(tree, n_count, m_count, depth)                                 \
  ((tree)[n_count].Freq < (tree)[m_count].Freq ||                              \
   ((tree)[n_count].Freq == (tree)[m_count].Freq &&                            \
    (depth)[n_count] <= (depth)[m_count]))

static void pqdownheap(deflate_state *stream_state, ct_data *tree,
                       int heap_index) {
  int heap_value = stream_state->heap[heap_index];
  int child_index = heap_index * 2;
  while (child_index <= stream_state->heap_len) {

    if (child_index < stream_state->heap_len &&
        smaller(tree, stream_state->heap[child_index + 1],
                stream_state->heap[child_index], stream_state->depth)) {
      child_index++;
    }

    if (smaller(tree, heap_value, stream_state->heap[child_index],
                stream_state->depth)) {
      break;
    }

    stream_state->heap[heap_index] = stream_state->heap[child_index];
    heap_index = child_index;

    child_index *= 2;
  }
  stream_state->heap[heap_index] = heap_value;
}

static void gen_bitlen(deflate_state *stream_state, tree_desc *desc) {
  ct_data *tree = desc->dyn_tree;
  int max_code = desc->max_code;
  const ct_data *stree = desc->stat_desc->static_tree;
  const intf *extra = desc->stat_desc->extra_bits;
  int base = desc->stat_desc->extra_base;
  int max_length = desc->stat_desc->max_length;
  int height_value = 0;
  int n_count = 0;
  int m_count = 0;
  int bits = 0;
  int xbits = 0;
  uint16_t frequency = 0;
  int overflow = 0;

  for (bits = 0; bits <= MAX_BITS; bits++) {
    stream_state->bl_count[bits] = 0;
  }

  tree[stream_state->heap[stream_state->heap_max]].Len = 0;

  for (height_value = stream_state->heap_max + 1; height_value < HEAP_SIZE;
       height_value++) {
    n_count = stream_state->heap[height_value];
    bits = tree[tree[n_count].Dad].Len + 1;
    if (bits > max_length) {
      bits = max_length, overflow++;
    }
    tree[n_count].Len = (uint16_t)bits;

    if (n_count > max_code) {
      continue;
    }

    stream_state->bl_count[bits]++;
    xbits = 0;
    if (n_count >= base) {
      xbits = extra[n_count - base];
    }
    frequency = tree[n_count].Freq;
    stream_state->opt_len +=
        (uint64_t)(ulg)frequency * (uint64_t)(bits + xbits);
    if (stree) {
      stream_state->static_len +=
          (uint64_t)(ulg)frequency * (uint64_t)(stree[n_count].Len + xbits);
    }
  }
  if (overflow == 0) {
    return;
  }

  Trace((stderr, "\nbit length overflow\n"));

  do {
    bits = max_length - 1;
    while (stream_state->bl_count[bits] == 0) {
      bits--;
    }
    stream_state->bl_count[bits]--;
    stream_state->bl_count[bits + 1] += 2;
    stream_state->bl_count[max_length]--;

    overflow -= 2;
  } while (overflow > 0);

  for (bits = max_length; bits != 0; bits--) {
    n_count = stream_state->bl_count[bits];
    while (n_count != 0) {
      m_count = stream_state->heap[--height_value];
      if (m_count > max_code) {
        continue;
      }
      if ((unsigned)tree[m_count].Len != (unsigned)bits) {
        Trace((stderr, "code %d bits %d->%d\n", m_count, tree[m_count].Len,
               bits));
        stream_state->opt_len +=
            (uint64_t)((long)bits - (long)tree[m_count].Len) *
            (uint64_t)(long)tree[m_count].Freq;
        tree[m_count].Len = (uint16_t)bits;
      }
      n_count--;
    }
  }
}

static void gen_codes(ct_data *tree, int max_code, const uint16_t *bl_count)

{
  uint16_t next_code[MAX_BITS + 1];
  uint16_t code = 0;
  int bits = 0;
  int n_count = 0;

  for (bits = 1; bits <= MAX_BITS; bits++) {
    next_code[bits] = code =
        (uint16_t)(((unsigned)code + bl_count[bits - 1]) << 1U);
  }

  Assert(code + bl_count[MAX_BITS] - 1 == (1U << MAX_BITS) - 1,
         "inconsistent bit counts");
  Tracev((stderr, "\ngen_codes: max_code %d ", max_code));

  for (n_count = 0; n_count <= max_code; n_count++) {
    int len = tree[n_count].Len;
    if (len == 0) {
      continue;
    }

    tree[n_count].Code = bi_reverse((reverse_args){next_code[len]++, len});

    Tracecv(tree != static_ltree,
            (stderr, "\nn %3d %c l %2d c %4x (%x) ", n_count,
             (isgraph(n_count) ? n_count : ' '), len, tree[n_count].Code,
             next_code[len] - 1));
  }
}

static void build_tree(deflate_state *stream_state, tree_desc *desc) {
  ct_data *tree = desc->dyn_tree;
  const ct_data *stree = desc->stat_desc->static_tree;
  int elems = desc->stat_desc->elems;
  int n_count = 0;
  int m_count = 0;
  int max_code = -1;
  int node = 0;

  stream_state->heap_len = 0, stream_state->heap_max = HEAP_SIZE;

  for (n_count = 0; n_count < elems; n_count++) {
    if (tree[n_count].Freq != 0) {
      stream_state->heap[++stream_state->heap_len] = max_code = n_count;
      stream_state->depth[n_count] = 0;
    } else {
      tree[n_count].Len = 0;
    }
  }

  while (stream_state->heap_len < 2) {
    node = stream_state->heap[++stream_state->heap_len] =
        (max_code < 2 ? ++max_code : 0);
    tree[node].Freq = 1;
    stream_state->depth[node] = 0;
    stream_state->opt_len--;
    if (stree) {
      stream_state->static_len -= stree[node].Len;
    }
  }
  desc->max_code = max_code;

  for (n_count = stream_state->heap_len / 2; n_count >= 1; n_count--) {
    pqdownheap(stream_state, tree, n_count);
  }

  node = elems;
  do {
    pqremove(stream_state, tree, n_count);
    m_count = stream_state->heap[SMALLEST];

    stream_state->heap[--stream_state->heap_max] = n_count;
    stream_state->heap[--stream_state->heap_max] = m_count;

    tree[node].Freq = tree[n_count].Freq + tree[m_count].Freq;
    stream_state->depth[node] =
        (uint8_t)((stream_state->depth[n_count] >= stream_state->depth[m_count]
                       ? stream_state->depth[n_count]
                       : stream_state->depth[m_count]) +
                  1);
    tree[n_count].Dad = tree[m_count].Dad = (uint16_t)node;
#ifdef DUMP_BL_TREE
    if (tree == stream_state->bl_tree) {
      fprintf(stderr, "\nnode %d(%d), sons %d(%d) %d(%d)", node,
              tree[node].Freq, n_count, tree[n_count].Freq, m_count,
              tree[m_count].Freq);
    }
#endif

    stream_state->heap[SMALLEST] = node++;
    pqdownheap(stream_state, tree, SMALLEST);

  } while (stream_state->heap_len >= 2);

  stream_state->heap[--stream_state->heap_max] = stream_state->heap[SMALLEST];

  gen_bitlen(stream_state, desc);

  gen_codes(tree, max_code, stream_state->bl_count);
}

static void scan_tree(deflate_state *stream_state, ct_data *tree,
                      int max_code) {
  int n_count = 0;
  int prevlen = -1;
  int curlen = 0;
  int nextlen = tree[0].Len;
  int count = 0;
  int max_count = 7;
  int min_count = 4;

  if (nextlen == 0) {
    max_count = MAX_BL_CODE_RUN, min_count = 3;
  }
  tree[max_code + 1].Len = (uint16_t)0xffff;

  for (n_count = 0; n_count <= max_code; n_count++) {
    curlen = nextlen;
    nextlen = tree[n_count + 1].Len;
    if (++count < max_count && curlen == nextlen) {
      continue;
    }
    if (count < min_count) {
      stream_state->bl_tree[curlen].Freq += count;
    } else if (curlen != 0) {
      if (curlen != prevlen) {
        stream_state->bl_tree[curlen].Freq++;
      }
      stream_state->bl_tree[REP_3_6].Freq++;
    } else if (count <= 10) {
      stream_state->bl_tree[REPZ_3_10].Freq++;
    } else {
      stream_state->bl_tree[REPZ_11_138].Freq++;
    }
    count = 0;
    prevlen = curlen;
    if (nextlen == 0) {
      max_count = MAX_BL_CODE_RUN, min_count = 3;
    } else if (curlen == nextlen) {
      max_count = 6, min_count = 3;
    } else {
      max_count = 7, min_count = 4;
    }
  }
}

static void send_tree(deflate_state *stream_state, ct_data *tree,
                      int max_code) {
  int n_count = 0;
  int prevlen = -1;
  int curlen = 0;
  int nextlen = tree[0].Len;
  int count = 0;
  int max_count = 7;
  int min_count = 4;

  if (nextlen == 0) {
    max_count = MAX_BL_CODE_RUN, min_count = 3;
  }

  for (n_count = 0; n_count <= max_code; n_count++) {
    curlen = nextlen;
    nextlen = tree[n_count + 1].Len;
    if (++count < max_count && curlen == nextlen) {
      continue;
    }
    if (count < min_count) {
      do {
        send_code(stream_state, curlen, stream_state->bl_tree);
      } while (--count != 0);

    } else if (curlen != 0) {
      if (curlen != prevlen) {
        send_code(stream_state, curlen, stream_state->bl_tree);
        count--;
      }
      Assert(count >= 3 && count <= 6, " 3_6?");
      send_code(stream_state, REP_3_6, stream_state->bl_tree);
      send_bits(stream_state, count - 3, 2);

    } else if (count <= 10) {
      send_code(stream_state, REPZ_3_10, stream_state->bl_tree);
      send_bits(stream_state, count - 3, 3);

    } else {
      send_code(stream_state, REPZ_11_138, stream_state->bl_tree);
      send_bits(stream_state, count - 11, 7);
    }
    count = 0;
    prevlen = curlen;
    if (nextlen == 0) {
      max_count = MAX_BL_CODE_RUN, min_count = 3;
    } else if (curlen == nextlen) {
      max_count = 6, min_count = 3;
    } else {
      max_count = 7, min_count = 4;
    }
  }
}

static int build_bl_tree(deflate_state *stream_state) {
  int max_blindex = 0;

  scan_tree(stream_state, stream_state->dyn_ltree,
            stream_state->l_desc.max_code);
  scan_tree(stream_state, stream_state->dyn_dtree,
            stream_state->d_desc.max_code);

  build_tree(stream_state, &stream_state->bl_desc);

  for (max_blindex = BL_CODES - 1; max_blindex >= 3; max_blindex--) {
    if (stream_state->bl_tree[bl_order[max_blindex]].Len != 0) {
      break;
    }
  }

  stream_state->opt_len += (3 * (max_blindex + 1)) + 5 + 5 + 4;
  Tracev((stderr, "\ndyn trees: dyn %" PRId64 ", stat %" PRId64,
          stream_state->opt_len, stream_state->static_len));

  return max_blindex;
}

static void send_all_trees(deflate_state *stream_state, tree_counts counts) {
  int rank = 0;

  Assert(counts.lcodes >= 257 && counts.dcodes >= 1 && counts.blcodes >= 4,
         "not enough codes");
  Assert(counts.lcodes <= L_CODES && counts.dcodes <= D_CODES &&
             counts.blcodes <= BL_CODES,
         "too many codes");
  Tracev((stderr, "\nbl counts: "));
  send_bits(stream_state, counts.lcodes - (LITERALS + 1), 5);
  send_bits(stream_state, counts.dcodes - 1, 5);
  send_bits(stream_state, counts.blcodes - 4, 4);
  for (rank = 0; rank < counts.blcodes; rank++) {
    Tracev((stderr, "\nbl code %2d ", bl_order[rank]));
    send_bits(stream_state, stream_state->bl_tree[bl_order[rank]].Len, 3);
  }
  Tracev((stderr, "\nbl tree: sent %" PRId64, stream_state->bits_sent));

  send_tree(stream_state, stream_state->dyn_ltree, counts.lcodes - 1);
  Tracev((stderr, "\nlit tree: sent %" PRId64, stream_state->bits_sent));

  send_tree(stream_state, stream_state->dyn_dtree, counts.dcodes - 1);
  Tracev((stderr, "\ndist tree: sent %" PRId64, stream_state->bits_sent));
}

void ZLIB_INTERNAL _tr_stored_block(deflate_state *stream_state, uint8_t *buf,
                                    uint64_t stored_len, int last)

{
  send_bits(stream_state, ((unsigned)STORED_BLOCK << 1U) + (unsigned)last, 3U);
#ifdef ZLIB_DEBUG
  stream_state->compressed_len =
      (stream_state->compressed_len + 3U + 7U) & (uint64_t)~7LU;
  stream_state->compressed_len += (stored_len + 4U) << 3U;
#endif
  copy_block(stream_state, buf, (block_copy_args){(unsigned)stored_len, 1});
}

void ZLIB_INTERNAL _tr_flush_bits(deflate_state *stream_state) {
  bi_flush(stream_state);
}

void ZLIB_INTERNAL _tr_align(deflate_state *stream_state) {
  send_bits(stream_state, (unsigned)STATIC_TREES << 1U, 3U);
  send_code(stream_state, END_BLOCK, static_ltree);
#ifdef ZLIB_DEBUG
  stream_state->compressed_len += 10L;
#endif
  bi_flush(stream_state);
}

void ZLIB_INTERNAL _tr_flush_block(deflate_state *stream_state, uint8_t *buf,
                                   uint64_t stored_len, int last)

{
  uint64_t opt_lenb = 0;
  uint64_t static_lenb = 0;
  int max_blindex = 0;

  if (stream_state->level > 0) {

    if (stream_state->strm->data_type == Z_UNKNOWN) {
      stream_state->strm->data_type = detect_data_type(stream_state);
    }

    build_tree(stream_state, &stream_state->l_desc);
    Tracev((stderr, "\nlit data: dyn %" PRId64 ", stat %" PRId64,
            stream_state->opt_len, stream_state->static_len));

    build_tree(stream_state, &stream_state->d_desc);
    Tracev((stderr, "\ndist data: dyn %" PRId64 ", stat %" PRId64,
            stream_state->opt_len, stream_state->static_len));

    max_blindex = build_bl_tree(stream_state);

    opt_lenb = (stream_state->opt_len + 3U + 7U) >> 3U;
    static_lenb = (stream_state->static_len + 3U + 7U) >> 3U;

    Tracev((stderr,
            "\nopt %" PRIu64 "(%" PRIu64 ") stat %" PRIu64 "(%" PRIu64
            ") stored %" PRIu64 " lit %u ",
            opt_lenb, stream_state->opt_len, static_lenb,
            stream_state->static_len, stored_len, stream_state->sym_next / 3));

#ifndef FORCE_STATIC
    if (static_lenb <= opt_lenb || stream_state->strategy == Z_FIXED) {
#endif
      opt_lenb = static_lenb;
    }

  } else {
    Assert(buf != (uint8_t *)0, "lost buf");
    opt_lenb = static_lenb = stored_len + 5;
  }

#ifdef FORCE_STORED
  if (buf != 0) {
#else
if (stored_len + 4 <= opt_lenb && buf != 0) {

#endif

    _tr_stored_block(stream_state, buf, stored_len, last);

  } else if (static_lenb == opt_lenb) {
    send_bits(stream_state, ((unsigned)STATIC_TREES << 1U) + (unsigned)last,
              3U);
    compress_block(stream_state, (const ct_data *)static_ltree,
                   (const ct_data *)static_dtree);
#ifdef ZLIB_DEBUG
    stream_state->compressed_len += 3 + stream_state->static_len;
#endif
  } else {
    send_bits(stream_state, ((unsigned)DYN_TREES << 1U) + (unsigned)last, 3U);
    {
      tree_counts counts = {
          stream_state->l_desc.max_code + 1,
          stream_state->d_desc.max_code + 1,
          max_blindex + 1,
      };
      send_all_trees(stream_state, counts);
    }
    compress_block(stream_state, (const ct_data *)stream_state->dyn_ltree,
                   (const ct_data *)stream_state->dyn_dtree);
#ifdef ZLIB_DEBUG
    stream_state->compressed_len += 3 + stream_state->opt_len;
#endif
  }
  Assert(stream_state->compressed_len == stream_state->bits_sent,
         "bad compressed size");
  init_block(stream_state);

  if (last) {
    bi_windup(stream_state);
#ifdef ZLIB_DEBUG
    stream_state->compressed_len += 7;
#endif
  }
  Tracev((stderr, "\ncomprlen %" PRIu64 "(%" PRIu64 ") ",
          stream_state->compressed_len >> 3U,
          stream_state->compressed_len - 7 * last));
}

int ZLIB_INTERNAL _tr_tally(deflate_state *stream_state, tally_args tally)

{
  unsigned dist = tally.dist;
  unsigned lc = tally.lc;
  stream_state->sym_buf[stream_state->sym_next++] = (uint16_t)dist;
  stream_state->sym_buf[stream_state->sym_next++] = (uint16_t)dist >> 8U;
  stream_state->sym_buf[stream_state->sym_next++] = (uint8_t)lc;
  if (dist == 0) {

    stream_state->dyn_ltree[lc].Freq++;
  } else {
    stream_state->matches++;

    dist--;
    Assert((uint16_t)dist < (ush)MAX_DIST(stream_state) &&
               (uint16_t)lc <= (ush)(MAX_MATCH - MIN_MATCH) &&
               (uint16_t)d_code(dist) < (ush)D_CODES,
           "_tr_tally: bad match");

    stream_state->dyn_ltree[_length_code[lc] + LITERALS + 1].Freq++;
    stream_state->dyn_dtree[d_code(dist)].Freq++;
  }
  return (stream_state->sym_next == stream_state->sym_end);
}

static void compress_block(deflate_state *stream_state, const ct_data *ltree,
                           const ct_data *dtree) {
  unsigned dist = 0;
  int lc = 0;
  unsigned sx = 0;
  unsigned code = 0;
  int extra = 0;

  uint64_t bit_buf = stream_state->bi_buf;
  int filled = stream_state->bi_valid;

  uint64_t val = 0;
  int len = 0;

  if (stream_state->sym_next != 0) {
    do {
      dist = stream_state->sym_buf[sx++] & 0xffU;
      dist += (stream_state->sym_buf[sx++] & 0xffU) << 8U;
      lc = stream_state->sym_buf[sx++];
      if (dist == 0) {
        uint64_t val = ltree[lc].Code;
        int len = ltree[lc].Len;
#ifdef ZLIB_DEBUG
        Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
        Assert(len > 0 && len <= 64, "invalid length");
        stream_state->bits_sent += len;
#endif
        bit_buf ^= (val << (unsigned)filled);
        filled += len;

        if (filled >= 64) {
          *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
              bit_buf;
          stream_state->pending += 8;
          filled -= 64;
          bit_buf = val >> (unsigned)(len - filled);
        }

        Tracecv(isgraph(lc), (stderr, " '%c' ", lc));
      } else {
        uint64_t val = 0;
        int len = 0;

        code = _length_code[lc];

        val = ltree[code + LITERALS + 1].Code;
        len = ltree[code + LITERALS + 1].Len;
#ifdef ZLIB_DEBUG
        Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
        Assert(len > 0 && len <= 64, "invalid length");
        stream_state->bits_sent += len;
#endif
        bit_buf ^= (val << (unsigned)filled);
        filled += len;
        if (filled >= 64) {
          *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
              bit_buf;
          stream_state->pending += 8;
          filled -= 64;
          bit_buf = val >> (unsigned)(len - filled);
        }

        extra = extra_lbits[code];
        if (extra != 0) {
          lc -= base_length[code];
          val = lc;
          len = extra;
#ifdef ZLIB_DEBUG
          Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
          Assert(len > 0 && len <= 64, "invalid length");
          stream_state->bits_sent += len;
#endif
          bit_buf ^= (val << (unsigned)filled);
          filled += len;

          if (filled >= 64) {
            *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
                bit_buf;
            stream_state->pending += 8;
            filled -= 64;
            bit_buf = val >> (unsigned)(len - filled);
          }
        }
        dist--;
        code = d_code(dist);
        Assert(code < D_CODES, "bad d_code");
        val = dtree[code].Code;
        len = dtree[code].Len;
#ifdef ZLIB_DEBUG
        Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
        Assert(len > 0 && len <= 64, "invalid length");
        stream_state->bits_sent += len;
#endif
        bit_buf ^= (val << (unsigned)filled);
        filled += len;
        if (filled >= 64) {
          *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
              bit_buf;
          stream_state->pending += 8;
          filled -= 64;
          bit_buf = val >> (unsigned)(len - filled);
        }

        extra = extra_dbits[code];
        if (extra != 0) {
          dist -= base_dist[code];

          val = dist;
          len = extra;
          bit_buf ^= (val << (unsigned)filled);
          filled += len;
#ifdef ZLIB_DEBUG
          Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
          Assert(len > 0 && len <= 64, "invalid length");
          stream_state->bits_sent += len;
#endif
          if (filled >= 64) {
            *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) =
                bit_buf;
            stream_state->pending += 8;
            filled -= 64;
            bit_buf = val >> (unsigned)(len - filled);
          }
        }
      }

      Assert(stream_state->pending < stream_state->lit_bufsize + sx,
             "pendingBuf overflow");

    } while (sx < stream_state->sym_next);
  }

  val = ltree[END_BLOCK].Code;
  len = ltree[END_BLOCK].Len;

#ifdef ZLIB_DEBUG
  Tracevv((stderr, " l %2d v %4" PRIx64 " ", len, val));
  Assert(len > 0 && len <= 64, "invalid length");
  stream_state->bits_sent += len;
#endif
  bit_buf ^= (val << (unsigned)filled);
  filled += len;

  if (filled >= 64) {
    *(uint64_t *)(&stream_state->pending_buf[stream_state->pending]) = bit_buf;
    stream_state->pending += 8;
    filled -= 64;
    bit_buf = val >> (unsigned)(len - filled);
  }

  stream_state->bi_buf = bit_buf;
  stream_state->bi_valid = filled;
}

static int detect_data_type(deflate_state *stream_state) {

  unsigned long block_mask = binary_block_mask;
  int n_count = 0;

  for (n_count = 0U; n_count <= 31U; n_count++, block_mask >>= 1U) {
    if ((block_mask & 1U) && (stream_state->dyn_ltree[n_count].Freq != 0U)) {
      return Z_BINARY;
    }
  }

  if (stream_state->dyn_ltree[9].Freq != 0 ||
      stream_state->dyn_ltree[10].Freq != 0 ||
      stream_state->dyn_ltree[13].Freq != 0) {
    return Z_TEXT;
  }
  for (n_count = 32; n_count < LITERALS; n_count++) {
    if (stream_state->dyn_ltree[n_count].Freq != 0) {
      return Z_TEXT;
    }
  }

  return Z_BINARY;
}

static unsigned bi_reverse(reverse_args args)

{
  unsigned code = args.code;
  int len = args.length;
  unsigned res = 0;
  do {
    res |= code & 1U;
    code >>= 1U, res <<= 1U;
  } while (--len > 0);
  return res >> 1U;
}

static void bi_flush(deflate_state *stream_state) {
  while (stream_state->bi_valid >= 16) {
    put_short(stream_state, stream_state->bi_buf);
    stream_state->bi_buf >>= 16U;
    stream_state->bi_valid -= 16;
  }
  if (stream_state->bi_valid >= 8) {
    put_byte(stream_state, (Byte)stream_state->bi_buf);
    stream_state->bi_buf >>= 8U;
    stream_state->bi_valid -= 8;
  }
}

static void bi_windup(deflate_state *stream_state) {
  while (stream_state->bi_valid >= 16) {
    put_short(stream_state, stream_state->bi_buf);
    stream_state->bi_buf >>= 16U;
    stream_state->bi_valid -= 16;
  }
  if (stream_state->bi_valid > 8) {
    put_short(stream_state, stream_state->bi_buf);
  } else if (stream_state->bi_valid > 0) {
    put_byte(stream_state, (Byte)stream_state->bi_buf);
  }
  stream_state->bi_buf = 0;
  stream_state->bi_valid = 0;
#ifdef ZLIB_DEBUG
  stream_state->bits_sent = (stream_state->bits_sent + 7U) & ~7U;
#endif
}

static void copy_block(deflate_state *stream_state, uint8_t *buf,
                       block_copy_args args) {
  unsigned len = args.len;
  bi_windup(stream_state);

  if (args.header) {
    put_short(stream_state, (uint16_t)len);
    put_short(stream_state, (uint16_t)~len);
#ifdef ZLIB_DEBUG
    stream_state->bits_sent += 2 * 16;
#endif
  }
#ifdef ZLIB_DEBUG
  stream_state->bits_sent += (ulg)len << 3U;
#endif
  while (len--) {
    put_byte(stream_state, *buf++);
  }
}
