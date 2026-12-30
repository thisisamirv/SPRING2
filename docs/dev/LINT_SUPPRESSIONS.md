# Lint and diagnostic suppression inventory

This inventory covers tracked source files throughout the repository, including `src`, `tests`, `vendor`, `deprecated`, and developer tooling. Locations refer to annotation lines; a range lists both endpoints. Platform-conditional entries are included even when inactive on the current host. Build outputs, ignored files, and external dependencies are excluded.

Counts are sites, not individual check names: 84 clang-tidy sites, 22 inline Cppcheck suppressions and 17 IWYU annotations. The compiler-warning and configuration sections are listed separately. An entry here does not imply that it is necessary or active in every configuration.

`NEXTLINE` affects the next line, `INLINE` affects the annotation's own line, and `RANGE` identifies a matching `BEGIN`/`END` pair. An unqualified `NOLINT` suppresses all clang-tidy checks. IWYU `keep` and `export` annotations manage includes; they are not clang-tidy or Cppcheck suppressions.

## Clang-tidy

- [src/app/main.cpp](../../src/app/main.cpp): 47 NEXTLINE `modernize-deprecated-headers`
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 34 NEXTLINE `bugprone-easily-swappable-parameters` (stable plugin ABI).
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast` for POSIX `dlsym`; RANGE `cppcoreguidelines-pro-bounds-pointer-arithmetic` for libcurl's null-terminated protocol array; NEXTLINE `concurrency-mt-unsafe` for thread-local `dlerror` on Linux.
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): two NEXTLINE `google-runtime-int` sites preserve the OpenSSL module ABI and libcurl's `long` output parameter.
- [src/archive/inspection/assay_detector.cpp](../../src/archive/inspection/assay_detector.cpp): NEXTLINE `cppcoreguidelines-pro-type-const-cast` and `cppcoreguidelines-pro-type-reinterpret-cast` for zlib's legacy byte-stream interface.
- [src/archive/sha256.cpp](../../src/archive/sha256.cpp): 148–234 RANGE `portability-simd-intrinsics`
- [src/capi/spring2_capi.cpp](../../src/capi/spring2_capi.cpp): 177, 281 NEXTLINE `cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays`; 331 NEXTLINE `bugprone-easily-swappable-parameters`
- [src/common/bounded_access.h](../../src/common/bounded_access.h): 22 NEXTLINE `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
- [src/common/core_utils.h](../../src/common/core_utils.h): 17 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void`
- [src/common/platform.cpp](../../src/common/platform.cpp): 37 NEXTLINE `modernize-deprecated-headers`; NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast` for Win32's opaque process attribute buffer; 382 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg` (two-argument `open` needs no variadic mode); 549 NEXTLINE `concurrency-mt-unsafe`
- [src/common/params.h](../../src/common/params.h): 77–206 RANGE `cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays`
- [src/common/progress.h](../../src/common/progress.h): 65, 70 INLINE `cppcoreguidelines-macro-usage`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 71 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr`
- [src/reorder/read_reordering_impl.h](../../src/reorder/read_reordering_impl.h): 2179 INLINE `cppcoreguidelines-owning-memory`
- [src/resource/memory_budget.cpp](../../src/resource/memory_budget.cpp): 92–152 RANGE `cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr,cppcoreguidelines-pro-bounds-pointer-arithmetic`; 169 NEXTLINE `misc-include-cleaner`
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 52 NEXTLINE `hicpp-deprecated-headers,modernize-deprecated-headers`; 386 NEXTLINE `misc-const-correctness`; 606, 618, 1361 NEXTLINE and 1370–1391 RANGE `misc-include-cleaner`; 1379–1389 RANGE `cppcoreguidelines-pro-type-reinterpret-cast`
- [tests/bench/main.cpp](../../tests/bench/main.cpp): NEXTLINE `bugprone-exception-escape` incorrectly reports exceptions from dispatch, which are caught at the program boundary.
- [tests/bench/vendor_workloads.cpp](../../tests/bench/vendor_workloads.cpp): NEXTLINE `misc-const-correctness` retains the standard `main` signature.
- [tests/unit/archive_unit_tests.cpp](../../tests/unit/archive_unit_tests.cpp): two NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast` sites for socket address APIs.
- [tests/support/test_main.cpp](../../tests/support/test_main.cpp): NEXTLINE `misc-const-correctness` retains the standard `main` signature.
- [tests/unit/common_unit_tests.cpp](../../tests/unit/common_unit_tests.cpp): NEXTLINE `cppcoreguidelines-owning-memory` for the owning stream deleter.
- [tools/dev/build_assay_reference.cpp](../../tools/dev/build_assay_reference.cpp): two NEXTLINE `cppcoreguidelines-owning-memory` annotations for streams owned via CRT out-parameters.
- [tools/dev/mint_compat_fixtures.cpp](../../tools/dev/mint_compat_fixtures.cpp): NEXTLINE `bugprone-exception-escape,misc-const-correctness` for the standard `main` signature and caught exceptions.
- [tools/dev/support/archive_spec.cpp](../../tools/dev/support/archive_spec.cpp): NEXTLINE `misc-no-recursion` for depth-limited bundle traversal and `bugprone-suspicious-stringview-data-usage` for bounded `from_chars`.
- [tools/dev/generate_sbom.cpp](../../tools/dev/generate_sbom.cpp): one `cppcoreguidelines-pro-type-reinterpret-cast` for BCrypt output, plus NEXTLINE `bugprone-exception-escape,misc-const-correctness` for `main`.
- [tools/dev/support/archive_spec_digest.cpp](../../tools/dev/support/archive_spec_digest.cpp): three casts for BCrypt's byte-pointer API.
- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): NEXTLINE `bugprone-exception-escape` for the driver's exception boundary.
- [tools/dev/check_archive_spec.cpp](../../tools/dev/check_archive_spec.cpp) and [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): NEXTLINE `misc-const-correctness` retains the standard `main` signature; three NEXTLINE `cppcoreguidelines-pro-type-vararg` sites report cleanup errors without throwing.
- [tools/dev/support/command_runner.cpp](../../tools/dev/support/command_runner.cpp): two NEXTLINE `cppcoreguidelines-pro-type-vararg` sites report cleanup errors without throwing.
- [tools/dev/valgrind_smoke.cpp](../../tools/dev/valgrind_smoke.cpp): NEXTLINE `misc-const-correctness` retains the standard `main` signature.
- [tools/dev/support/assay_reference.cpp](../../tools/dev/support/assay_reference.cpp): NEXTLINE `bugprone-easily-swappable-parameters` retains the existing reference-building API; NEXTLINE `bugprone-suspicious-stringview-data-usage` for bounded `from_chars`.
- [tests/support/command_line.cpp](../../tests/support/command_line.cpp): 95, 98 NEXTLINE `bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe`
- [tests/integration/reorder_integration_tests.cpp](../../tests/integration/reorder_integration_tests.cpp): 65 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tests/support/test_environment.cpp](../../tests/support/test_environment.cpp): 17 NEXTLINE `modernize-deprecated-headers`
- [tests/unit/reorder_unit_tests.cpp](../../tests/unit/reorder_unit_tests.cpp): 120, 190 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tools/dev/support/system-stubs/TargetConditionals.h](../../tools/dev/support/system-stubs/TargetConditionals.h): 5–9 RANGE `cppcoreguidelines-macro-usage`
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): 106, 125, 142, 165 NEXTLINE `misc-include-cleaner`; 116, 156 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg`; 264–368, 3507–4049 RANGE `portability-simd-intrinsics`
- [vendor/libdeflate.c](../../vendor/libdeflate.c): 35 NEXTLINE `bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; 665 NEXTLINE `cppcoreguidelines-avoid-non-const-global-variables`; 4117–5261 RANGE `bugprone-signed-bitwise,readability-identifier-length,readability-math-missing-parentheses,bugprone-implicit-widening-of-multiplication-result,readability-redundant-preprocessor`; 5225–5238 RANGE `misc-redundant-expression`
- [vendor/zlib.c](../../vendor/zlib.c): 868, 874 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; 2695, 2810, 2814 NEXTLINE `misc-include-cleaner`

