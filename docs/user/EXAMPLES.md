# SPRING2 End-to-End Examples

Compression uses the same general pipeline for all sequencing datasets.
Replace the example filenames with your own inputs.

## Paired-End Reads

```bash
spring2 -c \
  --R1 reads_R1.fastq.gz \
  --R2 reads_R2.fastq.gz \
  --threads 16 \
  --memory 16 \
  --note "sample=01" \
  -o sample.sp

spring2 --preview -i sample.sp

spring2 -d -i sample.sp -o restored_R1.fastq.gz restored_R2.fastq.gz
```

## Grouped Reads and Index Lanes

Use grouped mode when a run includes paired reads plus read-3 and index lanes.
Decompression restores the lanes from one archive.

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

The generated output names have `.R1.gz`, `.R2.gz`, `.R3.gz`, `.I1.gz`,
and `.I2.gz` suffixes because the inputs were gzipped.

## FASTA

```bash
spring2 -c --R1 contigs.fasta -o contigs.sp
spring2 --preview -i contigs.sp
spring2 -d -i contigs.sp -o contigs_restored.fasta
```

## Verification-Focused Workflow

Combine compression-time audit and later preview-time audit to validate an
archive for transfer or storage.

```bash
spring2 -c \
  --R1 archive_R1.fastq.gz \
  --R2 archive_R2.fastq.gz \
  --audit \
  -o archival_copy.sp

spring2 --preview --audit -i archival_copy.sp
```

## See Also

- [Usage Guide](USAGE.md)
- [Compression Guide](COMPRESSION.md)
- [Decompression Guide](DECOMPRESSION.md)
- [Quality Modes](QUALITY_MODES.md)
- [CLI Reference](CLI_REFERENCE.md)
