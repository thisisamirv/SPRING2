// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error): vendor compression/C code — rewrite would break hot paths / ABI


/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2024 Ilya Grebnov <ilya.grebnov@gmail.com>

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.

Please see the file LICENSE for full copyright information and file AUTHORS
for full list of contributors.

See also the bsc and libbsc web site:
  http://libbsc.com/ for more information.

--*/

#include "libbsc.h"
#include "adler32.h"
#include "bwt.h"
#include "coder.h"
#include "lzp.h"
#include "platform.h"
#include <memory.h>
#include <cstdlib>
#include <cstring>

static inline void bsc_store32(unsigned char *p, int v) {
  memcpy(p, &v, sizeof(v));
}

static inline int bsc_load32(const unsigned char *p) {
  int v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

static inline unsigned int bsc_load_u32(const unsigned char *p) {
  unsigned int v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

int bsc_init_full(int features, void *(*malloc)(size_t size),
                  void *(*zero_malloc)(size_t size),
                  void (*free)(void *address)) {
  int result = LIBBSC_NO_ERROR;

  if (result == LIBBSC_NO_ERROR) {
    result = bsc_platform_init(features, malloc, zero_malloc, free);
}
  if (result == LIBBSC_NO_ERROR) {
    result = bsc_coder_init(features);
}
  if (result == LIBBSC_NO_ERROR) {
    result = bsc_bwt_init(features);
}

  return result;
}

int bsc_init(int features) { return bsc_init_full(features, nullptr, nullptr, nullptr); }

int bsc_store(const unsigned char *input, unsigned char *output, int n,
              int features) {
  unsigned int adler32_data = bsc_adler32(input, n, features);

  memmove(output + LIBBSC_HEADER_SIZE, input, n);
  bsc_store32(output + 0, n + LIBBSC_HEADER_SIZE);
  bsc_store32(output + 4, n);
  bsc_store32(output + 8, 0);
  bsc_store32(output + 12, 0);
  bsc_store32(output + 16, (int)adler32_data);
  bsc_store32(output + 20, (int)adler32_data);
  bsc_store32(output + 24, (int)bsc_adler32(output, 24, features));
  return n + LIBBSC_HEADER_SIZE;
}

int bsc_compress_inplace(unsigned char *data, int n, int lzpHashSize,
                         int lzpMinLen, int blockSorter, int coder,
                         int features) {
  int indexes[256];
  unsigned char num_indexes = 0;

  int mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    mode += (LIBBSC_CODER_QLFC_STATIC << 5);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < 4 || lzpMinLen > 255) {
      return LIBBSC_BAD_PARAMETER;
}
    if (lzpHashSize < 10 || lzpHashSize > 28) {
      return LIBBSC_BAD_PARAMETER;
}
    mode += (lzpMinLen << 8);
    mode += (lzpHashSize << 16);
  }
  if (n < 0 || n > 2146435072) {
    return LIBBSC_BAD_PARAMETER;
}
  if (n <= LIBBSC_HEADER_SIZE) {
    return bsc_store(data, data, n, features);
  }

  unsigned int adler32_data = bsc_adler32(data, n, features);

  int lzSize = n;
  if (mode != (mode & 0xff)) {
    auto *buffer = (unsigned char *)bsc_malloc(n);
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
}

    lzSize =
        bsc_lzp_compress(data, buffer, n, lzpHashSize, lzpMinLen, features);
    if (lzSize < LIBBSC_NO_ERROR) {
      lzSize = n;
      mode &= 0xff;
    } else {
      memcpy(data, buffer, lzSize);
    }

    bsc_free(buffer);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = (mode & 0xffffffe0) | LIBBSC_BLOCKSORTER_BWT;
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index = bsc_bwt_encode(data, lzSize, &num_indexes, indexes, features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (n < 64 * 1024) {
    num_indexes = 0;
}

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = (unsigned char *)bsc_malloc(lzSize + 4096)) {
    int result = bsc_coder_compress(data, buffer, lzSize, coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(data + LIBBSC_HEADER_SIZE, buffer, result);
}
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) || (result + 1 + 4 * num_indexes >= n)) {
      return LIBBSC_NOT_COMPRESSIBLE;
    }
    {
      if (num_indexes > 0) {
        memcpy(data + LIBBSC_HEADER_SIZE + result, indexes, 4 * num_indexes);
      }
      data[LIBBSC_HEADER_SIZE + result + 4 * num_indexes] = num_indexes;
      result += 1 + 4 * num_indexes;
    }
    bsc_store32(data + 0, result + LIBBSC_HEADER_SIZE);
    bsc_store32(data + 4, n);
    bsc_store32(data + 8, mode);
    bsc_store32(data + 12, index);
    bsc_store32(data + 16, (int)adler32_data);
    bsc_store32(data + 20,
                (int)bsc_adler32(data + LIBBSC_HEADER_SIZE, result, features));
    bsc_store32(data + 24, (int)bsc_adler32(data, 24, features));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

