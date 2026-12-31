# Test data manifest

These are small sequencing fixtures for tests and benchmarks. Record counts are per file; multi-lane files with the same fixture number are aligned by read ID. R1, R2 and R3 denote read files, while I1 and I2 denote index files. Assay-specific compression behaviors are historical; preview assay detection is inspection-only and is benchmarked by [inspection integration tests](../../tests/integration/inspection_integration_tests.cpp).

## Fixtures

- **`fixture_1.fastq`**
  - **Reads:** 29,170 variable-length reads (127–962 bases).
  - **Assay:** Unknown; original source is not documented.
  - **Tests:** Long-read compression round trips and performance regression.

Fixtures 2–9 contain 100 records each from paired DNA whole-genome reads; their headers identify [SRR554369](https://www.ebi.ac.uk/ena/browser/view/SRR554369), a *Pseudomonas* sequencing run. The two-line FASTA-style files contain the corresponding FASTQ headers and sequences without quality lines. Their legacy headers start with `@`, **not** the `>` used in standard FASTA.

- **`fixture_2.fasta`**
  - **Reads:** 100, read 1.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Single-end and paired-end FASTA-style round trips.
- **`fixture_3.fasta.gz`**
  - **Reads:** 100, read 1; gzip-compressed `fixture_2.fasta`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Gzipped paired-end FASTA-style input.
- **`fixture_4.fastq`**
  - **Reads:** 100, read 1.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Single-end and paired-end round trips, CLI and workflow behavior.
- **`fixture_5.fastq.gz`**
  - **Reads:** 100, read 1; gzip-compressed `fixture_4.fastq`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** DNA assay detection and gzipped FASTQ input.
- **`fixture_6.fasta`**
  - **Reads:** 100, read 2 paired with `fixture_2.fasta`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Paired-end FASTA-style round trips.
- **`fixture_7.fasta.gz`**
  - **Reads:** 100, read 2; gzip-compressed `fixture_6.fasta`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Gzipped paired-end FASTA-style input.
- **`fixture_8.fastq`**
  - **Reads:** 100, read 2 paired with `fixture_4.fastq`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Paired-end FASTQ round trips and CLI behavior.
- **`fixture_9.fastq.gz`**
  - **Reads:** 100, read 2; gzip-compressed `fixture_8.fastq`.
  - **Assay:** DNA whole-genome sequencing.
  - **Tests:** Gzipped paired-end FASTQ input.

- **`fixture_10_R1.fastq.gz`, `fixture_10_R2.fastq.gz`**
  - **Reads:** 10,000 paired reads per file.
  - **Assay:** Bisulfite sequencing; original source is not documented.
  - **Tests:** Bisulfite assay detection, short-read compression and assay benchmarks.

- **`fixture_11_R1.fastq.gz`, `fixture_11_R2.fastq.gz`, `fixture_11_R3.fastq.gz`, `fixture_11_I1.fastq.gz`**
  - **Reads:** 20,000 per file.
  - **Assay:** Single-cell ATAC sequencing; original source is not documented.
  - **Tests:** Single-cell ATAC assay detection and multi-lane assay benchmarks.

- **`fixture_12_R1.fastq.gz`, `fixture_12_R2.fastq.gz`, `fixture_12_I1.fastq.gz`, `fixture_12_I2.fastq.gz`**
  - **Reads:** 50,000 per file.
  - **Assay:** Single-cell RNA sequencing; original source is not documented.
  - **Tests:** Single-cell RNA assay detection and multi-lane assay benchmarks.

- **`fixture_13_R1.fastq.gz`, `fixture_13_R2.fastq.gz`**
  - **Reads:** 20,000 paired reads per file.
  - **Assay:** Single-cell bisulfite sequencing; headers identify [SRR16559779](https://www.ebi.ac.uk/ena/browser/view/SRR16559779), a human K562 single-cell whole-genome bisulfite sequencing run.
  - **Tests:** Single-cell bisulfite assay benchmarks and archive compatibility.

- **`fixture_14_R1.fastq.gz`, `fixture_14_R2.fastq.gz`**
  - **Reads:** The first 50,000 paired reads per file, untrimmed and 125 bases long.
  - **Assay:** Single-cell bisulfite sequencing from mouse run [SRR2876096](https://www.ebi.ac.uk/ena/browser/view/SRR2876096).
  - **Tests:** Mixed-strand bisulfite assay detection. Its layout lacks detectable single-cell markers, so chemistry alone does not establish a single-cell assay.

- **`fixture_15.fastq.gz`**
  - **Reads:** The first 250,000 single-end reads, 36 characters each.
  - **Assay:** Reduced-representation bisulfite sequencing (RRBS) of human SK-N-SH cells, from ENCODE file [ENCFF000MNC](https://www.encodeproject.org/files/ENCFF000MNC/).
  - **Tests:** Single-end RRBS assay detection.

- **`fixture_16.fastq.gz`**
  - **Reads:** The first 250,000 read-1 records from a paired-end run, 75 bases each; the mate file is not included.
  - **Assay:** Total RNA sequencing of human GM18507 cells, from ENCODE file [ENCFF312AWH](https://www.encodeproject.org/files/ENCFF312AWH/).
  - **Tests:** Single-file RNA assay detection and gzipped FASTQ input.

- **`fixture_17_R1.fastq.gz`, `fixture_17_R2.fastq.gz`**
  - **Reads:** The first 250,000 aligned paired records, with 28-base R1 and 90-base R2 reads.
  - **Assay:** Single-nucleus RNA sequencing of human heart tissue, from ENCODE files [ENCFF672ONG](https://www.encodeproject.org/files/ENCFF672ONG/) (R1) and [ENCFF951LHO](https://www.encodeproject.org/files/ENCFF951LHO/) (R2).
  - **Tests:** Paired snRNA-seq detection and R1-only layout evidence.

- **`fixture_18_R1.fastq.gz`, `fixture_18_R2.fastq.gz`**
  - **Reads:** The first 250,000 aligned paired records, 99 bases each.
  - **Assay:** Bulk ATAC sequencing of human K562 cells, from ENCODE files [ENCFF774CPY](https://www.encodeproject.org/files/ENCFF774CPY/) (R1) and [ENCFF160WRX](https://www.encodeproject.org/files/ENCFF160WRX/) (R2).
  - **Tests:** Paired bulk ATAC assay detection.

Frozen archive compatibility fixtures are documented separately in [`data/mint/README.md`](../mint/README.md) and [`data/mint/manifest.tsv`](../mint/manifest.tsv).
