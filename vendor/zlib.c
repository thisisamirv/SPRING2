/*
 * Cloudflare zlib sources, amalgamated and pruned for SPRING2.
 * Copyright (C) 1995-2022 Jean-loup Gailly, Mark Adler
 * Copyright (C) 1995-2022 Mark Adler
 * Copyright (C) 1995-2017 Jean-loup Gailly
 * Copyright (C) 1995-2023 Mark Adler
 * Copyright (C) 1995-2017 Mark Adler
 * Copyright (C) 1995-2012 Mark Adler
 * Copyright (C) 1995-2003, 2010, 2014, 2016 Jean-loup Gailly, Mark Adler
 * Copyright (C) 2004-2019 Mark Adler
 * Copyright (C) 2004-2017 Mark Adler
 * Copyright (C) 2004, 2010 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* SPRING2: amalgamated Cloudflare zlib sources. */
#ifdef _LARGEFILE64_SOURCE
#ifndef _LARGEFILE_SOURCE
#define _LARGEFILE_SOURCE 1
#endif
#undef _FILE_OFFSET_BITS
#undef _TIME_BITS
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif
#include "zlib.h"

/* Begin adler32.c */
// vendor compression/C code — rewrite would break hot paths / ABI

enum {
  BASE = 65521U,
  NMAX = 5552,
};

#define DO1(buf, i)                                                            \
  {                                                                            \
    adler += (buf)[i];                                                         \
    sum2 += adler;                                                             \
  }
#define DO2(buf, i)                                                            \
  DO1(buf, i);                                                                 \
  DO1(buf, (i) + 1);
#define DO4(buf, i)                                                            \
  DO2(buf, i);                                                                 \
  DO2(buf, (i) + 2);
#define DO8(buf, i)                                                            \
  DO4(buf, i);                                                                 \
  DO4(buf, (i) + 4);
#define DO16(buf)                                                              \
  DO8(buf, 0);                                                                 \
  DO8(buf, 8);

#ifdef NO_DIVIDE

#define CHOP(a)                                                                \
  do {                                                                         \
    unsigned long tmp = a >> 16U;                                              \
    a &= 0xffffUL;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
  } while (0)
#define MOD28(a)                                                               \
  do {                                                                         \
    CHOP(a);                                                                   \
    if (a >= BASE)                                                             \
      a -= BASE;                                                               \
  } while (0)
#define MOD(a)                                                                 \
  do {                                                                         \
    CHOP(a);                                                                   \
    MOD28(a);                                                                  \
  } while (0)
#define MOD63(a)                                                               \
  do {                                                                         \
    z_off64_t tmp = a >> 32U;                                                  \
    a &= 0xffffffffLU;                                                         \
    a += (tmp << 8U) - (tmp << 5U) + tmp;                                      \
    tmp = a >> 16U;                                                            \
    a &= 0xffffLU;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
    tmp = a >> 16U;                                                            \
    a &= 0xffffLU;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
    if (a >= BASE)                                                             \
      a -= BASE;                                                               \
  } while (0)
#else
#define MOD(a) a %= BASE
#define MOD28(a) a %= BASE
#define MOD63(a) a %= BASE
#endif

static uLong adler32_z(uLong adler, const Bytef *buf, z_size_t len) {
  unsigned long sum2 = 0;
  unsigned block_count = 0;

  sum2 = (adler >> 16U) & 0xffffU;
  adler &= 0xffffU;

  if (len == 1) {
    adler += buf[0];
    if (adler >= BASE) {
      adler -= BASE;
    }
    sum2 += adler;
    if (sum2 >= BASE) {
      sum2 -= BASE;
    }
    return adler | (sum2 << 16U);
  }

  if (buf == Z_NULL) {
    return 1L;
  }

  if (len < 16) {
    while (len--) {
      adler += *buf++;
      sum2 += adler;
    }
    if (adler >= BASE) {
      adler -= BASE;
    }
    MOD28(sum2);
    return adler | (sum2 << 16U);
  }

  while (len >= NMAX) {
    len -= NMAX;
    block_count = NMAX / 16;
    do {
      DO16(buf);
      buf += 16;
    } while (--block_count);
    MOD(adler);
    MOD(sum2);
  }

  if (len) {
    while (len >= 16) {
      len -= 16;
      DO16(buf);
      buf += 16;
    }
    while (len--) {
      adler += *buf++;
      sum2 += adler;
    }
    MOD(adler);
    MOD(sum2);
  }

  return adler | (sum2 << 16U);
}

static uLong adler32(uLong adler, const Bytef *buf, uInt len) {
  return adler32_z(adler, buf, len);
}

/* End adler32.c */
#undef DO1
#undef DO2
#undef DO4
#undef DO8
#undef DO16

/* Begin zutil.h */
/*
 * zutil.h -- internal interface and configuration of the compression library
 */

#ifndef ZUTIL_H
#define ZUTIL_H

#ifdef HAVE_HIDDEN
#define ZLIB_INTERNAL __attribute__((visibility("hidden")))
#else
#define ZLIB_INTERNAL
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef local
#define local static
#endif

typedef unsigned char uch;
typedef uch FAR uchf;
typedef unsigned short ush;
typedef ush FAR ushf;
typedef unsigned long ulg;

extern z_const char *const z_errmsg[10];

#define ERR_MSG(err) z_errmsg[Z_NEED_DICT - (err)]

#define ERR_RETURN(strm, err) return (strm->msg = ERR_MSG(err), (err))

#if MAX_WBITS < 9 || MAX_WBITS > 15
#error MAX_WBITS must be in 9..15
#endif
#define STORED_BLOCK 0
#define STATIC_TREES 1
#define DYN_TREES 2

#define MIN_MATCH 3
#define MAX_MATCH 258

#define PRESET_DICT 0x20

#if defined(MSDOS) || (defined(WINDOWS) && !defined(WIN32))
#define OS_CODE 0x00
#ifndef Z_SOLO
#if defined(__TURBOC__) || defined(__BORLANDC__)
#if (__STDC__ == 1) && (defined(__LARGE__) || defined(__COMPACT__))

void _Cdecl farfree(void *block);
void *_Cdecl farmalloc(unsigned long nbytes);
#else
#include <alloc.h>
#endif
#else
#include <malloc.h>
#endif
#endif
#endif

#ifdef AMIGA
#define OS_CODE 1
#endif

#if defined(VAXC) || defined(VMS)
#define OS_CODE 2
#define F_OPEN(name, mode)                                                     \
  fopen((name), (mode), "mbc=60", "ctx=stm", "rfm=fix", "mrs=512")
#endif

#ifdef __370__
#if __TARGET_LIB__ < 0x20000000
#define OS_CODE 4
#elif __TARGET_LIB__ < 0x40000000
#define OS_CODE 11
#else
#define OS_CODE 8
#endif
#endif

#if defined(ATARI) || defined(atarist)
#define OS_CODE 5
#endif

#ifdef OS2
#define OS_CODE 6
#if defined(M_I86) && !defined(Z_SOLO)
#include <malloc.h>
#endif
#endif

#if defined(MACOS)
#define OS_CODE 7
#endif

#ifdef __acorn
#define OS_CODE 13
#endif

#if defined(WIN32) && !defined(__CYGWIN__)
#define OS_CODE 10
#endif

#ifdef _BEOS_
#define OS_CODE 16
#endif

#ifdef __TOS_OS400__
#define OS_CODE 18
#endif

#ifdef __APPLE__
#define OS_CODE 19
#endif

#if defined(__BORLANDC__) && !defined(MSDOS)
#pragma warn - 8004
#pragma warn - 8008
#pragma warn - 8066
#endif

#ifndef OS_CODE
#define OS_CODE 3
#endif

#ifndef F_OPEN
#define F_OPEN(name, mode) fopen((name), (mode))
#endif

#if defined(pyr) || defined(Z_SOLO)
#define NO_MEMCPY
#endif
#if defined(SMALL_MEDIUM) && !defined(_MSC_VER) && !defined(__SC__)

#define NO_MEMCPY
#endif
#if defined(STDC) && !defined(HAVE_MEMCPY) && !defined(NO_MEMCPY)
#define HAVE_MEMCPY
#endif
typedef struct {
  void FAR *dest;
  const void FAR *source;
} zmemcpy_args;
#ifdef HAVE_MEMCPY
#ifdef SMALL_MEDIUM
#define zmemcmp _fmemcmp
#else
#define zmemcmp memcmp
#endif
#else
int ZLIB_INTERNAL zmemcmp(const Bytef *s1, const Bytef *s2, uInt len);
#endif
static inline void zmemcpy_impl(zmemcpy_args args, size_t len) {
  unsigned char FAR *out = (unsigned char FAR *)args.dest;
  const unsigned char FAR *in = (const unsigned char FAR *)args.source;
  while (len != 0) {
    *out++ = *in++;
    len--;
  }
}
static inline void zmemzero_impl(void FAR *dest, size_t len) {
  unsigned char FAR *out = (unsigned char FAR *)dest;
  while (len != 0) {
    *out++ = 0;
    len--;
  }
}
#define zmemcpy(dest, source, len)                                             \
  zmemcpy_impl((zmemcpy_args){(dest), (source)}, (len))
#define zmemzero(dest, len) zmemzero_impl((dest), (len))

#ifdef ZLIB_DEBUG
#include <stdio.h>
extern int ZLIB_INTERNAL z_verbose;
extern void ZLIB_INTERNAL z_error(char *m);
#define Assert(cond, msg)                                                      \
  {                                                                            \
    if (!(cond))                                                               \
      z_error(msg);                                                            \
  }
#define Trace(x)                                                               \
  {                                                                            \
    if (z_verbose >= 0)                                                        \
      fprintf x;                                                               \
  }
#define Tracev(x)                                                              \
  {                                                                            \
    if (z_verbose > 0)                                                         \
      fprintf x;                                                               \
  }
#define Tracevv(x)                                                             \
  {                                                                            \
    if (z_verbose > 1)                                                         \
      fprintf x;                                                               \
  }
#define Tracec(c, x)                                                           \
  {                                                                            \
    if (z_verbose > 0 && (c))                                                  \
      fprintf x;                                                               \
  }
#define Tracecv(c, x)                                                          \
  {                                                                            \
    if (z_verbose > 1 && (c))                                                  \
      fprintf x;                                                               \
  }
#else
#define Assert(cond, msg)
#define Trace(x)
#define Tracev(x)
#define Tracevv(x)
#define Tracec(c, x)
#define Tracecv(c, x)
#endif

#ifndef Z_SOLO
voidpf ZLIB_INTERNAL zcalloc(voidpf opaque, unsigned items, unsigned size);
void ZLIB_INTERNAL zcfree(voidpf opaque, voidpf ptr);
#endif

#define ZALLOC(strm, items, size)                                              \
  (*((strm)->zalloc))((strm)->opaque, (items), (size))
#define ZFREE(strm, addr) (*((strm)->zfree))((strm)->opaque, (voidpf)(addr))
#define TRY_FREE(s, p)                                                         \
  {                                                                            \
    if (p)                                                                     \
      ZFREE(s, p);                                                             \
  }

#define ZSWAP32(q)                                                             \
  ((((q) >> 24U) & 0xffU) + (((q) >> 8U) & 0xff00U) +                          \
   (((q) & 0xff00U) << 8U) + (((q) & 0xffU) << 24U))

#endif

