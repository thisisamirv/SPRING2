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
/* zutil.h -- internal interface and configuration of the compression library
 * Copyright (C) 1995-2022 Jean-loup Gailly, Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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
/* crc32.c -- compute the CRC-32 of a data stream
 * Copyright (C) 1995-2022 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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

local const z_crc_t FAR crc_table[TBLS][256] = {
    {0x00000000UL, 0x77073096UL, 0xee0e612cUL, 0x990951baUL, 0x076dc419UL,
     0x706af48fUL, 0xe963a535UL, 0x9e6495a3UL, 0x0edb8832UL, 0x79dcb8a4UL,
     0xe0d5e91eUL, 0x97d2d988UL, 0x09b64c2bUL, 0x7eb17cbdUL, 0xe7b82d07UL,
     0x90bf1d91UL, 0x1db71064UL, 0x6ab020f2UL, 0xf3b97148UL, 0x84be41deUL,
     0x1adad47dUL, 0x6ddde4ebUL, 0xf4d4b551UL, 0x83d385c7UL, 0x136c9856UL,
     0x646ba8c0UL, 0xfd62f97aUL, 0x8a65c9ecUL, 0x14015c4fUL, 0x63066cd9UL,
     0xfa0f3d63UL, 0x8d080df5UL, 0x3b6e20c8UL, 0x4c69105eUL, 0xd56041e4UL,
     0xa2677172UL, 0x3c03e4d1UL, 0x4b04d447UL, 0xd20d85fdUL, 0xa50ab56bUL,
     0x35b5a8faUL, 0x42b2986cUL, 0xdbbbc9d6UL, 0xacbcf940UL, 0x32d86ce3UL,
     0x45df5c75UL, 0xdcd60dcfUL, 0xabd13d59UL, 0x26d930acUL, 0x51de003aUL,
     0xc8d75180UL, 0xbfd06116UL, 0x21b4f4b5UL, 0x56b3c423UL, 0xcfba9599UL,
     0xb8bda50fUL, 0x2802b89eUL, 0x5f058808UL, 0xc60cd9b2UL, 0xb10be924UL,
     0x2f6f7c87UL, 0x58684c11UL, 0xc1611dabUL, 0xb6662d3dUL, 0x76dc4190UL,
     0x01db7106UL, 0x98d220bcUL, 0xefd5102aUL, 0x71b18589UL, 0x06b6b51fUL,
     0x9fbfe4a5UL, 0xe8b8d433UL, 0x7807c9a2UL, 0x0f00f934UL, 0x9609a88eUL,
     0xe10e9818UL, 0x7f6a0dbbUL, 0x086d3d2dUL, 0x91646c97UL, 0xe6635c01UL,
     0x6b6b51f4UL, 0x1c6c6162UL, 0x856530d8UL, 0xf262004eUL, 0x6c0695edUL,
     0x1b01a57bUL, 0x8208f4c1UL, 0xf50fc457UL, 0x65b0d9c6UL, 0x12b7e950UL,
     0x8bbeb8eaUL, 0xfcb9887cUL, 0x62dd1ddfUL, 0x15da2d49UL, 0x8cd37cf3UL,
     0xfbd44c65UL, 0x4db26158UL, 0x3ab551ceUL, 0xa3bc0074UL, 0xd4bb30e2UL,
     0x4adfa541UL, 0x3dd895d7UL, 0xa4d1c46dUL, 0xd3d6f4fbUL, 0x4369e96aUL,
     0x346ed9fcUL, 0xad678846UL, 0xda60b8d0UL, 0x44042d73UL, 0x33031de5UL,
     0xaa0a4c5fUL, 0xdd0d7cc9UL, 0x5005713cUL, 0x270241aaUL, 0xbe0b1010UL,
     0xc90c2086UL, 0x5768b525UL, 0x206f85b3UL, 0xb966d409UL, 0xce61e49fUL,
     0x5edef90eUL, 0x29d9c998UL, 0xb0d09822UL, 0xc7d7a8b4UL, 0x59b33d17UL,
     0x2eb40d81UL, 0xb7bd5c3bUL, 0xc0ba6cadUL, 0xedb88320UL, 0x9abfb3b6UL,
     0x03b6e20cUL, 0x74b1d29aUL, 0xead54739UL, 0x9dd277afUL, 0x04db2615UL,
     0x73dc1683UL, 0xe3630b12UL, 0x94643b84UL, 0x0d6d6a3eUL, 0x7a6a5aa8UL,
     0xe40ecf0bUL, 0x9309ff9dUL, 0x0a00ae27UL, 0x7d079eb1UL, 0xf00f9344UL,
     0x8708a3d2UL, 0x1e01f268UL, 0x6906c2feUL, 0xf762575dUL, 0x806567cbUL,
     0x196c3671UL, 0x6e6b06e7UL, 0xfed41b76UL, 0x89d32be0UL, 0x10da7a5aUL,
     0x67dd4accUL, 0xf9b9df6fUL, 0x8ebeeff9UL, 0x17b7be43UL, 0x60b08ed5UL,
     0xd6d6a3e8UL, 0xa1d1937eUL, 0x38d8c2c4UL, 0x4fdff252UL, 0xd1bb67f1UL,
     0xa6bc5767UL, 0x3fb506ddUL, 0x48b2364bUL, 0xd80d2bdaUL, 0xaf0a1b4cUL,
     0x36034af6UL, 0x41047a60UL, 0xdf60efc3UL, 0xa867df55UL, 0x316e8eefUL,
     0x4669be79UL, 0xcb61b38cUL, 0xbc66831aUL, 0x256fd2a0UL, 0x5268e236UL,
     0xcc0c7795UL, 0xbb0b4703UL, 0x220216b9UL, 0x5505262fUL, 0xc5ba3bbeUL,
     0xb2bd0b28UL, 0x2bb45a92UL, 0x5cb36a04UL, 0xc2d7ffa7UL, 0xb5d0cf31UL,
     0x2cd99e8bUL, 0x5bdeae1dUL, 0x9b64c2b0UL, 0xec63f226UL, 0x756aa39cUL,
     0x026d930aUL, 0x9c0906a9UL, 0xeb0e363fUL, 0x72076785UL, 0x05005713UL,
     0x95bf4a82UL, 0xe2b87a14UL, 0x7bb12baeUL, 0x0cb61b38UL, 0x92d28e9bUL,
     0xe5d5be0dUL, 0x7cdcefb7UL, 0x0bdbdf21UL, 0x86d3d2d4UL, 0xf1d4e242UL,
     0x68ddb3f8UL, 0x1fda836eUL, 0x81be16cdUL, 0xf6b9265bUL, 0x6fb077e1UL,
     0x18b74777UL, 0x88085ae6UL, 0xff0f6a70UL, 0x66063bcaUL, 0x11010b5cUL,
     0x8f659effUL, 0xf862ae69UL, 0x616bffd3UL, 0x166ccf45UL, 0xa00ae278UL,
     0xd70dd2eeUL, 0x4e048354UL, 0x3903b3c2UL, 0xa7672661UL, 0xd06016f7UL,
     0x4969474dUL, 0x3e6e77dbUL, 0xaed16a4aUL, 0xd9d65adcUL, 0x40df0b66UL,
     0x37d83bf0UL, 0xa9bcae53UL, 0xdebb9ec5UL, 0x47b2cf7fUL, 0x30b5ffe9UL,
     0xbdbdf21cUL, 0xcabac28aUL, 0x53b39330UL, 0x24b4a3a6UL, 0xbad03605UL,
     0xcdd70693UL, 0x54de5729UL, 0x23d967bfUL, 0xb3667a2eUL, 0xc4614ab8UL,
     0x5d681b02UL, 0x2a6f2b94UL, 0xb40bbe37UL, 0xc30c8ea1UL, 0x5a05df1bUL,
     0x2d02ef8dUL
#ifdef BYFOUR
    },
    {0x00000000UL, 0x191b3141UL, 0x32366282UL, 0x2b2d53c3UL, 0x646cc504UL,
     0x7d77f445UL, 0x565aa786UL, 0x4f4196c7UL, 0xc8d98a08UL, 0xd1c2bb49UL,
     0xfaefe88aUL, 0xe3f4d9cbUL, 0xacb54f0cUL, 0xb5ae7e4dUL, 0x9e832d8eUL,
     0x87981ccfUL, 0x4ac21251UL, 0x53d92310UL, 0x78f470d3UL, 0x61ef4192UL,
     0x2eaed755UL, 0x37b5e614UL, 0x1c98b5d7UL, 0x05838496UL, 0x821b9859UL,
     0x9b00a918UL, 0xb02dfadbUL, 0xa936cb9aUL, 0xe6775d5dUL, 0xff6c6c1cUL,
     0xd4413fdfUL, 0xcd5a0e9eUL, 0x958424a2UL, 0x8c9f15e3UL, 0xa7b24620UL,
     0xbea97761UL, 0xf1e8e1a6UL, 0xe8f3d0e7UL, 0xc3de8324UL, 0xdac5b265UL,
     0x5d5daeaaUL, 0x44469febUL, 0x6f6bcc28UL, 0x7670fd69UL, 0x39316baeUL,
     0x202a5aefUL, 0x0b07092cUL, 0x121c386dUL, 0xdf4636f3UL, 0xc65d07b2UL,
     0xed705471UL, 0xf46b6530UL, 0xbb2af3f7UL, 0xa231c2b6UL, 0x891c9175UL,
     0x9007a034UL, 0x179fbcfbUL, 0x0e848dbaUL, 0x25a9de79UL, 0x3cb2ef38UL,
     0x73f379ffUL, 0x6ae848beUL, 0x41c51b7dUL, 0x58de2a3cUL, 0xf0794f05UL,
     0xe9627e44UL, 0xc24f2d87UL, 0xdb541cc6UL, 0x94158a01UL, 0x8d0ebb40UL,
     0xa623e883UL, 0xbf38d9c2UL, 0x38a0c50dUL, 0x21bbf44cUL, 0x0a96a78fUL,
     0x138d96ceUL, 0x5ccc0009UL, 0x45d73148UL, 0x6efa628bUL, 0x77e153caUL,
     0xbabb5d54UL, 0xa3a06c15UL, 0x888d3fd6UL, 0x91960e97UL, 0xded79850UL,
     0xc7cca911UL, 0xece1fad2UL, 0xf5facb93UL, 0x7262d75cUL, 0x6b79e61dUL,
     0x4054b5deUL, 0x594f849fUL, 0x160e1258UL, 0x0f152319UL, 0x243870daUL,
     0x3d23419bUL, 0x65fd6ba7UL, 0x7ce65ae6UL, 0x57cb0925UL, 0x4ed03864UL,
     0x0191aea3UL, 0x188a9fe2UL, 0x33a7cc21UL, 0x2abcfd60UL, 0xad24e1afUL,
     0xb43fd0eeUL, 0x9f12832dUL, 0x8609b26cUL, 0xc94824abUL, 0xd05315eaUL,
     0xfb7e4629UL, 0xe2657768UL, 0x2f3f79f6UL, 0x362448b7UL, 0x1d091b74UL,
     0x04122a35UL, 0x4b53bcf2UL, 0x52488db3UL, 0x7965de70UL, 0x607eef31UL,
     0xe7e6f3feUL, 0xfefdc2bfUL, 0xd5d0917cUL, 0xcccba03dUL, 0x838a36faUL,
     0x9a9107bbUL, 0xb1bc5478UL, 0xa8a76539UL, 0x3b83984bUL, 0x2298a90aUL,
     0x09b5fac9UL, 0x10aecb88UL, 0x5fef5d4fUL, 0x46f46c0eUL, 0x6dd93fcdUL,
     0x74c20e8cUL, 0xf35a1243UL, 0xea412302UL, 0xc16c70c1UL, 0xd8774180UL,
     0x9736d747UL, 0x8e2de606UL, 0xa500b5c5UL, 0xbc1b8484UL, 0x71418a1aUL,
     0x685abb5bUL, 0x4377e898UL, 0x5a6cd9d9UL, 0x152d4f1eUL, 0x0c367e5fUL,
     0x271b2d9cUL, 0x3e001cddUL, 0xb9980012UL, 0xa0833153UL, 0x8bae6290UL,
     0x92b553d1UL, 0xddf4c516UL, 0xc4eff457UL, 0xefc2a794UL, 0xf6d996d5UL,
     0xae07bce9UL, 0xb71c8da8UL, 0x9c31de6bUL, 0x852aef2aUL, 0xca6b79edUL,
     0xd37048acUL, 0xf85d1b6fUL, 0xe1462a2eUL, 0x66de36e1UL, 0x7fc507a0UL,
     0x54e85463UL, 0x4df36522UL, 0x02b2f3e5UL, 0x1ba9c2a4UL, 0x30849167UL,
     0x299fa026UL, 0xe4c5aeb8UL, 0xfdde9ff9UL, 0xd6f3cc3aUL, 0xcfe8fd7bUL,
     0x80a96bbcUL, 0x99b25afdUL, 0xb29f093eUL, 0xab84387fUL, 0x2c1c24b0UL,
     0x350715f1UL, 0x1e2a4632UL, 0x07317773UL, 0x4870e1b4UL, 0x516bd0f5UL,
     0x7a468336UL, 0x635db277UL, 0xcbfad74eUL, 0xd2e1e60fUL, 0xf9ccb5ccUL,
     0xe0d7848dUL, 0xaf96124aUL, 0xb68d230bUL, 0x9da070c8UL, 0x84bb4189UL,
     0x03235d46UL, 0x1a386c07UL, 0x31153fc4UL, 0x280e0e85UL, 0x674f9842UL,
     0x7e54a903UL, 0x5579fac0UL, 0x4c62cb81UL, 0x8138c51fUL, 0x9823f45eUL,
     0xb30ea79dUL, 0xaa1596dcUL, 0xe554001bUL, 0xfc4f315aUL, 0xd7626299UL,
     0xce7953d8UL, 0x49e14f17UL, 0x50fa7e56UL, 0x7bd72d95UL, 0x62cc1cd4UL,
     0x2d8d8a13UL, 0x3496bb52UL, 0x1fbbe891UL, 0x06a0d9d0UL, 0x5e7ef3ecUL,
     0x4765c2adUL, 0x6c48916eUL, 0x7553a02fUL, 0x3a1236e8UL, 0x230907a9UL,
     0x0824546aUL, 0x113f652bUL, 0x96a779e4UL, 0x8fbc48a5UL, 0xa4911b66UL,
     0xbd8a2a27UL, 0xf2cbbce0UL, 0xebd08da1UL, 0xc0fdde62UL, 0xd9e6ef23UL,
     0x14bce1bdUL, 0x0da7d0fcUL, 0x268a833fUL, 0x3f91b27eUL, 0x70d024b9UL,
     0x69cb15f8UL, 0x42e6463bUL, 0x5bfd777aUL, 0xdc656bb5UL, 0xc57e5af4UL,
     0xee530937UL, 0xf7483876UL, 0xb809aeb1UL, 0xa1129ff0UL, 0x8a3fcc33UL,
     0x9324fd72UL},
    {0x00000000UL, 0x01c26a37UL, 0x0384d46eUL, 0x0246be59UL, 0x0709a8dcUL,
     0x06cbc2ebUL, 0x048d7cb2UL, 0x054f1685UL, 0x0e1351b8UL, 0x0fd13b8fUL,
     0x0d9785d6UL, 0x0c55efe1UL, 0x091af964UL, 0x08d89353UL, 0x0a9e2d0aUL,
     0x0b5c473dUL, 0x1c26a370UL, 0x1de4c947UL, 0x1fa2771eUL, 0x1e601d29UL,
     0x1b2f0bacUL, 0x1aed619bUL, 0x18abdfc2UL, 0x1969b5f5UL, 0x1235f2c8UL,
     0x13f798ffUL, 0x11b126a6UL, 0x10734c91UL, 0x153c5a14UL, 0x14fe3023UL,
     0x16b88e7aUL, 0x177ae44dUL, 0x384d46e0UL, 0x398f2cd7UL, 0x3bc9928eUL,
     0x3a0bf8b9UL, 0x3f44ee3cUL, 0x3e86840bUL, 0x3cc03a52UL, 0x3d025065UL,
     0x365e1758UL, 0x379c7d6fUL, 0x35dac336UL, 0x3418a901UL, 0x3157bf84UL,
     0x3095d5b3UL, 0x32d36beaUL, 0x331101ddUL, 0x246be590UL, 0x25a98fa7UL,
     0x27ef31feUL, 0x262d5bc9UL, 0x23624d4cUL, 0x22a0277bUL, 0x20e69922UL,
     0x2124f315UL, 0x2a78b428UL, 0x2bbade1fUL, 0x29fc6046UL, 0x283e0a71UL,
     0x2d711cf4UL, 0x2cb376c3UL, 0x2ef5c89aUL, 0x2f37a2adUL, 0x709a8dc0UL,
     0x7158e7f7UL, 0x731e59aeUL, 0x72dc3399UL, 0x7793251cUL, 0x76514f2bUL,
     0x7417f172UL, 0x75d59b45UL, 0x7e89dc78UL, 0x7f4bb64fUL, 0x7d0d0816UL,
     0x7ccf6221UL, 0x798074a4UL, 0x78421e93UL, 0x7a04a0caUL, 0x7bc6cafdUL,
     0x6cbc2eb0UL, 0x6d7e4487UL, 0x6f38fadeUL, 0x6efa90e9UL, 0x6bb5866cUL,
     0x6a77ec5bUL, 0x68315202UL, 0x69f33835UL, 0x62af7f08UL, 0x636d153fUL,
     0x612bab66UL, 0x60e9c151UL, 0x65a6d7d4UL, 0x6464bde3UL, 0x662203baUL,
     0x67e0698dUL, 0x48d7cb20UL, 0x4915a117UL, 0x4b531f4eUL, 0x4a917579UL,
     0x4fde63fcUL, 0x4e1c09cbUL, 0x4c5ab792UL, 0x4d98dda5UL, 0x46c49a98UL,
     0x4706f0afUL, 0x45404ef6UL, 0x448224c1UL, 0x41cd3244UL, 0x400f5873UL,
     0x4249e62aUL, 0x438b8c1dUL, 0x54f16850UL, 0x55330267UL, 0x5775bc3eUL,
     0x56b7d609UL, 0x53f8c08cUL, 0x523aaabbUL, 0x507c14e2UL, 0x51be7ed5UL,
     0x5ae239e8UL, 0x5b2053dfUL, 0x5966ed86UL, 0x58a487b1UL, 0x5deb9134UL,
     0x5c29fb03UL, 0x5e6f455aUL, 0x5fad2f6dUL, 0xe1351b80UL, 0xe0f771b7UL,
     0xe2b1cfeeUL, 0xe373a5d9UL, 0xe63cb35cUL, 0xe7fed96bUL, 0xe5b86732UL,
     0xe47a0d05UL, 0xef264a38UL, 0xeee4200fUL, 0xeca29e56UL, 0xed60f461UL,
     0xe82fe2e4UL, 0xe9ed88d3UL, 0xebab368aUL, 0xea695cbdUL, 0xfd13b8f0UL,
     0xfcd1d2c7UL, 0xfe976c9eUL, 0xff5506a9UL, 0xfa1a102cUL, 0xfbd87a1bUL,
     0xf99ec442UL, 0xf85cae75UL, 0xf300e948UL, 0xf2c2837fUL, 0xf0843d26UL,
     0xf1465711UL, 0xf4094194UL, 0xf5cb2ba3UL, 0xf78d95faUL, 0xf64fffcdUL,
     0xd9785d60UL, 0xd8ba3757UL, 0xdafc890eUL, 0xdb3ee339UL, 0xde71f5bcUL,
     0xdfb39f8bUL, 0xddf521d2UL, 0xdc374be5UL, 0xd76b0cd8UL, 0xd6a966efUL,
     0xd4efd8b6UL, 0xd52db281UL, 0xd062a404UL, 0xd1a0ce33UL, 0xd3e6706aUL,
     0xd2241a5dUL, 0xc55efe10UL, 0xc49c9427UL, 0xc6da2a7eUL, 0xc7184049UL,
     0xc25756ccUL, 0xc3953cfbUL, 0xc1d382a2UL, 0xc011e895UL, 0xcb4dafa8UL,
     0xca8fc59fUL, 0xc8c97bc6UL, 0xc90b11f1UL, 0xcc440774UL, 0xcd866d43UL,
     0xcfc0d31aUL, 0xce02b92dUL, 0x91af9640UL, 0x906dfc77UL, 0x922b422eUL,
     0x93e92819UL, 0x96a63e9cUL, 0x976454abUL, 0x9522eaf2UL, 0x94e080c5UL,
     0x9fbcc7f8UL, 0x9e7eadcfUL, 0x9c381396UL, 0x9dfa79a1UL, 0x98b56f24UL,
     0x99770513UL, 0x9b31bb4aUL, 0x9af3d17dUL, 0x8d893530UL, 0x8c4b5f07UL,
     0x8e0de15eUL, 0x8fcf8b69UL, 0x8a809decUL, 0x8b42f7dbUL, 0x89044982UL,
     0x88c623b5UL, 0x839a6488UL, 0x82580ebfUL, 0x801eb0e6UL, 0x81dcdad1UL,
     0x8493cc54UL, 0x8551a663UL, 0x8717183aUL, 0x86d5720dUL, 0xa9e2d0a0UL,
     0xa820ba97UL, 0xaa6604ceUL, 0xaba46ef9UL, 0xaeeb787cUL, 0xaf29124bUL,
     0xad6fac12UL, 0xacadc625UL, 0xa7f18118UL, 0xa633eb2fUL, 0xa4755576UL,
     0xa5b73f41UL, 0xa0f829c4UL, 0xa13a43f3UL, 0xa37cfdaaUL, 0xa2be979dUL,
     0xb5c473d0UL, 0xb40619e7UL, 0xb640a7beUL, 0xb782cd89UL, 0xb2cddb0cUL,
     0xb30fb13bUL, 0xb1490f62UL, 0xb08b6555UL, 0xbbd72268UL, 0xba15485fUL,
     0xb853f606UL, 0xb9919c31UL, 0xbcde8ab4UL, 0xbd1ce083UL, 0xbf5a5edaUL,
     0xbe9834edUL},
    {0x00000000UL, 0xb8bc6765UL, 0xaa09c88bUL, 0x12b5afeeUL, 0x8f629757UL,
     0x37def032UL, 0x256b5fdcUL, 0x9dd738b9UL, 0xc5b428efUL, 0x7d084f8aUL,
     0x6fbde064UL, 0xd7018701UL, 0x4ad6bfb8UL, 0xf26ad8ddUL, 0xe0df7733UL,
     0x58631056UL, 0x5019579fUL, 0xe8a530faUL, 0xfa109f14UL, 0x42acf871UL,
     0xdf7bc0c8UL, 0x67c7a7adUL, 0x75720843UL, 0xcdce6f26UL, 0x95ad7f70UL,
     0x2d111815UL, 0x3fa4b7fbUL, 0x8718d09eUL, 0x1acfe827UL, 0xa2738f42UL,
     0xb0c620acUL, 0x087a47c9UL, 0xa032af3eUL, 0x188ec85bUL, 0x0a3b67b5UL,
     0xb28700d0UL, 0x2f503869UL, 0x97ec5f0cUL, 0x8559f0e2UL, 0x3de59787UL,
     0x658687d1UL, 0xdd3ae0b4UL, 0xcf8f4f5aUL, 0x7733283fUL, 0xeae41086UL,
     0x525877e3UL, 0x40edd80dUL, 0xf851bf68UL, 0xf02bf8a1UL, 0x48979fc4UL,
     0x5a22302aUL, 0xe29e574fUL, 0x7f496ff6UL, 0xc7f50893UL, 0xd540a77dUL,
     0x6dfcc018UL, 0x359fd04eUL, 0x8d23b72bUL, 0x9f9618c5UL, 0x272a7fa0UL,
     0xbafd4719UL, 0x0241207cUL, 0x10f48f92UL, 0xa848e8f7UL, 0x9b14583dUL,
     0x23a83f58UL, 0x311d90b6UL, 0x89a1f7d3UL, 0x1476cf6aUL, 0xaccaa80fUL,
     0xbe7f07e1UL, 0x06c36084UL, 0x5ea070d2UL, 0xe61c17b7UL, 0xf4a9b859UL,
     0x4c15df3cUL, 0xd1c2e785UL, 0x697e80e0UL, 0x7bcb2f0eUL, 0xc377486bUL,
     0xcb0d0fa2UL, 0x73b168c7UL, 0x6104c729UL, 0xd9b8a04cUL, 0x446f98f5UL,
     0xfcd3ff90UL, 0xee66507eUL, 0x56da371bUL, 0x0eb9274dUL, 0xb6054028UL,
     0xa4b0efc6UL, 0x1c0c88a3UL, 0x81dbb01aUL, 0x3967d77fUL, 0x2bd27891UL,
     0x936e1ff4UL, 0x3b26f703UL, 0x839a9066UL, 0x912f3f88UL, 0x299358edUL,
     0xb4446054UL, 0x0cf80731UL, 0x1e4da8dfUL, 0xa6f1cfbaUL, 0xfe92dfecUL,
     0x462eb889UL, 0x549b1767UL, 0xec277002UL, 0x71f048bbUL, 0xc94c2fdeUL,
     0xdbf98030UL, 0x6345e755UL, 0x6b3fa09cUL, 0xd383c7f9UL, 0xc1366817UL,
     0x798a0f72UL, 0xe45d37cbUL, 0x5ce150aeUL, 0x4e54ff40UL, 0xf6e89825UL,
     0xae8b8873UL, 0x1637ef16UL, 0x048240f8UL, 0xbc3e279dUL, 0x21e91f24UL,
     0x99557841UL, 0x8be0d7afUL, 0x335cb0caUL, 0xed59b63bUL, 0x55e5d15eUL,
     0x47507eb0UL, 0xffec19d5UL, 0x623b216cUL, 0xda874609UL, 0xc832e9e7UL,
     0x708e8e82UL, 0x28ed9ed4UL, 0x9051f9b1UL, 0x82e4565fUL, 0x3a58313aUL,
     0xa78f0983UL, 0x1f336ee6UL, 0x0d86c108UL, 0xb53aa66dUL, 0xbd40e1a4UL,
     0x05fc86c1UL, 0x1749292fUL, 0xaff54e4aUL, 0x322276f3UL, 0x8a9e1196UL,
     0x982bbe78UL, 0x2097d91dUL, 0x78f4c94bUL, 0xc048ae2eUL, 0xd2fd01c0UL,
     0x6a4166a5UL, 0xf7965e1cUL, 0x4f2a3979UL, 0x5d9f9697UL, 0xe523f1f2UL,
     0x4d6b1905UL, 0xf5d77e60UL, 0xe762d18eUL, 0x5fdeb6ebUL, 0xc2098e52UL,
     0x7ab5e937UL, 0x680046d9UL, 0xd0bc21bcUL, 0x88df31eaUL, 0x3063568fUL,
     0x22d6f961UL, 0x9a6a9e04UL, 0x07bda6bdUL, 0xbf01c1d8UL, 0xadb46e36UL,
     0x15080953UL, 0x1d724e9aUL, 0xa5ce29ffUL, 0xb77b8611UL, 0x0fc7e174UL,
     0x9210d9cdUL, 0x2aacbea8UL, 0x38191146UL, 0x80a57623UL, 0xd8c66675UL,
     0x607a0110UL, 0x72cfaefeUL, 0xca73c99bUL, 0x57a4f122UL, 0xef189647UL,
     0xfdad39a9UL, 0x45115eccUL, 0x764dee06UL, 0xcef18963UL, 0xdc44268dUL,
     0x64f841e8UL, 0xf92f7951UL, 0x41931e34UL, 0x5326b1daUL, 0xeb9ad6bfUL,
     0xb3f9c6e9UL, 0x0b45a18cUL, 0x19f00e62UL, 0xa14c6907UL, 0x3c9b51beUL,
     0x842736dbUL, 0x96929935UL, 0x2e2efe50UL, 0x2654b999UL, 0x9ee8defcUL,
     0x8c5d7112UL, 0x34e11677UL, 0xa9362eceUL, 0x118a49abUL, 0x033fe645UL,
     0xbb838120UL, 0xe3e09176UL, 0x5b5cf613UL, 0x49e959fdUL, 0xf1553e98UL,
     0x6c820621UL, 0xd43e6144UL, 0xc68bceaaUL, 0x7e37a9cfUL, 0xd67f4138UL,
     0x6ec3265dUL, 0x7c7689b3UL, 0xc4caeed6UL, 0x591dd66fUL, 0xe1a1b10aUL,
     0xf3141ee4UL, 0x4ba87981UL, 0x13cb69d7UL, 0xab770eb2UL, 0xb9c2a15cUL,
     0x017ec639UL, 0x9ca9fe80UL, 0x241599e5UL, 0x36a0360bUL, 0x8e1c516eUL,
     0x866616a7UL, 0x3eda71c2UL, 0x2c6fde2cUL, 0x94d3b949UL, 0x090481f0UL,
     0xb1b8e695UL, 0xa30d497bUL, 0x1bb12e1eUL, 0x43d23e48UL, 0xfb6e592dUL,
     0xe9dbf6c3UL, 0x516791a6UL, 0xccb0a91fUL, 0x740cce7aUL, 0x66b96194UL,
     0xde0506f1UL},
    {0x00000000UL, 0x96300777UL, 0x2c610eeeUL, 0xba510999UL, 0x19c46d07UL,
     0x8ff46a70UL, 0x35a563e9UL, 0xa395649eUL, 0x3288db0eUL, 0xa4b8dc79UL,
     0x1ee9d5e0UL, 0x88d9d297UL, 0x2b4cb609UL, 0xbd7cb17eUL, 0x072db8e7UL,
     0x911dbf90UL, 0x6410b71dUL, 0xf220b06aUL, 0x4871b9f3UL, 0xde41be84UL,
     0x7dd4da1aUL, 0xebe4dd6dUL, 0x51b5d4f4UL, 0xc785d383UL, 0x56986c13UL,
     0xc0a86b64UL, 0x7af962fdUL, 0xecc9658aUL, 0x4f5c0114UL, 0xd96c0663UL,
     0x633d0ffaUL, 0xf50d088dUL, 0xc8206e3bUL, 0x5e10694cUL, 0xe44160d5UL,
     0x727167a2UL, 0xd1e4033cUL, 0x47d4044bUL, 0xfd850dd2UL, 0x6bb50aa5UL,
     0xfaa8b535UL, 0x6c98b242UL, 0xd6c9bbdbUL, 0x40f9bcacUL, 0xe36cd832UL,
     0x755cdf45UL, 0xcf0dd6dcUL, 0x593dd1abUL, 0xac30d926UL, 0x3a00de51UL,
     0x8051d7c8UL, 0x1661d0bfUL, 0xb5f4b421UL, 0x23c4b356UL, 0x9995bacfUL,
     0x0fa5bdb8UL, 0x9eb80228UL, 0x0888055fUL, 0xb2d90cc6UL, 0x24e90bb1UL,
     0x877c6f2fUL, 0x114c6858UL, 0xab1d61c1UL, 0x3d2d66b6UL, 0x9041dc76UL,
     0x0671db01UL, 0xbc20d298UL, 0x2a10d5efUL, 0x8985b171UL, 0x1fb5b606UL,
     0xa5e4bf9fUL, 0x33d4b8e8UL, 0xa2c90778UL, 0x34f9000fUL, 0x8ea80996UL,
     0x18980ee1UL, 0xbb0d6a7fUL, 0x2d3d6d08UL, 0x976c6491UL, 0x015c63e6UL,
     0xf4516b6bUL, 0x62616c1cUL, 0xd8306585UL, 0x4e0062f2UL, 0xed95066cUL,
     0x7ba5011bUL, 0xc1f40882UL, 0x57c40ff5UL, 0xc6d9b065UL, 0x50e9b712UL,
     0xeab8be8bUL, 0x7c88b9fcUL, 0xdf1ddd62UL, 0x492dda15UL, 0xf37cd38cUL,
     0x654cd4fbUL, 0x5861b24dUL, 0xce51b53aUL, 0x7400bca3UL, 0xe230bbd4UL,
     0x41a5df4aUL, 0xd795d83dUL, 0x6dc4d1a4UL, 0xfbf4d6d3UL, 0x6ae96943UL,
     0xfcd96e34UL, 0x468867adUL, 0xd0b860daUL, 0x732d0444UL, 0xe51d0333UL,
     0x5f4c0aaaUL, 0xc97c0dddUL, 0x3c710550UL, 0xaa410227UL, 0x10100bbeUL,
     0x86200cc9UL, 0x25b56857UL, 0xb3856f20UL, 0x09d466b9UL, 0x9fe461ceUL,
     0x0ef9de5eUL, 0x98c9d929UL, 0x2298d0b0UL, 0xb4a8d7c7UL, 0x173db359UL,
     0x810db42eUL, 0x3b5cbdb7UL, 0xad6cbac0UL, 0x2083b8edUL, 0xb6b3bf9aUL,
     0x0ce2b603UL, 0x9ad2b174UL, 0x3947d5eaUL, 0xaf77d29dUL, 0x1526db04UL,
     0x8316dc73UL, 0x120b63e3UL, 0x843b6494UL, 0x3e6a6d0dUL, 0xa85a6a7aUL,
     0x0bcf0ee4UL, 0x9dff0993UL, 0x27ae000aUL, 0xb19e077dUL, 0x44930ff0UL,
     0xd2a30887UL, 0x68f2011eUL, 0xfec20669UL, 0x5d5762f7UL, 0xcb676580UL,
     0x71366c19UL, 0xe7066b6eUL, 0x761bd4feUL, 0xe02bd389UL, 0x5a7ada10UL,
     0xcc4add67UL, 0x6fdfb9f9UL, 0xf9efbe8eUL, 0x43beb717UL, 0xd58eb060UL,
     0xe8a3d6d6UL, 0x7e93d1a1UL, 0xc4c2d838UL, 0x52f2df4fUL, 0xf167bbd1UL,
     0x6757bca6UL, 0xdd06b53fUL, 0x4b36b248UL, 0xda2b0dd8UL, 0x4c1b0aafUL,
     0xf64a0336UL, 0x607a0441UL, 0xc3ef60dfUL, 0x55df67a8UL, 0xef8e6e31UL,
     0x79be6946UL, 0x8cb361cbUL, 0x1a8366bcUL, 0xa0d26f25UL, 0x36e26852UL,
     0x95770cccUL, 0x03470bbbUL, 0xb9160222UL, 0x2f260555UL, 0xbe3bbac5UL,
     0x280bbdb2UL, 0x925ab42bUL, 0x046ab35cUL, 0xa7ffd7c2UL, 0x31cfd0b5UL,
     0x8b9ed92cUL, 0x1daede5bUL, 0xb0c2649bUL, 0x26f263ecUL, 0x9ca36a75UL,
     0x0a936d02UL, 0xa906099cUL, 0x3f360eebUL, 0x85670772UL, 0x13570005UL,
     0x824abf95UL, 0x147ab8e2UL, 0xae2bb17bUL, 0x381bb60cUL, 0x9b8ed292UL,
     0x0dbed5e5UL, 0xb7efdc7cUL, 0x21dfdb0bUL, 0xd4d2d386UL, 0x42e2d4f1UL,
     0xf8b3dd68UL, 0x6e83da1fUL, 0xcd16be81UL, 0x5b26b9f6UL, 0xe177b06fUL,
     0x7747b718UL, 0xe65a0888UL, 0x706a0fffUL, 0xca3b0666UL, 0x5c0b0111UL,
     0xff9e658fUL, 0x69ae62f8UL, 0xd3ff6b61UL, 0x45cf6c16UL, 0x78e20aa0UL,
     0xeed20dd7UL, 0x5483044eUL, 0xc2b30339UL, 0x612667a7UL, 0xf71660d0UL,
     0x4d476949UL, 0xdb776e3eUL, 0x4a6ad1aeUL, 0xdc5ad6d9UL, 0x660bdf40UL,
     0xf03bd837UL, 0x53aebca9UL, 0xc59ebbdeUL, 0x7fcfb247UL, 0xe9ffb530UL,
     0x1cf2bdbdUL, 0x8ac2bacaUL, 0x3093b353UL, 0xa6a3b424UL, 0x0536d0baUL,
     0x9306d7cdUL, 0x2957de54UL, 0xbf67d923UL, 0x2e7a66b3UL, 0xb84a61c4UL,
     0x021b685dUL, 0x942b6f2aUL, 0x37be0bb4UL, 0xa18e0cc3UL, 0x1bdf055aUL,
     0x8def022dUL},
    {0x00000000UL, 0x41311b19UL, 0x82623632UL, 0xc3532d2bUL, 0x04c56c64UL,
     0x45f4777dUL, 0x86a75a56UL, 0xc796414fUL, 0x088ad9c8UL, 0x49bbc2d1UL,
     0x8ae8effaUL, 0xcbd9f4e3UL, 0x0c4fb5acUL, 0x4d7eaeb5UL, 0x8e2d839eUL,
     0xcf1c9887UL, 0x5112c24aUL, 0x1023d953UL, 0xd370f478UL, 0x9241ef61UL,
     0x55d7ae2eUL, 0x14e6b537UL, 0xd7b5981cUL, 0x96848305UL, 0x59981b82UL,
     0x18a9009bUL, 0xdbfa2db0UL, 0x9acb36a9UL, 0x5d5d77e6UL, 0x1c6c6cffUL,
     0xdf3f41d4UL, 0x9e0e5acdUL, 0xa2248495UL, 0xe3159f8cUL, 0x2046b2a7UL,
     0x6177a9beUL, 0xa6e1e8f1UL, 0xe7d0f3e8UL, 0x2483dec3UL, 0x65b2c5daUL,
     0xaaae5d5dUL, 0xeb9f4644UL, 0x28cc6b6fUL, 0x69fd7076UL, 0xae6b3139UL,
     0xef5a2a20UL, 0x2c09070bUL, 0x6d381c12UL, 0xf33646dfUL, 0xb2075dc6UL,
     0x715470edUL, 0x30656bf4UL, 0xf7f32abbUL, 0xb6c231a2UL, 0x75911c89UL,
     0x34a00790UL, 0xfbbc9f17UL, 0xba8d840eUL, 0x79dea925UL, 0x38efb23cUL,
     0xff79f373UL, 0xbe48e86aUL, 0x7d1bc541UL, 0x3c2ade58UL, 0x054f79f0UL,
     0x447e62e9UL, 0x872d4fc2UL, 0xc61c54dbUL, 0x018a1594UL, 0x40bb0e8dUL,
     0x83e823a6UL, 0xc2d938bfUL, 0x0dc5a038UL, 0x4cf4bb21UL, 0x8fa7960aUL,
     0xce968d13UL, 0x0900cc5cUL, 0x4831d745UL, 0x8b62fa6eUL, 0xca53e177UL,
     0x545dbbbaUL, 0x156ca0a3UL, 0xd63f8d88UL, 0x970e9691UL, 0x5098d7deUL,
     0x11a9ccc7UL, 0xd2fae1ecUL, 0x93cbfaf5UL, 0x5cd76272UL, 0x1de6796bUL,
     0xdeb55440UL, 0x9f844f59UL, 0x58120e16UL, 0x1923150fUL, 0xda703824UL,
     0x9b41233dUL, 0xa76bfd65UL, 0xe65ae67cUL, 0x2509cb57UL, 0x6438d04eUL,
     0xa3ae9101UL, 0xe29f8a18UL, 0x21cca733UL, 0x60fdbc2aUL, 0xafe124adUL,
     0xeed03fb4UL, 0x2d83129fUL, 0x6cb20986UL, 0xab2448c9UL, 0xea1553d0UL,
     0x29467efbUL, 0x687765e2UL, 0xf6793f2fUL, 0xb7482436UL, 0x741b091dUL,
     0x352a1204UL, 0xf2bc534bUL, 0xb38d4852UL, 0x70de6579UL, 0x31ef7e60UL,
     0xfef3e6e7UL, 0xbfc2fdfeUL, 0x7c91d0d5UL, 0x3da0cbccUL, 0xfa368a83UL,
     0xbb07919aUL, 0x7854bcb1UL, 0x3965a7a8UL, 0x4b98833bUL, 0x0aa99822UL,
     0xc9fab509UL, 0x88cbae10UL, 0x4f5def5fUL, 0x0e6cf446UL, 0xcd3fd96dUL,
     0x8c0ec274UL, 0x43125af3UL, 0x022341eaUL, 0xc1706cc1UL, 0x804177d8UL,
     0x47d73697UL, 0x06e62d8eUL, 0xc5b500a5UL, 0x84841bbcUL, 0x1a8a4171UL,
     0x5bbb5a68UL, 0x98e87743UL, 0xd9d96c5aUL, 0x1e4f2d15UL, 0x5f7e360cUL,
     0x9c2d1b27UL, 0xdd1c003eUL, 0x120098b9UL, 0x533183a0UL, 0x9062ae8bUL,
     0xd153b592UL, 0x16c5f4ddUL, 0x57f4efc4UL, 0x94a7c2efUL, 0xd596d9f6UL,
     0xe9bc07aeUL, 0xa88d1cb7UL, 0x6bde319cUL, 0x2aef2a85UL, 0xed796bcaUL,
     0xac4870d3UL, 0x6f1b5df8UL, 0x2e2a46e1UL, 0xe136de66UL, 0xa007c57fUL,
     0x6354e854UL, 0x2265f34dUL, 0xe5f3b202UL, 0xa4c2a91bUL, 0x67918430UL,
     0x26a09f29UL, 0xb8aec5e4UL, 0xf99fdefdUL, 0x3accf3d6UL, 0x7bfde8cfUL,
     0xbc6ba980UL, 0xfd5ab299UL, 0x3e099fb2UL, 0x7f3884abUL, 0xb0241c2cUL,
     0xf1150735UL, 0x32462a1eUL, 0x73773107UL, 0xb4e17048UL, 0xf5d06b51UL,
     0x3683467aUL, 0x77b25d63UL, 0x4ed7facbUL, 0x0fe6e1d2UL, 0xccb5ccf9UL,
     0x8d84d7e0UL, 0x4a1296afUL, 0x0b238db6UL, 0xc870a09dUL, 0x8941bb84UL,
     0x465d2303UL, 0x076c381aUL, 0xc43f1531UL, 0x850e0e28UL, 0x42984f67UL,
     0x03a9547eUL, 0xc0fa7955UL, 0x81cb624cUL, 0x1fc53881UL, 0x5ef42398UL,
     0x9da70eb3UL, 0xdc9615aaUL, 0x1b0054e5UL, 0x5a314ffcUL, 0x996262d7UL,
     0xd85379ceUL, 0x174fe149UL, 0x567efa50UL, 0x952dd77bUL, 0xd41ccc62UL,
     0x138a8d2dUL, 0x52bb9634UL, 0x91e8bb1fUL, 0xd0d9a006UL, 0xecf37e5eUL,
     0xadc26547UL, 0x6e91486cUL, 0x2fa05375UL, 0xe836123aUL, 0xa9070923UL,
     0x6a542408UL, 0x2b653f11UL, 0xe479a796UL, 0xa548bc8fUL, 0x661b91a4UL,
     0x272a8abdUL, 0xe0bccbf2UL, 0xa18dd0ebUL, 0x62defdc0UL, 0x23efe6d9UL,
     0xbde1bc14UL, 0xfcd0a70dUL, 0x3f838a26UL, 0x7eb2913fUL, 0xb924d070UL,
     0xf815cb69UL, 0x3b46e642UL, 0x7a77fd5bUL, 0xb56b65dcUL, 0xf45a7ec5UL,
     0x370953eeUL, 0x763848f7UL, 0xb1ae09b8UL, 0xf09f12a1UL, 0x33cc3f8aUL,
     0x72fd2493UL},
    {0x00000000UL, 0x376ac201UL, 0x6ed48403UL, 0x59be4602UL, 0xdca80907UL,
     0xebc2cb06UL, 0xb27c8d04UL, 0x85164f05UL, 0xb851130eUL, 0x8f3bd10fUL,
     0xd685970dUL, 0xe1ef550cUL, 0x64f91a09UL, 0x5393d808UL, 0x0a2d9e0aUL,
     0x3d475c0bUL, 0x70a3261cUL, 0x47c9e41dUL, 0x1e77a21fUL, 0x291d601eUL,
     0xac0b2f1bUL, 0x9b61ed1aUL, 0xc2dfab18UL, 0xf5b56919UL, 0xc8f23512UL,
     0xff98f713UL, 0xa626b111UL, 0x914c7310UL, 0x145a3c15UL, 0x2330fe14UL,
     0x7a8eb816UL, 0x4de47a17UL, 0xe0464d38UL, 0xd72c8f39UL, 0x8e92c93bUL,
     0xb9f80b3aUL, 0x3cee443fUL, 0x0b84863eUL, 0x523ac03cUL, 0x6550023dUL,
     0x58175e36UL, 0x6f7d9c37UL, 0x36c3da35UL, 0x01a91834UL, 0x84bf5731UL,
     0xb3d59530UL, 0xea6bd332UL, 0xdd011133UL, 0x90e56b24UL, 0xa78fa925UL,
     0xfe31ef27UL, 0xc95b2d26UL, 0x4c4d6223UL, 0x7b27a022UL, 0x2299e620UL,
     0x15f32421UL, 0x28b4782aUL, 0x1fdeba2bUL, 0x4660fc29UL, 0x710a3e28UL,
     0xf41c712dUL, 0xc376b32cUL, 0x9ac8f52eUL, 0xada2372fUL, 0xc08d9a70UL,
     0xf7e75871UL, 0xae591e73UL, 0x9933dc72UL, 0x1c259377UL, 0x2b4f5176UL,
     0x72f11774UL, 0x459bd575UL, 0x78dc897eUL, 0x4fb64b7fUL, 0x16080d7dUL,
     0x2162cf7cUL, 0xa4748079UL, 0x931e4278UL, 0xcaa0047aUL, 0xfdcac67bUL,
     0xb02ebc6cUL, 0x87447e6dUL, 0xdefa386fUL, 0xe990fa6eUL, 0x6c86b56bUL,
     0x5bec776aUL, 0x02523168UL, 0x3538f369UL, 0x087faf62UL, 0x3f156d63UL,
     0x66ab2b61UL, 0x51c1e960UL, 0xd4d7a665UL, 0xe3bd6464UL, 0xba032266UL,
     0x8d69e067UL, 0x20cbd748UL, 0x17a11549UL, 0x4e1f534bUL, 0x7975914aUL,
     0xfc63de4fUL, 0xcb091c4eUL, 0x92b75a4cUL, 0xa5dd984dUL, 0x989ac446UL,
     0xaff00647UL, 0xf64e4045UL, 0xc1248244UL, 0x4432cd41UL, 0x73580f40UL,
     0x2ae64942UL, 0x1d8c8b43UL, 0x5068f154UL, 0x67023355UL, 0x3ebc7557UL,
     0x09d6b756UL, 0x8cc0f853UL, 0xbbaa3a52UL, 0xe2147c50UL, 0xd57ebe51UL,
     0xe839e25aUL, 0xdf53205bUL, 0x86ed6659UL, 0xb187a458UL, 0x3491eb5dUL,
     0x03fb295cUL, 0x5a456f5eUL, 0x6d2fad5fUL, 0x801b35e1UL, 0xb771f7e0UL,
     0xeecfb1e2UL, 0xd9a573e3UL, 0x5cb33ce6UL, 0x6bd9fee7UL, 0x3267b8e5UL,
     0x050d7ae4UL, 0x384a26efUL, 0x0f20e4eeUL, 0x569ea2ecUL, 0x61f460edUL,
     0xe4e22fe8UL, 0xd388ede9UL, 0x8a36abebUL, 0xbd5c69eaUL, 0xf0b813fdUL,
     0xc7d2d1fcUL, 0x9e6c97feUL, 0xa90655ffUL, 0x2c101afaUL, 0x1b7ad8fbUL,
     0x42c49ef9UL, 0x75ae5cf8UL, 0x48e900f3UL, 0x7f83c2f2UL, 0x263d84f0UL,
     0x115746f1UL, 0x944109f4UL, 0xa32bcbf5UL, 0xfa958df7UL, 0xcdff4ff6UL,
     0x605d78d9UL, 0x5737bad8UL, 0x0e89fcdaUL, 0x39e33edbUL, 0xbcf571deUL,
     0x8b9fb3dfUL, 0xd221f5ddUL, 0xe54b37dcUL, 0xd80c6bd7UL, 0xef66a9d6UL,
     0xb6d8efd4UL, 0x81b22dd5UL, 0x04a462d0UL, 0x33cea0d1UL, 0x6a70e6d3UL,
     0x5d1a24d2UL, 0x10fe5ec5UL, 0x27949cc4UL, 0x7e2adac6UL, 0x494018c7UL,
     0xcc5657c2UL, 0xfb3c95c3UL, 0xa282d3c1UL, 0x95e811c0UL, 0xa8af4dcbUL,
     0x9fc58fcaUL, 0xc67bc9c8UL, 0xf1110bc9UL, 0x740744ccUL, 0x436d86cdUL,
     0x1ad3c0cfUL, 0x2db902ceUL, 0x4096af91UL, 0x77fc6d90UL, 0x2e422b92UL,
     0x1928e993UL, 0x9c3ea696UL, 0xab546497UL, 0xf2ea2295UL, 0xc580e094UL,
     0xf8c7bc9fUL, 0xcfad7e9eUL, 0x9613389cUL, 0xa179fa9dUL, 0x246fb598UL,
     0x13057799UL, 0x4abb319bUL, 0x7dd1f39aUL, 0x3035898dUL, 0x075f4b8cUL,
     0x5ee10d8eUL, 0x698bcf8fUL, 0xec9d808aUL, 0xdbf7428bUL, 0x82490489UL,
     0xb523c688UL, 0x88649a83UL, 0xbf0e5882UL, 0xe6b01e80UL, 0xd1dadc81UL,
     0x54cc9384UL, 0x63a65185UL, 0x3a181787UL, 0x0d72d586UL, 0xa0d0e2a9UL,
     0x97ba20a8UL, 0xce0466aaUL, 0xf96ea4abUL, 0x7c78ebaeUL, 0x4b1229afUL,
     0x12ac6fadUL, 0x25c6adacUL, 0x1881f1a7UL, 0x2feb33a6UL, 0x765575a4UL,
     0x413fb7a5UL, 0xc429f8a0UL, 0xf3433aa1UL, 0xaafd7ca3UL, 0x9d97bea2UL,
     0xd073c4b5UL, 0xe71906b4UL, 0xbea740b6UL, 0x89cd82b7UL, 0x0cdbcdb2UL,
     0x3bb10fb3UL, 0x620f49b1UL, 0x55658bb0UL, 0x6822d7bbUL, 0x5f4815baUL,
     0x06f653b8UL, 0x319c91b9UL, 0xb48adebcUL, 0x83e01cbdUL, 0xda5e5abfUL,
     0xed3498beUL},
    {0x00000000UL, 0x6567bcb8UL, 0x8bc809aaUL, 0xeeafb512UL, 0x5797628fUL,
     0x32f0de37UL, 0xdc5f6b25UL, 0xb938d79dUL, 0xef28b4c5UL, 0x8a4f087dUL,
     0x64e0bd6fUL, 0x018701d7UL, 0xb8bfd64aUL, 0xddd86af2UL, 0x3377dfe0UL,
     0x56106358UL, 0x9f571950UL, 0xfa30a5e8UL, 0x149f10faUL, 0x71f8ac42UL,
     0xc8c07bdfUL, 0xada7c767UL, 0x43087275UL, 0x266fcecdUL, 0x707fad95UL,
     0x1518112dUL, 0xfbb7a43fUL, 0x9ed01887UL, 0x27e8cf1aUL, 0x428f73a2UL,
     0xac20c6b0UL, 0xc9477a08UL, 0x3eaf32a0UL, 0x5bc88e18UL, 0xb5673b0aUL,
     0xd00087b2UL, 0x6938502fUL, 0x0c5fec97UL, 0xe2f05985UL, 0x8797e53dUL,
     0xd1878665UL, 0xb4e03addUL, 0x5a4f8fcfUL, 0x3f283377UL, 0x8610e4eaUL,
     0xe3775852UL, 0x0dd8ed40UL, 0x68bf51f8UL, 0xa1f82bf0UL, 0xc49f9748UL,
     0x2a30225aUL, 0x4f579ee2UL, 0xf66f497fUL, 0x9308f5c7UL, 0x7da740d5UL,
     0x18c0fc6dUL, 0x4ed09f35UL, 0x2bb7238dUL, 0xc518969fUL, 0xa07f2a27UL,
     0x1947fdbaUL, 0x7c204102UL, 0x928ff410UL, 0xf7e848a8UL, 0x3d58149bUL,
     0x583fa823UL, 0xb6901d31UL, 0xd3f7a189UL, 0x6acf7614UL, 0x0fa8caacUL,
     0xe1077fbeUL, 0x8460c306UL, 0xd270a05eUL, 0xb7171ce6UL, 0x59b8a9f4UL,
     0x3cdf154cUL, 0x85e7c2d1UL, 0xe0807e69UL, 0x0e2fcb7bUL, 0x6b4877c3UL,
     0xa20f0dcbUL, 0xc768b173UL, 0x29c70461UL, 0x4ca0b8d9UL, 0xf5986f44UL,
     0x90ffd3fcUL, 0x7e5066eeUL, 0x1b37da56UL, 0x4d27b90eUL, 0x284005b6UL,
     0xc6efb0a4UL, 0xa3880c1cUL, 0x1ab0db81UL, 0x7fd76739UL, 0x9178d22bUL,
     0xf41f6e93UL, 0x03f7263bUL, 0x66909a83UL, 0x883f2f91UL, 0xed589329UL,
     0x546044b4UL, 0x3107f80cUL, 0xdfa84d1eUL, 0xbacff1a6UL, 0xecdf92feUL,
     0x89b82e46UL, 0x67179b54UL, 0x027027ecUL, 0xbb48f071UL, 0xde2f4cc9UL,
     0x3080f9dbUL, 0x55e74563UL, 0x9ca03f6bUL, 0xf9c783d3UL, 0x176836c1UL,
     0x720f8a79UL, 0xcb375de4UL, 0xae50e15cUL, 0x40ff544eUL, 0x2598e8f6UL,
     0x73888baeUL, 0x16ef3716UL, 0xf8408204UL, 0x9d273ebcUL, 0x241fe921UL,
     0x41785599UL, 0xafd7e08bUL, 0xcab05c33UL, 0x3bb659edUL, 0x5ed1e555UL,
     0xb07e5047UL, 0xd519ecffUL, 0x6c213b62UL, 0x094687daUL, 0xe7e932c8UL,
     0x828e8e70UL, 0xd49eed28UL, 0xb1f95190UL, 0x5f56e482UL, 0x3a31583aUL,
     0x83098fa7UL, 0xe66e331fUL, 0x08c1860dUL, 0x6da63ab5UL, 0xa4e140bdUL,
     0xc186fc05UL, 0x2f294917UL, 0x4a4ef5afUL, 0xf3762232UL, 0x96119e8aUL,
     0x78be2b98UL, 0x1dd99720UL, 0x4bc9f478UL, 0x2eae48c0UL, 0xc001fdd2UL,
     0xa566416aUL, 0x1c5e96f7UL, 0x79392a4fUL, 0x97969f5dUL, 0xf2f123e5UL,
     0x05196b4dUL, 0x607ed7f5UL, 0x8ed162e7UL, 0xebb6de5fUL, 0x528e09c2UL,
     0x37e9b57aUL, 0xd9460068UL, 0xbc21bcd0UL, 0xea31df88UL, 0x8f566330UL,
     0x61f9d622UL, 0x049e6a9aUL, 0xbda6bd07UL, 0xd8c101bfUL, 0x366eb4adUL,
     0x53090815UL, 0x9a4e721dUL, 0xff29cea5UL, 0x11867bb7UL, 0x74e1c70fUL,
     0xcdd91092UL, 0xa8beac2aUL, 0x46111938UL, 0x2376a580UL, 0x7566c6d8UL,
     0x10017a60UL, 0xfeaecf72UL, 0x9bc973caUL, 0x22f1a457UL, 0x479618efUL,
     0xa939adfdUL, 0xcc5e1145UL, 0x06ee4d76UL, 0x6389f1ceUL, 0x8d2644dcUL,
     0xe841f864UL, 0x51792ff9UL, 0x341e9341UL, 0xdab12653UL, 0xbfd69aebUL,
     0xe9c6f9b3UL, 0x8ca1450bUL, 0x620ef019UL, 0x07694ca1UL, 0xbe519b3cUL,
     0xdb362784UL, 0x35999296UL, 0x50fe2e2eUL, 0x99b95426UL, 0xfcdee89eUL,
     0x12715d8cUL, 0x7716e134UL, 0xce2e36a9UL, 0xab498a11UL, 0x45e63f03UL,
     0x208183bbUL, 0x7691e0e3UL, 0x13f65c5bUL, 0xfd59e949UL, 0x983e55f1UL,
     0x2106826cUL, 0x44613ed4UL, 0xaace8bc6UL, 0xcfa9377eUL, 0x38417fd6UL,
     0x5d26c36eUL, 0xb389767cUL, 0xd6eecac4UL, 0x6fd61d59UL, 0x0ab1a1e1UL,
     0xe41e14f3UL, 0x8179a84bUL, 0xd769cb13UL, 0xb20e77abUL, 0x5ca1c2b9UL,
     0x39c67e01UL, 0x80fea99cUL, 0xe5991524UL, 0x0b36a036UL, 0x6e511c8eUL,
     0xa7166686UL, 0xc271da3eUL, 0x2cde6f2cUL, 0x49b9d394UL, 0xf0810409UL,
     0x95e6b8b1UL, 0x7b490da3UL, 0x1e2eb11bUL, 0x483ed243UL, 0x2d596efbUL,
     0xc3f6dbe9UL, 0xa6916751UL, 0x1fa9b0ccUL, 0x7ace0c74UL, 0x9461b966UL,
     0xf10605deUL
#endif
    }};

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
/* zutil.c -- target dependent utility functions for the compression library
 * Copyright (C) 1995-2017 Jean-loup Gailly
 * For conditions of distribution and use, see copyright notice in zlib.h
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
/* inftrees.c -- generate Huffman trees for efficient decoding
 * Copyright (C) 1995-2023 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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
/* inffast.c -- fast decoding
 * Copyright (C) 1995-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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
/* inflate.c -- zlib decompression
 * Copyright (C) 1995-2012 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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


static const code lenfix[512] = {
    {96, 7, 0},   {0, 8, 80},   {0, 8, 16},   {20, 8, 115}, {18, 7, 31},
    {0, 8, 112},  {0, 8, 48},   {0, 9, 192},  {16, 7, 10},  {0, 8, 96},
    {0, 8, 32},   {0, 9, 160},  {0, 8, 0},    {0, 8, 128},  {0, 8, 64},
    {0, 9, 224},  {16, 7, 6},   {0, 8, 88},   {0, 8, 24},   {0, 9, 144},
    {19, 7, 59},  {0, 8, 120},  {0, 8, 56},   {0, 9, 208},  {17, 7, 17},
    {0, 8, 104},  {0, 8, 40},   {0, 9, 176},  {0, 8, 8},    {0, 8, 136},
    {0, 8, 72},   {0, 9, 240},  {16, 7, 4},   {0, 8, 84},   {0, 8, 20},
    {21, 8, 227}, {19, 7, 43},  {0, 8, 116},  {0, 8, 52},   {0, 9, 200},
    {17, 7, 13},  {0, 8, 100},  {0, 8, 36},   {0, 9, 168},  {0, 8, 4},
    {0, 8, 132},  {0, 8, 68},   {0, 9, 232},  {16, 7, 8},   {0, 8, 92},
    {0, 8, 28},   {0, 9, 152},  {20, 7, 83},  {0, 8, 124},  {0, 8, 60},
    {0, 9, 216},  {18, 7, 23},  {0, 8, 108},  {0, 8, 44},   {0, 9, 184},
    {0, 8, 12},   {0, 8, 140},  {0, 8, 76},   {0, 9, 248},  {16, 7, 3},
    {0, 8, 82},   {0, 8, 18},   {21, 8, 163}, {19, 7, 35},  {0, 8, 114},
    {0, 8, 50},   {0, 9, 196},  {17, 7, 11},  {0, 8, 98},   {0, 8, 34},
    {0, 9, 164},  {0, 8, 2},    {0, 8, 130},  {0, 8, 66},   {0, 9, 228},
    {16, 7, 7},   {0, 8, 90},   {0, 8, 26},   {0, 9, 148},  {20, 7, 67},
    {0, 8, 122},  {0, 8, 58},   {0, 9, 212},  {18, 7, 19},  {0, 8, 106},
    {0, 8, 42},   {0, 9, 180},  {0, 8, 10},   {0, 8, 138},  {0, 8, 74},
    {0, 9, 244},  {16, 7, 5},   {0, 8, 86},   {0, 8, 22},   {64, 8, 0},
    {19, 7, 51},  {0, 8, 118},  {0, 8, 54},   {0, 9, 204},  {17, 7, 15},
    {0, 8, 102},  {0, 8, 38},   {0, 9, 172},  {0, 8, 6},    {0, 8, 134},
    {0, 8, 70},   {0, 9, 236},  {16, 7, 9},   {0, 8, 94},   {0, 8, 30},
    {0, 9, 156},  {20, 7, 99},  {0, 8, 126},  {0, 8, 62},   {0, 9, 220},
    {18, 7, 27},  {0, 8, 110},  {0, 8, 46},   {0, 9, 188},  {0, 8, 14},
    {0, 8, 142},  {0, 8, 78},   {0, 9, 252},  {96, 7, 0},   {0, 8, 81},
    {0, 8, 17},   {21, 8, 131}, {18, 7, 31},  {0, 8, 113},  {0, 8, 49},
    {0, 9, 194},  {16, 7, 10},  {0, 8, 97},   {0, 8, 33},   {0, 9, 162},
    {0, 8, 1},    {0, 8, 129},  {0, 8, 65},   {0, 9, 226},  {16, 7, 6},
    {0, 8, 89},   {0, 8, 25},   {0, 9, 146},  {19, 7, 59},  {0, 8, 121},
    {0, 8, 57},   {0, 9, 210},  {17, 7, 17},  {0, 8, 105},  {0, 8, 41},
    {0, 9, 178},  {0, 8, 9},    {0, 8, 137},  {0, 8, 73},   {0, 9, 242},
    {16, 7, 4},   {0, 8, 85},   {0, 8, 21},   {16, 8, 258}, {19, 7, 43},
    {0, 8, 117},  {0, 8, 53},   {0, 9, 202},  {17, 7, 13},  {0, 8, 101},
    {0, 8, 37},   {0, 9, 170},  {0, 8, 5},    {0, 8, 133},  {0, 8, 69},
    {0, 9, 234},  {16, 7, 8},   {0, 8, 93},   {0, 8, 29},   {0, 9, 154},
    {20, 7, 83},  {0, 8, 125},  {0, 8, 61},   {0, 9, 218},  {18, 7, 23},
    {0, 8, 109},  {0, 8, 45},   {0, 9, 186},  {0, 8, 13},   {0, 8, 141},
    {0, 8, 77},   {0, 9, 250},  {16, 7, 3},   {0, 8, 83},   {0, 8, 19},
    {21, 8, 195}, {19, 7, 35},  {0, 8, 115},  {0, 8, 51},   {0, 9, 198},
    {17, 7, 11},  {0, 8, 99},   {0, 8, 35},   {0, 9, 166},  {0, 8, 3},
    {0, 8, 131},  {0, 8, 67},   {0, 9, 230},  {16, 7, 7},   {0, 8, 91},
    {0, 8, 27},   {0, 9, 150},  {20, 7, 67},  {0, 8, 123},  {0, 8, 59},
    {0, 9, 214},  {18, 7, 19},  {0, 8, 107},  {0, 8, 43},   {0, 9, 182},
    {0, 8, 11},   {0, 8, 139},  {0, 8, 75},   {0, 9, 246},  {16, 7, 5},
    {0, 8, 87},   {0, 8, 23},   {64, 8, 0},   {19, 7, 51},  {0, 8, 119},
    {0, 8, 55},   {0, 9, 206},  {17, 7, 15},  {0, 8, 103},  {0, 8, 39},
    {0, 9, 174},  {0, 8, 7},    {0, 8, 135},  {0, 8, 71},   {0, 9, 238},
    {16, 7, 9},   {0, 8, 95},   {0, 8, 31},   {0, 9, 158},  {20, 7, 99},
    {0, 8, 127},  {0, 8, 63},   {0, 9, 222},  {18, 7, 27},  {0, 8, 111},
    {0, 8, 47},   {0, 9, 190},  {0, 8, 15},   {0, 8, 143},  {0, 8, 79},
    {0, 9, 254},  {96, 7, 0},   {0, 8, 80},   {0, 8, 16},   {20, 8, 115},
    {18, 7, 31},  {0, 8, 112},  {0, 8, 48},   {0, 9, 193},  {16, 7, 10},
    {0, 8, 96},   {0, 8, 32},   {0, 9, 161},  {0, 8, 0},    {0, 8, 128},
    {0, 8, 64},   {0, 9, 225},  {16, 7, 6},   {0, 8, 88},   {0, 8, 24},
    {0, 9, 145},  {19, 7, 59},  {0, 8, 120},  {0, 8, 56},   {0, 9, 209},
    {17, 7, 17},  {0, 8, 104},  {0, 8, 40},   {0, 9, 177},  {0, 8, 8},
    {0, 8, 136},  {0, 8, 72},   {0, 9, 241},  {16, 7, 4},   {0, 8, 84},
    {0, 8, 20},   {21, 8, 227}, {19, 7, 43},  {0, 8, 116},  {0, 8, 52},
    {0, 9, 201},  {17, 7, 13},  {0, 8, 100},  {0, 8, 36},   {0, 9, 169},
    {0, 8, 4},    {0, 8, 132},  {0, 8, 68},   {0, 9, 233},  {16, 7, 8},
    {0, 8, 92},   {0, 8, 28},   {0, 9, 153},  {20, 7, 83},  {0, 8, 124},
    {0, 8, 60},   {0, 9, 217},  {18, 7, 23},  {0, 8, 108},  {0, 8, 44},
    {0, 9, 185},  {0, 8, 12},   {0, 8, 140},  {0, 8, 76},   {0, 9, 249},
    {16, 7, 3},   {0, 8, 82},   {0, 8, 18},   {21, 8, 163}, {19, 7, 35},
    {0, 8, 114},  {0, 8, 50},   {0, 9, 197},  {17, 7, 11},  {0, 8, 98},
    {0, 8, 34},   {0, 9, 165},  {0, 8, 2},    {0, 8, 130},  {0, 8, 66},
    {0, 9, 229},  {16, 7, 7},   {0, 8, 90},   {0, 8, 26},   {0, 9, 149},
    {20, 7, 67},  {0, 8, 122},  {0, 8, 58},   {0, 9, 213},  {18, 7, 19},
    {0, 8, 106},  {0, 8, 42},   {0, 9, 181},  {0, 8, 10},   {0, 8, 138},
    {0, 8, 74},   {0, 9, 245},  {16, 7, 5},   {0, 8, 86},   {0, 8, 22},
    {64, 8, 0},   {19, 7, 51},  {0, 8, 118},  {0, 8, 54},   {0, 9, 205},
    {17, 7, 15},  {0, 8, 102},  {0, 8, 38},   {0, 9, 173},  {0, 8, 6},
    {0, 8, 134},  {0, 8, 70},   {0, 9, 237},  {16, 7, 9},   {0, 8, 94},
    {0, 8, 30},   {0, 9, 157},  {20, 7, 99},  {0, 8, 126},  {0, 8, 62},
    {0, 9, 221},  {18, 7, 27},  {0, 8, 110},  {0, 8, 46},   {0, 9, 189},
    {0, 8, 14},   {0, 8, 142},  {0, 8, 78},   {0, 9, 253},  {96, 7, 0},
    {0, 8, 81},   {0, 8, 17},   {21, 8, 131}, {18, 7, 31},  {0, 8, 113},
    {0, 8, 49},   {0, 9, 195},  {16, 7, 10},  {0, 8, 97},   {0, 8, 33},
    {0, 9, 163},  {0, 8, 1},    {0, 8, 129},  {0, 8, 65},   {0, 9, 227},
    {16, 7, 6},   {0, 8, 89},   {0, 8, 25},   {0, 9, 147},  {19, 7, 59},
    {0, 8, 121},  {0, 8, 57},   {0, 9, 211},  {17, 7, 17},  {0, 8, 105},
    {0, 8, 41},   {0, 9, 179},  {0, 8, 9},    {0, 8, 137},  {0, 8, 73},
    {0, 9, 243},  {16, 7, 4},   {0, 8, 85},   {0, 8, 21},   {16, 8, 258},
    {19, 7, 43},  {0, 8, 117},  {0, 8, 53},   {0, 9, 203},  {17, 7, 13},
    {0, 8, 101},  {0, 8, 37},   {0, 9, 171},  {0, 8, 5},    {0, 8, 133},
    {0, 8, 69},   {0, 9, 235},  {16, 7, 8},   {0, 8, 93},   {0, 8, 29},
    {0, 9, 155},  {20, 7, 83},  {0, 8, 125},  {0, 8, 61},   {0, 9, 219},
    {18, 7, 23},  {0, 8, 109},  {0, 8, 45},   {0, 9, 187},  {0, 8, 13},
    {0, 8, 141},  {0, 8, 77},   {0, 9, 251},  {16, 7, 3},   {0, 8, 83},
    {0, 8, 19},   {21, 8, 195}, {19, 7, 35},  {0, 8, 115},  {0, 8, 51},
    {0, 9, 199},  {17, 7, 11},  {0, 8, 99},   {0, 8, 35},   {0, 9, 167},
    {0, 8, 3},    {0, 8, 131},  {0, 8, 67},   {0, 9, 231},  {16, 7, 7},
    {0, 8, 91},   {0, 8, 27},   {0, 9, 151},  {20, 7, 67},  {0, 8, 123},
    {0, 8, 59},   {0, 9, 215},  {18, 7, 19},  {0, 8, 107},  {0, 8, 43},
    {0, 9, 183},  {0, 8, 11},   {0, 8, 139},  {0, 8, 75},   {0, 9, 247},
    {16, 7, 5},   {0, 8, 87},   {0, 8, 23},   {64, 8, 0},   {19, 7, 51},
    {0, 8, 119},  {0, 8, 55},   {0, 9, 207},  {17, 7, 15},  {0, 8, 103},
    {0, 8, 39},   {0, 9, 175},  {0, 8, 7},    {0, 8, 135},  {0, 8, 71},
    {0, 9, 239},  {16, 7, 9},   {0, 8, 95},   {0, 8, 31},   {0, 9, 159},
    {20, 7, 99},  {0, 8, 127},  {0, 8, 63},   {0, 9, 223},  {18, 7, 27},
    {0, 8, 111},  {0, 8, 47},   {0, 9, 191},  {0, 8, 15},   {0, 8, 143},
    {0, 8, 79},   {0, 9, 255}};

static const code distfix[32] = {
    {16, 5, 1},    {23, 5, 257},  {19, 5, 17},    {27, 5, 4097},  {17, 5, 5},
    {25, 5, 1025}, {21, 5, 65},   {29, 5, 16385}, {16, 5, 3},     {24, 5, 513},
    {20, 5, 33},   {28, 5, 8193}, {18, 5, 9},     {26, 5, 2049},  {22, 5, 129},
    {64, 5, 0},    {16, 5, 2},    {23, 5, 385},   {19, 5, 25},    {27, 5, 6145},
    {17, 5, 7},    {25, 5, 1537}, {21, 5, 97},    {29, 5, 24577}, {16, 5, 4},
    {24, 5, 769},  {20, 5, 49},   {28, 5, 12289}, {18, 5, 13},    {26, 5, 3073},
    {22, 5, 193},  {64, 5, 0}};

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
/* uncompr.c -- decompress a memory buffer
 * Copyright (C) 1995-2003, 2010, 2014, 2016 Jean-loup Gailly, Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#define ZLIB_INTERNAL

static int uncompress2(Bytef *dest, uLongf *destLen, const Bytef *source,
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

int ZEXPORT uncompress(Bytef *dest, uLongf *destLen, const Bytef *source,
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
/* gzguts.h -- zlib internal header definitions for gz* operations
 * Copyright (C) 2004-2019 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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
/* gzread.c -- zlib functions for reading gzip files
 * Copyright (C) 2004-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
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
    if (gz_load(state, state->in + strm->avail_in, state->size - strm->avail_in,
                &got) == -1) {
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
      gz_error(state, Z_STREAM_ERROR, "internal error: inflate stream corrupt");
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
      if (gz_load(state, state->out, state->size << 1U, &state->x.have) == -1) {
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
/* gzclose.c -- zlib gzclose() function
 * Copyright (C) 2004, 2010 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */




int ZEXPORT gzclose(gzFile file) {
  return gzclose_r(file);
}

/* End gzclose.c */
