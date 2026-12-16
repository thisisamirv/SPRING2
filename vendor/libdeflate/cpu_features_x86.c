// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error):
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * x86/cpu_features.c - feature detection for x86 CPUs
 *
 * Copyright 2016 Eric Biggers
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#include "cpu_features_x86.h"

#ifdef X86_CPU_FEATURES_KNOWN

static inline void cpuid(u32 leaf, u32 subleaf, u32 *a, u32 *b, u32 *c,
                         u32 *d) {
#ifdef _MSC_VER
  int result[4];

  __cpuidex(result, leaf, subleaf);
  *a = result[0];
  *b = result[1];
  *c = result[2];
  *d = result[3];
#else
  __asm__ volatile("cpuid"
                   : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                   : "a"(leaf), "c"(subleaf));
#endif
}

static inline u64 read_xcr(u32 index) {
#ifdef _MSC_VER
  return _xgetbv(index);
#else
  u32 d, a;

  __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=d"(d), "=a"(a) : "c"(index));

  return ((u64)d << 32) | a;
#endif
}

volatile u32 libdeflate_x86_cpu_features = 0;

static inline bool os_supports_avx512(u64 xcr0) {
#ifdef __APPLE__

  return false;
#else
  return (xcr0 & 0xe6) == 0xe6;
#endif
}

static inline bool allow_512bit_vectors(const u32 manufacturer[3], u32 family,
                                        u32 model) {
  if (memcmp(manufacturer, "GenuineIntel", 12) != 0) {
    return true;
  }
  if (family != 6) {
    return true;
  }
  switch (model) {
  case 85:
  case 106:
  case 108:
  case 126:
  case 140:
  case 141:
    return false;
  }
  return true;
}

void libdeflate_init_x86_cpu_features(void) {
  u32 max_leaf = 0;
  u32 manufacturer[3];
  u32 family = 0, model = 0;
  u32 a = 0, b = 0, c = 0, d = 0;
  u64 xcr0 = 0;
  u32 features = 0;

  cpuid(0, 0, &max_leaf, &manufacturer[0], &manufacturer[2], &manufacturer[1]);
  if (max_leaf < 1) {
    goto out;
  }

  cpuid(1, 0, &a, &b, &c, &d);
  family = (a >> 8) & 0xf;
  model = (a >> 4) & 0xf;
  if (family == 6 || family == 0xf) {
    model += (a >> 12) & 0xf0;
  }
  if (family == 0xf) {
    family += (a >> 20) & 0xff;
  }
  if (d & (1 << 26)) {
    features |= X86_CPU_FEATURE_SSE2;
  }

  if ((c & (1 << 1)) && (c & (1 << 19))) {
    features |= X86_CPU_FEATURE_PCLMULQDQ;
  }
  if (c & (1 << 27)) {
    xcr0 = read_xcr(0);
  }
  if ((c & (1 << 28)) && ((xcr0 & 0x6) == 0x6)) {
    features |= X86_CPU_FEATURE_AVX;
  }

  if (max_leaf < 7) {
    goto out;
  }

  cpuid(7, 0, &a, &b, &c, &d);
  if (b & (1 << 8)) {
    features |= X86_CPU_FEATURE_BMI2;
  }
  if ((xcr0 & 0x6) == 0x6) {
    if (b & (1 << 5)) {
      features |= X86_CPU_FEATURE_AVX2;
    }
    if (c & (1 << 10)) {
      features |= X86_CPU_FEATURE_VPCLMULQDQ;
    }
  }
  if (os_supports_avx512(xcr0)) {
    if (allow_512bit_vectors(manufacturer, family, model)) {
      features |= X86_CPU_FEATURE_ZMM;
    }
    if (b & (1 << 30)) {
      features |= X86_CPU_FEATURE_AVX512BW;
    }
    if (b & (1U << 31)) {
      features |= X86_CPU_FEATURE_AVX512VL;
    }
    if (c & (1 << 11)) {
      features |= X86_CPU_FEATURE_AVX512VNNI;
    }
  }

  cpuid(7, 1, &a, &b, &c, &d);
  if ((a & (1 << 4)) && ((xcr0 & 0x6) == 0x6)) {
    features |= X86_CPU_FEATURE_AVXVNNI;
  }

out:
  libdeflate_x86_cpu_features = features | X86_CPU_FEATURES_KNOWN;
}

#endif
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