/* End zutil.h */

/* Begin crc32.c */
/*
 * crc32.c -- compute the CRC-32 of a data stream

 *
 * This interleaved implementation of a CRC makes use of pipelined multiple
 * arithmetic-logic units, commonly found in modern CPU cores. It is due to
 * Kadatch and Jenkins (2010). See doc/crc-doc.1.0.pdf in this distribution.
 */

#include <stdint.h>
#if defined(__aarch64__) && defined(__ARM_FEATURE_CRC32)

#include <arm_acle.h>
#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

uLong ZEXPORT crc32(uLong crc, const Bytef *buf, uInt len) {
  if (buf == Z_NULL)
    return 0;
  uint32_t crc_value = ~(uint32_t)crc;

  while (len >= 8) {
    uint64_t word;
    memcpy(&word, buf, sizeof(word));
    crc_value = __crc32d(crc_value, word);
    len -= 8;
    buf += 8;
  }

  if (len & 4U) {
    uint32_t word;
    memcpy(&word, buf, sizeof(word));
    crc_value = __crc32w(crc_value, word);
    buf += 4;
  }
  if (len & 2U) {
    uint16_t word;
    memcpy(&word, buf, sizeof(word));
    crc_value = __crc32h(crc_value, word);
    buf += 2;
  }
  if (len & 1U) {
    crc_value = __crc32b(crc_value, *buf);
  }

  return (uint32_t)~crc_value;
}

#else

#ifdef MAKECRCH
#include <stdio.h>
#ifndef DYNAMIC_CRC_TABLE
#define DYNAMIC_CRC_TABLE
#endif
#endif

#define local static

#if !defined(NOBYFOUR) && defined(Z_U4)
#define BYFOUR
#endif
#ifdef BYFOUR
local unsigned long crc32_little(unsigned long /*crc*/,
                                 const unsigned char FAR * /*buf*/,
                                 unsigned /*len*/);
local unsigned long crc32_big(unsigned long /*crc*/,
                              const unsigned char FAR * /*buf*/,
                              unsigned /*len*/);
#define TBLS 8
#else
#define TBLS 1
#endif

#ifdef DYNAMIC_CRC_TABLE

local volatile int crc_table_empty = 1;
local z_crc_t FAR crc_table[TBLS][256];
local void make_crc_table(void);
#ifdef MAKECRCH
local void write_table(FILE *, const z_crc_t FAR *);
#endif

local void make_crc_table() {
  z_crc_t crc_value;
  int n, k;
  z_crc_t poly;

  static volatile int first = 1;
  static const unsigned char p[] = {0,  1,  2,  4,  5,  7,  8,
                                    10, 11, 12, 16, 22, 23, 26};

  if (first) {
    first = 0;

    poly = 0;
    for (n = 0; n < (int)(sizeof(p) / sizeof(unsigned char)); n++)
      poly |= (z_crc_t)1U << (31U - p[n]);

    for (n = 0; n < 256; n++) {
      crc_value = (z_crc_t)n;
      for (k = 0; k < 8; k++)
        crc_value = crc_value & 1U ? poly ^ (crc_value >> 1U) : crc_value >> 1U;
      crc_table[0][n] = crc_value;
    }

#ifdef BYFOUR

    for (n = 0; n < 256; n++) {
      crc_value = crc_table[0][n];
      crc_table[4][n] = ZSWAP32(crc_value);
      for (k = 1; k < 4; k++) {
        crc_value = crc_table[0U][crc_value & 0xffU] ^ (crc_value >> 8U);
        crc_table[k][n] = crc_value;
        crc_table[k + 4][n] = ZSWAP32(crc_value);
      }
    }
#endif

    crc_table_empty = 0;
  } else {

    while (crc_table_empty)
      ;
  }

#ifdef MAKECRCH

  {
    FILE *out;

    out = fopen("crc32.h", "w");
    if (out == 0)
      return;
    fprintf(out, "/* crc32.h -- tables for rapid CRC calculation\n");
    fprintf(out, " * Generated automatically by crc32.c\n */\n\n");
    fprintf(out, "local const z_crc_t FAR ");
    fprintf(out, "crc_table[TBLS][256] =\n{\n  {\n");
    write_table(out, crc_table[0]);
#ifdef BYFOUR
    fprintf(out, "#ifdef BYFOUR\n");
    for (k = 1; k < 8; k++) {
      fprintf(out, "  },\n  {\n");
      write_table(out, crc_table[k]);
    }
    fprintf(out, "#endif\n");
#endif
    fprintf(out, "  }\n};\n");
    fclose(out);
  }
#endif
}

#ifdef MAKECRCH
static void write_table(FILE *out, const z_crc_t FAR *table) {
  int n;

  for (n = 0; n < 256; n++)
    fprintf(out, "%s0x%08lxUL%s", n % 5 ? "" : "    ",
            (unsigned long)(table[n]),
            n == 255 ? "\n" : (n % 5 == 4 ? ",\n" : ", "));
}
#endif

#else

/* Begin crc32.h */
#ifndef CRC32_H
#define CRC32_H

#if !defined(NOBYFOUR) && defined(Z_U4)
#define BYFOUR
#endif
#ifdef BYFOUR
#define TBLS 8
#else
#define TBLS 1
#endif

#include "zlib_crc_table.inc"

#endif

/* End crc32.h */

#endif

#define DO1                                                                    \
  crc = crc_table[0U][((unsigned)crc ^ (*buf++)) & 0xffU] ^ (crc >> 8U)
#define DO8                                                                    \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1;                                                                         \
  DO1

static unsigned long crc32_generic(unsigned long crc,
                                   const unsigned char FAR *buf, uInt len) {
  if (buf == Z_NULL) {
    return 0UL;
  }

#ifdef DYNAMIC_CRC_TABLE
  if (crc_table_empty)
    make_crc_table();
#endif

#ifdef BYFOUR
  if (sizeof(void *) == sizeof(z_size_t)) {
    z_crc_t endian = 0;

    endian = 1;
    if (*((unsigned char *)(&endian))) {
      return crc32_little(crc, buf, len);
    }
    return crc32_big(crc, buf, len);
  }
#endif
  crc = crc ^ UINT32_MAX;
  while (len >= 8) {
    DO8;
    len -= 8;
  }
  if (len) {
    do {
      DO1;
    } while (--len);
  }
  return crc ^ UINT32_MAX;
}

uLong crc32(uLong crc, const Bytef *buf, uInt len) {
  return crc32_generic(crc, buf, len);
}

#ifdef BYFOUR

#define DOLIT4                                                                 \
  crc_value ^= *buf4++;                                                        \
  crc_value = crc_table[3U][crc_value & 0xffU] ^                               \
              crc_table[2U][(crc_value >> 8U) & 0xffU] ^                       \
              crc_table[1U][(crc_value >> 16U) & 0xffU] ^                      \
              crc_table[0U][crc_value >> 24U]
#define DOLIT32                                                                \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4;                                                                      \
  DOLIT4

static unsigned long crc32_little(unsigned long crc,
                                  const unsigned char FAR *buf, unsigned len) {
  z_crc_t crc_value = 0;
  const z_crc_t FAR *buf4 = 0;

  crc_value = (z_crc_t)crc;
  crc_value = ~crc_value;
  while (len && ((z_size_t)buf & 3U)) {
    crc_value = crc_table[0U][(crc_value ^ *buf++) & 0xffU] ^ (crc_value >> 8U);
    len--;
  }

  buf4 = (const z_crc_t FAR *)(const void FAR *)buf;
  while (len >= 32) {
    DOLIT32;
    len -= 32;
  }
  while (len >= 4) {
    DOLIT4;
    len -= 4;
  }
  buf = (const unsigned char FAR *)buf4;

  if (len) {
    do {
      crc_value =
          crc_table[0U][(crc_value ^ *buf++) & 0xffU] ^ (crc_value >> 8U);
    } while (--len);
  }
  crc_value = ~crc_value;
  return (unsigned long)crc_value;
}

#define DOBIG4                                                                 \
  crc_value ^= *buf4++;                                                        \
  crc_value = crc_table[4U][crc_value & 0xffU] ^                               \
              crc_table[5U][(crc_value >> 8U) & 0xffU] ^                       \
              crc_table[6U][(crc_value >> 16U) & 0xffU] ^                      \
              crc_table[7U][crc_value >> 24U]
#define DOBIG32                                                                \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4;                                                                      \
  DOBIG4

static unsigned long crc32_big(unsigned long crc, const unsigned char FAR *buf,
                               unsigned len) {
  z_crc_t crc_value = 0;
  const z_crc_t FAR *buf4 = 0;

  crc_value = ZSWAP32((z_crc_t)crc);
  crc_value = ~crc_value;
  while (len && ((z_size_t)buf & 3U)) {
    crc_value = crc_table[4U][(crc_value >> 24U) ^ *buf++] ^ (crc_value << 8U);
    len--;
  }

  buf4 = (const z_crc_t FAR *)(const void FAR *)buf;
  while (len >= 32) {
    DOBIG32;
    len -= 32;
  }
  while (len >= 4) {
    DOBIG4;
    len -= 4;
  }
  buf = (const unsigned char FAR *)buf4;

  if (len) {
    do {
      crc_value =
          crc_table[4U][(crc_value >> 24U) ^ *buf++] ^ (crc_value << 8U);
    } while (--len);
  }
  crc_value = ~crc_value;
  return (unsigned long)(ZSWAP32(crc_value));
}

#endif

#endif

/* End crc32.c */

/* Begin zutil.c */
/*
 * zutil.c -- target dependent utility functions for the compression library

 *
 * Pruned for SPRING2: keep error strings and modern allocators only.
 */

#include <stdlib.h>

z_const char *const z_errmsg[10] = {
    "need dictionary",
    "stream end",
    "",
    "file error",
    "stream error",
    "data error",
    "insufficient memory",
    "buffer error",
    "incompatible version",
    "",
};

voidpf ZLIB_INTERNAL zcalloc(voidpf opaque, unsigned items, unsigned size) {
  (void)opaque;
  return sizeof(uInt) > 2 ? (voidpf)malloc((size_t)items * (size_t)size)
                          : (voidpf)calloc((size_t)items, (size_t)size);
}

void ZLIB_INTERNAL zcfree(voidpf opaque, voidpf ptr) {
  (void)opaque;
  free(ptr);
}

/* End zutil.c */

/* Begin inftrees.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * inftrees.c -- generate Huffman trees for efficient decoding
 */

/* Begin inftrees.h */
#ifndef INFTREES_H
#define INFTREES_H

typedef struct {
  unsigned char op;
  unsigned char bits;
  unsigned short val;
} code;

#define ENOUGH_LENS 1332
#define ENOUGH_DISTS 592
#define ENOUGH (ENOUGH_LENS + ENOUGH_DISTS)

typedef enum { CODES, LENS, DISTS } codetype;

int ZLIB_INTERNAL inflate_table(codetype type, const unsigned short FAR *lens,
                                unsigned codes, code FAR * FAR * table,
                                unsigned FAR *bits, unsigned short FAR *work);

#endif

/* End inftrees.h */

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

/* End inftrees.c */

/* Begin inffast.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * inffast.c -- fast decoding
 */

/* Begin inffast.h */
#ifndef INFFAST_H
#define INFFAST_H

#define INFLATE_FAST_MIN_INPUT 6

#define INFLATE_FAST_MIN_OUTPUT 258

