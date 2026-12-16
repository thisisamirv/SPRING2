// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error): vendor compression/C code — rewrite would break hot paths / ABI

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
#include "platform.h"
#include <memory.h>

QlfcStatisticalModel1 g_QlfcStatisticalModel1;

void bsc_qlfc_memset(void *dst, int size, short v) {
  for (int i = 0; i < size / 2; ++i) {
    ((short *)dst)[i] = v;
}
}

int bsc_qlfc_init_static_model() {
  for (int mixer = 0; mixer < ALPHABET_SIZE; ++mixer) {
    g_QlfcStatisticalModel1.mixerOfRank[mixer].Init();
    g_QlfcStatisticalModel1.mixerOfRankEscape[mixer].Init();
    g_QlfcStatisticalModel1.mixerOfRun[mixer].Init();
  }
  for (int bit = 0; bit < 8; ++bit) {
    g_QlfcStatisticalModel1.mixerOfRankMantissa[bit].Init();
    for (int context = 0; context < 8; ++context) {
      g_QlfcStatisticalModel1.mixerOfRankExponent[context][bit].Init();
}
  }
  for (int bit = 0; bit < 32; ++bit) {
    g_QlfcStatisticalModel1.mixerOfRunMantissa[bit].Init();
    for (int context = 0; context < 32; ++context) {
      g_QlfcStatisticalModel1.mixerOfRunExponent[context][bit].Init();
}
  }

  bsc_qlfc_memset(&g_QlfcStatisticalModel1.Rank,
                  sizeof(g_QlfcStatisticalModel1.Rank), 2048);
  bsc_qlfc_memset(&g_QlfcStatisticalModel1.Run,
                  sizeof(g_QlfcStatisticalModel1.Run), 2048);

  return LIBBSC_NO_ERROR;
}

void bsc_qlfc_init_model(QlfcStatisticalModel1 *model) {
  memcpy(model, &g_QlfcStatisticalModel1, sizeof(QlfcStatisticalModel1));
}
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
