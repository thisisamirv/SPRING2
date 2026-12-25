# SPRING2 Archive Inspection

SPRING2 provides a preview mode for inspecting archive metadata without writing reconstructed FASTQ or FASTA files to disk.

## Preview Mode

Use preview mode with exactly one archive input:

```bash
spring2 --preview -i archive.sp
```

Preview mode reports metadata such as:

- archive creator version and format version
- original input names
- custom note
- compression ratio
- read counts and maximum read length
- preservation flags for order, IDs, and quality
- quality mode
- compression level
- gzip or BGZF metadata for original compressed inputs

The text preview shows `legacy` for original SPRING archives. Headerless
SPRING2 pre-release archives use format `0`; current formats are `1`, `2`,
and `3`. For grouped archives, the displayed format belongs to the primary
read member; other members can use different formats. Preview also reports
additional lanes such as `R3`, `I1`, and `I2`.

### Assay detection

Use `--assay` (or `-y`) to report an assay recorded in an archive made with v1.4.0 or
earlier, or detect it when no historical assay is recorded. Ordinary preview
does not display assay information. New archives do not record an assay:

```bash
spring2 --preview --assay archive.sp
spring2 --preview --audit --assay --json archive.sp
```

Detection reconstructs one read block per sampled lane and applies the
historical assay heuristics. The result is an estimate, with confidence and
its source (`recorded` or `detected`), not proof of assay identity. Some
shared archive streams may need to be read or decoded in full; the sample is
not a hard memory or I/O limit. For unordered archives, the sample need not
represent the original input's first reads. Missing IDs or lanes can reduce
classification confidence. No assay-specific compression is performed.

With `--audit`, assay detection and the full archive audit run sequentially;
the audit still checks the entire archive. The JSON result includes an `assay`
object when `--assay` is supplied.

## Audit Mode

Adding `--audit` to preview mode verifies the archive without writing any restored output, instead of printing metadata. It is the quickest way to check archive health after a transfer or in a pipeline:

```bash
spring2 --preview --audit -i archive.sp     # or: spring2 -p -a archive.sp
```

It checks the container `integrity.meta` SHA-256 digests (when present), then reconstructs records in memory and compares them with the CRC32 digests stored in the archive. Grouped archives are checked lane by lane. The result is reported rather than thrown, and the final line is one of:

| Result | Meaning | Exit code |
| --- | --- | --- |
| `VERIFIED` | every verifiable channel matches its stored digest | 0 |
| `SKIPPED` | record checksums are missing for at least one verifiable member, or no channels are verifiable (for example read order was stripped with `-s o`) | 0 |
| `FAILED` | a container or record digest mismatched, or the archive is unreadable | 1 |

Container integrity is reported separately. An exit code of 0 does not imply
`VERIFIED`; pipelines that require verification should check the reported status.
With `--decompress` or `--compress`, `--audit` skips missing record checksums
and still stops with an error if verification fails.

## Machine-Readable Output

Add `--json` (or `-j`) to `--preview` (with or without `--audit`) to get one JSON document on stdout, suitable for `jq` or scripts:

```bash
spring2 --preview --json archive.sp | jq '.reads.total_records'
spring2 --preview --audit --json archive.sp | jq -e '.status == "verified"'
```

Rules that make the output safe to parse:

- stdout holds exactly one JSON document (pretty-printed, UTF-8). Logging (`-v`) is ignored in JSON mode.
- Every document has `schema_version` (`2` for preview, `1` for audit) and `command` (`"preview"` or `"audit"`). Fields are only ever added within a schema version; a change to the meaning or removal of a field bumps `schema_version`.
- Failures produce an object with `"status": "error"` and an `error` message on stdout, the plain message on stderr, and exit code 1. A failed *verification* (`--preview --audit`) produces the normal audit document with `"status": "failed"`.
- Fields that do not apply are `null` rather than omitted, except that `assay` is present only with `--assay`.

### Preview document

