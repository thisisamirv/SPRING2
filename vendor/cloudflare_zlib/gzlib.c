// vendor compression/C code — rewrite would break hot paths / ABI
#include "gzguts.h"
#include "zconf.h"
#include "zlib.h"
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

enum { GZ_FILE_MODE = 0666 };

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
local gzFile gz_open(const void * /*path*/, int /*fd*/, const char * /*mode*/);

static void gz_reset(gz_statep state) {
  state->x.have = 0;
  if (state->mode == GZ_READ) {
    state->eof = 0;
    state->past = 0;
    state->how = LOOK;
  } else {
    state->reset = 0;
  }
  state->seek = 0;
  gz_error(state, Z_OK, 0);
  state->x.pos = 0;
  state->strm.avail_in = 0;
}

static gzFile gz_open(const void *path, int fd, const char *mode) {
  gz_statep state = 0;
  z_size_t len = 0;
  unsigned oflag = 0;
#ifdef O_CLOEXEC
  int cloexec = 0;
#endif
#ifdef O_EXCL
  int exclusive = 0;
#endif

  if (path == 0 || mode == 0) {
    return 0;
  }

  state = (gz_statep)malloc(sizeof(gz_state));
  if (state == 0) {
    return 0;
  }
  state->size = 0;
  state->want = GZBUFSIZE;
  state->msg = 0;

  state->mode = GZ_NONE;
  state->level = Z_DEFAULT_COMPRESSION;
  state->strategy = Z_DEFAULT_STRATEGY;
  state->direct = 0;
  while (*mode) {
    if (*mode >= '0' && *mode <= '9') {
      state->level = *mode - '0';
    } else {
      switch (*mode) {
      case 'r':
        state->mode = GZ_READ;
        break;
#ifndef NO_GZCOMPRESS
      case 'w':
        state->mode = GZ_WRITE;
        break;
      case 'a':
        state->mode = GZ_APPEND;
        break;
#endif
      case '+':
        free(state);
        return 0;
      case 'b':
        break;
#ifdef O_CLOEXEC
      case 'e':
        cloexec = 1;
        break;
#endif
#ifdef O_EXCL
      case 'x':
        exclusive = 1;
        break;
#endif
      case 'f':
        state->strategy = Z_FILTERED;
        break;
      case 'h':
        state->strategy = Z_HUFFMAN_ONLY;
        break;
      case 'R':
        state->strategy = Z_RLE;
        break;
      case 'F':
        state->strategy = Z_FIXED;
        break;
      case 'T':
        state->direct = 1;
        break;
      default:;
      }
    }
    mode++;
  }

  if (state->mode == GZ_NONE) {
    free(state);
    return 0;
  }

  if (state->mode == GZ_READ) {
    if (state->direct) {
      free(state);
      return 0;
    }
    state->direct = 1;
  }

  len = strlen((const char *)path);
  state->path = (char *)malloc(len + 1);
  if (state->path == 0) {
    free(state);
    return 0;
  }
#if !defined(NO_snprintf) && !defined(NO_vsnprintf)
  (void)snprintf(state->path, len + 1, "%s", (const char *)path);
#else
  strcpy(state->path, path);
#endif

  oflag =
#ifdef O_LARGEFILE
      (unsigned)O_LARGEFILE |
#endif
#ifdef O_BINARY
      (unsigned)O_BINARY |
#endif
#ifdef O_CLOEXEC
      (cloexec ? (unsigned)O_CLOEXEC : 0U) |
#endif
      (state->mode == GZ_READ
           ? (unsigned)O_RDONLY
           : ((unsigned)O_WRONLY | (unsigned)O_CREAT |
#ifdef O_EXCL
              (exclusive ? (unsigned)O_EXCL : 0U) |
#endif
              (state->mode == GZ_WRITE ? (unsigned)O_TRUNC
                                       : (unsigned)O_APPEND)));

  state->fd = fd > -1 ? fd : open((const char *)path, (int)oflag, GZ_FILE_MODE);
  if (state->fd == -1) {
    free(state->path);
    free(state);
    return 0;
  }
  if (state->mode == GZ_APPEND) {
    LSEEK(state->fd, 0, SEEK_END);
    state->mode = GZ_WRITE;
  }

  if (state->mode == GZ_READ) {
    state->start = LSEEK(state->fd, 0, SEEK_CUR);
    if (state->start == -1) {
      state->start = 0;
    }
  }

  gz_reset(state);

  return (gzFile)state;
}

gzFile ZEXPORT gzopen(const char *path, const char *mode) {
  return gz_open(path, -1, mode);
}

gzFile ZEXPORT gzopen64(const char *path, const char *mode) {
  return gz_open(path, -1, mode);
}

z_off64_t ZEXPORT gzoffset64(gzFile file) {
  z_off64_t offset = 0;
  gz_statep state = 0;

  if (file == 0) {
    return -1;
  }
  state = (gz_statep)file;
  if (state->mode != GZ_READ && state->mode != GZ_WRITE) {
    return -1;
  }

  offset = LSEEK(state->fd, 0, SEEK_CUR);
  if (offset == -1) {
    return -1;
  }
  if (state->mode == GZ_READ) {
    offset -= state->strm.avail_in;
  }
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
  if (state->mode != GZ_READ && state->mode != GZ_WRITE) {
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
#if !defined(NO_snprintf) && !defined(NO_vsnprintf)
  (void)snprintf(state->msg, strlen(state->path) + strlen(msg) + 3, "%s%s%s",
                 state->path, ": ", msg);
#else
  strcpy(state->msg, state->path);
  strcat(state->msg, ": ");
  strcat(state->msg, msg);
#endif
}

#ifndef INT_MAX

unsigned ZLIB_INTERNAL gz_intmax(void) {
  unsigned p, q;

  p = 1;
  do {
    q = p;
    p <<= 1U;
    p++;
  } while (p > q);
  return q >> 1U;
}
#endif
