# SPRING2 Archive Upgrade Guide

Use `--upgrade` to convert a supported older SPRING2 or legacy SPRING archive using the current SPRING2 writer. Upgrade reads and verifies the source, recompresses its recoverable records, and verifies the new archive.

**Note:** Upgrading is usually optional: current SPRING2 versions can read supported older archives directly. An upgrade can add integrity checks or save space in some cases; see [Special Cases](#special-cases).

## Upgrade an archive

```bash
spring2 --upgrade --input old.sp --output new.sp
```

The source is left untouched. The output must be a different path and must not already exist. The destination filesystem must support hard links. Do not modify the source while the upgrade is running.

The current writer selects an archive format based on the data; an upgraded archive uses the highest format number appropriate for the data. Use preview to inspect the result:

```bash
spring2 --preview --input new.sp
```

See the [Archive Format Specification](../spec/ARCHIVE_FORMAT.md) for format and compatibility details.

## Preservation and verification

Upgrade checks both archives and compares their recoverable records before publishing the output. Checks that cannot be performed are reported as skipped; a successful upgrade does not mean every historical check was available. See [Archive Inspection](ARCHIVE_INSPECTION.md) for information about verification.

Stripped identifiers, qualities, or original ordering cannot be recovered. Previously binned quality values are retained without binning them again. Available input names, notes, and gzip metadata are carried forward, but gzip bytes need not be identical when restored. Historical assay metadata is not copied. `--strip` and `--qmod` cannot be used with `--upgrade`.

For grouped archives, upgrade fails if lane alignment cannot be established or if the stored lane ordering cannot be represented by the current writer. It does not publish an output in these cases.

## Threads, memory, and temporary space

Use `--threads` and `--memory` as with compression:

```bash
spring2 --upgrade --input old.sp --output new.sp --threads 4 --memory 8
```

Upgrade can require temporary space larger than the source archive. By default, its workspace is beside the output; use `--tmp-dir` to choose a different workspace parent:

```bash
spring2 --upgrade --input old.sp --output new.sp --tmp-dir /scratch
```

Allow free space beside the destination too: the new archive is staged there before publication. For sensitive data on Windows, choose a temporary directory with appropriate access permissions. Forced termination can leave temporary files.

You can also use `--level` and `--compression-route` to control recompression; see the [Compression Guide](COMPRESSION.md). Use `--verbose` or `--verbose debug` for additional logging.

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
