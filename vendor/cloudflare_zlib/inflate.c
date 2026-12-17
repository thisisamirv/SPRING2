// vendor compression/C code — rewrite would break hot paths / ABI
/* inflate.c -- zlib decompression
 * Copyright (C) 1995-2012 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "inflate.h"
#include "inffast.h"
#include "inftrees.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"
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

int ZEXPORT inflateResetKeep(z_streamp strm) {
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
  state->head = Z_NULL;
  state->hold = 0;
  state->bits = 0;
  state->lencode = state->distcode = state->next = state->codes;
  state->sane = 1;
  state->back = -1;
  Tracev((stderr, "inflate: reset\n"));
  return Z_OK;
}

int ZEXPORT inflateReset(z_streamp strm) {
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

int ZEXPORT inflateReset2(z_streamp strm, int windowBits) {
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

  int ZEXPORT inflateInit_(z_streamp strm, const char *version,
                           int stream_size) {
    return inflateInit2_(strm, DEF_WBITS, version, stream_size);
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
#include "inffixed.h"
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
    if (state->head != Z_NULL) {
      state->head->done = -1;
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
    if (state->head != Z_NULL) {
      state->head->text = (int)((bit_buffer >> 8U) & 1U);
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
    if (state->head != Z_NULL) {
      state->head->time = bit_buffer;
    }
    if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
      CRC4(state->check, bit_buffer);
    }
    INITBITS();
    state->mode = OS;
    return INFLATE_STEP_CONTINUE;
  }

  static int inflate_process_os(inflate_work * work) {
    WORK_NEEDBITS(16);
    if (state->head != Z_NULL) {
      state->head->xflags = (int)(bit_buffer & 0xffU);
      state->head->os = (int)(bit_buffer >> 8U);
    }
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
      if (state->head != Z_NULL) {
        state->head->extra_len = (unsigned)bit_buffer;
      }
      if (((unsigned)state->flags & 0x0200U) && ((unsigned)state->wrap & 4U)) {
        CRC2(state->check, bit_buffer);
      }
      INITBITS();
    } else if (state->head != Z_NULL) {
      state->head->extra = Z_NULL;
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
        if (state->head != Z_NULL && state->head->extra != Z_NULL) {
          len = state->head->extra_len - state->length;
          if (len < state->head->extra_max) {
            zmemcpy(state->head->extra + len, in_next,
                    len + copy > state->head->extra_max
                        ? state->head->extra_max - len
                        : copy);
          }
        }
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
    unsigned char FAR *buffer = Z_NULL;
    unsigned maximum = 0;
    unsigned flag = name ? 0x0800U : 0x1000U;

    if (!((unsigned)state->flags & flag)) {
      if (state->head != Z_NULL) {
        if (name) {
          state->head->name = Z_NULL;
        } else {
          state->head->comment = Z_NULL;
        }
      }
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
    if (state->head != Z_NULL) {
      if (name) {
        buffer = state->head->name;
        maximum = state->head->name_max;
      } else {
        buffer = state->head->comment;
        maximum = state->head->comm_max;
      }
    }
    copy = 0;
    do {
      len = (unsigned)in_next[copy++];
      if (buffer != Z_NULL && state->length < maximum) {
        buffer[state->length++] = (unsigned char)len;
      }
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
    if (state->head != Z_NULL) {
      state->head->hcrc = (int)(((unsigned)state->flags >> 9U) & 1U);
      state->head->done = 1;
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
