# Formatting and static analysis

Format C++ with `clang-format`. GNU Make provides `make clang-tidy` and `make cppcheck`. Both lint targets cover `src`, `vendor`, `tests`, `tools/dev`, and `include`; clang-tidy checks headers under `include` explicitly, while other directories are scanned for source files. Install clang-tidy and cppcheck to run the corresponding targets.

Alternatively, run analysis from the repository root:

```bash
cmake --build out/build --target spring-clang-tidy
out/build/spring-clang-tidy
cmake --build out/build --target spring-cppcheck
out/build/spring-cppcheck
```

Both tools accept paths to limit the scope. Pass headers explicitly when analyzing them as main inputs; `spring-clang-tidy --help` describes caching, parallelism, and other options. If the compile database is malformed, reconfigure the build before running clang-tidy again. Pass `--deep` to `spring-cppcheck` to run the extended checks on the selected paths.

Clang-tidy does not cache files with multiple compile commands: its dependency file may cover only one configuration.

`make cppcheck` enables style checks, up to 12 host preprocessor configurations per file, and a separate ARM64 configuration for the current host OS. It excludes `CMakeFiles` directories. The additional configurations can be slow and may produce false positives; ARM64 analysis is not a substitute for an ARM64 build. The analysis uses the project's default zlib window size (`MAX_WBITS=15`) and `ZLIB_CONST` setting, models the minimum supported OpenSSL version (3.0), and keeps doctest assertions and exception checks enabled.

Where CI runs these analyzers, it uses the same paths and options as the Make targets, with each job's compiler and compilation database. CI pins Cppcheck 2.23.0 using checksum-verified releases. The Linux ARM64 Docker job runs cppcheck but not clang-tidy; Windows MSVC jobs retain their existing analyzer exclusions. CI checks formatting with native clang-format 23.

For editor integration, use the compilation database in `out/build/compile_commands.json` or `out/clangd/compile_commands.json` when available. Clangd diagnostics are suppressed for historical code under `deprecated/`; this does not change compiler or command-line lint diagnostics.

## Lint and diagnostic suppression inventory

This inventory covers tracked source files throughout the repository, including `src`, `tests`, `vendor`, `deprecated`, and developer tooling. Locations refer to annotation lines; a range lists both endpoints. Platform-conditional entries are included even when inactive on the current host. Build outputs, ignored files, and external dependencies are excluded.

Counts are sites, not individual check names: 38 clang-tidy sites, 0 inline Cppcheck suppressions and 18 IWYU annotations. The compiler-warning and configuration sections are listed separately. An entry here does not imply that it is necessary or active in every configuration.

`NEXTLINE` affects the next line, `INLINE` affects the annotation's own line, and `RANGE` identifies a matching `BEGIN`/`END` pair. An unqualified `NOLINT` suppresses all clang-tidy checks. IWYU `keep` and `export` annotations manage includes; they are not clang-tidy or Cppcheck suppressions.

### Clang-tidy

