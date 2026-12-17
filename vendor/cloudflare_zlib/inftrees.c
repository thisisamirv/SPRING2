// vendor compression/C code — rewrite would break hot paths / ABI
/* inftrees.c -- generate Huffman trees for efficient decoding
 * Copyright (C) 1995-2023 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "inftrees.h"
#include "zconf.h"
#include "zutil.h"

enum {
  MAXBITS = 15,
};

enum { MAX_LITERAL_CODES = 256 + 1 };

typedef struct {
  unsigned short *count;
  unsigned root;
  unsigned min;
  unsigned max;
} table_bounds;

typedef struct {
  const unsigned short FAR *lens;
  unsigned codes;
  unsigned short *count;
} code_length_args;

typedef struct {
  const unsigned short FAR *lens;
  unsigned codes;
  unsigned short *work;
  unsigned short *offs;
} sort_symbol_args;

static void count_code_lengths(code_length_args args) {
  unsigned len = 0;
  unsigned sym = 0;
  for (len = 0; len <= MAXBITS; len++) {
    args.count[len] = 0;
  }
  for (sym = 0; sym < args.codes; sym++) {
    args.count[args.lens[sym]]++;
  }
}

static void sort_symbols(sort_symbol_args args) {
  unsigned sym = 0;
  for (sym = 0; sym < args.codes; sym++) {
    if (args.lens[sym] != 0) {
      args.work[args.offs[args.lens[sym]]++] = (unsigned short)sym;
    }
  }
}

static void find_table_bounds(table_bounds *bounds) {
  for (bounds->max = MAXBITS; bounds->max >= 1; bounds->max--) {
    if (bounds->count[bounds->max] != 0) {
      break;
    }
  }
  if (bounds->root > bounds->max) {
    bounds->root = bounds->max;
  }
  if (bounds->max == 0) {
    return;
  }
  for (bounds->min = 1; bounds->min < bounds->max; bounds->min++) {
    if (bounds->count[bounds->min] != 0) {
      break;
    }
  }
  if (bounds->root < bounds->min) {
    bounds->root = bounds->min;
  }
}

static const char inflate_copyright[] =
    " inflate 1.2.8 Copyright 1995-2013 Mark Adler ";

int ZLIB_INTERNAL inflate_table(codetype type, const unsigned short FAR *lens,
                                unsigned codes, code FAR * FAR * table,
                                unsigned FAR *bits, unsigned short FAR *work) {
  unsigned len = 0;
  unsigned sym = 0;
  unsigned min = 0;
  unsigned max = 0;
  unsigned root = 0;
  unsigned curr = 0;
  unsigned drop = 0;
  int left = 0;
  unsigned used = 0;
  unsigned huff = 0;
  unsigned incr = 0;
  unsigned fill = 0;
  unsigned low = 0;
  unsigned mask = 0;
  code here;
  code FAR *next = 0;
  const unsigned short FAR *base = 0;
  const unsigned short FAR *extra = 0;
  unsigned match = 0;
  unsigned short count[MAXBITS + 1];
  unsigned short offs[MAXBITS + 1];
  static const unsigned short lbase[31] = {

      3,  4,  5,  6,  7,  8,  9,  10,  11,  13,  15,  17,  19,  23, 27, 31,
      35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258, 0,  0,
  };
  static const unsigned short lext[31] = {

      16, 16, 16, 16, 16, 16, 16, 16, 17, 17, 17, 17, 18, 18, 18, 18,
      19, 19, 19, 19, 20, 20, 20, 20, 21, 21, 21, 21, 16, 72, 78,
  };
  static const unsigned short dbase[32] = {

      1,    2,    3,    4,    5,    7,     9,     13,    17,  25,   33,
      49,   65,   97,   129,  193,  257,   385,   513,   769, 1025, 1537,
      2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577, 0,   0,
  };
  static const unsigned short dext[32] = {

      16, 16, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 21, 21, 22, 22,
      23, 23, 24, 24, 25, 25, 26, 26, 27, 27, 28, 28, 29, 29, 64, 64,
  };

  count_code_lengths((code_length_args){lens, codes, count});

  {
    table_bounds bounds = {count, *bits, 0, 0};
    find_table_bounds(&bounds);
    root = bounds.root;
    min = bounds.min;
    max = bounds.max;
  }
  if (max == 0) {
    here.op = (unsigned char)64;
    here.bits = (unsigned char)1;
    here.val = (unsigned short)0;
    *(*table)++ = here;
    *(*table)++ = here;
    *bits = 1;
    return 0;
  }
  left = 1;
  for (len = 1; len <= MAXBITS; len++) {
    left *= 2;
    left -= count[len];
    if (left < 0) {
      return -1;
    }
  }
  if (left > 0 && (type == CODES || max != 1)) {
    return -1;
  }

  offs[1] = 0;
  for (len = 1; len < MAXBITS; len++) {
    offs[len + 1] = offs[len] + count[len];
  }

  sort_symbols((sort_symbol_args){lens, codes, work, offs});

  switch (type) {
  case CODES:
    base = extra = work;
    match = 20;
    break;
  case LENS:
    base = lbase;
    extra = lext;
    match = MAX_LITERAL_CODES;
    break;
  case DISTS:
    base = dbase;
    extra = dext;
    match = 0;
  }

  huff = 0;
  sym = 0;
  len = min;
  next = *table;
  curr = root;
  drop = 0;
  low = (unsigned)(-1);
  used = 1U << root;
  mask = used - 1;

  if ((type == LENS && used > ENOUGH_LENS) ||
      (type == DISTS && used > ENOUGH_DISTS)) {
    return 1;
  }

  for (;;) {

    here.bits = (unsigned char)(len - drop);
    if (work[sym] + 1 < match) {
      here.op = (unsigned char)0;
      here.val = work[sym];
    } else if (work[sym] >= match) {
      here.op = (unsigned char)extra[work[sym] - match];
      here.val = base[work[sym] - match];
    } else {
      here.op = (unsigned char)(32 + 64);
      here.val = 0;
    }

    incr = 1U << (len - drop);
    fill = 1U << curr;
    min = fill;
    do {
      fill -= incr;
      next[(huff >> drop) + fill] = here;
    } while (fill != 0);

    incr = 1U << (len - 1);
    while (huff & incr) {
      incr >>= 1U;
    }
    if (incr != 0) {
      huff &= incr - 1;
      huff += incr;
    } else {
      huff = 0;
    }

    sym++;
    if (--count[len] == 0) {
      if (len == max) {
        break;
      }
      len = lens[work[sym]];
    }

    if (len > root && (huff & mask) != low) {

      if (drop == 0) {
        drop = root;
      }

      next += min;

      curr = len - drop;
      left = (int)(1U << curr);
      while (curr + drop < max) {
        left -= count[curr + drop];
        if (left <= 0) {
          break;
        }
        curr++;
        left *= 2;
      }

      used += 1U << curr;
      if ((type == LENS && used > ENOUGH_LENS) ||
          (type == DISTS && used > ENOUGH_DISTS)) {
        return 1;
      }

      low = huff & mask;
      (*table)[low].op = (unsigned char)curr;
      (*table)[low].bits = (unsigned char)root;
      (*table)[low].val = (unsigned short)(next - *table);
    }
  }

  if (huff != 0) {
    here.op = (unsigned char)64;
    here.bits = (unsigned char)(len - drop);
    here.val = (unsigned short)0;
    next[huff] = here;
  }

  *table += used;
  *bits = root;
  return 0;
}
