<!-- markdownlint-disable MD033 MD034 -->
# SPRING2

<p align="center">
  <a href="https://github.com/thisisamirv/SPRING2/actions/workflows/ci.yml">
    <img src="https://github.com/thisisamirv/SPRING2/actions/workflows/ci.yml/badge.svg" alt="CI">
  </a>
  <a href="https://anaconda.org/bioconda/spring2">
    <img src="https://img.shields.io/conda/vn/bioconda/spring2.svg?label=bioconda" alt="bioconda">
  </a>
  <a href="https://spring2.readthedocs.io/">
    <img src="https://readthedocs.org/projects/spring2/badge/?version=latest" alt="Documentation">
  </a>
</p>

<p align="center">
  <img src="docs/assets/icons/logo.png" alt="SPRING2 logo" width="128" />
</p>

SPRING2 is a compressor for FASTQ and FASTA sequencing data, including paired-end data and gzipped FASTQ inputs. It is built on top of the original **[SPRING](https://github.com/shubhamchandak94/SPRING)** project and represents a substantial modernization of that codebase.

> [!TIP]
> SPRING2 substantially modernizes the original SPRING. It upgrades the build system to C++20 and CMake 3.31+, removes the remaining Boost dependency, adds first-class cross-platform support for Linux, macOS, and native Windows builds, and expands the runtime to cover grouped lane archives, preview and audit workflows, richer gzip metadata preservation, cleaner developer and benchmarking tooling, and most importantly, much faster compression and decompression runs.

## Features

- Near-optimal compression for single-end, paired-end, and grouped multi-lane sequencing datasets
- Lossless preservation of reads, quality scores, and identifiers
- Optional lossy quality compression using [Illumina 8-level binning](https://www.illumina.com/documents/products/whitepapers/whitepaper_datacompression.pdf) or binary thresholding
- Automatic FASTQ versus FASTA detection, plain-text versus gzipped input handling, and gzip-aware output restoration
- Pipeline support for compression and single-end decompression using stdin and stdout
- Support for grouped archives with `R1`/`R2` plus optional `R3`, `I1`, and `I2` lanes
- Decompression of assay-specific archives created by SPRING2 1.4.0 and earlier
- Verified `--update` conversion and modification of supported SPRING2 and legacy SPRING archives
- Adaptive memory and disk routing: selects a full in-memory path, or a disk path that may keep MPHF in RAM, use external MPHF, or thread-cap, based on available memory and disk budget
- Preview mode for archive inspection and audit mode for dry-run integrity verification without full decompression
- Optional shared library with a read-side C API (`-DSPRING_BUILD_LIBRARY=ON`) for bindings and downstream tools, see [C API and Library](https://spring2.readthedocs.io/en/latest/user/C_API/)
- Per-member SHA-256 container digests (`integrity.meta`) plus record-level CRC32 verification for lossless archives during decompression and optional post-compression auditing
- Cross-platform builds and CI coverage for Linux, macOS, and native Windows toolchains
- Free for non-profit research and educational use

## Platform Support

SPRING2 is built and validated on:

- **Linux**: x86_64, ARM64
- **macOS**: arm64 and x86_64 (separate release artifacts per architecture)
- **Windows**: x64 via MinGW-w64, MSVC, and ClangCL; ARM64 via MSVC

## Documentation

> [!NOTE]
> 📚 Published documentation, with tips, examples, and full reference is available at:
> <https://spring2.readthedocs.io/>

## Installation

### Conda (bioconda)

If you are using conda environments, install SPRING2 with:

```bash
conda install -c bioconda spring2
```

You can then verify the install:

```bash
spring2 --version
```

### Pre-built Binaries

The easiest way to use SPRING2 is to download pre-built artifacts from the **[Releases](https://github.com/thisisamirv/SPRING2/releases)** page.

Current release artifacts include:

- Linux AppImages (`spring2-linux-*.AppImage`)
- macOS `.app` bundles packaged as zip archives (`spring2-macos-*.app.zip`)
- Windows standalone executables (`spring2-windows-*.exe`)

For platform-specific installation steps, see the [Installation Guide](https://spring2.readthedocs.io/en/latest/user/INSTALLING/).

## Running SPRING2

Current command-line help:

```text
Allowed options:

* General Options:
  -h [ --help ]                   produce help message
  -V [ --version ]                produce version information
  -o [ --output ] arg             output file name
                                    - if not specified, it uses original input
                                      filenames (swapping extension to .sp during
                                      compression)
                                    - decompress with one -o <prefix>:
                                      paired-end writes <prefix>.R1 / .R2;
                                      grouped also adds optional .R3 / .I1 / .I2
                                    - use - for standard input or
                                      output in compression or
                                      decompression (staged on disk)
  -t [ --threads ] arg            number of worker threads (1-512;
                                  default: leave one CPU core free,
                                  up to 16; 8 if unavailable)
  -m [ --memory ] arg (=0)        strict tracked-heap budget in GB; also
                                  caps threads at about 1 GB per worker (0 uses
                                  detected available RAM)
  -v [ --verbose ] [arg (=info)]  logging level: info or debug (default
                                  without -v: progress bar)
--------------------------------------------------------------------------------
* Compression Options:
  -c [ --compress ]               compress
  -R1 [ --R1 ] arg                input read-1 file (required)
  -R2 [ --R2 ] arg                input read-2 file (optional; enables paired-end mode)
  -R3 [ --R3 ] arg                input read-3 file (optional; requires --R2)
  -I1 [ --I1 ] arg                input index-read-1 file (optional; requires --R2)
  -I2 [ --I2 ] arg                input index-read-2 file (optional; requires --I1)
  -l [ --level ] arg (=6)         compression level (1-9) for gzip output
                                  and read-reordering search
  -s [ --strip ] arg              discard data: i (ids), o (order), q (quality)
                                  Example: --strip io to drop ids and order.
  -q [ --qmod ] arg               quality mode: possible modes are
                                    1. -q lossless (default)
                                    2. -q ill_bin (Illumina 8-level binning)
                                    3. -q binary thr high low (binary (2-level)
                                      thresholding, quality binned to high if >=
                                      thr and to low if < thr)
  -n [ --note ] arg               add a custom note to the archive
  -r [ --compression-route ] arg (=auto)
                                  advanced: force compression route
                                  auto | memory | disk (default:
                                  auto)
  -w [ --tmp-dir ] arg            advanced: directory for disk-path
                                  workspaces (.work-tmp /
                                  .grouped-tmp); default is beside
                                  the output archive
  -a [ --audit ]                  enable integrity verification; with --preview,
                                  perform full archive audit
--------------------------------------------------------------------------------
* Decompression Options:
  -d [ --decompress ]             decompress
  -i [ --input ] arg              input archive file (.sp)
  -a [ --audit ]                  run a full archive integrity audit
                                  before writing outputs
  -uz [ --unzip ]                 during decompression, force
                                  plain-text output (and strip .gz
                                  from generated default/prefix names)
--------------------------------------------------------------------------------
* Update Options:
  -u [ --update ]                 update an archive
  -f [ --format ]                 convert to the current archive format
  -i [ --input ] arg              source archive
  -o [ --output ] arg             output archive (default: input)
  -n, -l, -s, -q, -r, -w          compression options
  -a, -t, -m, -v                  audit and resource options
--------------------------------------------------------------------------------
* Preview Options:
  -p [ --preview ]                inspect archive metadata without
                                  decompression
  -i [ --input ] arg              input archive file (.sp)
                                  or pass <archive.sp> positionally
  -y [ --assay ]                  report recorded assay or detect it
                                  from one decoded read block
  -a [ --audit ]                  verify the archive without writing
                                  output (container integrity plus
                                  record digests) instead of
                                  printing metadata; reports
                                  VERIFIED, SKIPPED or FAILED and
                                  exits non-zero on FAILED
  -j [ --json ]                   print the metadata (or, with
                                  --audit, the audit result) as one
                                  JSON document on stdout

For full documentation and examples see: https://spring2.readthedocs.io/
```

### Pipelines

```bash
gzip -dc reads.fastq.gz | spring2 -c -R1 - -o reads.sp
spring2 -d -i reads.sp -o - | downstream-tool
```

Streams are staged on disk. Stdout decompression is limited to single-end
archives. See the [pipeline guide](https://spring2.readthedocs.io/en/latest/user/PIPELINES/)
for requirements and Windows shell guidance.

## Updating Archives

Use `spring2 --update --format --input old.sp --output new.sp --audit` to convert a supported archive with full audits. Omit `--output` to update in place. See the [Archive Update Guide](https://spring2.readthedocs.io/en/latest/user/UPDATE/) for fidelity and workspace details.

## Previewing Archives

Use `spring2 --preview` to inspect archive metadata. **Audit** verifies the
whole archive without writing restored files; assay detection samples one read
block when no assay is recorded.

```bash
# Display metadata preview
spring2 --preview archive.sp

# Report a recorded or detected assay
spring2 --preview --assay archive.sp

# Audit the whole archive; exits 1 if verification fails
spring2 --preview --audit archive.sp
spring2 --preview --audit --assay archive.sp

# Machine-readable output for scripts
spring2 --preview --json archive.sp
spring2 --preview --audit --json archive.sp
```

Example:

```text
SPRING2 Archive Metadata Preview:
--------------------------------
Archive Version:   2.0.0
Archive Format:    2
Sequence Read Archive (SRA) Number: SRR390728
Original Input 1:  file.fastq.gz
Note:              My Note
Mode:              Single-end
Total Read Records:    321055
Compression Ratio: 5.81x (2312 / 398 MB)
Max Read Length:   301 (using short-read encoder)
Preserve Order:    Yes
Preserve IDs:      Yes
Preserve Quality:  Yes
Quality Mode:      Lossless
Compression Level: 6
Use CRLF:          No
--------------------------------
file.fastq.gz Original Compression:
  Profile:         BGZF (Default)
  Format:          BGZF (Block Gzip)
  Block Size:      2185
  Uncompressed Name: file.fastq
  Gzip Header:     FLG=0x4, MTIME=0, OS=255
  Member Count:    102860
  Original Ratio:  5.53x (6382 / 1154 MB)
  Likely Origin:   htslib/samtools/clib
```

The SRA line appears only when an SRR accession was found in an input header.

For a comprehensive list of all options, quality modes, and multi-threaded examples, see the **[Usage Guide](https://spring2.readthedocs.io/en/latest/user/USAGE/)** and **[CLI Reference](https://spring2.readthedocs.io/en/latest/user/CLI_REFERENCE/)**.

## Related

- [Bioinformatics publication](https://academic.oup.com/bioinformatics/advance-article/doi/10.1093/bioinformatics/bty1015/5232998?guestAccessKey=266a1378-4684-4f04-bb99-6febdf9d1fb9)
- Specialized tool for nanopore long reads: <https://github.com/qm2/NanoSpring>

## Reporting Bugs and Errors

If you encounter a bug, crash, or unexpected behavior, please open an issue at:

<https://github.com/thisisamirv/SPRING2/issues>

To help us reproduce and diagnose problems quickly, include:

- SPRING2 version (`spring2 --version`)
- Platform details (OS, architecture, shell/environment)
- Exact command you ran

For diagnostics, please also provide logs from debug verbosity. Capture both stdout and stderr into a file:

```bash
spring2 ... --verbose debug > spring2-debug.log 2>&1
```

PowerShell equivalent:

```powershell
spring2 ... --verbose debug *> spring2-debug.log
```

Please upload `spring2-debug.log` to the issue so we can diagnose the problem quickly.

If your command includes sensitive paths or data, redact private information before posting logs.
