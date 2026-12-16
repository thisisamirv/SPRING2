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

#include "lib_common.h"

#include "common_defs.h"
#include "crc32_tables.h"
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
#include "crc32_impl_arm.h"
#elif defined(ARCH_X86_32) || defined(ARCH_X86_64)
#include "crc32_impl_x86.h"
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
