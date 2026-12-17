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

/* The LICENSE reference below refers to LICENSE_libsais. */

/* SPRING2: serial BWT and reverse BWT only. */

#ifndef LIBSAIS_H
#define LIBSAIS_H 1

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* SPRING2 supplies no extra workspace or precomputed byte frequencies. */
int32_t libsais_bwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                    int32_t length);

int32_t libsais_bwt_aux(const uint8_t *text, uint8_t *output,
                        int32_t *workspace, int32_t length, int32_t sample_rate,
                        int32_t *sample_indices);

int32_t libsais_unbwt(const uint8_t *text, uint8_t *output, int32_t *workspace,
                      int32_t length, int32_t index);

int32_t libsais_unbwt_aux(const uint8_t *text, uint8_t *output,
                          int32_t *workspace, int32_t length,
                          int32_t sample_rate, const int32_t *sample_indices);

#ifdef __cplusplus
}
#endif

#endif
