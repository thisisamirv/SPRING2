# SPRING2 Assays and Quality Modes

This guide explains the higher-level data behaviors that affect how SPRING2 stores and restores reads.

## Assay Selection

Use `--assay` / `-y` to choose an assay explicitly:

```bash
spring2 -c --R1 reads.fastq --R2 reads_2.fastq -o reads.sp --assay atac
```

Supported values are:

- `auto`
- `dna`
- `rna`
- `atac`
- `bisulfite`
- `sc-rna`
- `sc-atac`
- `sc-bisulfite`

`auto` is the default. During compression, SPRING2 samples the startup portion of the input and classifies the dataset using assay-specific heuristics and the bundled assay reference.

If the initial sample is inconclusive, auto detection may reread the input and
sample up to 250,000 fragments, increasing startup I/O.

For technical background on the assay reference, see [../assays/ASSAY_REFERENCE.md](../assays/ASSAY_REFERENCE.md).

## Cellular Barcode Length

Use `--cb-len` when **sc-RNA** stores cellular barcodes in the start of R1 instead of a dedicated I1 lane (`sc-bisulfite` does not extract an R1 CB prefix):

```bash
spring2 -c --R1 reads.fastq --R2 reads_2.fastq -o reads.sp --assay sc-rna --cb-len 16
```

Notes:

- Valid range is `1..64`.
- When `--I1` is present, barcode length is inferred from the I1 read length and `--cb-len` is ignored.
- Otherwise, sc-RNA uses a 16-base prefix by default, including for auto-detected assays. Every R1 read must be longer than the selected prefix.

## Assay-Aware Compression Behaviors

SPRING2 enables applicable internal transforms for the selected or detected assay regardless of detection confidence or read-order preservation. These transforms remain reversible for lossless archives, but may increase archive size.

Examples include:

- RNA and scRNA: eligible poly-A/T tails are stripped and stored separately.
  RNA also strips eligible grouped R3/I1/I2 tails; scRNA limits stripping to
  primary reads. Automatic detection treats grouped lanes as single-cell layout
  evidence, so select `--assay rna` explicitly for grouped bulk RNA.
- ATAC and scATAC: eligible terminal adapter read-through is stripped and stored separately.
- scRNA: cellular barcode prefix extraction from R1 when no I1 lane is used.
- grouped scRNA with index lanes: trailing index tokens in IDs can be reconstructed from decoded I1/I2 reads
- bisulfite / sc-bisulfite: C/T or G/A reorder masking and ternary packing use a shared alphabet selected from the sample, including for mixed or weak depletion. Bases outside the alphabet are retained as escapes.

These behaviors are recorded in archive metadata and surfaced by preview mode.

## Quality Modes

Use `--qmod` / `-q` to choose how quality values are stored.

### Lossless

Default mode:

```bash
spring2 -c --R1 reads.fastq -o reads.sp -q lossless
```

This preserves qualities bit-for-bit.

### Illumina 8-level Binning

```bash
spring2 -c --R1 reads.fastq -o reads.sp -q ill_bin
```

Lossy: quality digests are not stored. Decompress/audit still verify sequence (and ids when preserved).

### Binary Thresholding

```bash
spring2 -c --R1 reads.fastq -o reads.sp -q binary 20 30 10
```

This maps qualities to `high` when `>= threshold` and to `low` otherwise. Same integrity rules as Illumina binning: no quality digest; sequence/id checks still apply.

## `--strip` Modes

Use `--strip` / `-s` to intentionally discard archive components:

- `i`: identifiers
- `o`: original order
- `q`: quality scores

Example:

```bash
spring2 -c --R1 reads.fastq --R2 reads_2.fastq -o reads.sp --strip io
```

Be careful: stripping changes what can be faithfully restored later.

## When to Prefer Explicit Assay Selection

Prefer `--assay` over `auto` when:

- you already know the assay and want deterministic behavior
- startup samples are atypical or low quality
- you are benchmarking and want consistent cross-run settings

## See Also

- [End-to-End Examples](EXAMPLES.md)
- [Compression Guide](COMPRESSION.md)
- [Archive Inspection](ARCHIVE_INSPECTION.md)
