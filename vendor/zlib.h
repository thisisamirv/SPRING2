/* SPRING2: amalgamated with zconf.h. */
/* zlib.h -- interface of the 'zlib' general purpose compression library
  version 1.2.8, April 28th, 2013

  Copyright (C) 1995-2023 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Jean-loup Gailly        Mark Adler
  jloup@gzip.org          madler@alumni.caltech.edu
*/

#ifndef ZLIB_H
#define ZLIB_H

/* zconf.h -- configuration of the zlib compression library
 * Copyright (C) 1995-2016 Jean-loup Gailly, Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 * Pruned for SPRING2: drop unused Z_PREFIX renames, ancient SYS16BIT/MVS
 * maps, and unused DLL helper variants.
 */

#ifndef ZCONF_H
#define ZCONF_H
#include <stdint.h>

#if defined(_WIN32) || defined(_WIN32_WCE) || defined(__WIN32__)
#ifndef WIN32
#define WIN32
#endif
#endif

#ifdef __STDC_VERSION__
#ifndef STDC
#define STDC
#endif
#if __STDC_VERSION__ >= 199901L
#ifndef STDC99
#define STDC99
#endif
#endif
#endif
#if !defined(STDC) && (defined(__STDC__) || defined(__cplusplus))
#define STDC
#endif
#if !defined(STDC) && (defined(__GNUC__) || defined(__BORLANDC__))
#define STDC
#endif
#if !defined(STDC) && defined(WIN32)
#define STDC
#endif

#ifndef STDC
#ifndef const
#define const
#endif
#endif

#if defined(ZLIB_CONST) && !defined(z_const)
#define z_const const
#else
#define z_const
#endif

#include <stddef.h>
typedef size_t z_size_t;
#include <sys/types.h>
#ifdef _MSC_VER
typedef intptr_t z_ssize_t;
#else
typedef ssize_t z_ssize_t;
#endif

#ifndef MAX_WBITS
#define MAX_WBITS 15
#endif

#ifndef ZEXTERN
#define ZEXTERN extern
#endif
#ifndef ZEXPORT
#define ZEXPORT
#endif
#ifndef ZEXPORTVA
#define ZEXPORTVA
#endif

#ifndef FAR
#define FAR
#endif

#if !defined(__MACTYPES__)
typedef uint8_t Byte;
#endif
typedef uint32_t uInt;
typedef uint64_t uLong;

typedef Byte FAR Bytef;
typedef char FAR charf;
typedef int FAR intf;
typedef uInt FAR uIntf;
typedef uLong FAR uLongf;

#ifdef STDC
typedef void const *voidpc;
typedef void FAR *voidpf;
typedef void *voidp;
#else
typedef Byte const *voidpc;
typedef Byte FAR *voidpf;
typedef Byte *voidp;
#endif

#include <limits.h>
#if (UINT_MAX == 0xffffffffUL)
#define Z_U4 unsigned
#elif (ULONG_MAX == 0xffffffffUL)
#define Z_U4 unsigned long
#elif (USHRT_MAX == 0xffffffffUL)
#define Z_U4 unsigned short
#endif

#ifdef Z_U4
typedef Z_U4 z_crc_t;
#else
typedef unsigned long z_crc_t;
#endif

#define Z_HAVE_UNISTD_H
#define Z_HAVE_STDARG_H

#ifdef STDC
#include <stdarg.h>
#include <sys/types.h>
#endif

#ifdef _WIN32
#include <io.h>
#include <stddef.h>
#else
#include <unistd.h>
#endif

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

#ifndef z_off_t
#define z_off_t off_t
#endif

#if defined(_WIN32) && !defined(__GNUC__)
#define z_off64_t __int64
#else
#define z_off64_t z_off_t
#endif

#endif

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZLIB_VERSION "1.2.8"
#define ZLIB_VERNUM 0x1280
#define ZLIB_VER_MAJOR 1
#define ZLIB_VER_MINOR 2
#define ZLIB_VER_REVISION 8
#define ZLIB_VER_SUBREVISION 0

typedef voidpf (*alloc_func)(voidpf opaque, uInt items, uInt size);
typedef void (*free_func)(voidpf opaque, voidpf address);

struct internal_state;

typedef struct z_stream_s {
  z_const Bytef *next_in;
  uInt avail_in;
  uLong total_in;

  Bytef *next_out;
  uInt avail_out;
  uLong total_out;

  z_const char *msg;
  struct internal_state FAR *state;

  alloc_func zalloc;
  free_func zfree;
  voidpf opaque;

  int data_type;

  uLong adler;
  uLong reserved;
} z_stream;

typedef z_stream FAR *z_streamp;

#define Z_NO_FLUSH 0
#define Z_FINISH 4
#define Z_BLOCK 5
#define Z_TREES 6

#define Z_OK 0
#define Z_STREAM_END 1
#define Z_NEED_DICT 2
#define Z_ERRNO (-1)
#define Z_STREAM_ERROR (-2)
#define Z_DATA_ERROR (-3)
#define Z_MEM_ERROR (-4)
#define Z_BUF_ERROR (-5)
#define Z_VERSION_ERROR (-6)

#define Z_DEFLATED 8

#define Z_NULL 0

/* Pruned for SPRING2: gzip input, inflate, and uncompress. */

ZEXTERN int ZEXPORT inflate(z_streamp strm, int flush);
ZEXTERN int ZEXPORT inflateEnd(z_streamp strm);

ZEXTERN int ZEXPORT uncompress(Bytef *dest, uLongf *destLen,
                               const Bytef *source, uLong sourceLen);

typedef struct gzFile_s *gzFile;

ZEXTERN int ZEXPORT gzread(gzFile file, voidp buf, unsigned len);
ZEXTERN int ZEXPORT gzclose(gzFile file);
ZEXTERN const char *ZEXPORT gzerror(gzFile file, int *errnum);

ZEXTERN uLong ZEXPORT crc32(uLong crc, const Bytef *buf, uInt len);

ZEXTERN int ZEXPORT inflateInit2_(z_streamp strm, int windowBits,
                                  const char *version, int stream_size);

#define inflateInit2(strm, windowBits)                                         \
  inflateInit2_((strm), (windowBits), ZLIB_VERSION, (int)sizeof(z_stream))

struct gzFile_s {
  unsigned have;
  unsigned char *next;
  z_off64_t pos;
#ifdef __cplusplus
  gzFile_s() : have(0), next(nullptr), pos(0) {}
#endif
};

ZEXTERN gzFile ZEXPORT gzopen(const char *, const char *);
ZEXTERN z_off_t ZEXPORT gzoffset(gzFile);

#ifdef __cplusplus
}
#endif

#endif
