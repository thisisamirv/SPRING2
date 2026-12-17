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

#include "common_defs.h"

#include <stdbool.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#endif

struct cpuid_registers {
  u32 eax;
  u32 ebx;
  u32 ecx;
  u32 edx;
};

static inline void cpuid(u32 leaf, u32 subleaf, struct cpuid_registers *regs) {
#ifdef _MSC_VER
  int result[4];

  __cpuidex(result, (int)leaf, (int)subleaf);
  regs->eax = result[0];
  regs->ebx = result[1];
  regs->ecx = result[2];
  regs->edx = result[3];
#else
  __asm__ volatile("cpuid"
                   : "=a"(regs->eax), "=b"(regs->ebx), "=c"(regs->ecx),
                     "=d"(regs->edx)
                   : "a"(leaf), "c"(subleaf));
#endif
}

static inline u64 read_xcr(u32 index) {
#ifdef _MSC_VER
  return _xgetbv(index);
#else
  u32 edx;
  u32 eax;

  __asm__ volatile(".byte 0x0f, 0x01, 0xd0"
                   : "=d"(edx), "=a"(eax)
                   : "c"(index));

  return ((u64)edx << 32U) | eax;
#endif
}

static volatile u32 *x86_cpu_features_storage(void) {
  static volatile u32 features = 0;
  return &features;
}

u32 libdeflate_get_x86_cpu_features(void) {
  volatile u32 *features = x86_cpu_features_storage();
  if (*features == 0) {
    libdeflate_init_x86_cpu_features();
  }
  return *features;
}

static inline bool os_supports_avx512(u64 xcr0) {
#ifdef __APPLE__

  return false;
#else
  const u64 avx512_xcr0_mask = 0xe6U;
  return (xcr0 & avx512_xcr0_mask) == avx512_xcr0_mask;
#endif
}

struct cpu_signature {
  u32 family;
  u32 model;
};

static inline bool allow_512bit_vectors(const u32 manufacturer[3],
                                        struct cpu_signature signature) {
  enum {
    INTEL_MODEL_55H = 0x55,
    INTEL_MODEL_6AH = 0x6a,
    INTEL_MODEL_6CH = 0x6c,
    INTEL_MODEL_7EH = 0x7e,
    INTEL_MODEL_8CH = 0x8c,
    INTEL_MODEL_8DH = 0x8d,
  };
  if (memcmp(manufacturer, "GenuineIntel", 12) != 0) {
    return true;
  }
  if (signature.family != 6) {
    return true;
  }
  switch (signature.model) {
  case INTEL_MODEL_55H:
  case INTEL_MODEL_6AH:
  case INTEL_MODEL_6CH:
  case INTEL_MODEL_7EH:
  case INTEL_MODEL_8CH:
  case INTEL_MODEL_8DH:
    return false;
  default:
    return true;
  }
}

void libdeflate_init_x86_cpu_features(void) {
  u32 max_leaf = 0;
  u32 manufacturer[3];
  u32 family = 0;
  u32 model = 0;
  struct cpuid_registers regs = {0, 0, 0, 0};
  u64 xcr0 = 0;
  u32 features = 0;

  cpuid(0, 0, &regs);
  max_leaf = regs.eax;
  manufacturer[0] = regs.ebx;
  manufacturer[1] = regs.edx;
  manufacturer[2] = regs.ecx;
  if (max_leaf < 1) {
    goto out;
  }

  cpuid(1, 0, &regs);
  family = (regs.eax >> 8U) & 0xfU;
  model = (regs.eax >> 4U) & 0xfU;
  if (family == 6 || family == 0xf) {
    model += (regs.eax >> 12U) & (0xfU << 4U);
  }
  if (family == 0xf) {
    family += (regs.eax >> 20U) & 0xffU;
  }
  if (regs.edx & (1U << 26U)) {
    features |= X86_CPU_FEATURE_SSE2;
  }

  if ((regs.ecx & (1U << 1U)) && (regs.ecx & (1U << 19U))) {
    features |= X86_CPU_FEATURE_PCLMULQDQ;
  }
  if (regs.ecx & (1U << 27U)) {
    xcr0 = read_xcr(0);
  }
  if ((regs.ecx & (1U << 28U)) && ((xcr0 & 0x6U) == 0x6U)) {
    features |= X86_CPU_FEATURE_AVX;
  }

  if (max_leaf < 7) {
    goto out;
  }

  cpuid(7, 0, &regs);
  if (regs.ebx & (1U << 8U)) {
    features |= X86_CPU_FEATURE_BMI2;
  }
  if ((xcr0 & 0x6U) == 0x6U) {
    if (regs.ebx & (1U << 5U)) {
      features |= X86_CPU_FEATURE_AVX2;
    }
    if (regs.ecx & (1U << 10U)) {
      features |= X86_CPU_FEATURE_VPCLMULQDQ;
    }
  }
  if (os_supports_avx512(xcr0)) {
    if (allow_512bit_vectors(manufacturer, (struct cpu_signature){
                                               .family = family,
                                               .model = model,
                                           })) {
      features |= X86_CPU_FEATURE_ZMM;
    }
    if (regs.ebx & (1U << 30U)) {
      features |= X86_CPU_FEATURE_AVX512BW;
    }
    if (regs.ebx & (1U << 31U)) {
      features |= X86_CPU_FEATURE_AVX512VL;
    }
    if (regs.ecx & (1U << 11U)) {
      features |= X86_CPU_FEATURE_AVX512VNNI;
    }
  }

  cpuid(7, 1, &regs);
  if ((regs.eax & (1U << 4U)) && ((xcr0 & 0x6U) == 0x6U)) {
    features |= X86_CPU_FEATURE_AVXVNNI;
  }

out:
  *x86_cpu_features_storage() = features | X86_CPU_FEATURES_KNOWN;
}

#endif