void ZLIB_INTERNAL inflate_fast(z_streamp strm, unsigned start);

#endif

/* End inffast.h */

/* Begin inflate.h */
#ifndef INFLATE_H
#define INFLATE_H

#ifndef NO_GZIP
#define GUNZIP
#endif

typedef enum {
  HEAD = 16180,
  FLAGS,
  TIME,
  OS,
  EXLEN,
  EXTRA,
  NAME,
  COMMENT,
  HCRC,
  DICTID,
  DICT,
  TYPE,
  TYPEDO,
  STORED,
  COPY_,
  COPY,
  TABLE,
  LENLENS,
  CODELENS,
  LEN_,
  LEN,
  LENEXT,
  DIST,
  DISTEXT,
  MATCH,
  LIT,
  CHECK,
  LENGTH,
  DONE,
  BAD,
  MEM,
  SYNC
} inflate_mode;

struct inflate_state {
  z_streamp strm;
  inflate_mode mode;
  int last;
  int wrap;

  int havedict;
  int flags;

  unsigned dmax;
  unsigned long check;
  unsigned long total;
  unsigned wbits;
  unsigned wsize;
  unsigned whave;
  unsigned wnext;
  unsigned char FAR *window;

  unsigned long hold;
  unsigned bits;

  unsigned length;
  unsigned offset;

  unsigned extra;

  code const FAR *lencode;
  code const FAR *distcode;
  unsigned lenbits;
  unsigned distbits;

  unsigned ncode;
  unsigned nlen;
  unsigned ndist;
  unsigned have;
  code FAR *next;
  unsigned short lens[320];
  unsigned short work[288];
  code codes[ENOUGH];
  int sane;
  int back;
  unsigned was;
};

#endif

/* End inflate.h */

#ifndef ASMINF

typedef struct {
  struct inflate_state FAR *state;
  unsigned char FAR *out;
  unsigned char FAR *beg;
  unsigned char FAR *window;
  unsigned len;
  unsigned dist;
  unsigned op;
  unsigned wsize;
  unsigned whave;
  unsigned wnext;
} inflate_fast_copy;

static inline void inflate_fast_copy_window(inflate_fast_copy *copy) {
  unsigned char FAR *out = copy->out;
  unsigned char FAR *from = copy->window;
  unsigned op = copy->op;
  unsigned len = copy->len;

  if (copy->wnext == 0) {
    from += copy->wsize - op;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = out - copy->dist;
    }
  } else if (copy->wnext < op) {
    from += copy->wsize + copy->wnext - op;
    op -= copy->wnext;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = copy->window;
      if (copy->wnext < len) {
        op = copy->wnext;
        len -= op;
        do {
          *out++ = *from++;
        } while (--op);
        from = out - copy->dist;
      }
    }
  } else {
    from += copy->wnext - op;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = out - copy->dist;
    }
  }
  while (len > 2) {
    *out++ = *from++;
    *out++ = *from++;
    *out++ = *from++;
    len -= 3;
  }
  if (len) {
    *out++ = *from++;
    if (len > 1) {
      *out++ = *from++;
    }
  }
  copy->out = out;
  copy->len = len;
}

static inline int inflate_fast_copy_match(inflate_fast_copy *copy) {
  unsigned op = (unsigned)(copy->out - copy->beg);
  unsigned char FAR *out = copy->out;
  unsigned char FAR *from = 0;
  unsigned len = copy->len;

  if (copy->dist > op) {
    op = copy->dist - op;
    if (op > copy->whave) {
      if (copy->state->sane) {
        return 0;
      }
#ifdef INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR
      if (len <= op - copy->whave) {
        do {
          *out++ = 0;
        } while (--len);
        copy->out = out;
        return 2;
      }
      len -= op - copy->whave;
      do {
        *out++ = 0;
      } while (--op > copy->whave);
      if (op == 0) {
        from = out - copy->dist;
        do {
          *out++ = *from++;
        } while (--len);
        copy->out = out;
        return 2;
      }
#endif
    }
    copy->op = op;
    copy->out = out;
    copy->len = len;
    inflate_fast_copy_window(copy);
    return 1;
  }
  from = out - copy->dist;
  do {
    *out++ = *from++;
    *out++ = *from++;
    *out++ = *from++;
    len -= 3;
  } while (len > 2);
  if (len) {
    *out++ = *from++;
    if (len > 1) {
      *out++ = *from++;
    }
  }
  copy->out = out;
  copy->len = len;
  return 1;
}

void ZLIB_INTERNAL inflate_fast(z_streamp strm, unsigned start) {
  struct inflate_state FAR *state = 0;
  z_const unsigned char FAR *in = 0;
  z_const unsigned char FAR *last = 0;
  unsigned char FAR *out = 0;
  unsigned char FAR *beg = 0;
  unsigned char FAR *end = 0;
#ifdef INFLATE_STRICT
  unsigned dmax;
#endif
  unsigned wsize = 0;
  unsigned whave = 0;
  unsigned wnext = 0;
  unsigned char FAR *window = 0;
  unsigned long hold = 0;
  unsigned bits = 0;
  code const FAR *lcode = 0;
  code const FAR *dcode = 0;
  unsigned lmask = 0;
  unsigned dmask = 0;
  code const *here = 0;
  unsigned op = 0;

  unsigned len = 0;
  unsigned dist = 0;

  state = (struct inflate_state FAR *)strm->state;
  in = strm->next_in;
  last = in + (strm->avail_in - (INFLATE_FAST_MIN_INPUT - 1));
  out = strm->next_out;
  beg = out - (start - strm->avail_out);
  end = out + (strm->avail_out - (INFLATE_FAST_MIN_OUTPUT - 1));
#ifdef INFLATE_STRICT
  dmax = state->dmax;
#endif
  wsize = state->wsize;
  whave = state->whave;
  wnext = state->wnext;
  window = state->window;
  hold = state->hold;
  bits = state->bits;
  lcode = state->lencode;
  dcode = state->distcode;
  lmask = (1U << state->lenbits) - 1;
  dmask = (1U << state->distbits) - 1;

  do {
    if (bits < 15) {
      hold += (unsigned long)(*in++) << bits;
      bits += 8;
      hold += (unsigned long)(*in++) << bits;
      bits += 8;
    }
    here = lcode + (hold & lmask);
  dolen:
    op = (unsigned)here->bits;
    hold >>= op;
    bits -= op;
    op = (unsigned)here->op;
    if (op == 0) {
      Tracevv((stderr,
               here->val >= 0x20 && here->val < 0x7f
                   ? "inflate:         literal '%c'\n"
                   : "inflate:         literal 0x%02x\n",
               here->val));
      *out++ = (unsigned char)here->val;
    } else if (op & 16U) {
      len = (unsigned)here->val;
      op &= 15U;
      if (op) {
        if (bits < op) {
          hold += (unsigned long)(*in++) << bits;
          bits += 8;
        }
        len += (unsigned)hold & ((1U << op) - 1);
        hold >>= op;
        bits -= op;
      }
      Tracevv((stderr, "inflate:         length %u\n", len));
      if (bits < 15) {
        hold += (unsigned long)(*in++) << bits;
        bits += 8;
        hold += (unsigned long)(*in++) << bits;
        bits += 8;
      }
      here = dcode + (hold & dmask);
    dodist:
      op = (unsigned)here->bits;
      hold >>= op;
      bits -= op;
      op = (unsigned)here->op;
      if (op & 16U) {
        dist = (unsigned)here->val;
        op &= 15U;
        if (bits < op) {
          hold += (unsigned long)(*in++) << bits;
          bits += 8;
          if (bits < op) {
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
          }
        }
        dist += (unsigned)hold & ((1U << op) - 1);
#ifdef INFLATE_STRICT
        if (dist > dmax) {
          strm->msg = (z_const char *)"invalid distance too far back";
          state->mode = BAD;
          break;
        }
#endif
        hold >>= op;
        bits -= op;
        Tracevv((stderr, "inflate:         distance %u\n", dist));
        {
          inflate_fast_copy copy_state = {
              state, out, beg, window, len, dist, 0, wsize, whave, wnext,
          };
          int copy_result = inflate_fast_copy_match(&copy_state);
          out = copy_state.out;
          if (copy_result == 0) {
            strm->msg = (z_const char *)"invalid distance too far back";
            state->mode = BAD;
            break;
          }
          if (copy_result == 2) {
            continue;
          }
        }
      } else if ((op & 64U) == 0U) {
        here = dcode + here->val + (hold & ((1U << op) - 1));
        goto dodist;
      } else {
        strm->msg = (z_const char *)"invalid distance code";
        state->mode = BAD;
        break;
      }
    } else if ((op & 64U) == 0U) {
      here = lcode + here->val + (hold & ((1U << op) - 1));
      goto dolen;
    } else if (op & 32U) {
      Tracevv((stderr, "inflate:         end of block\n"));
      state->mode = TYPE;
      break;
    } else {
      strm->msg = (z_const char *)"invalid literal/length code";
      state->mode = BAD;
      break;
    }
  } while (in < last && out < end);

  len = bits >> 3U;
  in -= len;
  bits -= len << 3U;
  hold &= (1U << bits) - 1;

  strm->next_in = in;
  strm->next_out = out;
  strm->avail_in =
      (unsigned)(in < last ? (INFLATE_FAST_MIN_INPUT - 1) + (last - in)
                           : (INFLATE_FAST_MIN_INPUT - 1) - (in - last));
  strm->avail_out =
      (unsigned)(out < end ? (INFLATE_FAST_MIN_OUTPUT - 1) + (end - out)
                           : (INFLATE_FAST_MIN_OUTPUT - 1) - (out - end));
  state->hold = hold;
  state->bits = bits;
}

#endif

/* End inffast.c */

/* Begin inflate.c */
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * inflate.c -- zlib decompression
 */

#include <limits.h>
#include <stdint.h>

enum {
  GZIP_MAGIC = 0x8b1f,
  GZIP_RESERVED_FLAGS = 0xe000,
  LENGTH_CODE_COUNT = 256 + 1,
  MAX_LENGTH_CODES = LENGTH_CODE_COUNT + 29,
  DISTANCE_CODE_COUNT = 30,
  OP_CODE_MASK = 0xf0,
};

typedef struct {
  unsigned char byte;
  unsigned bits;
} inflate_byte_args;

typedef struct {
  z_streamp strm;
  struct inflate_state FAR *state;
  z_const unsigned char FAR *next;
  unsigned char FAR *put;
  unsigned have;
  unsigned left;
  unsigned long hold;
  unsigned bits;
  unsigned in;
  unsigned out;
  unsigned copy;
  unsigned char FAR *from;
  code here;
  code last;
  unsigned len;
  int ret;
  int flush;
#ifdef GUNZIP
  unsigned char hbuf[4];
#endif
} inflate_work;

enum {
  INFLATE_STEP_INPUT,
  INFLATE_STEP_CONTINUE,
  INFLATE_STEP_LEAVE,
  INFLATE_STEP_NEED_DICT,
  INFLATE_STEP_MEMORY,
  INFLATE_STEP_ERROR,
};

static const unsigned short inflate_order[19] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
};

static unsigned long inflate_byte_bits(inflate_byte_args args) {
  unsigned shift = (unsigned)(args.bits % (sizeof(unsigned long) * CHAR_BIT));
  return (unsigned long)args.byte << shift;
}

