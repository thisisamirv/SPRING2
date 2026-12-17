// vendor compression/C code — rewrite would break hot paths / ABI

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

#include "platform.h"
#include "libbsc.h"
#include <array>
#include <cstdlib>
#include <cstring>
#include <iterator>

#ifdef _WIN32
#include <memoryapi.h>
#include <winnt.h>
#endif

namespace {

#if (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2)

#ifdef _MSC_VER
#include <intrin.h>
#endif

struct CpuRegisters {
  unsigned int eax = 0;
  unsigned int ebx = 0;
  unsigned int ecx = 0;
  unsigned int edx = 0;
};

void bsc_cpuid(CpuRegisters &regs, unsigned int level) {
#ifdef _MSC_VER
  std::array<int, 4> registers{};
  __cpuid(registers.data(), static_cast<int>(level));
  auto value = registers.begin();
  regs.eax = static_cast<unsigned int>(*value++);
  regs.ebx = static_cast<unsigned int>(*value++);
  regs.ecx = static_cast<unsigned int>(*value++);
  regs.edx = static_cast<unsigned int>(*value);
#else
  __asm__ __volatile__("xchg %%ebx, %%edi\n\t"
                       "cpuid\n\t"
                       "xchg %%ebx, %%edi"
                       : "=a"(regs.eax), "=D"(regs.ebx), "=c"(regs.ecx),
                         "=d"(regs.edx)
                       : "a"(level), "c"(0));
#endif
}

auto bsc_xgetbv() -> unsigned long long {
#ifdef _MSC_VER
  return _xgetbv(0);
#else
  unsigned int eax = 0;
  unsigned int edx = 0;
  __asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
  return (static_cast<unsigned long long>(edx) << 32U) | eax;
#endif
}

#endif

auto bsc_default_malloc(size_t size) -> void * {
#ifdef _WIN32
  return VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
#else
  return malloc(size);
#endif
}

auto bsc_default_zero_malloc(size_t size) -> void * {
#ifdef _WIN32
  return VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
#else
  return calloc(1, size);
#endif
}

auto bsc_wrap_zero_malloc(size_t size) -> void * {
  void *address = bsc_malloc(size);
  if (address != nullptr) {
    memset(address, 0, size);
  }
  return address;
}

void bsc_default_free(void *address) {
#ifdef _WIN32
  VirtualFree(address, 0, MEM_RELEASE);
#else
  free(address);
#endif
}

struct AllocatorFunctions {
  void *(*malloc_function)(size_t) = bsc_default_malloc;
  void *(*zero_malloc_function)(size_t) = bsc_default_zero_malloc;
  void (*free_function)(void *) = bsc_default_free;
};

auto allocator_functions() -> AllocatorFunctions & {
  static AllocatorFunctions functions;
  return functions;
}

} // namespace

auto bsc_get_cpu_features(void) -> int {
#if (LIBBSC_CPU_FEATURE >= LIBBSC_CPU_FEATURE_SSE2)
  static int cpu_features = -1;
  if (cpu_features >= 0) {
    return cpu_features;
  }

  CpuRegisters regs;
  bsc_cpuid(regs, 0);
  if (regs.eax < 1U) {
    return cpu_features = LIBBSC_CPU_FEATURE_NONE;
  }

  bsc_cpuid(regs, 1);
  if ((regs.edx & (1U << 26U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_NONE;
  }
  if ((regs.ecx & (1U << 0U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE2;
  }
  if ((regs.ecx & (1U << 9U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE3;
  }
  if ((regs.ecx & (1U << 19U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSSE3;
  }
  if ((regs.ecx & (1U << 23U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE41;
  }
  if ((regs.ecx & (1U << 20U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE41;
  }
  if ((regs.ecx & (1U << 28U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }
  if ((regs.ecx & (1U << 27U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }
  constexpr unsigned long long avx_state_mask = 0x6ULL;
  if ((bsc_xgetbv() & avx_state_mask) != avx_state_mask) {
    return cpu_features = LIBBSC_CPU_FEATURE_SSE42;
  }

  bsc_cpuid(regs, 0);
  if (regs.eax < 7U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX;
  }

  bsc_cpuid(regs, 7);
  if ((regs.ebx & (1U << 5U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX;
  }
  if ((regs.ebx & (1U << 16U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  if ((regs.ebx & (1U << 28U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  constexpr unsigned long long avx512_state_mask = 0xE0ULL;
  if ((bsc_xgetbv() & avx512_state_mask) != avx512_state_mask) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX2;
  }
  if ((regs.ebx & (1U << 17U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }
  if ((regs.ebx & (1U << 31U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }
  if ((regs.ebx & (1U << 30U)) == 0U) {
    return cpu_features = LIBBSC_CPU_FEATURE_AVX512CD;
  }

  return cpu_features = LIBBSC_CPU_FEATURE_AVX512BW;
#else
  return LIBBSC_CPU_FEATURE;
#endif
}

auto bsc_malloc(size_t size) -> void * {
  return allocator_functions().malloc_function(size);
}

auto bsc_zero_malloc(size_t size) -> void * {
  return allocator_functions().zero_malloc_function(size);
}

void bsc_free(void *address) { allocator_functions().free_function(address); }

auto bsc_platform_init(int features, void *(*malloc)(size_t size),
                       void *(*zero_malloc)(size_t size),
                       void (*free)(void *address)) -> int {

  if (zero_malloc != nullptr) {
    allocator_functions().zero_malloc_function = zero_malloc;
  } else if (malloc != nullptr) {
    allocator_functions().zero_malloc_function = bsc_wrap_zero_malloc;
  }

  if (malloc != nullptr) {
    allocator_functions().malloc_function = malloc;
  }

  if (free != nullptr) {
    allocator_functions().free_function = free;
  }

  (void)features;
  return LIBBSC_NO_ERROR;
}
