# Maintaining and Developing SPRING2

This guide is for developers who want to contribute to SPRING2 or maintain the build system and delivery pipelines.

## Project Structure

- `src/`: Core C++20 source files and headers.
- `cmake/`: Root build modules included by the top-level `CMakeLists.txt`.
- `vendor/`: Bundled third-party sources, build modules, lookup tables, and licenses.
- `docs/user/`, `docs/dev/`, `docs/assays/`: User, developer, and assay-specific documentation.
- `tools/dev/`: Developer workflow entrypoints for linting and smoke checks.
- `tools/assay-reference/`: Checked-in assay-detection reference assets consumed by code generation and real-data tests.
- `tools/codegen/`: Build-time source generators (currently `embed_reference.py`).
- `tools/host/`: Vendored host tools such as Ninja and NASM.
- `tests/data/`: Checked-in sample inputs and archive fixtures used by unit, integration, smoke, and benchmark coverage.
- `tests/`: Unit tests, integration tests, smoke tests, benchmarks, fixtures, and test support headers.

## Build System Architecture

Windows GCC builds should use POSIX-threaded WinLibs UCRT (`winget install --id BrechtSanders.WinLibs.POSIX.UCRT -e`), matching CI and releases. Check `gcc -v` reports `Thread model: posix`. The MCF toolchain can mishandle thread-local storage teardown with worker threads and hang process shutdown.

SPRING2 uses a modular CMake build system. The root `CMakeLists.txt` is a thin orchestrator; project logic lives in `cmake/*.cmake` (toolchain, host tools, vendors, targets, install, tests). Application parallelism uses a shared `std::jthread` work queue (`src/common/thread_pool.*`): `parallel_for` submits shards to `ThreadPool::shared()`, compress/decompress set `ScopedParallelThreadBudget` from `-t`, and the 2-arg overload applies a grain-size serial fallback. Archive I/O uses an in-tree ustar/pax codec (`src/common/tar_utils.*`) rather than libarchive.

