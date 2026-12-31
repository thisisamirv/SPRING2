# Building and testing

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
make valgrind    # Smoke tests under Valgrind
```

These use separate `out/build/release`, `out/build/make-dev`, and `out/build/make-fuzz` directories. CMake presets remain available without GNU Make. `make test-integration` also runs the independent archive-spec reader. The C API integration test remains a separate `make test-capi` target.

On Linux, run `cmake --build out/build --target spring-valgrind-smoke` and then `out/build/spring-valgrind-smoke` for leak checks.

For tests that temporarily change the C runtime environment, use [`tests/support/test_environment.h`](../../tests/support/test_environment.h); it restores the prior value and can also synchronize the Windows process environment. Integration and smoke tests share binary and concatenated-gzip readers in [`tests/support/test_file_io.h`](../../tests/support/test_file_io.h).

## Fuzzing

Fuzzing is separate from `make test`: it requires Clang and libFuzzer on Linux, seeds and mutates `out/fuzz-corpus/make`, and runs each of the five fuzzers for at most 10,000 inputs or 60 seconds. Crash artifacts are retained under that corpus directory.

On Linux with Clang and libFuzzer:

```bash
cmake --preset fuzz
cmake --build --preset fuzz
env --unset SPRING2_EXECUTABLE bash tests/fuzz/seed_corpus.sh out/fuzz-corpus
out/build/fuzz/fuzz-archive -runs=10000 -max_total_time=60 \
  -max_len=65536 -timeout=10 -rss_limit_mb=2048 out/fuzz-corpus/archive
```

Other fuzz targets are `fastq`, `tar`, `metadata`, and `blocks`. LibFuzzer mutates its corpus, so use copies of fixtures and retain crash inputs for reproduction. The seed script's optional executable-based generation still uses removed assay flags; disable it until the script is updated.
