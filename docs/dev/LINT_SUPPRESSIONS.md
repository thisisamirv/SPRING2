# Lint and diagnostic suppression inventory

This inventory covers tracked source files throughout the repository, including
`src`, `tests`, `vendor`, `deprecated`, and developer tooling. Locations refer
to annotation lines; a range lists both endpoints. Platform-conditional entries
are included even when inactive on the current host. Build outputs, ignored
files, and external dependencies are excluded.

Counts are sites, not individual check names: 77 clang-tidy sites, no inline
Cppcheck suppressions, 16 IWYU annotations, and no Python suppressions. The
compiler-warning and configuration sections are listed separately. An entry
here does not imply that it is necessary or active in every configuration.

`NEXTLINE` affects the next line, `INLINE` affects the annotation's own line,
and `RANGE` identifies a matching `BEGIN`/`END` pair. An unqualified `NOLINT`
suppresses all clang-tidy checks. IWYU `keep` and `export` annotations manage
includes; they are not clang-tidy or Cppcheck suppressions.

## Clang-tidy

- [deprecated/tests/assay_integration_tests.cpp](../../deprecated/tests/assay_integration_tests.cpp): 1653 NEXTLINE `readability-function-cognitive-complexity`
- [deprecated/tests/assay_unit_tests.cpp](../../deprecated/tests/assay_unit_tests.cpp): 57–2352 RANGE `cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers`; 294 NEXTLINE `readability-function-cognitive-complexity`
- [src/app/main.cpp](../../src/app/main.cpp): 58 NEXTLINE `modernize-deprecated-headers`
- [src/archive/sha256.cpp](../../src/archive/sha256.cpp): 136–221 RANGE `portability-simd-intrinsics`
- [src/capi/spring2_capi.cpp](../../src/capi/spring2_capi.cpp): 177, 281 NEXTLINE `cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays`; 331 NEXTLINE `bugprone-easily-swappable-parameters`
- [src/common/bounded_access.h](../../src/common/bounded_access.h): 22 NEXTLINE `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
- [src/common/core_utils.h](../../src/common/core_utils.h): 11, 16, 22, 28 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void`
- [src/common/environment.h](../../src/common/environment.h): 85 NEXTLINE `concurrency-mt-unsafe`
- [src/common/params.h](../../src/common/params.h): 75–203 RANGE `cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays`
- [src/common/progress.h](../../src/common/progress.h): 65, 70 INLINE `cppcoreguidelines-macro-usage`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 71 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr`
- [src/compression/text_format.cpp](../../src/compression/text_format.cpp): 60 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast`
- [src/compression/workflow/compression_workflow.cpp](../../src/compression/workflow/compression_workflow.cpp): 842 INLINE `cppcoreguidelines-pro-type-member-init,hicpp-member-init`
- [src/encode/encoder_impl.h](../../src/encode/encoder_impl.h): 141 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast`; 435–1191, 1494–1928 RANGE `readability-function-cognitive-complexity`
- [src/reorder/read_reordering_impl.h](../../src/reorder/read_reordering_impl.h): 206–390, 644–907, 911–1603, 1789–2371 RANGE `readability-function-cognitive-complexity`; 2041 INLINE `cppcoreguidelines-owning-memory`
- [src/resource/memory_budget.cpp](../../src/resource/memory_budget.cpp): 92–152 RANGE `cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr,cppcoreguidelines-pro-bounds-pointer-arithmetic`; 169 NEXTLINE `misc-include-cleaner`
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 51 NEXTLINE `hicpp-deprecated-headers,modernize-deprecated-headers`; 385 NEXTLINE `misc-const-correctness`; 601, 613, 1354 NEXTLINE and 1363–1384 RANGE `misc-include-cleaner`; 1372–1382 RANGE `cppcoreguidelines-pro-type-reinterpret-cast`
- [tests/capi/capi_tests.c](../../tests/capi/capi_tests.c): 37, 50, 146, 431, 542, 560 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`
- [tests/capi/consumer/main.c](../../tests/capi/consumer/main.c): 14, 27 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`
- [tests/integration/alignment_integration_tests.cpp](../../tests/integration/alignment_integration_tests.cpp): 375, 646 NEXTLINE `readability-function-cognitive-complexity`
- [tests/integration/integration_test_support.cpp](../../tests/integration/integration_test_support.cpp): 40 NEXTLINE `modernize-deprecated-headers`; 569, 573 NEXTLINE `bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe`; 604 NEXTLINE `concurrency-mt-unsafe`
- [tests/integration/reorder_integration_tests.cpp](../../tests/integration/reorder_integration_tests.cpp): 59 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tests/support/doctest.h](../../tests/support/doctest.h): 129 INLINE `bugprone-macro-parentheses`; 21–9234 RANGE `google-explicit-constructor,google-runtime-int,google-runtime-float,bugprone-empty-catch,bugprone-invalid-enum-default-initialization,bugprone-macro-parentheses,bugprone-signed-bitwise,cppcoreguidelines-avoid-c-arrays,cppcoreguidelines-avoid-non-const-global-variables,cppcoreguidelines-explicit-constructor,cppcoreguidelines-macro-usage,cppcoreguidelines-missing-std-forward,cppcoreguidelines-non-private-member-variables-in-classes,cppcoreguidelines-owning-memory,cppcoreguidelines-pro-type-const-cast,cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-pro-type-union-access,cppcoreguidelines-rvalue-reference-param-not-moved,cppcoreguidelines-use-enum-class,google-build-using-namespace,misc-explicit-constructor,misc-non-private-member-variables-in-classes,misc-static-initialization-cycle,modernize-avoid-c-arrays,modernize-type-traits,modernize-use-constraints,modernize-use-trailing-return-type,performance-enum-size,readability-identifier-length,readability-redundant-typename`
- [tests/unit/encode_unit_tests.cpp](../../tests/unit/encode_unit_tests.cpp): 25 INLINE `modernize-deprecated-headers`; 61 NEXTLINE `concurrency-mt-unsafe`
- [tests/unit/reorder_unit_tests.cpp](../../tests/unit/reorder_unit_tests.cpp): 105, 172 INLINE all checks
- [tools/dev/lint/system-stubs/TargetConditionals.h](../../tools/dev/lint/system-stubs/TargetConditionals.h): 5–9 RANGE `cppcoreguidelines-macro-usage`
- [vendor/scripts/libbsc.cpp](../../vendor/scripts/libbsc.cpp): 98, 117, 134, 157 NEXTLINE `misc-include-cleaner`; 108, 148 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg`; 244–340, 3255–3887 RANGE `portability-simd-intrinsics`
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): 35 NEXTLINE `bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; 654 NEXTLINE `cppcoreguidelines-avoid-non-const-global-variables`; 3922–4979 RANGE `bugprone-signed-bitwise,readability-identifier-length,readability-function-cognitive-complexity,bugprone-easily-swappable-parameters,cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers,readability-math-missing-parentheses,bugprone-implicit-widening-of-multiplication-result,readability-redundant-preprocessor`; 4943–4956 RANGE `misc-redundant-expression`
- [vendor/scripts/pthash.hpp](../../vendor/scripts/pthash.hpp): 413 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast`
- [vendor/scripts/zlib.c](../../vendor/scripts/zlib.c): 837, 843 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; 2604, 2719, 2723 NEXTLINE `misc-include-cleaner`

