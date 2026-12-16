// vendor compression/C code — rewrite would break hot paths / ABI
/* uncompr.c -- decompress a memory buffer
 * Copyright (C) 1995-2003, 2010, 2014, 2016 Jean-loup Gailly, Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zconf.h"
#define ZLIB_INTERNAL
#include "zlib.h"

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

  err = inflateInit(&stream);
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
