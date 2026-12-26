# SPRING2 Usage Guide

## Quick Start

Compress paired-end FASTQ:

```bash
spring2 --compress --R1 sample_1.fastq --R2 sample_2.fastq --output sample.sp
```

Decompress an archive:

```bash
spring2 --decompress --input sample.sp --output restored_1.fastq restored_2.fastq
```

### Preview Options

Inspect archive metadata without extracting:

```bash
spring2 --preview --input sample.sp
# or: spring2 --preview sample.sp
```

Audit an archive without writing decompressed FASTQ to disk:

```bash
spring2 --preview --audit --input sample.sp
```

## Common Workflows

- [Compression Guide](COMPRESSION.md): creating archives from FASTQ or FASTA, grouped lanes, performance tuning, and end-to-end examples.
- [Decompression Guide](DECOMPRESSION.md): restoring archives, choosing output names, gzip restoration rules, grouped outputs, and `--unzip`.
- [Pipelines Guide](PIPELINES.md): use standard input and output in pipelines.
- [Archive Update Guide](UPDATE.md): update archives or convert older supported archives using the current writer.
- [Archive Inspection](ARCHIVE_INSPECTION.md): preview mode, audit mode, stored metadata, and gzip/BGZF reporting.
- [Quality Modes](QUALITY_MODES.md): lossy quality modes and `--strip`.
- [CLI Reference](CLI_REFERENCE.md): complete flag-by-flag option list.

## Input Layouts

SPRING2 supports these main input patterns:

- Single-end FASTQ or FASTA
- Paired-end FASTQ or FASTA with `--R1` and `--R2`
- Grouped archives using optional `--R3`, `--I1`, and `--I2`
- Plain-text and `.gz` inputs

When grouped lanes are present, a single archive can preserve the read pair, read-3 lane, and index lanes together.

## Output Behavior Summary

- Compression writes `.sp` archives.
- Decompression uses the original input filenames when possible if you do not specify `--output`.
- For paired-end or grouped decompression, `-o prefix` expands to `prefix.R1` and `prefix.R2`, plus optional `prefix.R3`, `prefix.I1`, and `prefix.I2` when those lanes are present.

## Logging and Verification

- Default logging uses a concise progress display plus warnings and errors.
- `--verbose` or `--verbose info` prints step-by-step informational logs.
- `--verbose debug` enables detailed troubleshooting diagnostics.
- Standard decompression already verifies stored record digests.
- `--audit` adds a verification pass after compression, runs a full in-memory integrity audit before writing outputs when used with decompress (`-d`), or performs a dry-run integrity audit when used with `--preview`.

## Related Documentation

- [Building Guide](BUILD.md)
- [Documentation Index](../index.md)
