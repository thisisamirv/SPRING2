# Deprecated Assay Reference: Construction and Rationale

> Historical documentation: current SPRING2 builds use this reference for
> optional preview-time assay detection, not for compression.

## Overview

This reference was constructed to support fast, high-confidence assay type inference from small FASTQ alignment sketches in SPRING2. Rather than aligning against a full genome or transcriptome, the reference consists of carefully selected, diagnostic genomic subsets that expose assay-specific signals with minimal computational cost.

The design emphasizes:

- robustness across library preparations,
- resistance to sequencing depth and GC bias,
- biological interpretability,
- long-term reproducibility.

## Input resources

- Genome: Human GRCh38 / hg38
- Gene annotation: GENCODE v49 (GTF)
- Coordinate system: UCSC-style chrN contigs
- Sequence extraction tool: bedtools getfasta (strand-aware where appropriate)

## Reference structure

The checked-in reference FASTA (`data/assay-reference/ref_hg38_gencode49.fa`) is a concatenation of five biologically and statistically distinct blocks:

1. RNA exon block (RNA detection)
2. ATAC promoter block (chromatin accessibility detection)
3. Intron / intergenic control block (background normalization)
4. Genome backbone block (fragment geometry and periodicity)
5. Genome-screened splice-junction k-mers (RNA detection)

Each block was constructed independently and validated before concatenation.

### 1. RNA exon block (RNA vs DNA discrimination)

**Purpose.** The RNA exon block robustly distinguishes RNA-derived libraries (bulk RNA-seq, scRNA-seq) from DNA-derived libraries using exonic enrichment and splicing signal.

**Gene selection.** A curated set of ubiquitously expressed housekeeping genes was selected: ACTB, GAPDH, EEF1A1, RPLP0, RPS18, RPL13A, HPRT1, B2M, PABPC1, HNRNPK, MALAT1.

**Transcript selection.** For protein-coding genes, MANE Select transcripts were used when available.

**Construction method.**

- GENCODE v49 GTF was parsed to extract exon coordinates for selected transcripts.
- Exons were strand-aware, sorted, and concatenated to form spliced exon-only sequences.

**Result.** 11 FASTA records, one per transcript, representing continuous spliced mRNA sequences.

### 2. ATAC promoter block (ATAC vs non-ATAC discrimination)

**Purpose.** Detect chromatin accessibility libraries (ATAC-seq, scATAC-seq) via sharp enrichment at transcription start sites (TSSs).

**Gene selection.** ACTB, GAPDH, EEF1A1, RPLP0, RPL13A, RPS18, HNRNPA1, HSP90AA1, CFL1, TUBA1B, B2M.

**TSS determination.**

- Protein-coding transcripts from GENCODE v49 were used.
- One representative TSS per gene was selected after collapsing transcript isoforms.

**Window definition.** Strand-aware ±1,000 bp windows around the TSS.

**Result.** 11 FASTA records, each exactly 2,000 bp long.

### 3. Intron / intergenic control block (background normalization)

**Purpose.** Provide a neutral background DNA reference for normalization and ratio-based scoring.

**Region selection.**

- 14 intergenic regions, approximately 200 kb each.
- Distributed across chromosomes: chr1, chr3, chr5, chr7, chr12, chr17, chr19.

**Result.** 14 FASTA records (~2.8 Mb total).

### 4. Genome backbone block (fragment geometry and periodicity)

**Purpose.** Capture fragment-length distributions and nucleosome periodicity for refining DNA, ATAC, and ChIP discrimination.

**Region selection.** 7 intergenic regions (400 kb each) across chr1, chr3, chr5, chr7, chr12, chr17, chr19.

**Result.** 7 FASTA records (2.8 Mb total).

### 5. Splice-junction k-mers

The 11 RNA transcripts above supply 31-mers crossing annotated exon
boundaries. Exons were ordered by strand using GENCODE v49; candidates shared
between transcripts or matching either strand anywhere in the UCSC hg38
genome FASTA were excluded. The resulting 642 k-mers cover eight transcripts
and are grouped by transcript in their
`RNA_JUNCTION_<transcript-index>_<record-index>` headers.

The source [GENCODE v49 annotation](https://ftp.ebi.ac.uk/pub/databases/gencode/Gencode_human/release_49/gencode.v49.annotation.gtf.gz)
has SHA-256 `d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4`;
the [UCSC hg38 genome FASTA](https://hgdownload.soe.ucsc.edu/goldenPath/hg38/bigZips/hg38.fa.gz)
has SHA-256 `c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4`.

## Final reference assembly

Blocks were concatenated in the following order:

1. RNA exon block
2. ATAC promoter block
3. Intron / intergenic control block
4. Genome backbone block
5. Splice-junction k-mers

**Summary statistics:**

- RNA exons: 11 records
- ATAC promoters: 11 records
- Intron / intergenic controls: 14 records
- Genome backbone: 7 records
- Splice-junction k-mers: 642 records
- Total: 685 FASTA records

The reference has a FASTA index (`ref_hg38_gencode49.fa.fai`) for efficient random access.

## Intended use in SPRING2

This reference supports alignment sketches for assay inference, including RNA vs DNA and ATAC vs non-ATAC discrimination, and complements barcode-based single-cell detection. Automatic detection normally samples 10,000 fragments, or fewer at EOF, and can extend to 250,000 when the initial sample is inconclusive or fewer than 10,000 fragments have usable sequence: at least 20 A/C/G/T bases in either mate, or at least half the bases for reads shorter than 40 bases. An inconclusive initial sample is reread during extension. Other characters are not removed from the reads.

K-mers with Shannon entropy below 1.2 bits are excluded from reference scoring.
When an adaptive initial sample is inconclusive, 18–26-base reads are
rescanned at every 17-mer offset. For these short reads, each reference
category receives at most one hit per read, rather than one per overlapping
k-mer. Longer reads retain the normal 10-base stride.

Full Tn5/Nextera mosaic-end motifs away from a strippable terminal adapter
provide weak supporting evidence only: at least two distinct read sequences
must occur in a lane with at least 25,000 sampled reads. They cannot select an
assay by themselves, are not used as terminal stripping matches, and are not
unique to ATAC.
Junction evidence requires at least 10 matching reads, at least 0.1% of one
sampled lane, and matches from at least two reference transcripts. Junction
evidence alone gives medium confidence.

For weaker RNA evidence, one lane must contain at least 25 junction-matching
reads (0.01%), at least 50 reads with long terminal poly-A/T tails (0.3%),
and junctions from at least two transcripts, among at least 25,000 sampled
reads. This combined evidence gives low confidence and is suppressed by
bisulfite evidence. The thresholds are heuristics, not proof of assay identity.

Single-cell layout detection also checks the first 10,000 R1 reads for many
repeated 16-base prefixes with diverse suffixes in 26–32-base reads. This is
layout evidence only: barcode-like sequences do not identify RNA or ATAC.

When automatic sampling reaches 250,000 fragments without a pooled specialty assay match, the detector also scores ten 25,000-fragment windows. Inconclusive windows cast no vote; a unique plurality selects an assay with low confidence, while a tie retains the DNA fallback. Single-cell layout and encoding decisions use the pooled sample.

## Versioning

- Genome: hg38 (GRCh38)
- Annotation: GENCODE v49
