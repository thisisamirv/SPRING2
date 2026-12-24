# SPRING2 Compression Guide

This guide focuses on archive creation.

## Basic Syntax

```bash
spring2 -c --R1 <input_R1> [--R2 <input_R2>] [--R3 <input_R3>] \
  [--I1 <input_I1>] [--I2 <input_I2>] -o <output.sp>
```

## Supported Compression Inputs

- Single-end FASTQ
- Paired-end FASTQ
- FASTA inputs
- Gzipped inputs ending in `.gz`
- Grouped lane sets with optional read-3 and index lanes

SPRING2 auto-detects FASTQ versus FASTA and auto-detects gzipped input files.

## Common Examples

Single-end:

```bash
spring2 -c --R1 reads.fastq -o reads.sp
```

Paired-end:

```bash
spring2 -c --R1 reads_1.fastq --R2 reads_2.fastq -o reads.sp
```

Gzipped paired-end:

```bash
spring2 -c --R1 reads_1.fastq.gz --R2 reads_2.fastq.gz -o reads.sp
```

Grouped paired-end with indexes:

```bash
spring2 -c --R1 R1.fastq.gz --R2 R2.fastq.gz --I1 I1.fastq.gz --I2 I2.fastq.gz -o run.sp
```

Grouped paired-end with read-3 and indexes:

```bash
spring2 -c --R1 R1.fastq.gz --R2 R2.fastq.gz --R3 R3.fastq.gz --I1 I1.fastq.gz --I2 I2.fastq.gz -o run.sp
```

## Grouped Lanes

Grouped archives are created when you pass `--R3` and/or `--I1` / `--I2`.

Rules:

- `--R3` requires `--R2`
- `--I1` currently requires `--R2`
- `--I2` requires `--I1`

Grouped archives preserve all provided lanes together and restore them with a single decompression command.

Grouped compression supports `--strip o`: R1/R2 determine a shared order for
R3 and index lanes, even when IDs are stripped. The memory route keeps the
ordering, reordered inputs, and grouped members in memory; the disk route uses
a temporary workspace. The original sequencing order is not preserved.

Older grouped archives created with `--strip o`
may restore read, read-3, and index groups in different orders. Decompression
warns for such archives created by SPRING2 1.4.0 or earlier. For these
archives, command-line decompression attempts to align the groups to R1 using
unique preserved read IDs. It recognizes `/1`–`/4` and Illumina mate fields,
keeps paired lanes together, and uses temporary disk space. This does not
restore the original sequencing order; temporary disk use may exceed the
uncompressed output size. If IDs are missing, duplicated, or unmatched, or
records cannot be safely reordered without changing their formatting, it warns
and restores the lanes without realignment.

The streaming API does not perform this recovery. The absence of a warning does
not establish that a 1.5.0 archive created before a shared-ordering fix has
aligned lanes.

When `--R3` points at the same file as `--R1` or `--R2`, SPRING2 stores R3 as an alias of that mate (no extra payload) and records the mate's digests in `bundle.meta` so audit/decompress can reject a flipped alias label.

## Performance Controls

### Threads

Use `--threads` to control concurrency:

```bash
spring2 -c --R1 reads.fastq -o reads.sp --threads 8
```

The default thread count is `min(max(1, hw_threads - 1), 16)` (explicit `--threads` must be in `1..512`).

`-t 1` short-read compress is bit-deterministic (two runs with the same inputs produce identical `.sp` archives). `-t > 1` uses a Spring v1-style shared mutable reorder/encode dictionary with strided seeds so any thread can extend any chain; that is much faster and typically smaller than ownership sharding, but archive bytes can vary slightly across runs due to lock timing. Decompressed output with `-u` still matches. Reorder/encode Hamming uses limb XOR and hardware POPCNT when available, with a portable fallback and early-accept scoring. Long-read block compression writes fixed per-thread block slots. Archive packaging still embeds the requested thread count, so `-t 1` and `-t 8` archives are not required to be byte-identical to each other.

### Memory Budget

