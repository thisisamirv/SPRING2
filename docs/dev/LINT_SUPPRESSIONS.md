# Lint and diagnostic suppression inventory

This inventory covers tracked source files throughout the repository, including
`src`, `tests`, `vendor`, `deprecated`, and developer tooling. Locations refer
to annotation lines; a range lists both endpoints. Platform-conditional entries
are included even when inactive on the current host. Build outputs, ignored
files, and external dependencies are excluded.

Counts are sites, not individual check names: 49 clang-tidy sites, no inline
Cppcheck suppressions, 11 IWYU annotations, and no Python suppressions. The
compiler-warning and configuration sections are listed separately. An entry
here does not imply that it is necessary or active in every configuration.

`NEXTLINE` affects the next line, `INLINE` affects the annotation's own line,
and `RANGE` identifies a matching `BEGIN`/`END` pair. An unqualified `NOLINT`
suppresses all clang-tidy checks. IWYU `keep` and `export` annotations manage
includes; they are not clang-tidy or Cppcheck suppressions.

## Clang-tidy

- [src/app/main.cpp](../../src/app/main.cpp): 47 NEXTLINE `modernize-deprecated-headers`
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 34 NEXTLINE `bugprone-easily-swappable-parameters` (stable plugin ABI).
- [src/archive/sha256.cpp](../../src/archive/sha256.cpp): 148–234 RANGE `portability-simd-intrinsics`
- [src/capi/spring2_capi.cpp](../../src/capi/spring2_capi.cpp): 177, 281 NEXTLINE `cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays`; 331 NEXTLINE `bugprone-easily-swappable-parameters`
- [src/common/bounded_access.h](../../src/common/bounded_access.h): 22 NEXTLINE `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
- [src/common/core_utils.h](../../src/common/core_utils.h): 17 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void`
- [src/common/platform.cpp](../../src/common/platform.cpp): 37 NEXTLINE `modernize-deprecated-headers`; 382 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg` (two-argument `open` needs no variadic mode); 549 NEXTLINE `concurrency-mt-unsafe`
- [src/common/params.h](../../src/common/params.h): 77–206 RANGE `cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays`
- [src/common/progress.h](../../src/common/progress.h): 65, 70 INLINE `cppcoreguidelines-macro-usage`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 71 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr`
- [src/reorder/read_reordering_impl.h](../../src/reorder/read_reordering_impl.h): 2179 INLINE `cppcoreguidelines-owning-memory`
- [src/resource/memory_budget.cpp](../../src/resource/memory_budget.cpp): 92–152 RANGE `cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr,cppcoreguidelines-pro-bounds-pointer-arithmetic`; 169 NEXTLINE `misc-include-cleaner`
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 52 NEXTLINE `hicpp-deprecated-headers,modernize-deprecated-headers`; 386 NEXTLINE `misc-const-correctness`; 606, 618, 1361 NEXTLINE and 1370–1391 RANGE `misc-include-cleaner`; 1379–1389 RANGE `cppcoreguidelines-pro-type-reinterpret-cast`
- [tests/integration/integration_test_support.cpp](../../tests/integration/integration_test_support.cpp): 559, 562 NEXTLINE `bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe`
- [tests/integration/reorder_integration_tests.cpp](../../tests/integration/reorder_integration_tests.cpp): 65 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tests/support/test_environment.cpp](../../tests/support/test_environment.cpp): 17 NEXTLINE `modernize-deprecated-headers`
- [tests/unit/reorder_unit_tests.cpp](../../tests/unit/reorder_unit_tests.cpp): 120, 190 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tools/dev/lint/system-stubs/TargetConditionals.h](../../tools/dev/lint/system-stubs/TargetConditionals.h): 5–9 RANGE `cppcoreguidelines-macro-usage`
- [vendor/scripts/libbsc.cpp](../../vendor/scripts/libbsc.cpp): 106, 125, 142, 165 NEXTLINE `misc-include-cleaner`; 116, 156 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg`; 264–368, 3507–4049 RANGE `portability-simd-intrinsics`
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): 35 NEXTLINE `bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; 665 NEXTLINE `cppcoreguidelines-avoid-non-const-global-variables`; 4117–5261 RANGE `bugprone-signed-bitwise,readability-identifier-length,readability-math-missing-parentheses,bugprone-implicit-widening-of-multiplication-result,readability-redundant-preprocessor`; 5225–5238 RANGE `misc-redundant-expression`
- [vendor/scripts/zlib.c](../../vendor/scripts/zlib.c): 868, 874 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; 2695, 2810, 2814 NEXTLINE `misc-include-cleaner`

