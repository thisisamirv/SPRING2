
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

#include "filters.h"
#include "libbsc.h"
#include "platform.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <memory>
#include <span>
#include <utility>

namespace {

using FeatureFlags = int;

template <typename T>
auto span_element(std::span<T> values, std::size_t index) -> T & {
  return *std::next(values.begin(), static_cast<std::ptrdiff_t>(index));
}

#ifdef LIBBSC_OPENMP
auto use_multithreading(int features) -> bool {
  return (static_cast<unsigned>(features) &
          static_cast<unsigned>(LIBBSC_FEATURE_MULTITHREADING)) != 0U;
}
#endif

} // namespace

auto bsc_reverse_block(unsigned char *data_buffer, int length,
                       FeatureFlags features) -> int {
  if ((data_buffer == nullptr) || (length < 0)) {
    return LIBBSC_BAD_PARAMETER;
  }
  const std::span<unsigned char> bytes(data_buffer,
                                       static_cast<std::size_t>(length));

#ifdef LIBBSC_OPENMP

  if (use_multithreading(features)) {
#pragma omp parallel for
    for (int i = 0; i < length / 2; ++i) {
      const auto left = std::next(bytes.begin(), i);
      const auto right = std::next(bytes.begin(), length - 1 - i);
      std::ranges::iter_swap(left, right);
    }
  } else

#else
  (void)features;
#endif

  {
    for (int left = 0, right = length - 1; left < right; ++left, --right) {
      std::ranges::iter_swap(std::next(bytes.begin(), left),
                             std::next(bytes.begin(), right));
    }
  }

  return LIBBSC_NO_ERROR;
}

auto bsc_reorder_reverse(unsigned char *data_buffer, int length,
                         int record_size, FeatureFlags features) -> int {
  if (record_size <= 0) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (record_size == 1) {
    return LIBBSC_NO_ERROR;
  }
  if ((data_buffer == nullptr) || (length < 0)) {
    return LIBBSC_BAD_PARAMETER;
  }

  const std::unique_ptr<unsigned char, decltype(&bsc_free)> scratch(
      static_cast<unsigned char *>(bsc_malloc(length)), &bsc_free);
  if (scratch) {
    std::memcpy(scratch.get(), data_buffer, static_cast<std::size_t>(length));
    const std::span<const unsigned char> source(
        scratch.get(), static_cast<std::size_t>(length));
    const std::span<unsigned char> destination(
        data_buffer, static_cast<std::size_t>(length));
    const int chunk = length / record_size;

    const auto reorder_record = [&](int row) {
      for (int column = 0; column < record_size; ++column) {
        const auto source_index = (static_cast<std::size_t>(column) *
                                   static_cast<std::size_t>(chunk)) +
                                  static_cast<std::size_t>(row);
        const auto destination_index = (static_cast<std::size_t>(row) *
                                        static_cast<std::size_t>(record_size)) +
                                       static_cast<std::size_t>(column);
        span_element(destination, destination_index) =
            span_element(source, source_index);
      }
    };

#ifdef LIBBSC_OPENMP

    if (use_multithreading(features)) {
#pragma omp parallel for
      for (int row = 0; row < chunk; ++row) {
        reorder_record(row);
      }
    } else

#else
    (void)features;
#endif

    {
      for (int row = 0; row < chunk; ++row) {
        reorder_record(row);
      }
    }

    return LIBBSC_NO_ERROR;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}
