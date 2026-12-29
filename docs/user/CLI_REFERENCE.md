# SPRING2 CLI Reference

This page lists the main command-line options by mode.

## General Syntax

Select exactly one mode: `--compress`, `--decompress`, `--update`, or `--preview`.

Compression:

```bash
spring2 --compress --R1 <input_R1> [--R2 <input_R2>] [--R3 <input_R3>] [--I1 <input_I1>] [--I2 <input_I2>] [--output <archive.sp>]
```

Decompression:

```bash
spring2 --decompress --input <archive.sp> [--output <outputs...>] [--unzip]
# or: spring2 --decompress <archive.sp> [--output <outputs...>] [--unzip]
```

Update:

```bash
spring2 --update --input <archive.sp> [--output <new.sp>] [--format] [compression options]
```

Preview:

```bash
spring2 --preview --input <archive.sp> [--assay] [--fetch-metadata] [--audit] [--json]
# or: spring2 --preview <archive.sp> [--assay] [--fetch-metadata] [--audit] [--json]
```

## General Options

- `-h`, `--help`: show command-line help
- `-V`, `--version`: print version information
- `-o`, `--output <arg>`: output archive or restored output path(s); not valid with preview
- `-t`, `--threads <arg>`: number of worker threads (`1..512`). By default, SPRING2 leaves one CPU core free and uses at most 16 workers; if the hardware thread count is unavailable, it uses 8. Memory limits and some operations may reduce the worker count.
- `-m`, `--memory <arg>`: nonnegative memory budget in GB (1 GB = 1024³ bytes; default `0`). During compression, this limits tracked heap allocations and estimated thread stacks, not total process memory or temporary disk. `0` uses detected available memory as headroom; compression fails if it cannot be detected. A positive value also caps compression, decompression, and update threads at approximately one per GB, with a minimum of one.
- `-v`, `--verbose [info|debug]`: logging level; `--verbose` alone selects `info`

## Pipelines

Use `-` for standard input or output. See the [Pipelines Guide](PIPELINES.md)
for examples and restrictions.

## Compression Options

- `-c`, `--compress`: compression mode
- `-R1`, `--R1 <arg>`: required read-1 input
- `-R2`, `--R2 <arg>`: optional read-2 input; enables paired-end mode
- `-R3`, `--R3 <arg>`: optional read-3 input; requires `--R2`
- `-I1`, `--I1 <arg>`: optional index-read-1 input; currently requires `--R2`
- `-I2`, `--I2 <arg>`: optional index-read-2 input; requires `--I1`
- `-l`, `--level <arg>`: compression level `1..9` (default `6`); controls read-reordering search and can influence gzip restoration
- `-s`, `--strip <arg>`: discard identifiers (`i`), original order (`o`), or quality scores (`q`); combine letters, for example `--strip io`
- `-q`, `--qmod ...`: quality storage mode (default `lossless`); see [Quality Mode Forms](#quality-mode-forms)
- `-n`, `--note <arg>`: store a custom note in archive metadata
- `-r`, `--compression-route <auto|memory|disk>`: advanced compression routing override (`auto` is the default planner)
- `-w`, `--tmp-dir <arg>`: directory for disk-path and pipeline workspaces; disk-path workspaces default to beside the output archive, and pipeline workspaces default to the system temporary directory. Disk-path workspace names include a hash of the archive's absolute path when `-w` is set
- `-a`, `--audit`: run post-compression verification; unavailable checks are skipped

## Decompression Options

- `-d`, `--decompress`: decompression mode
- `-i`, `--input <arg>`: input archive path (optional when the archive is given as a positional argument)
- `-a`, `--audit`: run a full in-memory archive integrity audit before writing outputs
- `-uz`, `--unzip`: force plain-text output even if the original input was gzipped or an explicit output name ends in `.gz`

## Update Options

- `-u`, `--update`: update one archive; when `--output` is omitted or names the input, replace it in place after verification
- `-f`, `--format`: convert an archive using the current writer; required to recompress older archives
- `-an`, `--accession-number`: sample preserved read IDs and add discovered SRR/ERR/DRR accessions
- `-i`, `--input <arg>` and `-o`, `--output <arg>`: source and optional destination; a different destination must not exist
- `-n`, `--note <arg>`: change the note without recompression; pass an empty string to clear it
- `-l`, `--level`, `-s`, `--strip`, `-q`, `--qmod`, `-r`, `--compression-route`, `-w`, `--tmp-dir`, `-t`, `--threads`, `-m`, `--memory`, and `-v`, `--verbose`: use the corresponding compression settings
- `-a`, `--audit`: run full source and output audits; with no changes, audit the source only

Without `--format`, changed compression settings recompress current-version archives while preserving their format. Older archives can be audited or have their notes changed without recompression; original SPRING archives require `--format` to add a note. Stripped or binned data cannot be recovered. Grouped recompression fails if lane alignment cannot be established. See [Archive Update Guide](UPDATE.md) for verification and workspace details.

## Preview Options

- `-p`, `--preview`: inspect archive metadata without writing outputs
- `-i`, `--input <arg>`: input archive path (optional when the archive is given as a positional argument)
- `-y`, `--assay`: report the recorded assay, or detect it from one decoded read block; can be combined with `--audit`
- `-fm`, `--fetch-metadata`: fetch ENA metadata for every recorded SRA accession; requires network access and cannot be combined with `--audit`
- `-a`, `--audit`: verify the archive instead of printing metadata: container integrity plus record digests, reported as `VERIFIED`, `SKIPPED` or `FAILED` (exit code 1 on `FAILED`)
- `-j`, `--json`: print preview or audit results as one JSON document on stdout; `-v` logging is ignored. Some command-line errors can still produce plain text. See [Archive Inspection](ARCHIVE_INSPECTION.md#machine-readable-output)

## Quality Mode Forms

- `--qmod lossless`: preserve quality scores (default).
- `--qmod ill_bin`: apply Illumina 8-level binning.
- `--qmod binary <thr> <high> <low>`: map scores at or above `thr` to `high`, and lower scores to `low`. Each value must be an integer from `0` to `94`, with `low <= thr <= high`.

## Environment Variables

Compression-time tuning (unset keeps the auto `--level` / read-length policy):

- `SPRING2_REORDER_SHIFT_STEP`: positive integer shift search step (`1` = 1 bp).
- `SPRING2_MAX_REORDER_SHIFT`: nonnegative `maxshift` cap (`0` = uncapped at `readlen/2`). Invalid values are ignored.
- `SPRING2_REORDER_CHUNK_SIZE`: absolute reorder chunk-size override (testing).

See [Compression Guide](COMPRESSION.md) for examples.

## Output Naming Notes

- For paired-end or grouped archives, `-o prefix` expands to lane-specific suffixes such as `.R1`, `.R2`, and (when present) `.R3`, `.I1`, and `.I2`.
- Explicit full output paths can still be passed for each mate or lane.
- Generated defaults and prefixes append `.gz` when the original stream was gzipped (unless `--unzip` is set). Explicit paths ending in `.gz` write gzipped restored output unless `--unzip` is set; `--unzip` does not rename explicit paths.

## See Also

- [Compression Guide](COMPRESSION.md)
- [Decompression Guide](DECOMPRESSION.md)
- [Archive Inspection](ARCHIVE_INSPECTION.md)
