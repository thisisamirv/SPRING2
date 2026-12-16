// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error): vendor compression/C code — rewrite would break hot paths / ABI

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2012 Ilya Grebnov <ilya.grebnov@gmail.com>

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

/* SPRING2 keep: legacy file-based BSC_str_array_decompress only. */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "libbsc/bsc.h"
#include "libbsc/filters.h"
#include "libbsc/libbsc.h"
#include "libbsc/platform.h"
#include <stdexcept>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace spring {
namespace bsc {
namespace {

#pragma pack(push, 1)
struct BSC_BLOCK_HEADER {
  signed char recordSize;
  signed char sortingContexts;
};
#pragma pack(pop)

#define BSC_FSEEK fseek
#define BSC_FTELL ftell
#define BSC_FILEOFFSET long

struct FileCloser {
  FILE *f = nullptr;
  explicit FileCloser(FILE *fp) : f(fp) {}
  ~FileCloser() {
    if (f != nullptr) {
      fclose(f);
}
  }
  FileCloser(const FileCloser &) = delete;
  FileCloser &operator=(const FileCloser &) = delete;
};

int paramFeatures() {
  return LIBBSC_FEATURE_FASTMODE | LIBBSC_FEATURE_MULTITHREADING;
}

void write_str_array(unsigned char *buf, int bsize, std::string *str_array,
                     uint32_t size_str_array, uint32_t *str_lengths,
                     uint32_t &pos_in_str_array, uint32_t &pos_in_current_str) {
  int bytes_read = 0;
  while (true) {
    if (bytes_read == bsize) {
      break;
}
    if (pos_in_current_str == str_lengths[pos_in_str_array]) {
      pos_in_str_array++;
      pos_in_current_str = 0;
      if (pos_in_str_array >= size_str_array && bytes_read < bsize) {
        throw std::runtime_error(
            "BSC decompression error - string array not large enough.");
      }
      str_array[pos_in_str_array].resize(str_lengths[pos_in_str_array]);
    }

    if (str_lengths[pos_in_str_array] - pos_in_current_str <=
        (uint32_t)(bsize - bytes_read)) {
      memcpy(&str_array[pos_in_str_array][pos_in_current_str], buf + bytes_read,
             str_lengths[pos_in_str_array] - pos_in_current_str);
      bytes_read += str_lengths[pos_in_str_array] - pos_in_current_str;
      pos_in_current_str = str_lengths[pos_in_str_array];
    } else {
      memcpy(&str_array[pos_in_str_array][pos_in_current_str], buf + bytes_read,
             bsize - bytes_read);
      pos_in_current_str += bsize - bytes_read;
      bytes_read = bsize;
    }
  }
}

void Decompression(const char *infile, std::string *str_array,
                   uint32_t size_str_array, uint32_t *str_lengths) {
  uint32_t pos_in_str_array = 0;
  uint32_t pos_in_current_str = 0;
  str_array[0].resize(str_lengths[0]);

  FILE *fInput = fopen(infile, "rb");
  if (fInput == nullptr) {
    fprintf(stderr, "Can't open input file: %s!\n", infile);
    throw std::runtime_error("BSC error.");
  }
  FileCloser input_guard(fInput);

  if (BSC_FSEEK(fInput, 0, SEEK_END)) {
    fprintf(stderr, "IO error on file: %s!\n", infile);
    throw std::runtime_error("BSC error.");
  }

  BSC_FILEOFFSET fileSize = BSC_FTELL(fInput);
  if (fileSize < 0) {
    fprintf(stderr, "IO error on file: %s!\n", infile);
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_SET)) {
    fprintf(stderr, "IO error on file: %s!\n", infile);
    throw std::runtime_error("BSC error.");
  }

