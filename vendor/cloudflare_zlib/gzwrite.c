// vendor compression/C code — rewrite would break hot paths / ABI
#include "gzguts.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"
#include <stdlib.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#ifndef write
#define write _write
#endif
#ifndef close
#define close _close
#endif
#else
#include <unistd.h>
#endif

local int gz_init(gz_statep /*state*/);
local int gz_comp(gz_statep /*state*/, int /*flush*/);
local int gz_zero(gz_statep /*state*/, z_off64_t);

static int gz_init(gz_statep state) {
  int ret = 0;
  z_streamp strm = &state->strm;

  state->in = (unsigned char *)malloc(state->want << 1U);
  if (state->in == 0) {
    gz_error(state, Z_MEM_ERROR, "out of memory");
    return -1;
  }

  if (!state->direct) {

    state->out = (unsigned char *)malloc(state->want);
    if (state->out == 0) {
      free(state->in);
      gz_error(state, Z_MEM_ERROR, "out of memory");
      return -1;
    }

    strm->zalloc = Z_NULL;
    strm->zfree = Z_NULL;
    strm->opaque = Z_NULL;
    ret = deflateInit2(strm, state->level, Z_DEFLATED, MAX_WBITS + 16,
                       DEF_MEM_LEVEL, state->strategy);
    if (ret != Z_OK) {
      free(state->out);
      free(state->in);
      gz_error(state, Z_MEM_ERROR, "out of memory");
      return -1;
    }
    strm->next_in = 0;
  }

  state->size = state->want;

  if (!state->direct) {
    strm->avail_out = state->size;
    strm->next_out = state->out;
    state->x.next = strm->next_out;
  }
  return 0;
}

static int gz_comp(gz_statep state, int flush) {
  int ret = 0;
  z_ssize_t got = 0;
  unsigned have = 0;
  char errbuf[128];
  z_streamp strm = &state->strm;

  if (state->size == 0 && gz_init(state) == -1) {
    return -1;
  }

  if (state->direct) {
    while (strm->avail_in) {
      got = write(state->fd, strm->next_in, strm->avail_in);
      if (got < 0) {
        gz_error(state, Z_ERRNO, zstrerror(errbuf));
        return -1;
      }
      strm->avail_in -= got;
      strm->next_in += got;
    }
    return 0;
  }

  if (state->reset) {

    if (strm->avail_in == 0) {
      return 0;
    }
    deflateReset(strm);
    state->reset = 0;
  }

  ret = Z_OK;
  do {

    if (strm->avail_out == 0 ||
        (flush != Z_NO_FLUSH && (flush != Z_FINISH || ret == Z_STREAM_END))) {
      while (strm->next_out > state->x.next) {
        got = write(state->fd, state->x.next, strm->next_out - state->x.next);
        if (got < 0) {
          gz_error(state, Z_ERRNO, zstrerror(errbuf));
          return -1;
        }
        state->x.next += got;
      }
      if (strm->avail_out == 0) {
        strm->avail_out = state->size;
        strm->next_out = state->out;
        state->x.next = state->out;
      }
    }

    have = strm->avail_out;
    ret = deflate(strm, flush);
    if (ret == Z_STREAM_ERROR) {
      gz_error(state, Z_STREAM_ERROR, "internal error: deflate stream corrupt");
      return -1;
    }
    have -= strm->avail_out;
  } while (have);

  if (flush == Z_FINISH) {
    state->reset = 1;
  }

  return 0;
}

static int gz_zero(gz_statep state, z_off64_t len) {
  int first = 0;
  unsigned length = 0;
  z_streamp strm = &state->strm;

  if (strm->avail_in && gz_comp(state, Z_NO_FLUSH) == -1) {
    return -1;
  }

  first = 1;
  while (len) {
    length = GT_OFF(state->size) || (z_off64_t)state->size > len ? (unsigned)len
                                                                 : state->size;
    if (first) {
      zmemzero(state->in, length);
      first = 0;
    }
    strm->avail_in = length;
    strm->next_in = state->in;
    state->x.pos += length;
    if (gz_comp(state, Z_NO_FLUSH) == -1) {
      return -1;
    }
    len -= length;
  }
  return 0;
}

int ZEXPORT gzwrite(gzFile file, voidpc buf, unsigned len) {
  unsigned put = len;
  gz_statep state = 0;
  z_streamp strm = 0;

  if (file == 0) {
    return 0;
  }
  state = (gz_statep)file;
  strm = &state->strm;

  if (state->mode != GZ_WRITE || state->err != Z_OK) {
    return 0;
  }

  if ((int)len < 0) {
    gz_error(state, Z_DATA_ERROR, "requested length does not fit in int");
    return 0;
  }

  if (len == 0) {
    return 0;
  }

  if (state->size == 0 && gz_init(state) == -1) {
    return 0;
  }

  if (state->seek) {
    state->seek = 0;
    if (gz_zero(state, state->skip) == -1) {
      return 0;
    }
  }

  if (len < state->size) {

    do {
      unsigned have = 0;
      unsigned copy = 0;

      if (strm->avail_in == 0) {
        strm->next_in = state->in;
      } else if (strm->next_in == Z_NULL) {
        gz_error(state, Z_STREAM_ERROR, "invalid input state");
        return 0;
      }
      have = (unsigned)((strm->next_in + strm->avail_in) - state->in);
      copy = state->size - have;
      if (copy > len) {
        copy = len;
      }
      zmemcpy(state->in + have, buf, copy);
      strm->avail_in += copy;
      state->x.pos += copy;
      buf = (const char *)buf + copy;
      len -= copy;
      if (len && gz_comp(state, Z_NO_FLUSH) == -1) {
        return 0;
      }
    } while (len);
  } else {

    if (strm->avail_in && gz_comp(state, Z_NO_FLUSH) == -1) {
      return 0;
    }

    strm->avail_in = len;
    strm->next_in = (z_const Bytef *)buf;
    state->x.pos += len;
    if (gz_comp(state, Z_NO_FLUSH) == -1) {
      return 0;
    }
  }

  return (int)put;
}

int ZEXPORT gzclose_w(gzFile file) {
  int ret = Z_OK;
  gz_statep state = 0;

  if (file == 0) {
    return Z_STREAM_ERROR;
  }
  state = (gz_statep)file;

  if (state->mode != GZ_WRITE) {
    return Z_STREAM_ERROR;
  }

  if (state->seek) {
    state->seek = 0;
    if (gz_zero(state, state->skip) == -1) {
      ret = state->err;
    }
  }

  if (gz_comp(state, Z_FINISH) == -1) {
    ret = state->err;
  }
  if (state->size) {
    if (!state->direct) {
      (void)deflateEnd(&state->strm);
      free(state->out);
    }
    free(state->in);
  }
  gz_error(state, Z_OK, 0);
  free(state->path);
  if (close(state->fd) == -1) {
    ret = Z_ERRNO;
  }
  free(state);
  return ret;
}
