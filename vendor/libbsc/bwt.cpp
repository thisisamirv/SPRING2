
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

/* SPRING2: CPU libsais BWT only (CUDA/libcubwt paths removed). */

#include "bwt.h"
#include "libbsc.h"
#include "libsais.h"
#include "platform.h"
#include <array>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <utility>

#if defined(LIBBSC_OPENMP) && !defined(LIBSAIS_OPENMP)
#error                                                                         \
    "LIBBSC_OPENMP requires LIBSAIS_OPENMP to be defined. Please define LIBSAIS_OPENMP and enable OpenMP support for libsais."
#endif

namespace {

auto sampling_stride(int length) -> int {
  auto bits = static_cast<unsigned int>(length / 8);
  bits |= bits >> 1U;
  bits |= bits >> 2U;
  bits |= bits >> 4U;
  bits |= bits >> 8U;
  bits |= bits >> 16U;
  return static_cast<int>((bits >> 1U) + 1U);
}

#ifdef LIBBSC_OPENMP
auto thread_count(int features) -> int {
  if ((static_cast<unsigned int>(features) &
       static_cast<unsigned int>(LIBBSC_FEATURE_MULTITHREADING)) == 0U) {
    return 1;
  }
  const int threads = omp_get_max_threads() / omp_get_num_threads();
  return threads < 1 ? 1 : (threads > 8 ? 8 : threads);
}

auto decode_thread_count(int features) -> int {
  if ((static_cast<unsigned int>(features) &
       static_cast<unsigned int>(LIBBSC_FEATURE_MULTITHREADING)) == 0U) {
    return 1;
  }
  const int threads = omp_get_max_threads() / omp_get_num_threads();
  return threads > 1 ? threads : 1;
}
#endif

} // namespace

auto bsc_bwt_init(int features) -> int {
  (void)features;
  return LIBBSC_NO_ERROR;
}

auto bsc_bwt_encode(unsigned char *data, int length, unsigned char *index_count,
                    int *sample_indexes, int features) -> int {
  if ((data == nullptr) || (length < 1)) {
    return LIBBSC_BAD_PARAMETER;
  }

  int index = -1;

  const std::size_t workspace_size =
      static_cast<std::size_t>(length) * sizeof(int);
  const std::unique_ptr<int, decltype(&bsc_free)> workspace(
      static_cast<int *>(bsc_malloc(workspace_size)), &bsc_free);
  if (workspace) {
    if (index_count != nullptr && sample_indexes != nullptr) {
      std::array<int, 256> indexes{};
      const int stride = sampling_stride(length);

#ifdef LIBBSC_OPENMP
      index =
          libsais_bwt_aux_omp(data, data, workspace.get(), length, 0, nullptr,
                              stride, indexes.data(), thread_count(features));
#else
      (void)features;
      index = libsais_bwt_aux(data, data, workspace.get(), length, 0, nullptr,
                              stride, indexes.data());
#endif

      if (index == 0) {
        *index_count = static_cast<unsigned char>((length - 1) / stride);
        index = indexes.front();
        for (int sample = 0; std::cmp_less(sample, *index_count); ++sample) {
          *std::next(sample_indexes, sample) =
              *std::next(indexes.begin(), sample + 1) - 1;
        }
      }
    } else {
#ifdef LIBBSC_OPENMP
      index = libsais_bwt_omp(data, data, workspace.get(), length, 0, nullptr,
                              thread_count(features));
#else
      (void)features;
      index = libsais_bwt(data, data, workspace.get(), length, 0, nullptr);
#endif
    }

    switch (index) {
    case -1:
      return LIBBSC_BAD_PARAMETER;
    case -2:
      return LIBBSC_NOT_ENOUGH_MEMORY;
    default:
      break;
    }

    return index;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}

auto bsc_bwt_decode(unsigned char *data, int length, int primary_index,
                    unsigned char index_count, int *sample_indexes,
                    int features) -> int {
  if ((data == nullptr) || (length < 0) || (primary_index <= 0) ||
      (primary_index > length)) {
    return LIBBSC_BAD_PARAMETER;
  }
  if (length <= 1) {
    return LIBBSC_NO_ERROR;
  }

  const std::size_t workspace_size =
      (static_cast<std::size_t>(length) + 1U) * sizeof(int);
  const std::unique_ptr<int, decltype(&bsc_free)> workspace(
      static_cast<int *>(bsc_malloc(workspace_size)), &bsc_free);
  if (workspace) {
    const int stride = sampling_stride(length);
    if (index_count == static_cast<unsigned char>((length - 1) / stride) &&
        sample_indexes != nullptr) {
      std::array<int, 256> indexes{};
      indexes.front() = primary_index;
      for (int sample = 0; std::cmp_less(sample, index_count); ++sample) {
        *std::next(indexes.begin(), sample + 1) =
            *std::next(sample_indexes, sample) + 1;
      }

#ifdef LIBBSC_OPENMP
      primary_index = libsais_unbwt_aux_omp(data, data, workspace.get(), length,
                                            nullptr, stride, indexes.data(),
                                            decode_thread_count(features));
#else
      (void)features;
      primary_index = libsais_unbwt_aux(data, data, workspace.get(), length,
                                        nullptr, stride, indexes.data());
#endif
    } else {
#ifdef LIBBSC_OPENMP
      primary_index =
          libsais_unbwt_omp(data, data, workspace.get(), length, nullptr,
                            primary_index, decode_thread_count(features));
#else
      (void)features;
      primary_index = libsais_unbwt(data, data, workspace.get(), length,
                                    nullptr, primary_index);
#endif
    }

    switch (primary_index) {
    case -1:
      return LIBBSC_BAD_PARAMETER;
    case -2:
      return LIBBSC_NOT_ENOUGH_MEMORY;
    default:
      break;
    }

    return LIBBSC_NO_ERROR;
  }
  return LIBBSC_NOT_ENOUGH_MEMORY;
}
