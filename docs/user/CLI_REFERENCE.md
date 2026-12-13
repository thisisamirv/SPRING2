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
```

Preview:

```bash
spring2 --preview -i <archive.sp> [--audit]
```

## General Options

- `-h`, `--help`: show command-line help
- `-V`, `--version`: print version information
- `-o`, `--output <arg>`: output archive or restored output path(s)
- `-t`, `--threads <arg>`: number of worker threads
- `-m`, `--memory <arg>`: approximate memory budget in GB; `0` disables the thread-cap limit (auto compression routing still uses detected free RAM)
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
- `-y`, `--assay <arg>`: select assay mode
- `-b`, `--cb-len <arg>`: cellular barcode length for sc-RNA R1 CB-prefix stripping (ignored for `sc-bisulfite`; also ignored when `--I1` is present)
- `-r`, `--compression-route <auto|memory|disk>`: advanced compression routing override (`auto` is the default planner)
- `-w`, `--tmp-dir <arg>`: advanced directory for disk-path workspaces (`.work-tmp` / `.grouped-tmp`); default is beside the output archive
- `-a`, `--audit`: run post-compression verification

## Decompression Options

- `-d`, `--decompress`: decompression mode
- `-i`, `--input <arg>`: input archive path
- `-a`, `--audit`: run a full in-memory archive integrity audit before writing outputs
- `-u`, `--unzip`: force plain-text output even if the original input was gzipped

## Preview Options

- `-p`, `--preview`: inspect archive metadata without writing outputs
- `-i`, `--input <arg>`: input archive path
- `-a`, `--audit`: perform full in-memory archive integrity audit

## Quality Mode Forms

- `-q lossless`
- `-q ill_bin`
- `-q binary <thr> <high> <low>`

## Assay Choices

- `auto`
- `dna`
- `rna`
- `atac`
- `bisulfite`
- `sc-rna`
- `sc-atac`
- `sc-bisulfite`

## Environment Variables

Compression-time tuning (unset keeps defaults):

- `SPRING2_REORDER_SHIFT_STEP`: positive integer shift search step (`1` = 1 bp). Default is 2 for reads longer than 100 bp, otherwise 1.
- `SPRING2_MAX_REORDER_SHIFT`: nonnegative `maxshift` cap (`0` = uncapped at `readlen/2`). Default cap is 50. Invalid values are ignored.

See [Compression Guide](COMPRESSION.md) for examples.

## Output Naming Notes

- For paired-end or grouped archives, `-o prefix` expands to lane-specific suffixes such as `.R1`, `.R2`, and (when present) `.R3`, `.I1`, and `.I2`.
- Explicit full output paths can still be passed for each mate or lane.
- Generated defaults and prefixes append `.gz` when the original stream was gzipped (unless `--unzip` is set). Explicit paths ending in `.gz` write gzipped restored output.

## See Also

- [Compression Guide](COMPRESSION.md)
- [Decompression Guide](DECOMPRESSION.md)
- [Archive Inspection](ARCHIVE_INSPECTION.md)
