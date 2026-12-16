// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error):
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * gzip_compress.c - compress with a gzip wrapper
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#include "lib_common.h"

#include "deflate_compress.h"
#include "gzip_constants.h"

LIBDEFLATEAPI size_t libdeflate_gzip_compress(struct libdeflate_compressor *c,
                                              const void *in, size_t in_nbytes,
                                              void *out,
                                              size_t out_nbytes_avail) {
  u8 *out_next = out;
  unsigned compression_level = 0;
  u8 xfl = 0;
  size_t deflate_size = 0;

  if (out_nbytes_avail <= GZIP_MIN_OVERHEAD) {
    return 0;
  }

  *out_next++ = GZIP_ID1;

  *out_next++ = GZIP_ID2;

  *out_next++ = GZIP_CM_DEFLATE;

  *out_next++ = 0;

  put_unaligned_le32(GZIP_MTIME_UNAVAILABLE, out_next);
  out_next += 4;

  xfl = 0;
  compression_level = libdeflate_get_compression_level(c);
  if (compression_level < 2) {
    xfl |= GZIP_XFL_FASTEST_COMPRESSION;
  } else if (compression_level >= 8) {
    xfl |= GZIP_XFL_SLOWEST_COMPRESSION;
  }
  *out_next++ = xfl;

  *out_next++ = GZIP_OS_UNKNOWN;

  deflate_size = libdeflate_deflate_compress(
      c, in, in_nbytes, out_next, out_nbytes_avail - GZIP_MIN_OVERHEAD);
  if (deflate_size == 0) {
    return 0;
  }
  out_next += deflate_size;

  put_unaligned_le32(libdeflate_crc32(0, in, in_nbytes), out_next);
  out_next += 4;

  put_unaligned_le32((u32)in_nbytes, out_next);
  out_next += 4;

  return out_next - (u8 *)out;
}

LIBDEFLATEAPI size_t libdeflate_gzip_compress_bound(
    struct libdeflate_compressor *c, size_t in_nbytes) {
  return GZIP_MIN_OVERHEAD + libdeflate_deflate_compress_bound(c, in_nbytes);
}
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