## Cppcheck

No inline suppressions. The remaining driver-level suppression is listed below.

## IWYU include annotations

- [src/app/main.cpp](../../src/app/main.cpp): 50 KEEP `windows.h`
- [src/common/environment.h](../../src/common/environment.h): 19 KEEP `windows.h`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 16 KEEP `windows.h`
- [src/pch.h](../../src/pch.h): 9–42 EXPORT RANGE
- [src/resource/disk_budget.cpp](../../src/resource/disk_budget.cpp): 27 KEEP `windows.h`
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 30 KEEP `windows.h`; 41 KEEP `mach/mach.h`
- [tests/integration/integration_test_support.cpp](../../tests/integration/integration_test_support.cpp): 35 KEEP `windows.h`
- [tests/smoke/smoke_test_support.cpp](../../tests/smoke/smoke_test_support.cpp): 36 KEEP `windows.h`
- [tests/support/doctest.h](../../tests/support/doctest.h): 4794 EXPORT `AfxWin.h`; 4796 EXPORT `windows.h`
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): 43 KEEP `windows.h`
- [vendor/scripts/libbsc.cpp](../../vendor/scripts/libbsc.cpp): 83 KEEP `sys/stat.h`; 84 KEEP `sys/types.h`
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): 169 KEEP `TargetConditionals.h`; 172 KEEP `windows.h`

