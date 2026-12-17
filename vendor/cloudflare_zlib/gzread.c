// vendor compression/C code — rewrite would break hot paths / ABI
/* gzread.c -- zlib functions for reading gzip files
 * Copyright (C) 2004-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "gzguts.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"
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
local int gz_skip(gz_statep /*state*/, z_off64_t);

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

static int gz_skip(gz_statep state, z_off64_t len) {
  unsigned length = 0;

  while (len) {

    if (state->x.have) {
      length = GT_OFF(state->x.have) || (z_off64_t)state->x.have > len
                   ? (unsigned)len
                   : state->x.have;
      state->x.have -= length;
      state->x.next += length;
      state->x.pos += length;
      len -= length;
    }

    else if (state->eof && state->strm.avail_in == 0) {
      break;

    } else {

      if (gz_fetch(state) == -1) {
        return -1;
      }
    }
  }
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

  if (state->seek) {
    state->seek = 0;
    if (gz_skip(state, state->skip) == -1) {
      return -1;
    }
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
      state->past = 1;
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

int ZEXPORT gzclose_r(gzFile file) {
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
