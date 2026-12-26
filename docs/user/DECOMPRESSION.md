# SPRING2 Decompression Guide

Use SPRING2 to restore FASTQ or FASTA files from a `.sp` archive.

## Basic usage

Restore a single-end archive to a named file:

```bash
spring2 --decompress --input reads.sp --output restored.fastq
```

For paired-end reads, provide both output paths:

```bash
spring2 --decompress --input reads.sp --output restored_1.fastq restored_2.fastq
```

You can omit `--output` to use the original input names stored in the archive, when available:

```bash
spring2 --decompress --input reads.sp
```

For a single-end archive, `--input -` reads from stdin and `--output -` writes
plain text to stdout:

```bash
spring2 --decompress --input reads.sp --output - | downstream-tool
```

Stdin requires an explicit output, and paired/grouped archives cannot be
restored to stdout. Streams are staged on disk; see
[Pipelines](PIPELINES.md) for details.

## Paired and grouped outputs

For paired or grouped archives, a single output name is treated as a prefix:

```bash
spring2 --decompress --input run.sp --output run_out
```

This produces `run_out.R1` and `run_out.R2`, plus `run_out.R3`, `run_out.I1`, and `run_out.I2` when those lanes exist. Alternatively, provide an explicit output path for each lane.

## Gzip output

When using default names or a paired/grouped prefix, SPRING2 restores each originally gzipped stream as gzip and adds `.gz` to its generated name. With explicit output paths, a `.gz` suffix selects gzip output; other names produce plain text.

To force plain-text output, use `--unzip`:

```bash
spring2 --decompress --input reads.sp --unzip
```

Generated names then omit `.gz`. Explicit output names are not renamed, even if they end in `.gz`.

## Exact text restoration

When read order and all fields are preserved, SPRING2 restores the original uncompressed text byte for byte. For gzipped inputs, the restored gzip file may differ in bytes, but its decompressed text matches the original.

If the archive was created with `--strip o`, original read order cannot be recovered and text formatting may be normalized. Stripped identifiers or qualities and binned quality values cannot be recovered either. When identifiers were stripped, free-form FASTQ `+` line text is not retained.

## Integrity verification

SPRING2 checks available integrity information during decompression and stops if a record or archive integrity check fails. Older archives or archives with stripped or binned data may lack some checks. A text-formatting mismatch produces a warning during ordinary decompression.

Add `--audit` to run a full in-memory audit before writing restored files:

```bash
spring2 --decompress --input reads.sp --output restored.fastq --audit
```

The audit can take significant time and memory, and unavailable checks are skipped. A text-formatting mismatch fails the audit. See [Archive Inspection](ARCHIVE_INSPECTION.md) for audit results and limitations. Restored outputs are staged on their destination filesystem, so allow enough free space there. Existing files are preserved if reconstruction or verification fails.

## Upgrading archives

To convert a supported older archive using the current writer, see the [Archive Update Guide](UPDATE.md).

## Logging

Use `--verbose` for additional information or `--verbose debug` for diagnostics.

## See also

- [Archive Inspection](ARCHIVE_INSPECTION.md)
- [CLI Reference](CLI_REFERENCE.md)
