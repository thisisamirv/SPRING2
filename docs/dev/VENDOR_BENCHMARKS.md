# Vendored-library benchmarks

Reusable vendored-library benchmark programs and their recorded performance
baseline live alongside the application benchmarks.

These are **standalone benchmarks of the current vendored implementations**.
They do not run SPRING2, compare whole-application performance, or execute
upstream library versions.

## Run

Requirements: CMake 3.31+ and a supported C/C++20 compiler. Use a terminal
configured for your compiler. Python and downloaded datasets are not required.

From the repository root, configure the normal build, build the benchmark runner,
and run all libraries sequentially:

```powershell
cmake -S . -B out\build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSPRING_BUILD_BENCHMARKS=ON
cmake --build out\build --config Release --target spring-bench
out\build\spring-bench.exe vendor
```

On Unix, run `out/build/spring-bench vendor` instead. Select one or more
libraries by name:

```powershell
out\build\spring-bench.exe vendor libbsc libsais
```

The benchmark targets share the normal build tree and production vendor CMake
settings and compiler/platform workarounds. Building `spring-bench` builds the
vendor workload executable as a dependency; running it does not rebuild
anything. Each timed benchmark is serial. A Release build is required.

Useful options:

```powershell
out\build\spring-bench.exe vendor --seconds 0.2 --samples 5 --size 1048576 --budget 300
out\build\spring-bench.exe vendor xxhash --output out\tests\bench\xxhash-new.json
out\build\spring-bench.exe vendor --update-baseline
```

`--seconds` is the minimum time **per sample per case**, not per library.
`--budget` is a wall-clock deadline for the selected timed executables, excluding
compilation. A slow operation can exceed a sample's minimum; the runner terminates
the executable if the overall deadline expires and marks the result failed.
Keep the machine otherwise idle when possible. This environment may be shared;
the runner does not change affinity, priority, power settings, or other processes.

## Workloads

The native [vendor.cpp](../../tests/bench/vendor.cpp) workload executable measures each library.
[vendor_benchmark.hpp](../../tests/bench/vendor_benchmark.hpp) provides its timing and input
helpers. [vendor_runner.cpp](../../tests/bench/vendor_runner.cpp) runs and compares those
workloads, using the shared runner utilities declared in
[runner_common.h](../../tests/bench/runner_common.h).

| Library | Directly measured operations |
| --- | --- |
| libbsc | Compression and decompression, with LZP disabled and with `(16, 128)`. |
| libsais | Sampled/unsampled BWT and inverse BWT. |
| libdeflate | Raw and gzip compression at every level 1-9, plus CRC32. |
| Cloudflare zlib | Inflate/gzip-input and checksum operations retained by SPRING2. |
| pthash | Serial internal/external construction and lookup. |
| bits | Zero-initialized bit builder, set/get, compact packing and access, including observed 11–13-bit pilot widths. |
| xxHash | Specialized uint64 hashing on independent keys and a dependent hash chain. |

Compact packing uses runtime-dispatched AVX2 on supported GNU-style x86
compilers, SSE2 on supported x86 targets, NEON on supported ARM64 targets, and
grouped scalar code elsewhere.
The pthash multiply-high operation uses native wide multiplication where the
compiler exposes it, with a portable fallback.

Compression/transform inputs are deterministic synthetic DNA (`ACGT`),
quality-like bytes, and pseudorandom bytes. Quality-like bytes favor seven high
Phred scores, with occasional values over a broader range. They are **not a real
FASTQ corpus**. `--size` is bytes of input; key/vector benchmarks derive their
element counts from that byte budget and report units accordingly.

Before timing, each native program checks relevant results, round trips, indices,
or scalar references. One additional unmeasured warmup precedes every case.
Compiler barriers and consumed checksums protect against eliminating or hoisting
the measured work. Fast operations run in batches, not with one timer per key.

### Interpretation limits

- Each result is a median of independent timed samples, with all sample
  durations, iterations and rates retained. Minimum/maximum rates show variation;
  they are not confidence intervals.
- Compression throughput uses **uncompressed input MiB/s**, and inverse
  throughput uses restored input size. Key and bit benchmarks state their own
  units. Do not compare unlike units or treat them as application speedups.
- Output buffers and fixtures are generally prepared outside timing.
  Libdeflate reuses compressor instances. Libbsc/libsais retain unavoidable
  internal work/allocations. Native case names and program reports distinguish
  construction from access. pthash construction includes necessary allocation
  and disk work; its library-selected seeds can differ between iterations.
