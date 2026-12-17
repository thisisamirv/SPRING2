

/*--

This file is a part of bsc and/or libbsc, a program and a library for
lossless, block-sorting data compression.

   Copyright (c) 2009-2025 Ilya Grebnov <ilya.grebnov@gmail.com>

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

#include "coder.h"
#include "libbsc.h"
#include "platform.h"
#include "qlfc.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <iterator>

auto bsc_coder_init(int features) -> int {
  int result = LIBBSC_NO_ERROR;

  if (result == LIBBSC_NO_ERROR) {
    result = bsc_qlfc_init(features);
  }

  return result;
}

namespace {

auto bsc_coder_num_blocks(int length) -> int {
  struct Entry {
    int blocks;
    int threshold;
  };

  static const std::array<Entry, 12> break_points = {
      {
          {.blocks = 128, .threshold = 128 * 128 * 65536},
          {.blocks = 96, .threshold = 96 * 96 * 65536},
          {.blocks = 64, .threshold = 64 * 64 * 65536},
          {.blocks = 48, .threshold = 48 * 48 * 65536},
          {.blocks = 32, .threshold = 32 * 32 * 65536},
          {.blocks = 24, .threshold = 24 * 24 * 65536},
          {.blocks = 16, .threshold = 16 * 16 * 65536},
          {.blocks = 12, .threshold = 12 * 12 * 65536},
          {.blocks = 8, .threshold = 8 * 8 * 65536},
          {.blocks = 6, .threshold = 6 * 6 * 65536},
          {.blocks = 4, .threshold = 4 * 4 * 65536},
          {.blocks = 2, .threshold = 2 * 2 * 65536},
      },
  };

  for (const Entry &point : break_points) {
    if (length >= point.threshold) {
      return point.blocks;
    }
  }

  return 1;
}

struct BlockSizes {
  int input_size;
  int output_size;
};

auto bsc_coder_encode_block(const unsigned char *input, unsigned char *output,
                            BlockSizes sizes, int coder) -> int {
  if (coder == LIBBSC_CODER_QLFC_STATIC) {
    return bsc_qlfc_static_encode_block(input, output, sizes.input_size,
                                        sizes.output_size);
  }

  return LIBBSC_BAD_PARAMETER;
}

void bsc_coder_split_blocks(const unsigned char *input, int length, int nBlocks,
                            int *blockStart, int *blockSize) {
  int rankSize = 0;
  for (int i = 1; i < length; i += 32) {
    if (*std::next(input, i) != *std::next(input, i - 1)) {
      rankSize++;
    }
  }

  if (rankSize > nBlocks) {
    int const blockRankSize = rankSize / nBlocks;

    *blockStart = 0;
    rankSize = 0;
    for (int id = 0, i = 1; i < length; i += 32) {
      if (*std::next(input, i) != *std::next(input, i - 1)) {
        rankSize++;
        if (rankSize == blockRankSize) {
          rankSize = 0;

          *std::next(blockSize, id) = i - *std::next(blockStart, id);
          id++;
          *std::next(blockStart, id) = i;

          if (id == nBlocks - 1) {
            break;
          }
        }
      }
    }
    *std::next(blockSize, nBlocks - 1) =
        length - *std::next(blockStart, nBlocks - 1);
  } else {
    for (int p = 0; p < nBlocks; ++p) {
      *std::next(blockStart, p) = (length / nBlocks) * p;
      *std::next(blockSize, p) =
          (p != nBlocks - 1) ? length / nBlocks
                             : length - ((length / nBlocks) * (nBlocks - 1));
    }
  }
}

auto bsc_coder_compress_serial(const unsigned char *input,
                               unsigned char *output, int length, int coder)
    -> int {
  if (bsc_coder_num_blocks(length) == 1) {
    int result = bsc_coder_encode_block(
        input, std::next(output, 1),
        BlockSizes{.input_size = length, .output_size = length - 1}, coder);
    if (result >= LIBBSC_NO_ERROR) {
      *output = 1;
      result += 1;
    }

    return result;
  }

  std::array<int, ALPHABET_SIZE> compressedStart{};
  std::array<int, ALPHABET_SIZE> compressedSize{};

  int const nBlocks = bsc_coder_num_blocks(length);
  int outputPtr = 1 + (8 * nBlocks);

  bsc_coder_split_blocks(input, length, nBlocks, compressedStart.data(),
                         compressedSize.data());

  *output = static_cast<unsigned char>(nBlocks);
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    int const inputStart =
        compressedStart.at(static_cast<std::size_t>(blockId));
    int inputSize = compressedSize.at(static_cast<std::size_t>(blockId));
    int outputSize = inputSize;
    outputSize = std::min(outputSize, length - outputPtr);

    int result = bsc_coder_encode_block(
        std::next(input, inputStart), std::next(output, outputPtr),
        BlockSizes{.input_size = inputSize, .output_size = outputSize}, coder);
    if (result < LIBBSC_NO_ERROR) {
      if (outputPtr + inputSize >= length) {
        return LIBBSC_NOT_COMPRESSIBLE;
      }
      result = inputSize;
      std::memcpy(std::next(output, outputPtr), std::next(input, inputStart),
                  static_cast<std::size_t>(inputSize));
    }

    const std::size_t table_offset =
        1U + (8U * static_cast<std::size_t>(blockId));
    std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(table_offset)),
                &inputSize, sizeof(int));
    std::memcpy(
        std::next(output, static_cast<std::ptrdiff_t>(table_offset + 4U)),
        &result, sizeof(int));

    outputPtr += result;
  }

  return outputPtr;
}

#ifdef LIBBSC_OPENMP

int bsc_coder_compress_parallel(const unsigned char *input,
                                unsigned char *output, int n, int coder) {
  if (unsigned char *buffer = static_cast<unsigned char *>(
          bsc_malloc(static_cast<std::size_t>(n) * sizeof(unsigned char)))) {
    std::array<int, ALPHABET_SIZE> compressionResult{};
    std::array<int, ALPHABET_SIZE> compressedStart{};
    std::array<int, ALPHABET_SIZE> compressedSize{};

    int nBlocks = bsc_coder_num_blocks(n);
    int result = LIBBSC_NO_ERROR;

    int numThreads = omp_get_max_threads() / omp_get_num_threads();
    if (numThreads > nBlocks)
      numThreads = nBlocks;

    *output = static_cast<unsigned char>(nBlocks);
#pragma omp parallel num_threads(numThreads) if (numThreads > 1)
    {
      if (omp_get_num_threads() == 1) {
        result = bsc_coder_compress_serial(input, output, n, coder);
      } else {
#pragma omp single
        {
          bsc_coder_split_blocks(input, n, nBlocks, compressedStart.data(),
                                 compressedSize.data());
        }

#pragma omp for ordered schedule(dynamic, 1)
        for (int blockId = 0; blockId < nBlocks; ++blockId) {
          int blockStart =
              compressedStart.at(static_cast<std::size_t>(blockId));
          int blockSize = compressedSize.at(static_cast<std::size_t>(blockId));
          int outputPtr = 1 + 8 * nBlocks;

          compressionResult.at(static_cast<std::size_t>(blockId)) =
              bsc_coder_encode_block(
                  std::next(input, blockStart), std::next(buffer, blockStart),
                  BlockSizes{.input_size = blockSize, .output_size = blockSize},
                  coder);
          if (compressionResult.at(static_cast<std::size_t>(blockId)) <
              LIBBSC_NO_ERROR) {
            compressionResult.at(static_cast<std::size_t>(blockId)) = blockSize;
          }

          const std::size_t table_offset =
              1U + 8U * static_cast<std::size_t>(blockId);
          std::memcpy(
              std::next(output, static_cast<std::ptrdiff_t>(table_offset)),
              &blockSize, sizeof(int));
          std::memcpy(
              std::next(output, static_cast<std::ptrdiff_t>(table_offset + 4U)),
              &compressionResult.at(static_cast<std::size_t>(blockId)),
              sizeof(int));

#pragma omp ordered
          {
            for (int p = 0; p < blockId; ++p) {
              outputPtr += compressionResult.at(static_cast<std::size_t>(p));
            }
          }

          const int compressed_size =
              compressionResult.at(static_cast<std::size_t>(blockId));
          if (outputPtr + compressed_size < n) {
            if (compressed_size != blockSize) {
              std::memcpy(std::next(output, outputPtr),
                          std::next(buffer, blockStart),
                          static_cast<std::size_t>(compressed_size));
            } else {
              std::memcpy(std::next(output, outputPtr),
                          std::next(input, blockStart),
                          static_cast<std::size_t>(compressed_size));
            }
          }

          if (blockId == nBlocks - 1) {
            result = outputPtr + compressed_size;
            if (result >= n)
              result = LIBBSC_NOT_COMPRESSIBLE;
          }
        }
      }
    }

    bsc_free(buffer);

    return result;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

#endif

} // namespace

auto bsc_coder_compress(const unsigned char *input, unsigned char *output,
                        int length, int coder, int features) -> int {
  if (coder != LIBBSC_CODER_QLFC_STATIC) {
    return LIBBSC_BAD_PARAMETER;
  }

#ifdef LIBBSC_OPENMP

  if ((bsc_coder_num_blocks(length) != 1) &&
      (features & LIBBSC_FEATURE_MULTITHREADING)) {
    return bsc_coder_compress_parallel(input, output, length, coder);
  }

#endif
#ifndef LIBBSC_OPENMP
  (void)features;
#endif

  return bsc_coder_compress_serial(input, output, length, coder);
}

namespace {

auto bsc_coder_decode_block(const unsigned char *input, unsigned char *output,
                            int coder) -> int {
  if (coder == LIBBSC_CODER_QLFC_STATIC) {
    return bsc_qlfc_static_decode_block(input, output);
  }

  return LIBBSC_BAD_PARAMETER;
}

} // namespace

auto bsc_coder_decompress(const unsigned char *input, unsigned char *output,
                          int coder, int features) -> int {
  if (coder != LIBBSC_CODER_QLFC_STATIC) {
    return LIBBSC_BAD_PARAMETER;
  }

  int const nBlocks = *input;
  if (nBlocks == 1) {
    return bsc_coder_decode_block(std::next(input, 1), output, coder);
  }

  std::array<int, ALPHABET_SIZE> decompressionResult{};

#ifdef LIBBSC_OPENMP

  int numThreads = omp_get_max_threads() / omp_get_num_threads();
  if (numThreads > nBlocks)
    numThreads = nBlocks;

  if ((numThreads > 1) && (features & LIBBSC_FEATURE_MULTITHREADING)) {
#pragma omp parallel for schedule(dynamic, 1) num_threads(numThreads)
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      std::size_t inputPtr = 0;
      int inputSize;
      std::size_t outputPtr = 0;
      int outputSize;

      inputPtr += 1U + 8U * static_cast<std::size_t>(nBlocks);

      for (int p = 0; p < blockId; ++p) {
        const std::size_t table_offset = 1U + 8U * static_cast<std::size_t>(p);
        std::memcpy(
            &inputSize,
            std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
            sizeof(int));
        std::memcpy(&outputSize,
                    std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                    sizeof(int));

        inputPtr += static_cast<std::size_t>(inputSize);
        outputPtr += static_cast<std::size_t>(outputSize);
      }

      const std::size_t table_offset =
          1U + 8U * static_cast<std::size_t>(blockId);
      std::memcpy(
          &inputSize,
          std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
          sizeof(int));
      std::memcpy(&outputSize,
                  std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                  sizeof(int));

      if (inputSize != outputSize) {
        decompressionResult.at(static_cast<std::size_t>(blockId)) =
            bsc_coder_decode_block(
                std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                coder);
      } else {
        decompressionResult.at(static_cast<std::size_t>(blockId)) = inputSize;
        std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                    std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                    static_cast<std::size_t>(inputSize));
      }
    }
  } else

#endif
#ifndef LIBBSC_OPENMP
    (void)features;
#endif

  {
    for (int blockId = 0; blockId < nBlocks; ++blockId) {
      std::size_t inputPtr = 0;
      int inputSize = 0;
      std::size_t outputPtr = 0;
      int outputSize = 0;

      inputPtr += 1U + (8U * static_cast<std::size_t>(nBlocks));

      for (int p = 0; p < blockId; ++p) {
        const std::size_t table_offset =
            1U + (8U * static_cast<std::size_t>(p));
        std::memcpy(
            &inputSize,
            std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
            sizeof(int));
        std::memcpy(&outputSize,
                    std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                    sizeof(int));

        inputPtr += static_cast<std::size_t>(inputSize);
        outputPtr += static_cast<std::size_t>(outputSize);
      }

      const std::size_t table_offset =
          1U + (8U * static_cast<std::size_t>(blockId));
      std::memcpy(
          &inputSize,
          std::next(input, static_cast<std::ptrdiff_t>(table_offset + 4U)),
          sizeof(int));
      std::memcpy(&outputSize,
                  std::next(input, static_cast<std::ptrdiff_t>(table_offset)),
                  sizeof(int));

      if (inputSize != outputSize) {
        decompressionResult.at(static_cast<std::size_t>(blockId)) =
            bsc_coder_decode_block(
                std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                coder);
      } else {
        decompressionResult.at(static_cast<std::size_t>(blockId)) = inputSize;
        std::memcpy(std::next(output, static_cast<std::ptrdiff_t>(outputPtr)),
                    std::next(input, static_cast<std::ptrdiff_t>(inputPtr)),
                    static_cast<std::size_t>(inputSize));
      }
    }
  }

  int dataSize = 0;
  int result = LIBBSC_NO_ERROR;
  for (int blockId = 0; blockId < nBlocks; ++blockId) {
    if (decompressionResult.at(static_cast<std::size_t>(blockId)) <
        LIBBSC_NO_ERROR) {
      result = decompressionResult.at(static_cast<std::size_t>(blockId));
    }
    dataSize += decompressionResult.at(static_cast<std::size_t>(blockId));
  }

  return (result == LIBBSC_NO_ERROR) ? dataSize : result;
}
