# Vendored-library benchmarks

Reusable benchmark programs, per-library scripts, and recorded performance
baselines live here and can be versioned independently of local update planning.

These are **standalone benchmarks of the current vendored implementations**.
They do not run SPRING2, compare whole-application performance, or execute
upstream library versions.

## Run

Requirements: Python 3.11+, CMake 3.31+, and a supported C/C++20 compiler.
Use a terminal configured for your compiler. No Python packages or downloaded
datasets are required.

From the repository root, build and run all libraries sequentially:

```powershell
python vendor\bench\run_benchmarks.py
```

Or run exactly one library through its own script:

```powershell
python vendor\bench\bench_libbsc.py
python vendor\bench\bench_libsais.py
python vendor\bench\bench_libdeflate.py
python vendor\bench\bench_zlib.py
python vendor\bench\bench_pthash.py
python vendor\bench\bench_bits.py
python vendor\bench\bench_xxhash.py
```

The scripts configure a standalone Release build in ignored `build/`, reuse
the production vendor CMake modules and compiler/platform workarounds, and
build only benchmark targets and their dependencies. No SPRING2 executable is
built. Compilation uses two jobs by default; each timed benchmark is serial.
To choose a generator/compiler, configure the same directory first, for example:

```powershell
cmake -S vendor\bench -B vendor\bench\build -G Ninja -DCMAKE_BUILD_TYPE=Release
python vendor\bench\run_benchmarks.py
```

Useful options:

```powershell
python vendor\bench\run_benchmarks.py --no-build --seconds 0.2 --samples 5 --size 1048576 --budget 300
python vendor\bench\bench_xxhash.py --no-build --output vendor\bench\results\xxhash-new.json
python vendor\bench\run_benchmarks.py libbsc libsais --output vendor\bench\results\bwt-new.json
```

`--seconds` is the minimum time **per sample per case**, not per library.
`--budget` is a wall-clock deadline for the selected timed executables, excluding
compilation. A slow operation can exceed a sample's minimum; the runner terminates
the executable if the overall deadline expires and marks the result failed.
Keep the machine otherwise idle when possible. This environment may be shared;
the scripts do not change affinity, priority, power settings, or other processes.

## Workloads

Each library has a dedicated Python entrypoint and native `bench_<library>.cpp`
program. The shared [timing header](benchmark.hpp) and
[build/run driver](run_benchmarks.py) only provide common mechanics.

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

The suite writes [results/baseline.json](results/baseline.json) by default;
individual scripts default to `results/<library>.json`. Use `--output` to keep
distinct runs rather than overwrite a baseline.

JSON records the parameters, platform/CPU description, compiler identity/version,
CMake settings, available compile commands, source SHA-256 fingerprints, every
case and sample, and each library's total elapsed run time. A result is usable
only when its top-level `status` is `complete`. Partial runs are explicitly
`running` or `failed`, never successful baseline results.

Compare runs only with matching workload code, data sizes, settings, compiler
flags and hardware. Rebuild after source changes; `--no-build` deliberately
uses existing executables. Correctness preflights are not a substitute for the
project's regression suites when implementing an upstream port.

## Recorded baseline: 2026-12-17

The retained [baseline JSON](results/baseline.json) contains **125 cases and 625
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

Validation completed: all seven native executables rebuilt; correctness
preflights and all 625 baseline sample duration/rate checks passed; recorded
source fingerprints were verified; three runner tests passed.

Run the runner tests with:

```powershell
python -m unittest discover -s vendor\bench -p test_benchmarks.py
```
