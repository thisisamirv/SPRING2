# Formatting and static analysis

Run `make fmt` to format tracked C, C++, and Objective-C++ source and header files and untracked files that are not Git-ignored throughout the repository with `clang-format`. Git and clang-format must be on `PATH`; set `CLANG_FORMAT` to select a different executable. Untracked ignored files, including build outputs, are excluded. Filenames containing semicolons or requiring Git quoting are not supported.

GNU Make also provides `make clang-tidy` and `make cppcheck`. Both lint targets cover `src`, `vendor`, `tests`, `tools/dev`, and `include`; clang-tidy checks headers under `include` explicitly, while other directories are scanned for source files. Install clang-tidy and cppcheck to run the corresponding targets.

Alternatively, run analysis from the repository root:

```bash
cmake --build out/build --target spring-clang-tidy
out/build/spring-clang-tidy src vendor tests tools/dev
out/build/spring-clang-tidy --include-headers include
cmake --build out/build --target spring-cppcheck
out/build/spring-cppcheck --deep src vendor tests tools/dev include
```

These commands assume an existing configured build in `out/build`; use `--build-dir` with clang-tidy when using another build directory. Both tools accept paths to limit the scope. Without paths, clang-tidy scans `src` and `vendor`, and cppcheck scans `src`, `vendor`, and `tests`. Pass headers explicitly or use `--include-headers` to include them in clang-tidy directory scans. Cppcheck's extended checks require `--deep`. Run `spring-clang-tidy --help` for its options. If the compile database is malformed, reconfigure the build before running clang-tidy again.

Clang-tidy does not cache files with multiple compile commands: its dependency file may cover only one configuration.

`make cppcheck` enables style checks, up to 12 host preprocessor configurations per file, and a separate ARM64 configuration for the current host OS. It excludes `CMakeFiles` directories. The additional configurations can be slow and may produce false positives; ARM64 analysis is not a substitute for an ARM64 build. The analysis uses the project's default zlib window size (`MAX_WBITS=15`) and `ZLIB_CONST` setting, models the minimum supported OpenSSL version (3.0), and keeps doctest assertions and exception checks enabled.

Cppcheck analyzes the portable C++ HTTP wrappers, but not the Objective-C++ transports in `.mm` files. The macOS compiler and clang-tidy analyze those transports.

Where CI runs these analyzers, it uses the same paths and options as the Make targets, with each job's compiler and compilation database. CI pins Cppcheck 2.23.0 using checksum-verified releases. The Linux ARM64 Docker job runs cppcheck but not clang-tidy; Windows MSVC x64 skips clang-tidy, and MSVC ARM64 skips both analyzers. CI checks tracked C/C++ files under `src`, `tests`, and `vendor` with clang-format 23; that check does not cover `include` or `tools/dev`. Formatting and matrix CI jobs are skipped for scheduled runs.

For editor integration, use the compilation database in `out/build/compile_commands.json` or `out/clangd/compile_commands.json` when available.

## Lint and diagnostic suppression inventory

This inventory covers tracked source files throughout the repository, including `src`, `tests`, `vendor`, and developer tooling. Locations refer to annotation lines; a range lists both endpoints. Platform-conditional entries are included even when inactive on the current host. Build outputs, ignored files, and external dependencies are excluded.

Counts are sites, not individual check names: 96 clang-tidy sites, 7 inline Cppcheck suppressions and 28 IWYU annotation sites. Each matching begin/end range counts as one site. The compiler-warning and configuration sections are listed separately. An entry here does not imply that it is necessary or active in every configuration.

`NEXTLINE` affects the next line, `INLINE` affects the annotation's own line, and `RANGE` identifies a matching `BEGIN`/`END` pair. An unqualified `NOLINT` suppresses all clang-tidy checks. IWYU `keep` and `export` annotations manage includes; they are not clang-tidy or Cppcheck suppressions. The POSIX `misc-include-cleaner` sites below address incorrect system-header attribution despite direct public-header includes.

### Clang-tidy

