# Maintaining and Developing SPRING2

This guide is for developers who want to contribute to SPRING2 or maintain the build system and delivery pipelines.

## Project Structure

- `src/`: Core C++20 source files and headers.
- `cmake/`: Root build modules included by the top-level `CMakeLists.txt`.
- `vendor/`: Bundled third-party dependencies as `.tar.xz` archives.
- `docs/user/`, `docs/dev/`, `docs/assays/`: User, developer, and assay-specific documentation.
- `tools/dev/`: Developer workflow entrypoints for linting and smoke checks.
- `tools/assay-reference/`: Checked-in assay-detection reference assets consumed by code generation and real-data tests.
- `tools/codegen/`: Build-time source generators (currently `embed_reference.py`).
- `tools/host/`: Vendored host tools such as Ninja and NASM.
- `tests/data/`: Checked-in sample inputs and archive fixtures used by unit, integration, smoke, and benchmark coverage.
- `tests/`: Unit tests, integration tests, smoke tests, benchmarks, fixtures, and test support headers.

## Build System Architecture

Windows GCC builds should use POSIX-threaded WinLibs UCRT (`winget install --id BrechtSanders.WinLibs.POSIX.UCRT -e`), matching CI and releases. Check `gcc -v` reports `Thread model: posix`. The MCF toolchain can mishandle thread-local storage teardown with worker threads and hang process shutdown.

SPRING2 uses a modular CMake build system. The root `CMakeLists.txt` is a thin orchestrator; project logic lives in `cmake/*.cmake` (toolchain, host tools, vendors, targets, install, tests). Application parallelism uses a shared `std::jthread` work queue (`src/common/thread_pool.*`): `parallel_for` submits shards to `ThreadPool::shared()`, compress/decompress set `ScopedParallelThreadBudget` from `-t`, and the 2-arg overload applies a grain-size serial fallback. Vendored libbsc/libsais run without OpenMP; the former `SPRING_DISABLE_LIBBSC_OPENMP=OFF` configuration is no longer supported. Archive I/O uses an in-tree ustar/pax codec (`src/common/tar_utils.*`) rather than libarchive. Vendor dependencies live in `vendor/`:

- Vendored dependencies are stored in `vendor/` and built with the project.
- Each major dependency has its own CMake file in `vendor/` managing its build logic.
- Consolidated vendor sources use continuous translation units rather than embedded file boundaries: includes and platform setup are grouped at the top, redundant private header guards are removed, and adjacent identical namespaces are combined. Table `.inc` files remain beside their definitions.
- `libbsc` is consolidated in `vendor/libbsc.cpp` and `vendor/libbsc.h`. It retains compression, decompression, and legacy archive readers; compression uses BWT/static QLFC and accepts LZP disabled or hash size 16/minimum length 128, while decoding retains legacy LZP parameters. Inert feature arguments and unused sorter/coder selection are omitted. Its QLFC model omits unused adaptive mixers but retains the tables used by static coding. Custom allocator hooks, DLL exports, and unused runtime CPU dispatch are removed; compile-time SIMD and sanitizer-safe paths remain. `libsais` is stored separately but compiled into `libbsc`, whose default allocator it uses; it retains sampled and unsampled BWT and inverse BWT, without unused extra-workspace or caller-supplied/output byte-frequency APIs.
- Large libbsc, libdeflate, and zlib lookup tables are stored in library-prefixed `vendor/*.inc` files and included at their original definitions.
- `pthash` is consolidated in `vendor/pthash.hpp` and uses the separately stored `vendor/bits.hpp` and `vendor/xxhash.h` dependencies. Its in-memory and disk-backed builders are serial and non-minimal, specialized to 64-bit keys, the range bucketer, compact pilots, load factor 0.94, and average bucket size 4.5. Only disk-backed RAM/temp-directory configuration remains; unused template/configuration plumbing, internal verbose/progress logging, and timing reports are omitted. Seed retries and their failure notices remain. SPRING2's own logging/timing and application-level parallelism are unchanged. The bits dependency retains only the zero-initialized, set-only bit builder and compact pilot packing/access needed by those builders.
- `xxhash` retains only `XXH64_uint64(value, seed)`, equivalent to hashing one native-representation 64-bit key with XXH64 on little- and big-endian platforms. Arbitrary-length hashing, unaligned memory access, unused hash algorithms, streaming APIs, and export scaffolding are omitted.
- `libdeflate` is consolidated in `vendor/libdeflate.c` and `vendor/libdeflate.h`, retaining gzip/deflate compression at levels 1–9 and CRC32 for SPRING2. Its static-only API exposes just the six functions used by SPRING2; `libdeflate_gzip_compress_bound` takes only the input size. CRC templates and the hash-table match finder are specialized to their fixed amalgamation parameters; unused template fallback paths, generated helpers, constants, CPU-feature probes, and standalone-header scaffolding are omitted without removing compression strategies or platform implementations. Byte-at-a-time CRC uses the first 256 entries of the slicing-by-eight table rather than a duplicate table.
- Cloudflare zlib is consolidated in `vendor/zlib.c` and `vendor/zlib.h` for gzip input and inflate; gzip output uses libdeflate. Checked-in CRC and fixed-Huffman tables replace unused table-generation code. Unused utility/configuration scaffolding, write-only inflate state, and unread public stream fields are omitted; dictionary-required streams still return `Z_NEED_DICT`, and invalid distances remain errors.
- Third-party license files are in `vendor/` as `LICENSE_<library>`; Cloudflare zlib uses `LICENSE_zlib`. Source-file notices are consolidated at the top, preserving distinct copyright attributions and license terms.
- All internal libraries are built with `POSITION_INDEPENDENT_CODE ON` to ensure compatibility with enterprise Linux (PIE) requirements.

