// vendor compression/C code — rewrite would break hot paths / ABI
#include "zconf.h"
#include "zlib.h"

enum {
  BASE = 65521U,
  NMAX = 5552,
};

#define DO1(buf, i)                                                            \
  {                                                                            \
    adler += (buf)[i];                                                         \
    sum2 += adler;                                                             \
  }
#define DO2(buf, i)                                                            \
  DO1(buf, i);                                                                 \
  DO1(buf, (i) + 1);
#define DO4(buf, i)                                                            \
  DO2(buf, i);                                                                 \
  DO2(buf, (i) + 2);
#define DO8(buf, i)                                                            \
  DO4(buf, i);                                                                 \
  DO4(buf, (i) + 4);
#define DO16(buf)                                                              \
  DO8(buf, 0);                                                                 \
  DO8(buf, 8);

#ifdef NO_DIVIDE

#define CHOP(a)                                                                \
  do {                                                                         \
    unsigned long tmp = a >> 16U;                                              \
    a &= 0xffffUL;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
  } while (0)
#define MOD28(a)                                                               \
  do {                                                                         \
    CHOP(a);                                                                   \
    if (a >= BASE)                                                             \
      a -= BASE;                                                               \
  } while (0)
#define MOD(a)                                                                 \
  do {                                                                         \
    CHOP(a);                                                                   \
    MOD28(a);                                                                  \
  } while (0)
#define MOD63(a)                                                               \
  do {                                                                         \
    z_off64_t tmp = a >> 32U;                                                  \
    a &= 0xffffffffLU;                                                         \
    a += (tmp << 8U) - (tmp << 5U) + tmp;                                      \
    tmp = a >> 16U;                                                            \
    a &= 0xffffLU;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
    tmp = a >> 16U;                                                            \
    a &= 0xffffLU;                                                             \
    a += (tmp << 4U) - tmp;                                                    \
    if (a >= BASE)                                                             \
      a -= BASE;                                                               \
  } while (0)
#else
#define MOD(a) a %= BASE
#define MOD28(a) a %= BASE
#define MOD63(a) a %= BASE
#endif

static uLong adler32_z(uLong adler, const Bytef *buf, z_size_t len) {
  unsigned long sum2 = 0;
  unsigned block_count = 0;

  sum2 = (adler >> 16U) & 0xffffU;
  adler &= 0xffffU;

  if (len == 1) {
    adler += buf[0];
    if (adler >= BASE) {
      adler -= BASE;
    }
    sum2 += adler;
    if (sum2 >= BASE) {
      sum2 -= BASE;
    }
    return adler | (sum2 << 16U);
  }

  if (buf == Z_NULL) {
    return 1L;
  }

  if (len < 16) {
    while (len--) {
      adler += *buf++;
      sum2 += adler;
    }
    if (adler >= BASE) {
      adler -= BASE;
    }
    MOD28(sum2);
    return adler | (sum2 << 16U);
  }

  while (len >= NMAX) {
    len -= NMAX;
    block_count = NMAX / 16;
    do {
      DO16(buf);
      buf += 16;
    } while (--block_count);
    MOD(adler);
    MOD(sum2);
  }

  if (len) {
    while (len >= 16) {
      len -= 16;
      DO16(buf);
      buf += 16;
    }
    while (len--) {
      adler += *buf++;
      sum2 += adler;
    }
    MOD(adler);
    MOD(sum2);
  }

  return adler | (sum2 << 16U);
}

uLong ZEXPORT adler32(uLong adler, const Bytef *buf, uInt len) {
  return adler32_z(adler, buf, len);
}
