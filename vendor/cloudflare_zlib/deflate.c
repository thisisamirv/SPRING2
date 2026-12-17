/* deflate.c -- compress data using the deflation algorithm
 * Copyright (C) 1995-2023 Jean-loup Gailly and Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/*
 *  ALGORITHM
 *
 *      The "deflation" process depends on being able to identify portions
 *      of the input text which are identical to earlier input (within a
 *      sliding window trailing behind the input currently being processed).
 *
 *      The most straightforward technique turns out to be the fastest for
 *      most input files: try all possible matches and select the longest.
 *      The key feature of this algorithm is that insertions into the string
 *      dictionary are very simple and thus fast, and deletions are avoided
 *      completely. Insertions are performed at each input character, whereas
 *      string matches are performed only when the previous match ends. So it
 *      is preferable to spend more time in matches to allow very fast string
 *      insertions and avoid deletions. The matching algorithm for small
 *      strings is inspired from that of Rabin & Karp. A brute force approach
 *      is used to find longer strings when a small match has been found.
 *      A similar algorithm is used in comic (by Jan-Mark Wams) and freeze
 *      (by Leonid Broukhis).
 *         A previous version of this file used a more sophisticated algorithm
 *      (by Fiala and Greene) which is guaranteed to run in linear amortized
 *      time, but has a larger average cost, uses more memory and is patented.
 *      However the F&G algorithm may be faster for some highly redundant
 *      files if the parameter max_chain_length (described below) is too large.
 *
 *  ACKNOWLEDGEMENTS
 *
 *      The idea of lazy evaluation of matches is due to Jan-Mark Wams, and
 *      I found it in 'freeze' written by Leonid Broukhis.
 *      Thanks to many people for bug reports and testing.
 *
 *  REFERENCES
 *
 *      Deutsch, L.P.,"DEFLATE Compressed Data Format Specification".
 *      Available in http://tools.ietf.org/html/rfc1951
 *
 *      A description of the Rabin and Karp algorithm is given in the book
 *         "Algorithms" by R. Sedgewick, Addison-Wesley, p252.
 *
 *      Fiala,E.R., and Greene,D.H.
 *         Data Compression with Finite Windows, Comm.ACM, 32,4 (1989) 490-595
 *
 */

#include "deflate.h"
#include "zconf.h"
#include "zlib.h"
#include "zutil.h"
#include <stdint.h>

static const char deflate_copyright[] =
    " deflate 1.3 Copyright 1995-2023 Jean-loup Gailly and Mark Adler ";

typedef enum { need_more, block_done, finish_started, finish_done } block_state;

typedef block_state (*compress_func)(deflate_state *stream_state, int flush);

static int deflateStateCheck(z_streamp strm);
static void fill_window(deflate_state *stream_state);
static block_state deflate_stored(deflate_state *stream_state, int flush);
static block_state deflate_fast(deflate_state *stream_state, int flush);
static block_state deflate_slow(deflate_state *stream_state, int flush);
static block_state deflate_rle(deflate_state *stream_state, int flush);
static block_state deflate_huff(deflate_state *stream_state, int flush);
static void lm_init(deflate_state *stream_state);
static void putShortMSB(deflate_state *stream_state, uint32_t bit_value);
static void flush_pending(z_streamp strm);
static int read_buf(z_streamp strm, uint8_t *buf, uint32_t size);

#ifdef ZLIB_DEBUG
static void check_match(deflate_state *stream_state, IPos start, IPos match,
                        int length);
#endif

enum {
  NIL = 0,
};

enum {
  ACTUAL_MIN_MATCH = 4,
};

typedef struct config_s {
  uint16_t good_length;
  uint16_t max_lazy;
  uint16_t nice_length;
  uint16_t max_chain;
  compress_func func;
} config;

static const config configuration_table[10] = {

    {0, 0, 0, 0, deflate_stored},       {4, 4, 8, 4, deflate_fast},
    {4, 5, 16, 8, deflate_fast},        {4, 6, 32, 32, deflate_fast},

    {4, 4, 16, 16, deflate_slow},       {8, 16, 32, 32, deflate_slow},
    {8, 16, 128, 128, deflate_slow},    {8, 32, 128, 256, deflate_slow},
    {32, 128, 258, 1024, deflate_slow}, {32, 258, 258, 4096, deflate_slow},
};

#define RANK(f) (((f) * 2) - ((f) > 4 ? 9 : 0))

#ifdef __aarch64__

#include <arm_acle.h>
#include <arm_neon.h>
static uint32_t hash_func(deflate_state *stream_state, void *str) {
  return __crc32cw(0U, *(uint32_t *)str) & stream_state->hash_mask;
}

#elif defined HAS_SSE42

#include <immintrin.h>
static uint32_t hash_func(deflate_state *stream_state, void *str) {
  return _mm_crc32_u32(0U, *(uint32_t *)str) & stream_state->hash_mask;
}

#else

static const uint32_t hash_multiplier = UINT32_C(0x85ebca77);

static uint32_t hash_func(deflate_state *stream_state, void *str) {
  uint32_t word_value = 0;
  zmemcpy(&word_value, str, sizeof(word_value));

  word_value *= hash_multiplier;
  word_value ^= word_value >> 19U;
  return word_value & stream_state->hash_mask;
}

#endif

static Pos insert_string(deflate_state *stream_state, Pos str) {
  Pos match_head = 0;
  stream_state->ins_h = hash_func(stream_state, &stream_state->window[str]);
  match_head = stream_state->prev[str & stream_state->w_mask] =
      stream_state->head[stream_state->ins_h];
  stream_state->head[stream_state->ins_h] = str;
  return match_head;
}

typedef struct {
  Pos startpos;
  uint32_t count;
} bulk_insert_args;

static void bulk_insert_str(deflate_state *stream_state,
                            bulk_insert_args args) {
  uint32_t idx = 0;
  for (idx = 0; idx < args.count; idx++) {
    stream_state->ins_h =
        hash_func(stream_state, &stream_state->window[args.startpos + idx]);
    stream_state->prev[(args.startpos + idx) & stream_state->w_mask] =
        stream_state->head[stream_state->ins_h];
    stream_state->head[stream_state->ins_h] = (Pos)(args.startpos + idx);
  }
}