## Cppcheck

- [src/archive/inspection/archive_audit.cpp](../../src/archive/inspection/archive_audit.cpp): `constParameter` and `constParameterReference` on digest arrays written through spans.
- [src/archive/inspection/assay_bisulfite.cpp](../../src/archive/inspection/assay_bisulfite.cpp): `mismatchingContainerExpression` on an iterator returned by a search of the same read.
- [tools/dev/support/compile_database.cpp](../../tools/dev/support/compile_database.cpp): two `accessMoved` findings on moves into the returned object.
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): `returnReference` on a member of a static model.
- [vendor/zlib.c](../../vendor/zlib.c): `unassignedVariable` on an array initialized through a helper and `knownConditionTrueFalse` on a variable extra-bit count.
- [vendor/httplib.h](../../vendor/httplib.h): nine `unreadVariable` findings on RAII guards that hold socket or logger mutexes for their enclosing scopes.
- [tests/bench/vendor_workloads.cpp](../../tests/bench/vendor_workloads.cpp): `knownConditionTrueFalse` on a check that a decoder preserved its input.
- [vendor/libdeflate.c](../../vendor/libdeflate.c): two `preprocessorErrorDirective` findings on unsupported compiler-version branches.
- [vendor/libsais.c](../../vendor/libsais.c): `unassignedVariable` on scratch buckets initialized by the selected counting routine.
- [vendor/zlib.c](../../vendor/zlib.c): `knownConditionTrueFalse` on a byte-order probe whose other branch is required on big-endian targets.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): file-specific `noExplicitConstructor` exclusion for doctest's conversion API.

