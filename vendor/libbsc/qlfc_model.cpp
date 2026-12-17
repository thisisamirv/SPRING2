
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

#include "qlfc_model.h"
#include "libbsc.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>

namespace {

auto static_model() -> QlfcStatisticalModel1 & {
  static QlfcStatisticalModel1 model;
  return model;
}

void fill_short_pattern(std::span<std::byte> destination, short value) {
  const auto pattern = std::as_bytes(std::span<const short>(&value, 1));
  for (std::size_t offset = 0; offset + pattern.size() <= destination.size();
       offset += pattern.size()) {
    std::ranges::copy(pattern,
                      destination.subspan(offset, pattern.size()).begin());
  }
}

} // namespace

auto bsc_qlfc_init_static_model() -> int {
  auto &model = static_model();
  for (auto &mixer : model.mixerOfRank) {
    mixer.Init();
  }
  for (auto &mixer : model.mixerOfRankEscape) {
    mixer.Init();
  }
  for (auto &mixer : model.mixerOfRun) {
    mixer.Init();
  }
  for (auto &mixer : model.mixerOfRankMantissa) {
    mixer.Init();
  }
  for (auto &context_row : model.mixerOfRankExponent) {
    for (auto &context : context_row) {
      context.Init();
    }
  }
  for (auto &mixer : model.mixerOfRunMantissa) {
    mixer.Init();
  }
  for (auto &context_row : model.mixerOfRunExponent) {
    for (auto &context : context_row) {
      context.Init();
    }
  }

  fill_short_pattern(std::as_writable_bytes(std::span(&model.Rank, 1)), 2048);
  fill_short_pattern(std::as_writable_bytes(std::span(&model.Run, 1)), 2048);

  return LIBBSC_NO_ERROR;
}

void bsc_qlfc_init_model(QlfcStatisticalModel1 *model) {
  std::memcpy(model, &static_model(), sizeof(QlfcStatisticalModel1));
}
