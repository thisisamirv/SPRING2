/* The LICENSE reference below refers to LICENSE_libsais. */
/*--

This file is a part of libsais, a library for linear time suffix array,
longest common prefix array and burrows wheeler transform construction.

   Copyright (c) 2021-2025 Ilya Grebnov <ilya.grebnov@gmail.com>

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.

Please see the file LICENSE for full copyright information.

--*/

/* SPRING2: BWT + reverse BWT only (plain SA/GSA/int/ctx APIs removed). */

#ifndef LIBSAIS_H
#define LIBSAIS_H 1

#define LIBSAIS_VERSION_MAJOR 2
#define LIBSAIS_VERSION_MINOR 10
#define LIBSAIS_VERSION_PATCH 4
#define LIBSAIS_VERSION_STRING "2.10.4"

#ifdef _WIN32
#ifdef LIBSAIS_SHARED
#ifdef LIBSAIS_EXPORTS
#define LIBSAIS_API __declspec(dllexport)
#else
#define LIBSAIS_API __declspec(dllimport)
#endif
#else
#define LIBSAIS_API
#endif
#else
#define LIBSAIS_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

LIBSAIS_API int32_t libsais_bwt(const uint8_t *text, uint8_t *output,
                                int32_t *workspace, int32_t length, int32_t fs,
                                int32_t *freq);

LIBSAIS_API int32_t libsais_bwt_aux(const uint8_t *text, uint8_t *output,
                                    int32_t *workspace, int32_t length,
                                    int32_t fs, int32_t *freq,
                                    int32_t sample_rate,
                                    int32_t *sample_indices);

#if defined(LIBSAIS_OPENMP)

LIBSAIS_API int32_t libsais_bwt_omp(const uint8_t *text, uint8_t *output,
                                    int32_t *workspace, int32_t length,
                                    int32_t fs, int32_t *freq, int32_t threads);

LIBSAIS_API int32_t libsais_bwt_aux_omp(const uint8_t *text, uint8_t *output,
                                        int32_t *workspace, int32_t length,
                                        int32_t fs, int32_t *freq,
                                        int32_t sample_rate,
                                        int32_t *sample_indices,
                                        int32_t threads);
#endif

LIBSAIS_API int32_t libsais_unbwt(const uint8_t *text, uint8_t *output,
                                  int32_t *workspace, int32_t length,
                                  const int32_t *freq, int32_t index);

LIBSAIS_API int32_t libsais_unbwt_aux(const uint8_t *text, uint8_t *output,
                                      int32_t *workspace, int32_t length,
                                      const int32_t *freq, int32_t sample_rate,
                                      const int32_t *sample_indices);

#if defined(LIBSAIS_OPENMP)

LIBSAIS_API int32_t libsais_unbwt_omp(const uint8_t *text, uint8_t *output,
                                      int32_t *workspace, int32_t length,
                                      const int32_t *freq, int32_t index,
                                      int32_t threads);

LIBSAIS_API int32_t libsais_unbwt_aux_omp(const uint8_t *text, uint8_t *output,
                                          int32_t *workspace, int32_t length,
                                          const int32_t *freq,
                                          int32_t sample_rate,
                                          const int32_t *sample_indices,
                                          int32_t threads);
#endif

#ifdef __cplusplus
}
#endif

#endif