#define CLEAR_HASH(stream_state)                                               \
  zmemzero((uint8_t *)(stream_state)->head,                                    \
           (unsigned)((stream_state)->hash_size) *                             \
               sizeof(*(stream_state)->head));

int ZEXPORT deflateInit2_(z_streamp strm, int level, int method, int windowBits,
                          int memLevel, int strategy, const char *version,
                          int stream_size) {
  deflate_state *stream_state = 0;
  int wrap = 1;
  static const char my_version[] = ZLIB_VERSION;

  if (version == Z_NULL || version[0] != my_version[0] ||
      stream_size != sizeof(z_stream)) {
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

    if (level == Z_DEFAULT_COMPRESSION) {
      level = 6;
    }

    if (windowBits < 0) {
      wrap = 0;
      if (windowBits < -15) {
        return Z_STREAM_ERROR;
      }
      windowBits = -windowBits;
    } else if (windowBits > 15) {
      wrap = 2;
      windowBits -= 16;
    }
    if (memLevel < 1 || memLevel > MAX_MEM_LEVEL || method != Z_DEFLATED ||
        windowBits < 8 || windowBits > 15 || level < 0 || level > 9 ||
        strategy < 0 || strategy > Z_FIXED || (windowBits == 8 && wrap != 1)) {
      return Z_STREAM_ERROR;
    }
    if (windowBits == 8) {
      windowBits = 9;
    }
    stream_state = (deflate_state *)ZALLOC(strm, 1, sizeof(deflate_state));
    if (stream_state == Z_NULL) {
      return Z_MEM_ERROR;
    }
    strm->state = (struct internal_state *)stream_state;
    stream_state->strm = strm;
    stream_state->status = INIT_STATE;

    stream_state->wrap = wrap;
    stream_state->gzhead = Z_NULL;
    stream_state->w_bits = windowBits;
    stream_state->w_size = 1U << stream_state->w_bits;
    stream_state->w_mask = stream_state->w_size - 1;

    stream_state->hash_bits = memLevel + 7;
    stream_state->hash_size = 1U << stream_state->hash_bits;
    stream_state->hash_mask = stream_state->hash_size - 1;

    stream_state->window =
        (uint8_t *)ZALLOC(strm, stream_state->w_size, 2 * sizeof(uint8_t));
    stream_state->prev = (Pos *)ZALLOC(strm, stream_state->w_size, sizeof(Pos));
    stream_state->head =
        (Pos *)ZALLOC(strm, stream_state->hash_size, sizeof(Pos));

    stream_state->high_water = 0;

    stream_state->lit_bufsize = 1U << (memLevel + 6U);

    stream_state->pending_buf =
        (uint8_t *)ZALLOC(strm, stream_state->lit_bufsize, 4);
    stream_state->pending_buf_size = (uint64_t)stream_state->lit_bufsize * 4;

    if (stream_state->window == Z_NULL || stream_state->prev == Z_NULL ||
        stream_state->head == Z_NULL || stream_state->pending_buf == Z_NULL) {
      stream_state->status = FINISH_STATE;
      strm->msg = ERR_MSG(Z_MEM_ERROR);
      deflateEnd(strm);
      return Z_MEM_ERROR;
    }
    stream_state->sym_buf =
        stream_state->pending_buf + stream_state->lit_bufsize;
    stream_state->sym_end = (stream_state->lit_bufsize - 1) * 3;

    stream_state->level = level;
    stream_state->strategy = strategy;
    stream_state->method = (uint8_t)method;

    return deflateReset(strm);
  }

  static int deflateStateCheck(z_streamp strm) {
    deflate_state *stream_state = 0;
    if (strm == Z_NULL || strm->zalloc == (alloc_func)0 ||
        strm->zfree == (free_func)0) {
      return 1;
    }
    stream_state = strm->state;
    if (stream_state == Z_NULL || stream_state->strm != strm ||
        (stream_state->status != INIT_STATE &&
         stream_state->status != EXTRA_STATE &&
         stream_state->status != NAME_STATE &&
         stream_state->status != COMMENT_STATE &&
         stream_state->status != HCRC_STATE &&
         stream_state->status != BUSY_STATE &&
         stream_state->status != FINISH_STATE)) {
      return 1;
    }
    return 0;
  }
  int ZEXPORT deflateResetKeep(z_streamp strm) {
    deflate_state *stream_state = 0;

    if (deflateStateCheck(strm)) {
      return Z_STREAM_ERROR;
    }

    strm->total_in = strm->total_out = 0;
    strm->msg = Z_NULL;
    strm->data_type = Z_UNKNOWN;

    stream_state = (deflate_state *)strm->state;
    stream_state->pending = 0;
    stream_state->pending_out = stream_state->pending_buf;

    if (stream_state->wrap < 0) {
      stream_state->wrap = -stream_state->wrap;
    }
    stream_state->status = stream_state->wrap ? INIT_STATE : BUSY_STATE;
    strm->adler =
        stream_state->wrap == 2 ? crc32(0L, Z_NULL, 0) : adler32(0L, Z_NULL, 0);
    stream_state->last_flush = -2;

    _tr_init(stream_state);

    return Z_OK;
  }

  int ZEXPORT deflateReset(z_streamp strm) {
    int ret = 0;

    ret = deflateResetKeep(strm);
    if (ret == Z_OK) {
      lm_init(strm->state);
    }
    return ret;
  }
  static void putShortMSB(deflate_state * stream_state, uint32_t bit_value) {
    put_byte(stream_state, (uint8_t)(bit_value >> 8U));
    put_byte(stream_state, (uint8_t)(bit_value & 0xffU));
  }

  static void flush_pending(z_streamp strm) {
    uint32_t len = 0;
    deflate_state *stream_state = strm->state;

    _tr_flush_bits(stream_state);
    len = stream_state->pending;
    if (len > strm->avail_out) {
      len = strm->avail_out;
    }
    if (len == 0) {
      return;
    }

    zmemcpy(strm->next_out, stream_state->pending_out, len);
    strm->next_out += len;
    stream_state->pending_out += len;
    strm->total_out += len;
    strm->avail_out -= len;
    stream_state->pending -= len;
    if (stream_state->pending == 0) {
      stream_state->pending_out = stream_state->pending_buf;
    }
  }

  static void deflate_init_gzip_header(z_streamp strm) {
    deflate_state *stream_state = strm->state;

    strm->adler = crc32(0L, Z_NULL, 0);
    put_byte(stream_state, 31);
    put_byte(stream_state, 139);
    put_byte(stream_state, 8);
    if (stream_state->gzhead == Z_NULL) {
      put_byte(stream_state, 0);
      put_byte(stream_state, 0);
      put_byte(stream_state, 0);
      put_byte(stream_state, 0);
      put_byte(stream_state, 0);
      put_byte(stream_state, stream_state->level == 9
                                 ? 2
                                 : (stream_state->strategy >= Z_HUFFMAN_ONLY ||
                                            stream_state->level < 2
                                        ? 4
                                        : 0));
      put_byte(stream_state, OS_CODE);
      stream_state->status = BUSY_STATE;
    } else {
      put_byte(stream_state,
               (stream_state->gzhead->text ? 1 : 0) +
                   (stream_state->gzhead->hcrc ? 2 : 0) +
                   (stream_state->gzhead->extra == Z_NULL ? 0 : 4) +
                   (stream_state->gzhead->name == Z_NULL ? 0 : 8) +
                   (stream_state->gzhead->comment == Z_NULL ? 0 : 16));
      put_byte(stream_state, (uint8_t)(stream_state->gzhead->time & 0xffU));
      put_byte(stream_state,
               (uint8_t)((stream_state->gzhead->time >> 8U) & 0xffU));
      put_byte(stream_state,
               (uint8_t)((stream_state->gzhead->time >> 16U) & 0xffU));
      put_byte(stream_state,
               (uint8_t)((stream_state->gzhead->time >> 24U) & 0xffU));
      put_byte(stream_state, stream_state->level == 9
                                 ? 2
                                 : (stream_state->strategy >= Z_HUFFMAN_ONLY ||
                                            stream_state->level < 2
                                        ? 4
                                        : 0));
      put_byte(stream_state, (unsigned)stream_state->gzhead->os & 0xffU);
      if (stream_state->gzhead->extra != Z_NULL) {
        put_byte(stream_state, stream_state->gzhead->extra_len & 0xffU);
        put_byte(stream_state, (stream_state->gzhead->extra_len >> 8U) & 0xffU);
      }
      if (stream_state->gzhead->hcrc) {
        strm->adler = crc32(strm->adler, stream_state->pending_buf,
                            stream_state->pending);
      }
      stream_state->gzindex = 0;
      stream_state->status = EXTRA_STATE;
    }
  }

  static void deflate_init_zlib_header(z_streamp strm) {
    deflate_state *stream_state = strm->state;
    uint32_t header = (Z_DEFLATED + ((stream_state->w_bits - 8) << 4U)) << 8U;
    uint32_t level_flags = 0;

    if (stream_state->strategy >= Z_HUFFMAN_ONLY || stream_state->level < 2) {
      level_flags = 0;
    } else if (stream_state->level < 6) {
      level_flags = 1;
    } else if (stream_state->level == 6) {
      level_flags = 2;
    } else {
      level_flags = 3;
    }
    header |= (level_flags << 6U);
    if (stream_state->strstart != 0) {
      header |= (uint32_t)PRESET_DICT;
    }
    header += 31 - (header % 31);

    stream_state->status = BUSY_STATE;
    putShortMSB(stream_state, header);

    if (stream_state->strstart != 0) {
      putShortMSB(stream_state, (uint32_t)(strm->adler >> 16U));
      putShortMSB(stream_state, (uint32_t)(strm->adler & 0xffffU));
    }
    strm->adler = adler32(0L, Z_NULL, 0);
  }

  static void deflate_init_header(z_streamp strm) {
    deflate_state *stream_state = strm->state;
    if (stream_state->wrap == 2) {
      deflate_init_gzip_header(strm);
    } else {
      deflate_init_zlib_header(strm);
    }
  }

  static void deflate_header_extra(z_streamp strm) {
    deflate_state *stream_state = strm->state;
    if (stream_state->gzhead->extra != Z_NULL) {
      uint32_t beg = stream_state->pending;

      while (stream_state->gzindex <
             (stream_state->gzhead->extra_len & 0xffffU)) {
        if (stream_state->pending == stream_state->pending_buf_size) {
          if (stream_state->gzhead->hcrc && stream_state->pending > beg) {
            strm->adler = crc32(strm->adler, stream_state->pending_buf + beg,
                                stream_state->pending - beg);
          }
          flush_pending(strm);
          beg = stream_state->pending;
          if (stream_state->pending == stream_state->pending_buf_size) {
            break;
          }
        }
        put_byte(stream_state,
                 stream_state->gzhead->extra[stream_state->gzindex]);
        stream_state->gzindex++;
      }
      if (stream_state->gzhead->hcrc && stream_state->pending > beg) {
        strm->adler = crc32(strm->adler, stream_state->pending_buf + beg,
                            stream_state->pending - beg);
      }
      if (stream_state->gzindex == stream_state->gzhead->extra_len) {
        stream_state->gzindex = 0;
        stream_state->status = NAME_STATE;
      }
    } else {
      stream_state->status = NAME_STATE;
    }
  }

  static void deflate_header_text(z_streamp strm, const Bytef *text,
                                  int next_state) {
    deflate_state *stream_state = strm->state;
    if (text != Z_NULL) {
      uint32_t beg = stream_state->pending;
      int val = 0;

      do {
        if (stream_state->pending == stream_state->pending_buf_size) {
          if (stream_state->gzhead->hcrc && stream_state->pending > beg) {
            strm->adler = crc32(strm->adler, stream_state->pending_buf + beg,
                                stream_state->pending - beg);
          }
          flush_pending(strm);
          beg = stream_state->pending;
          if (stream_state->pending == stream_state->pending_buf_size) {
            val = 1;
            break;
          }
        }
        val = text[stream_state->gzindex++];
        put_byte(stream_state, val);
      } while (val != 0);
      if (stream_state->gzhead->hcrc && stream_state->pending > beg) {
        strm->adler = crc32(strm->adler, stream_state->pending_buf + beg,
                            stream_state->pending - beg);
      }
      if (val == 0) {
        stream_state->gzindex = 0;
        stream_state->status = next_state;
      }
    } else {
      stream_state->status = next_state;
    }
  }

  static void deflate_header_hcrc(z_streamp strm) {
    deflate_state *stream_state = strm->state;
    if (stream_state->gzhead->hcrc) {
      if (stream_state->pending + 2 > stream_state->pending_buf_size) {
        flush_pending(strm);
      }
      if (stream_state->pending + 2 <= stream_state->pending_buf_size) {
        put_byte(stream_state, (uint8_t)(strm->adler & 0xffU));
        put_byte(stream_state, (uint8_t)((strm->adler >> 8U) & 0xffU));
        strm->adler = crc32(0L, Z_NULL, 0);
        stream_state->status = BUSY_STATE;
      }
    } else {
      stream_state->status = BUSY_STATE;
    }
  }

  static int deflate_process_block(deflate_state * stream_state, int flush) {
    z_streamp strm = stream_state->strm;
    if (strm->avail_in != 0 || stream_state->lookahead != 0 ||
        (flush != Z_NO_FLUSH && stream_state->status != FINISH_STATE)) {
      block_state bstate = need_more;

      if (stream_state->level == 0) {
        bstate = deflate_stored(stream_state, flush);
      } else if (stream_state->strategy == Z_HUFFMAN_ONLY) {
        bstate = deflate_huff(stream_state, flush);
      } else if (stream_state->strategy == Z_RLE) {
        bstate = deflate_rle(stream_state, flush);
      } else {
        bstate = (*configuration_table[stream_state->level].func)(stream_state,
                                                                  flush);
      }

      if (bstate == finish_started || bstate == finish_done) {
        stream_state->status = FINISH_STATE;
      }
      if (bstate == need_more || bstate == finish_started) {
        if (strm->avail_out == 0) {
          stream_state->last_flush = -1;
        }
        return 0;
      }
      if (bstate == block_done) {
        if (flush == Z_PARTIAL_FLUSH) {
          _tr_align(stream_state);
        } else if (flush != Z_BLOCK) {
          _tr_stored_block(stream_state, (uint8_t *)0, 0L, 0);

          if (flush == Z_FULL_FLUSH) {
            CLEAR_HASH(stream_state);
            if (stream_state->lookahead == 0) {
              stream_state->strstart = 0;
              stream_state->block_start = 0L;
              stream_state->insert = 0;
            }
          }
        }
        flush_pending(strm);
        if (strm->avail_out == 0) {
          stream_state->last_flush = -1;
          return 0;
        }
      }
    }
    return 1;
  }

  static int deflate_finish(z_streamp strm, int flush) {
    deflate_state *stream_state = strm->state;
    if (flush != Z_FINISH) {
      return Z_OK;
    }
    if (stream_state->wrap <= 0) {
      return Z_STREAM_END;
    }

    if (stream_state->wrap == 2) {
      put_byte(stream_state, (uint8_t)(strm->adler & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->adler >> 8U) & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->adler >> 16U) & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->adler >> 24U) & 0xffU));
      put_byte(stream_state, (uint8_t)(strm->total_in & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->total_in >> 8U) & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->total_in >> 16U) & 0xffU));
      put_byte(stream_state, (uint8_t)((strm->total_in >> 24U) & 0xffU));
    } else {
      putShortMSB(stream_state, (uint32_t)(strm->adler >> 16U));
      putShortMSB(stream_state, (uint32_t)(strm->adler & 0xffffU));
    }
    flush_pending(strm);

    if (stream_state->wrap > 0) {
      stream_state->wrap = -stream_state->wrap;
    }
    return stream_state->pending != 0 ? Z_OK : Z_STREAM_END;
  }

  int ZEXPORT deflate(z_streamp strm, int flush) {
    int old_flush = 0;
    deflate_state *stream_state = 0;

    if (deflateStateCheck(strm) || flush > Z_BLOCK || flush < 0) {
      return Z_STREAM_ERROR;
    }
    stream_state = strm->state;

    if (strm->next_out == Z_NULL ||
        (strm->avail_in != 0 && strm->next_in == Z_NULL) ||
        (stream_state->status == FINISH_STATE && flush != Z_FINISH)) {
      ERR_RETURN(strm, Z_STREAM_ERROR);
    }
    if (strm->avail_out == 0) {
      ERR_RETURN(strm, Z_BUF_ERROR);
    }

    stream_state->strm = strm;
    old_flush = stream_state->last_flush;
    stream_state->last_flush = flush;

    if (stream_state->status == INIT_STATE) {
      deflate_init_header(strm);
    }
    if (stream_state->status == EXTRA_STATE) {
      deflate_header_extra(strm);
    }
    if (stream_state->status == NAME_STATE) {
      deflate_header_text(strm, stream_state->gzhead->name, COMMENT_STATE);
    }
    if (stream_state->status == COMMENT_STATE) {
      deflate_header_text(strm, stream_state->gzhead->comment, HCRC_STATE);
    }
    if (stream_state->status == HCRC_STATE) {
      deflate_header_hcrc(strm);
    }

    if (stream_state->pending != 0) {
      flush_pending(strm);
      if (strm->avail_out == 0) {

        stream_state->last_flush = -1;
        return Z_OK;
      }

    } else if (strm->avail_in == 0 && RANK(flush) <= RANK(old_flush) &&
               flush != Z_FINISH) {
      ERR_RETURN(strm, Z_BUF_ERROR);
    }

    if (stream_state->status == FINISH_STATE && strm->avail_in != 0) {
      ERR_RETURN(strm, Z_BUF_ERROR);
    }

    if (!deflate_process_block(stream_state, flush)) {
      return Z_OK;
    }
    Assert(strm->avail_out > 0, "bug2");
    return deflate_finish(strm, flush);
  }

  int ZEXPORT deflateEnd(z_streamp strm) {
    int status = 0;

    if (deflateStateCheck(strm)) {
      return Z_STREAM_ERROR;
    }

    status = strm->state->status;

    TRY_FREE(strm, strm->state->pending_buf);
    TRY_FREE(strm, strm->state->head);
    TRY_FREE(strm, strm->state->prev);
    TRY_FREE(strm, strm->state->window);

    ZFREE(strm, strm->state);
    strm->state = Z_NULL;

    return status == BUSY_STATE ? Z_DATA_ERROR : Z_OK;
  }
  static int read_buf(z_streamp strm, uint8_t *buf, uint32_t size) {
    uint32_t len = strm->avail_in;

    if (len > size) {
      len = size;
    }
    if (len == 0) {
      return 0;
    }

    strm->avail_in -= len;

    zmemcpy(buf, strm->next_in, len);
    if (strm->state->wrap == 1) {
      strm->adler = adler32(strm->adler, buf, len);
    } else if (strm->state->wrap == 2) {
      strm->adler = crc32(strm->adler, buf, len);
    }
    strm->next_in += len;
    strm->total_in += len;

    return (int)len;
  }

  static void lm_init(deflate_state * stream_state) {
    stream_state->window_size = (uint64_t)2L * stream_state->w_size;

    CLEAR_HASH(stream_state);

    stream_state->max_lazy_match =
        configuration_table[stream_state->level].max_lazy;
    stream_state->good_match =
        configuration_table[stream_state->level].good_length;
    stream_state->nice_match =
        configuration_table[stream_state->level].nice_length;
    stream_state->max_chain_length =
        configuration_table[stream_state->level].max_chain;

    stream_state->strstart = 0;
    stream_state->block_start = 0L;
    stream_state->lookahead = 0;
    stream_state->insert = 0;
    stream_state->match_length = stream_state->prev_length =
        ACTUAL_MIN_MATCH - 1;
    stream_state->match_available = 0;
    stream_state->ins_h = 0;
  }

  static uint32_t longest_match(deflate_state * stream_state, IPos cur_match) {
    uint32_t chain_length = stream_state->max_chain_length;
    uint8_t *scan = stream_state->window + stream_state->strstart;
    uint8_t *match = 0;
    int len = 0;
    int best_len = (stream_state->prev_length == 0)
                       ? ACTUAL_MIN_MATCH - 1
                       : (int)stream_state->prev_length;
    int nice_match = stream_state->nice_match;
    IPos limit = stream_state->strstart > (IPos)MAX_DIST(stream_state)
                     ? stream_state->strstart - (IPos)MAX_DIST(stream_state)
                     : NIL;

    Pos *prev = stream_state->prev;
    uint32_t wmask = stream_state->w_mask;

    uint8_t *strend = stream_state->window + stream_state->strstart + MAX_MATCH;

    uint32_t scan_start = *(uint32_t *)scan;
    uint32_t scan_end = *(uint32_t *)(scan + best_len - 3);

    Assert(stream_state->hash_bits >= 8 && MAX_MATCH == 258, "Code too clever");

    if (stream_state->prev_length >= stream_state->good_match) {
      chain_length >>= 2U;
    }

    if ((uint32_t)nice_match > stream_state->lookahead) {
      nice_match = (int)stream_state->lookahead;
    }

    Assert((uint64_t)stream_state->strstart <=
               stream_state->window_size - MIN_LOOKAHEAD,
           "need lookahead");

    do {
      int cont = 0;
      Assert(cur_match < stream_state->strstart, "no future");

      cont = 1;
      do {
        match = stream_state->window + cur_match;
        if (likely(*(uint32_t *)(match + best_len - 3) != scan_end) ||
            (*(uint32_t *)match != scan_start)) {
          cur_match = prev[cur_match & wmask];
          if (cur_match > limit && --chain_length != 0) {
            continue;
          }
          cont = 0;
        }
        break;
      } while (1);

      if (!cont) {
        break;
      }

      scan += 4, match += 4;
      do {
        uint64_t sv = *(uint64_t *)(void *)scan;
        uint64_t mv = *(uint64_t *)(void *)match;
        uint64_t xval = sv ^ mv;
        if (xval) {
          int match_byte = __builtin_ctzl(xval) / 8;
          scan += match_byte;
          break;
        }
        scan += 8;
        match += 8;

      } while (scan < strend);

      if (scan > strend) {
        scan = strend;
      }

      Assert(scan <= stream_state->window +
                         (uint32_t)(stream_state->window_size - 1),
             "wild scan");

      len = MAX_MATCH - (int)(strend - scan);
      scan = strend - MAX_MATCH;

      if (len > best_len) {
        stream_state->match_start = cur_match;
        best_len = len;
        if (len >= nice_match) {
          break;
        }
        scan_end = *(uint32_t *)(scan + best_len - 3);
      }
    } while ((cur_match = prev[cur_match & wmask]) > limit &&
             --chain_length != 0);

    if ((uint32_t)best_len <= stream_state->lookahead) {
      return (uint32_t)best_len;
    }
    return stream_state->lookahead;
  }

