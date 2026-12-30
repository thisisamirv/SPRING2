# Developing SPRING2

## Build and test

Install a C++20 compiler, CMake 3.31+, and Ninja. See the [build guide](../user/BUILD.md) for platform setup and CPU portability. On Windows with GCC, use POSIX-threaded WinLibs UCRT; the MCF toolchain can hang during thread-local storage teardown.

From the repository root:

```bash
# Build the debug executable without tests
cmake --preset dev
cmake --build --preset dev

# Build and run tests
cmake --preset tests
cmake --build --preset tests
ctest --preset tests

# Run one test group
ctest --test-dir out/build --output-on-failure --tests-regex '^unit_concurrency$'
```

The `dev` and `tests` presets use separate Ninja build directories. Doctest suites are grouped under `tests/unit/`, `tests/integration/`, and `tests/smoke/`; corresponding CTest names begin with `unit_`, `integration_`, and `smoke_`. Integration suites are grouped by source file, including `integration_compat` for historical archives.

GNU Make provides shortcuts. On Windows, cached MSVC builds automatically load their matching Visual Studio environment when needed. For a new MSVC build, first configure it from a Visual Studio developer shell; other toolchains still require their normal compiler environment.

```bash
make help        # List available targets
make build       # Release executable
make dev         # Debug executable, C API library, and tests
make test        # Build and run all CTest tests, including C API
make test-unit
make test-integration
make test-capi
make test-smoke
make test-fuzz   # Linux/Clang, bounded libFuzzer campaigns
make bench       # Quick, regression, and vendor benchmarks
make bench-quick
make bench-regression
make bench-vendor
make bench-vendor-xxhash  # Or libbsc, libsais, libdeflate, zlib, pthash, bits
make bench-thread-crc
make bench-memory
make bench-disk
make bench-legacy
make bench-prepare-inputs
make bench-report
make clang-tidy  # Lint sources and public headers
make cppcheck    # Analyze sources and public headers, including ARM64 and style
make mint MINT_ARGS="--spring2 /path/to/spring2"
make valgrind    # Smoke tests under Valgrind
```

These use separate `out/build/release`, `out/build/make-dev`, `out/build/make-fuzz`, and `out/build/make-bench` directories. Both lint targets cover `src`, `vendor`, `tests`, `tools/dev`, and `include`; clang-tidy checks headers under `include` explicitly, while other directories are scanned for source files. Install clang-tidy and cppcheck to run the corresponding targets. CMake presets remain available without GNU Make.

Clang-tidy does not cache files with multiple compile commands: its dependency file may cover only one configuration.

`make cppcheck` enables style checks, up to 12 host preprocessor configurations per file, and a separate ARM64 configuration for the current host OS. It excludes `CMakeFiles` directories. The additional configurations can be slow and may produce false positives; ARM64 analysis is not a substitute for an ARM64 build. The analysis uses the project's default zlib window size (`MAX_WBITS=15`) and `ZLIB_CONST` setting, models the minimum supported OpenSSL version (3.0), and keeps doctest assertions and exception checks enabled.

The `make-dev` configuration includes benchmark targets in its compilation database for editor and lint support; `make dev` and `make test` do not build or run them.

`make test-integration` also runs the independent archive-spec reader. The C API integration test remains a separate `make test-capi` target. Fuzzing is separate from `make test`: it requires Clang and libFuzzer on Linux, seeds and mutates `out/fuzz-corpus/make`, and runs each of the five fuzzers for at most 10,000 inputs or 60 seconds. Crash artifacts are retained under that corpus directory.

Benchmarks are separate from tests and use a Release build. The default `make bench` runs quick, regression, and vendor benchmarks sequentially; large-data and legacy comparisons are opt-in. The memory and disk comparisons may download large datasets, thread/CRC requires those inputs, and legacy comparison also requires a legacy SPRING executable. Pass vendor options with `VENDOR_ARGS`, for example `make bench-vendor-xxhash VENDOR_ARGS="--seconds 0.1 --budget 60"`.

`make mint` requires an explicitly supplied SPRING2 binary. It can overwrite files in the selected version directory and update the fixture manifest; never use it for historical versions. The mint tool still needs updating for current SPRING2 compression flags.

Shared C++ process, environment, console, and filesystem helpers live in [`src/common/platform.h`](../../src/common/platform.h) and [`src/common/environment.h`](../../src/common/environment.h); standalone targets using them should link `spring_platform`. The process runner waits without a timeout. On Windows, setting an environment variable through the platform helper does not update the C runtime's `getenv` state; POSIX environment access must be synchronized with mutations.

For tests that temporarily change the C runtime environment, use [`tests/support/test_environment.h`](../../tests/support/test_environment.h); it restores the prior value and can also synchronize the Windows process environment. Integration and smoke tests share binary and concatenated-gzip readers in [`tests/support/test_file_io.h`](../../tests/support/test_file_io.h).

For editor integration, use the compilation database in `out/build/compile_commands.json` or `out/clangd/compile_commands.json` when available.

## Code layout

- `src/`: application, archive, compression, decompression, and support code.
- `include/spring2.h` and `src/capi/`: public C API and its implementation.
- `tests/`: unit, integration, smoke, fuzz, benchmark, and compatibility tests.
- `cmake/`: build and test configuration.
- `tools/dev/`: developer and release-maintenance tools; shared helpers and lint stubs are in `tools/dev/support/`.
- `vendor/`: modified dependencies; see [vendor maintenance](VENDORS.md).

