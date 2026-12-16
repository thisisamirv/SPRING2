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

#include "filters.h"
#include "libbsc.h"
#include "platform.h"
#include <memory.h>

int bsc_reverse_block(unsigned char *T, int n, int features) {

#ifdef LIBBSC_OPENMP

  if (features & LIBBSC_FEATURE_MULTITHREADING) {
#pragma omp parallel for
    for (int i = 0; i < n / 2; ++i) {
      unsigned char tmp = T[i];
      T[i] = T[n - 1 - i];
      T[n - 1 - i] = tmp;
    }
  } else

#endif

  {
    for (int i = 0, j = n - 1; i < j; ++i, --j) {
      unsigned char tmp = T[i];
      T[i] = T[j];
      T[j] = tmp;
    }
  }

  return LIBBSC_NO_ERROR;
}

int bsc_reorder_reverse(unsigned char *T, int n, int recordSize, int features) {
  if (recordSize <= 0) {
    return LIBBSC_BAD_PARAMETER;
}
  if (recordSize == 1) {
    return LIBBSC_NO_ERROR;
}

  if (auto *buffer = (unsigned char *)bsc_malloc(n)) {
    memcpy(buffer, T, n);

    unsigned char *RESTRICT S = buffer;
    unsigned char *RESTRICT D = T;

    int chunk = (n / recordSize);

#ifdef LIBBSC_OPENMP

    if (features & LIBBSC_FEATURE_MULTITHREADING) {
      switch (recordSize) {
      case 2:
#pragma omp parallel for
        for (int i = 0; i < chunk; ++i) {
          D[2 * i] = S[i];
          D[2 * i + 1] = S[chunk + i];
        }
        break;
      case 3:
#pragma omp parallel for
        for (int i = 0; i < chunk; ++i) {
          D[3 * i] = S[i];
          D[3 * i + 1] = S[chunk + i];
          D[3 * i + 2] = S[chunk * 2 + i];
        }
        break;
      case 4:
#pragma omp parallel for
        for (int i = 0; i < chunk; ++i) {
          D[4 * i] = S[i];
          D[4 * i + 1] = S[chunk + i];
          D[4 * i + 2] = S[chunk * 2 + i];
          D[4 * i + 3] = S[chunk * 3 + i];
        }
        break;
      default:
#pragma omp parallel for
        for (int i = 0; i < chunk; ++i) {
          for (int j = 0; j < recordSize; ++j)
            D[recordSize * i + j] = S[j * chunk + i];
        }
      }
    } else

#endif

    {
      switch (recordSize) {
      case 2:
        for (int i = 0; i < chunk; ++i) {
          D[0] = S[0];
          D[1] = S[chunk];
          D += 2;
          S++;
        }
        break;
      case 3:
        for (int i = 0; i < chunk; ++i) {
          D[0] = S[0];
          D[1] = S[chunk];
          D[2] = S[chunk * 2];
          D += 3;
          S++;
        }
        break;
      case 4:
        for (int i = 0; i < chunk; ++i) {
          D[0] = S[0];
          D[1] = S[chunk];
          D[2] = S[chunk * 2];
          D[3] = S[chunk * 3];
          D += 4;
          S++;
        }
        break;
      default:
        for (int i = 0; i < chunk; ++i) {
          for (int j = 0; j < recordSize; ++j) {
            D[j] = S[j * chunk];
}
          D += recordSize;
          S++;
        }
      }
    }

    bsc_free(buffer);
    return LIBBSC_NO_ERROR;
  }

  return LIBBSC_NOT_ENOUGH_MEMORY;
}
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