#ifdef ZLIB_DEBUG

#define EQUAL 0

  static void check_match(deflate_state * stream_state, IPos start, IPos match,
                          int length) {

    if (zmemcmp(stream_state->window + match, stream_state->window + start,
                length) != EQUAL) {
      fprintf(stderr, " start %u, match %u, length %d\n", start, match, length);
      do {
        fprintf(stderr, "%c%c", stream_state->window[match++],
                stream_state->window[start++]);
      } while (--length != 0);
      z_error("invalid match");
    }
    if (z_verbose > 1) {
      fprintf(stderr, "\\[%d,%d]", start - match, length);
      do {
        putc(stream_state->window[start++], stderr);
      } while (--length != 0);
    }
  }
#else
#define check_match(stream_state, start, match, length)
#endif

  static void fill_window(deflate_state * stream_state) {
    uint32_t n_count = 0;
    uint32_t m_count = 0;
    Pos *positions = 0;
    uint32_t more = 0;
    uint32_t wsize = stream_state->w_size;

    Assert(stream_state->lookahead < MIN_LOOKAHEAD, "already enough lookahead");

    do {
      more = (unsigned)(stream_state->window_size -
                        (uint64_t)stream_state->lookahead -
                        (ulg)stream_state->strstart);

      if (sizeof(int) <= 2) {
        if (more == 0 && stream_state->strstart == 0 &&
            stream_state->lookahead == 0) {
          more = wsize;

        } else if (more == (unsigned)(-1)) {

          more--;
        }
      }

      if (stream_state->strstart >= wsize + MAX_DIST(stream_state)) {

        int index_value = 0;
        zmemcpy(stream_state->window, stream_state->window + wsize,
                (unsigned)wsize);
        stream_state->match_start -= wsize;
        stream_state->strstart -= wsize;
        stream_state->block_start -= (long)wsize;

#ifdef __aarch64__

        n_count = stream_state->hash_size;
        uint16x8_t W;
        uint16_t *q;
        W = vmovq_n_u16(wsize);
        q = (uint16_t *)stream_state->head;

        for (index_value = 0; index_value < n_count / 8; index_value++) {
          vst1q_u16(q, vqsubq_u16(vld1q_u16(q), W));
          q += 8;
        }

        n_count = wsize;
        q = (uint16_t *)stream_state->prev;

        for (index_value = 0; index_value < n_count / 8; index_value++) {
          vst1q_u16(q, vqsubq_u16(vld1q_u16(q), W));
          q += 8;
        }

#elif defined HAS_SSE2

      n_count = stream_state->hash_size;
      __m128i W;
      __m128i *q;
      W = _mm_set1_epi16(wsize);
      q = (__m128i *)stream_state->head;

      for (index_value = 0; index_value < n_count / 8; index_value++) {
        _mm_storeu_si128(q, _mm_subs_epu16(_mm_loadu_si128(q), W));
        q++;
      }

      n_count = wsize;
      q = (__m128i *)stream_state->prev;

      for (index_value = 0; index_value < n_count / 8; index_value++) {
        _mm_storeu_si128(q, _mm_subs_epu16(_mm_loadu_si128(q), W));
        q++;
      }

#endif
        more += wsize;
      }
      if (stream_state->strm->avail_in == 0) {
        break;
      }

      Assert(more >= 2, "more < 2");

      n_count = read_buf(stream_state->strm,
                         stream_state->window + stream_state->strstart +
                             stream_state->lookahead,
                         more);
      stream_state->lookahead += n_count;

      if (stream_state->lookahead + stream_state->insert >= ACTUAL_MIN_MATCH) {
        uint32_t str = stream_state->strstart - stream_state->insert;
        uint32_t ins_h = stream_state->window[str];
        while (stream_state->insert) {
          ins_h = hash_func(stream_state, &stream_state->window[str]);
          stream_state->prev[str & stream_state->w_mask] =
              stream_state->head[ins_h];
          stream_state->head[ins_h] = (Pos)str;
          str++;
          stream_state->insert--;
          if (stream_state->lookahead + stream_state->insert <
              ACTUAL_MIN_MATCH) {
            break;
          }
        }
        stream_state->ins_h = ins_h;
      }

    } while (stream_state->lookahead < MIN_LOOKAHEAD &&
             stream_state->strm->avail_in != 0);

    if (stream_state->high_water < stream_state->window_size) {
      uint64_t curr = stream_state->strstart + (ulg)stream_state->lookahead;
      uint64_t init = 0;

      if (stream_state->high_water < curr) {

        init = stream_state->window_size - curr;
        if (init > WIN_INIT) {
          init = WIN_INIT;
        }
        zmemzero(stream_state->window + curr, (unsigned)init);
        stream_state->high_water = curr + init;
      } else if (stream_state->high_water < curr + WIN_INIT) {

        init = curr + WIN_INIT - stream_state->high_water;
        if (init > stream_state->window_size - stream_state->high_water) {
          init = stream_state->window_size - stream_state->high_water;
        }
        zmemzero(stream_state->window + stream_state->high_water,
                 (unsigned)init);
        stream_state->high_water += init;
      }
    }

    Assert((uint64_t)stream_state->strstart <=
               stream_state->window_size - MIN_LOOKAHEAD,
           "not enough room for search");
  }

