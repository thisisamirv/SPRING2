# SPRING2 CLI Reference

This page lists the main command-line options by mode.

## General Syntax

Compression:

```bash
spring2 -c --R1 <input_R1> [--R2 <input_R2>] [--R3 <input_R3>] [--I1 <input_I1>] [--I2 <input_I2>] [-o <archive.sp>]
```

Decompression:

```bash
spring2 -d -i <archive.sp> [-o <outputs...>] [--unzip]
# or: spring2 -d <archive.sp> [-o <outputs...>] [--unzip]
```

Upgrade:

```bash
spring2 --upgrade -i <old.sp> -o <new.sp> [-t <threads>] [-m <GB>]
```

Preview:

```bash
spring2 --preview -i <archive.sp> [--assay] [--audit] [--json]
# or: spring2 --preview <archive.sp> [--assay] [--audit] [--json]
```

## General Options

- `-h`, `--help`: show command-line help
- `-V`, `--version`: print version information
- `-o`, `--output <arg>`: output archive or restored output path(s)
- `-t`, `--threads <arg>`: number of worker threads (`1..512`; default `min(max(1, hw_threads - 1), 16)`)
- `-m`, `--memory <arg>`: strict tracked-heap budget in GB; also caps threads at about 1 GB per worker. `0` uses detected available RAM; threads may be reduced to reserve stack space. OS/runtime memory is outside this budget
- `-v`, `--verbose [info|debug]`: logging level

## Compression Options

- `-c`, `--compress`: compression mode
- `-R1`, `--R1 <arg>`: required read-1 input
- `-R2`, `--R2 <arg>`: optional read-2 input; enables paired-end mode
- `-R3`, `--R3 <arg>`: optional read-3 input; requires `--R2`
- `-I1`, `--I1 <arg>`: optional index-read-1 input; currently requires `--R2`
- `-I2`, `--I2 <arg>`: optional index-read-2 input; requires `--I1`
- `-l`, `--level <arg>`: compression level `1..9`
- `-s`, `--strip <arg>`: discard one or more of `i`, `o`, `q`
- `-q`, `--qmod ...`: quality storage mode
- `-n`, `--note <arg>`: store a custom note in archive metadata
- `-r`, `--compression-route <auto|memory|disk>`: advanced compression routing override (`auto` is the default planner)
- `-w`, `--tmp-dir <arg>`: advanced directory for disk-path workspaces (`.work-tmp` / `.grouped-tmp`); default is beside the output archive. With `-w`, the workspace is named `<archive filename>.<hash of the archive's absolute path>.work-tmp` so concurrent runs sharing one directory do not collide
- `-a`, `--audit`: run post-compression verification

## Decompression Options

- `-d`, `--decompress`: decompression mode
- `-i`, `--input <arg>`: input archive path (optional when the archive is given as a positional argument)
- `-a`, `--audit`: run a full in-memory archive integrity audit before writing outputs
- `-u`, `--unzip`: force plain-text output even if the original input was gzipped

## Upgrade Options

- `--upgrade`: audit, decode, recompress, and verify an archive using the current writer. The source remains unchanged; the output must not already exist.
- `-i`, `--input <arg>` and `-o`, `--output <arg>`: exactly one source and one distinct destination archive
- `-t`, `--threads`, `-m`, `--memory`, `-l`, `--level`, `-r`, `--compression-route`, and `-w`, `--tmp-dir`: use compression's thread, budget, level, route, and workspace settings

The memory budget applies to the compression phase as it does for `--compress`;
the audit, decoding, verification, OS/runtime memory, and temporary files are
not hard-limited by it. Upgrade always audits both archives and reports
unavailable checks as skipped. It fails if grouped lane alignment cannot be
established. See [Decompression Guide](DECOMPRESSION.md#upgrading-archives)
for fidelity and workspace details.

## Preview Options

- `-p`, `--preview`: inspect archive metadata without writing outputs
- `-i`, `--input <arg>`: input archive path (optional when the archive is given as a positional argument)
- `-y`, `--assay`: report the recorded assay, or detect it from one decoded read block; can be combined with `--audit`
- `-a`, `--audit`: verify the archive instead of printing metadata: container integrity plus record digests, reported as `VERIFIED`, `SKIPPED` or `FAILED` (exit code 1 on `FAILED`)
- `-j`, `--json`: print the metadata (or, with `--audit`, the audit result) as one JSON document on stdout; `-v` logging is ignored so stdout stays a single document. See [Archive Inspection](ARCHIVE_INSPECTION.md#machine-readable-output)

## Quality Mode Forms

- `-q lossless`
- `-q ill_bin`
- `-q binary <thr> <high> <low>`

## Environment Variables

Compression-time tuning (unset keeps the auto `--level` / read-length policy):

- `SPRING2_REORDER_SHIFT_STEP`: positive integer shift search step (`1` = 1 bp).
- `SPRING2_MAX_REORDER_SHIFT`: nonnegative `maxshift` cap (`0` = uncapped at `readlen/2`). Invalid values are ignored.
- `SPRING2_REORDER_CHUNK_SIZE`: absolute reorder chunk-size override (testing).

See [Compression Guide](COMPRESSION.md) for examples.

## Output Naming Notes

- For paired-end or grouped archives, `-o prefix` expands to lane-specific suffixes such as `.R1`, `.R2`, and (when present) `.R3`, `.I1`, and `.I2`.
- Explicit full output paths can still be passed for each mate or lane.
- Generated defaults and prefixes append `.gz` when the original stream was gzipped (unless `--unzip` is set). Explicit paths ending in `.gz` write gzipped restored output.

## See Also

- [Compression Guide](COMPRESSION.md)
- [Decompression Guide](DECOMPRESSION.md)
- [Archive Inspection](ARCHIVE_INSPECTION.md)