## IWYU include annotations

- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 72 KEEP `windows.h`
- [src/common/platform.cpp](../../src/common/platform.cpp): 25 KEEP `windows.h`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 16 KEEP `windows.h`
- [src/pch.h](../../src/pch.h): 9–42 EXPORT RANGE
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 29 KEEP `windows.h`; 40 KEEP `mach/mach.h`
- [tests/support/measured_process.cpp](../../tests/support/measured_process.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): 43 KEEP `windows.h`
- [tools/dev/generate_sbom.cpp](../../tools/dev/generate_sbom.cpp): KEEP `windows.h` for BCrypt declarations.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp) and [tools/dev/support/compile_database.cpp](../../tools/dev/support/compile_database.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/support/lint_cache.cpp](../../tools/dev/support/lint_cache.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/support/archive_spec_digest.cpp](../../tools/dev/support/archive_spec_digest.cpp): KEEP `windows.h` for BCrypt declarations.
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): 83 KEEP `sys/stat.h`; 84 KEEP `sys/types.h`
- [vendor/libdeflate.c](../../vendor/libdeflate.c): 170 KEEP `TargetConditionals.h`; 173 KEEP `windows.h`

## Compiler-warning directives

These are compiler diagnostics, not the inline clang-tidy, Cppcheck, or IWYU sites counted above. In the lists below each entry is `line:warning`.

- [tests/support/doctest/doctest.h](../../tests/support/doctest/doctest.h): uses `clang system_header` and the following compiler-warning directives:
  - Clang: `-Wunknown-pragmas`, `-Wunknown-warning-option`, `-Wweak-vtables`, `-Wpadded`, `-Wmissing-prototypes`, `-Wc++98-compat`, `-Wc++98-compat-pedantic`, `-Wunsafe-buffer-usage`, `-Wunused-macros`, `-Wnon-virtual-dtor`, `-Wdeprecated`, `-Wglobal-constructors`, `-Wexit-time-destructors`, `-Wsign-conversion`, `-Wshorten-64-to-32`, `-Wmissing-variable-declarations`, `-Wswitch`, `-Wswitch-enum`, `-Wcovered-switch-default`, `-Wmissing-noreturn`, `-Wdisabled-macro-expansion`, `-Wmissing-braces`, `-Wmissing-field-initializers`, `-Wunused-member-function`, `-Wunused-function`, `-Wnrvo`.
  - Clang, continued: `-Wunused-function`, `-Wglobal-constructors`, `-Wmicrosoft-cast`, `-Wsign-conversion`, `-Wsign-compare`, `-Wunused-comparison`, `-Wsign-conversion`, `-Wsign-compare`, `-Wexit-time-destructors`, `-Wexit-time-destructors`, `-Wunused-macros`, `-Wswitch-enum`, `-Wnonportable-system-include-path`, `-Wdeprecated-declarations`, `-Wcovered-switch-default`, `-Wdeprecated-declarations`, `-Wnull-dereference`.
  - GCC: `-Wunknown-pragmas`, `-Wpragmas`, `-Weffc++`, `-Wstrict-overflow`, `-Wstrict-aliasing`, `-Wmissing-declarations`, `-Wuseless-cast`, `-Wnoexcept`, `-Wctor-dtor-privacy`, `-Wnon-virtual-dtor`, `-Wsign-promo`, `-Wconversion`, `-Wsign-conversion`, `-Wmissing-field-initializers`, `-Wmissing-braces`, `-Wswitch`, `-Wswitch-enum`, `-Wswitch-default`, `-Wunsafe-loop-optimizations`, `-Wold-style-cast`, `-Wunused-function`, `-Wmultiple-inheritance`, `-Wsuggest-attribute`, `-Wnrvo`.
  - GCC, continued: `-Wredundant-decls`, `-Wsign-conversion`, `-Wsign-compare`, `-Wsign-conversion`, `-Wsign-compare`, `-Wuseless-cast`, `-Wmissing-field-initializers`, `-Wswitch-enum`, `-Wcatch-value`, `-Wdeprecated-declarations`, `-Wnull-dereference`, `-Wmaybe-uninitialized`.
  - MSVC: `4514`, `4571`, `4710`, `4711`, `4616`, `4619`, `4996`, `4706`, `4512`, `4127`, `4820`, `4625`, `4626`, `5027`, `5026`, `4640`, `5045`, `5264`, `26439`, `26495`, `26451`, `26444`, `26812`, `4623`, `4267`, `4530`, `4577`, `4774`, `4365`, `5039`, `4800`, `5245`.
  - MSVC, continued: `4643`, `5285`, `4866`, `4180`, `4388`, `4389`, `4018`, `4388`, `4389`, `4018`, `4800`, `26434`, `4866`, `4640`, `4061`, `4350`, `4625`, `4668`, `4774`, `4820`, `5026`, `5045`, `5262`, `4101`, `4007`, `4738`, `26434`.
