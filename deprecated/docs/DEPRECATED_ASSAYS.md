# Deprecated Assays

## Assay-Labeled Examples

These examples are retained for historical reference. Current SPRING2
compression uses the same general pipeline for all datasets; see the
[Compression Guide](../../docs/user/COMPRESSION.md) for current usage.

This page collects complete command sequences for common sequencing datasets. Compression uses the same general pipeline for all datasets.

### Conventions

- Replace the example input filenames with your actual files.
- `sample.sp` refers to the SPRING2 archive produced by compression.
- `restored` refers to the output prefix used during decompression.

### Paired-End DNA or WGS

Paired-end DNA datasets use the general compression pipeline.

```bash
spring2 -c \
  --R1 tumor_R1.fastq.gz \
  --R2 tumor_R2.fastq.gz \
  --threads 16 \
  --memory 16 \
  --note "sample=tumor01 assay=dna" \
  -o tumor01.sp

spring2 --preview -i tumor01.sp

spring2 -d -i tumor01.sp -o tumor01_restored_R1.fastq.gz tumor01_restored_R2.fastq.gz
```

### Bulk RNA-seq

Bulk RNA-seq data uses the general compression pipeline.

```bash
spring2 -c \
  --R1 rna_R1.fastq.gz \
  --R2 rna_R2.fastq.gz \
  --threads 12 \
  --note "project=atlas tissue=liver" \
  -o rna_liver.sp

spring2 --preview -i rna_liver.sp

spring2 -d -i rna_liver.sp -o rna_liver_R1.fastq.gz rna_liver_R2.fastq.gz
```

### ATAC-seq

ATAC data uses the general compression pipeline without adapter stripping.

```bash
spring2 -c \
  --R1 atac_R1.fastq.gz \
  --R2 atac_R2.fastq.gz \
  --threads 12 \
  --note "sample=PBMC atac" \
  -o pbmc_atac.sp

spring2 --preview -i pbmc_atac.sp

spring2 --preview --audit -i pbmc_atac.sp

spring2 -d -i pbmc_atac.sp -o pbmc_atac_R1.fastq.gz pbmc_atac_R2.fastq.gz
```

### Bisulfite Sequencing

Bisulfite-converted data uses the general compression pipeline.

```bash
spring2 -c \
  --R1 bsseq_R1.fastq.gz \
  --R2 bsseq_R2.fastq.gz \
  --threads 8 \
  --note "cohort=methylation batch=02" \
  -o methylation_batch02.sp

spring2 --preview -i methylation_batch02.sp

spring2 -d -i methylation_batch02.sp -o methylation_batch02_R1.fastq.gz methylation_batch02_R2.fastq.gz
```

### Single-Cell RNA-seq with I1 Index Reads

When the cellular barcode is stored in I1, pass the grouped index lanes during compression. SPRING2 restores them as grouped outputs during decompression.

```bash
spring2 -c \
  --R1 scrna_R1.fastq.gz \
  --R2 scrna_R2.fastq.gz \
  --I1 scrna_I1.fastq.gz \
  --I2 scrna_I2.fastq.gz \
  --threads 16 \
  --note "library=10x sample=donorA" \
  -o donorA_scrna.sp

spring2 --preview -i donorA_scrna.sp

spring2 -d -i donorA_scrna.sp -o donorA_scrna_restored
```

Expected grouped outputs (inputs were gzipped, so generated names keep `.gz`):

- `donorA_scrna_restored.R1.gz`
- `donorA_scrna_restored.R2.gz`
- `donorA_scrna_restored.I1.gz`
- `donorA_scrna_restored.I2.gz`

### Single-Cell RNA-seq with Barcode in R1

When the cellular barcode is part of R1, it remains in the read sequence.

```bash
spring2 -c \
  --R1 scrna_R1.fastq.gz \
  --R2 scrna_R2.fastq.gz \
  --threads 16 \
  --note "library=dropseq cb=R1-prefix" \
  -o dropseq_scrna.sp

spring2 --preview -i dropseq_scrna.sp

spring2 -d -i dropseq_scrna.sp -o dropseq_scrna_R1.fastq.gz dropseq_scrna_R2.fastq.gz
```

### Single-Cell ATAC-seq

Single-cell ATAC is typically paired-end and may also benefit from grouped lane handling depending on the upstream sequencer layout.

