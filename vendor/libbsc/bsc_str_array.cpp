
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
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

namespace spring::bsc {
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

auto paramFeatures() -> int {
  return static_cast<int>(static_cast<unsigned>(LIBBSC_FEATURE_FASTMODE) |
                          static_cast<unsigned>(LIBBSC_FEATURE_MULTITHREADING));
}

struct BSC_BLOCK {
  signed char recordSize = 0;
  signed char sortingContexts = 0;
  int blockSize = 0;
  int dataSize = 0;
};

auto read_block(FILE *input, const char *infile, BSC_FILEOFFSET fileSize,
                int &bufferSize,
                std::unique_ptr<unsigned char, decltype(&bsc_free)> &buffer)
    -> BSC_BLOCK {
  BSC_BLOCK block;
  if ((feof(input) != 0) || (BSC_FTELL(input) == fileSize)) {
    return block;
  }

  BSC_BLOCK_HEADER header = {.recordSize = 0, .sortingContexts = 0};
  if (fread(&header, sizeof(BSC_BLOCK_HEADER), 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  block.recordSize = header.recordSize;
  if (block.recordSize < 1) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  block.sortingContexts = header.sortingContexts;
  if ((block.sortingContexts != LIBBSC_CONTEXTS_FOLLOWING) &&
      (block.sortingContexts != LIBBSC_CONTEXTS_PRECEDING)) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  std::array<unsigned char, LIBBSC_HEADER_SIZE> bscBlockHeader{};
  if (fread(bscBlockHeader.data(), LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (bsc_block_info(bscBlockHeader.data(), LIBBSC_HEADER_SIZE,
                     &block.blockSize, &block.dataSize,
                     paramFeatures()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nThis is not bsc archive or invalid compression method!\n";
    throw std::runtime_error("BSC error.");
  }

  if ((block.blockSize > bufferSize) || (block.dataSize > bufferSize)) {
    bufferSize = std::max({bufferSize, block.blockSize, block.dataSize});
    buffer.reset(static_cast<unsigned char *>(bsc_malloc(bufferSize)));
  }

  if (buffer == nullptr) {
    std::cerr << "\nNot enough memory! Please check README file for more "
                 "information.\n";
    throw std::runtime_error("BSC error.");
  }

  memcpy(buffer.get(), bscBlockHeader.data(), LIBBSC_HEADER_SIZE);
  if (fread(std::next(buffer.get(), LIBBSC_HEADER_SIZE),
            block.blockSize - LIBBSC_HEADER_SIZE, 1, input) != 1) {
    std::cerr << "\nUnexpected end of file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }
  return block;
}

void decompress_block(const BSC_BLOCK &block, unsigned char *buffer) {
  int result = bsc_decompress(buffer, block.blockSize, buffer, block.dataSize,
                              paramFeatures());
  if (result < LIBBSC_NO_ERROR) {
    switch (result) {
    case LIBBSC_DATA_CORRUPT:
      std::cerr << "\nThe compressed data is corrupted!\n";
      break;
    case LIBBSC_NOT_ENOUGH_MEMORY:
      std::cerr << "\nNot enough memory! Please check README file for "
                   "more information.\n";
      break;
    default:
      std::cerr << "\nInternal program error, please contact the author!\n";
    }
    throw std::runtime_error("BSC error.");
  }

  if (block.sortingContexts == LIBBSC_CONTEXTS_PRECEDING) {
    result = bsc_reverse_block(buffer, block.dataSize, paramFeatures());
    if (result != LIBBSC_NO_ERROR) {
      std::cerr << "\nInternal program error, please contact the author!\n";
      throw std::runtime_error("BSC error.");
    }
  }

  if (block.recordSize > 1) {
    result = bsc_reorder_reverse(buffer, block.dataSize, block.recordSize,
                                 paramFeatures());
    if (result != LIBBSC_NO_ERROR) {
      switch (result) {
      case LIBBSC_NOT_ENOUGH_MEMORY:
        std::cerr << "\nNot enough memory! Please check README file for "
                     "more information.\n";
        break;
      default:
        std::cerr << "\nInternal program error, please contact the author!\n";
      }
      throw std::runtime_error("BSC error.");
    }
  }
}

void write_str_array(std::span<const unsigned char> input,
                     std::span<std::string> strings,
                     std::span<const uint32_t> lengths,
                     std::size_t &string_index, std::size_t &string_offset) {
  std::size_t bytes_read = 0;
  while (bytes_read < input.size()) {
    while (string_index < lengths.size() &&
           string_offset ==
               *std::next(lengths.begin(),
                          static_cast<std::ptrdiff_t>(string_index))) {
      ++string_index;
      string_offset = 0;
      if (string_index >= strings.size() && bytes_read < input.size()) {
        throw std::runtime_error(
            "BSC decompression error - string array not large enough.");
      }
    }

    if (string_index >= strings.size()) {
      throw std::runtime_error(
          "BSC decompression error - string array not large enough.");
    }

    const std::size_t string_length =
        *std::next(lengths.begin(), static_cast<std::ptrdiff_t>(string_index));
    std::string &current_string =
        *std::next(strings.begin(), static_cast<std::ptrdiff_t>(string_index));
    current_string.resize(string_length);

    const std::size_t bytes_to_copy =
        std::min(string_length - string_offset, input.size() - bytes_read);
    std::copy_n(
        std::next(input.begin(), static_cast<std::ptrdiff_t>(bytes_read)),
        bytes_to_copy,
        std::next(current_string.begin(),
                  static_cast<std::ptrdiff_t>(string_offset)));
    bytes_read += bytes_to_copy;
    string_offset += bytes_to_copy;
  }
}

void Decompression(const char *infile, std::span<std::string> strings,
                   std::span<const uint32_t> lengths) {
  if (strings.empty() || lengths.empty()) {
    throw std::runtime_error(
        "BSC decompression error - string array not large enough.");
  }

  std::size_t string_index = 0;
  std::size_t string_offset = 0;
  strings.front().resize(lengths.front());

  const std::unique_ptr<FILE, int (*)(FILE *)> input_guard(fopen(infile, "rb"),
                                                           &fclose);
  FILE *fInput = input_guard.get();
  if (fInput == nullptr) {
    std::cerr << "Can't open input file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_END)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  BSC_FILEOFFSET const fileSize = BSC_FTELL(fInput);
  if (fileSize < 0) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  if (BSC_FSEEK(fInput, 0, SEEK_SET)) {
    std::cerr << "IO error on file: " << infile << "!\n";
    throw std::runtime_error("BSC error.");
  }

  int nBlocks = 0;
  if (fread(&nBlocks, sizeof(nBlocks), 1, fInput) != 1) {
    std::cerr << "This is not bsc archive!\n";
    throw std::runtime_error("BSC error.");
  }

  int bufferSize = -1;
  std::unique_ptr<unsigned char, decltype(&bsc_free)> buffer(nullptr,
                                                             &bsc_free);

  while (true) {
    const BSC_BLOCK block =
        read_block(fInput, infile, fileSize, bufferSize, buffer);
    if (block.dataSize == 0) {
      break;
    }

    decompress_block(block, buffer.get());
    write_str_array(std::span<const unsigned char>(
                        buffer.get(), static_cast<std::size_t>(block.dataSize)),
                    strings, lengths, string_index, string_offset);
  }
}

} // namespace

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param) {
  if (bsc_init(paramFeatures()) != LIBBSC_NO_ERROR) {
    std::cerr << "\nInternal program error, please contact the author!\n";
    throw std::runtime_error("BSC error.");
  }
  Decompression(
      infile, std::span<std::string>(str_array_param, size_str_array_param),
      std::span<const uint32_t>(str_lengths_param, size_str_array_param));
}

} // namespace spring::bsc