## Quality Control

### Static Analysis

Format C++ code with `clang-format`. Run clang-tidy through the cross-platform driver:

```bash
python tools/dev/lint/clang_tidy.py
```

The cross-platform cppcheck entrypoint follows the same pattern:

```bash
python tools/dev/lint/cppcheck.py
```

For Linux-only leak checking, the valgrind smoke entrypoint is:

```bash
python tools/dev/smoke/valgrind_smoke.py
```

To compare `tools/host` and `tests/support` (doctest) `VERSION.txt` files against upstream GitHub releases/tags (also run monthly by `.github/workflows/vendor-updates.yml`):

```bash
python tools/dev/check_vendor_versions.py
```

Dependabot still covers GitHub Actions and the `docs/` Python dependencies; it does not track the vendored C++ trees, host binaries, or doctest.

Run at least one build before clang-tidy so `out/clangd/compile_commands.json` exists, or copy it from the active build tree if you configured without building.

### Compiler Cache (Faster Rebuilds)

For faster incremental development builds, SPRING2 supports compiler cache launchers during CMake configure:

- Windows: `sccache`
- Linux/macOS: `ccache` (falls back to `sccache` if `ccache` is unavailable)

This behavior is enabled by default with `-DSPRING_ENABLE_COMPILER_CACHE=ON`.

Install suggestions:

- Linux (Debian/Ubuntu): `sudo apt-get install -y ccache`
- macOS (Homebrew): `brew install ccache`
- Windows (winget): `winget install --id Mozilla.sccache -e`

Disable compiler cache explicitly (if needed):

```bash
cmake -S . -B out/build -G Ninja -DSPRING_ENABLE_COMPILER_CACHE=OFF
```

Check cache stats:

- `ccache -s` (Linux/macOS)
- `sccache --show-stats` (Windows, or any platform using `sccache`)

### Faster Linker (Not on macos)

SPRING2 can also select a faster linker during CMake configure, enabled by default with `-DSPRING_ENABLE_FAST_LINKER=ON`.

Selection order:

- Linux: tries `mold` first (`-fuse-ld=mold`), then `lld` (`-fuse-ld=lld`)
- Windows (GNU/Clang toolchains): tries `lld` when supported