## Cppcheck

No inline suppressions. The remaining driver-level suppression is listed below.

## IWYU include annotations

- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 72 KEEP `windows.h`
- [src/common/platform.cpp](../../src/common/platform.cpp): 25 KEEP `windows.h`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 16 KEEP `windows.h`
- [src/pch.h](../../src/pch.h): 9–42 EXPORT RANGE
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 29 KEEP `windows.h`; 40 KEEP `mach/mach.h`
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): 43 KEEP `windows.h`
- [vendor/scripts/libbsc.cpp](../../vendor/scripts/libbsc.cpp): 83 KEEP `sys/stat.h`; 84 KEEP `sys/types.h`
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): 170 KEEP `TargetConditionals.h`; 173 KEEP `windows.h`

## Python lint and type-check suppressions

None.

## Compiler-warning directives

These are compiler diagnostics, not the inline clang-tidy, Cppcheck, or IWYU
sites counted above. In the lists below each entry is `line:warning`.

- [tests/support/doctest.h](../../tests/support/doctest.h): uses `clang system_header` and the following compiler-warning directives:
  - Clang: `-Wunknown-pragmas`, `-Wunknown-warning-option`, `-Wweak-vtables`, `-Wpadded`, `-Wmissing-prototypes`, `-Wc++98-compat`, `-Wc++98-compat-pedantic`, `-Wunsafe-buffer-usage`, `-Wunused-macros`, `-Wnon-virtual-dtor`, `-Wdeprecated`, `-Wglobal-constructors`, `-Wexit-time-destructors`, `-Wsign-conversion`, `-Wshorten-64-to-32`, `-Wmissing-variable-declarations`, `-Wswitch`, `-Wswitch-enum`, `-Wcovered-switch-default`, `-Wmissing-noreturn`, `-Wdisabled-macro-expansion`, `-Wmissing-braces`, `-Wmissing-field-initializers`, `-Wunused-member-function`, `-Wunused-function`, `-Wnrvo`.
  - Clang, continued: `-Wunused-function`, `-Wglobal-constructors`, `-Wmicrosoft-cast`, `-Wsign-conversion`, `-Wsign-compare`, `-Wunused-comparison`, `-Wsign-conversion`, `-Wsign-compare`, `-Wexit-time-destructors`, `-Wexit-time-destructors`, `-Wunused-macros`, `-Wswitch-enum`, `-Wnonportable-system-include-path`, `-Wdeprecated-declarations`, `-Wcovered-switch-default`, `-Wdeprecated-declarations`, `-Wnull-dereference`.
  - GCC: `-Wunknown-pragmas`, `-Wpragmas`, `-Weffc++`, `-Wstrict-overflow`, `-Wstrict-aliasing`, `-Wmissing-declarations`, `-Wuseless-cast`, `-Wnoexcept`, `-Wctor-dtor-privacy`, `-Wnon-virtual-dtor`, `-Wsign-promo`, `-Wconversion`, `-Wsign-conversion`, `-Wmissing-field-initializers`, `-Wmissing-braces`, `-Wswitch`, `-Wswitch-enum`, `-Wswitch-default`, `-Wunsafe-loop-optimizations`, `-Wold-style-cast`, `-Wunused-function`, `-Wmultiple-inheritance`, `-Wsuggest-attribute`, `-Wnrvo`.
  - GCC, continued: `-Wredundant-decls`, `-Wsign-conversion`, `-Wsign-compare`, `-Wsign-conversion`, `-Wsign-compare`, `-Wuseless-cast`, `-Wmissing-field-initializers`, `-Wswitch-enum`, `-Wcatch-value`, `-Wdeprecated-declarations`, `-Wnull-dereference`, `-Wmaybe-uninitialized`.
  - MSVC: `4514`, `4571`, `4710`, `4711`, `4616`, `4619`, `4996`, `4706`, `4512`, `4127`, `4820`, `4625`, `4626`, `5027`, `5026`, `4640`, `5045`, `5264`, `26439`, `26495`, `26451`, `26444`, `26812`, `4623`, `4267`, `4530`, `4577`, `4774`, `4365`, `5039`, `4800`, `5245`.
  - MSVC, continued: `4643`, `5285`, `4866`, `4180`, `4388`, `4389`, `4018`, `4388`, `4389`, `4018`, `4800`, `26434`, `4866`, `4640`, `4061`, `4350`, `4625`, `4668`, `4774`, `4820`, `5026`, `5045`, `5262`, `4101`, `4007`, `4738`, `26434`.
