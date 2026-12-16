// NOLINTBEGIN(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error):
// vendor compression/C code — rewrite would break hot paths / ABI
/*
 * arm/cpu_features.c - feature detection for ARM CPUs
 *
 * Copyright 2018 Eric Biggers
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

#ifdef __APPLE__
#undef _ANSI_SOURCE
#undef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif

#if defined(__arm__) || defined(__aarch64__)
#include "cpu_features_arm.h"

#ifdef ARM_CPU_FEATURES_KNOWN

#ifdef __linux__

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define AT_HWCAP 16
#define AT_HWCAP2 26

static void scan_auxv(unsigned long *hwcap, unsigned long *hwcap2) {
  int fd;
  unsigned long auxbuf[32];
  int filled = 0;
  int i;

  fd = open("/proc/self/auxv", O_RDONLY);
  if (fd < 0)
    return;

  for (;;) {
    do {
      int ret = read(fd, &((char *)auxbuf)[filled], sizeof(auxbuf) - filled);
      if (ret <= 0) {
        if (ret < 0 && errno == EINTR)
          continue;
        goto out;
      }
      filled += ret;
    } while (filled < 2 * sizeof(long));

    i = 0;
    do {
      unsigned long type = auxbuf[i];
      unsigned long value = auxbuf[i + 1];

      if (type == AT_HWCAP)
        *hwcap = value;
      else if (type == AT_HWCAP2)
        *hwcap2 = value;
      i += 2;
      filled -= 2 * sizeof(long);
    } while (filled >= 2 * sizeof(long));

    memmove(auxbuf, &auxbuf[i], filled);
  }
out:
  close(fd);
}

static u32 query_arm_cpu_features(void) {
  u32 features = 0;
  unsigned long hwcap = 0;
  unsigned long hwcap2 = 0;

  scan_auxv(&hwcap, &hwcap2);

#ifdef ARCH_ARM32
  STATIC_ASSERT(sizeof(long) == 4);
  if (hwcap & (1 << 12))
    features |= ARM_CPU_FEATURE_NEON;
#else
  STATIC_ASSERT(sizeof(long) == 8);
  if (hwcap & (1 << 1))
    features |= ARM_CPU_FEATURE_NEON;
  if (hwcap & (1 << 4))
    features |= ARM_CPU_FEATURE_PMULL;
  if (hwcap & (1 << 7))
    features |= ARM_CPU_FEATURE_CRC32;
  if (hwcap & (1 << 17))
    features |= ARM_CPU_FEATURE_SHA3;
  if (hwcap & (1 << 20))
    features |= ARM_CPU_FEATURE_DOTPROD;
#endif
  return features;
}

#elif defined(__APPLE__)

#include <TargetConditionals.h>
#include <sys/sysctl.h>
#include <sys/types.h>

static const struct {
  const char *name;
  u32 feature;
} feature_sysctls[] = {
    {"hw.optional.neon", ARM_CPU_FEATURE_NEON},
    {"hw.optional.AdvSIMD", ARM_CPU_FEATURE_NEON},
    {"hw.optional.arm.FEAT_PMULL", ARM_CPU_FEATURE_PMULL},
    {"hw.optional.armv8_crc32", ARM_CPU_FEATURE_CRC32},
    {"hw.optional.armv8_2_sha3", ARM_CPU_FEATURE_SHA3},
    {"hw.optional.arm.FEAT_SHA3", ARM_CPU_FEATURE_SHA3},
    {"hw.optional.arm.FEAT_DotProd", ARM_CPU_FEATURE_DOTPROD},
};

static u32 query_arm_cpu_features(void) {
  u32 features = 0;
  size_t i;

  for (i = 0; i < ARRAY_LEN(feature_sysctls); i++) {
    const char *name = feature_sysctls[i].name;
    u32 val = 0;
    size_t valsize = sizeof(val);

    if (sysctlbyname(name, &val, &valsize, NULL, 0) == 0 &&
        valsize == sizeof(val) && val == 1)
      features |= feature_sysctls[i].feature;
  }
  return features;
}
#elif defined(_WIN32)

#include <windows.h>

#ifndef PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE
#define PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE 43
#endif

static u32 query_arm_cpu_features(void) {
  u32 features = ARM_CPU_FEATURE_NEON;

  if (IsProcessorFeaturePresent(PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_PMULL;
  if (IsProcessorFeaturePresent(PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_CRC32;
  if (IsProcessorFeaturePresent(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE))
    features |= ARM_CPU_FEATURE_DOTPROD;

  return features;
}
#else
#error "unhandled case"
#endif

volatile u32 libdeflate_arm_cpu_features = 0;

void libdeflate_init_arm_cpu_features(void) {
  u32 features = query_arm_cpu_features();

#if defined(__APPLE__) && TARGET_OS_OSX
  features |= ARM_CPU_FEATURE_PREFER_PMULL;
#endif

  libdeflate_arm_cpu_features = features | ARM_CPU_FEATURES_KNOWN;
}

#endif
#endif

typedef int libdeflate_arm_cpu_features_dummy;
// NOLINTEND(bugprone-signed-bitwise,bugprone-easily-swappable-parameters,bugprone-implicit-widening-of-multiplication-result,bugprone-narrowing-conversions,bugprone-macro-parentheses,clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,cppcoreguidelines-avoid-goto,cppcoreguidelines-avoid-magic-numbers,cppcoreguidelines-macro-to-enum,cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-vararg,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,modernize-avoid-c-style-cast,readability-identifier-length,readability-isolate-declaration,readability-math-missing-parentheses,readability-redundant-parentheses,readability-use-concise-preprocessor-directives,misc-const-correctness,misc-include-cleaner,readability-magic-numbers,cppcoreguidelines-narrowing-conversions,modernize-use-trailing-return-type,readability-non-const-parameter,misc-use-internal-linkage,modernize-use-designated-initializers,cppcoreguidelines-avoid-non-const-global-variables,modernize-macro-to-enum,readability-function-cognitive-complexity,readability-trailing-comma,readability-redundant-casting,misc-use-anonymous-namespace,bugprone-inc-dec-in-conditions,readability-implicit-bool-conversion,cppcoreguidelines-macro-usage,readability-else-after-return,readability-avoid-nested-conditional-operator,misc-unused-parameters,readability-named-parameter,clang-analyzer-security.ArrayBound,bugprone-assignment-in-if-condition,readability-use-std-min-max,performance-no-int-to-ptr,clang-analyzer-core.BitwiseShift,modernize-loop-convert,cppcoreguidelines-owning-memory,bugprone-switch-missing-default-case,modernize-use-integer-sign-comparison,concurrency-mt-unsafe,clang-analyzer-deadcode.DeadStores,cppcoreguidelines-pro-type-member-init,readability-uppercase-literal-suffix,misc-redundant-expression,modernize-concat-nested-namespaces,cppcoreguidelines-special-member-functions,misc-non-private-member-variables-in-classes,readability-function-size,clang-analyzer-security.insecureAPI.strcpy,clang-analyzer-security.insecureAPI.UncheckedReturn,bugprone-reserved-identifier,cppcoreguidelines-init-variables,clang-analyzer-core.NullPointerArithm,readability-suspicious-call-argument,misc-confusable-identifiers,misc-no-recursion,modernize-use-using,readability-avoid-return-with-void-value,cppcoreguidelines-avoid-do-while,readability-inconsistent-declaration-parameter-name,clang-diagnostic-error)
