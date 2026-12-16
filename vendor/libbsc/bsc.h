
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

#ifndef SPRING_LIBBSC_BSC_H_
#define SPRING_LIBBSC_BSC_H_

#include "params.h"
#include <cstdint>
#include <string>

namespace spring {
namespace bsc {

void BSC_decompress(const char *infile, const char *outfile);

void BSC_str_array_decompress(const char *infile, std::string *str_array_param,
                              const uint32_t size_str_array_param,
                              uint32_t *str_lengths_param);

} // namespace bsc
} // namespace spring

#endif