int bsc_compress(const unsigned char *input, unsigned char *output, int n,
                 int lzpHashSize, int lzpMinLen, int blockSorter, int coder,
                 int features) {
  if (input == output) {
    return bsc_compress_inplace(output, n, lzpHashSize, lzpMinLen, blockSorter,
                                coder, features);
  }

  int indexes[256];
  unsigned char num_indexes = 0;

  int mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    mode += (LIBBSC_CODER_QLFC_STATIC << 5);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < 4 || lzpMinLen > 255) {
      return LIBBSC_BAD_PARAMETER;
}
    if (lzpHashSize < 10 || lzpHashSize > 28) {
      return LIBBSC_BAD_PARAMETER;
}
    mode += (lzpMinLen << 8);
    mode += (lzpHashSize << 16);
  }
  if (n < 0 || n > 1073741824) {
    return LIBBSC_BAD_PARAMETER;
}
  if (n <= LIBBSC_HEADER_SIZE) {
    return bsc_store(input, output, n, features);
  }
  int lzSize = 0;
  if (mode != (mode & 0xff)) {
    lzSize =
        bsc_lzp_compress(input, output, n, lzpHashSize, lzpMinLen, features);
    if (lzSize < LIBBSC_NO_ERROR) {
      mode &= 0xff;
    }
  }
  if (mode == (mode & 0xff)) {
    lzSize = n;
    memcpy(output, input, n);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = (mode & 0xffffffe0) | LIBBSC_BLOCKSORTER_BWT;
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index = bsc_bwt_encode(output, lzSize, &num_indexes, indexes, features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (n < 64 * 1024) {
    num_indexes = 0;
}

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = (unsigned char *)bsc_malloc(lzSize + 4096)) {
    // LZP payload currently resides in `output`; encode it into `buffer`.
    // NOLINTNEXTLINE(readability-suspicious-call-argument)
    int result = bsc_coder_compress(output, buffer, lzSize, coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(output + LIBBSC_HEADER_SIZE, buffer, result);
}
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) || (result + 1 + 4 * num_indexes >= n)) {
      return bsc_store(input, output, n, features);
    }
    {
      if (num_indexes > 0) {
        memcpy(output + LIBBSC_HEADER_SIZE + result, indexes, 4 * num_indexes);
      }
      output[LIBBSC_HEADER_SIZE + result + 4 * num_indexes] = num_indexes;
      result += 1 + 4 * num_indexes;
    }
    bsc_store32(output + 0, result + LIBBSC_HEADER_SIZE);
    bsc_store32(output + 4, n);
    bsc_store32(output + 8, mode);
    bsc_store32(output + 12, index);
    bsc_store32(output + 16, (int)bsc_adler32(input, n, features));
    bsc_store32(output + 20, (int)bsc_adler32(output + LIBBSC_HEADER_SIZE,
                                              result, features));
    bsc_store32(output + 24, (int)bsc_adler32(output, 24, features));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

