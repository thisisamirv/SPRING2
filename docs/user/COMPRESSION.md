# SPRING2 Compression Guide

SPRING2 creates `.sp` archives from single-end or paired-end FASTQ or FASTA inputs. Plain and gzipped files are supported.

## Basic usage

Compress one input:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp
```

For paired-end reads, provide both mates:

```bash
spring2 --compress --R1 reads_1.fastq.gz --R2 reads_2.fastq.gz --output reads.sp
spring2 --preview --input reads.sp
spring2 --decompress --input reads.sp --output restored_1.fastq.gz restored_2.fastq.gz
```

Paired inputs must both be FASTQ or both be FASTA. If `--output` is omitted, SPRING2 derives an archive name from the first input.

For stdin, use `--R1 -` (or `-` for one other lane) and specify an output:

```bash
gzip -dc reads.fastq.gz | spring2 --compress --R1 - --output reads.sp
```

Input may also be gzip-compressed. Use `--output -` to write the archive to stdout. Streams are staged on disk rather than processed in real time; see [Pipelines](PIPELINES.md) for limits and temporary space.

For FASTA, use the same commands with FASTA inputs and output names:

```bash
spring2 --compress --R1 contigs.fasta --output contigs.sp
spring2 --preview --input contigs.sp
spring2 --decompress --input contigs.sp --output contigs_restored.fasta
```

## Grouped lanes

Use `--R3`, `--I1`, and `--I2` to include additional lanes in the same archive:

```bash
spring2 --compress --R1 R1.fastq.gz --R2 R2.fastq.gz \
  --R3 R3.fastq.gz --I1 I1.fastq.gz --I2 I2.fastq.gz --output run.sp
spring2 --preview --input run.sp
spring2 --decompress --input run.sp --output run_restored
```

`--R3` and `--I1` require `--R2`; `--I2` requires `--I1`. The decompression command restores all lanes with names such as `run_restored.R1.gz` and `run_restored.I2.gz`. See the [Decompression Guide](DECOMPRESSION.md) for output naming.

## What to preserve

By default, SPRING2 preserves read order, identifiers, and quality scores. `--strip` can discard any of these to reduce archive size:

- `--strip i`: identifiers
- `--strip o`: original read order
- `--strip q`: quality scores

Combine letters, for example `--strip io`. Discarded information cannot be recovered. For grouped inputs, current archives keep the lanes aligned when order is stripped, but cannot restore their original order.

Quality scores are stored losslessly by default. Optional quality binning is lossy; see [Quality Modes](QUALITY_MODES.md) before using it.

## Performance and resources

### Threads

Use `--threads` to set the worker count from 1 to 512:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --threads 8
```

By default, SPRING2 chooses a count based on the machine, up to 16. It may use fewer workers when memory is limited. Archive bytes can vary between runs using multiple threads even when the restored records are the same.

### Memory and temporary space

Use `--memory` to set a budget in GB (1 GB = 1024³ bytes):

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --memory 8
```

The budget limits tracked heap allocations and estimated thread-stack reservations. It is **not a hard limit on total process memory or temporary disk space**. SPRING2 may reduce the worker count or use disk-backed intermediates to fit the budget; compression fails if required tracked allocations still cannot fit.

The default, `--memory 0`, uses detected available memory as headroom and fails if it cannot be detected. Detection considers supported host and scheduler limits, but can miss limits or other processes' memory use. For a known job limit, set an explicit budget with room for memory outside the tracked budget.

Temporary space can be substantial and is not capped by `--memory`. By default, disk-backed workspaces are beside the output archive. To use another directory:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp \
  --compression-route disk --tmp-dir /scratch
```

For multi-chunk disk-backed reordering, SPRING2 first groups similar clean reads in temporary disk partitions, then makes an additional bounded pass over spilled singleton reads to find matches between chunks. This can improve compression but requires extra processing time and temporary space. The partitions store the packed clean reads and a four-byte original-read ID per read; the active reorder chunk also keeps those IDs in memory.

Leave `--compression-route` at its default, `auto`, unless you need to force `memory` or `disk`. A forced route still uses the memory budget. With the memory route, `--tmp-dir` is used only if a pipeline workspace is needed; the final archive is written to the requested output location. Ensure both the output and workspace filesystems have enough free space.

### Compression level

Use `--level` from 1 to 9 to adjust compression effort; the default is 6. Higher levels may take longer and produce a smaller archive:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --level 9
```

## Notes and verification

Add a note to make an archive easier to identify:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --note "batch=07"
```

The note appears in preview output. Add `--audit` to check the archive after compression:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --audit
spring2 --preview --audit --input reads.sp
```

The second command checks the archive again without restoring output files, for example after transfer. Audits take additional time and skip checks that cannot be performed, such as record checks when order was stripped. See [Archive Inspection](ARCHIVE_INSPECTION.md) for audit results and limitations.

Use `--verbose` for additional progress information or `--verbose debug` for diagnostics.

## See also

- [Decompression Guide](DECOMPRESSION.md)
- [Quality Modes](QUALITY_MODES.md)
- [CLI Reference](CLI_REFERENCE.md)