See [vendor/README.md](https://github.com/thisisamirv/SPRING2/blob/main/vendor/README.md) for the vendor directory structure, original library versions, extensive SPRING2-specific pruning and API changes, compatibility requirements, and licensing.

Compression resource-routing tests in `tests/unit/workflow_unit_tests.cpp` exercise the production planner with explicit input-size and available-memory estimates. They cover unknown/zero memory, one-byte boundaries around minimum and peak-based safety margins, forced routes, and saturating estimates without depending on the host's free RAM. Run them with `ctest --test-dir out/build --output-on-failure -R '^unit_workflow$'`.

## Quality Control

### Static Analysis

Format C++ code with `clang-format`.
The formatting configuration uses LLVM defaults with only project overrides,
so older CI LLVM versions can parse it without changing the current style.

Run clang-tidy through the cross-platform driver:

```bash
python tools/dev/lint/clang_tidy.py
```

Explicit header paths are also supported, including header-only vendor libraries:

```bash
python tools/dev/lint/clang_tidy.py vendor/scripts/bits.hpp
```

Directory targets collect translation units; pass headers explicitly to analyze
them as main inputs rather than relying on included-header diagnostics.
For a whole-repository audit, use `src vendor tests tools` as directory targets
and add every `.h`, `.hh`, `.hpp`, and `.hxx` file under `src`, `vendor`, and
`tests` to the same invocation. Headers paired with a same-named `.c` file and
the header-only libbsc and xxHash C APIs automatically use C analysis:

```bash
python tools/dev/lint/clang_tidy.py vendor/scripts/xxhash.h
```

Use `--header-language c` or `--header-language c++` to override inference.
Prefer fixing a finding over suppressing it. Remaining `NOLINT` comments are
limited to preserved algorithm lock/resource boundaries, POSIX/Win32 compatibility
shims and C-API ABI, vendor/framework conventions, standard stream enum
bitmasks, and the central byte-view helpers; none of these justify disabling
bounds, input-validation, or compiler diagnostics. `.clang-tidy` accepts
struct-like types whose data members are all public
(`IgnoreClassesWithAllMemberVariablesBeingPublic`) but still flags classes that
mix public data with private members. The only per-check exclusions live in
`VENDOR_FILE_TIDY_EXCLUSIONS` in `tools/dev/lint/clang_tidy.py`, each with a
justification comment.

Source files, standalone headers, and Python syntax checks share one worker
queue, so a slow file never idles the other workers. Set `SPRING_LINT_JOBS` to
change the worker count; the default is one fewer than the CPU count, and each
worker can use several hundred MiB.

Clean clang-tidy results are cached under `<build-dir>/tidy_cache`. A cached
result is reused only when the command line, compile-database entry, clang-tidy
version, `.clang-tidy`, and every file the job actually read (including system
and transitively included headers) are unchanged. Jobs with diagnostics are never
cached, so findings always reappear. Pass `--no-cache` to force a full run, or
delete the cache directory to reset it.

The cross-platform cppcheck entrypoint follows the same pattern:

```bash
python tools/dev/lint/cppcheck.py
```

Both drivers exclude generated `CMakeFiles` directories from recursive scans.
Explicit file targets remain analyzable, including generated files.

For Linux-only leak checking, the valgrind smoke entrypoint is:

```bash
python tools/dev/smoke/valgrind_smoke.py
```

To compare `tools/host` and `tests/support` (doctest) `VERSION.txt` files against upstream GitHub releases/tags (also run monthly by `.github/workflows/vendor-updates.yml`):

```bash
python tools/dev/check_vendor_versions.py
```

Dependabot still covers GitHub Actions and the `docs/` Python dependencies; it does not track the vendored C++ trees, host binaries, or doctest.

When updating host tools, replace every bundled platform binary from the same
upstream release and check its architecture and runtime requirements. For
doctest, preserve the local initialization, checked-buffer, C++20 constraint,
and Clang system-header fixes when merging the upstream single header, and keep
its license and `tests/support/VERSION.txt` in sync.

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

### CMake Presets

The checked-in presets use Ninja and keep independent build trees under
`out/build/`: development uses `out/build/dev`, tests use `out/build`, and
fuzzing uses `out/build/fuzz`. Make Ninja available to CMake; CI explicitly
selects the matching vendored Ninja binary.

```bash
cmake --preset dev
cmake --build --preset dev

cmake --preset tests
cmake --build --preset tests
ctest --preset tests
```

The `dev` preset configures a Debug build without tests. The `tests` preset
enables unit, integration, and smoke tests. The `fuzz` preset is for Linux with
Clang and libFuzzer:

```bash
cmake --preset fuzz
cmake --build --preset fuzz
```

### Unit and Integration Tests

We use the **doctest** framework for both granular unit testing and high-level integration testing. You can build and run all tests using standard CMake/CTest workflows:

```bash
cmake --preset tests
cmake --build --preset tests
ctest --preset tests
```

The application and test executables share a single compilation of the core
sources. Test executables are off by default (`SPRING_BUILD_TESTS=OFF`). If you
already configured a different build tree, use the `tests` preset to configure
the dedicated `out/build` tree before building and running tests.
The preset uses Ninja, so an existing `out/build` configured with another
generator must be kept or moved aside before configuring the preset.

The `tests` tree is also the default source for
`out/clangd/compile_commands.json` and the smoke/bench helper defaults.

- **Unit Tests**: `tests/unit/*.cpp` (Split by low-level helpers and assay detection behavior).
- **Integration Tests**: `tests/integration/*.cpp` (Split by archive integrity, reader behavior, assay workflows, and grouped archive scenarios).
- **Smoke Tests**: `tests/smoke/*.cpp` (Split C++ CLI behavioral validation executed through the `smoke-tests` binary).
- CTest registers source-level groups with `unit_`, `integration_`, and `smoke_`
  prefixes. The slow compatibility fixtures run separately as
  `integration_compat`; isolate any group with, for example,
  `ctest --test-dir out/build -R '^integration_compat$'`.
- Group timeouts include headroom over measured local Debug runtimes; the
  compatibility fixtures took about 9.5 minutes and have a separate 20-minute
  limit.
- **Determinism**: `tests/smoke/cli_smoke_tests.cpp` asserts bit-identical dual compress at `-t 1` for short-read (`test_3`) and long-read (`sample.fastq`), and that short-read multi-thread decompresses to the same mates as `-t 1`. Multi-thread archive bytes are not required to be bit-identical across runs (shared-dict lock timing).

### Parser Fuzzing

On Linux with Clang and its libFuzzer runtime installed, build the opt-in
FASTQ/FASTA, tar, metadata, encoded-block, and archive-reader fuzzers with
ASan and UBSan:

```bash
cmake --preset fuzz
cmake --build --preset fuzz
bash tests/fuzz/seed_corpus.sh out/fuzz-corpus
for target in fastq tar metadata blocks archive; do
  out/build/fuzz/fuzz-"$target" -runs=10000 -max_total_time=60 \
    -max_len=65536 -timeout=10 -rss_limit_mb=2048 "out/fuzz-corpus/$target"
done
```

LibFuzzer mutates the corpus directory, so use copies of fixtures. Omit
`-runs` for longer campaigns; reproduce a finding by passing its saved crash
file to the corresponding fuzzer. Keep corpus directories between runs to
retain discoveries. The archive fuzzer removes integrity manifests before
decoding so mutations can reach nested payloads; the metadata fuzzer exercises
manifest parsing separately. It limits archive metadata and input size to keep
campaigns bounded. Project decoder translation units and harnesses are
instrumented; vendored libraries are not. CI runs 60-second seeded smoke
campaigns on pull requests and merge groups. A weekly scheduled workflow runs
each target for 10 minutes, restores its evolving corpus from the Actions cache,
and retains a 30-day corpus artifact; crash inputs are uploaded separately on
failure.

### Archive Metadata Version Compatibility

The normative description of the on-disk format, including the `cp.bin` byte layout, `integrity.meta`, `bundle.meta`, record digests, the versioning guarantees and a checklist for format changes, lives in the [Archive Format Specification](../spec/ARCHIVE_FORMAT.md). Any change to archive members, `cp.bin`, side-car manifests or version gating MUST update that document and `tools/dev/check_archive_spec.py`, an independent Python reader that CI (`ctest -R spec_reader`) runs against every frozen compat fixture and cross-checks with `spring2 --preview --json`.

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

### C API (libspring2) Maintenance

The public C API lives in `include/spring2/spring2.h`; `src/capi/spring2_capi.cpp` implements it on top of the internal C++ reader/preview/audit code, and `cmake/Library.cmake` builds and installs it (`-DSPRING_BUILD_LIBRARY=ON`). User-facing description: [C API and Library](../user/LIBRARY.md).

- **Stay narrow.** Everything exported is a `spring2_*` C function; the linker scripts `src/capi/spring2.map` (ELF) and `src/capi/spring2.exports` (Mach-O) export exactly that pattern and hide the vendored libraries, and Windows exports come from `SPRING2_API`. Do not export C++ types.
- **No exception may escape.** Wrap every body in `guarded()`; add new failure classes to the status enum only when callers can act on them.
- **Versioning.** Bump `SPRING2_API_VERSION_*` in the header whenever the API changes: patch for compatible fixes, minor for additions, and while the major is 0 also for anything that changes the ABI. The CMake package version, `VERSION`/`SOVERSION` of the target and the `.pc` file all derive from those macros (CMake fails if they cannot be read). At 1.0, switch `COMPATIBILITY SameMinorVersion` to `SameMajorVersion` in `cmake/Library.cmake`.
- **Tests.** `tests/capi/capi_tests.c` (plain C, built with `-Werror`) and `tests/capi/test_ctypes.py` (a ctypes binding) compare decoded records with the original FASTQ files using the compat fixtures; `tests/capi/consumer/` is a minimal `find_package(spring2)` project that CI builds against an installed prefix. Run them with `ctest -R capi`.
- **Reuse JSON, not structs.** Metadata is exposed as the same versioned JSON documents as `spring2 --preview --json`/`--audit --json`, so new metadata fields do not change the C ABI.

### Benchmark/Test Scripts

The `tests/` directory also includes benchmark and comparison scripts. On GitHub, the manual **Benchmark** workflow (`.github/workflows/benchmark.yml`, `workflow_dispatch`) builds SPRING2 once, then runs `quick.py`, `bench_memory.py`, `bench_disk.py`, and `bench_legacy.py` on separate runners in parallel; `bench_report.py` runs afterward on another runner using their uploaded JSON results.

- `tests/bench/performance_regression.py`: Runs in Linux x64 GCC CI against the checked-in 16 MB `sample.fastq`. The three-run, single-thread compression median remains the only timing threshold and fails above 60 seconds. It also records single-/four-thread compression and decompression, forced memory/disk compression routes, wall/CPU/RSS metrics, and build/runner context. The JSON report defaults to `out/tests/performance/performance_regression.json` and is retained as a CI artifact for 30 days; locally run `python3 tests/bench/performance_regression.py` (or set `SPRING_PERFORMANCE_REPORT` to choose another report path).
- `tests/bench/quick.py`: Faster local performance checks and assay-specific coverage.
- `tests/bench/public_assays.py`: Downloads and compares seven public sequencing runs with the default automatic assay and with `--assay dna`. Each run is 2–20 GB of compressed FASTQ input (decimal GB); paired FASTQs and the selected sc-ATAC index reads are included. Run `python tests/bench/public_assays.py` for all datasets or pass `--dataset sc-rna` (choices: `dna`, `rna`, `sc-rna`, `atac`, `sc-atac`, `bisulfite`, `sc-bisulfite`). Set `SPRING_BIN` to select an existing executable, `--threads` to override the single-thread default, or `--output-dir` to change the cache and report location (default `out/tests/bench/public-assays`). Cached files are size- and MD5-checked; remove a corrupt cached file before retrying. Results are saved per assay as JSON, with a Markdown comparison and command logs. Use `--download-only`, `--run-only` (requires downloaded inputs), and `--report-only` to run the stages separately. The manually triggered **Public assay benchmark** workflow builds once and runs one dataset per runner, retaining logs and results even if a job fails and summarizing completed jobs.

  The selected runs are human HG001 NovaSeq WES IDT 50x (DNA; [source](https://registry.opendata.aws/genomics-benchmark-datasets/)), human [ENCSR284QGB](https://www.encodeproject.org/experiments/ENCSR284QGB/) (bulk RNA), human [ENCSR497FRI](https://www.encodeproject.org/experiments/ENCSR497FRI/) (single-nucleus RNA, lane 2), mouse [ENCSR844TIU](https://www.encodeproject.org/experiments/ENCSR844TIU/) (bulk ATAC), human [ENCSR715JSZ](https://www.encodeproject.org/experiments/ENCSR715JSZ/) (single-nucleus ATAC, lane 1 with its barcode index), human [ENCSR000DFE](https://www.encodeproject.org/experiments/ENCSR000DFE/) (bulk RRBS), and mouse [SRR2876096](https://www.ebi.ac.uk/ena/browser/view/SRR2876096) (sc-bisulfite). The ENCODE FASTQs are hosted on AWS S3; sc-bisulfite remains on ENA. Published FASTQ URLs, byte sizes, and MD5 checksums are pinned in the script. The auto-detected archive assay is reported as observed, not forced to the study label; SPRING2's embedded reference is human hg38, so mouse samples may be classified differently. Both modes are restored and compared using normalized FASTQ digests (line endings and `+` separator text are ignored), not byte-for-byte compressed-file comparison. Sizes, elapsed compression/decompression times and available peak RSS are recorded; a single run is not a statistical performance measurement. Allow substantial download time, memory, and temporary disk beyond the compressed input sizes: hosted runner capacity and the six-hour job limit may be insufficient for particular datasets or network conditions.
- `tests/bench/bench_memory.py` / `bench_disk.py` / `bench_legacy.py`: Run one SPRING2 or Legacy SPRING configuration each and store JSON under `out/tests/bench/comparison/results/` (Legacy SPRING needs a `spring_legacy` conda env with `bioconda::spring`). The disk benchmark explicitly selects `--compression-route disk` and detects available memory by default; `SPRING_DISK_PATH_MEMORY_GB` optionally sets a memory budget, which must be large enough for the input's MPHF.
- `tests/bench/bench_report.py`: Load stored comparison JSON results and print the summary / stage-timing tables.
- `tests/bench/thread_crc.py`: Debug-oriented thread-count CRC/integrity probe (manual only; not in the Benchmark workflow).
- `tests/bench/helpers.py` / `bench_suite.py`: Shared helpers for the runners above. Checksummed downloads resume interrupted transfers in `.part` files when the server supports HTTP byte ranges; incomplete inputs are not promoted to the cache until their checksum matches.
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
  - `sbom.cdx.json`: CycloneDX 1.5 SBOM generated by `tools/dev/generate_sbom.py` (vendored libraries, embedded assay reference data, plus each artifact's SHA-256; reference source/terms are linked, but no named license is asserted because third-party restrictions may apply)
  - `SHA256SUMS`: SHA-256 of every binary and the SBOM
- **Provenance**: the `publish` job attests every binary (SLSA build provenance) and attests the SBOM against each binary with `actions/attest`. It needs `id-token: write`, `attestations: write` and `artifact-metadata: write` on top of `contents: write`; the workflow default is `contents: read`. Users verify with the steps in [Installing SPRING2](../user/INSTALLING.md#verify-your-download).
- **Keeping the SBOM accurate**: the vendored libraries are amalgamated sources, so no scanner can discover them. Edit `VENDORED_COMPONENTS` in `tools/dev/generate_sbom.py` whenever a library under `vendor/scripts/` is added, removed or updated (including its version, where the sources state one). Keep the embedded assay reference entry in sync with `tools/assay-reference/`. Try it locally with `python tools/dev/generate_sbom.py --output out/sbom.cdx.json`.
