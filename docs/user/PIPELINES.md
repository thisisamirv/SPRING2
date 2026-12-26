# SPRING2 Pipelines

Use `-` for one compression input lane or the decompression archive input, and
`-o -` for standard output:

```bash
gzip -dc reads.fastq.gz | spring2 -c -R1 - -o reads.sp
spring2 -d -i reads.sp -o - | downstream-tool
```

Stdin can contain plain or gzip-compressed FASTA/FASTQ for compression, or an
archive for decompression. Supply `-o` explicitly with stdin. At most one input
lane may be stdin. Stdout decompression supports single-end archives only;
paired and grouped archives require file outputs. Restored stdout is always
plain text, even when the input was gzip-compressed. Archive output is binary.
Stdout cannot be a terminal. Preview and update do not accept streams.

Streams are staged in temporary files, not processed in real time. Allow space
for the entire stream and any normal work files; the system temporary directory
is used unless compression specifies `--tmp-dir`. The archive records a
temporary input name for a stdin lane, so specify output names when restoring.
Temporary files are removed on normal completion and handled errors, but
forced termination can leave them behind. Diagnostics and progress go to stderr
when streams are in use. A broken output pipe causes a nonzero exit; a receiver
may already have received partial output. On Windows, use `cmd.exe` or
PowerShell 7.4+ for byte-preserving native pipelines and redirection.