#ifdef MAKEFIXED
#ifndef BUILDFIXED
#define BUILDFIXED
#endif
#endif

local int inflateStateCheck(z_streamp strm);
local void fixedtables(struct inflate_state FAR *state);
local int updatewindow(z_streamp strm, const unsigned char FAR *end,
                       unsigned copy);
#ifdef BUILDFIXED
void makefixed(void);
#endif
static int inflateStateCheck(z_streamp strm) {
  struct inflate_state FAR *state = 0;
  if (strm == Z_NULL || strm->zalloc == (alloc_func)0 ||
      strm->zfree == (free_func)0) {
    return 1;
  }
  state = (struct inflate_state FAR *)strm->state;
  if (state == Z_NULL || state->strm != strm || state->mode < HEAD ||
      state->mode > SYNC) {
    return 1;
  }
  return 0;
}

static int inflateResetKeep(z_streamp strm) {
  struct inflate_state FAR *state = 0;

  if (inflateStateCheck(strm)) {
    return Z_STREAM_ERROR;
  }
  state = (struct inflate_state FAR *)strm->state;
  strm->total_in = strm->total_out = state->total = 0;
  strm->msg = Z_NULL;
  if (state->wrap) {
    strm->adler = (unsigned)state->wrap & 1U;
  }
  state->mode = HEAD;
  state->last = 0;
  state->havedict = 0;
  state->flags = -1;
  state->dmax = 1U << (unsigned)MAX_WBITS;
  state->hold = 0;
  state->bits = 0;
  state->lencode = state->distcode = state->next = state->codes;
  state->sane = 1;
  state->back = -1;
  Tracev((stderr, "inflate: reset\n"));
  return Z_OK;
}

static int inflateReset(z_streamp strm) {
  struct inflate_state FAR *state = 0;

  if (inflateStateCheck(strm)) {
    return Z_STREAM_ERROR;
  }
  state = (struct inflate_state FAR *)strm->state;
  state->wsize = 0;
  state->whave = 0;
  state->wnext = 0;
  return inflateResetKeep(strm);
}

static int inflateReset2(z_streamp strm, int windowBits) {
  int wrap = 0;
  struct inflate_state FAR *state = 0;

  if (inflateStateCheck(strm)) {
    return Z_STREAM_ERROR;
  }
  state = (struct inflate_state FAR *)strm->state;

  if (windowBits < 0) {
    if (windowBits < -15) {
      return Z_STREAM_ERROR;
    }
    wrap = 0;
    windowBits = -windowBits;
  } else {
    wrap = (int)(((unsigned)windowBits >> 4U) + 5U);
#ifdef GUNZIP
    if (windowBits < 48) {
      windowBits = (int)((unsigned)windowBits & 15U);
    }
#endif
  }

  if (windowBits && (windowBits < 8 || windowBits > 15)) {
    return Z_STREAM_ERROR;
  }
  if (state->window != Z_NULL && state->wbits != (unsigned)windowBits) {
    ZFREE(strm, state->window);
    state->window = Z_NULL;
  }

  state->wrap = wrap;
  state->wbits = (unsigned)windowBits;
  return inflateReset(strm);
}

int ZEXPORT inflateInit2_(z_streamp strm, int windowBits, const char *version,
                          int stream_size) {
  int ret = 0;
  struct inflate_state FAR *state = 0;

  if (version == Z_NULL || version[0] != ZLIB_VERSION[0] ||
      stream_size != (int)(sizeof(z_stream))) {
    return Z_VERSION_ERROR;
  }
  if (strm == Z_NULL) {
    return Z_STREAM_ERROR;
  }
  strm->msg = Z_NULL;
  if (strm->zalloc == (alloc_func)0) {
#ifdef Z_SOLO
    return Z_STREAM_ERROR;
#else
    strm->zalloc = zcalloc;
    strm->opaque = (voidpf)0;
#endif
  }
  if (strm->zfree == (free_func)0) {
#ifdef Z_SOLO
    return Z_STREAM_ERROR;
#else
    strm->zfree = zcfree;
  }
#endif
    state = (struct inflate_state FAR *)ZALLOC(strm, 1,
                                               sizeof(struct inflate_state));
    if (state == Z_NULL) {
      return Z_MEM_ERROR;
    }
    zmemzero(state, sizeof(struct inflate_state));
    Tracev((stderr, "inflate: allocated\n"));
    strm->state = (struct internal_state FAR *)state;
    state->strm = strm;
    state->window = Z_NULL;
    state->mode = HEAD;
    ret = inflateReset2(strm, windowBits);
    if (ret != Z_OK) {
      ZFREE(strm, state);
      strm->state = Z_NULL;
    }
    return ret;
  }

  static void fixedtables(struct inflate_state FAR * state) {
#ifdef BUILDFIXED
    static int virgin = 1;
    static code *lenfix, *distfix;
    static code fixed[544];

    if (virgin) {
      unsigned sym, bits;
      static code *next;

      sym = 0;
      while (sym < 144)
        state->lens[sym++] = 8;
      while (sym < 256)
        state->lens[sym++] = 9;
      while (sym < 280)
        state->lens[sym++] = 7;
      while (sym < 288)
        state->lens[sym++] = 8;
      next = fixed;
      lenfix = next;
      bits = 9;
      inflate_table(LENS, state->lens, 288U, &(next), &(bits), state->work);

      sym = 0;
      while (sym < 32)
        state->lens[sym++] = 5;
      distfix = next;
      bits = 5;
      inflate_table(DISTS, state->lens, 32U, &(next), &(bits), state->work);

      virgin = 0;
    }
#else

  /* Begin inffixed.h */

#include "zlib_fixed_tables.inc"

  /* End inffixed.h */

#endif
    state->lencode = lenfix;
    state->lenbits = 9;
    state->distcode = distfix;
    state->distbits = 5;
  }

#ifdef MAKEFIXED
#include <stdio.h>

  void makefixed(void) {
    unsigned low, size;
    struct inflate_state state;

    fixedtables(&state);
    puts("    /* inffixed.h -- table for decoding fixed codes");
    puts("     * Generated automatically by makefixed().");
    puts("     */");
    puts("");
    puts("    /* WARNING: this file should *not* be used by applications.");
    puts("       It is part of the implementation of this library and is");
    puts("       subject to change. Applications should only use zlib.h.");
    puts("     */");
    puts("");
    size = 1U << 9U;
    printf("    static const code lenfix[%u] = {", size);
    low = 0;
    for (;;) {
      if ((low % 7) == 0)
        printf("\n        ");
      printf("{%u,%u,%d}", (low & 127U) == 99U ? 64U : state.lencode[low].op,
             state.lencode[low].bits, state.lencode[low].val);
      if (++low == size)
        break;
      putchar(',');
    }
    puts("\n    };");
    size = 1U << 5U;
    printf("\n    static const code distfix[%u] = {", size);
    low = 0;
    for (;;) {
      if ((low % 6) == 0)
        printf("\n        ");
      printf("{%u,%u,%d}", state.distcode[low].op, state.distcode[low].bits,
             state.distcode[low].val);
      if (++low == size)
        break;
      putchar(',');
    }
    puts("\n    };");
  }
#endif

  static int updatewindow(z_streamp strm, const Bytef *end, unsigned copy) {
    struct inflate_state FAR *state = 0;
    unsigned dist = 0;

    state = (struct inflate_state FAR *)strm->state;

    if (state->window == Z_NULL) {
      state->window = (unsigned char FAR *)ZALLOC(strm, 1U << state->wbits,
                                                  sizeof(unsigned char));
      if (state->window == Z_NULL) {
        return 1;
      }
    }

    if (state->wsize == 0) {
      state->wsize = 1U << state->wbits;
      state->wnext = 0;
      state->whave = 0;
    }

    if (copy >= state->wsize) {
      zmemcpy(state->window, end - state->wsize, state->wsize);
      state->wnext = 0;
      state->whave = state->wsize;
    } else {
      dist = state->wsize - state->wnext;
      if (dist > copy) {
        dist = copy;
      }
      zmemcpy(state->window + state->wnext, end - copy, dist);
      copy -= dist;
      if (copy) {
        zmemcpy(state->window, end - copy, copy);
        state->wnext = copy;
        state->whave = state->wsize;
      } else {
        state->wnext += dist;
        if (state->wnext == state->wsize) {
          state->wnext = 0;
        }
        if (state->whave < state->wsize) {
          state->whave += dist;
        }
      }
    }
    return 0;
  }

#ifdef GUNZIP
#define UPDATE(check, buf, len)                                                \
  (state->flags ? crc32(check, buf, len) : adler32(check, buf, len))
#else
#define UPDATE(check, buf, len) adler32(check, buf, len)
#endif

#ifdef GUNZIP
#define CRC2(check, word)                                                      \
  do {                                                                         \
    hbuf[0] = (unsigned char)(word);                                           \
    hbuf[1U] = (unsigned char)((word) >> 8U);                                  \
    (check) = crc32(check, hbuf, 2);                                           \
  } while (0)

#define CRC4(check, word)                                                      \
  do {                                                                         \
    hbuf[0] = (unsigned char)(word);                                           \
    hbuf[1U] = (unsigned char)((word) >> 8U);                                  \
    hbuf[2U] = (unsigned char)((word) >> 16U);                                 \
    hbuf[3U] = (unsigned char)((word) >> 24U);                                 \
    (check) = crc32(check, hbuf, 4);                                           \
  } while (0)
#endif

#define LOAD()                                                                 \
  do {                                                                         \
    put = strm->next_out;                                                      \
    left = strm->avail_out;                                                    \
    in_next = strm->next_in;                                                   \
    avail = strm->avail_in;                                                    \
    bit_buffer = state->hold;                                                  \
    bit_count = state->bits;                                                   \
  } while (0)

#define RESTORE()                                                              \
  do {                                                                         \
    strm->next_out = put;                                                      \
    strm->avail_out = left;                                                    \
    strm->next_in = in_next;                                                   \
    strm->avail_in = avail;                                                    \
    state->hold = bit_buffer;                                                  \
    state->bits = bit_count;                                                   \
  } while (0)

#define INITBITS()                                                             \
  do {                                                                         \
    bit_buffer = 0;                                                            \
    bit_count = 0;                                                             \
  } while (0)

#define BITS(n) ((unsigned)bit_buffer & ((1U << (unsigned)(n)) - 1U))

#define DROPBITS(n)                                                            \
  do {                                                                         \
    bit_buffer >>= (unsigned)(n);                                              \
    bit_count -= (unsigned)(n);                                                \
  } while (0)

#define BYTEBITS()                                                             \
  do {                                                                         \
    bit_buffer >>= bit_count & 7U;                                             \
    bit_count -= bit_count & 7U;                                               \
  } while (0)

#define state (work->state)
#define strm (work->strm)
#define in_next (work->next)
#define put (work->put)
#define avail (work->have)
#define left (work->left)
#define bit_buffer (work->hold)
#define bit_count (work->bits)
#define in (work->in)
#define out (work->out)
#define copy (work->copy)
#define from (work->from)
#define here (work->here)
#define last_code (work->last)
#define len (work->len)
#define ret (work->ret)
#define flush (work->flush)
#ifdef GUNZIP
#define hbuf (work->hbuf)
#endif