- [src/app/main.cpp](../../src/app/main.cpp): NEXTLINE `modernize-deprecated-headers`; NEXTLINE `misc-include-cleaner` for POSIX `SIGPIPE` in `<signal.h>`.
- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast` for POSIX `dlsym`; NEXTLINE `concurrency-mt-unsafe` for `dlerror`, which is thread-safe on glibc but not guaranteed so by POSIX.
- [src/archive/sha256.cpp](../../src/archive/sha256.cpp): 148–234 RANGE `portability-simd-intrinsics`
- [src/common/bounded_access.h](../../src/common/bounded_access.h): 22 NEXTLINE `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
- [src/common/core_utils.h](../../src/common/core_utils.h): 17 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void`
- [src/common/platform.cpp](../../src/common/platform.cpp): two NEXTLINE sites for deprecated headers; NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg` (two-argument `open` needs no variadic mode); two NEXTLINE `concurrency-mt-unsafe`; ten INLINE or NEXTLINE `misc-include-cleaner` sites.
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 71 NEXTLINE `cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr`
- [src/resource/memory_budget.cpp](../../src/resource/memory_budget.cpp): 92–152 RANGE `cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr,cppcoreguidelines-pro-bounds-pointer-arithmetic`; 169 NEXTLINE `misc-include-cleaner`
- [src/resource/memory_budget_operators.cpp](../../src/resource/memory_budget_operators.cpp): NEXTLINE `misc-const-correctness` for writable allocated memory.
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): NEXTLINE `hicpp-deprecated-headers,modernize-deprecated-headers`; two NEXTLINE and one RANGE `misc-include-cleaner`; one RANGE `cppcoreguidelines-pro-type-reinterpret-cast`
- [tests/integration/capi_integration_tests.c](../../tests/integration/capi_integration_tests.c): four INLINE or NEXTLINE `misc-include-cleaner` sites for POSIX file APIs and `EINTR`.
- [tests/integration/reorder_integration_tests.cpp](../../tests/integration/reorder_integration_tests.cpp): NEXTLINE `bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp`
- [tests/support/measured_process.cpp](../../tests/support/measured_process.cpp): NEXTLINE deprecated-header checks for POSIX signals; NEXTLINE `android-cloexec-pipe` for the non-Linux fallback; RANGE `cppcoreguidelines-pro-type-vararg,hicpp-vararg` for `open` with a creation mode; NEXTLINE `cppcoreguidelines-pro-type-union-access` for glibc's `ru_maxrss` layout; twelve INLINE, NEXTLINE, or RANGE `misc-include-cleaner` sites.
- [tests/support/test_environment.cpp](../../tests/support/test_environment.cpp): 16 NEXTLINE `modernize-deprecated-headers`
- [tests/unit/archive_unit_tests.cpp](../../tests/unit/archive_unit_tests.cpp): two NEXTLINE sites for POSIX headers; NEXTLINE `android-cloexec-socket` for platforms without `SOCK_CLOEXEC`; NEXTLINE `android-cloexec-accept` because macOS lacks `accept4`; fifteen INLINE or NEXTLINE `misc-include-cleaner` sites.
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): NEXTLINE deprecated-header checks for POSIX environment functions; five INLINE `misc-include-cleaner` sites for POSIX environment and process APIs.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): 195 INLINE `misc-include-cleaner` for `GetConsoleCP` in `<wincon.h>`.
- [tools/dev/support/system-stubs/TargetConditionals.h](../../tools/dev/support/system-stubs/TargetConditionals.h): 5–9 RANGE `cppcoreguidelines-macro-usage`
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): four NEXTLINE and one RANGE `misc-include-cleaner`; two NEXTLINE `cppcoreguidelines-pro-type-vararg,hicpp-vararg`; two RANGE `portability-simd-intrinsics`
- [vendor/libdeflate.c](../../vendor/libdeflate.c): 35 NEXTLINE `bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp`; 656 NEXTLINE `cppcoreguidelines-avoid-non-const-global-variables`; 4093–5237 RANGE `bugprone-signed-bitwise,readability-identifier-length,readability-math-missing-parentheses,bugprone-implicit-widening-of-multiplication-result,readability-redundant-preprocessor`; 5202–5215 RANGE `misc-redundant-expression`
- [vendor/zlib.c](../../vendor/zlib.c): 863, 869 NEXTLINE `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`; 2690, 2805, 2809 NEXTLINE `misc-include-cleaner`