  int nBlocks = 0;
  if (fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    fprintf(stderr, "This is not bsc archive!\n");
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  unsigned char *buffer = nullptr;

  while (true) {
    signed char sortingContexts = 0;
    signed char recordSize = 0;
    int blockSize = 0;
    int dataSize = 0;

    if ((feof(fInput) == 0) && (BSC_FTELL(fInput) != fileSize)) {
      BSC_BLOCK_HEADER header = {0, 0};
      if (fread(&header, sizeof(BSC_BLOCK_HEADER), 1, fInput) != 1) {
        fprintf(stderr, "\nUnexpected end of file: %s!\n", infile);
        throw std::runtime_error("BSC error.");
      }

      recordSize = header.recordSize;
      if (recordSize < 1) {
        fprintf(stderr,
                "\nThis is not bsc archive or invalid compression method!\n");
        throw std::runtime_error("BSC error.");
      }

      sortingContexts = header.sortingContexts;
      if ((sortingContexts != LIBBSC_CONTEXTS_FOLLOWING) &&
          (sortingContexts != LIBBSC_CONTEXTS_PRECEDING)) {
        fprintf(stderr,
                "\nThis is not bsc archive or invalid compression method!\n");
        throw std::runtime_error("BSC error.");
      }

      unsigned char bscBlockHeader[LIBBSC_HEADER_SIZE];
      if (fread(bscBlockHeader, LIBBSC_HEADER_SIZE, 1, fInput) != 1) {
        fprintf(stderr, "\nUnexpected end of file: %s!\n", infile);
        throw std::runtime_error("BSC error.");
      }

      if (bsc_block_info(bscBlockHeader, LIBBSC_HEADER_SIZE, &blockSize,
                         &dataSize, paramFeatures()) != LIBBSC_NO_ERROR) {
        fprintf(stderr,
                "\nThis is not bsc archive or invalid compression method!\n");
        throw std::runtime_error("BSC error.");
      }

      if ((blockSize > bufferSize) || (dataSize > bufferSize)) {
        if (blockSize > bufferSize) {
          bufferSize = blockSize;
}
        if (dataSize > bufferSize) {
          bufferSize = dataSize;
}

        if (buffer != nullptr) {
          bsc_free(buffer);
}
        buffer = (unsigned char *)bsc_malloc(bufferSize);
      }

      if (buffer == nullptr) {
        fprintf(stderr,
                "\nNot enough memory! Please check README file for more "
                "information.\n");
        throw std::runtime_error("BSC error.");
      }

      memcpy(buffer, bscBlockHeader, LIBBSC_HEADER_SIZE);

      if (fread(buffer + LIBBSC_HEADER_SIZE, blockSize - LIBBSC_HEADER_SIZE, 1,
                fInput) != 1) {
        fprintf(stderr, "\nUnexpected end of file: %s!\n", infile);
        throw std::runtime_error("BSC error.");
      }
    }

    if (dataSize == 0) {
      break;
}

    int result =
        bsc_decompress(buffer, blockSize, buffer, dataSize, paramFeatures());
    if (result < LIBBSC_NO_ERROR) {
      switch (result) {
      case LIBBSC_DATA_CORRUPT:
        fprintf(stderr, "\nThe compressed data is corrupted!\n");
        break;
      case LIBBSC_NOT_ENOUGH_MEMORY:
        fprintf(stderr, "\nNot enough memory! Please check README file for "
                        "more information.\n");
        break;
      default:
        fprintf(stderr,
                "\nInternal program error, please contact the author!\n");
      }
      throw std::runtime_error("BSC error.");
    }

    if (sortingContexts == LIBBSC_CONTEXTS_PRECEDING) {
      result = bsc_reverse_block(buffer, dataSize, paramFeatures());
      if (result != LIBBSC_NO_ERROR) {
        fprintf(stderr,
                "\nInternal program error, please contact the author!\n");
        throw std::runtime_error("BSC error.");
      }
    }

    if (recordSize > 1) {
      result =
          bsc_reorder_reverse(buffer, dataSize, recordSize, paramFeatures());
      if (result != LIBBSC_NO_ERROR) {
        switch (result) {
        case LIBBSC_NOT_ENOUGH_MEMORY:
          fprintf(stderr, "\nNot enough memory! Please check README file for "
                          "more information.\n");
          break;
        default:
          fprintf(stderr,
                  "\nInternal program error, please contact the author!\n");
        }
        throw std::runtime_error("BSC error.");
      }
    }

    write_str_array(buffer, dataSize, str_array, size_str_array, str_lengths,
                    pos_in_str_array, pos_in_current_str);
  }

  if (buffer != nullptr) {
    bsc_free(buffer);
}
}

} // namespace

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param) {
  if (bsc_init(paramFeatures()) != LIBBSC_NO_ERROR) {
    fprintf(stderr, "\nInternal program error, please contact the author!\n");
    throw std::runtime_error("BSC error.");
  }
  Decompression(infile, str_array_param, size_str_array_param,
                str_lengths_param);
}

} // namespace bsc
} // namespace spring
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
