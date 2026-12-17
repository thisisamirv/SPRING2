// vendor compression/C code — rewrite would break hot paths / ABI
/* inffast.c -- fast decoding
 * Copyright (C) 1995-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "inffast.h"
#include "inflate.h"
#include "inftrees.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"

#ifndef ASMINF

typedef struct {
  struct inflate_state FAR *state;
  unsigned char FAR *out;
  unsigned char FAR *beg;
  unsigned char FAR *window;
  unsigned len;
  unsigned dist;
  unsigned op;
  unsigned wsize;
  unsigned whave;
  unsigned wnext;
} inflate_fast_copy;

static inline void inflate_fast_copy_window(inflate_fast_copy *copy) {
  unsigned char FAR *out = copy->out;
  unsigned char FAR *from = copy->window;
  unsigned op = copy->op;
  unsigned len = copy->len;

  if (copy->wnext == 0) {
    from += copy->wsize - op;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = out - copy->dist;
    }
  } else if (copy->wnext < op) {
    from += copy->wsize + copy->wnext - op;
    op -= copy->wnext;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = copy->window;
      if (copy->wnext < len) {
        op = copy->wnext;
        len -= op;
        do {
          *out++ = *from++;
        } while (--op);
        from = out - copy->dist;
      }
    }
  } else {
    from += copy->wnext - op;
    if (op < len) {
      len -= op;
      do {
        *out++ = *from++;
      } while (--op);
      from = out - copy->dist;
    }
  }
  while (len > 2) {
    *out++ = *from++;
    *out++ = *from++;
    *out++ = *from++;
    len -= 3;
  }
  if (len) {
    *out++ = *from++;
    if (len > 1) {
      *out++ = *from++;
    }
  }
  copy->out = out;
  copy->len = len;
}

static inline int inflate_fast_copy_match(inflate_fast_copy *copy) {
  unsigned op = (unsigned)(copy->out - copy->beg);
  unsigned char FAR *out = copy->out;
  unsigned char FAR *from = 0;
  unsigned len = copy->len;

  if (copy->dist > op) {
    op = copy->dist - op;
    if (op > copy->whave) {
      if (copy->state->sane) {
        return 0;
      }
#ifdef INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR
      if (len <= op - copy->whave) {
        do {
          *out++ = 0;
        } while (--len);
        copy->out = out;
        return 2;
      }
      len -= op - copy->whave;
      do {
        *out++ = 0;
      } while (--op > copy->whave);
      if (op == 0) {
        from = out - copy->dist;
        do {
          *out++ = *from++;
        } while (--len);
        copy->out = out;
        return 2;
      }
#endif
    }
    copy->op = op;
    copy->out = out;
    copy->len = len;
    inflate_fast_copy_window(copy);
    return 1;
  }
  from = out - copy->dist;
  do {
    *out++ = *from++;
    *out++ = *from++;
    *out++ = *from++;
    len -= 3;
  } while (len > 2);
  if (len) {
    *out++ = *from++;
    if (len > 1) {
      *out++ = *from++;
    }
  }
  copy->out = out;
  copy->len = len;
  return 1;
}

void ZLIB_INTERNAL inflate_fast(z_streamp strm, unsigned start) {
  struct inflate_state FAR *state = 0;
  z_const unsigned char FAR *in = 0;
  z_const unsigned char FAR *last = 0;
  unsigned char FAR *out = 0;
  unsigned char FAR *beg = 0;
  unsigned char FAR *end = 0;
#ifdef INFLATE_STRICT
  unsigned dmax;
#endif
  unsigned wsize = 0;
  unsigned whave = 0;
  unsigned wnext = 0;
  unsigned char FAR *window = 0;
  unsigned long hold = 0;
  unsigned bits = 0;
  code const FAR *lcode = 0;
  code const FAR *dcode = 0;
  unsigned lmask = 0;
  unsigned dmask = 0;
  code const *here = 0;
  unsigned op = 0;

  unsigned len = 0;
  unsigned dist = 0;

  state = (struct inflate_state FAR *)strm->state;
  in = strm->next_in;
  last = in + (strm->avail_in - (INFLATE_FAST_MIN_INPUT - 1));
  out = strm->next_out;
  beg = out - (start - strm->avail_out);
  end = out + (strm->avail_out - (INFLATE_FAST_MIN_OUTPUT - 1));
#ifdef INFLATE_STRICT
  dmax = state->dmax;
#endif
  wsize = state->wsize;
  whave = state->whave;
  wnext = state->wnext;
  window = state->window;
  hold = state->hold;
  bits = state->bits;
  lcode = state->lencode;
  dcode = state->distcode;
  lmask = (1U << state->lenbits) - 1;
  dmask = (1U << state->distbits) - 1;

  do {
    if (bits < 15) {
      hold += (unsigned long)(*in++) << bits;
      bits += 8;
      hold += (unsigned long)(*in++) << bits;
      bits += 8;
    }
    here = lcode + (hold & lmask);
  dolen:
    op = (unsigned)here->bits;
    hold >>= op;
    bits -= op;
    op = (unsigned)here->op;
    if (op == 0) {
      Tracevv((stderr,
               here->val >= 0x20 && here->val < 0x7f
                   ? "inflate:         literal '%c'\n"
                   : "inflate:         literal 0x%02x\n",
               here->val));
      *out++ = (unsigned char)here->val;
    } else if (op & 16U) {
      len = (unsigned)here->val;
      op &= 15U;
      if (op) {
        if (bits < op) {
          hold += (unsigned long)(*in++) << bits;
          bits += 8;
        }
        len += (unsigned)hold & ((1U << op) - 1);
        hold >>= op;
        bits -= op;
      }
      Tracevv((stderr, "inflate:         length %u\n", len));
      if (bits < 15) {
        hold += (unsigned long)(*in++) << bits;
        bits += 8;
        hold += (unsigned long)(*in++) << bits;
        bits += 8;
      }
      here = dcode + (hold & dmask);
    dodist:
      op = (unsigned)here->bits;
      hold >>= op;
      bits -= op;
      op = (unsigned)here->op;
      if (op & 16U) {
        dist = (unsigned)here->val;
        op &= 15U;
        if (bits < op) {
          hold += (unsigned long)(*in++) << bits;
          bits += 8;
          if (bits < op) {
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
          }
        }
        dist += (unsigned)hold & ((1U << op) - 1);
#ifdef INFLATE_STRICT
        if (dist > dmax) {
          strm->msg = (z_const char *)"invalid distance too far back";
          state->mode = BAD;
          break;
        }
#endif
        hold >>= op;
        bits -= op;
        Tracevv((stderr, "inflate:         distance %u\n", dist));
        {
          inflate_fast_copy copy_state = {
              state, out, beg, window, len, dist, 0, wsize, whave, wnext,
          };
          int copy_result = inflate_fast_copy_match(&copy_state);
          out = copy_state.out;
          if (copy_result == 0) {
            strm->msg = (z_const char *)"invalid distance too far back";
            state->mode = BAD;
            break;
          }
          if (copy_result == 2) {
            continue;
          }
        }
      } else if ((op & 64U) == 0U) {
        here = dcode + here->val + (hold & ((1U << op) - 1));
        goto dodist;
      } else {
        strm->msg = (z_const char *)"invalid distance code";
        state->mode = BAD;
        break;
      }
    } else if ((op & 64U) == 0U) {
      here = lcode + here->val + (hold & ((1U << op) - 1));
      goto dolen;
    } else if (op & 32U) {
      Tracevv((stderr, "inflate:         end of block\n"));
      state->mode = TYPE;
      break;
    } else {
      strm->msg = (z_const char *)"invalid literal/length code";
      state->mode = BAD;
      break;
    }
  } while (in < last && out < end);

  len = bits >> 3U;
  in -= len;
  bits -= len << 3U;
  hold &= (1U << bits) - 1;

  strm->next_in = in;
  strm->next_out = out;
  strm->avail_in =
      (unsigned)(in < last ? (INFLATE_FAST_MIN_INPUT - 1) + (last - in)
                           : (INFLATE_FAST_MIN_INPUT - 1) - (in - last));
  strm->avail_out =
      (unsigned)(out < end ? (INFLATE_FAST_MIN_OUTPUT - 1) + (end - out)
                           : (INFLATE_FAST_MIN_OUTPUT - 1) - (out - end));
  state->hold = hold;
  state->bits = bits;
}

#endif
