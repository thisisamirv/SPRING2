// vendor compression/C code — rewrite would break hot paths / ABI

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

/* SPRING2 keep: legacy file-based BSC_decompress only. */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "libbsc/bsc.h"
#include "libbsc/filters.h"
#include "libbsc/libbsc.h"
#include "libbsc/platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace spring {
namespace bsc {
namespace {

#pragma pack(push, 1)
struct BSC_BLOCK_HEADER {
  long long blockOffset;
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

void Decompression(const char *infile, const char *outfile) {
  FILE *fInput = fopen(infile, "rb");
  if (fInput == nullptr) {
    fprintf(stderr, "Can't open input file: %s!\n", infile);
    throw std::runtime_error("BSC error.");
  }
  FileCloser input_guard(fInput);

  FILE *fOutput = fopen(outfile, "wb");
  if (fOutput == nullptr) {
    fprintf(stderr, "Can't create output file: %s!\n", outfile);
    throw std::runtime_error("BSC error.");
  }
  FileCloser output_guard(fOutput);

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
    BSC_FILEOFFSET blockOffset = 0;
    signed char sortingContexts = 0;
    signed char recordSize = 0;
    int blockSize = 0;
    int dataSize = 0;

    if ((feof(fInput) == 0) && (BSC_FTELL(fInput) != fileSize)) {
      BSC_BLOCK_HEADER header = {0, 0, 0};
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

      blockOffset = (BSC_FILEOFFSET)header.blockOffset;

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

    if (BSC_FSEEK(fOutput, blockOffset, SEEK_SET)) {
      fprintf(stderr, "\nIO error on file: %s!\n", outfile);
      throw std::runtime_error("BSC error.");
    }

    if ((int)fwrite(buffer, 1, dataSize, fOutput) != dataSize) {
      fprintf(stderr, "\nIO error on file: %s!\n", outfile);
      throw std::runtime_error("BSC error.");
    }
  }

  if (buffer != nullptr) {
    bsc_free(buffer);
  }

  if (BSC_FSEEK(fOutput, 0, SEEK_END)) {
    fprintf(stderr, "IO error on file: %s!\n", outfile);
    throw std::runtime_error("BSC error.");
  }
}

} // namespace

void BSC_decompress(const char *infile, const char *outfile) {
  if (bsc_init(paramFeatures()) != LIBBSC_NO_ERROR) {
    fprintf(stderr, "\nInternal program error, please contact the author!\n");
    throw std::runtime_error("BSC error.");
  }
  Decompression(infile, outfile);
}

} // namespace bsc
} // namespace spring
