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

#ifndef MAX_MEM_LEVEL
#define MAX_MEM_LEVEL 9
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
