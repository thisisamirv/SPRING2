/* zutil.c -- target dependent utility functions for the compression library
 * Copyright (C) 1995-2017 Jean-loup Gailly
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 * Pruned for SPRING2: keep error strings and modern allocators only.
 */

#include "zutil.h"
#include <stdlib.h>

z_const char *const z_errmsg[10] = {"need dictionary",
                                    "stream end",
                                    "",
                                    "file error",
                                    "stream error",
                                    "data error",
                                    "insufficient memory",
                                    "buffer error",
                                    "incompatible version",
                                    ""};

voidpf ZLIB_INTERNAL zcalloc(voidpf opaque, unsigned items, unsigned size) {
  (void)opaque;
  return sizeof(uInt) > 2 ? (voidpf)malloc((size_t)items * (size_t)size)
                          : (voidpf)calloc((size_t)items, (size_t)size);
}

void ZLIB_INTERNAL zcfree(voidpf opaque, voidpf ptr) {
  (void)opaque;
  free(ptr);
}