```bash
spring2 -c \
  --R1 scatac_R1.fastq.gz \
  --R2 scatac_R2.fastq.gz \
  --threads 16 \
  --memory 24 \
  --note "sample=multiome01 modality=sc-atac" \
  -o multiome01_scatac.sp

spring2 --preview -i multiome01_scatac.sp

spring2 -d -i multiome01_scatac.sp -o multiome01_scatac_R1.fastq.gz multiome01_scatac_R2.fastq.gz
```

### Single-Cell Bisulfite

Single-cell bisulfite data uses the general compression pipeline.

```bash
spring2 -c \
  --R1 scbs_R1.fastq.gz \
  --R2 scbs_R2.fastq.gz \
  --threads 12 \
  --note "assay=sc-bisulfite plate=P3" \
  -o plateP3_scbs.sp

spring2 --preview -i plateP3_scbs.sp

spring2 -d -i plateP3_scbs.sp -o plateP3_scbs_R1.fastq.gz plateP3_scbs_R2.fastq.gz
```

### Grouped Read-3 plus Index Pipeline

Use grouped mode when the run includes paired reads plus read-3 and index lanes. Decompression restores all lanes from one archive.

```bash
spring2 -c \
  --R1 run_R1.fastq.gz \
  --R2 run_R2.fastq.gz \
  --R3 run_R3.fastq.gz \
  --I1 run_I1.fastq.gz \
  --I2 run_I2.fastq.gz \
  --threads 16 \
  --note "grouped-lanes run=42" \
  -o run42_grouped.sp

spring2 --preview -i run42_grouped.sp

spring2 -d -i run42_grouped.sp -o run42_restored
```

Expected grouped outputs (inputs were gzipped, so generated names keep `.gz`):

- `run42_restored.R1.gz`
- `run42_restored.R2.gz`
- `run42_restored.R3.gz`
- `run42_restored.I1.gz`
- `run42_restored.I2.gz`

### FASTA Example

SPRING2 also supports FASTA input directly.

```bash
spring2 -c --R1 contigs.fasta -o contigs.sp

spring2 --preview -i contigs.sp

spring2 -d -i contigs.sp -o contigs_restored.fasta
```

Use lossy modes only when downstream requirements allow quality modification.

### Verification-Focused Workflow

If the priority is archive validation for transfer or storage, combine compression-time audit and later preview-time audit.

```bash
spring2 -c \
  --R1 archive_R1.fastq.gz \
  --R2 archive_R2.fastq.gz \
  --audit \
  -o archival_copy.sp

spring2 --preview --audit -i archival_copy.sp
```

### See Also

- [Usage Guide](../../docs/user/USAGE.md)
- [Compression Guide](../../docs/user/COMPRESSION.md)
- [Decompression Guide](../../docs/user/DECOMPRESSION.md)
- [Quality Modes](../../docs/user/QUALITY_MODES.md)
- [CLI Reference](../../docs/user/CLI_REFERENCE.md)

## Deprecated RNA Archive Format

These descriptions are retained for historical reference only. They describe
post-1.4.0 pre-release assay-specific encodings that SPRING2 2.0 does not write
or decode. Format version 3 in SPRING2 2.0 is used for text-format metadata,
not these encodings.

| Member | Historical presence | Role |
| --- | --- | --- |
| `tail_inferred_<s>.bin.bsc` | fixed-length short-read RNA tails | original read length and compressed tail-base bitmap |
| `tail_sparse_<s>.bin.bsc` | short-read RNA tails | compressed sparse, grouped short-read tail metadata |
| `tail_sparse_<s>.bin` | earlier version 3 pre-release archives | sparse, grouped short-read tail metadata and qualities |
| `rna_tail_<s>.<N>.bsc` | long-read RNA blocks containing stripped tails | long-read RNA tail metadata and qualities |
| `rna_segments.bin` | a short-read RNA segment block is selected | shared inferred sequence dictionary |
| `read_unaligned.txt.rna.<N>.bsc` | selected short-read RNA blocks | dictionary-coded unaligned reads |
| `read_lengths.bin.rna_len.<N>.bsc` | selected short-read RNA blocks | default and exceptional read lengths |
| `read_pos.bin.rna_pos.<N>.bsc` | selected order-preserving short-read RNA blocks | frequency-ranked reference-position bins |
| `read_unaligned.txt.rna_split.<N>.bsc` | selected short-read RNA blocks | split-reference and literal unaligned reads |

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
per read. Dense, raw sparse, compressed sparse, and inferred tail members must
not be mixed within an archive.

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
