# Assay Reference

SPRING2 embeds `data/assay-reference/ref_hg38_gencode49.fa` for optional
`--preview --assay` detection. New archives do not use it for compression.
Detection is heuristic, not proof of assay identity; see
[Archive Inspection](../user/ARCHIVE_INSPECTION.md#assay-detection).

## Reference contents

The FASTA contains 685 records, in this order:

| Block | Records | Description |
| --- | ---: | --- |
| `RNA_EXON` | 11 | Sequences assembled from selected GENCODE transcripts |
| `ATAC_PROMOTER` | 11 | Strand-aware 2,000 bp promoter regions |
| `DNA_INTRON_CTRL` | 14 | 200 kb control regions |
| `GENOME_BACKBONE` | 7 | 400 kb genomic regions |
| `RNA_JUNCTION` | 642 | Genome-screened 31-mers from eight transcripts |

Transcript IDs, region coordinates, and output order are specified in
`tools/dev/build_assay_reference.py`. The accompanying `.fai` indexes the
checked-in FASTA.

**Historical ordering:** Negative-strand exons are reverse-complemented
individually but concatenated in ascending genomic order. Junction candidate
offsets use strand-ordered exon lengths on those assembled sequences, so
negative-strand candidates are not guaranteed to span actual exon boundaries.
The rebuild preserves this behavior for byte compatibility; it does not
correct the transcript sequences or junctions.

## Source files

Use the original compressed files; the checksums apply to the `.gz` files:

| Source | SHA-256 |
| --- | --- |
| [UCSC hg38 genome](https://hgdownload.soe.ucsc.edu/goldenPath/hg38/bigZips/hg38.fa.gz) | `c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4` |
| [GENCODE v49 annotation](https://ftp.ebi.ac.uk/pub/databases/gencode/Gencode_human/release_49/gencode.v49.annotation.gtf.gz) | `d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4` |

## Rebuild

From the repository root, with the source files in `out/`:

```bash
python tools/dev/build_assay_reference.py \
  --genome out/hg38.fa.gz \
  --annotation out/gencode.v49.annotation.gtf.gz \
  --output out/rebuilt_assay_reference.fa
```

The script extracts the recorded regions, generates canonical 31-mer
candidates, excludes candidates shared between transcripts or found on either
genome strand, and sorts the remaining junctions. It checks both source
checksums and the output SHA-256
`ce308bc51384fe00b4ab2055e9a1a7a84cff6e087df2936765fbf8a7c1ba89da`.
An existing output is not overwritten.

NumPy is optional but speeds up genome screening
(`python -m pip install numpy`). With NumPy, screening defaults to available CPU
threads minus one, with a minimum of one; use `--threads` to override. More
threads use more memory. Without NumPy, screening is single-threaded. Genome
decompression and interval extraction remain sequential.
