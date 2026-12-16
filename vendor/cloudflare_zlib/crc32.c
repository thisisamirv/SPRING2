/* crc32.c -- compute the CRC-32 of a data stream
 * Copyright (C) 1995-2022 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 * This interleaved implementation of a CRC makes use of pipelined multiple
 * arithmetic-logic units, commonly found in modern CPU cores. It is due to
 * Kadatch and Jenkins (2010). See doc/crc-doc.1.0.pdf in this distribution.
 */

#include "zconf.h"
#include "zlib.h"
#include <stdint.h>
#ifdef __aarch64__

#include <arm_acle.h>
#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>

uint32_t crc32(uint32_t crc, uint8_t *buf, size_t len) {
  crc = ~crc;

  while (len >= 8) {
    crc = __crc32d(crc, *(uint64_t *)buf);
    len -= 8;
    buf += 8;
  }

  if (len & 4U) {
    crc = __crc32w(crc, *(uint32_t *)buf);
    buf += 4;
  }
  if (len & 2U) {
    crc = __crc32h(crc, *(uint16_t *)buf);
    buf += 2;
  }
  if (len & 1U) {
    crc = __crc32b(crc, *buf);
  }

  return ~crc;
}

#else

#ifdef MAKECRCH
#include <stdio.h>
#ifndef DYNAMIC_CRC_TABLE
#define DYNAMIC_CRC_TABLE
#endif
#endif

#include "zutil.h"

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

#include "crc32.h"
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