- [vendor/libdeflate.c](../../vendor/libdeflate.c): MSVC 182:`4146`, 183:`4018`, 184:`4244`, 185:`4267`, 186:`4310`.
- [vendor/zlib.c](../../vendor/zlib.c): Borland 234:`8004`, 235:`8008`, 236:`8066`.

## Driver and build configuration

- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): globally excludes `fuchsia-*`, `zircon-*`, `llvmlibc-*`, `altera-*`, `abseil-*`, `llvm-prefer-static-over-anonymous-namespace`, `llvm-header-guard`, and `clang-analyzer-optin.core.EnumCastOutOfRange`.
- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): excludes `boost-use-ranges` and `llvm-use-ranges`; the project uses C++20 standard algorithms rather than Boost or LLVM range wrappers. `modernize-use-ranges` remains enabled.
- [tests/support/json.cpp](../../tests/support/json.cpp): `misc-no-recursion` is disabled for recursive JSON parsing and serialization, including the standard-library visitor call chain.
- [.clang-tidy](../../.clang-tidy): cognitive-complexity analysis ignores macro expansions, including doctest assertion machinery, while still analyzing ordinary control flow.
- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): per-file exclusions: `libdeflate.c` and `libsais.c` exclude `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; `zlib.c` excludes `bugprone-easily-swappable-parameters,bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; `libbsc.cpp` and `xxhash.h` exclude `bugprone-easily-swappable-parameters` for established interfaces; `memory_budget_operators.cpp` excludes `readability-inconsistent-declaration-parameter-name`.
- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): `doctest.h` has file-specific exclusions for its bundled framework API and implementation idioms; namespace-comment checks are excluded because its non-license comments were removed. Magic-number checks remain enabled.
- [tools/dev/clang_tidy.cpp](../../tools/dev/clang_tidy.cpp): C files exclude `bugprone-casting-through-void`. The compile-database header filter is `^$`; standalone headers are handled separately.
- [.clang-tidy](../../.clang-tidy): configures identifier-length thresholds and headers ignored by `misc-include-cleaner`. Magic-number checks use clang-tidy defaults.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): globally suppresses `missingIncludeSystem`. Cppcheck does not receive real system headers, and its informational missing-header notices make the driver fail.
- [cmake/Clangd.cmake:20](../../cmake/Clangd.cmake#L20): generated clangd configuration disables `-Wempty-translation-unit`, suppresses diagnostics for `.in` files, and disables missing/unused include diagnostics for vendor files.
- [cmake/Targets.cmake](../../cmake/Targets.cmake): lines 36 and 81 mark dependency include directories as `SYSTEM`; [cmake/Vendors.cmake](../../cmake/Vendors.cmake) does likewise for PTHash.
- [cmake/Vendors.cmake](../../cmake/Vendors.cmake): `-Wno-unused-variable` for the libbsc and zlib targets.
- [.github/workflows/ci.yml](../../.github/workflows/ci.yml): 1139, 1144 disable `-Wstringop-overflow` and `-Warray-bounds` in sanitizer jobs.