- [vendor/scripts/libdeflate.c](../../vendor/scripts/libdeflate.c): MSVC 182:`4146`, 183:`4018`, 184:`4244`, 185:`4267`, 186:`4310`.
- [vendor/scripts/zlib.c](../../vendor/scripts/zlib.c): Borland 234:`8004`, 235:`8008`, 236:`8066`.

## Driver and build configuration

- [tools/dev/lint/clang_tidy.py:71](../../tools/dev/lint/clang_tidy.py#L71): globally excludes `fuchsia-*`, `zircon-*`, `llvmlibc-*`, `altera-*`, `abseil-*`, `llvm-prefer-static-over-anonymous-namespace`, `llvm-header-guard`, and `clang-analyzer-optin.core.EnumCastOutOfRange`.
- [tools/dev/lint/clang_tidy.py:83](../../tools/dev/lint/clang_tidy.py#L83): per-file exclusions: `libdeflate.c` and `libsais.c` exclude `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; `zlib.c` excludes `bugprone-easily-swappable-parameters,bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; `libbsc.cpp` and `xxhash.h` exclude `bugprone-easily-swappable-parameters` for established interfaces; `memory_budget_operators.cpp` excludes `readability-inconsistent-declaration-parameter-name`.
- [tools/dev/lint/clang_tidy.py](../../tools/dev/lint/clang_tidy.py): `doctest.h` has file-specific exclusions for its bundled framework API and implementation idioms; namespace-comment checks are excluded because its non-license comments were removed. Magic-number checks remain enabled.
- [tools/dev/lint/clang_tidy.py:226](../../tools/dev/lint/clang_tidy.py#L226): C files exclude `bugprone-casting-through-void`. [Line 679](../../tools/dev/lint/clang_tidy.py#L679) sets the compile-database header filter to `^$`; standalone headers are handled separately.
- [.clang-tidy](../../.clang-tidy): configures identifier-length thresholds and headers ignored by `misc-include-cleaner`. Magic-number checks use clang-tidy defaults.
- [tools/dev/lint/cppcheck.py:52](../../tools/dev/lint/cppcheck.py#L52): globally suppresses `missingIncludeSystem`; line 133 applies it. Cppcheck does not receive real system headers, and its informational missing-header notices make the driver fail.
- [cmake/Clangd.cmake:20](../../cmake/Clangd.cmake#L20): generated clangd configuration disables `-Wempty-translation-unit`, suppresses diagnostics for `.in` files, and disables missing/unused include diagnostics for vendor files.
- [cmake/Targets.cmake](../../cmake/Targets.cmake): lines 36 and 81 mark dependency include directories as `SYSTEM`; [vendor/cmake/pthash.cmake:8](../../vendor/cmake/pthash.cmake#L8) does likewise for PTHash.
- [vendor/cmake/libbsc.cmake:40](../../vendor/cmake/libbsc.cmake#L40) and [vendor/cmake/zlib.cmake:42](../../vendor/cmake/zlib.cmake#L42): `-Wno-unused-variable` for the respective vendor targets.
- [.github/workflows/ci.yml](../../.github/workflows/ci.yml): 1139, 1144 disable `-Wstringop-overflow` and `-Warray-bounds` in sanitizer jobs.
