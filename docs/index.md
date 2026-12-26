# SPRING2 Documentation

SPRING2 is a compressor for FASTQ and FASTA sequencing data, including paired-end data and gzipped FASTQ inputs. SPRING2 substantially modernizes the original SPRING. It upgrades the build system to C++20 and CMake 3.31+, removes the remaining Boost dependency, adds first-class cross-platform support for Linux, macOS, and native Windows builds, and expands the runtime to cover grouped lane archives, preview and audit workflows, richer gzip metadata preservation, cleaner developer and benchmarking tooling, and most importantly, much faster compression and decompression runs.

## Start Here

- [Installation Guide](user/INSTALLING.md): prebuilt binaries, conda, and platform-specific install notes.
- [Building Guide](user/BUILD.md): prerequisites and Linux, macOS, and Windows build commands.
- [Usage Guide](user/USAGE.md): quick-start examples and a map of the runtime guides.

## Task Guides

- [Compression Guide](user/COMPRESSION.md): input layouts, performance tuning, and examples for paired reads, grouped lanes, FASTA, and verification.
- [Decompression Guide](user/DECOMPRESSION.md): output naming, gzip behavior, grouped archive restoration, and verification behavior.
- [Pipelines Guide](user/PIPELINES.md): use standard input and output in pipelines.
- [Archive Update Guide](user/UPDATE.md): update archives or convert older supported archives using the current writer.
- [Archive Inspection](user/ARCHIVE_INSPECTION.md): preview mode, archive auditing, notes, gzip metadata, and what preview output means.
- [Quality Modes](user/QUALITY_MODES.md): lossless and lossy quality modes, `--strip`, and historical assay archive support.
- [CLI Reference](user/CLI_REFERENCE.md): option-by-option command reference.
- [C API and Library](user/C_API.md): build and use the archive-reading library from other programs.

## Developer and Format References

- [Development Guide](dev/DEVELOPMENT.md): contributor and maintenance documentation.
- [Archive Format Specification](spec/ARCHIVE_FORMAT.md): archive layouts, versions, and compatibility.

## Older Archives

If your archives are created with legacy SPRING or SPRING2 v1.4.0 or earlier, please see [upgrade special cases](user/UPDATE.md#special-cases).

## Assay-aware Compression

Assay-aware compression is deprecated as of SPRING2 v2.0.0: its compression gains were negligible (less than 1%) while adding significant overhead and maintenance complexity.

Since v2.0.0, assay detection is only available when inspecting archives with `spring2 --preview --assay --input archive.sp`. See [Archive Inspection](user/ARCHIVE_INSPECTION.md#assay-detection).