## Python lint and type-check suppressions

None.

## Compiler-warning directives

These are compiler diagnostics, not the inline clang-tidy, Cppcheck, or IWYU
sites counted above. In the lists below each entry is `line:warning`.

- [tests/support/doctest.h](../../tests/support/doctest.h): 24 `clang system_header`. Its warning-control macros are defined at 96–137 and invoked as follows:
  - Clang: 142:`-Wunknown-pragmas`, 143:`-Wunknown-warning-option`, 144:`-Wweak-vtables`, 145:`-Wpadded`, 146:`-Wmissing-prototypes`, 147:`-Wc++98-compat`, 148:`-Wc++98-compat-pedantic`, 149:`-Wunsafe-buffer-usage`, 150:`-Wunused-macros`, 198:`-Wnon-virtual-dtor`, 199:`-Wdeprecated`, 213:`-Wglobal-constructors`, 214:`-Wexit-time-destructors`, 215:`-Wsign-conversion`, 216:`-Wshorten-64-to-32`, 217:`-Wmissing-variable-declarations`, 218:`-Wswitch`, 219:`-Wswitch-enum`, 220:`-Wcovered-switch-default`, 221:`-Wmissing-noreturn`, 222:`-Wdisabled-macro-expansion`, 223:`-Wmissing-braces`, 224:`-Wmissing-field-initializers`, 225:`-Wunused-member-function`, 226:`-Wunused-function`, 227:`-Wnrvo`.
  - Clang, continued: 500:`-Wunused-function`, 509:`-Wglobal-constructors`, 1092:`-Wmicrosoft-cast`, 1572:`-Wsign-conversion`, 1573:`-Wsign-compare`, 1823:`-Wunused-comparison`, 1851:`-Wsign-conversion`, 1852:`-Wsign-compare`, 2231:`-Wexit-time-destructors`, 2866:`-Wexit-time-destructors`, 4049:`-Wunused-macros`, 4692:`-Wswitch-enum`, 4753:`-Wnonportable-system-include-path`, 4854:`-Wdeprecated-declarations`, 4865:`-Wcovered-switch-default`, 6500:`-Wdeprecated-declarations`, 6753:`-Wnull-dereference`.
  - GCC: 153:`-Wunknown-pragmas`, 154:`-Wpragmas`, 155:`-Weffc++`, 156:`-Wstrict-overflow`, 157:`-Wstrict-aliasing`, 158:`-Wmissing-declarations`, 159:`-Wuseless-cast`, 160:`-Wnoexcept`, 201:`-Wctor-dtor-privacy`, 202:`-Wnon-virtual-dtor`, 203:`-Wsign-promo`, 229:`-Wconversion`, 230:`-Wsign-conversion`, 231:`-Wmissing-field-initializers`, 232:`-Wmissing-braces`, 233:`-Wswitch`, 234:`-Wswitch-enum`, 235:`-Wswitch-default`, 236:`-Wunsafe-loop-optimizations`, 237:`-Wold-style-cast`, 238:`-Wunused-function`, 239:`-Wmultiple-inheritance`, 240:`-Wsuggest-attribute`, 241:`-Wnrvo`.
  - GCC, continued: 550:`-Wredundant-decls`, 1576:`-Wsign-conversion`, 1577:`-Wsign-compare`, 1855:`-Wsign-conversion`, 1856:`-Wsign-compare`, 2734:`-Wuseless-cast`, 2867:`-Wmissing-field-initializers`, 4694:`-Wswitch-enum`, 6450:`-Wcatch-value`, 6499:`-Wdeprecated-declarations`, 6754:`-Wnull-dereference`, 8470:`-Wmaybe-uninitialized`.
  - MSVC: 164:`4514`, 165:`4571`, 166:`4710`, 167:`4711`, 169:`4616`, 170:`4619`, 171:`4996`, 172:`4706`, 173:`4512`, 174:`4127`, 175:`4820`, 176:`4625`, 177:`4626`, 178:`5027`, 179:`5026`, 180:`4640`, 181:`5045`, 182:`5264`, 184:`26439`, 185:`26495`, 186:`26451`, 187:`26444`, 188:`26812`, 205:`4623`, 243:`4267`, 244:`4530`, 245:`4577`, 246:`4774`, 247:`4365`, 248:`5039`, 249:`4800`, 250:`5245`.
  - MSVC, continued: 580:`4643`, 582:`5285`, 1056:`4866`, 1089:`4180`, 1582:`4388`, 1583:`4389`, 1584:`4018`, 1860:`4388`, 1861:`4389`, 1862:`4018`, 1875:`4800`, 2119:`26434`, 2349:`4866`, 2865:`4640`, 4683:`4061`, 4757:`4350`, 4762:`4625`, 4765:`4668`, 4766:`4774`, 4767:`4820`, 4772:`5026`, 4777:`5045`, 4780:`5262`, 6166:`4101`, 6597:`4007`, 6719:`4738`, 8740:`26434`.
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): MSVC 181:`4146`, 182:`4018`, 183:`4244`, 184:`4267`, 185:`4310`.
- [vendor/scripts/zlib.c](../../vendor/scripts/zlib.c): Borland 225:`8004`, 226:`8008`, 227:`8066`.