- External pthash and gzip-file measurements can use the OS cache; they are not
  cold-storage benchmarks. Dependent hashing reports chain throughput, not
  instruction latency in CPU cycles.
- Memory inputs and buffers are reused and can remain in CPU caches. Very high
  CRC or stored-block copy rates are not measurements of disk or uncached RAM
  bandwidth. The LZP-enabled synthetic inputs do not guarantee long matches, so
  those cases can measure scanning/fallback rather than useful LZP matches.
- Hardware dispatch and production compiler workarounds remain enabled.
  A Release configuration can intentionally disable optimization on a known-bad
  compiler/platform; inspect recorded commands rather than assuming `-O3`.
- Peak RSS, energy, concurrent application scaling, unsupported compact widths,
  compression ratios, and upstream-versus-local performance are **not measured**.

## Results and reproducibility

Normal runs compare each case's median throughput to
[results/baseline.json](../../tests/bench/results/baseline.json), printing the baseline and
percentage change. New cases or incompatible units are identified instead of
being compared; a positive change means higher throughput. No result file is
written by default; use `--output` to save a separate report.

Only `--update-baseline` replaces the baseline, and only after a successful run
of all seven libraries. A failed or partial run leaves it unchanged. Use
`--baseline PATH` to compare or update a different baseline.

JSON records the parameters, platform/CPU description, compiler identity/version,
CMake settings, available compile commands, source SHA-256 fingerprints, every
case and sample, and each library's total elapsed run time. The C++ runner
records the OS family and architecture rather than the Python runtime version.
A result is usable only when its top-level `status` is `complete`. Partial runs are explicitly
`running` or `failed`, never successful baseline results.

Compare runs only with matching workload code, data sizes, settings, compiler
flags and hardware. A differing input size emits a warning. Rebuild after source
changes. Correctness preflights are not a substitute for the
project's regression suites when implementing an upstream port.

## Recorded baseline: 2026-12-17

The retained [baseline JSON](../../tests/bench/results/baseline.json) contains **125 cases and 625
timed samples**, measured sequentially in **138.80 seconds**, excluding the
build. Settings: 1 MiB inputs, five samples per case, and at least 0.2 seconds
per sample. Environment: Windows 11 x64, GCC 14.3.0, Release, portable
SSE4.2/POPCNT flags, and production vendor hardware dispatch/workarounds.

Selected medians below summarize the run; the JSON retains all cases, exact
commands, fingerprints, and sample variation.

This baseline records the measured implementation snapshot, with source
fingerprints and build commands in the JSON. Rebuild and remeasure after
implementation changes rather than treating these numbers as current results.

| Library | Selected measured operation | Median |
| --- | --- | --- |
| libbsc | DNA compression / decompression, LZP disabled | 17.57 / 28.84 MiB/s |
| libsais | DNA BWT / sampled BWT | 48.63 / 44.45 MiB/s |
| libsais | DNA inverse / sampled inverse | 99.90 / 215.61 MiB/s |
| libdeflate | DNA gzip compression, levels 1 / 6 / 9 | 269.24 / 26.00 / 5.19 MiB/s |
| Cloudflare zlib | DNA raw / gzip inflate, including allocation/init/end | 341.80 / 285.20 MiB/s |
| Cloudflare zlib | Two-member gzip file read, cached I/O likely | 185.24 MiB/s |
| pthash | Internal / external construction | 4.16 / 0.97 million keys/s |
| pthash | Internal / external lookup | 177.91 / 178.95 million keys/s |
| bits | Width-12 compact build / contiguous access | 551.88 / 1968.48 million values/s |
| xxHash | Independent random keys / dependent chain | 719.40 / 171.48 million hashes/s |

The default key input holds 131,072 uint64 values. The pthash external case
uses a 384 KiB RAM budget and four mapping runs. Bit-builder cases use
8,388,608 bits; compact inputs contain 131,072 values.

This is a **quick baseline, not a statistically controlled speedup claim**.
The widest within-case min/max spread was about 75% of its median, in external
pthash construction. Repeat on a quiet machine with longer samples before
using small differences to accept an optimization.

Validation completed: all seven native workloads rebuilt; correctness
preflights and all 625 baseline sample duration/rate checks passed; recorded
source fingerprints were verified.