Install suggestions:

- Linux (Debian/Ubuntu): `sudo apt-get install -y mold lld`
- Windows (MSYS2/MinGW-w64 UCRT): `pacman -S --needed mingw-w64-ucrt-x86_64-lld`

If no compatible fast linker is available, the build falls back to the platform default linker automatically.

Disable this behavior explicitly (if needed):

```bash
cmake -S . -B out/build -G Ninja -DSPRING_ENABLE_FAST_LINKER=OFF
```

### Precompiled Headers (PCH)

SPRING2 uses precompiled headers to accelerate incremental rebuilds, enabled by default with `-DSPRING_ENABLE_PRECOMPILED_HEADERS=ON`.

The precompiled header (`src/pch.h`) includes stable, frequently-used headers:

- Standard library containers (`<vector>`, `<string>`, `<array>`)
- I/O utilities (`<iostream>`, `<fstream>`, `<iomanip>`)
- File system and concurrency (`<filesystem>`, `<mutex>`, `<thread>`, `<atomic>`)

When enabled, CMake compiles this header once and caches it, significantly reducing compile time on subsequent rebuilds. The improvement is especially noticeable after touching a few files or after clean configuration, where PCH cache is reused across translation units.

Disable precompiled headers explicitly (if needed):

```bash
cmake -S . -B out/build -G Ninja -DSPRING_ENABLE_PRECOMPILED_HEADERS=OFF
```

### Unit and Integration Tests

We use the **doctest** framework for both granular unit testing and high-level integration testing. You can build and run all tests using standard CMake/CTest workflows:

```bash
cmake -S . -B out/build -DSPRING_BUILD_TESTS=ON
cmake --build out/build --parallel --target unit-tests integration-tests smoke-tests
ctest --test-dir out/build -C Debug --output-on-failure
```

Test executables are off by default (`SPRING_BUILD_TESTS=OFF`). If you already configured without them, reconfigure with `-DSPRING_BUILD_TESTS=ON`, then rebuild the test targets before invoking `ctest`:

```bash
cmake -S . -B out/build -DSPRING_BUILD_TESTS=ON
cmake --build out/build --parallel --target unit-tests integration-tests smoke-tests
```

That same `out/build` tree is also the default source for `out/clangd/compile_commands.json` and the smoke/bench helper defaults.

- **Unit Tests**: `tests/unit/*.cpp` (Split by low-level helpers and assay detection behavior).
- **Integration Tests**: `tests/integration/*.cpp` (Split by archive integrity, reader behavior, assay workflows, and grouped archive scenarios).
- **Smoke Tests**: `tests/smoke/*.cpp` (Split C++ CLI behavioral validation executed through the `smoke-tests` binary).
- **Determinism**: `tests/smoke/cli_smoke_tests.cpp` asserts bit-identical dual compress at `-t 1` for short-read (`test_3`) and long-read (`sample.fastq`), and that short-read multi-thread decompresses to the same mates as `-t 1`. Multi-thread archive bytes are not required to be bit-identical across runs (shared-dict lock timing).

### Archive Metadata Version Compatibility

SPRING2 treats archive creator versioning as part of the compatibility contract:

- New archives write a metadata header version and preserve the exact creator version string in `cp.bin`.
- Older archives that predate the metadata header are still supported and default to creator version `1.0.0-rc.1` when no explicit version string is present.
- User-facing preview output should show the effective human-readable archive version and should not expose internal compatibility-routing labels unless you are debugging the implementation.
- Future decompression-path changes should continue to route by parsed archive version, not by a coarse legacy/current split.

There are three layers to keep straight:

1. **`cp.bin` format version** (0 headerless / 1 peek trailer / 2 length-prefixed trailer).
2. **Creator semver** stored in metadata (`1.0`–`1.5` supported; `2.0.0` rejected).
3. **Container side-cars** (`integrity.meta` / `bundle.meta` version strings). Absence of `integrity.meta` warns and skips; unknown side-car versions must fail closed.

