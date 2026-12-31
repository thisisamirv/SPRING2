# SPRING2 Archive Inspection

Use preview to inspect an archive without writing restored FASTQ or FASTA files:

```bash
spring2 --preview --input archive.sp
```

Preview shows the archive and creator versions, original input names, read counts, compression information, and whether read order, IDs, and qualities were preserved. It also shows any note added with `--note` and information about originally gzipped or BGZF-compressed inputs.

When compression finds SRR, ERR, or DRR run accessions in read headers, preview lists the distinct accessions. This is header-derived metadata, not a verified lookup or an assay classification. Archives without recorded accessions do not show the field.

Add `--fetch-metadata` (or `-fm`) to retrieve metadata for each recorded accession from the European Nucleotide Archive (ENA):

```bash
spring2 --preview --fetch-metadata archive.sp
```

The fetched fields follow the ordinary preview. For example, for an archive of the paired-end run `ERR046047` (preview lines omitted with `...`):

```text
SPRING2 Archive Metadata Preview:
--------------------------------
...
Sequence Read Archive (SRA) Number: ERR046047
Original Input 1:  ERR046047_1.fastq
Original Input 2:  ERR046047_2.fastq
Mode:              Paired-end
...
--------------------------------
Run Accession:        ERR046047
Library Strategy:     WGS
Library Source:       GENOMIC
Library Selection:    RANDOM
Library Layout:       PAIRED
Experiment Title:     Illumina Genome Analyzer II paired end sequencing
Species:              Saccharomyces cerevisiae
Sequencing Platform:  ILLUMINA
Instrument Model:     Illumina Genome Analyzer II
Sample Alias:         4WAY_Diploid_Wine_R1_F6_T1-sc-2011-01-25-1021217
Sample Description:
Sample Title:
Study Title:          Rapid_high_resolution_QTL_mapping_in_yeast
Submission Accession: ERA051717
```

Fields that ENA leaves blank are shown without a value. JSON output keeps ENA's field names, such as `run_accession` and `scientific_name`.

This requires a recorded accession and network access. The command fails if a lookup fails or ENA has no matching record. It does not modify the archive. Fetching is not available with `--audit`. Normal preview never contacts ENA. Windows uses WinHTTP and macOS uses NSURLSession. On Linux, SPRING2 loads libcurl at runtime when it supports HTTPS; otherwise it loads its installed OpenSSL metadata module, which requires OpenSSL 3 shared libraries. If neither backend is available, metadata fetching fails with an error.

The archive format is shown as `legacy` for original SPRING archives, or as a number for SPRING2 archives. For grouped archives, the displayed format belongs to the primary read member; other members can use different formats. See the [Archive Format Specification](../dev/ARCHIVE_MAINTENANCE.md) for details.

## Assay detection

Add `--assay` (or `-y`) to show the recorded or detected assay:

```bash
spring2 --preview --assay archive.sp
```

For archives with a recorded assay, SPRING2 reports it directly. Otherwise, it samples a read block and reports a detected assay with a confidence estimate, or `unknown` when evidence is weak or conflicting. A specialty call must score at least 40 and lead the next class by at least 15; these are heuristic thresholds, not probabilities. `unknown` means unclassified, not genomic DNA: absence of RNA junctions, ATAC adapters, promoter k-mers, or nucleotide depletion is not positive evidence for DNA. Intron-heavy single-nucleus RNA can remain unknown when junction, exon, and tail evidence is sparse. Promoter k-mer hits are supporting evidence only; they do not measure TSS enrichment or fragment periodicity. Detection is not proof of assay identity: stripped IDs or missing lanes can affect the result, and a sample from an unordered archive need not represent the original first reads. Some shared data may still need to be read or decoded in full, so sampling is not a hard memory or I/O limit.

Ordinary preview does not show an assay, and new archives do not record one or use assay-specific compression.

## Audit Mode

Add `--audit` (or `-a`) to check archive integrity instead of displaying the normal preview:

```bash
spring2 --preview --audit archive.sp
```

An audit checks stored integrity information and reconstructs the records to verify the checks that are available. It inspects the full archive, so it can take significant time. Use `--threads` (or `-t`) to limit parallel work during an audit, including audits requested during compression or decompression. Actual parallelism depends on the archive's layout.

Results are:

| Result | Meaning | Exit code |
| --- | --- | --- |
| `VERIFIED` | All verifiable record checks matched. | 0 |
| `SKIPPED` | Some necessary checksums are missing, or no record checks can be performed. | 0 |
| `FAILED` | An integrity check failed or the archive could not be read. | 1 |

Container integrity is reported separately. An exit code of 0 does **not** guarantee that the archive was verified: check the reported status. Some checks may be unavailable, for example when read order was stripped.

`--assay` and `--audit` can be used together. Assay detection and the full audit run sequentially; sampling does not shorten the audit.

## Machine-Readable Output

Add `--json` (or `-j`) to preview or audit for JSON output:

```bash
spring2 --preview --json archive.sp | jq '.reads.total_records'
spring2 --preview --audit --json archive.sp | jq --exit-status '.status == "verified"'
spring2 --preview --assay --json archive.sp | jq '.assay'
```

The audit status is `verified`, `skipped`, or `failed`. Check the status rather than relying only on the command's exit code. The optional `assay` object reports its type, confidence, and whether it was `recorded` or `detected`. Preview JSON includes a `sra_accessions` array only when accessions were recorded. With `--fetch-metadata`, `sra_metadata` is an array of objects containing the fetched fields, one per accession.

Successful JSON mode writes one document to standard output. Some command-line errors can still produce plain text. The document includes a `schema_version` and `command` (`preview` or `audit`). Fields may be added within a schema version; removing a field or changing its meaning changes the version. Values that do not apply are `null`, while `assay` is present only when requested. Inspection errors produce a JSON error document and a nonzero exit code; failed audits report `"status": "failed"`.

## See Also

- [Decompression Guide](DECOMPRESSION.md)
- [CLI Reference](CLI_REFERENCE.md)
