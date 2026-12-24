# Developing SPRING2

## Build and test

Install a C++20 compiler, CMake 3.31+, and Ninja. See the [build guide](../user/BUILDING.md) for platform-specific setup and CPU portability options. On Windows with GCC, use POSIX-threaded WinLibs UCRT; the MCF toolchain can hang during thread-local storage teardown. Check `gcc -v` for `Thread model: posix`.

```bash
# Debug build, without tests: out/build/dev
cmake --preset dev
cmake --build --preset dev

# Debug test build: out/build
cmake --preset tests
cmake --build --preset tests
ctest --preset tests

# Run a specific CTest group
ctest --test-dir out/build --output-on-failure -R '^unit_concurrency$'
```

The presets use Ninja. An existing `out/build` configured with another generator must be moved aside or kept as a separate build tree. Tests are otherwise disabled by default (`SPRING_BUILD_TESTS=OFF`). The test build also supplies the default compilation database and smoke/benchmark binaries; the stable compilation database path is `out/clangd/compile_commands.json` when present.

Tests use doctest. Sources are grouped under `tests/unit/`, `tests/integration/`, and `tests/smoke/`; CTest group names start with `unit_`, `integration_`, or `smoke_`. Historical archive fixtures run in the slow `integration_compat` group, which has a 20-minute timeout. Single-threaded compression is tested for byte-identical output; multi-threaded archives need not be byte-identical, but must restore the same reads.

Compiler caching, fast-linker selection, and precompiled headers are enabled by default when supported. Disable them at configure time with `-DSPRING_ENABLE_COMPILER_CACHE=OFF`, `-DSPRING_ENABLE_FAST_LINKER=OFF`, or `-DSPRING_ENABLE_PRECOMPILED_HEADERS=OFF`. Windows uses `sccache`; Linux/macOS prefer `ccache`. Linux tries `mold`, then `lld`; supported Windows GNU/Clang builds try `lld`. Unavailable tools fall back to the normal compiler or linker.

## Code and tools