**Parser coverage** lives in `tests/unit/archive_unit_tests.cpp` (metadata/version cases). Update that test first when metadata layout, version parsing, preview version reporting, or decompression routing changes.

**End-to-end decompress coverage** lives in `tests/data/compat/` and `tests/integration/archive_integration_tests.cpp` (compat harness cases). The TSV manifest lists frozen archives (`compat/legacy/*.spring` for original Spring, plus assay-named SPRING2 `compat/<version>/{dna_*,bisulfite_*,sc_atac,sc_rna,sc_bisulfite_*}.sp`) and the checks to run (`decompress`, `preview`, `audit`, `reader`). Keep that harness as the single place for historical archive round-trips. Mint a new SPRING2 golden set before tagging a release:

```bash
python tools/dev/mint_compat_fixtures.py --spring2 path/to/spring2
```

Never overwrite an older `compat/<version>/` tree with a newer binary. Commit the new directory and the updated `manifest.tsv` with the release.

### Benchmark/Test Scripts

The `tests/` directory also includes benchmark and comparison scripts. On GitHub, the manual **Benchmark** workflow (`.github/workflows/benchmark.yml`, `workflow_dispatch`) builds SPRING2 once, then runs `quick.py`, `bench_memory.py`, `bench_disk.py`, and `bench_legacy.py` on separate runners in parallel; `bench_report.py` runs afterward on another runner using their uploaded JSON results.

- `tests/bench/quick.py`: Faster local performance checks and assay-specific coverage.
- `tests/bench/bench_memory.py` / `bench_disk.py` / `bench_legacy.py`: Run one SPRING2 or Legacy SPRING configuration each and store JSON under `out/tests/bench/comparison/results/` (Legacy SPRING needs a `spring_legacy` conda env with `bioconda::spring`).
- `tests/bench/bench_report.py`: Load stored comparison JSON results and print the summary / stage-timing tables.
- `tests/bench/thread_crc.py`: Debug-oriented thread-count CRC/integrity probe (manual only; not in the Benchmark workflow).
- `tests/bench/helpers.py` / `bench_suite.py`: Shared helpers for the runners above.
- `tests/smoke/*.cpp`: Lightweight CLI sanity checks split into themed smoke test units.
- `tests/integration/*.cpp`: Archive round-trip and API-level integration coverage split into smaller themed units.
- `tests/unit/*.cpp`: Focused tests for low-level helpers and assay detection behavior.

### Diagnostic Key Legend

Many debug logs use a normalized key schema for fast triage:

- `block_id`: Pipeline stage or thread/block identifier that emitted the log.
- `path`: File path or logical input source being checked.
- `expected_bytes`: Expected size/count/bound for the check.
- `actual_bytes`: Observed size/count/value at runtime.
- `index`: Loop position, record number, or block-local offset where the check failed.

Interpretation tips:

- `expected_bytes=1, actual_bytes=0`: Usually open/availability failure (resource not usable).
- `actual_bytes < expected_bytes`: Typical short read/truncation signal.
- `actual_bytes > expected_bytes`: Often out-of-range metadata/value for bound checks.
- `index` pinpoints the offending element; combine with `block_id` to locate the stage.

## Release Pipeline

The project uses GitHub Actions for automated multi-architecture releases.

- **Runners**: Uses Linux, macOS, and Windows GitHub-hosted runners for `x86_64` and `arm64` targets.
- **Environment**: Linux builds run inside **AlmaLinux 8** Docker containers to pin the GLIBC baseline to **2.28**, ensuring portability across enterprise distributions (RHEL 8+, Ubuntu 20.04+, etc.). macOS and Windows builds run natively on their respective hosted runners.
- **Artifacts**:
  - Linux: AppImage per architecture (`spring2-linux-*.AppImage`)
  - macOS: zipped `.app` bundles per architecture (`spring2-macos-*.app.zip`)
  - Windows: standalone executable per architecture (`spring2-windows-*.exe`)
