// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error):
// vendor compression/C code — rewrite would break hot paths / ABI
/* gzread.c -- zlib functions for reading gzip files
 * Copyright (C) 2004-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "gzguts.h"

local int gz_load(gz_statep, unsigned char *, unsigned, unsigned *);
local int gz_avail(gz_statep);
local int gz_look(gz_statep);
local int gz_decomp(gz_statep);
local int gz_fetch(gz_statep);
local int gz_skip(gz_statep, z_off64_t);

static int gz_load(gz_statep state, unsigned char *buf, unsigned len,
                   unsigned *have) {
  z_ssize_t ret = 0;

  *have = 0;
  do {
    ret = read(state->fd, buf + *have, len - *have);
    if (ret <= 0) {
      break;
    }
    *have += ret;
  } while (*have < len);
  if (ret < 0) {
    gz_error(state, Z_ERRNO, zstrerror());
    return -1;
  }
  if (ret == 0) {
    state->eof = 1;
  }
  return 0;
}

static int gz_avail(gz_statep state) {
  unsigned got = 0;
  z_streamp strm = &(state->strm);

  if (state->err != Z_OK && state->err != Z_BUF_ERROR) {
    return -1;
  }
  if (state->eof == 0) {
    if (strm->avail_in) {
      unsigned char *p = state->in;
      unsigned const char *q = strm->next_in;
      unsigned n = strm->avail_in;
      do {
        *p++ = *q++;
      } while (--n);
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
  z_streamp strm = &(state->strm);

  if (state->size == 0) {

    state->in = (unsigned char *)malloc(state->want);
    state->out = (unsigned char *)malloc(state->want << 1);
    if (state->in == NULL || state->out == NULL) {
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
    if (inflateInit2(&(state->strm), 15 + 16) != Z_OK) {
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

  if (strm->avail_in > 1 && strm->next_in[0] == 31 && strm->next_in[1] == 139) {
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
  memcpy(state->x.next, strm->next_in, strm->avail_in);
  state->x.have = strm->avail_in;
  strm->avail_in = 0;
  state->how = COPY;
  state->direct = 1;
  return 0;
}

static int gz_decomp(gz_statep state) {
  int ret = Z_OK;
  unsigned had = 0;
  z_streamp strm = &(state->strm);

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
               strm->msg == NULL ? "compressed data error" : strm->msg);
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
  z_streamp strm = &(state->strm);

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
      if (gz_load(state, state->out, state->size << 1, &(state->x.have)) ==
          -1) {
        return -1;
      }
      state->x.next = state->out;
      return 0;
    case GZIP:
      strm->avail_out = state->size << 1;
      strm->next_out = state->out;
      if (gz_decomp(state) == -1) {
        return -1;
      }
    }
  } while (state->x.have == 0 && (!state->eof || strm->avail_in));
  return 0;
}

static int gz_skip(gz_statep state, z_off64_t len) {
  unsigned n = 0;

  while (len) {

    if (state->x.have) {
      n = GT_OFF(state->x.have) || (z_off64_t)state->x.have > len
              ? (unsigned)len
              : state->x.have;
      state->x.have -= n;
      state->x.next += n;
      state->x.pos += n;
      len -= n;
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
  unsigned got = 0, n = 0;
  gz_statep state = NULL;
  z_streamp strm = NULL;

  if (file == NULL) {
    return -1;
  }
  state = (gz_statep)file;
  strm = &(state->strm);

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
      n = state->x.have > len ? len : state->x.have;
      memcpy(buf, state->x.next, n);
      state->x.next += n;
      state->x.have -= n;
    }

    else if (state->eof && strm->avail_in == 0) {
      state->past = 1;
      break;
    }

    else if (state->how == LOOK || len < (state->size << 1)) {

      if (gz_fetch(state) == -1) {
        return -1;
      }
      continue;

    }

    else if (state->how == COPY) {
      if (gz_load(state, (unsigned char *)buf, len, &n) == -1) {
        return -1;
      }
    }

    else {
      strm->avail_out = len;
      strm->next_out = (unsigned char *)buf;
      if (gz_decomp(state) == -1) {
        return -1;
      }
      n = state->x.have;
      state->x.have = 0;
    }

    len -= n;
    buf = (char *)buf + n;
    got += n;
    state->x.pos += n;
  } while (len);

  return (int)got;
}

int ZEXPORT gzclose_r(gzFile file) {
  int ret = 0, err = 0;
  gz_statep state = NULL;

  if (file == NULL) {
    return Z_STREAM_ERROR;
  }
  state = (gz_statep)file;

  if (state->mode != GZ_READ) {
    return Z_STREAM_ERROR;
  }

  if (state->size) {
    inflateEnd(&(state->strm));
    free(state->out);
    free(state->in);
  }
  err = state->err == Z_BUF_ERROR ? Z_BUF_ERROR : Z_OK;
  gz_error(state, Z_OK, NULL);
  free(state->path);
  ret = close(state->fd);
  free(state);
  return ret ? Z_ERRNO : err;
}
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
