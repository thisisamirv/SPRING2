// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error): vendor compression/C code — rewrite would break hot paths / ABI
/* crc32.c -- compute the CRC-32 of a data stream
 * Copyright (C) 1995-2022 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 * This interleaved implementation of a CRC makes use of pipelined multiple
 * arithmetic-logic units, commonly found in modern CPU cores. It is due to
 * Kadatch and Jenkins (2010). See doc/crc-doc.1.0.pdf in this distribution.
 */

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

  if (len & 4) {
    crc = __crc32w(crc, *(uint32_t *)buf);
    buf += 4;
  }
  if (len & 2) {
    crc = __crc32h(crc, *(uint16_t *)buf);
    buf += 2;
  }
  if (len & 1) {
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
local unsigned long crc32_little(unsigned long, const unsigned char FAR *,
                                 unsigned);
local unsigned long crc32_big(unsigned long, const unsigned char FAR *,
                              unsigned);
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
  z_crc_t c;
  int n, k;
  z_crc_t poly;

  static volatile int first = 1;
  static const unsigned char p[] = {0,  1,  2,  4,  5,  7,  8,
                                    10, 11, 12, 16, 22, 23, 26};

  if (first) {
    first = 0;

    poly = 0;
    for (n = 0; n < (int)(sizeof(p) / sizeof(unsigned char)); n++)
      poly |= (z_crc_t)1 << (31 - p[n]);

    for (n = 0; n < 256; n++) {
      c = (z_crc_t)n;
      for (k = 0; k < 8; k++)
        c = c & 1 ? poly ^ (c >> 1) : c >> 1;
      crc_table[0][n] = c;
    }

#ifdef BYFOUR

    for (n = 0; n < 256; n++) {
      c = crc_table[0][n];
      crc_table[4][n] = ZSWAP32(c);
      for (k = 1; k < 4; k++) {
        c = crc_table[0][c & 0xff] ^ (c >> 8);
        crc_table[k][n] = c;
        crc_table[k + 4][n] = ZSWAP32(c);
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
    if (out == NULL)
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

#define DO1 crc = crc_table[0][((int)crc ^ (*buf++)) & 0xff] ^ (crc >> 8)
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
    } else {
      return crc32_big(crc, buf, len);
}
  }
#endif
  crc = crc ^ 0xffffffffUL;
  while (len >= 8) {
    DO8;
    len -= 8;
  }
  if (len) {
    do {
      DO1;
    } while (--len);
}
  return crc ^ 0xffffffffUL;
}

uLong crc32(uLong crc, const Bytef *buf, uInt len) {
  return crc32_generic(crc, buf, len);
}

#ifdef BYFOUR

#define DOLIT4                                                                 \
  c ^= *buf4++;                                                                \
  c = crc_table[3][c & 0xff] ^ crc_table[2][(c >> 8) & 0xff] ^                 \
      crc_table[1][(c >> 16) & 0xff] ^ crc_table[0][c >> 24]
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
  z_crc_t c = 0;
  const z_crc_t FAR *buf4 = NULL;

  c = (z_crc_t)crc;
  c = ~c;
  while (len && ((z_size_t)buf & 3)) {
    c = crc_table[0][(c ^ *buf++) & 0xff] ^ (c >> 8);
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
      c = crc_table[0][(c ^ *buf++) & 0xff] ^ (c >> 8);
    } while (--len);
}
  c = ~c;
  return (unsigned long)c;
}

#define DOBIG4                                                                 \
  c ^= *buf4++;                                                                \
  c = crc_table[4][c & 0xff] ^ crc_table[5][(c >> 8) & 0xff] ^                 \
      crc_table[6][(c >> 16) & 0xff] ^ crc_table[7][c >> 24]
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
  z_crc_t c = 0;
  const z_crc_t FAR *buf4 = NULL;

  c = ZSWAP32((z_crc_t)crc);
  c = ~c;
  while (len && ((z_size_t)buf & 3)) {
    c = crc_table[4][(c >> 24) ^ *buf++] ^ (c << 8);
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
      c = crc_table[4][(c >> 24) ^ *buf++] ^ (c << 8);
    } while (--len);
}
  c = ~c;
  return (unsigned long)(ZSWAP32(c));
}

#endif

#endif
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