#define WORK_PULLBYTE()                                                        \
  do {                                                                         \
    if (avail == 0)                                                            \
      return INFLATE_STEP_INPUT;                                               \
    avail--;                                                                   \
    bit_buffer +=                                                              \
        inflate_byte_bits((inflate_byte_args){*in_next++, bit_count});         \
    bit_count += 8;                                                            \
  } while (0)

#define WORK_NEEDBITS(n)                                                       \
  do {                                                                         \
    while (bit_count < (unsigned)(n))                                          \
      WORK_PULLBYTE();                                                         \
  } while (0)

  static int inflate_process_head(inflate_work * work) {
    if (state->wrap == 0) {
      state->mode = TYPEDO;
      return INFLATE_STEP_CONTINUE;
    }
    WORK_NEEDBITS(16);
#ifdef GUNZIP
    if (((unsigned)state->wrap & 2U) && bit_buffer == GZIP_MAGIC) {
      if (state->wbits == 0) {
        state->wbits = 15;
      }
      state->check = crc32(0L, Z_NULL, 0);
      CRC2(state->check, bit_buffer);
      INITBITS();
      state->mode = FLAGS;
      return INFLATE_STEP_CONTINUE;
    }
    if (!((unsigned)state->wrap & 1U) ||
#else
  if (
#endif
        ((BITS(8U) << 8U) + (bit_buffer >> 8U)) % 31U) {
      strm->msg = (z_const char *)"incorrect header check";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    if (BITS(4) != Z_DEFLATED) {
      strm->msg = (z_const char *)"unknown compression method";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    DROPBITS(4);
    len = BITS(4) + 8;
    if (state->wbits == 0) {
      state->wbits = len;
    }
    if (len > 15 || len > state->wbits) {
      strm->msg = (z_const char *)"invalid window size";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    state->dmax = 1U << len;
    state->flags = 0;
    Tracev((stderr, "inflate:   zlib header ok\n"));
    strm->adler = state->check = adler32(0L, Z_NULL, 0);
    state->mode = bit_buffer & 0x200U ? DICTID : TYPE;
    INITBITS();
    return INFLATE_STEP_CONTINUE;
  }

#ifdef GUNZIP
  static int inflate_process_flags(inflate_work * work) {
    WORK_NEEDBITS(16);
    state->flags = (int)bit_buffer;
    if (((unsigned)state->flags & 0xffU) != Z_DEFLATED) {
      strm->msg = (z_const char *)"unknown compression method";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    if ((unsigned)state->flags & (unsigned)GZIP_RESERVED_FLAGS) {
      strm->msg = (z_const char *)"unknown header flags set";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
      CRC2(state->check, bit_buffer);
    }
    INITBITS();
    state->mode = TIME;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_time(inflate_work * work) {
    WORK_NEEDBITS(32);
    if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
      CRC4(state->check, bit_buffer);
    }
    INITBITS();
    state->mode = OS;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_os(inflate_work * work) {
    WORK_NEEDBITS(16);
    if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
      CRC2(state->check, bit_buffer);
    }
    INITBITS();
    state->mode = EXLEN;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_extra_length(inflate_work * work) {
    if ((unsigned)state->flags & 0x0400U) {
      WORK_NEEDBITS(16);
      state->length = (unsigned)bit_buffer;
      if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
        CRC2(state->check, bit_buffer);
      }
      INITBITS();
    }
    state->mode = EXTRA;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_extra(inflate_work * work) {
    if ((unsigned)state->flags & 0x0400U) {
      copy = state->length;
      if (copy > avail) {
        copy = avail;
      }
      if (copy) {
        if (((unsigned)state->flags & 0x0200U) &&
            ((unsigned)state->wrap & 4U)) {
          state->check = crc32(state->check, in_next, copy);
        }
        avail -= copy;
        in_next += copy;
        state->length -= copy;
      }
      if (state->length) {
        return INFLATE_STEP_INPUT;
      }
    }
    state->length = 0;
    state->mode = NAME;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_name_comment(inflate_work * work, int name) {
    unsigned flag = name ? 0x0800U : 0x1000U;

    if (!((unsigned)state->flags & flag)) {
      if (name) {
        state->length = 0;
        state->mode = COMMENT;
      } else {
        state->mode = HCRC;
      }
      return INFLATE_STEP_CONTINUE;
    }
    if (avail == 0) {
      return INFLATE_STEP_INPUT;
    }
    copy = 0;
    do {
      len = (unsigned)in_next[copy++];
    } while (len && copy < avail);
    if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
      state->check = crc32(state->check, in_next, copy);
    }
    avail -= copy;
    in_next += copy;
    if (len) {
      return INFLATE_STEP_INPUT;
    }
    if (name) {
      state->length = 0;
      state->mode = COMMENT;
    } else {
      state->mode = HCRC;
    }
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_header_crc(inflate_work * work) {
    if ((unsigned)state->flags & 0x0200U) {
      WORK_NEEDBITS(16);
      if (((unsigned)state->wrap & 4U) &&
          bit_buffer != (state->check & 0xffffU)) {
        strm->msg = (z_const char *)"header crc mismatch";
        state->mode = BAD;
        return INFLATE_STEP_CONTINUE;
      }
      INITBITS();
    }
    strm->adler = state->check = crc32(0L, Z_NULL, 0);
    state->mode = TYPE;
    return INFLATE_STEP_CONTINUE;
  }
#endif

  static int inflate_process_header(inflate_work * work) {
    switch (state->mode) {
    case HEAD:
      return inflate_process_head(work);
#ifdef GUNZIP
    case FLAGS:
      return inflate_process_flags(work);
    case TIME:
      return inflate_process_time(work);
    case OS:
      return inflate_process_os(work);
    case EXLEN:
      return inflate_process_extra_length(work);
    case EXTRA:
      return inflate_process_extra(work);
    case NAME:
      return inflate_process_name_comment(work, 1);
    case COMMENT:
      return inflate_process_name_comment(work, 0);
    case HCRC:
      return inflate_process_header_crc(work);
#endif
    default:
      return INFLATE_STEP_ERROR;
    }
  }

  static int inflate_process_dictid(inflate_work * work) {
    WORK_NEEDBITS(32);
    strm->adler = state->check = ZSWAP32(bit_buffer);
    INITBITS();
    state->mode = DICT;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_dictionary(inflate_work * work) {
    if (state->havedict == 0) {
      return INFLATE_STEP_NEED_DICT;
    }
    strm->adler = state->check = adler32(0L, Z_NULL, 0);
    state->mode = TYPE;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_type(inflate_work * work) {
    if (flush == Z_BLOCK || flush == Z_TREES) {
      return INFLATE_STEP_LEAVE;
    }
    state->mode = TYPEDO;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_type_bits(inflate_work * work) {
    if (state->last) {
      BYTEBITS();
      state->mode = CHECK;
      return INFLATE_STEP_CONTINUE;
    }
    WORK_NEEDBITS(3);
    state->last = BITS(1);
    DROPBITS(1);
    switch (BITS(2)) {
    case 0:
      Tracev((stderr, "inflate:     stored block%s\n",
              state->last ? " (last)" : ""));
      state->mode = STORED;
      break;
    case 1:
      fixedtables(state);
      Tracev((stderr, "inflate:     fixed codes block%s\n",
              state->last ? " (last)" : ""));
      state->mode = LEN_;
      if (flush == Z_TREES) {
        DROPBITS(2);
        return INFLATE_STEP_LEAVE;
      }
      break;
    case 2:
      Tracev((stderr, "inflate:     dynamic codes block%s\n",
              state->last ? " (last)" : ""));
      state->mode = TABLE;
      break;
    case 3:
      strm->msg = (z_const char *)"invalid block type";
      state->mode = BAD;
      break;
    default:
      break;
    }
    DROPBITS(2);
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_stored_length(inflate_work * work) {
    BYTEBITS();
    WORK_NEEDBITS(32);
    if ((bit_buffer & 0xffffU) != ((bit_buffer >> 16U) ^ 0xffffU)) {
      strm->msg = (z_const char *)"invalid stored block lengths";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    state->length = (unsigned)bit_buffer & 0xffffU;
    Tracev((stderr, "inflate:       stored length %u\n", state->length));
    INITBITS();
    state->mode = COPY_;
    if (flush == Z_TREES) {
      return INFLATE_STEP_LEAVE;
    }
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_copy(inflate_work * work) {
    if (state->length == 0) {
      Tracev((stderr, "inflate:       stored end\n"));
      state->mode = TYPE;
      return INFLATE_STEP_CONTINUE;
    }
    copy = state->length;
    if (copy > avail) {
      copy = avail;
    }
    if (copy > left) {
      copy = left;
    }
    if (copy == 0) {
      return INFLATE_STEP_LEAVE;
    }
    zmemcpy(put, in_next, copy);
    avail -= copy;
    in_next += copy;
    left -= copy;
    put += copy;
    state->length -= copy;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_table_sizes(inflate_work * work) {
    WORK_NEEDBITS(14);
    state->nlen = BITS(5) + LENGTH_CODE_COUNT;
    DROPBITS(5);
    state->ndist = BITS(5) + 1;
    DROPBITS(5);
    state->ncode = BITS(4) + 4;
    DROPBITS(4);
#ifndef PKZIP_BUG_WORKAROUND
    if (state->nlen > MAX_LENGTH_CODES || state->ndist > DISTANCE_CODE_COUNT) {
      strm->msg = (z_const char *)"too many length or distance symbols";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
#endif
    Tracev((stderr, "inflate:       table sizes ok\n"));
    state->have = 0;
    state->mode = LENLENS;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_code_length_table(inflate_work * work) {
    while (state->have < state->ncode) {
      WORK_NEEDBITS(3);
      state->lens[inflate_order[state->have++]] = (unsigned short)BITS(3);
      DROPBITS(3);
    }
    while (state->have < 19) {
      state->lens[inflate_order[state->have++]] = 0;
    }
    state->next = state->codes;
    state->lencode = (const code FAR *)state->next;
    state->lenbits = 7;
    ret = inflate_table(CODES, state->lens, 19U, &state->next, &state->lenbits,
                        state->work);
    if (ret) {
      strm->msg = (z_const char *)"invalid code lengths set";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    Tracev((stderr, "inflate:       code lengths ok\n"));
    state->have = 0;
    state->mode = CODELENS;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_block(inflate_work * work) {
    switch (state->mode) {
    case DICTID:
      return inflate_process_dictid(work);
    case DICT:
      return inflate_process_dictionary(work);
    case TYPE:
      return inflate_process_type(work);
    case TYPEDO:
      return inflate_process_type_bits(work);
    case STORED:
      return inflate_process_stored_length(work);
    case COPY_:
      state->mode = COPY;
      return INFLATE_STEP_CONTINUE;
    case COPY:
      return inflate_process_copy(work);
    case TABLE:
      return inflate_process_table_sizes(work);
    case LENLENS:
      return inflate_process_code_length_table(work);
    default:
      return INFLATE_STEP_ERROR;
    }
  }

  static int inflate_store_code_length_repeat(inflate_work * work) {
    if (state->have + copy > state->nlen + state->ndist) {
      strm->msg = (z_const char *)"invalid bit length repeat";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    while (copy--) {
      state->lens[state->have++] = (unsigned short)len;
    }
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_repeat_previous_code_length(inflate_work * work) {
    WORK_NEEDBITS(here.bits + 2);
    DROPBITS(here.bits);
    if (state->have == 0) {
      strm->msg = (z_const char *)"invalid bit length repeat";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    len = state->lens[state->have - 1];
    copy = 3 + BITS(2);
    DROPBITS(2);
    return inflate_store_code_length_repeat(work);
  }

  static int inflate_repeat_short_zero_code_lengths(inflate_work * work) {
    WORK_NEEDBITS(here.bits + 3);
    DROPBITS(here.bits);
    len = 0;
    copy = 3 + BITS(3);
    DROPBITS(3);
    return inflate_store_code_length_repeat(work);
  }

  static int inflate_repeat_long_zero_code_lengths(inflate_work * work) {
    WORK_NEEDBITS(here.bits + 7);
    DROPBITS(here.bits);
    len = 0;
    copy = 11 + BITS(7);
    DROPBITS(7);
    return inflate_store_code_length_repeat(work);
  }

  static int inflate_process_code_length_symbol(inflate_work * work) {
    for (;;) {
      here = state->lencode[BITS(state->lenbits)];
      if ((unsigned)here.bits <= bit_count) {
        break;
      }
      WORK_PULLBYTE();
    }
    if (here.val < 16) {
      DROPBITS(here.bits);
      state->lens[state->have++] = here.val;
      return INFLATE_STEP_CONTINUE;
    }
    if (here.val == 16) {
      return inflate_repeat_previous_code_length(work);
    }
    if (here.val == 17) {
      return inflate_repeat_short_zero_code_lengths(work);
    }
    return inflate_repeat_long_zero_code_lengths(work);
  }

  static int inflate_build_dynamic_tables(inflate_work * work) {
    if (state->lens[256] == 0) {
      strm->msg = (z_const char *)"invalid code -- missing end-of-block";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }

    state->next = state->codes;
    state->lencode = (const code FAR *)state->next;
    state->lenbits = 10;
    ret = inflate_table(LENS, state->lens, state->nlen, &state->next,
                        &state->lenbits, state->work);
    if (ret) {
      strm->msg = (z_const char *)"invalid literal/lengths set";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    state->distcode = (const code FAR *)state->next;
    state->distbits = 9;
    ret = inflate_table(DISTS, state->lens + state->nlen, state->ndist,
                        &state->next, &state->distbits, state->work);
    if (ret) {
      strm->msg = (z_const char *)"invalid distances set";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    Tracev((stderr, "inflate:       codes ok\n"));
    state->mode = LEN_;
    if (flush == Z_TREES) {
      return INFLATE_STEP_LEAVE;
    }
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_code_lengths(inflate_work * work) {
    if (state->have < state->nlen + state->ndist) {
      return inflate_process_code_length_symbol(work);
    }
    return inflate_build_dynamic_tables(work);
  }

  static int inflate_decode_length(inflate_work * work) {
    if (state->mode == LEN_) {
      state->mode = LEN;
    }
    if (avail >= INFLATE_FAST_MIN_INPUT && left >= INFLATE_FAST_MIN_OUTPUT) {
      RESTORE();
      inflate_fast(strm, out);
      LOAD();
      if (state->mode == TYPE) {
        state->back = -1;
      }
      return INFLATE_STEP_CONTINUE;
    }

    state->back = 0;
    for (;;) {
      here = state->lencode[BITS(state->lenbits)];
      if ((unsigned)here.bits <= bit_count) {
        break;
      }
      WORK_PULLBYTE();
    }
    if (here.op && ((unsigned)here.op & (unsigned)OP_CODE_MASK) == 0U) {
      last_code = here;
      for (;;) {
        here = state->lencode[last_code.val +
                              (BITS(last_code.bits + last_code.op) >>
                               last_code.bits)];
        if ((unsigned)(last_code.bits + here.bits) <= bit_count) {
          break;
        }
        WORK_PULLBYTE();
      }
      DROPBITS(last_code.bits);
      state->back += last_code.bits;
    }
    DROPBITS(here.bits);
    state->back += here.bits;
    state->length = (unsigned)here.val;
    if ((int)here.op == 0) {
      Tracevv((stderr,
               here.val >= 0x20 && here.val < 0x7f
                   ? "inflate:         literal '%c'\n"
                   : "inflate:         literal 0x%02x\n",
               here.val));
      state->mode = LIT;
      return INFLATE_STEP_CONTINUE;
    }
    if (here.op & 32U) {
      Tracevv((stderr, "inflate:         end of block\n"));
      state->back = -1;
      state->mode = TYPE;
      return INFLATE_STEP_CONTINUE;
    }
    if (here.op & 64U) {
      strm->msg = (z_const char *)"invalid literal/length code";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    state->extra = (unsigned)here.op & 15U;
    state->mode = LENEXT;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_length_extra(inflate_work * work) {
    if (state->extra) {
      WORK_NEEDBITS(state->extra);
      state->length += BITS(state->extra);
      DROPBITS(state->extra);
      state->back += (int)state->extra;
    }
    Tracevv((stderr, "inflate:         length %u\n", state->length));
    state->was = state->length;
    state->mode = DIST;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_decode_distance(inflate_work * work) {
    for (;;) {
      here = state->distcode[BITS(state->distbits)];
      if ((unsigned)here.bits <= bit_count) {
        break;
      }
      WORK_PULLBYTE();
    }
    if (((unsigned)here.op & (unsigned)OP_CODE_MASK) == 0U) {
      last_code = here;
      for (;;) {
        here = state->distcode[last_code.val +
                               (BITS(last_code.bits + last_code.op) >>
                                last_code.bits)];
        if ((unsigned)(last_code.bits + here.bits) <= bit_count) {
          break;
        }
        WORK_PULLBYTE();
      }
      DROPBITS(last_code.bits);
      state->back += last_code.bits;
    }
    DROPBITS(here.bits);
    state->back += here.bits;
    if (here.op & 64U) {
      strm->msg = (z_const char *)"invalid distance code";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
    state->offset = (unsigned)here.val;
    state->extra = (unsigned)here.op & 15U;
    state->mode = DISTEXT;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_distance_extra(inflate_work * work) {
    if (state->extra) {
      WORK_NEEDBITS(state->extra);
      state->offset += BITS(state->extra);
      DROPBITS(state->extra);
      state->back += (int)state->extra;
    }
#ifdef INFLATE_STRICT
    if (state->offset > state->dmax) {
      strm->msg = (z_const char *)"invalid distance too far back";
      state->mode = BAD;
      return INFLATE_STEP_CONTINUE;
    }
#endif
    Tracevv((stderr, "inflate:         distance %u\n", state->offset));
    state->mode = MATCH;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_length(inflate_work * work) {
    switch (state->mode) {
    case LEN_:
    case LEN:
      return inflate_decode_length(work);
    case LENEXT:
      return inflate_process_length_extra(work);
    case DIST:
      return inflate_decode_distance(work);
    case DISTEXT:
      return inflate_process_distance_extra(work);
    default:
      return INFLATE_STEP_ERROR;
    }
  }

  static int inflate_process_match(inflate_work * work) {
    if (state->mode == LIT) {
      if (left == 0) {
        return INFLATE_STEP_LEAVE;
      }
      *put++ = (unsigned char)state->length;
      left--;
      state->mode = LEN;
      return INFLATE_STEP_CONTINUE;
    }

    if (left == 0) {
      return INFLATE_STEP_LEAVE;
    }
    copy = out - left;
    if (state->offset > copy) {
      copy = state->offset - copy;
      if (copy > state->whave) {
        if (state->sane) {
          strm->msg = (z_const char *)"invalid distance too far back";
          state->mode = BAD;
          return INFLATE_STEP_CONTINUE;
        }
#ifdef INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR
        Trace((stderr, "inflate.c too far\n"));
        copy -= state->whave;
        if (copy > state->length) {
          copy = state->length;
        }
        if (copy > left) {
          copy = left;
        }
        left -= copy;
        state->length -= copy;
        do {
          *put++ = 0;
        } while (--copy);
        if (state->length == 0) {
          state->mode = LEN;
        }
        return INFLATE_STEP_CONTINUE;
#endif
      }
      if (copy > state->wnext) {
        copy -= state->wnext;
        from = state->window + (state->wsize - copy);
      } else {
        from = state->window + (state->wnext - copy);
      }
      if (copy > state->length) {
        copy = state->length;
      }
    } else {
      from = put - state->offset;
      copy = state->length;
    }
    if (copy > left) {
      copy = left;
    }
    left -= copy;
    state->length -= copy;
    do {
      *put++ = *from++;
    } while (--copy);
    if (state->length == 0) {
      state->mode = LEN;
    }
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_check(inflate_work * work) {
    if (state->wrap) {
      WORK_NEEDBITS(32);
      out -= left;
      strm->total_out += out;
      state->total += out;
      if (((unsigned)state->wrap & 4U) && out) {
        strm->adler = state->check = UPDATE(state->check, put - out, out);
      }
      out = left;
      if (((unsigned)state->wrap & 4U) &&
          (
#ifdef GUNZIP
              state->flags ? bit_buffer :
#endif
                           ZSWAP32(bit_buffer)) != state->check) {
        strm->msg = (z_const char *)"incorrect data check";
        state->mode = BAD;
        return INFLATE_STEP_CONTINUE;
      }
      INITBITS();
      Tracev((stderr, "inflate:   check matches trailer\n"));
    }
#ifdef GUNZIP
    state->mode = LENGTH;
#else
  state->mode = DONE;
#endif
    return INFLATE_STEP_CONTINUE;
  }

#ifdef GUNZIP
  static int inflate_process_length_check(inflate_work * work) {
    if (state->wrap && state->flags) {
      WORK_NEEDBITS(32);
      if (((unsigned)state->wrap & 4U) &&
          bit_buffer != (state->total & UINT32_MAX)) {
        strm->msg = (z_const char *)"incorrect length check";
        state->mode = BAD;
        return INFLATE_STEP_CONTINUE;
      }
      INITBITS();
      Tracev((stderr, "inflate:   length matches trailer\n"));
    }
    state->mode = DONE;
    return INFLATE_STEP_CONTINUE;
  }
#endif

  static int inflate_process_trailer(inflate_work * work) {
    switch (state->mode) {
    case CHECK:
      return inflate_process_check(work);
#ifdef GUNZIP
    case LENGTH:
      return inflate_process_length_check(work);
#endif
    case DONE:
      ret = Z_STREAM_END;
      return INFLATE_STEP_LEAVE;
    case BAD:
      ret = Z_DATA_ERROR;
      return INFLATE_STEP_LEAVE;
    case MEM:
      return INFLATE_STEP_MEMORY;
    case SYNC:
    default:
      return INFLATE_STEP_ERROR;
    }
  }

#undef state
#undef strm
#undef in_next
#undef put
#undef avail
#undef left
#undef bit_buffer
#undef bit_count
#undef in
#undef out
#undef copy
#undef from
#undef here
#undef last_code
#undef len
#undef ret
#undef flush
#ifdef GUNZIP
#undef hbuf
#endif
#undef WORK_PULLBYTE
#undef WORK_NEEDBITS

  int ZEXPORT inflate(z_streamp strm, int flush) {
    struct inflate_state FAR *state = 0;
    inflate_work work;
    int step = 0;

    if (inflateStateCheck(strm)) {
      return Z_STREAM_ERROR;
    }
    state = (struct inflate_state FAR *)strm->state;
    if (strm->avail_out == 0) {
      return Z_BUF_ERROR;
    }

    work.strm = strm;
    work.state = state;
    work.next = strm->next_in;
    work.have = strm->avail_in;
    work.put = strm->next_out;
    work.left = strm->avail_out;
    work.hold = state->hold;
    work.bits = state->bits;
    work.in = strm->avail_in;
    work.out = strm->avail_out;
    work.flush = flush;
    work.ret = Z_OK;

    for (;;) {
      switch (state->mode) {
      case HEAD:
#ifdef GUNZIP
      case FLAGS:
      case TIME:
      case OS:
      case EXLEN:
      case EXTRA:
      case NAME:
      case COMMENT:
      case HCRC:
#endif
        step = inflate_process_header(&work);
        break;

      case DICTID:
      case DICT:
      case TYPE:
      case TYPEDO:
      case STORED:
      case COPY_:
      case COPY:
      case TABLE:
      case LENLENS:
        step = inflate_process_block(&work);
        break;

      case CODELENS:
        step = inflate_process_code_lengths(&work);
        break;

      case LEN_:
      case LEN:
      case LENEXT:
      case DIST:
      case DISTEXT:
        step = inflate_process_length(&work);
        break;

      case MATCH:
      case LIT:
        step = inflate_process_match(&work);
        break;

      default:
        step = inflate_process_trailer(&work);
        break;
      }

      if (step == INFLATE_STEP_CONTINUE) {
        continue;
      }
      if (step == INFLATE_STEP_NEED_DICT) {
        work.ret = Z_NEED_DICT;
        break;
      }
      if (step == INFLATE_STEP_INPUT || step == INFLATE_STEP_LEAVE) {
        break;
      }
      if (step == INFLATE_STEP_MEMORY) {
        return Z_MEM_ERROR;
      }
      return Z_STREAM_ERROR;
    }

    strm->next_out = work.put;
    strm->avail_out = work.left;
    strm->next_in = work.next;
    strm->avail_in = work.have;
    state->hold = work.hold;
    state->bits = work.bits;
    if (state->wsize || (work.out != strm->avail_out && state->mode < BAD &&
                         (state->mode < CHECK || flush != Z_FINISH))) {
      if (updatewindow(strm, strm->next_out, work.out - strm->avail_out)) {
        state->mode = MEM;
        return Z_MEM_ERROR;
      }
    }
    work.in -= strm->avail_in;
    work.out -= strm->avail_out;
    strm->total_in += work.in;
    strm->total_out += work.out;
    state->total += work.out;
    if (((unsigned)state->wrap & 4U) && work.out) {
      strm->adler = state->check =
          UPDATE(state->check, strm->next_out - work.out, work.out);
    }
    strm->data_type =
        (int)(state->bits + (state->last ? 64U : 0U) +
              (state->mode == TYPE ? 128U : 0U) +
              (state->mode == LEN_ || state->mode == COPY_ ? 256U : 0U));
    if (((work.in == 0 && work.out == 0) || flush == Z_FINISH) &&
        work.ret == Z_OK) {
      work.ret = Z_BUF_ERROR;
    }
    return work.ret;
  }

  int ZEXPORT inflateEnd(z_streamp strm) {
    struct inflate_state FAR *state = 0;
    if (inflateStateCheck(strm)) {
      return Z_STREAM_ERROR;
    }
    state = (struct inflate_state FAR *)strm->state;
    if (state->window != Z_NULL) {
      ZFREE(strm, state->window);
    }
    ZFREE(strm, strm->state);
    strm->state = Z_NULL;
    Tracev((stderr, "inflate: end\n"));
    return Z_OK;
  }

  /* End inflate.c */

#undef ZLIB_INTERNAL
  /* Begin uncompr.c */
  // vendor compression/C code — rewrite would break hot paths / ABI
  /*
   * uncompr.c -- decompress a memory buffer
   */

#define ZLIB_INTERNAL

  static int uncompress2(Bytef * dest, uLongf * destLen, const Bytef *source,
                         uLong *sourceLen) {
    z_stream stream;
    int err = 0;
    const uInt max = (uInt)-1;
    uLong len = 0;
    uLong left = 0;
    Byte buf[1];

    if (sourceLen == 0 || (*sourceLen > 0 && source == 0) || destLen == 0 ||
        (*destLen > 0 && dest == 0)) {
      return Z_STREAM_ERROR;
    }

    len = *sourceLen;
    if (*destLen) {
      left = *destLen;
      *destLen = 0;
    } else {
      left = 1;
      dest = buf;
    }

    stream.next_in = (z_const Bytef *)source;
    stream.avail_in = 0;
    stream.zalloc = (alloc_func)0;
    stream.zfree = (free_func)0;
    stream.opaque = (voidpf)0;

    err = inflateInit2(&stream, MAX_WBITS);
    if (err != Z_OK) {
      return err;
    }

    stream.next_out = dest;
    stream.avail_out = 0;

    do {
      if (stream.avail_out == 0) {
        stream.avail_out = left > (uLong)max ? max : (uInt)left;
        left -= stream.avail_out;
      }
      if (stream.avail_in == 0) {
        stream.avail_in = len > (uLong)max ? max : (uInt)len;
        len -= stream.avail_in;
      }
      err = inflate(&stream, Z_NO_FLUSH);
    } while (err == Z_OK);

    *sourceLen -= len + stream.avail_in;
    if (dest != buf) {
      *destLen = stream.total_out;
    } else if (stream.total_out && err == Z_BUF_ERROR) {
      left = 1;
    }

    inflateEnd(&stream);
    if (err == Z_STREAM_END) {
      return Z_OK;
    }
    if (err == Z_NEED_DICT ||
        (err == Z_BUF_ERROR && left + stream.avail_out != 0)) {
      return Z_DATA_ERROR;
    }
    return err;
  }

  int ZEXPORT uncompress(Bytef * dest, uLongf * destLen, const Bytef *source,
                         uLong sourceLen) {
    return uncompress2(dest, destLen, source, &sourceLen);
  }

/* End uncompr.c */
#undef ZLIB_INTERNAL

  /* Begin gzlib.c */
  // vendor compression/C code — rewrite would break hot paths / ABI

#ifndef SPRING_ZLIB_GZGUTS_INCLUDED
#define SPRING_ZLIB_GZGUTS_INCLUDED

  /* Begin gzguts.h */
  /*
   * gzguts.h -- zlib internal header definitions for gz* operations
   */

#ifdef _LARGEFILE64_SOURCE
#ifndef _LARGEFILE_SOURCE
#define _LARGEFILE_SOURCE 1
#endif
#undef _FILE_OFFSET_BITS
#undef _TIME_BITS
#endif

#ifdef HAVE_HIDDEN
#define ZLIB_INTERNAL __attribute__((visibility("hidden")))
#else
#define ZLIB_INTERNAL
#endif

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef STDC
#include <limits.h>
#endif

#include <fcntl.h>

#ifdef _WIN32
#include <stddef.h>
#endif

#if defined(__TURBOC__) || defined(_MSC_VER) || defined(_WIN32)
#include <io.h>
#endif

#if defined(_WIN32)
#define WIDECHAR
#endif

#ifdef WINAPI_FAMILY
#define open _open
#define read _read
#define write _write
#define close _close
#endif

#ifdef NO_DEFLATE
#define NO_GZCOMPRESS
#endif

#if defined(STDC99) || (defined(__TURBOC__) && __TURBOC__ >= 0x550)
#ifndef HAVE_VSNPRINTF
#define HAVE_VSNPRINTF
#endif
#endif

#if defined(__CYGWIN__)
#ifndef HAVE_VSNPRINTF
#define HAVE_VSNPRINTF
#endif
#endif

#if defined(MSDOS) && defined(__BORLANDC__) && (BORLANDC > 0x410)
#ifndef HAVE_VSNPRINTF
#define HAVE_VSNPRINTF
#endif
#endif

#ifndef HAVE_VSNPRINTF
#if !defined(NO_vsnprintf) &&                                                  \
    (defined(MSDOS) || defined(__TURBOC__) || defined(__SASC) ||               \
     defined(VMS) || defined(__OS400) || defined(__MVS__))

#define NO_vsnprintf
#endif
#ifdef WIN32

#if !defined(_MSC_VER) || (defined(_MSC_VER) && _MSC_VER < 1500)
#ifndef vsnprintf
#define vsnprintf _vsnprintf
#endif
#endif
#elif !defined(__STDC_VERSION__) || __STDC_VERSION__ - 0 < 199901L

#ifndef NO_snprintf
#define NO_snprintf
#endif
#ifndef NO_vsnprintf
#define NO_vsnprintf
#endif
#endif
#endif

#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif

#ifndef local
#define local static
#endif

#ifndef STDC
  extern voidp malloc(uInt size);
  extern void free(voidpf ptr);
#endif

#if defined UNDER_CE
#include <windows.h>
#define zstrerror(buffer) gz_strwinerror((DWORD)GetLastError())
#else
#ifndef NO_STRERROR
#include <errno.h>
#if defined(_WIN32) && !defined(__CYGWIN__)
  static inline const char *gz_strerror(int error, char *buffer, size_t size) {
    if (strerror_s(buffer, size, error) != 0) {
      buffer[0] = '\0';
    }
    return buffer;
  }
#else
  static inline const char *gz_strerror(int error, char *buffer, size_t size) {
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
    const char *message = strerror_r(error, buffer, size);
    if (message != buffer) {
      size_t index = 0;
      while (index + 1 < size && message[index] != '\0') {
        buffer[index] = message[index];
        index++;
      }
      buffer[index] = '\0';
    }
#else
    if (strerror_r(error, buffer, size) != 0 && size != 0) {
      buffer[0] = '\0';
    }
#endif
    return buffer;
  }
#endif
#define zstrerror(buffer) gz_strerror(errno, buffer, sizeof(buffer))
#else
#define zstrerror(buffer) "stdio error (consult errno)"
#endif
#endif

#define GZBUFSIZE 8192

#define GZ_READ 7247

#define LOOK 0
#define COPY 1
#define GZIP 2

  typedef struct {

    struct gzFile_s x;

    int mode;
    int fd;
    char *path;
    unsigned size;
    unsigned want;
    unsigned char *in;
    unsigned char *out;
    int direct;

    int how;
    int eof;

    int err;
    char *msg;

    z_stream strm;
  } gz_state;
  typedef gz_state FAR *gz_statep;

  void ZLIB_INTERNAL gz_error(gz_statep, int, const char *);
#if defined UNDER_CE
  char ZLIB_INTERNAL *gz_strwinerror(DWORD error);
#endif

  /* End gzguts.h */

#endif

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#ifndef open
#define open _open
#endif
#else
#include <unistd.h>
#endif

#if defined(_MSC_VER) && !defined(__BORLANDC__)
#define LSEEK _lseeki64
#else
#if defined(_LARGEFILE64_SOURCE) && _LFS64_LARGEFILE - 0
#define LSEEK lseek64
#else
#define LSEEK lseek
#endif
#endif

  local void gz_reset(gz_statep /*state*/);
  static void gz_reset(gz_statep state) {
    state->x.have = 0;
    state->eof = 0;
    state->how = LOOK;
    gz_error(state, Z_OK, 0);
    state->x.pos = 0;
    state->strm.avail_in = 0;
  }

  gzFile ZEXPORT gzopen(const char *path, const char *mode) {
    gz_statep state = 0;
    z_size_t len = 0;
    unsigned oflag = 0;

    if (path == 0 || mode == 0 ||
        (strcmp(mode, "r") != 0 && strcmp(mode, "rb") != 0)) {
      return 0;
    }

    state = (gz_statep)malloc(sizeof(gz_state));
    if (state == 0) {
      return 0;
    }
    state->size = 0;
    state->want = GZBUFSIZE;
    state->msg = 0;

    state->mode = GZ_READ;
    state->direct = 1;

    len = strlen((const char *)path);
    state->path = (char *)malloc(len + 1);
    if (state->path == 0) {
      free(state);
      return 0;
    }
    zmemcpy((Bytef *)state->path, (const Bytef *)path, len + 1);

    oflag =
#ifdef O_LARGEFILE
        (unsigned)O_LARGEFILE |
#endif
#ifdef O_BINARY
        (unsigned)O_BINARY |
#endif
        (unsigned)O_RDONLY;

    state->fd = open(path, (int)oflag);
    if (state->fd == -1) {
      free(state->path);
      free(state);
      return 0;
    }
    gz_reset(state);

    return (gzFile)state;
  }

  static z_off64_t gzoffset64(gzFile file) {
    z_off64_t offset = 0;
    gz_statep state = 0;

    if (file == 0) {
      return -1;
    }
    state = (gz_statep)file;
    if (state->mode != GZ_READ) {
      return -1;
    }

    offset = LSEEK(state->fd, 0, SEEK_CUR);
    if (offset == -1) {
      return -1;
    }
    offset -= state->strm.avail_in;
    return offset;
  }

  z_off_t ZEXPORT gzoffset(gzFile file) {
    z_off64_t ret = 0;

    ret = gzoffset64(file);
    return ret == (z_off_t)ret ? (z_off_t)ret : -1;
  }

  const char *ZEXPORT gzerror(gzFile file, int *errnum) {
    gz_statep state = 0;

    if (file == 0) {
      return 0;
    }
    state = (gz_statep)file;
    if (state->mode != GZ_READ) {
      return 0;
    }

    if (errnum != 0) {
      *errnum = state->err;
    }
    if (state->err == Z_MEM_ERROR) {
      return "out of memory";
    }
    return state->msg == 0 ? "" : state->msg;
  }
  void ZLIB_INTERNAL gz_error(gz_statep state, int err, const char *msg) {

    if (state->msg != 0) {
      if (state->err != Z_MEM_ERROR) {
        free(state->msg);
      }
      state->msg = 0;
    }

    if (err != Z_OK && err != Z_BUF_ERROR) {
      state->x.have = 0;
    }

    state->err = err;
    if (msg == 0) {
      return;
    }

    if (err == Z_MEM_ERROR) {
      return;
    }

    state->msg = (char *)malloc(strlen(state->path) + strlen(msg) + 3);
    if (state->msg == 0) {
      state->err = Z_MEM_ERROR;
      return;
    }
    {
      size_t path_len = strlen(state->path);
      size_t msg_len = strlen(msg);
      zmemcpy((Bytef *)state->msg, (const Bytef *)state->path, path_len);
      zmemcpy((Bytef *)state->msg + path_len, (const Bytef *)": ", 2);
      zmemcpy((Bytef *)state->msg + path_len + 2, (const Bytef *)msg,
              msg_len + 1);
    }
  }

  /* End gzlib.c */

  /* Begin gzread.c */
  // vendor compression/C code — rewrite would break hot paths / ABI
  /*
   * gzread.c -- zlib functions for reading gzip files
   */

#include <stdlib.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#ifndef read
#define read _read
#endif
#ifndef close
#define close _close
#endif
#else
#include <unistd.h>
#endif

  local int gz_load(gz_statep /*state*/, unsigned char * /*buf*/,
                    unsigned /*len*/, unsigned * /*have*/);
  local int gz_avail(gz_statep /*state*/);
  local int gz_look(gz_statep /*state*/);
  local int gz_decomp(gz_statep /*state*/);
  local int gz_fetch(gz_statep /*state*/);

  enum { GZIP_MAGIC_SECOND = 0x8b };

  static int gz_load(gz_statep state, unsigned char *buf, unsigned len,
                     unsigned *have) {
    z_ssize_t ret = 0;
    char errbuf[128];

    *have = 0;
    do {
      ret = read(state->fd, buf + *have, len - *have);
      if (ret <= 0) {
        break;
      }
      *have += ret;
    } while (*have < len);
    if (ret < 0) {
      gz_error(state, Z_ERRNO, zstrerror(errbuf));
      return -1;
    }
    if (ret == 0) {
      state->eof = 1;
    }
    return 0;
  }

  static int gz_avail(gz_statep state) {
    unsigned got = 0;
    z_streamp strm = &state->strm;

    if (state->err != Z_OK && state->err != Z_BUF_ERROR) {
      return -1;
    }
    if (state->eof == 0) {
      if (strm->avail_in) {
        unsigned char *dest = state->in;
        unsigned const char *source = strm->next_in;
        unsigned length = strm->avail_in;
        do {
          *dest++ = *source++;
        } while (--length);
      }
      if (gz_load(state, state->in + strm->avail_in,
                  state->size - strm->avail_in, &got) == -1) {
        return -1;
      }
      strm->avail_in += got;
      strm->next_in = state->in;
    }
    return 0;
  }

  static int gz_look(gz_statep state) {
    z_streamp strm = &state->strm;

    if (state->size == 0) {

      state->in = (unsigned char *)malloc(state->want);
      state->out = (unsigned char *)malloc(state->want << 1U);
      if (state->in == 0 || state->out == 0) {
        free(state->out);
        free(state->in);
        gz_error(state, Z_MEM_ERROR, "out of memory");
        return -1;
      }
      state->size = state->want;

      state->strm.zalloc = Z_NULL;
      state->strm.zfree = Z_NULL;
      state->strm.opaque = Z_NULL;
      state->strm.avail_in = 0;
      state->strm.next_in = Z_NULL;
      if (inflateInit2(&(state->strm), 15U + 16U) != Z_OK) {
        free(state->out);
        free(state->in);
        state->size = 0;
        gz_error(state, Z_MEM_ERROR, "out of memory");
        return -1;
      }
    }

    if (strm->avail_in < 2) {
      if (gz_avail(state) == -1) {
        return -1;
      }
      if (strm->avail_in == 0) {
        return 0;
      }
    }

    if (strm->avail_in > 1 && strm->next_in[0] == 31 &&
        strm->next_in[1] == GZIP_MAGIC_SECOND) {
      inflateReset(strm);
      state->how = GZIP;
      state->direct = 0;
      return 0;
    }

    if (state->direct == 0) {
      strm->avail_in = 0;
      state->eof = 1;
      state->x.have = 0;
      return 0;
    }

    state->x.next = state->out;
    zmemcpy(state->x.next, strm->next_in, strm->avail_in);
    state->x.have = strm->avail_in;
    strm->avail_in = 0;
    state->how = COPY;
    state->direct = 1;
    return 0;
  }

  static int gz_decomp(gz_statep state) {
    int ret = Z_OK;
    unsigned had = 0;
    z_streamp strm = &state->strm;

    had = strm->avail_out;
    do {

      if (strm->avail_in == 0 && gz_avail(state) == -1) {
        return -1;
      }
      if (strm->avail_in == 0) {
        gz_error(state, Z_BUF_ERROR, "unexpected end of file");
        break;
      }

      ret = inflate(strm, Z_NO_FLUSH);
      if (ret == Z_STREAM_ERROR || ret == Z_NEED_DICT) {
        gz_error(state, Z_STREAM_ERROR,
                 "internal error: inflate stream corrupt");
        return -1;
      }
      if (ret == Z_MEM_ERROR) {
        gz_error(state, Z_MEM_ERROR, "out of memory");
        return -1;
      }
      if (ret == Z_DATA_ERROR) {
        gz_error(state, Z_DATA_ERROR,
                 strm->msg == 0 ? "compressed data error" : strm->msg);
        return -1;
      }
    } while (strm->avail_out && ret != Z_STREAM_END);

    state->x.have = had - strm->avail_out;
    state->x.next = strm->next_out - state->x.have;

    if (ret == Z_STREAM_END) {
      state->how = LOOK;
    }

    return 0;
  }

  static int gz_fetch(gz_statep state) {
    z_streamp strm = &state->strm;

    do {
      switch (state->how) {
      case LOOK:
        if (gz_look(state) == -1) {
          return -1;
        }
        if (state->how == LOOK) {
          return 0;
        }
        break;
      case COPY:
        if (gz_load(state, state->out, state->size << 1U, &state->x.have) ==
            -1) {
          return -1;
        }
        state->x.next = state->out;
        return 0;
      case GZIP:
        strm->avail_out = state->size << 1U;
        strm->next_out = state->out;
        if (gz_decomp(state) == -1) {
          return -1;
        }
        break;
      default:
        break;
      }
    } while (state->x.have == 0 && (!state->eof || strm->avail_in));
    return 0;
  }

  int ZEXPORT gzread(gzFile file, voidp buf, unsigned len) {
    unsigned got = 0;
    unsigned length = 0;
    gz_statep state = 0;
    z_streamp strm = 0;

    if (file == 0) {
      return -1;
    }
    state = (gz_statep)file;
    strm = &state->strm;

    if (state->mode != GZ_READ ||
        (state->err != Z_OK && state->err != Z_BUF_ERROR)) {
      return -1;
    }

    if ((int)len < 0) {
      gz_error(state, Z_DATA_ERROR, "requested length does not fit in int");
      return -1;
    }

    if (len == 0) {
      return 0;
    }

    got = 0;
    do {

      if (state->x.have) {
        length = state->x.have > len ? len : state->x.have;
        zmemcpy(buf, state->x.next, length);
        state->x.next += length;
        state->x.have -= length;
      }

      else if (state->eof && strm->avail_in == 0) {
        break;
      }

      else if (state->how == LOOK || len < (state->size << 1U)) {

        if (gz_fetch(state) == -1) {
          return -1;
        }
        continue;

      }

      else if (state->how == COPY) {
        if (gz_load(state, (unsigned char *)buf, len, &length) == -1) {
          return -1;
        }
      }

      else {
        strm->avail_out = len;
        strm->next_out = (unsigned char *)buf;
        if (gz_decomp(state) == -1) {
          return -1;
        }
        length = state->x.have;
        state->x.have = 0;
      }

      len -= length;
      buf = (char *)buf + length;
      got += length;
      state->x.pos += length;
    } while (len);

    return (int)got;
  }

  static int gzclose_r(gzFile file) {
    int ret = 0;
    int err = 0;
    gz_statep state = 0;

    if (file == 0) {
      return Z_STREAM_ERROR;
    }
    state = (gz_statep)file;

    if (state->mode != GZ_READ) {
      return Z_STREAM_ERROR;
    }

    if (state->size) {
      inflateEnd(&state->strm);
      free(state->out);
      free(state->in);
    }
    err = state->err == Z_BUF_ERROR ? Z_BUF_ERROR : Z_OK;
    gz_error(state, Z_OK, 0);
    free(state->path);
    ret = close(state->fd);
    free(state);
    return ret ? Z_ERRNO : err;
  }

  /* End gzread.c */

  /* Begin gzclose.c */
  /*
   * gzclose.c -- zlib gzclose() function
   */

  int ZEXPORT gzclose(gzFile file) { return gzclose_r(file); }

  /* End gzclose.c */
