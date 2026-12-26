# SPRING2 Quality Modes

This guide explains the higher-level data behaviors that affect how SPRING2 stores and restores reads.

SPRING2 does not detect assays during compression or apply assay-specific compression transforms. Preview can optionally detect an assay from an archive. Assay-specific archives made by SPRING2 1.4.0 and earlier remain readable. Newer assay-specific archive encodings are not supported.

## Quality Modes

Use `--qmod` / `-q` to choose how quality values are stored.

### Lossless

Default mode:

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --qmod lossless
```

This preserves qualities bit-for-bit.

### Illumina 8-level Binning

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --qmod ill_bin
```

Lossy: quality digests are not stored. Decompress/audit still verify sequence (and ids when preserved).

### Binary Thresholding

```bash
spring2 --compress --R1 reads.fastq --output reads.sp --qmod binary 20 30 10
```

This maps qualities to `high` when `>= threshold` and to `low` otherwise. Same integrity rules as Illumina binning: no quality digest; sequence/id checks still apply.

## `--strip` Modes

Use `--strip` / `-s` to intentionally discard archive components:

- `i`: identifiers
- `o`: original order
- `q`: quality scores

Example:

```bash
spring2 --compress --R1 reads.fastq --R2 reads_2.fastq --output reads.sp --strip io
```

Be careful: stripping changes what can be faithfully restored later.

## See Also

- [Compression Guide](COMPRESSION.md)
- [Archive Inspection](ARCHIVE_INSPECTION.md)