## Driver and build configuration

- [tools/dev/lint/clang_tidy.py:65](../../tools/dev/lint/clang_tidy.py#L65): globally excludes `fuchsia-*`, `zircon-*`, `llvmlibc-*`, `altera-*`, `abseil-*`, `llvm-prefer-static-over-anonymous-namespace`, `llvm-header-guard`, and `clang-analyzer-optin.core.EnumCastOutOfRange`.
- [tools/dev/lint/clang_tidy.py:77](../../tools/dev/lint/clang_tidy.py#L77): per-file exclusions: `libdeflate.c` and `libsais.c` exclude `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; `zlib.c` excludes `bugprone-easily-swappable-parameters,bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; `libbsc.cpp` and `xxhash.h` exclude `bugprone-easily-swappable-parameters`; `memory_budget_operators.cpp` excludes `readability-inconsistent-declaration-parameter-name`.
- [tools/dev/lint/clang_tidy.py:184](../../tools/dev/lint/clang_tidy.py#L184): C files exclude `bugprone-casting-through-void`. [Line 638](../../tools/dev/lint/clang_tidy.py#L638) sets the compile-database header filter to `^$`; standalone headers are handled separately.
- [.clang-tidy](../../.clang-tidy): lines 16–27 configure ignored identifier names and magic-number values; line 35 configures headers ignored by `misc-include-cleaner`.
- [tools/dev/lint/cppcheck.py:50](../../tools/dev/lint/cppcheck.py#L50): globally suppresses `missingIncludeSystem`; line 133 applies it. Cppcheck does not receive real system headers, and its informational missing-header notices make the driver fail.
- [cmake/Clangd.cmake:20](../../cmake/Clangd.cmake#L20): generated clangd configuration disables `-Wempty-translation-unit`, suppresses diagnostics for `.in` files, and disables missing/unused include diagnostics for vendor files.
- [cmake/Targets.cmake](../../cmake/Targets.cmake): lines 36 and 81 mark dependency include directories as `SYSTEM`; [vendor/cmake/pthash.cmake:8](../../vendor/cmake/pthash.cmake#L8) does likewise for PTHash.
- [vendor/cmake/libbsc.cmake:40](../../vendor/cmake/libbsc.cmake#L40) and [vendor/cmake/zlib.cmake:42](../../vendor/cmake/zlib.cmake#L42): `-Wno-unused-variable` for the respective vendor targets.
- [.github/workflows/ci.yml](../../.github/workflows/ci.yml): 1139, 1144 disable `-Wstringop-overflow` and `-Warray-bounds` in sanitizer jobs.