```json
{
  "schema_version": 2,
  "command": "preview",
  "tool": {"name": "spring2", "version": "2.0.0"},
  "archive": {"path": "archive.sp", "size_bytes": 446464, "layout": "standard"},
  "format": {
    "archive_format_version": 2,
    "compressor_version": "1.4.0",
    "legacy_spring": false,
    "digests_present": true,
    "digest_length_framed": true
  },
  "note": null,
  "mode": {"paired_end": true, "grouped": false, "fasta": false, "encoder": "short"},
  "reads": {"total_records": 20000, "max_read_length": 94, "clean": [10000, 9997], "non_clean": [0, 3]},
  "preserve": {"order": true, "ids": true, "quality": true},
  "quality": {"mode": "lossless", "binary": null},
  "compression_level": 6,
  "line_endings": {"crlf": false},
  "transforms": {
    "cb_prefix": {"extracted": false, "length": 0},
    "index_id_suffix_reconstructed": false,
    "atac_adapters_stripped": false,
    "poly_at_stripped": false,
    "barcode_sort_legacy": false
  },
  "inputs": [{"role": "R1", "name": "R1.fastq.gz", "alias_of": null, "gzip": {"format": "gzip", "member_count": 1}}],
  "compression": {"archive_bytes": 446464, "original_compressed_bytes": 857594, "ratio": 1.92}
}
```

`inputs[].gzip` is `null` for inputs that were not compressed and also carries the header fields, BGZF block size, sizes and the likely origin shown by the text preview. `layout` is `standard` or `grouped`.
For historical grouped archives, `transforms.poly_at_stripped` is true if any member has stripped RNA tails.
The reported `format` metadata describes the primary read member; grouped members can use different archive-format versions.

### Audit document

```json
{
  "schema_version": 1,
  "command": "audit",
  "archive": {"path": "archive.sp", "layout": "standard"},
  "status": "verified",
  "container": {"integrity": "verified", "detail": "root=…, members=14"},
  "members": [
    {
      "name": "archive.sp",
      "kind": "archive",
      "status": "verified",
      "container_integrity": "verified",
      "paired_end": true,
      "digests_stored": true,
      "channels": {
        "sequence": {"status": "verified", "streams": ["match", "match"]},
        "quality": {"status": "verified", "streams": ["match", "match"]},
        "ids": {"status": "verified", "streams": ["match", "match"]}
      }
    }
  ],
  "error": null
}
```

- `status` is `verified`, `skipped` or `failed`.
- `members` has one entry for a standard archive and one per lane (`reads_group.sp`, `read3_group.sp`, `index_group.sp`) for a grouped archive; `kind` is `archive`, or `aliased_lane` with `alias_of` when R3 duplicates R1/R2.
- A channel `status` is `verified`, `mismatch`, `not_checked` (not stored or not verifiable, with a `reason`) or `unverifiable`; `streams` lists `match`/`mismatch` per read stream.
- A member also has `status: "failed"` when its original text formatting could not be reproduced (see [Exact Text Restoration](DECOMPRESSION.md#exact-text-restoration)). The preview field `line_endings.crlf` reports the default line ending; individual lines may differ.
- `container.integrity` is `verified`, `absent` (no `integrity.meta`, older archives) or `mismatch`; `container` is `null` only when the archive could not be read far enough to check it.

## Archive Format

The on-disk format is specified in the [Archive Format Specification](../spec/ARCHIVE_FORMAT.md).

## What Metadata Can Indicate

For historical archives, preview output may also show assay-aware transforms
that were applied during compression, including:

- extracted cellular barcode prefixes
- grouped sc-RNA index ID reconstruction
- ATAC adapter stripping

These are restoration-aware transforms: the archive stores enough information to reconstruct original records for lossless archives.

## Gzip and BGZF Reporting

When the original input stream was gzipped, preview can display details like:

- gzip header information
- original embedded filename
- member count
- compressed and uncompressed sizes
- BGZF detection and block size

This is especially useful when validating archives created from pipeline tools that emit BGZF-style gzip members.

## Notes

Archive notes added with `--note` are shown in preview output. This is a good place to record batch IDs, sample provenance, or workflow labels.

## Archive Format Caveat

`.sp` archives are technically tar containers with compressed internal members, but they should be inspected with SPRING2 rather than generic tar tooling when you care about semantic metadata and integrity reporting.

## See Also

- [Decompression Guide](DECOMPRESSION.md)
- [CLI Reference](CLI_REFERENCE.md)
