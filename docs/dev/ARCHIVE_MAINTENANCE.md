# SPRING2 archive format and maintenance

**Status:** normative for the container, the side-car manifests, `cp.bin`, the digest scheme and the versioning rules. Informative for payload member internals (see [Payload members](#10-payload-members-informative)).

SPRING2 2.0 writes only generic archives. Assay-specific decoding is supported only for archives created by SPRING2 1.4.0 and earlier. Post-1.4.0 deprecated assay-specific encodings are not supported.

The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119.

## Start here: which format is this?

Run `spring2 --preview --input archive.sp` and look for **Archive Format**. The value is the version of the primary read archive's `cp.bin`, not the SPRING2 release number.

| Preview | First app version | Main difference |
| --- | --- | --- |
| `legacy` | Original SPRING (before SPRING2) | Not SPRING2 format 0. Read by the legacy decoder; its binary layout is outside this specification. |
| `0` | SPRING2 1.0.0-rc.1 (earliest supported pre-release) | Headerless core followed by optional, unlength-prefixed trailer groups. Missing fields use historical defaults. |
| `1` | SPRING2 1.0.0-rc.2 | Adds the magic and version header to the core; retains the format 0 trailer rules. |
| `2` | SPRING2 1.4.0 | Replaces the optional-group trailer with a length-prefixed trailer and explicit digest-presence flag. The trailer is parsed strictly. |
| `3` | SPRING2 2.0.0 | Uses the same `cp.bin` layout as format 2 and supports text-format exceptions and a positional member directory. |

SPRING2 2.0 writes **indexed format 3** for new archives, including each stored member of a grouped bundle. Formats 2 and 3 do not imply an assay-specific encoding; new archives do not record an assay or enable those historical transforms. Format 3 alone does not guarantee byte-for-byte restoration: stripping and quality binning can still discard information. See [Exact Text Restoration](../user/DECOMPRESSION.md#exact-text-restoration).

Archives from releases 1.0.0–1.3.6 have been observed using format 1, and archives from release 1.4.0 using format 2. Do not infer the format solely from the creator version. Format 0 predates the header. See [versioning and compatibility](#9-versioning-and-compatibility) for the decoder's separate creator-version restrictions, including the rejection of post-1.4.0 assay-specific encodings.

### Three versions, three different purposes

| Version | Stored in | Determines |
| --- | --- | --- |
| Archive format | `cp.bin` header, or headerless format 0 | How to parse metadata and which format-specific members are supported. |
| Creator version | `compressor_version` in `cp.bin` | Which payload decoder policies apply; it is not the archive-format version. |
| Side-car version | `integrity.meta`, `bundle.meta`, or `range_index.meta` | How to interpret that member, independently of the `cp.bin` version. |

The presence of an integrity manifest, a grouped bundle, or record digests must be checked separately; do not infer it solely from the format number. Unknown archive-format or side-car versions are rejected.

### Find the details

- **Inspect the container:** [container and layouts](#3-container) and [standard members](#4-standard-archive-members).
- **Check integrity:** [container SHA-256 manifest](#5-integritymeta) and [decoded-record CRCs](#8-record-digests).
- **Read metadata:** [version detection and `cp.bin` fields](#7-cpbin), including the [format 2/3 trailer](#73-trailer-format-versions-2-and-3) and [format 0/1 trailer](#74-trailer-format-versions-0-and-1).
- **Understand nested archives:** [grouped bundles](#6-grouped-bundles-and-bundlemeta).
- **Check compatibility:** [versioning and compatibility](#9-versioning-and-compatibility).

## 1. Scope and non-goals

This document defines what a reader needs to open a SPRING2 archive, enumerate its members, check its integrity and read its parameter block. It does **not** define the entropy-coded payload bytes (sequence, quality and identifier streams): those are an implementation detail that may change between creator versions. An independent reader can inspect metadata and check the container integrity defined here, but reconstructing reads and checking decoded-record digests require a compatible decoder.

Anything not stated here is **implementation-defined** and MUST NOT be relied upon, including member order beyond §3.3, padding bytes, tar timestamps and ownership (currently always zero), and which optional members happen to be empty.

## 2. Conventions

- Integers in `cp.bin` are fixed-width and **little-endian**.
- `string` is a `uint32` length followed by that many bytes (UTF-8 by convention, not validated). A length above 16 MiB (16 777 216) is invalid.
- `bool` is one byte; `0` is false and any other value is true. Writers emit `0` or `1`.
- Side-car manifests (`integrity.meta`, `bundle.meta`) are ASCII/UTF-8 text with `\n` line endings.

## 3. Container

### 3.1 Outer format

An archive (extension `.sp` by convention) is a **plain, uncompressed POSIX tar** stream. There is no outer magic number and no outer compression: a stream starting with a gzip or XZ signature, or the bytes `28 B5 2F FD`, MUST be rejected. The `CSP2` magic described in §7 is inside `cp.bin`, not at the start of the tar file.

Writers produce:

- 512-byte ustar headers, regular files only (typeflag `0`), mode `0644`; uid, gid and mtime are zero;
- a pax extended header (typeflag `x`) with a `path` record for names that do not fit the 100-byte name field and a `size` record for payloads that do not fit the octal size field;
- each payload zero-padded to a multiple of 512 bytes;
- two 512-byte zero blocks as the end-of-archive marker.

Readers MUST:

- verify the header checksum and reject malformed octal fields;
- honor pax `x`/`g` and GNU `L` long-name records, with the pax `path` and `size` records overriding the header fields;
- accept regular files (typeflag `0` or NUL) and ignore directory entries (typeflag `5`);
- strip any number of leading `./` from member names (original SPRING archives use `./cp.bin`);
- reject member names that are empty or absolute, or that escape the extraction directory when extracted;
- stop at the first all-zero header block.

### 3.2 Layouts

| Layout | Identified by | Contents |
| --- | --- | --- |
| **Standard** | has `cp.bin`, no `bundle.meta` | one read set (single-end or paired-end) |
| **Grouped bundle** | has `bundle.meta` | up to five FASTQ streams (R1, R2, R3, I1, I2) held as nested standard archives |

A grouped bundle is an outer tar whose members are complete inner `.sp` tars (§6) plus `bundle.meta` and, when present, `integrity.meta`. Inner archives are standard archives with their own `cp.bin` and may have their own `integrity.meta`; they are not nested further. For example:

```text
standard .sp (tar)                 grouped .sp (outer tar)
  cp.bin                            bundle.meta
  payload members                   reads_group.sp (standard tar: R1, optional R2)
  integrity.meta, if present        read3_group.sp, if stored separately
                                    index_group.sp, if present (I1, optional I2)
                                    integrity.meta, if present
```

The member names above are writer conventions, not a requirement to look up grouped members by those particular names; use `bundle.meta`.

### 3.3 Member order

Standard-archive writers emit `cp.bin` first and `integrity.meta` last, with the payload members between them. Readers MUST NOT depend on any other order and MUST locate members by name.

## 4. Standard archive members

`<s>` is the stream number (`1` = R1, `2` = R2) and `<N>` a zero-based block index. Payload members MAY be empty; an empty member is not by itself an error.

| Member | Presence | Role |
| --- | --- | --- |
| `cp.bin` | always | parameter block (§7) |
| `integrity.meta` | written by creators 1.4.0 and later; absent from known 1.0.0–1.3.6 archives | integrity manifest (§5) |
| `range_index.meta` | indexed format 3 | positional directory of the other payload members (§4.1) |
| `id_<s>.<N>` | short reads unless identifiers are stripped (`-s i`); `id_2.*` is omitted when the paired identifiers match | identifier stream |
| `quality_<s>.<N>` | short reads unless quality is stripped (`-s q`) | quality stream |
| `read_*.bsc`, `read_seq.bin.bsc` | short reads | sequence and layout streams |
| `fasta_layout_<s>.<N>` | FASTA input | record-layout stream (32-bit segment counts in format 3) |
| `format_<s>.bsc` | format 3, only for streams needing text-format exceptions | original text formatting needed for exact restoration |
| `sra_accessions.txt` | when SRR, ERR, or DRR accessions were found in input headers | header-derived SRR/ERR/DRR run accessions |
| `id_1.<N>.bsc`, `quality_1.<N>`, `read_1.<N>.bsc`, `readlength_1.<N>.bsc` | long-read mode (`long_flag`) | long-read streams |
| `cb_prefix.dna.bsc`, `cb_prefix.qual.bsc`, `tail_<stream>.bin`, `atac_adapter_<stream>.bsc` | historical assay-specific archives through SPRING2 1.4.0 | side streams for stripped barcode prefixes, tails and adapters |

Rules:

1. The inventory is **data-dependent**: it varies with read type, pairing, `--strip` options and input size. When `integrity.meta` is present it is the authoritative list of what a particular archive contains.
2. A reader that only inspects or verifies an archive MUST NOT require any payload member other than `cp.bin`.
3. Unknown members are not an error for verification; they are covered by the integrity manifest like any other member.

The optional `sra_accessions.txt` is UTF-8/ASCII text. Its first line is `version=SPRING2_SRA_V1`, followed by one or more distinct `accession=SRR<digits>`, `accession=ERR<digits>`, or `accession=DRR<digits>` lines, each terminated by `\n`. Writers sort the accessions lexicographically. The values come from read headers, not an external lookup. For grouped archives, each inner archive records its own accessions; preview reports their union.

### 4.1 Positional directory

`range_index.meta` is ASCII/UTF-8 text with `\n` line endings. Its first line is `version=SPRING2_RANGE_INDEX_V1`. Each following line is `<path><TAB><payload offset><TAB><payload size>`, where the two numbers are unsigned decimal bytes without leading zeros (except `0`). Offsets are measured from the beginning of the standard archive tar, including when that tar is nested in a grouped bundle. Entries are in tar order and cover every regular member except the directory itself and `integrity.meta`; paths are normalized, unique, and cannot contain tabs or newlines. Offsets point past any pax headers to the actual payload and are 512-byte aligned. Entries MUST NOT overflow or overlap.

The directory is written before `integrity.meta` and is covered by that manifest. Readers using it MUST check its version, syntax, member names, sizes and offsets against the archive before trusting it. A directory only locates member payloads: it is not an ID index and does not guarantee that shared streams can be decoded independently. Archive updates that change member positions MUST regenerate the directory and integrity manifest. Existing unindexed archives remain valid for sequential access.

## 5. `integrity.meta`

Text manifest binding every other member to a SHA-256 digest. It checks the stored tar-member payload bytes without decoding reads; the separate CRC-32 values in `cp.bin` check eligible decoded records (§8).

```text
version=SPRING2_INTEGRITY_V1
root=<64 lowercase hex>
member=<path><TAB><64 lowercase hex>
member=<path><TAB><64 lowercase hex>
...
```

- Line 1 is exactly `version=SPRING2_INTEGRITY_V1`; any other version MUST be rejected (fail closed).
- `member` lines are sorted by byte-wise path order and contain one TAB. Each digest is the SHA-256 of that member's payload bytes (without tar padding).
- `integrity.meta` never lists itself. Duplicate paths MUST be rejected.
- `root` is the SHA-256 of the concatenation, over member lines in sorted order, of `<path>\n<hex digest>\n`.

A reader verifying integrity MUST fail if the version is unknown, the root does not match, a listed member is missing or its digest differs, or the archive holds a member (other than `integrity.meta`) that is not listed.

If `integrity.meta` is absent the archive is **unverified**, not invalid: readers SHOULD warn and continue. In a grouped bundle the outer manifest covers the inner archives as opaque members, and each inner archive is additionally verified through its own manifest when present.

## 6. Grouped bundles and `bundle.meta`

`bundle.meta` is `key=value` text, one pair per line. Readers trim whitespace around keys and values, ignore lines without `=`, and let the last occurrence of a repeated key win. Required keys are `version`, `read_archive` and `r1_name`; `version` MUST equal `SPRING2_BUNDLE_V1` or the bundle MUST be rejected.

| Key | Meaning |
| --- | --- |
| `version` | `SPRING2_BUNDLE_V1` |
| `read_archive` | member holding R1 (and R2 when paired) |
| `has_r3`, `read3_archive` | whether R3 is stored, and the member holding it |
| `read3_alias_source` | `R1` or `R2` when R3 is identical to that stream and therefore not stored; `read3_alias_digests`, `read3_alias_sequence_crc`, `read3_alias_quality_crc`, `read3_alias_id_crc` carry its digests |
| `has_index`, `index_archive`, `has_i2` | whether index reads I1 (and optionally I2) are stored, and the member holding them |
| `r1_name`, `r2_name`, `r3_name`, `i1_name`, `i2_name` | original input file names (informational) |

Boolean keys are true only when the value is exactly `1`; writers emit `0` or `1` and empty values for unused keys. The alias CRC values are unsigned 32-bit decimal integers, and when any of them is present all three MUST be. Every member referenced by a key MUST exist in the outer tar. Writers use the names `reads_group.sp`, `read3_group.sp` and `index_group.sp`, but readers MUST take names from `bundle.meta`. A bundle is invalid if:

- `has_r3` is set but `r3_name` is empty, or neither `read3_archive` nor `read3_alias_source` is given, or both are;
- `read3_alias_source` is neither empty, `R1` nor `R2`, or alias CRCs are given without an alias source;
- `has_i2` is set without `has_index`, `has_index` is set without `index_archive` and `i1_name`, or `has_i2` is set without `i2_name`.

## 7. `cp.bin`

`cp.bin` is a binary parameter block: a **core** whose layout is fixed for all versions, then a version-dependent **trailer**. Formats 1–3 also have an 8-byte header. The original SPRING legacy block is unrelated.

```text
SPRING2 format 0:     [core] [optional groups, no length prefix]
SPRING2 format 1:     [CSP2 + version 1] [core] [optional groups, no length prefix]
SPRING2 formats 2/3:  [CSP2 + version]   [core] [trailer length] [trailer]
```

Format 3 uses the same `cp.bin` field layout, but permits `format_<s>.bsc` text-format exception members and uses 32-bit FASTA layout segment counts (§10).

### 7.1 Header and version detection

```text
offset 0  uint32  magic           0x32505343 (bytes 43 53 50 32, "CSP2")
offset 4  uint32  format_version  1, 2 or 3
```

If the first four bytes are not the magic the block is **format version 0** (headerless) and the core starts at offset 0. A `format_version` greater than 3 MUST be rejected.

Version 3 has the version 2 metadata layout. SPRING2 2.0 emits it for order-preserving FASTA and when an input stream needs `format_<s>.bsc` members to reproduce its original text byte for byte (§10). Readers that do not support version 3 must reject these archives, even if they understand the version 2 `cp.bin` fields.

Original SPRING (pre-SPRING2) archives have a fixed 64-byte `cp.bin` of an unrelated layout. They are a separate legacy family outside this specification; SPRING2 recognizes them from their members or fixed-size parameter block and routes them to a legacy decoder. Check for this legacy family before interpreting a headerless SPRING2 block; `legacy` and format 0 are distinct.

### 7.2 Core (all versions)

Fields appear in this order with no padding:

| # | Field | Type | Notes |
| --- | --- | --- | --- |
| 1 | `paired_end` | bool | |
| 2 | `preserve_order` | bool | false when `-s o` |
| 3 | `preserve_quality` | bool | false when `-s q` |
| 4 | `preserve_id` | bool | false when `-s i` |
| 5 | `long_flag` | bool | long-read encoder |
| 6 | reserved | bool | write 0, ignore on read |
| 7 | `ill_bin` | bool | Illumina 8-level quality binning |
| 8 | `bin_thr` | bool | 2-level threshold quality binning |
| 9 | reserved | 8 bytes | write 0, ignore on read |
| 10 | `bin_thr_thr`, `bin_thr_high`, `bin_thr_low` | 3 × uint32 | |
| 11 | `num_reads` | uint32 | |
| 12 | `num_reads_clean[0]`, `[1]` | 2 × uint32 | |
| 13 | `max_readlen` | uint32 | |
| 14 | `paired_id_code` | uint8 | |
| 15 | `paired_id_match` | bool | |
| 16 | `num_reads_per_block`, `num_reads_per_block_long`, `num_thr`, `compression_level` | 4 × int32 | |
| 17 | `file_len_seq_thr` | 1024 × uint64 | |
| 18 | `file_len_id_thr` | 1024 × uint64 | |
| 19 | `use_crlf` | bool | |
| 20 | `input_filename_1`, `input_filename_2`, `note` | 3 × string | original names and user note |
| 21 | `fasta_mode` | bool | |
| 22 | gzip provenance | see below | |

Gzip provenance is stored **column-wise across the two streams** (R1 then R2 for each field): `was_gzipped` (bool ×2), `flg` (uint8 ×2), `mtime` (uint32 ×2), `xfl` (uint8 ×2), `os` (uint8 ×2), `name` (string ×2), `is_bgzf` (bool ×2), `bgzf_block_size` (uint16 ×2), `uncompressed_size` (uint64 ×2), `compressed_size` (uint64 ×2), `member_count` (uint32 ×2).

### 7.3 Trailer, format versions 2 and 3

```text
uint32  trailer_len     at most 16 MiB; MUST equal the number of bytes that follow
bytes   trailer         exactly trailer_len bytes; nothing may follow it
```

The trailer holds, in order:

| Field | Type | Notes |
| --- | --- | --- |
| `digests_present` | bool | |
| digest block | 6 × uint32 | only if `digests_present`: CRC-32 of sequence, quality, id for stream 1, then for stream 2 |
| `assay` | string | historical assay such as `dna`, `bisulfite`, or `sc-rna`; empty in new archives |
| `assay_confidence` | string | historical free text; empty in new archives |
| `compressor_version` | string | creator version, §9 |
| `barcode_sort` | bool | legacy |
| `cb_len` | uint32 | |
| `bisulfite_ternary` | bool | |
| `depleted_base[0]` | char | |
| `poly_at_stripped` | bool | |
| `cb_prefix_stripped` | bool | |
| `cb_prefix_len` | uint32 | |
| `quality_header_has_id` | bool | |
| `atac_adapter_stripped` | bool | |
| `index_id_suffix_reconstructed` | bool | |
| `use_crlf_by_stream` | 2 × bool | |
| `quality_header_has_id_by_stream` | 2 × bool | |
| `digest_length_framed` | bool | selects the CRC scheme, §8 |
| `depleted_base[1]` | char | optional; absent means equal to `depleted_base[0]` |
| `bisulfite_ternary_escape_base` | char | optional; `C` or `G`; absent means `C` |

Assay-related fields are retained for compatibility. SPRING2 2.0 writes empty assay strings and does not enable the historical assay-specific transform flags.

The two optional fields appear in that order and only as a suffix: a trailer MAY end after `digest_length_framed` or after `depleted_base[1]`. Any other trailing bytes, or an escape base other than `C` or `G`, make the archive invalid. Current writers set `digests_present` to true.

### 7.4 Trailer, format versions 0 and 1

The trailer is a sequence of optional groups with **no length prefix**: each group is present only if bytes remain after the previous one. A reader MUST stop successfully at the end of the data after any complete group and apply the defaults in §7.5 to absent groups. The groups, in order:

1. digest block (6 × uint32; if bytes remain but fewer than 24, the archive is truncated); its presence sets `digests_present`
2. `assay` (string)
3. `assay_confidence` (string)
4. `compressor_version` (string)
5. `barcode_sort` (bool) and `cb_len` (uint32)
6. `bisulfite_ternary` (bool)
7. `depleted_base` (char; applies to both streams)
8. `poly_at_stripped` (bool)
9. `cb_prefix_stripped` (bool) and `cb_prefix_len` (uint32)
10. `quality_header_has_id` (bool)
11. `atac_adapter_stripped` (bool)
12. `index_id_suffix_reconstructed` (bool)
13. `use_crlf_by_stream` (2 × bool) and `quality_header_has_id_by_stream` (2 × bool)
14. `digest_length_framed` (bool)

Bytes after group 14 are ignored. If group 13 is absent, the per-stream values default to the scalar `use_crlf` and `quality_header_has_id` for stream 1 and, for paired-end archives only, for stream 2.

### 7.5 Defaults for absent fields

| Field | Default |
| --- | --- |
| `assay` | `auto` |
| `assay_confidence` | `N/A` |
| `compressor_version` | `1.0.0-rc.1` (also substituted when empty in format version 0) |
| `digests_present` | false |
| `digest_length_framed` | false |
| `bisulfite_ternary_escape_base` | `C` |
| `cb_len` | 16 |
| `depleted_base` | `N` |
| all other trailer booleans and integers | false / 0 |

## 8. Record digests

The six CRC-32 values in `cp.bin` let a reader check that decoded records match what was encoded, independently of the container digests.

- Algorithm: CRC-32 (IEEE 802.3, as in zlib and gzip), accumulated **record by record** in file order for each of: sequence, quality and identifier of stream 1; then of stream 2. The initial value is 0.
- A record is the line as the compressor read it, with its line terminator (LF or CRLF) removed.
- If `digest_length_framed` is true, the record's length as a 4-byte little-endian unsigned integer (saturating at `0xFFFFFFFF`) is fed to the CRC immediately before the record's bytes. If false (archives written before the framing was introduced), records are concatenated without framing.
- A digest is verifiable only when read order is preserved. Quality is verifiable only when preserved and not binned (`ill_bin`, `bin_thr`); identifiers only when `preserve_id`. The stored value of a channel that is not verifiable MUST be ignored.
- A reader MUST NOT report a digest mismatch for an archive with `digests_present` false; it SHOULD report the archive as unverifiable.

`spring2 --preview --audit` performs this check by decoding the archive in memory without writing output.

## 9. Versioning and compatibility

Three independent version axes exist; each fails differently.

| Axis | Where | Values | On an unknown value |
| --- | --- | --- | --- |
| `cp.bin` layout | `format_version` | 0 (headerless), 1, 2, 3 | reject when greater than 3 |
| Creator version | `compressor_version` | `MAJOR.MINOR[.PATCH]`; a trailing suffix such as `-rc.1` is ignored | decoder policy, below |
| Side-car formats | `integrity.meta`, `bundle.meta`, `range_index.meta` | `SPRING2_INTEGRITY_V1`, `SPRING2_BUNDLE_V1`, `SPRING2_RANGE_INDEX_V1` | reject (fail closed) |

**Format version history.** See the [comparison above](#start-here-which-format-is-this). Headerless format 0 archives without a stored creator version are treated as `1.0.0-rc.1`. SPRING2 2.0 writes indexed format 3; builds without format 3 support reject format 3 archives. The application version and archive-format version are independent.

**Creator-version gate (decoder policy, not a format property).** A SPRING2 release decodes a bounded family of creator versions. SPRING2 2.0.x decodes generic archives from creators `1.0` through `1.4` and `2.0` (any patch), plus format-version-0 archives. Assay-specific archives are supported through 1.4.0 only. Other creator versions (including `1.6` and `2.1`) and missing or malformed creator versions for format versions 1 through 3 are rejected.

### Guarantees

- **Backward readability.** Every archive written by a released SPRING2 remains readable by later releases of the same major version.
- **Core stability.** The magic/version header and the `cp.bin` core (§7.2) never change layout. New metadata is appended to the trailer.
- **Additive evolution.** A change that older readers can ignore (a new optional trailing field, a new optional member) does not require a `format_version` bump but MUST be documented here.
- **Fail closed.** An unknown `format_version`, side-car version or malformed structure is an error, never silently reinterpreted.

### Non-guarantees

- **Forward compatibility.** Older releases are not required to read archives written by newer ones.
- **Payload stability across creator versions.** Payload encodings may change; only a release whose creator-version gate admits the archive is expected to decode it.
- **Byte-for-byte reproducibility** across releases, platforms or thread counts.
- **Member inventory.** Names and presence of payload members may change in a new creator version (§4).

## 10. Payload members (informative)

This section describes what the reference implementation does today. It aids orientation and is **not** part of the contract.

- String-array streams (identifiers, quality, several side streams) are compressed in blocks of at most about 25 MiB with libbsc, each block preceded by a small header; blocks that do not compress are stored.
- Short-read sequence data is a reordered, 2-bit-packed representation with separate position, reverse-complement, noise and unaligned streams. Historical bisulfite archives can use a ternary packing alphabet selected by `bisulfite_ternary_escape_base`; SPRING2 2.0 does not write that encoding.
- Long reads use a simpler per-block layout (sequence, lengths, identifiers, quality) selected by `long_flag`.
- `fasta_layout_<s>.<N>` records each sequence's line count followed by its line lengths. Counts are 16-bit in formats 0–2 and 32-bit in format 3; lengths are 32-bit little-endian integers in all formats.
- Block counts per member derive from the numeric fields in `cp.bin` (`num_reads`, `num_reads_per_block`, `num_reads_per_block_long`).
- `format_<s>.bsc` (version 3) is one libbsc-compressed record: a version byte, flags, the final-terminator kind, the line count, a CRC-32 of the original uncompressed text (when every field is preserved), runs of lines whose LF or CRLF ending differs from `use_crlf_by_stream`, and the FASTQ `+` lines that differ from `quality_header_has_id_by_stream`. With identifiers stripped, free-form `+` text is not stored.

These descriptions do not constitute a complete stream-level specification.

## Archive format maintenance

The specification above defines the compatibility contract. When changing archive members, `cp.bin`, manifests, digests, or version gating:

1. Prefer additive changes and preserve reading of older archives. Do not reorder or retype existing metadata fields. Route decoding by creator version and reject unknown sidecar versions.
2. Update the format version and writer selection as needed in `src/common/params.h` and `src/common/params.cpp`; update the creator-version gate in `src/decompression/workflow/archive_decompression_plan.cpp` when needed.
3. Update the specification, `tools/dev/support/archive_spec.cpp`, and relevant unit, integration, and fuzz tests. The independent reader checks metadata against frozen fixtures and `spring2 --preview --json`. Build `spring-check-archive-spec`, then run `ctest --test-dir out/build --output-on-failure --tests-regex '^(spec_reader|integration_compat)$'`.
4. For user-visible changes, update preview/audit output and the [inspection documentation](../user/ARCHIVE_INSPECTION.md). Record the format impact and older-reader compatibility in the changelog.

### Historical fixtures

Never overwrite historical archives in `data/mint/`. Before a release, add a new version's fixtures and update `manifest.tsv`. The existing `spring-mint-fixtures` tool targets the removed assay-specific compression flags and must be updated before it can mint SPRING2 2.0 fixtures.

`make mint MINT_ARGS="--spring2 /path/to/spring2"` requires an explicitly supplied SPRING2 binary. It can overwrite files in the selected version directory and update the fixture manifest; never use it for historical versions. The mint tool still needs updating for current SPRING2 compression flags.