- `src/`: C++ implementation. `src/concurrency/thread_pool.*` provides the shared work queue; `src/archive/tar_utils.*` implements archive tar I/O.
- `cmake/`: toolchain, dependencies, targets, installation, and test configuration.
- `include/spring2/`: public C API; `src/capi/` implements it.
- `vendor/`: modified third-party code; see [vendor maintenance](https://github.com/thisisamirv/SPRING2/blob/main/vendor/README.md).
- `tests/`: tests, fixtures, fuzzers, and benchmarks.
- `resources/`: application packaging assets; `docs/assets/`: documentation
  artwork; `data/assay-reference/`: embedded assay data.
- `tools/dev/`: maintenance tools; `tools/codegen/`: build-time generators.

Format C++ with `clang-format`. Run the linters from the repository root:

```bash
python tools/dev/lint/clang_tidy.py
python tools/dev/lint/clang_tidy.py src/concurrency/thread_pool.cpp vendor/scripts/xxhash.h
python tools/dev/lint/cppcheck.py
```

Directory arguments scan translation units; pass headers explicitly to analyze them as main inputs. Use `--header-language c` or `c++` when inference is wrong. `SPRING_LINT_JOBS` controls clang-tidy parallelism; clean results are cached under `<build-dir>/tidy_cache`, and `--no-cache` forces a fresh run. Fix diagnostics rather than suppressing them; vendor-specific exclusions are documented in `VENDOR_FILE_TIDY_EXCLUSIONS`.

For Linux leak checks, run `python tools/dev/smoke/valgrind_smoke.py`.

### Fuzzing

On Linux with Clang and libFuzzer, build the ASan/UBSan-instrumented parser and archive fuzzers:

```bash
cmake --preset fuzz
cmake --build --preset fuzz
bash tests/fuzz/seed_corpus.sh out/fuzz-corpus out/build/fuzz/spring2
for target in fastq tar metadata blocks archive; do
  out/build/fuzz/fuzz-"$target" -runs=10000 -max_total_time=60 \
    -max_len=65536 -timeout=10 -rss_limit_mb=2048 "out/fuzz-corpus/$target"
done
```

The seed script generates valid short-/long-read, FASTQ/FASTA, single-/paired-end, ordered/unordered DNA archives and grouped paired-end layouts (grouped side streams require paired-end input), plus representative legacy/current fixtures. LibFuzzer mutates its corpus: use copies of fixtures, retain the corpus for future runs, and pass a saved crash file to the matching fuzzer to reproduce it. Project decoder and harness code is instrumented; vendored libraries are not. The archive fuzzer removes integrity manifests to reach nested payloads; the metadata fuzzer tests manifest parsing separately. These are broad seeded dimensions, not exhaustive coverage of every possible malformed archive.

### CLI cancellation

The CLI handles the first interrupt cooperatively and polls during supported work. A watchdog checks the interrupt flag every 10 ms and force-exits with status 130 if the request remains pending for 850 ms after the watchdog observes it. This applies to every CLI assay and operation, but is not a real-time guarantee: OS scheduling can delay the watchdog. A forced exit bypasses destructors and cleanup, so outputs or temporary files can remain incomplete. Embedded/library callers do not install this process-level watchdog.

## Archive compatibility

The [archive format specification](../spec/ARCHIVE_FORMAT.md) is authoritative. When changing archive members, `cp.bin`, sidecars, or version gating:

1. Update the specification and `tools/dev/check_archive_spec.py`, the independent reader checked against frozen fixtures and `spring2 --preview --json`.
2. Update metadata, version, preview, and routing cases in `tests/unit/archive_unit_tests.cpp`. Route decompression by parsed creator version, not a coarse legacy/current split.
3. Exercise historical archives through `tests/integration/archive_integration_tests.cpp` and `tests/data/compat/manifest.tsv`.

Headerless archives default to creator version `1.0.0-rc.1`. Missing `integrity.meta` warns and skips verification; unknown sidecar versions must fail closed. Before a release, mint a new golden set:

```bash
python tools/dev/mint_compat_fixtures.py --spring2 path/to/spring2
```

Commit the new version directory and updated manifest. Never overwrite an older version's fixtures with a newer binary.

## C API maintenance

The read-side API is declared in `include/spring2/spring2.h`, implemented in `src/capi/spring2_capi.cpp`, and enabled with `SPRING_BUILD_LIBRARY=ON`. See the [library guide](../user/LIBRARY.md).

- Export only `spring2_*` C functions; do not expose C++ types or vendor symbols. Wrap entry points in `guarded()` so exceptions do not cross the ABI.
- Bump `SPRING2_API_VERSION_*` for API changes: patch for compatible fixes, minor for additions and, while major is 0, ABI changes. Package and shared-library versions derive from these macros. At 1.0, change the CMake package compatibility policy in `cmake/Library.cmake` to `SameMajorVersion`.
- Expose metadata through the versioned preview/audit JSON, not new ABI-dependent structs.
- With both `SPRING_BUILD_LIBRARY=ON` and `SPRING_BUILD_TESTS=ON`, run `ctest --test-dir <build-dir> --output-on-failure -R capi`. Coverage includes C and ctypes consumers and an installed `find_package(spring2)` consumer.

## Benchmarks

Set `SPRING_BIN` to use an existing executable. Benchmarks report individual runs, not statistically controlled comparisons.

- `python tests/bench/quick.py`: quick local performance and assay checks.
- `python tests/bench/performance_regression.py`: CI performance probe; the three-run single-thread compression median has a 60-second threshold. `SPRING_PERFORMANCE_REPORT` overrides the JSON output path.
- `bench_memory.py`, `bench_disk.py`, and `bench_legacy.py`: separate comparison runs; `bench_report.py` aggregates their JSON. The disk run forces the disk route and uses detected memory unless `SPRING_DISK_PATH_MEMORY_GB` is set. Legacy SPRING requires a `spring_legacy` conda environment with `bioconda::spring`. The manual **Benchmark** workflow runs these and `quick.py` on separate runners.
- `thread_crc.py`: manual thread-count integrity probe.

### Public assay benchmark

```bash
python tests/bench/public_assays.py --dataset sc-rna --download-only
python tests/bench/public_assays.py --dataset sc-rna --run-only
python tests/bench/public_assays.py --dataset sc-rna --report-only
```

Omit `--dataset` to run all seven assays in one invocation, or choose `dna`, `rna`, `sc-rna`, `atac`, `sc-atac`, `bisulfite`, or `sc-bisulfite`. Without a stage flag, the script downloads, runs, and reports. `--run-only` requires cached inputs; `--threads` and `--output-dir` override the defaults of one thread and `out/tests/bench/public-assays`. The manual **Public assay benchmark** workflow runs each assay on a separate runner and aggregates results.

Each dataset has 2–20 decimal GB of compressed FASTQ input. The script pins URLs, sizes, and MD5 checksums, validates cached files, and resumes supported downloads in `.part` files. Remove a corrupt cached file before retrying. Paired reads and the sc-ATAC barcode index are included. Both automatic assay detection and `--assay dna` are compressed, restored, and checked by normalized FASTQ digests; line endings and `+` separator text are ignored. The reported assay is what was detected, not necessarily the dataset label; mouse reads may classify differently against the human hg38 reference. Allow substantial extra disk, memory, and time for full runs.

The pinned sources are [HG001](https://registry.opendata.aws/genomics-benchmark-datasets/) (DNA), [ENCSR284QGB](https://www.encodeproject.org/experiments/ENCSR284QGB/) (RNA), [ENCSR497FRI](https://www.encodeproject.org/experiments/ENCSR497FRI/) (single-nucleus RNA, lane 2), [ENCSR868FGK](https://www.encodeproject.org/experiments/ENCSR868FGK/) (human K562 ATAC), [ENCSR715JSZ](https://www.encodeproject.org/experiments/ENCSR715JSZ/) (single-nucleus ATAC, lane 1), [ENCSR000DFE](https://www.encodeproject.org/experiments/ENCSR000DFE/) (RRBS), and [SRR2876096](https://www.ebi.ac.uk/ena/browser/view/SRR2876096) (mouse sc-bisulfite). ENCODE inputs use S3; sc-bisulfite uses ENA.

## Vendor and release maintenance

- Run `python tools/dev/check_vendor_versions.py` to compare host-tool and doctest versions with upstream. Dependabot covers Actions and docs Python dependencies, not vendored C++ sources or host binaries.
- Update all platform binaries together when upgrading host tools. Preserve doctest's local compatibility fixes and keep its license and `tests/support/VERSION.txt` in sync.
- GitHub Actions produces Linux AppImages, macOS app bundles, and Windows executables. Linux uses AlmaLinux 8 for a GLIBC 2.28 baseline. Release artifacts include `SHA256SUMS`, a CycloneDX SBOM, and attestations; verification instructions are in [Installing SPRING2](../user/INSTALLING.md#verify-your-download).
- Update `VENDORED_COMPONENTS` in `tools/dev/generate_sbom.py` when vendored libraries change, and keep the embedded assay-reference entry aligned with `data/assay-reference/`. Generate a local SBOM with `python tools/dev/generate_sbom.py --output out/sbom.cdx.json`. The reference entry links its sources and terms without asserting a named license.