- [src/app/main.cpp](../../src/app/main.cpp): 47 NEXTLINE `modernize-deprecated-headers`
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast` for POSIX `dlsym`; NEXTLINE `concurrency-mt-unsafe` for `dlerror`, which is thread-safe on glibc but not guaranteed so by POSIX.
- [src/archive/sha256.cpp](../../src/archive/sha256.cpp): 148–234 RANGE `portability-simd-intrinsics`
- [src/common/bounded_access.h](../../src/common/bounded_access.h): 22 NEXTLINE `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
- [src/common/core_utils.h](../../src/common/core_utils.h): 17 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void`
- [src/common/platform.cpp](../../src/common/platform.cpp): NEXTLINE `modernize-deprecated-headers`; NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg` (two-argument `open` needs no variadic mode); NEXTLINE `concurrency-mt-unsafe`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 71 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr`
- [src/reorder/read_reordering_impl.h](../../src/reorder/read_reordering_impl.h): 2179 INLINE `cppcoreguidelines-owning-memory`
- [src/resource/memory_budget.cpp](../../src/resource/memory_budget.cpp): 92–152 RANGE `cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr,cppcoreguidelines-pro-bounds-pointer-arithmetic`; 169 NEXTLINE `misc-include-cleaner`
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): NEXTLINE `hicpp-deprecated-headers,modernize-deprecated-headers`; two NEXTLINE and one RANGE `misc-include-cleaner`; one RANGE `cppcoreguidelines-pro-type-reinterpret-cast`
- [tests/integration/capi_integration_tests.c](../../tests/integration/capi_integration_tests.c): NEXTLINE `misc-include-cleaner` for `EINTR`, which POSIX provides through `<errno.h>`.
- [tests/integration/reorder_integration_tests.cpp](../../tests/integration/reorder_integration_tests.cpp): 65 NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tests/support/test_environment.cpp](../../tests/support/test_environment.cpp): 17 NEXTLINE `modernize-deprecated-headers`
- [tools/dev/support/system-stubs/TargetConditionals.h](../../tools/dev/support/system-stubs/TargetConditionals.h): 5–9 RANGE `cppcoreguidelines-macro-usage`
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): 106, 125, 142, 165 NEXTLINE `misc-include-cleaner`; 116, 156 NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg`; 264–368, 3507–4049 RANGE `portability-simd-intrinsics`
- [vendor/libdeflate.c](../../vendor/libdeflate.c): 35 NEXTLINE `bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; 656 NEXTLINE `cppcoreguidelines-avoid-non-const-global-variables`; 4093–5237 RANGE `bugprone-signed-bitwise,readability-identifier-length,readability-math-missing-parentheses,bugprone-implicit-widening-of-multiplication-result,readability-redundant-preprocessor`; 5202–5215 RANGE `misc-redundant-expression`
- [vendor/zlib.c](../../vendor/zlib.c): 868, 874 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; 2695, 2810, 2814 NEXTLINE `misc-include-cleaner`

### Cppcheck

- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): file-specific `noExplicitConstructor` exclusion for doctest's conversion API.

### IWYU include annotations

- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 72 KEEP `windows.h`
- [src/common/platform.cpp](../../src/common/platform.cpp): 25 KEEP `windows.h`
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 16 KEEP `windows.h`
- [src/pch.h](../../src/pch.h): 9–42 EXPORT RANGE
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 29 KEEP `windows.h`; 40 KEEP `mach/mach.h`
- [tests/support/measured_process.cpp](../../tests/support/measured_process.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tests/support/command_line.cpp](../../tests/support/command_line.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): 43 KEEP `windows.h`
- [tools/dev/generate_sbom.cpp](../../tools/dev/generate_sbom.cpp): KEEP `windows.h` for BCrypt declarations.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp) and [tools/dev/support/compile_database.cpp](../../tools/dev/support/compile_database.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/support/lint_cache.cpp](../../tools/dev/support/lint_cache.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/support/archive_spec_digest.cpp](../../tools/dev/support/archive_spec_digest.cpp): KEEP `windows.h` for BCrypt declarations.
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): 83 KEEP `sys/stat.h`; 84 KEEP `sys/types.h`
- [vendor/libdeflate.c](../../vendor/libdeflate.c): 161 KEEP `TargetConditionals.h`; 164 KEEP `windows.h`

### Compiler-warning directives

These are compiler diagnostics, not the inline clang-tidy, Cppcheck, or IWYU sites counted above. In the lists below each entry is `line:warning`.

- [tests/support/doctest/doctest.h](../../tests/support/doctest/doctest.h): uses `clang system_header` and the following compiler-warning directives:
  - Clang: `-Wunknown-pragmas`, `-Wunknown-warning-option`, `-Wweak-vtables`, `-Wpadded`, `-Wmissing-prototypes`, `-Wc++98-compat`, `-Wc++98-compat-pedantic`, `-Wunsafe-buffer-usage`, `-Wunused-macros`, `-Wnon-virtual-dtor`, `-Wdeprecated`, `-Wglobal-constructors`, `-Wexit-time-destructors`, `-Wsign-conversion`, `-Wshorten-64-to-32`, `-Wmissing-variable-declarations`, `-Wswitch`, `-Wswitch-enum`, `-Wcovered-switch-default`, `-Wmissing-noreturn`, `-Wdisabled-macro-expansion`, `-Wmissing-braces`, `-Wmissing-field-initializers`, `-Wunused-member-function`, `-Wunused-function`, `-Wnrvo`.
  - Clang, continued: `-Wunused-function`, `-Wglobal-constructors`, `-Wmicrosoft-cast`, `-Wsign-conversion`, `-Wsign-compare`, `-Wunused-comparison`, `-Wsign-conversion`, `-Wsign-compare`, `-Wexit-time-destructors`, `-Wexit-time-destructors`, `-Wunused-macros`, `-Wswitch-enum`, `-Wnonportable-system-include-path`, `-Wdeprecated-declarations`, `-Wcovered-switch-default`, `-Wdeprecated-declarations`, `-Wnull-dereference`.
  - GCC: `-Wunknown-pragmas`, `-Wpragmas`, `-Weffc++`, `-Wstrict-overflow`, `-Wstrict-aliasing`, `-Wmissing-declarations`, `-Wuseless-cast`, `-Wnoexcept`, `-Wctor-dtor-privacy`, `-Wnon-virtual-dtor`, `-Wsign-promo`, `-Wconversion`, `-Wsign-conversion`, `-Wmissing-field-initializers`, `-Wmissing-braces`, `-Wswitch`, `-Wswitch-enum`, `-Wswitch-default`, `-Wunsafe-loop-optimizations`, `-Wold-style-cast`, `-Wunused-function`, `-Wmultiple-inheritance`, `-Wsuggest-attribute`, `-Wnrvo`.
  - GCC, continued: `-Wredundant-decls`, `-Wsign-conversion`, `-Wsign-compare`, `-Wsign-conversion`, `-Wsign-compare`, `-Wuseless-cast`, `-Wmissing-field-initializers`, `-Wswitch-enum`, `-Wcatch-value`, `-Wdeprecated-declarations`, `-Wnull-dereference`, `-Wmaybe-uninitialized`.
  - MSVC: `4514`, `4571`, `4710`, `4711`, `4616`, `4619`, `4996`, `4706`, `4512`, `4127`, `4820`, `4625`, `4626`, `5027`, `5026`, `4640`, `5045`, `5264`, `26439`, `26495`, `26451`, `26444`, `26812`, `4623`, `4267`, `4530`, `4577`, `4774`, `4365`, `5039`, `4800`, `5245`.
  - MSVC, continued: `4643`, `5285`, `4866`, `4180`, `4388`, `4389`, `4018`, `4388`, `4389`, `4018`, `4800`, `26434`, `4866`, `4640`, `4061`, `4350`, `4625`, `4668`, `4774`, `4820`, `5026`, `5045`, `5262`, `4101`, `4007`, `4738`, `26434`.
- [vendor/libdeflate.c](../../vendor/libdeflate.c): MSVC 173:`4146`, 174:`4018`, 175:`4244`, 176:`4267`, 177:`4310`.
- [vendor/zlib.c](../../vendor/zlib.c): Borland 234:`8004`, 235:`8008`, 236:`8066`.

### Driver and build configuration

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
