
#ifndef LIBDEFLATE_H
#define LIBDEFLATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LIBDEFLATE_VERSION_STRING "1.25"

struct libdeflate_compressor;

struct libdeflate_compressor *
libdeflate_alloc_compressor(int compression_level);

size_t libdeflate_deflate_compress(struct libdeflate_compressor *compressor,
                                   const void *input_buffer, size_t in_nbytes,
                                   void *out, size_t out_nbytes_avail);

size_t libdeflate_gzip_compress(struct libdeflate_compressor *compressor,
                                const void *input_buffer, size_t in_nbytes,
                                void *out, size_t out_nbytes_avail);

/* Returns SIZE_MAX if the bound is too large to represent. */
size_t libdeflate_gzip_compress_bound(size_t in_nbytes);

void libdeflate_free_compressor(struct libdeflate_compressor *compressor);

uint32_t libdeflate_crc32(uint32_t crc, const void *buffer, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* LIBDEFLATE_H */