### Cppcheck

- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): NEXTLINE `constParameterCallback` for libcurl's callback signature.
- [src/common/platform.cpp](../../src/common/platform.cpp): NEXTLINE `constParameterReference` for mutable POSIX argv storage; NEXTLINE `constParameterPointer` for the Windows CRT.
- [src/decompression/archive_stream_reader.cpp](../../src/decompression/archive_stream_reader.cpp): NEXTLINE `useStlAlgorithm` for a portable first-match loop.
- [tests/support/measured_process.cpp](../../tests/support/measured_process.cpp): NEXTLINE `constParameterReference` for mutable POSIX argv storage.
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): NEXTLINE `useStlAlgorithm` to preserve in-place RAII construction.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): file-specific `noExplicitConstructor` exclusion for doctest's conversion API.
- [vendor/libbsc.cpp](../../vendor/libbsc.cpp): NEXTLINE `useStlAlgorithm` for a portable first-match loop.

### IWYU include annotations

- [src/archive/inspection/metadata_http.cpp](../../src/archive/inspection/metadata_http.cpp): 71 KEEP `windows.h`
- [src/common/platform.cpp](../../src/common/platform.cpp): KEEP `windows.h` and POSIX `sys/types.h`.
- [src/common/pthash_windefs.h](../../src/common/pthash_windefs.h): 16 KEEP `windows.h`
- [src/pch.h](../../src/pch.h): 9–42 EXPORT RANGE
- [src/resource/memory_manager.cpp](../../src/resource/memory_manager.cpp): 29 KEEP `windows.h`; 40 KEEP `mach/mach.h`
- [tests/support/measured_process.cpp](../../tests/support/measured_process.cpp): KEEP `windows.h` for dependent Win32 headers and `sys/resource.h`, `sys/time.h`, and `sys/types.h` for POSIX types.
- [tests/support/command_line.cpp](../../tests/support/command_line.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tests/unit/archive_unit_tests.cpp](../../tests/unit/archive_unit_tests.cpp): KEEP `pthread.h`, `sys/select.h`, and `sys/time.h` for POSIX APIs used by the test server.
- [tests/unit/resource_unit_tests.cpp](../../tests/unit/resource_unit_tests.cpp): KEEP `windows.h` and POSIX `stdlib.h`.
- [tools/dev/generate_sbom.cpp](../../tools/dev/generate_sbom.cpp): KEEP `windows.h` for BCrypt declarations.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp) and [tools/dev/support/compile_database.cpp](../../tools/dev/support/compile_database.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/cppcheck.cpp](../../tools/dev/cppcheck.cpp): 32 KEEP `wincon.h` for the Windows console API.
- [tools/dev/support/lint_cache.cpp](../../tools/dev/support/lint_cache.cpp): KEEP `windows.h` for dependent Win32 headers.
- [tools/dev/support/recount3_http.cpp](../../tools/dev/support/recount3_http.cpp): KEEP `windows.h` for dependent Win32 headers.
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
- [vendor/zlib.c](../../vendor/zlib.c): Borland 233:`8004`, 234:`8008`, 235:`8066`.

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
- [cmake/Targets.cmake](../../cmake/Targets.cmake): lines 33 and 74 mark dependency include directories as `SYSTEM`; [cmake/Vendors.cmake](../../cmake/Vendors.cmake) does likewise for PTHash.
- [cmake/Vendors.cmake](../../cmake/Vendors.cmake): `-Wno-unused-variable` for the libbsc and zlib targets.
- [.github/workflows/ci.yml](../../.github/workflows/ci.yml): 1080, 1085 disable `-Wstringop-overflow` and `-Warray-bounds` in sanitizer jobs.