Use `--memory` to set a strict tracked-heap budget in GB (default: detected
available RAM):

```bash
spring2 -c --R1 reads.fastq --R2 reads_2.fastq -o reads.sp --memory 8
```

The budget accounts for C++ heap allocations and bundled C-library allocations,
including tracking headers and alignment padding. It also reserves estimated
main and SPRING2-created thread stack space, including existing pool workers,
the watchdog, dictionary builders, and the preprocessing loader. Stack space is
estimated and reserved before creating threads; dictionary construction and
preprocessing can fall back to serial work if a reservation does not fit.
Worker threads are reduced when needed. Automatic routing may spill stages to
disk; if a runtime allocation still cannot fit, it is rejected and compression
fails rather than exceeding the tracked budget. OS/runtime allocations,
memory-mapped pages, and memory used by unrelated processes are outside this
tracked-heap budget.

An explicit positive value is a ceiling on tracked live heap plus the reserved
stack allowance; allocations already live when compression starts count toward
it. `--memory 0` uses detected available memory as additional headroom above
those existing allocations and fails if available memory cannot be detected.
Nested parallel work reuses its current worker instead of creating additional
worker stacks.

Shrinking a tracked `realloc` can retain its original storage and budget charge
until the allocation is freed.

The budget also drives adaptive memory vs disk routing, thread capping on tight
hosts, and the read-reordering chunk size. The chunk cap defaults to 50 M reads
(~2 GB bitset working set) and may rise with larger budgets (up to 250 M) using
half the budget at 40 bytes/read — so a high-RAM run of ~145 M reads can stay in
one reorder neighborhood. The cap is never lowered below 50 M automatically.
`SPRING2_REORDER_CHUNK_SIZE` remains a testing override.

Set `--memory 0` to use the detected budget for these decisions. On Linux this
is capped by the tightest detected cgroup v1/v2 limit and, when present, the
Slurm or LSF memory allocation. For Slurm, this includes per-node, per-CPU,
and per-GPU requests, using the current node's allocated CPU/GPU counts.
On Linux, PBS Pro/OpenPBS memory requests are queried for single-node jobs,
using `qstat -f -w` to identify allocated hosts and read the allocated vnode
memory when reported, and otherwise the per-chunk
`select` request. Grid Engine hard `h_rss`/`h_vmem` requests are queried with
`qstat -r -j`; `h_rss` is treated as a per-process limit and `h_vmem` is scaled
by local parallel slots. HTCondor job/slot memory values are read from its
ClassAd files when available.
Without cgroup enforcement, scheduler values are only allocation ceilings;
SPRING2 reserves 10% and subtracts the larger of process-tree RSS and local
cgroup usage when available. It cannot account for all sibling processes, and
unrelated memory or shared pages can be counted. Scheduler allocation details are
read from environment variables first, then from `scontrol`, `qstat`, or the
LSF `bjobs` memory-limit field when available. Linux also checks the process
address-space limit. Windows checks the immediate Job Object's memory limits,
using peak usage conservatively; limits in inaccessible ancestor jobs may be
missed. macOS currently uses host-level memory APIs. Detection reports sources,
scopes, confidence, and any known gaps.

With the `auto` route and `--memory 0`, available memory is checked again
before each stage. The stage estimate includes its inputs, so comparing it with
fresh remaining headroom can conservatively count retained inputs twice.
An explicit `--memory` remains authoritative; SPRING2 warns if it exceeds a
detected enforced limit, but does not reduce the requested value. The tracked
allocation limit remains enforced even if the host or scheduler memory estimate
is inaccurate.

### Adaptive Memory and Disk Routing

SPRING2 selects a compression route at runtime based on the available memory and disk budget:

- **Memory path**: when the estimated peak working set fits within the budget, compression intermediates are kept in RAM.
- **Disk path**: when memory is tight, preprocessing intermediates are spilled to a temporary workspace on disk (beside the output archive by default as `<archive>.work-tmp`, or `<archive>.grouped-tmp` for grouped bundles). Within the disk path, SPRING2 further adapts:
  - **In-memory MPHF on the disk path**: if the RAM budget is at least about `2 × (reads × 40 bytes)`, the hash-function builder still runs in RAM to avoid temp-disk latency even though other intermediates spill.
  - **External-MPHF mode**: otherwise, if the work directory has sufficient free space (roughly 40 bytes × read count), the builder offloads its sort structures to disk, reducing peak RAM by several GB.
  - **Thread-capping mode**: if disk space is also limited, SPRING2 automatically reduces the encoding thread count so that per-thread buffer overhead stays within the available memory budget.
  - **Early clean-read stream release**: raw clean-read byte streams are freed immediately after the bitset array is decoded during reordering, rather than held live throughout MPHF construction and read reordering, eliminating a multi-GB intermediate peak.
  - **Singleton streaming**: singleton and N-read raw byte buffers are streamed from disk at encode time rather than loaded into RAM before decoding, eliminating a further multi-GB peak for datasets with many singletons.
  - **Aligned-shard streaming**: aligned read shards are streamed from disk per encoder thread rather than loaded into RAM before encoding begins, eliminating a multi-GB shard-buffer peak.
  - **Metadata spill**: per-thread encoder metadata (positions, orientations, read orders, noise) is written incrementally to disk during encoding and merged after the encoding loop, rather than accumulating in RAM until the loop completes.
  - **Stream scatter buffering**: during the "Reordering and compressing streams" stage, scatter records are accumulated in per-block RAM buffers and flushed to scratch files only in large batched appends when the aggregate buffer size exceeds 40 % of the memory budget (default cap 4 GiB), rather than opening, appending, and closing a scratch file per read. When the entire scatter fits under the cap, scratch files are skipped entirely and the buffers are handed directly to the parallel block rebuild.

With `--compression-route auto` (the default), SPRING2 estimates the
uncompressed input size, including gzip inputs, and records an initial input
estimate for preprocessing, reordering, encoding, quality/ID processing, stream
compression, and archive staging. It compares a separate working-memory
estimate for each stage against the memory budget. Before each stage starts,
SPRING2 measures that stage's available input; if it exceeds the initial input
estimate, SPRING2 recalculates the stage's memory requirement and switches that
stage from memory to disk when the revised requirement does not fit. A stage
already assigned to disk is not moved back to memory. The route log reports
the initial per-stage input and memory estimates, and runtime downgrades are
logged when they occur. These estimates select routes; actual heap allocations
are separately admitted by the strict tracked-heap budget.
The estimator predicts archive output size from compressed gzip input sizes
and plain input sizes, with a metadata allowance. This estimate was calibrated
against local assay fixtures and a public DNA benchmark; different data can
produce different compression ratios, so it is not a hard disk-space limit. A
disk-space advisor checks available space on the output filesystem and, when
disk-backed stages are planned, on the workspace filesystem. It warns but does
not stop compression if the estimates suggest that space may be insufficient.
The advisor rechecks after stage input estimates grow or a stage falls back to
disk. Explicit `memory` and `disk` routes bypass memory planning, but still
receive archive/workspace disk-space checks; they continue to select one route
uniformly for all stages.

Internally, preprocessing, reordering, encoding, quality/ID processing, stream
compression, and archive staging each have an independent memory/disk route.
There is no per-stage CLI setting; automatic selection is internal. Disk-backed
preprocessing stores its clean-read inputs, N-read data, generated
archive members, and quality/ID, CB-prefix, poly-A/T-tail, and ATAC-adapter
side streams in the workspace as they are produced. Batch parsing and
side-stream transform/codecs can still use working memory, so these routes are
storage choices rather than hard memory limits.

In practice, passing `--memory 8` on a machine with 8 GB free lets SPRING2 pick the right route automatically. Lower values increase the chance of triggering disk-path routing; very low values also trigger thread capping.

