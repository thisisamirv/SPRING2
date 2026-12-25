# SPRING2 Decompression Guide

This guide focuses on restoring `.sp` archives.

## Basic Syntax

```bash
spring2 -d -i <archive.sp> [-o <outputs...>]
```

Decompression uses `--input` / `-i` and does not use `--R1`, `--R2`, `--R3`, `--I1`, or `--I2`.

## Upgrading Archives

Convert a supported older SPRING2 or legacy SPRING archive into a new archive
using the current writer:

```bash
spring2 --upgrade -i old.sp -o new.sp --threads 4 --memory 8
```

Upgrade audits the source, restores its recoverable records, recompresses them,
audits the result, and compares decoded records before publishing. Missing
historical integrity checks are reported as skipped, not verified. Paired and
grouped records are verified together, including when order was stripped.
Legacy grouped archives that cannot be reliably realigned fail without an
output. Upgrade also rejects older grouped archives whose primary order was
stripped while an independent secondary lane retained its order, because the
current grouped writer cannot retain both orders. Stripped identifiers,
qualities, or original ordering cannot be
recovered; already-binned quality values are not binned again. Available input
names, notes, and gzip metadata are carried forward, but regenerated gzip bytes
need not be identical. Historical assay metadata is not copied.

The source is left untouched, and the destination must be distinct and absent.
The output is staged on the destination filesystem and published only after
verification; the filesystem must support hard links. The current writer emits
format 2 or 3 as needed, rather than always producing format 3.

Temporary space can exceed the source archive size: upgrade keeps a source
snapshot, reconstructed data, verification runs, and compression workspaces.
`--tmp-dir` selects the workspace parent; the candidate archive is staged
beside the destination. On Windows, workspace access follows inherited directory
ACLs; choose a protected temporary directory for sensitive data. `--memory`
and `--threads` use compression's budgeting
and thread-capping behavior for recompression. Audit, decoding, verification,
OS/runtime memory, and temporary disk are not hard-limited by that budget.
An interrupted run normally cleans up its workspaces; forced termination may
leave temporary files.

## Basic Examples

Restore a single-end archive:

```bash
spring2 -d -i reads.sp -o restored.fastq
```

Restore a paired-end archive:

```bash
spring2 -d -i reads.sp -o restored_1.fastq restored_2.fastq
```

If you omit `--output`, SPRING2 uses the original input names stored in the archive metadata when possible.

## Paired and Grouped Prefix Naming

Paired-end and grouped archives share the same single-prefix layout.

If you provide one `-o` prefix:

```bash
spring2 -d -i run.sp -o run_out
```

SPRING2 expands that to:

- `run_out.R1`
- `run_out.R2`
- `run_out.R3` when a read-3 lane exists (grouped)
- `run_out.I1` when an index lane exists (grouped)
- `run_out.I2` when a second index lane exists (grouped)

You can still pass explicit full paths for each mate or lane instead of a prefix.

## Gzip Restoration Rules

SPRING2 stores input gzip metadata and uses it during decompression.

Behavior summary:

- If you omit `--output`, SPRING2 prefers the original basenames stored in the archive. When a stream was gzipped, generated names keep or regain a `.gz` suffix so the restored file is gzipped (matching grouped-archive defaults).
- If you give a single paired-end or grouped prefix (`-o out`), SPRING2 expands to `out.R1` / `out.R2` (plus optional grouped `.R3` / `.I1` / `.I2`) and appends `.gz` per stream that was originally gzipped.
- If you explicitly give full output names, a `.gz` suffix controls whether that file is written gzipped; names without `.gz` stay plain.
- Preview mode reports stored gzip and BGZF metadata for each stream.

Examples:

```bash
# Defaults restore original names, including .gz when the inputs were gzipped
spring2 -d -i reads.sp

# Explicit gzipped outputs
spring2 -d -i reads.sp -o restored_1.fastq.gz restored_2.fastq.gz
```

## Force Plain Output

Use `--unzip` / `-u` to force plain-text FASTQ or FASTA output even when the original input was gzipped. Generated default/prefix names also drop `.gz`:

```bash
spring2 -d -u -i reads.sp
spring2 -d -u -i reads.sp -o restored.fastq
```

## Exact Text Restoration

When read order is kept (the default), decompression reproduces the original
uncompressed text byte for byte, including mixed LF and CRLF line endings, any
FASTQ `+` line text, a missing final newline and a single trailing blank line.
Gzipped inputs match after decompression; the gzip bytes themselves may differ.

SPRING2 takes each stream's default line ending and `+` form from the records it
samples at the start of compression, and stores only the lines that differ.
Archives that need this use archive format version 3, which builds without
format 3 support cannot read, including earlier SPRING2 1.5.0 builds. Uniformly
formatted inputs are unaffected.

Exceptions:

- `--strip o` normalizes line endings (CRLF if any line used it), `+` lines and
  the end of the file, and warns about it.
- `--strip i`, `--strip q` and quality binning keep line formatting, but the
  stripped or binned values differ. With `--strip i`, free-form `+` line text is
  not stored.
- The streaming library API returns records without line endings, so it does not
  apply text formatting.

A CRC-32 of the original text is checked when nothing was stripped or binned. A
formatting difference produces a warning on decompression, since record content
is verified separately, and fails `--audit`.

## Integrity Verification

Decompression checks two layers:

1. **Container** — new archives embed `integrity.meta` with a SHA-256 of every tar member payload and a root hash over the sorted digest list. A mismatch aborts before reconstruction. Archives without `integrity.meta` (legacy) warn and skip this check.
2. **Records** — stored CRC32 digests for bit-exact channels: - sequences (when read order is preserved) - identifiers (when ids are preserved) - quality values (when quality is preserved and not `ill_bin` / `binary` binned)

Quality binning is lossy, so quality digests are not stored or checked for `-q ill_bin` / `-q binary` archives; sequence and id checks still run. Archives that strip order skip record digest verification entirely.

If a compared digest mismatches, decompression aborts with an integrity error.
Outputs are staged alongside their destinations and installed only after
successful reconstruction and verification, preserving existing files if either
step fails. Staging requires free space on the output filesystem; existing
output targets must be regular files or symlinks to regular files.

Use `-a` / `--audit` with decompress to run a full in-memory archive audit before any outputs are written:

```bash
spring2 -d -a -i reads.sp -o restored.fastq
```

## Logging

Use the same logging levels available during compression:

```bash
spring2 -d -i reads.sp --verbose info
spring2 -d -i reads.sp --verbose debug
```

## See Also

- [Archive Inspection](ARCHIVE_INSPECTION.md)
- [CLI Reference](CLI_REFERENCE.md)
