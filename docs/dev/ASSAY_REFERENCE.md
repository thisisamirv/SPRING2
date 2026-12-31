# Assay Reference

SPRING2 embeds `data/assay-reference/ref_hg38_gencode49.fa` for optional `--preview --assay` detection. New archives do not use it for compression. Detection is heuristic, not proof of assay identity; see [Archive Inspection](../user/ARCHIVE_INSPECTION.md#assay-detection).

## Reference contents

The FASTA contains 1,095 records, in this order:

| Block | Records | Description |
| --- | ---: | --- |
| `RNA_EXON` | 11 | Sequences assembled from selected GENCODE transcripts |
| `ATAC_PROMOTER` | 11 | Strand-aware 2,000 bp promoter regions |
| `DNA_INTRON_CTRL` | 14 | 200 kb control regions |
| `GENOME_BACKBONE` | 7 | 400 kb genomic regions |
| `RNA_JUNCTION` | 1,052 | Genome-screened 31-mers from selected transcripts and recurrent recount3 junctions |

Transcript IDs, region coordinates, and output order are specified in `tools/dev/support/assay_reference.cpp`. The accompanying `.fai` indexes the checked-in FASTA.

Transcript exons are assembled in transcript (5'-to-3') order. Negative-strand exons are reverse-complemented individually before concatenation, so generated junction candidates span the actual exon boundaries.

The junction panel also includes recurrent splice junctions from Snaptron's `srav3h` recount3-derived human compilation. The snapshot is limited to the selected GENCODE v49 gene spans and records each row's transcript owner. The builder counts a sample as supporting a junction only when its Snaptron read support is at least 3, then requires support in at least 3 distinct RNA-seq study accessions. It constructs strand-correct 31-mers from the intron coordinates and subjects them to the same canonicalization, owner-conflict removal, and whole-hg38 screening as annotation-derived candidates.

The 20-sample training cohort spans seven studies. It was selected from samples supporting a recurrent GAPDH junction, so it is a pinned marker-discovery cohort, not a representative cohort or validation set. Known fixture runs `SRR554369`, `SRR16559779`, and `SRR2876096`, studies `PRJNA774147` and `PRJNA283282`, and all listed ENCODE fixture files are not in the cohort.

Junction owner indices are positions in the builder's transcript list. The builder rejects more than 64 owners because the detector stores transcript support in a `uint64_t` bitmask.

## Genomic region quality audit

Region coordinates in `assay_reference.cpp` are hg38/GRCh38 coordinates interpreted as 0-based, half-open intervals. The 11 promoter, 14 intron-control, and 7 genome-backbone intervals were checked against ENCODE's released [GRCh38 blacklist annotation](https://www.encodeproject.org/annotations/ENCSR636HFF/) ([file ENCFF356LFX](https://www.encodeproject.org/files/ENCFF356LFX/)), labeled `ENCODE4_GRCh38_blacklist`. The BED3 file contains 910 intervals on 24 primary chromosomes; its recorded MD5 `393688b4f06c9ce26165d47433dd8c37` and independently computed SHA-256 `a9d086ce90ca67f933b29adfbff56ea768bbce2ec4b0d51e2d405e5a1d61bb56` matched the downloaded file. The overlap was zero intervals and zero bases across all 32 reference regions, so no current coordinate was removed or changed.

The separately downloaded [Boyle-Lab hg38 blacklist v2](https://github.com/Boyle-Lab/Blacklist) was a distinct 5,867-byte, 636-row file (SHA-256 `c92e763af17271446194991e71917ac220593a5a3d40a06667be24178ef08cf2`) and also had zero overlap. It was not substituted for the released ENCODE annotation.

The [Umap/Bismap track hub](https://bismap.hoffmanlab.org/trackhub/index.html) identifies its hg38 tracks as GRCh38 and its current data as Umap v1.1.0. The Umap single-read BED6 tracks cover k=24, 36, 50, and 100; the Bismap tracks separately model C-to-T and G-to-A conversion. The hg38 hub contains only chr1-22, X, and Y: its documentation says haplotypes and unlocalized/unplaced contigs were omitted, unlike the builder's full hg38 FASTA. The documentation describes the updated BED tracks as 0-based and non-overlapping, but the k=36 and k=50 files served for this audit report `Last-Modified: 2020-02-25`, which predates that update. Treat these scores as a screening comparison, not as an exact uniqueness guarantee for the builder's genome.

For each region, the table reports the fraction of possible read starts wholly inside the region that fall in unique-start intervals. Bismap k=36 requires a start to be unique in both conversion tracks.

| Region class | Umap k=36 | Umap k=50 | Bismap k=36, both conversions |
| --- | ---: | ---: | ---: |
| `ATAC_PROMOTER` (11) | 87.3–100% | 92.4–100% | 81.0–100% |
| `DNA_INTRON_CTRL` (14) | 91.7–96.8% | 94.4–98.9% | 0–92.2% |
| `GENOME_BACKBONE` (7) | 92.7–98.1% | 97.3–99.3% | 0–94.2% |

The lowest Umap values are for the RPLP0 promoter (87.3% at k=36; 92.4% at k=50); all intron controls exceed 91% at k=36. Bismap values are substantially lower for many genomic controls, as expected for conversion-aware mappability, and are not a suitable filter for the detector's ordinary DNA/ATAC markers. The detector indexes 17-mers, whereas the available Umap tracks start at k=24, and the track assembly omits contigs present in the builder input. Therefore neither track set was used to trim the checked-in reference; an exact mappability filter would need to use the detector's k-mer length and the same full genome input.

No raw third-party resource is checked in. ENCODE's [data-use policy](https://www.encodeproject.org/help/citing-encode/) permits external users to download and analyze ENCODE data and publish results without restrictions, but the file record does not separately spell out redistribution of the BED bytes. The Umap/Bismap data pages and track hub do not state redistribution terms. The separate Boyle-Lab blacklist repository lists GPL-3.0 but provides no distinct data-file grant; it was not used for the audit. The exact Umap/Bismap tracks assessed were:

| Track | SHA-256 |
| --- | --- |
| [Umap hg38 k=36 BED6](https://bismap.hoffmanlab.org/trackhub/hg38/k36.Unique.Mappability.bb) | `f65ea09490687f21eb172d014202a17804d2995c108a057e0c7e62a142709631` |
| [Umap hg38 k=50 BED6](https://bismap.hoffmanlab.org/trackhub/hg38/k50.Unique.Mappability.bb) | `c613f39cde080615463e85d7543b2b406588948fb48bded439e6e0d415e63815` |
| [Bismap hg38 k=36 C-to-T BED6](https://bismap.hoffmanlab.org/trackhub/hg38/k36.C2T-Converted.bb) | `3e52a7492721b0a600852cce15cfa2f7bb99a473f8fe874b36c487e15ba00c8e` |
| [Bismap hg38 k=36 G-to-A BED6](https://bismap.hoffmanlab.org/trackhub/hg38/k36.G2A-Converted.bb) | `bb306cb44957efebfe5665aa129415825c30005b9515ecdf0a7041727cc6e879` |

## Source files

Use the original compressed files; the checksums apply to the `.gz` files:

| Source | SHA-256 |
| --- | --- |
| [UCSC hg38 genome](https://hgdownload.soe.ucsc.edu/goldenPath/hg38/bigZips/hg38.fa.gz) | `c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4` |
| [GENCODE v49 annotation](https://ftp.ebi.ac.uk/pub/databases/gencode/Gencode_human/release_49/gencode.v49.annotation.gtf.gz) | `d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4` |

The checked-in recount3 snapshot and cohort are separately checksum-pinned by the builder:

| Source | Description |
| --- | --- |
| [Snaptron `srav3h` junction snapshot](../../data/assay-reference/recount3_srav3h_junctions.tsv) | Human hg38 intron rows and per-sample read support from the recount3-derived SRA v3 collection |
| [Pinned sample cohort](../../data/assay-reference/recount3_srav3h_samples.tsv) | Rail IDs mapped to run, study, and library-strategy accessions |
| [Reference builder and snapshot updater](../../tools/dev/build_assay_reference.cpp) | Requeries the documented Snaptron API and annotates rows with unique selected-gene owners |

Snaptron documentation: [data sources](https://snaptron.cs.jhu.edu/data.html), [query API](https://snaptron.cs.jhu.edu/wsi.html), and [sample metadata](https://snaptron.cs.jhu.edu/metadata.html). The full junction source is very large; the project pins a compact query over the selected genes and fixed sample IDs instead of downloading it.

## Rebuild

From the repository root, with the source files in `out/`:

```bash
cmake --build out/build --target spring-build-assay-reference
out/build/spring-build-assay-reference \
  --genome out/hg38.fa.gz \
  --annotation out/gencode.v49.annotation.gtf.gz \
  --recurrent-junctions data/assay-reference/recount3_srav3h_junctions.tsv \
  --recurrent-samples data/assay-reference/recount3_srav3h_samples.tsv \
  --output out/rebuilt_assay_reference.fa
```

The tool extracts the recorded regions, assembles transcripts in strand-aware order, applies the study-level recurrence filter, generates canonical 31-mer candidates, excludes candidates shared between owners or found on either genome strand, and sorts the remaining junctions. It checks all input checksums and the generated reference SHA-256. An existing output is not overwritten.

The pinned reference FASTA SHA-256 is `870d35a5cff4796ae1c737504f797ad565e158fbf1eddf2d1ca7442678f547a9`. The recount3 junction and sample inputs are pinned to `5c0d46d369f9aacc5ea4eb4225a595bad3bf1b4ffb1a346dfd71b7e82eebc4b8` and `2382b10460b858093eae55e119b8c7fdcc335ffdd1d4d5d53168bbc17af0003c`, respectively.

Genome screening defaults to the reported hardware thread count minus one, with a minimum of one; use `--threads` to override. More threads use more memory. Genome decompression and interval extraction remain sequential.

To prepare a reviewed replacement source snapshot, run the builder in update mode with the pinned annotation and sample cohort, writing to a new path. Its HTTPS implementation uses WinHTTP on Windows, NSURLSession on macOS, and the vendored OpenSSL HTTP client on Linux; responses are limited to 1 MiB. An existing output is replaced only with `--force`. Review the diff and update the pinned checksums only when intentionally refreshing the source:

```bash
cmake --build out/build --target spring-build-assay-reference
out/build/spring-build-assay-reference --update-recount3 \
  --annotation out/gencode.v49.annotation.gtf.gz \
  --recurrent-samples data/assay-reference/recount3_srav3h_samples.tsv \
  --output out/recount3_srav3h_junctions.tsv
```