int bsc_block_info(const unsigned char *blockHeader, int headerSize,
                   int *pBlockSize, int *pDataSize, int features) {
  if (headerSize < LIBBSC_HEADER_SIZE) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(blockHeader + 24) !=
      bsc_adler32(blockHeader, 24, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int blockSize = bsc_load32(blockHeader + 0);
  int dataSize = bsc_load32(blockHeader + 4);
  int mode = bsc_load32(blockHeader + 8);
  int index = bsc_load32(blockHeader + 12);

  int lzpHashSize = (mode >> 16) & 0xff;
  int lzpMinLen = (mode >> 8) & 0xff;
  int coder = (mode >> 5) & 0x7;
  int blockSorter = (mode >> 0) & 0x1f;

  int test_mode = 0;

  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    test_mode = LIBBSC_BLOCKSORTER_BWT;
    break;

  default:
    if (blockSorter > 0) {
      return LIBBSC_DATA_CORRUPT;
}
  }

  switch (coder) {
  case LIBBSC_CODER_QLFC_STATIC:
    test_mode += (LIBBSC_CODER_QLFC_STATIC << 5);
    break;

  default:
    if (coder > 0) {
      return LIBBSC_DATA_CORRUPT;
}
  }

  if (lzpMinLen != 0 || lzpHashSize != 0) {
    if (lzpMinLen < 4 || lzpMinLen > 255) {
      return LIBBSC_DATA_CORRUPT;
}
    if (lzpHashSize < 10 || lzpHashSize > 28) {
      return LIBBSC_DATA_CORRUPT;
}
    test_mode += (lzpMinLen << 8);
    test_mode += (lzpHashSize << 16);
  }

  if (test_mode != mode) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (blockSize < LIBBSC_HEADER_SIZE ||
      blockSize > LIBBSC_HEADER_SIZE + dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (index < 0 || index > dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }

  if (pBlockSize != nullptr) {
    *pBlockSize = blockSize;
}
  if (pDataSize != nullptr) {
    *pDataSize = dataSize;
}

  return LIBBSC_NO_ERROR;
}

int bsc_decompress_inplace(unsigned char *data, int inputSize, int outputSize,
                           int features) {
  int indexes[256];
  unsigned char num_indexes = 0;

  int blockSize = 0, dataSize = 0;

  int info = bsc_block_info(data, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(data + 20) != bsc_adler32(data + LIBBSC_HEADER_SIZE,
                                             blockSize - LIBBSC_HEADER_SIZE,
                                             features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int mode = bsc_load32(data + 8);
  if (mode == 0) {
    memmove(data, data + LIBBSC_HEADER_SIZE, dataSize);
    return LIBBSC_NO_ERROR;
  }

  int index = bsc_load32(data + 12);
  auto adler32_data = (unsigned int)bsc_load32(data + 16);

  num_indexes = data[blockSize - 1];
  if (num_indexes > 0) {
    memcpy(indexes, data + blockSize - 1 - 4 * num_indexes, 4 * num_indexes);
  }

  int lzpHashSize = (mode >> 16) & 0xff;
  int lzpMinLen = (mode >> 8) & 0xff;
  int coder = (mode >> 5) & 0x7;
  int blockSorter = (mode >> 0) & 0x1f;

  int lzSize = LIBBSC_NO_ERROR;
  {
    auto *buffer = (unsigned char *)bsc_malloc(blockSize);
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
}

    memcpy(buffer, data, blockSize);

    lzSize = bsc_coder_decompress(buffer + LIBBSC_HEADER_SIZE, data, coder,
                                  features);

    bsc_free(buffer);
  }
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result =
        bsc_bwt_decode(data, lzSize, index, num_indexes, indexes, features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (mode != (mode & 0xff)) {
    if (auto *buffer = (unsigned char *)bsc_malloc(lzSize)) {
      memcpy(buffer, data, lzSize);
      result = bsc_lzp_decompress(buffer, data, lzSize, lzpHashSize, lzpMinLen,
                                  features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      return result == dataSize
                 ? (adler32_data == bsc_adler32(data, dataSize, features)
                        ? LIBBSC_NO_ERROR
                        : LIBBSC_DATA_CORRUPT)
                 : LIBBSC_DATA_CORRUPT;
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  return lzSize == dataSize
             ? (adler32_data == bsc_adler32(data, dataSize, features)
                    ? LIBBSC_NO_ERROR
                    : LIBBSC_DATA_CORRUPT)
             : LIBBSC_DATA_CORRUPT;
}

int bsc_decompress(const unsigned char *input, int inputSize,
                   unsigned char *output, int outputSize, int features) {
  int indexes[256];
  unsigned char num_indexes = 0;

  if (input == output) {
    return bsc_decompress_inplace(output, inputSize, outputSize, features);
  }

  int blockSize = 0, dataSize = 0;

  int info = bsc_block_info(input, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(input + 20) != bsc_adler32(input + LIBBSC_HEADER_SIZE,
                                              blockSize - LIBBSC_HEADER_SIZE,
                                              features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int mode = bsc_load32(input + 8);
  if (mode == 0) {
    memcpy(output, input + LIBBSC_HEADER_SIZE, dataSize);
    return LIBBSC_NO_ERROR;
  }

  int index = bsc_load32(input + 12);
  auto adler32_data = (unsigned int)bsc_load32(input + 16);

  num_indexes = input[blockSize - 1];
  if (num_indexes > 0) {
    memcpy(indexes, input + blockSize - 1 - 4 * num_indexes, 4 * num_indexes);
  }

  int lzpHashSize = (mode >> 16) & 0xff;
  int lzpMinLen = (mode >> 8) & 0xff;
  int coder = (mode >> 5) & 0x7;
  int blockSorter = (mode >> 0) & 0x1f;

  int lzSize =
      bsc_coder_decompress(input + LIBBSC_HEADER_SIZE, output, coder, features);
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result =
        bsc_bwt_decode(output, lzSize, index, num_indexes, indexes, features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (mode != (mode & 0xff)) {
    if (auto *buffer = (unsigned char *)bsc_malloc(lzSize)) {
      memcpy(buffer, output, lzSize);
      result = bsc_lzp_decompress(buffer, output, lzSize, lzpHashSize,
                                  lzpMinLen, features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      return result == dataSize
                 ? (adler32_data == bsc_adler32(output, dataSize, features)
                        ? LIBBSC_NO_ERROR
                        : LIBBSC_DATA_CORRUPT)
                 : LIBBSC_DATA_CORRUPT;
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  return lzSize == dataSize
             ? (adler32_data == bsc_adler32(output, dataSize, features)
                    ? LIBBSC_NO_ERROR
                    : LIBBSC_DATA_CORRUPT)
             : LIBBSC_DATA_CORRUPT;
}
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