For grouped inputs, the estimate includes all independently stored lanes and
additional memory for member archives. With `--strip o`, it also estimates the
shared permutation, record offsets, and reordered secondary inputs. The
info-level route log includes estimated grouped memory and disk workspace
requirements. These are estimates, not hard limits.

The archive-size estimate uses 70% of compressed gzip input bytes and 50% of
plain input bytes, plus 64 KiB of overhead. Actual archive sizes vary with
read content and the selected storage route, so treat this as a planning
estimate rather than a bound.

#### Advanced routing overrides

Keep the default `auto` planner unless you need an explicit override:

```bash
# Force in-memory intermediates even when the planner would pick disk
spring2 -c --R1 reads.fastq -o reads.sp -r memory

# Force disk-backed intermediates even when RAM looks sufficient
spring2 -c --R1 reads.fastq -o reads.sp --compression-route disk

# Put disk-path workspaces on a RAM-backed filesystem (e.g. /dev/shm)
spring2 -c --R1 reads.fastq -o /data/reads.sp -r disk -w /dev/shm
```

`-w` / `--tmp-dir` selects the parent for disk-path workspaces (`.work-tmp` or
`.grouped-tmp`). Shared-directory workspace names include a hash of the
archive's absolute path so concurrent runs stay isolated. It is ignored with
`-r memory`, which forces the memory route even if the estimate exceeds the
available budget. The final archive is still written to the output filesystem.

### Compression Level

Use `--level 1..9` to change archive compression effort (default `6`). Level also selects read-reordering shift search:

| Level | Illumina-scale reads (≤300 bp) | Longer reads |
| :--- | :--- | :--- |
| 1–5 | Coarse if >100 bp (`step=2`, `maxshift` capped at 50); dense if ≤100 bp | Coarse |
| 6–8 | Dense (`step=1`, `maxshift=readlen/2`) | Coarse |
| 9 | Dense | Dense |

Dense search matches SPRING1-like sensitivity and typically shrinks short Illumina archives; coarse search trades ratio for speed. Effective settings are logged at `--verbose info`.

```bash
spring2 -c --R1 reads.fastq -o reads.sp --level 9
```

Optional environment overrides replace the auto `maxshift` / `shift_step` when set:

```bash
# Force 1 bp search with a 75 bp cap (or 0 to uncap, i.e. readlen/2)
SPRING2_REORDER_SHIFT_STEP=1 SPRING2_MAX_REORDER_SHIFT=75 \
  spring2 -c --R1 reads_1.fastq --R2 reads_2.fastq -o reads.sp --level 1
```

- `SPRING2_REORDER_SHIFT_STEP`: positive integer step; `1` is full 1 bp sensitivity. Invalid or non-positive values keep the auto step.
- `SPRING2_MAX_REORDER_SHIFT`: nonnegative cap; `0` removes the cap. The effective value is always `min(readlen/2, cap)` when the cap is positive. Invalid values keep the auto maxshift.

## Notes and Metadata

Attach a custom note with `--note`:

```bash
spring2 -c --R1 reads.fastq -o reads.sp --note "batch=07 replicate=A"
```

That note is stored in archive metadata and shown by preview mode.

## Container Integrity

Every new `.sp` archive includes an `integrity.meta` member listing the SHA-256 of each packed payload (plus a root hash of that sorted digest list). Grouped bundles hash the outer members the same way; nested lane archives carry their own manifests. Decompress and audit verify these digests automatically.

## Compression-Time Verification

Add `--audit` to verify the archive immediately after compression:

```bash
spring2 -c --R1 reads.fastq --R2 reads_2.fastq -o reads.sp --audit
```

This runs a dry-run verification pass after archive creation (container SHA-256 plus reconstructed record digests).

## Logging

- Default: progress bar plus warnings and errors
- `--verbose` or `--verbose info`: informational logs
- `--verbose debug`: detailed diagnostics

Example:

```bash
spring2 -c --R1 reads.fastq -o reads.sp --verbose debug
```

## See Also

- [Assays and Quality Modes](ASSAYS_AND_QUALITY.md)
- [CLI Reference](CLI_REFERENCE.md)
