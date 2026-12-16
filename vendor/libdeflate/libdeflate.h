
#ifndef LIBDEFLATE_H
#define LIBDEFLATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LIBDEFLATE_VERSION_MAJOR 1
#define LIBDEFLATE_VERSION_MINOR 25
#define LIBDEFLATE_VERSION_STRING "1.25"

#ifndef LIBDEFLATEAPI
#if defined(LIBDEFLATE_DLL) && (defined(_WIN32) || defined(__CYGWIN__))
#define LIBDEFLATEAPI __declspec(dllimport)
#else
#define LIBDEFLATEAPI
#endif
#endif

struct libdeflate_compressor;

LIBDEFLATEAPI struct libdeflate_compressor *
libdeflate_alloc_compressor(int compression_level);

LIBDEFLATEAPI size_t libdeflate_deflate_compress(
    struct libdeflate_compressor *compressor, const void *in, size_t in_nbytes,
    void *out, size_t out_nbytes_avail);

LIBDEFLATEAPI size_t libdeflate_gzip_compress(
    struct libdeflate_compressor *compressor, const void *in, size_t in_nbytes,
    void *out, size_t out_nbytes_avail);

LIBDEFLATEAPI size_t libdeflate_gzip_compress_bound(
    struct libdeflate_compressor *compressor, size_t in_nbytes);

LIBDEFLATEAPI void
libdeflate_free_compressor(struct libdeflate_compressor *compressor);

LIBDEFLATEAPI uint32_t libdeflate_crc32(uint32_t crc, const void *buffer,
                                        size_t len);

#ifdef __cplusplus
}
#endif

#endif /* LIBDEFLATE_H */
