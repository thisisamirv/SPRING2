# SPRING2 Archive Format Specification

**Status:** normative for the container, the side-car manifests, `cp.bin`, the
digest scheme and the versioning rules. Informative for payload member
internals (see [Payload members](#10-payload-members-informative)).

**Applies to:** archives written by SPRING2 1.0.0 and later (`cp.bin` format
versions 1 to 3) and by the pre-release `1.0.0-rc.1` (format version 0,
headerless).

Assay-specific decoding is supported only for archives created by SPRING2
1.4.0 and earlier. Descriptions of newer assay-specific members below document
historical formats, not formats supported by the current decoder.

**Reference implementation:** the `spring2` executable. The independent reader
[`tools/dev/check_archive_spec.py`](https://github.com/thisisamirv/SPRING2/blob/main/tools/dev/check_archive_spec.py)
implements only this document and runs in CI (`spec_reader`) against every
frozen compatibility fixture, cross-checking `cp.bin` against
`spring2 --preview --json`.

The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119.

## 1. Scope and non-goals

This document defines what a reader needs to open a SPRING2 archive, enumerate
its members, check its integrity and read its parameter block. It does **not**
define the entropy-coded payload bytes (sequence, quality and identifier
streams): those are an implementation detail that may change between creator
versions and are decoded only by the matching SPRING2 release. A conforming
independent reader can therefore validate and inspect any archive, but
reconstructing reads requires the SPRING2 decoder.

Anything not stated here is **implementation-defined** and MUST NOT be relied
upon, including member order beyond §3.3, padding bytes, tar timestamps and
ownership (currently always zero), and which optional members happen to be
empty.

## 2. Conventions

- Integers in `cp.bin` are fixed-width and **little-endian**. The reference
  implementation writes host byte order and is supported only on little-endian
  hardware, so every existing archive is little-endian.
- `string` is a `uint32` length followed by that many bytes (UTF-8 by
  convention, not validated). A length above 16 MiB (16 777 216) is invalid.
- `bool` is one byte; `0` is false and any other value is true. Writers emit
  `0` or `1`.
- Side-car manifests (`integrity.meta`, `bundle.meta`) are ASCII/UTF-8 text
  with `\n` line endings.

## 3. Container

### 3.1 Outer format

An archive (extension `.sp` by convention) is a **plain, uncompressed POSIX tar**
stream. There is no outer magic number and no outer compression: a stream
starting with a gzip or XZ signature, or the bytes `28 B5 2F FD`, MUST be
rejected.

Writers produce:

- 512-byte ustar headers, regular files only (typeflag `0`), mode `0644`;
  uid, gid and mtime are zero;
- a pax extended header (typeflag `x`) with a `path` record for names that do
  not fit the 100-byte name field and a `size` record for payloads that do not
  fit the octal size field;
- each payload zero-padded to a multiple of 512 bytes;
- two 512-byte zero blocks as the end-of-archive marker.

Readers MUST:

- verify the header checksum and reject malformed octal fields;
- honor pax `x`/`g` and GNU `L` long-name records, with the pax `path` and
  `size` records overriding the header fields;
- accept regular files (typeflag `0` or NUL) and ignore directory entries
  (typeflag `5`);
- strip any number of leading `./` from member names (original SPRING archives
  use `./cp.bin`);
- reject member names that are empty or absolute, or that escape the extraction
  directory when extracted;
- stop at the first all-zero header block.

### 3.2 Layouts

| Layout | Identified by | Contents |
| --- | --- | --- |
| **Standard** | has `cp.bin`, no `bundle.meta` | one read set (single-end or paired-end) |
| **Grouped bundle** | has `bundle.meta` | up to five FASTQ streams (R1, R2, R3, I1, I2) held as nested standard archives |

A grouped bundle is an outer tar whose members are complete inner `.sp` tars
(§6) plus `bundle.meta` and `integrity.meta`. Inner archives are standard
archives with their own `cp.bin` and `integrity.meta`; they are not nested
further.

### 3.3 Member order

Writers emit `cp.bin` first and `integrity.meta` last, with the payload members
between them. Readers MUST NOT depend on any other order and MUST locate
members by name.

## 4. Standard archive members

`<s>` is the stream number (`1` = R1, `2` = R2) and `<N>` a zero-based block
index. Payload members MAY be empty; an empty member is not by itself an error.

| Member | Presence | Role |
| --- | --- | --- |
| `cp.bin` | always | parameter block (§7) |
| `integrity.meta` | written by creators 1.4.0 and later; absent from every 1.0.0–1.3.6 fixture | integrity manifest (§5) |
| `id_<s>.<N>` | short reads unless identifiers are stripped (`-s i`); `id_2.*` is omitted when the paired identifiers match | identifier stream |
| `quality_<s>.<N>` | short reads unless quality is stripped (`-s q`) | quality stream |
| `read_*.bsc`, `read_seq.bin.bsc` | short reads | sequence and layout streams |
| `fasta_layout_<s>.<N>` | FASTA input | record-layout stream |
| `format_<s>.bsc` | `format_version` 3, only for streams that depart from the default text form | text formatting exceptions |
| `id_1.<N>.bsc`, `quality_1.<N>`, `read_1.<N>.bsc`, `readlength_1.<N>.bsc` | long-read mode (`long_flag`) | long-read streams |
| `cb_prefix.dna.bsc`, `cb_prefix.qual.bsc`, `tail_<stream>.bin`, `atac_adapter_<stream>.bsc` | assay-specific transforms (see the `cp.bin` transform flags) | side streams for stripped barcode prefixes, tails and adapters |
| `tail_inferred_<s>.bin.bsc` | format version 3, fixed-length short-read RNA tails | original read length and compressed tail-base bitmap |
| `tail_sparse_<s>.bin.bsc` | format version 3, short-read RNA tails | compressed sparse, grouped short-read tail metadata |
| `tail_sparse_<s>.bin` | earlier version 3 pre-release archives | sparse, grouped short-read tail metadata and qualities |
| `rna_tail_<s>.<N>.bsc` | format version 3, long-read RNA blocks containing stripped tails | long-read RNA tail metadata and qualities |
| `rna_segments.bin` | format version 3, when a short-read RNA segment block is selected | shared inferred sequence dictionary |
| `read_unaligned.txt.rna.<N>.bsc` | format version 3, selected short-read RNA blocks | dictionary-coded unaligned reads |
| `read_lengths.bin.rna_len.<N>.bsc` | format version 3, selected short-read RNA blocks | default and exceptional read lengths |
| `read_pos.bin.rna_pos.<N>.bsc` | format version 3, selected order-preserving short-read RNA blocks | frequency-ranked reference-position bins |
| `read_unaligned.txt.rna_split.<N>.bsc` | format version 3, selected short-read RNA blocks | split-reference and literal unaligned reads |

Rules:

1. The inventory is **data-dependent**: it varies with read type, pairing,
   assay, `--strip` options and input size. When `integrity.meta` is present it
   is the authoritative list of what a particular archive contains.
2. A reader that only inspects or verifies an archive MUST NOT require any
   payload member other than `cp.bin`.
3. Unknown members are not an error for verification; they are covered by the
   integrity manifest like any other member.

## 5. `integrity.meta`

Text manifest binding every other member to a SHA-256 digest.

```text
version=SPRING2_INTEGRITY_V1
root=<64 lowercase hex>
member=<path><TAB><64 lowercase hex>
member=<path><TAB><64 lowercase hex>
...
```

- Line 1 is exactly `version=SPRING2_INTEGRITY_V1`; any other version MUST
  be rejected (fail closed).
- `member` lines are sorted by byte-wise path order and contain one TAB. Each
  digest is the SHA-256 of that member's payload bytes (without tar padding).
- `integrity.meta` never lists itself. Duplicate paths MUST be rejected.
- `root` is the SHA-256 of the concatenation, over member lines in sorted
  order, of `<path>\n<hex digest>\n`.

A reader verifying integrity MUST fail if the version is unknown, the root does
not match, a listed member is missing or its digest differs, or the archive
holds a member (other than `integrity.meta`) that is not listed.

If `integrity.meta` is absent the archive is **unverified**, not invalid:
readers SHOULD warn and continue. In a grouped bundle the outer manifest covers
the inner archives as opaque members, and each inner archive is additionally
verified through its own manifest.

## 6. Grouped bundles and `bundle.meta`

`bundle.meta` is `key=value` text, one pair per line. Readers trim whitespace
around keys and values, ignore lines without `=`, and let the last occurrence of
a repeated key win. Required keys are `version`, `read_archive` and `r1_name`;
`version` MUST equal `SPRING2_BUNDLE_V1` or the bundle MUST be rejected.

| Key | Meaning |
| --- | --- |
| `version` | `SPRING2_BUNDLE_V1` |
| `read_archive` | member holding R1 (and R2 when paired) |
| `has_r3`, `read3_archive` | whether R3 is stored, and the member holding it |
| `read3_alias_source` | `R1` or `R2` when R3 is identical to that stream and therefore not stored; `read3_alias_digests`, `read3_alias_sequence_crc`, `read3_alias_quality_crc`, `read3_alias_id_crc` carry its digests |
| `has_index`, `index_archive`, `has_i2` | whether index reads I1 (and optionally I2) are stored, and the member holding them |
| `r1_name`, `r2_name`, `r3_name`, `i1_name`, `i2_name` | original input file names (informational) |

Boolean keys are true only when the value is exactly `1`; writers emit `0` or
`1` and empty values for unused keys. The alias CRC values are unsigned 32-bit
decimal integers, and when any of them is present all three MUST be. Every
member referenced by a key MUST exist in the outer tar. Writers use the names
`reads_group.sp`, `read3_group.sp` and `index_group.sp`, but readers MUST take
names from `bundle.meta`. A bundle is invalid if:

- `has_r3` is set but `r3_name` is empty, or neither `read3_archive` nor
  `read3_alias_source` is given, or both are;
- `read3_alias_source` is neither empty, `R1` nor `R2`, or alias CRCs are given
  without an alias source;
- `has_i2` is set without `has_index`, `has_index` is set without
  `index_archive` and `i1_name`, or `has_i2` is set without `i2_name`.

## 7. `cp.bin`

`cp.bin` is a binary parameter block: a **core** whose layout is fixed for all
versions, then a version-dependent **trailer**.

### 7.1 Header and version detection

```text
offset 0  uint32  magic           0x32505343 (bytes 43 53 50 32, "CSP2")
offset 4  uint32  format_version  1, 2 or 3
```

If the first four bytes are not the magic the block is **format version 0**
(headerless) and the core starts at offset 0. A `format_version` greater than 3
MUST be rejected.

Version 3 has exactly the version 2 metadata layout. Writers emit it when an
input stream needs `format_<s>.bsc` members to reproduce its original text
byte for byte (§10), when an RNA tail is stripped, or when an RNA-specific
block encoding is used. Readers that do not support version 3 must reject
these archives. Earlier version 3 pre-release readers without support for
these block encodings must not decode archives that use them.

For short reads whose original lengths are constant within each primary
stream, a writer stores `tail_inferred_<s>.bin.bsc` for each stream. After
libbsc decompression, the member contains a little-endian `uint16` original
length, a little-endian `uint32` read count, and one bit per read in encoded
order (least-significant bit first). A set bit indicates a T tail; a clear bit
indicates an A tail or no tail. The tail length is the original length minus
the decoded sequence length after any barcode prefix is restored. Unused
padding bits must be zero. Quality blocks contain the original qualities
except any separately stored barcode prefix. If either primary stream has
variable lengths, the writer uses the sparse format for both streams.

Otherwise, a writer stores `tail_sparse_<s>.bin.bsc` for each input
stream when any short-read tail was stripped. Each libbsc-decompressed stream
begins with a little-endian `uint32` group count. Each group contains a little-endian
`uint16` packed tail value `(length << 1) | is_T`, a little-endian `uint32`
entry count, and that many entries. Each entry has a zero-based `uint32` read
index in encoded stream order. The full quality string, including tail
qualities, is stored in the normal quality blocks (except for qualities removed
by other transforms, such as a barcode prefix). Groups are ordered by packed
value and their indices are strictly increasing. An absent read index means no tail was stripped.
Groups are nonempty; an unaffected mate has a zero group count. Indices must
be in range and unique across groups, tails must be longer than 20 bases, and
the residual sequence must be nonempty and fit the short-read length limit
after restoration.
Earlier pre-release version 3 archives use raw `tail_sparse_<s>.bin` members:
each index is followed by `length` tail-quality bytes when qualities are
preserved, and the normal quality blocks contain only residual qualities.
Earlier archives also use dense `tail_<s>.bin` members with one packed value
per read. Readers must continue to accept both older representations.
Dense, raw sparse, compressed sparse, and inferred tail members must not be
mixed within an archive.

Each `rna_tail_<s>.<N>.bsc` decompresses to one record per read in the
corresponding long-read block. Each record starts with a little-endian `uint32`
tail length. Zero means no tail; otherwise a one-byte original base (`A`, `T`,
`a`, or `t`) follows, then that many tail-quality bytes if quality is
preserved. A missing block member means no reads in that block were stripped.
The restored read must have a nonempty residual and a tail longer than 20
bases; reads containing `N` or `n` are not transformed.

For short RNA reads, `rna_segments.bin` contains a little-endian `uint32`
entry count (1–2048), followed by that many distinct little-endian `uint64`
values. Each value packs a 32-base segment in two bits per base, with the
first base in the most significant bits and `A=0`, `C=1`, `G=2`, `T=3`.
Entries are in estimated frequency order. They are inferred from sampled
input reads, not identified as annotated transcripts, exons or junctions.

The dictionary may be referenced by either mate's unaligned sequence bytes.
An encoded block replaces `read_unaligned.txt.<N>.bsc` with
`read_unaligned.txt.rna.<N>.bsc`; the two forms must not coexist for a block.
After libbsc decompression, an encoded block has a little-endian `uint32`
restored byte count and a little-endian `uint32` command-byte count, followed
by the command bytes and then the literal bytes. Each little-endian `uint16`
command with bit 15 set emits dictionary entry `command & 0x7fff`; otherwise
the command is a nonzero literal byte count (at most 32767), copied from the
literal stream. References and literals must exactly consume their streams and
produce the stated byte count, bounded by the number and maximum length of
reads in that block. Ordinary read-length and alignment streams then split the
restored bytes into records. Long reads continue to use their existing format.

An optional `read_lengths.bin.rna_len.<N>.bsc` replaces the ordinary length
member for the block. After libbsc decompression it contains a little-endian
`uint32` length count, one little-endian `uint16` default length per mate
(one for single-end input), a least-significant-bit-first exception bitmap,
and one little-endian `uint16` for each set bit, in read order. In paired
blocks the length order alternates mates. Unused bitmap bits must be zero,
exception values must differ from the corresponding default, and all values
must fit the short-read length bound.

An optional `read_pos.bin.rna_pos.<N>.bsc` replaces the ordinary position
member in an order-preserving block. After libbsc decompression it contains a
little-endian `uint32` position count, a `uint8` bin count (at most 255),
that many distinct little-endian `uint64` bin numbers, and one code byte per
position, followed by position payloads. A code below 255 indexes the bin
table and consumes a little-endian `uint16` offset below 4096; the position is
`bin * 4096 + offset`. Code 255 consumes a little-endian `uint64` absolute
position instead. The bin table is ranked by frequency. Payloads are consumed
in position order, and all codes and payload bytes must be consumed exactly.

An optional `read_unaligned.txt.rna_split.<N>.bsc` replaces the ordinary or
segment-dictionary unaligned member for a block; those forms must not coexist.
After libbsc decompression it contains a little-endian `uint32` unaligned-read
count and `uint32` reference-record byte count, a least-significant-bit-first
bitmap, the reference records, and literal read bytes. A clear bit copies
the corresponding read length from the literal stream. A set bit consumes
two little-endian `uint64` pseudo-reference offsets and a little-endian
`uint16` split length, reconstructing the read from the two reference
intervals. Each interval must contain at least 16 bases and remain within the
stored pseudo-reference. Read flags and decoded read lengths determine
unaligned-read order and sizes; bitmap padding and all stream lengths must be
valid. Matches are exact and use the forward orientation of the stored
pseudo-reference; no biological annotation or external reference is required.

Original SPRING (pre-SPRING2) archives have a fixed 64-byte `cp.bin` of an
unrelated layout. They are a separate legacy family outside this specification;
the reference reader recognizes them by that size and routes them to a legacy
decoder.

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

Gzip provenance is stored **column-wise across the two streams** (R1 then R2
for each field): `was_gzipped` (bool ×2), `flg` (uint8 ×2), `mtime` (uint32 ×2),
`xfl` (uint8 ×2), `os` (uint8 ×2), `name` (string ×2), `is_bgzf` (bool ×2),
`bgzf_block_size` (uint16 ×2), `uncompressed_size` (uint64 ×2),
`compressed_size` (uint64 ×2), `member_count` (uint32 ×2).

### 7.3 Trailer, format version 2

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

The two optional fields appear in that order and only as a suffix: a trailer
MAY end after `digest_length_framed` or after `depleted_base[1]`. Any other
trailing bytes, or an escape base other than `C` or `G`, make the archive
invalid. Writers of format version 2 always set `digests_present` to true.

### 7.4 Trailer, format versions 0 and 1

The trailer is a sequence of optional groups with **no length prefix**: each
group is present only if bytes remain after the previous one. A reader MUST
stop successfully at the end of the data after any complete group and apply the
defaults in §7.5 to absent groups. The groups, in order:

1. digest block (6 × uint32; if bytes remain but fewer than 24, the archive is
   truncated); its presence sets `digests_present`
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

Bytes after group 14 are ignored. If group 13 is absent, the per-stream values
default to the scalar `use_crlf` and `quality_header_has_id` for stream 1 and,
for paired-end archives only, for stream 2.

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

The six CRC-32 values in `cp.bin` let a reader check that decoded records match
what was encoded, independently of the container digests.

- Algorithm: CRC-32 (IEEE 802.3, as in zlib and gzip), accumulated **record by
  record** in file order for each of: sequence, quality and identifier of
  stream 1; then of stream 2. The initial value is 0.
- A record is the line as the compressor read it, with its line terminator (LF
  or CRLF) removed.
- If `digest_length_framed` is true, the record's length as a 4-byte
  little-endian unsigned integer (saturating at `0xFFFFFFFF`) is fed to the CRC
  immediately before the record's bytes. If false (archives written before the
  framing was introduced), records are concatenated without framing.
- A digest is verifiable only when read order is preserved. Quality is
  verifiable only when preserved and not binned (`ill_bin`, `bin_thr`);
  identifiers only when `preserve_id`. The stored value of a channel that is
  not verifiable MUST be ignored.
- A reader MUST NOT report a digest mismatch for an archive with
  `digests_present` false; it SHOULD report the archive as unverifiable.

`spring2 --preview --audit` performs this check by decoding the archive in memory without
writing output.

## 9. Versioning and compatibility

Three independent version axes exist; each fails differently.

| Axis | Where | Values | On an unknown value |
| --- | --- | --- | --- |
| `cp.bin` layout | `format_version` | 0 (headerless), 1, 2, 3 | reject when greater than 3 |
| Creator version | `compressor_version` | `MAJOR.MINOR[.PATCH]`; a trailing suffix such as `-rc.1` is ignored | decoder policy, below |
| Side-car formats | `integrity.meta`, `bundle.meta` | `SPRING2_INTEGRITY_V1`, `SPRING2_BUNDLE_V1` | reject (fail closed) |

**Format version history.** In the frozen fixtures, creators 1.0.0 through
1.3.6 write format version 1 and creators 1.4.0 and later write format version
2. Format version 0 predates the header; such archives carry no creator version
unless one is stored and are treated as `1.0.0-rc.1`. SPRING2 1.5.0 also
supports format version 3 for archives requiring text-format metadata or RNA
tail restoration. Builds from before version 3 support was added reject
version 3 archives. Earlier pre-release version 3 readers without compressed
sparse short-read or long-read tail support must not be used to decode these
archives; some may omit long-read tails. The application version and archive format
version are independent.

**Creator-version gate (decoder policy, not a format property).** A SPRING2
release decodes a bounded family of creator versions. SPRING2 2.0.x decodes
generic archives from creators `1.0` through `1.5` and `2.0` (any patch), plus
format-version-0 archives. Assay-specific archives are supported through
1.4.0 only. Other creator versions (including `1.6` and `2.1`) and missing or
malformed creator versions for format versions 1 through 3 are rejected.

### Guarantees

- **Backward readability.** Every archive written by a released SPRING2 remains
  readable by later releases of the same major version. This is enforced by the
  frozen fixtures in `tests/data/compat/` (one set per release, never
  regenerated), which CI decompresses, previews, audits and parses with the
  independent reader.
- **Core stability.** The magic/version header and the `cp.bin` core (§7.2)
  never change layout. New metadata is appended to the trailer.
- **Additive evolution.** A change that older readers can ignore (a new
  optional trailing field, a new optional member) does not require a
  `format_version` bump but MUST be documented here.
- **Fail closed.** An unknown `format_version`, side-car version or malformed
  structure is an error, never silently reinterpreted.

### Non-guarantees

- **Forward compatibility.** Older releases are not required to read archives
  written by newer ones.
- **Payload stability across creator versions.** Payload encodings may change;
  only a release whose creator-version gate admits the archive is expected to
  decode it.
- **Byte-for-byte reproducibility** across releases, platforms or thread
  counts. Single-thread runs of one binary are deterministic and the test suite
  relies on that, but it is not a format guarantee.
- **Member inventory.** Names and presence of payload members may change in a
  new creator version (§4).

## 10. Payload members (informative)

This section describes what the reference implementation does today. It aids
orientation and is **not** part of the contract.

- String-array streams (identifiers, quality, several side streams) are
  compressed in blocks of at most about 25 MiB with the vendored libbsc, each
  block preceded by a small header; blocks that do not compress are stored.
- Short-read sequence data is a reordered, 2-bit-packed representation with
  separate position, reverse-complement, noise and unaligned streams. Bisulfite
  data uses a ternary packing alphabet selected by
  `bisulfite_ternary_escape_base`.
- Long reads use a simpler per-block layout (sequence, lengths, identifiers,
  quality) selected by `long_flag`.
- Block counts per member derive from the numeric fields in `cp.bin`
  (`num_reads`, `num_reads_per_block`, `num_reads_per_block_long`).
- `format_<s>.bsc` (version 3) is one libbsc-compressed record: a version byte,
  flags, the final-terminator kind, the line count, a CRC-32 of the original
  uncompressed text (when every field is preserved), runs of lines whose LF or
  CRLF ending differs from `use_crlf_by_stream`, and the FASTQ `+` lines that
  differ from `quality_header_has_id_by_stream`. With identifiers stripped,
  free-form `+` text is not stored. See `src/common/text_format.cpp`.

A stream-level specification is future work; an independent decoder would
currently have to be derived from the source.

## 11. Checklist for format changes

Use this list for any change that touches an archive member, `cp.bin`, a
side-car manifest, the digest scheme or version gating.

1. **Classify the change.** Additive (a new optional trailing field or member)
   or breaking (changes the meaning of existing bytes). Prefer additive. Never
   reorder or retype existing fields.
2. **Bump the right version.**
    - New `cp.bin` layout rule: raise `CURRENT_ARCHIVE_FORMAT_VERSION` in
      `src/common/params.h` and keep reading every older version.
    - New side-car semantics: introduce a new `SPRING2_*_V<n>` string and keep
      rejecting unknown versions.
    - New release: update the creator version in `src/common/version.h` and,
      if the release should decode it, the accepted-version gate in
      `src/app/command_support.cpp`.
3. **Update this document**, including the version history (§9), the field
   tables and the defaults for older archives. Do not promote implementation
   quirks to guarantees.
4. **Update `tools/dev/check_archive_spec.py`** so the independent reader
   parses the new layout, then confirm `ctest -R spec_reader` still passes on
   every older fixture.
5. **Mint fixtures.** Run
   `python tools/dev/mint_compat_fixtures.py --spring2 <binary>` before tagging
   and commit `tests/data/compat/<version>/` with the updated `manifest.tsv`.
   Never regenerate an older directory.
6. **Update tests.** Parser cases in `tests/unit/archive_unit_tests.cpp`,
   compat and round-trip cases in
   `tests/integration/archive_integration_tests.cpp`, and fuzz seeds in
   `tests/fuzz` for the metadata and archive targets.
7. **Update `--preview` output** (`src/archive/inspection/archive_preview.cpp`,
   `src/archive/inspection/archive_audit_report.cpp`) and the JSON schema in
   [Archive Inspection](../user/ARCHIVE_INSPECTION.md) if the change is
   user-visible.
8. **Changelog.** Add an entry that names the format impact (none, additive or
   breaking) and states which older releases can read the new archives.