## Formatting and static analysis

Format C++ with `clang-format`. Run analysis from the repository root:

```bash
cmake --build out/build --target spring-clang-tidy
out/build/spring-clang-tidy
cmake --build out/build --target spring-cppcheck
out/build/spring-cppcheck
```

Both tools accept paths to limit the scope. Pass headers explicitly when analyzing them as main inputs; `spring-clang-tidy --help` describes caching, parallelism, and other options. If the compile database is malformed, reconfigure the build before running clang-tidy again. On Linux, run `cmake --build out/build --target spring-valgrind-smoke` and then `out/build/spring-valgrind-smoke` for leak checks. Pass `--deep` to `spring-cppcheck` to run the extended checks on the selected paths.

Where CI runs these analyzers, it uses the same paths and options as the Make targets, with each job's compiler and compilation database. CI pins Cppcheck 2.23.0 using checksum-verified releases. The Linux ARM64 Docker job runs cppcheck but not clang-tidy; Windows MSVC jobs retain their existing analyzer exclusions.

CI checks formatting with native clang-format 23. CI, release, and benchmark workflows install CMake 4.2.0 from checksum-verified native archives.

Clangd diagnostics are suppressed for historical code under `deprecated/`; this does not change compiler or command-line lint diagnostics.

## Fuzzing and benchmarks

On Linux with Clang and libFuzzer:

```bash
cmake --preset fuzz
cmake --build --preset fuzz
env --unset SPRING2_EXECUTABLE bash tests/fuzz/seed_corpus.sh out/fuzz-corpus
out/build/fuzz/fuzz-archive -runs=10000 -max_total_time=60 \
  -max_len=65536 -timeout=10 -rss_limit_mb=2048 out/fuzz-corpus/archive
```

Other fuzz targets are `fastq`, `tar`, `metadata`, and `blocks`. LibFuzzer mutates its corpus, so use copies of fixtures and retain crash inputs for reproduction. The seed script's optional executable-based generation still uses removed assay flags; disable it until the script is updated.

Benchmarks live in `tests/bench/` and build with `-DSPRING_BUILD_BENCHMARKS=ON`. For a quick performance and round-trip check, run `out/build/spring-bench quick`; run `spring-bench` without arguments to list the other benchmarks. `spring-bench vendor` compares vendored-library workloads with their recorded baseline; see the [vendor benchmark guide](VENDOR_BENCHMARKS.md). Set `SPRING_BIN` to use a different SPRING2 executable. The manually dispatched Benchmark workflow runs the application benchmarks. Set `SPRING_BENCH_CLEAN_OUTPUTS=1` to remove thread/CRC outputs after each run. Results are individual runs, not statistically controlled comparisons.

The benchmark CLI is in `tests/bench/main.cpp`; `quick.cpp`, `regression.cpp`, `comparison.cpp`, and `thread_crc.cpp` implement its application commands. `vendor_comparison.cpp` orchestrates the separate `vendor-bench` executable implemented in `vendor_workloads.cpp`. Shared support in `tests/support/` is organized by domain, including JSON, measured processes, fixtures, filesystem helpers, and file assertions.

## Assay reference

See the [assay reference guide](ASSAY_REFERENCE.md) for its construction and rebuild instructions.

## Archive format changes

The [archive format specification](../spec/ARCHIVE_FORMAT.md) defines the compatibility contract. When changing archive members, `cp.bin`, manifests, digests, or version gating:

1. Prefer additive changes and preserve reading of older archives. Do not reorder or retype existing metadata fields. Route decoding by creator version and reject unknown sidecar versions.
2. Update the format version and writer selection as needed in `src/common/params.h` and `src/common/params.cpp`; update the creator-version gate in `src/decompression/workflow/archive_decompression_plan.cpp` when needed.
3. Update the specification, `tools/dev/support/archive_spec.cpp`, and relevant unit, integration, and fuzz tests. The independent reader checks metadata against frozen fixtures and `spring2 --preview --json`. Build `spring-check-archive-spec`, then run `ctest --test-dir out/build --output-on-failure --tests-regex '^(spec_reader|integration_compat)$'`.
4. For user-visible changes, update preview/audit output and the [inspection documentation](../user/ARCHIVE_INSPECTION.md). Record the format impact and older-reader compatibility in the changelog.

Never overwrite historical archives in `data/mint/`. Before a release, add a new version's fixtures and update `manifest.tsv`. The existing `spring-mint-fixtures` tool targets the removed assay-specific compression flags and must be updated before it can mint SPRING2 2.0 fixtures.

## C API changes

The optional read-side API is declared in `include/spring2.h`; see the [library guide](../user/C_API.md). Export only `spring2_*` C functions and prevent exceptions from crossing the ABI. Update `SPRING2_API_VERSION_*` for API changes; while the major version is 0, ABI changes require a minor bump. Expose metadata through versioned preview/audit JSON rather than new ABI-dependent structs.

Configure with both `SPRING_BUILD_LIBRARY=ON` and `SPRING_BUILD_TESTS=ON`, build the library and C API tests, then run:

```bash
ctest --test-dir <build-dir> --output-on-failure --tests-regex '^capi'
```

## Vendor and release maintenance

Follow the [vendor maintenance guide](VENDORS.md) when changing dependencies. Keep vendored licenses, versions, and the component list in `tools/dev/generate_sbom.cpp` in sync. Release artifacts include checksums, an SBOM, and attestations; see [download verification](../user/INSTALLING.md#verify-your-download).