#define FLUSH_BLOCK_ONLY(stream_state, last)                                   \
  {                                                                            \
    _tr_flush_block(stream_state,                                              \
                    ((stream_state)->block_start >= 0L                         \
                         ? (uint8_t *)&(stream_state)                          \
                               ->window[(uint64_t)(stream_state)->block_start] \
                         : (uint8_t *)Z_NULL),                                 \
                    (uint64_t)((int64_t)(stream_state)->strstart -             \
                               (stream_state)->block_start),                   \
                    (last));                                                   \
    (stream_state)->block_start = (stream_state)->strstart;                    \
    flush_pending((stream_state)->strm);                                       \
    Tracev((stderr, "[FLUSH]"));                                               \
  }

#define FLUSH_BLOCK(stream_state, last)                                        \
  {                                                                            \
    FLUSH_BLOCK_ONLY(stream_state, last);                                      \
    if ((stream_state)->strm->avail_out == 0)                                  \
      return (last) ? finish_started : need_more;                              \
  }

  typedef struct {
    int flush;
    uint32_t insert;
    int check_symbols;
  } finish_block_args;

  static block_state finish_block(deflate_state * stream_state,
                                  finish_block_args args) {
    stream_state->insert = args.insert;
    if (args.flush == Z_FINISH) {
      FLUSH_BLOCK(stream_state, 1);
      return finish_done;
    }
    if (args.check_symbols
            ? stream_state->sym_next != 0
            : (int64_t)stream_state->strstart > stream_state->block_start) {
      FLUSH_BLOCK(stream_state, 0);
    }
    return block_done;
  }

  static block_state deflate_stored(deflate_state * stream_state, int flush) {

    uint64_t max_block_size = 0xffff;
    uint64_t max_start = 0;

    if (max_block_size > stream_state->pending_buf_size - 6) {
      max_block_size = stream_state->pending_buf_size - 6;
    }

    for (;;) {

      if (stream_state->lookahead <= 1) {

        Assert(stream_state->strstart <
                       stream_state->w_size + MAX_DIST(stream_state) ||
                   stream_state->block_start >= (int64_t)stream_state->w_size,
               "slide too late");

        fill_window(stream_state);
        if (stream_state->lookahead == 0 && flush == Z_NO_FLUSH) {
          return need_more;
        }

        if (stream_state->lookahead == 0) {
          break;
        }
      }
      Assert(stream_state->block_start >= 0L, "block gone");

      stream_state->strstart += stream_state->lookahead;
      stream_state->lookahead = 0;

      max_start = stream_state->block_start + max_block_size;
      if (stream_state->strstart == 0 ||
          (uint64_t)stream_state->strstart >= max_start) {

        stream_state->lookahead =
            (uint32_t)(stream_state->strstart - max_start);
        stream_state->strstart = (uint32_t)max_start;
        FLUSH_BLOCK(stream_state, 0);
      }

      if (stream_state->strstart - (uint32_t)stream_state->block_start >=
          MAX_DIST(stream_state)) {
        FLUSH_BLOCK(stream_state, 0);
      }
    }
    return finish_block(stream_state, (finish_block_args){flush, 0, 0});
  }

  static block_state deflate_fast(deflate_state * stream_state, int flush) {
    IPos hash_head = 0;
    int bflush = 0;

    for (;;) {

      if (stream_state->lookahead < MIN_LOOKAHEAD) {
        fill_window(stream_state);
        if (stream_state->lookahead < MIN_LOOKAHEAD && flush == Z_NO_FLUSH) {
          return need_more;
        }
        if (stream_state->lookahead == 0) {
          break;
        }
      }

      hash_head = NIL;
      if (stream_state->lookahead >= ACTUAL_MIN_MATCH) {
        insert_string(stream_state, stream_state->strstart);
      }

      if (hash_head != NIL &&
          stream_state->strstart - hash_head <= MAX_DIST(stream_state)) {

        stream_state->match_length = longest_match(stream_state, hash_head);
      }
      if (stream_state->match_length >= ACTUAL_MIN_MATCH) {
        check_match(stream_state, stream_state->strstart,
                    stream_state->match_start, stream_state->match_length);

        _tr_tally_dist(stream_state,
                       stream_state->strstart - stream_state->match_start,
                       stream_state->match_length - MIN_MATCH, bflush);

        stream_state->lookahead -= stream_state->match_length;

        if (stream_state->match_length <= stream_state->max_insert_length &&
            stream_state->lookahead >= ACTUAL_MIN_MATCH) {
          stream_state->match_length--;
          do {
            stream_state->strstart++;
            insert_string(stream_state, stream_state->strstart);

          } while (--stream_state->match_length != 0);
          stream_state->strstart++;
        } else {
          stream_state->strstart += stream_state->match_length;
          stream_state->match_length = 0;
        }
      } else {

        Tracevv((stderr, "%c", stream_state->window[stream_state->strstart]));
        _tr_tally_lit(stream_state,
                      stream_state->window[stream_state->strstart], bflush);
        stream_state->lookahead--;
        stream_state->strstart++;
      }
      if (bflush)
        FLUSH_BLOCK(stream_state, 0);
    }
    return finish_block(stream_state,
                        (finish_block_args){
                            flush,
                            stream_state->strstart < ACTUAL_MIN_MATCH - 1
                                ? stream_state->strstart
                                : ACTUAL_MIN_MATCH - 1,
                            1,
                        });
  }

  typedef struct {
    deflate_state *stream_state;
    int *bflush;
  } slow_match_args;

  static void deflate_slow_emit_match(slow_match_args args) {
    deflate_state *stream_state = args.stream_state;
    uint32_t mov_fwd = stream_state->prev_length - 2;
    uint32_t insert_cnt = mov_fwd;
    uint32_t max_insert =
        stream_state->strstart + stream_state->lookahead - ACTUAL_MIN_MATCH;

    check_match(stream_state, stream_state->strstart - 1,
                stream_state->prev_match, stream_state->prev_length);
    _tr_tally_dist(stream_state,
                   stream_state->strstart - 1 - stream_state->prev_match,
                   stream_state->prev_length - MIN_MATCH, *args.bflush);
    stream_state->lookahead -= stream_state->prev_length - 1;
    if (unlikely(insert_cnt > max_insert - stream_state->strstart)) {
      insert_cnt = max_insert - stream_state->strstart;
    }
    bulk_insert_str(stream_state,
                    (bulk_insert_args){stream_state->strstart + 1, insert_cnt});
    stream_state->prev_length = ACTUAL_MIN_MATCH - 1;
    stream_state->match_available = 0;
    stream_state->match_length = ACTUAL_MIN_MATCH - 1;
    stream_state->strstart += mov_fwd + 1;
  }

  typedef struct {
    deflate_state *stream_state;
    int *bflush;
  } slow_literal_args;

  static int deflate_slow_emit_literal(slow_literal_args args) {
    deflate_state *stream_state = args.stream_state;
    Tracevv((stderr, "%c", stream_state->window[stream_state->strstart - 1]));
    _tr_tally_lit(stream_state,
                  stream_state->window[stream_state->strstart - 1],
                  *args.bflush);
    if (*args.bflush) {
      FLUSH_BLOCK_ONLY(stream_state, 0);
    }
    stream_state->strstart++;
    stream_state->lookahead--;
    return stream_state->strm->avail_out != 0;
  }

  static block_state deflate_slow(deflate_state * stream_state, int flush) {
    IPos hash_head = 0;
    int bflush = 0;

    for (;;) {

      if (stream_state->lookahead < MIN_LOOKAHEAD) {
        fill_window(stream_state);
        if (stream_state->lookahead < MIN_LOOKAHEAD && flush == Z_NO_FLUSH) {
          return need_more;
        }
        if (stream_state->lookahead == 0) {
          break;
        }
      }

      hash_head = NIL;
      if (stream_state->lookahead >= ACTUAL_MIN_MATCH) {
        hash_head = insert_string(stream_state, stream_state->strstart);
      }

      stream_state->prev_length = stream_state->match_length,
      stream_state->prev_match = stream_state->match_start;
      stream_state->match_length = ACTUAL_MIN_MATCH - 1;

      if (hash_head != NIL &&
          stream_state->prev_length < stream_state->max_lazy_match &&
          stream_state->strstart - hash_head <= MAX_DIST(stream_state)) {

        stream_state->match_length = longest_match(stream_state, hash_head);

        if (stream_state->match_length <= 5 &&
            (stream_state->strategy == Z_FILTERED)) {

          stream_state->match_length = ACTUAL_MIN_MATCH - 1;
        }
      }

      if (stream_state->prev_length >= ACTUAL_MIN_MATCH &&
          stream_state->match_length <= stream_state->prev_length) {
        deflate_slow_emit_match((slow_match_args){stream_state, &bflush});

        if (bflush)
          FLUSH_BLOCK(stream_state, 0);

      } else if (stream_state->match_available) {
        if (!deflate_slow_emit_literal(
                (slow_literal_args){stream_state, &bflush})) {
          return need_more;
        }
      } else {

        stream_state->match_available = 1;
        stream_state->strstart++;
        stream_state->lookahead--;
      }
    }
    Assert(flush != Z_NO_FLUSH, "no flush?");
    if (stream_state->match_available) {
      Tracevv((stderr, "%c", stream_state->window[stream_state->strstart - 1]));
      _tr_tally_lit(stream_state,
                    stream_state->window[stream_state->strstart - 1], bflush);
      stream_state->match_available = 0;
    }
    return finish_block(stream_state,
                        (finish_block_args){
                            flush,
                            stream_state->strstart < ACTUAL_MIN_MATCH - 1
                                ? stream_state->strstart
                                : ACTUAL_MIN_MATCH - 1,
                            1,
                        });
  }

  static inline int next_run_matches(uint32_t value, uint8_t **scan,
                                     unsigned length) {
    while (length != 0) {
      *scan += 1;
      if (**scan != value) {
        return 0;
      }
      length--;
    }
    return 1;
  }

  static block_state deflate_rle(deflate_state * stream_state, int flush) {
    int bflush = 0;
    uint32_t prev = 0;
    uint8_t *scan = 0;
    uint8_t *strend = 0;

    for (;;) {

      if (stream_state->lookahead <= MAX_MATCH) {
        fill_window(stream_state);
        if (stream_state->lookahead <= MAX_MATCH && flush == Z_NO_FLUSH) {
          return need_more;
        }
        if (stream_state->lookahead == 0) {
          break;
        }
      }

      stream_state->match_length = 0;
      if (stream_state->lookahead >= ACTUAL_MIN_MATCH &&
          stream_state->strstart > 0) {
        scan = stream_state->window + stream_state->strstart - 1;
        prev = *scan;
        if (next_run_matches(prev, &scan, 3U)) {
          strend = stream_state->window + stream_state->strstart + MAX_MATCH;
          do {
          } while (next_run_matches(prev, &scan, 8U) && scan < strend);
          stream_state->match_length = MAX_MATCH - (int)(strend - scan);
          if (stream_state->match_length > stream_state->lookahead) {
            stream_state->match_length = stream_state->lookahead;
          }
        }
        Assert(scan <= stream_state->window +
                           (uint32_t)(stream_state->window_size - 1),
               "wild scan");
      }

      if (stream_state->match_length >= ACTUAL_MIN_MATCH) {
        check_match(stream_state, stream_state->strstart,
                    stream_state->strstart - 1, stream_state->match_length);

        _tr_tally_dist(stream_state, 1, stream_state->match_length - MIN_MATCH,
                       bflush);

        stream_state->lookahead -= stream_state->match_length;
        stream_state->strstart += stream_state->match_length;
        stream_state->match_length = 0;
      } else {

        Tracevv((stderr, "%c", stream_state->window[stream_state->strstart]));
        _tr_tally_lit(stream_state,
                      stream_state->window[stream_state->strstart], bflush);
        stream_state->lookahead--;
        stream_state->strstart++;
      }
      if (bflush)
        FLUSH_BLOCK(stream_state, 0);
    }
    return finish_block(stream_state, (finish_block_args){flush, 0, 1});
  }

  static block_state deflate_huff(deflate_state * stream_state, int flush) {
    int bflush = 0;

    for (;;) {

      if (stream_state->lookahead == 0) {
        fill_window(stream_state);
        if (stream_state->lookahead == 0) {
          if (flush == Z_NO_FLUSH) {
            return need_more;
          }
          break;
        }
      }

      stream_state->match_length = 0;
      Tracevv((stderr, "%c", stream_state->window[stream_state->strstart]));
      _tr_tally_lit(stream_state, stream_state->window[stream_state->strstart],
                    bflush);
      stream_state->lookahead--;
      stream_state->strstart++;
      if (bflush)
        FLUSH_BLOCK(stream_state, 0);
    }
    stream_state->insert = 0;
    if (flush == Z_FINISH) {
      FLUSH_BLOCK(stream_state, 1);
      return finish_done;
    }
    if (stream_state->sym_next)
      FLUSH_BLOCK(stream_state, 0);
    return block_done;
  }
