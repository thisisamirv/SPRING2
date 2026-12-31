# Backward-compatibility archive fixtures

Frozen archives that the **current** SPRING2 binary must still decompress, preview, and (when applicable) audit and stream.

## Layout

- `manifest.tsv` — one row per fixture (tab-separated). Integration tests load this file and run the listed checks. Archive paths are relative to this directory; reference-input paths are relative to `data/fixtures/`.
- `legacy/` — original Spring (SPRING1) archives with a `.spring` extension.
- `<creator_version>/` — SPRING2 `.sp` goldens minted by that creator version, named by assay (for example `dna_se_fastq.sp`, `bisulfite_pe_fastq.sp`, `sc_rna.sp`). Never regenerate an older directory with a newer binary.

The fixture set retains major/minor releases with patch version zero; patch-release archives are not included.

## Minting a new SPRING2 golden set

Before tagging a release (or whenever on-disk archive layout changes in a backward-compatible way you still want locked):

The tool currently uses removed assay-specific compression flags and must be updated before it can mint SPRING2 2.0 fixtures.

```bash
cmake --build out/build --target spring-mint-fixtures
out/build/spring-mint-fixtures --spring2 path/to/spring2
```

That writes assay-specific `data/mint/<VERSION>/` archives with `-t 1` and explicit `-y <assay>`, then upserts the matching manifest rows. Commit the new directory and the updated `manifest.tsv`. Historical `data/mint/<old_version>/` trees are frozen fixtures — do not remint them with a newer binary.

Current SPRING2 cases:

| Archive | Assay | Inputs |
| --- | --- | --- |
| `dna_se_fastq.sp` | dna | `fixture_4.fastq` |
| `dna_pe_fastq.sp` | dna | `fixture_4.fastq` + `fixture_8.fastq` |
| `dna_se_fasta.sp` | dna | `fixture_2.fasta` |
| `bisulfite_pe_fastq.sp` | bisulfite | `fixture_10_R*.fastq.gz` |
| `sc_atac.sp` | sc-atac | `fixture_11` R1/R2/R3/I1 |
| `sc_rna.sp` | sc-rna | `fixture_12` R1/R2/I1/I2 |
| `sc_bisulfite_pe_fastq.sp` | sc-bisulfite | `fixture_13_R*.fastq.gz` |

## Rules

1. Do **not** overwrite historical `data/mint/<old_version>/` trees or rewrite `data/mint/legacy/` with a newer compressor.
2. Adding a fixture means the current decompress path must restore the listed reference bytes (newline-normalized for plain text; gzip-decoded when `refs_gzipped=1`).
3. Parser-only coverage (format 0/1/2, creator semver gates) stays in `tests/unit/archive_unit_tests.cpp` (metadata/version cases).
4. Legacy / historical archive decompress coverage lives only in `tests/integration/archive_integration_tests.cpp` (compat harness; do not re-add one-off fixture tests elsewhere).
