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
| [Snapshot updater](../../tools/dev/update_recount3_junction_snapshot.py) | Requeries the documented Snaptron API and annotates rows with unique selected-gene owners |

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

To prepare a reviewed replacement source snapshot, run the updater with the pinned annotation and sample cohort, writing to a new path. Review the diff and update the pinned checksums only when intentionally refreshing the source:

```bash
python tools/dev/update_recount3_junction_snapshot.py \
  --annotation out/gencode.v49.annotation.gtf.gz \
  --samples data/assay-reference/recount3_srav3h_samples.tsv \
  --output out/recount3_srav3h_junctions.tsv
```
