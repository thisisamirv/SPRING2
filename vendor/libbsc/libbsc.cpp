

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
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace {

template <typename T> auto offset_pointer(T *base, int offset) -> T * {
  return std::next(base, static_cast<std::ptrdiff_t>(offset));
}

inline void bsc_store32(unsigned char *bytes, int value) {
  memcpy(bytes, &value, sizeof(value));
}

inline auto bsc_load32(const unsigned char *bytes) -> int {
  int value = 0;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

inline auto bsc_load_u32(const unsigned char *bytes) -> unsigned int {
  unsigned int value = 0;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

auto has_extended_mode(int mode) -> bool {
  const auto bits = static_cast<unsigned int>(mode);
  return bits != (bits & 0xffU);
}

constexpr unsigned int mode_without_sorter_mask = 0xffffffe0U;

auto verify_data_checksum(const unsigned char *data, int size,
                          unsigned int expected, int features) -> int {
  return expected == bsc_adler32(data, size, features) ? LIBBSC_NO_ERROR
                                                       : LIBBSC_DATA_CORRUPT;
}

} // namespace

auto bsc_init_full(int features, void *(*malloc)(size_t size),
                   void *(*zero_malloc)(size_t size),
                   void (*free)(void *address)) -> int {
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

auto bsc_init(int features) -> int {
  return bsc_init_full(features, nullptr, nullptr, nullptr);
}

auto bsc_store(const unsigned char *input, unsigned char *output, int length,
               int features) -> int {
  unsigned int const adler32_data = bsc_adler32(input, length, features);

  memmove(offset_pointer(output, LIBBSC_HEADER_SIZE), input, length);
  bsc_store32(offset_pointer(output, 0), length + LIBBSC_HEADER_SIZE);
  bsc_store32(offset_pointer(output, 4), length);
  bsc_store32(offset_pointer(output, 8), 0);
  bsc_store32(offset_pointer(output, 12), 0);
  bsc_store32(offset_pointer(output, 16), static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, 20), static_cast<int>(adler32_data));
  bsc_store32(offset_pointer(output, 24),
              static_cast<int>(bsc_adler32(output, 24, features)));
  return length + LIBBSC_HEADER_SIZE;
}

namespace {

struct CompressionParameters {
  int length;
  int lzp_hash_size;
  int lzp_min_length;
  int block_sorter;
  int coder;
  int features;
};

auto bsc_compress_inplace(unsigned char *data,
                          const CompressionParameters &parameters) -> int {
  const int length = parameters.length;
  const int lzp_hash_size = parameters.lzp_hash_size;
  const int lzp_min_length = parameters.lzp_min_length;
  int blockSorter = parameters.block_sorter;
  const int coder = parameters.coder;
  const int features = parameters.features;
  std::array<int, 256> indexes{};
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
    mode += static_cast<int>(static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC)
                             << 5U);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (lzp_min_length != 0 || lzp_hash_size != 0) {
    if (lzp_min_length < 4 || lzp_min_length > 255) {
      return LIBBSC_BAD_PARAMETER;
    }
    if (lzp_hash_size < 10 || lzp_hash_size > 28) {
      return LIBBSC_BAD_PARAMETER;
    }
    mode += static_cast<int>(static_cast<unsigned int>(lzp_min_length) << 8U);
    mode += static_cast<int>(static_cast<unsigned int>(lzp_hash_size) << 16U);
  }
  constexpr int max_block_size = 2146435072;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(data, data, length, features);
  }

  unsigned int const adler32_data = bsc_adler32(data, length, features);

  int lzSize = length;
  if (has_extended_mode(mode)) {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(length));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    lzSize = bsc_lzp_compress(data, buffer, length, lzp_hash_size,
                              lzp_min_length, features);
    if (lzSize < LIBBSC_NO_ERROR) {
      lzSize = length;
      mode = static_cast<int>(static_cast<unsigned int>(mode) & 0xffU);
    } else {
      memcpy(data, buffer, lzSize);
    }

    bsc_free(buffer);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = static_cast<int>(
        (static_cast<unsigned int>(mode) & mode_without_sorter_mask) |
        static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT));
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index =
        bsc_bwt_encode(data, lzSize, &num_indexes, indexes.data(), features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (length < 64 * 1024) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize + 4096))) {
    int result = bsc_coder_compress(data, buffer, lzSize, coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(offset_pointer(data, LIBBSC_HEADER_SIZE), buffer, result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + 1 + (4 * num_indexes) >= length)) {
      return LIBBSC_NOT_COMPRESSIBLE;
    }
    {
      if (num_indexes > 0) {
        memcpy(offset_pointer(data, LIBBSC_HEADER_SIZE + result),
               indexes.data(), static_cast<std::size_t>(4) * num_indexes);
      }
      *offset_pointer(data, LIBBSC_HEADER_SIZE + result + (4 * num_indexes)) =
          num_indexes;
      result += 1 + (4 * num_indexes);
    }
    bsc_store32(offset_pointer(data, 0), result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(data, 4), length);
    bsc_store32(offset_pointer(data, 8), mode);
    bsc_store32(offset_pointer(data, 12), index);
    bsc_store32(offset_pointer(data, 16), static_cast<int>(adler32_data));
    bsc_store32(
        offset_pointer(data, 20),
        static_cast<int>(bsc_adler32(offset_pointer(data, LIBBSC_HEADER_SIZE),
                                     result, features)));
    bsc_store32(offset_pointer(data, 24),
                static_cast<int>(bsc_adler32(data, 24, features)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

} // namespace

auto bsc_compress(const unsigned char *input, unsigned char *output, int length,
                  int lzpHashSize, int lzpMinLen, int blockSorter, int coder,
                  int features) -> int {
  if (input == output) {
    return bsc_compress_inplace(output, CompressionParameters{
                                            .length = length,
                                            .lzp_hash_size = lzpHashSize,
                                            .lzp_min_length = lzpMinLen,
                                            .block_sorter = blockSorter,
                                            .coder = coder,
                                            .features = features,
                                        });
  }

  std::array<int, 256> indexes{};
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
    mode += static_cast<int>(static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC)
                             << 5U);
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
    mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen) << 8U);
    mode += static_cast<int>(static_cast<unsigned int>(lzpHashSize) << 16U);
  }
  constexpr int max_block_size = 1073741824;
  if (length < 0 || length > max_block_size) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= LIBBSC_HEADER_SIZE) {
    return bsc_store(input, output, length, features);
  }
  int lzSize = 0;
  if (has_extended_mode(mode)) {
    lzSize = bsc_lzp_compress(input, output, length, lzpHashSize, lzpMinLen,
                              features);
    if (lzSize < LIBBSC_NO_ERROR) {
      mode = static_cast<int>(static_cast<unsigned int>(mode) & 0xffU);
    }
  }
  if (!has_extended_mode(mode)) {
    lzSize = length;
    memcpy(output, input, length);
  }

  if (lzSize <= LIBBSC_HEADER_SIZE) {
    blockSorter = LIBBSC_BLOCKSORTER_BWT;
    mode = static_cast<int>(
        (static_cast<unsigned int>(mode) & mode_without_sorter_mask) |
        static_cast<unsigned int>(LIBBSC_BLOCKSORTER_BWT));
  }

  int index = LIBBSC_BAD_PARAMETER;
  num_indexes = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    index =
        bsc_bwt_encode(output, lzSize, &num_indexes, indexes.data(), features);
    break;

  default:
    return LIBBSC_BAD_PARAMETER;
  }

  if (length < 64 * 1024) {
    num_indexes = 0;
  }

  if (index < LIBBSC_NO_ERROR) {
    return index;
  }

  if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize + 4096))) {
    // LZP payload currently resides in `output`; encode it into `buffer`.
    const unsigned char *compressed_input = output;
    unsigned char *encoded_output = buffer;
    int result = bsc_coder_compress(compressed_input, encoded_output, lzSize,
                                    coder, features);
    if (result >= LIBBSC_NO_ERROR) {
      memcpy(offset_pointer(output, LIBBSC_HEADER_SIZE), encoded_output,
             result);
    }
    bsc_free(buffer);
    if ((result < LIBBSC_NO_ERROR) ||
        (result + 1 + (4 * num_indexes) >= length)) {
      return bsc_store(input, output, length, features);
    }
    {
      if (num_indexes > 0) {
        memcpy(offset_pointer(output, LIBBSC_HEADER_SIZE + result),
               indexes.data(), static_cast<std::size_t>(4) * num_indexes);
      }
      *offset_pointer(output, LIBBSC_HEADER_SIZE + result + (4 * num_indexes)) =
          num_indexes;
      result += 1 + (4 * num_indexes);
    }
    bsc_store32(offset_pointer(output, 0), result + LIBBSC_HEADER_SIZE);
    bsc_store32(offset_pointer(output, 4), length);
    bsc_store32(offset_pointer(output, 8), mode);
    bsc_store32(offset_pointer(output, 12), index);
    bsc_store32(offset_pointer(output, 16),
                static_cast<int>(bsc_adler32(input, length, features)));
    bsc_store32(
        offset_pointer(output, 20),
        static_cast<int>(bsc_adler32(offset_pointer(output, LIBBSC_HEADER_SIZE),
                                     result, features)));
    bsc_store32(offset_pointer(output, 24),
                static_cast<int>(bsc_adler32(output, 24, features)));
    return result + LIBBSC_HEADER_SIZE;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_block_info(const unsigned char *blockHeader, int headerSize,
                    int *pBlockSize, int *pDataSize, int features) -> int {
  if (headerSize < LIBBSC_HEADER_SIZE) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(blockHeader, 24)) !=
      bsc_adler32(blockHeader, 24, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const blockSize = bsc_load32(offset_pointer(blockHeader, 0));
  int const dataSize = bsc_load32(offset_pointer(blockHeader, 4));
  int const mode = bsc_load32(offset_pointer(blockHeader, 8));
  int const index = bsc_load32(offset_pointer(blockHeader, 12));

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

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
    test_mode += static_cast<int>(
        static_cast<unsigned int>(LIBBSC_CODER_QLFC_STATIC) << 5U);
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
    test_mode += static_cast<int>(static_cast<unsigned int>(lzpMinLen) << 8U);
    test_mode +=
        static_cast<int>(static_cast<unsigned int>(lzpHashSize) << 16U);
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

namespace {

struct DecompressionParameters {
  int input_size;
  int output_size;
  int features;
};

auto bsc_decompress_inplace(unsigned char *data,
                            const DecompressionParameters &parameters) -> int {
  const int inputSize = parameters.input_size;
  const int outputSize = parameters.output_size;
  const int features = parameters.features;
  std::array<int, 256> indexes{};
  int blockSize = 0;
  int dataSize = 0;

  int const info =
      bsc_block_info(data, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(data, 20)) !=
      bsc_adler32(offset_pointer(data, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(data, 8));
  if (mode == 0) {
    memmove(data, offset_pointer(data, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index = bsc_load32(offset_pointer(data, 12));
  auto const adler32_data =
      static_cast<unsigned int>(bsc_load32(offset_pointer(data, 16)));

  const unsigned char index_count = *offset_pointer(data, blockSize - 1);
  if (index_count > 0) {
    memcpy(indexes.data(),
           offset_pointer(data, blockSize - 1 - (4 * index_count)),
           static_cast<std::size_t>(4) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

  int lzSize = LIBBSC_NO_ERROR;
  {
    auto *buffer = static_cast<unsigned char *>(bsc_malloc(blockSize));
    if (buffer == nullptr) {
      return LIBBSC_NOT_ENOUGH_MEMORY;
    }

    memcpy(buffer, data, blockSize);

    lzSize = bsc_coder_decompress(offset_pointer(buffer, LIBBSC_HEADER_SIZE),
                                  data, coder, features);

    bsc_free(buffer);
  }
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result = bsc_bwt_decode(data, lzSize, primary_index, index_count,
                            indexes.data(), features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      memcpy(buffer, data, lzSize);
      result = bsc_lzp_decompress(buffer, data, lzSize, lzpHashSize, lzpMinLen,
                                  features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(data, dataSize, adler32_data, features);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(data, dataSize, adler32_data, features);
}

} // namespace

auto bsc_decompress(const unsigned char *input, int inputSize,
                    unsigned char *output, int outputSize, int features)
    -> int {
  std::array<int, 256> indexes{};

  if (input == output) {
    return bsc_decompress_inplace(output, DecompressionParameters{
                                              .input_size = inputSize,
                                              .output_size = outputSize,
                                              .features = features,
                                          });
  }

  int blockSize = 0;
  int dataSize = 0;

  int const info =
      bsc_block_info(input, inputSize, &blockSize, &dataSize, features);
  if (info != LIBBSC_NO_ERROR) {
    return info;
  }

  if (inputSize < blockSize || outputSize < dataSize) {
    return LIBBSC_UNEXPECTED_EOB;
  }

  if (bsc_load_u32(offset_pointer(input, 20)) !=
      bsc_adler32(offset_pointer(input, LIBBSC_HEADER_SIZE),
                  blockSize - LIBBSC_HEADER_SIZE, features)) {
    return LIBBSC_DATA_CORRUPT;
  }

  int const mode = bsc_load32(offset_pointer(input, 8));
  if (mode == 0) {
    memcpy(output, offset_pointer(input, LIBBSC_HEADER_SIZE), dataSize);
    return LIBBSC_NO_ERROR;
  }

  int const primary_index = bsc_load32(offset_pointer(input, 12));
  auto const adler32_data =
      static_cast<unsigned int>(bsc_load32(offset_pointer(input, 16)));

  const unsigned char index_count = *offset_pointer(input, blockSize - 1);
  if (index_count > 0) {
    memcpy(indexes.data(),
           offset_pointer(input, blockSize - 1 - (4 * index_count)),
           static_cast<std::size_t>(4) * index_count);
  }

  const auto mode_bits = static_cast<unsigned int>(mode);
  int const lzpHashSize = static_cast<int>((mode_bits >> 16U) & 0xffU);
  int const lzpMinLen = static_cast<int>((mode_bits >> 8U) & 0xffU);
  int const coder = static_cast<int>((mode_bits >> 5U) & 0x7U);
  int const blockSorter = static_cast<int>(mode_bits & 0x1fU);

  int const lzSize = bsc_coder_decompress(
      offset_pointer(input, LIBBSC_HEADER_SIZE), output, coder, features);
  if (lzSize < LIBBSC_NO_ERROR) {
    return lzSize;
  }

  int result = 0;
  switch (blockSorter) {
  case LIBBSC_BLOCKSORTER_BWT:
    result = bsc_bwt_decode(output, lzSize, primary_index, index_count,
                            indexes.data(), features);
    break;

  default:
    return LIBBSC_DATA_CORRUPT;
  }
  if (result < LIBBSC_NO_ERROR) {
    return result;
  }

  if (has_extended_mode(mode)) {
    if (auto *buffer = static_cast<unsigned char *>(bsc_malloc(lzSize))) {
      memcpy(buffer, output, lzSize);
      result = bsc_lzp_decompress(buffer, output, lzSize, lzpHashSize,
                                  lzpMinLen, features);
      bsc_free(buffer);
      if (result < LIBBSC_NO_ERROR) {
        return result;
      }
      if (result != dataSize) {
        return LIBBSC_DATA_CORRUPT;
      }
      return verify_data_checksum(output, dataSize, adler32_data, features);
    }
    return LIBBSC_NOT_ENOUGH_MEMORY;
  }

  if (lzSize != dataSize) {
    return LIBBSC_DATA_CORRUPT;
  }
  return verify_data_checksum(output, dataSize, adler32_data, features);
}
