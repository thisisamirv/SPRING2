# SPRING2 Archive Update Guide

Use `--update` to change an archive's note or compression settings. Add `--format` to convert a supported older SPRING2 or legacy SPRING archive using the current writer.

**Note:** Upgrading is usually optional: current SPRING2 versions can read supported older archives directly. An upgrade can add integrity checks or save space in some cases; see [Special Cases](#special-cases).

## Update an archive

```bash
spring2 --update --format --input old.sp --output new.sp
```

Omit `--output`, or specify the input path, to update in place. SPRING2 snapshots the input and stages the candidate before replacing it; if publication fails, it restores the original when possible and reports the retained backup if restoration fails. A different output path must not already exist, including a separate hard link to the input. The destination filesystem must support hard links. Do not modify the source while an update is running.

The current writer selects an archive format based on the data; an upgraded archive uses the highest format number appropriate for the data. Use preview to inspect the result:

```bash
spring2 --preview --input new.sp
```

See the [Archive Format Specification](../dev/ARCHIVE_MAINTENANCE.md) for format and compatibility details.

Settings that are already in effect do not count as changes and will not trigger an actual update.

Use `--accession-number` (or `-an`) to add SRR, ERR, or DRR accessions found in up to 1,000 sampled read pairs or records per archive member. The scan requires preserved IDs and may miss accessions outside the sample. Existing accessions are retained.

## Preservation and verification

Recompression compares recoverable records, including requested quality transformations, before publishing. Pass `--audit` for full source and output audits; unavailable checks are reported as skipped. Metadata-only updates also verify existing container integrity before changing a manifest. See [Archive Inspection](ARCHIVE_INSPECTION.md) for information about verification.

Stripped identifiers, qualities, or original ordering cannot be recovered. Previously binned quality values are retained unless a different quality mode is requested; `--qmod lossless` cannot restore them. Available input names, notes, and gzip metadata are carried forward unless changed, but gzip bytes need not be identical when restored. Historical assay metadata is not copied during recompression.

Without `--format`, `--note` updates metadata without recompression and preserves the archive format. Original SPRING archives have no note field and require `--format` to add one. Changed compression settings recompress current-version archives without changing their format; older archives require `--format` for recompression. An unchanged setting does not trigger recompression.

For grouped archives, upgrade fails if lane alignment cannot be established or if the stored lane ordering cannot be represented by the current writer. It does not publish an output in these cases.

## Threads, memory, and temporary space

Use `--threads` and `--memory` as with compression:

```bash
spring2 --update --format --input old.sp --output new.sp --threads 4 --memory 8
```

Upgrade can require temporary space larger than the source archive. By default, its workspace is beside the output; use `--tmp-dir` to choose a different workspace parent:

```bash
spring2 --update --format --input old.sp --output new.sp --tmp-dir /scratch
```

Allow free space beside the destination too: the new archive is staged there before publication. For sensitive data on Windows, choose a temporary directory with appropriate access permissions. Forced termination can leave temporary files.

You can use `--level`, `--strip`, `--qmod`, and `--compression-route` as with compression; see the [Compression Guide](COMPRESSION.md). Use `--verbose` or `--verbose debug` for additional logging. `--update --audit` without other changes audits the input without replacing it.

## Special Cases

### Legacy SPRING archives

Consider upgrading supported original SPRING archives to a current SPRING2 archive. This adds current archive integrity checks and lets you use the current writer's compression improvements. Space savings are not guaranteed.

### Archives without integrity checks

Many older archives, including known SPRING2 1.0.0–1.3.6 archives and original SPRING archives, lack the newer container integrity checks. Upgrading adds checks that can help detect future corruption.

### Older grouped archives with stripped order

Grouped archives with an index lane or an independently stored read-3 lane created by **SPRING2 1.4.0 or earlier**, can contain independently reordered lanes when order was stripped (`--strip o`).

When decompressing these archives, SPRING2 attempts to realign the lanes using preserved, matching, unique read IDs. If it cannot match the lanes, it warns and restores them without realigning them. Original sequencing order cannot be recovered if it was stripped. Recovery can require temporary disk space exceeding the uncompressed output size.

Upgrading is recommended when alignment can be established: the upgraded archive keeps the lanes aligned. Unlike ordinary decompression, upgrade fails without publishing an archive if it cannot establish alignment.

### Older short-read archives

Archives created by **SPRING2 1.3.4 through 1.4.0** using the short-read encoder with reads longer than 100 bp are good candidates for an upgrade. These versions used a coarser search that can produce larger archives. The current default compression level uses a denser search for reads up to 300 bp.

Use preview to check the archive version and maximum read length. For grouped archives, these describe the primary reads. Savings depend on the data and settings and are not guaranteed.

### Older deterministic short-read archives

Short-read archives created by **SPRING2 1.3.4–1.3.6** and multiple threads may be larger because of a later-fixed reordering issue. The affected path was not used for every dataset, and savings from upgrading are not guaranteed.

## See also

- [Decompression Guide](DECOMPRESSION.md)
- [CLI Reference](CLI_REFERENCE.md)
