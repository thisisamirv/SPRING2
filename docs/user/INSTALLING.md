# Installing SPRING2

This page covers installing SPRING2 from prebuilt release artifacts. If you want to compile from source instead, see [Building SPRING2](BUILDING.md).

## Download Releases

Download platform artifacts from the GitHub releases page:

- <https://github.com/thisisamirv/SPRING2/releases>

Available release artifacts currently include:

- Linux AppImages for `x86_64` and `ARM64`
- macOS `.app` bundles packaged as zip archives for `arm64` and `x86_64`
- Windows standalone executables for `x86_64` and `ARM64`

### x86-64 CPU Requirements

The project's default GCC/Clang x86-64 builds, including Linux and Intel macOS release builds, require **SSE4.1**. An x86-64 CPU without SSE4.1 can fail with an illegal-instruction error; selecting fewer threads does not provide a fallback. MSVC/ClangCL builds use their toolchain architecture defaults rather than forcing SSE4.1. Other distributors (including conda packages) may choose different compiler flags.

Check the CPU features exposed by the operating system or VM, not just the processor model. On Linux, `lscpu` reports `sse4_1` in the flags; on Intel macOS, inspect `sysctl -n machdep.cpu.features` for `SSE4.1`. For older x86-64 hardware, see the [SSE2 baseline source-build recipe](BUILDING.md#choose-a-build-style). ARM64 artifacts are unaffected by the x86 requirement.

## Conda (bioconda)

If you are using conda environments, install SPRING2 with:

```bash
conda install -c bioconda spring2
```

Optional: create a dedicated environment first.

```bash
conda create -n spring2-env -c bioconda spring2
conda activate spring2-env
spring2 --version
```

## Linux

Linux releases provide portable AppImages.

### AppImage

1. Download the AppImage matching your architecture.
2. Mark it executable.
3. Run it directly.

Example:

```bash
chmod +x spring2-linux-x86_64.AppImage
./spring2-linux-x86_64.AppImage --version
```

If you prefer, you can keep the AppImage in a tools directory and invoke it from there.

## macOS

macOS releases provide `.app` bundles packaged as zip archives per architecture.

- Download the zip for your architecture:
  - `spring2-macos-arm64.app.zip`
  - `spring2-macos-x86_64.app.zip`
- Extract the zip file.
- Run SPRING2 from Terminal:

```bash
./SPRING2.app/Contents/MacOS/spring2 --version
```

If you prefer, move `SPRING2.app` to `/Applications` and invoke it from there.

## Windows

Windows releases provide standalone executables per architecture.

1. Download the executable for your architecture:
   - `spring2-windows-x86_64.exe`
   - `spring2-windows-arm64.exe`

2. Rename to `spring2.exe` (optional) and place it in a folder on your `PATH`.

3. Open a new terminal and run:

```powershell
spring2 --version
```

## Verify Your Download

Every release publishes a `SHA256SUMS` file and a CycloneDX SBOM (`sbom.cdx.json`) next to the binaries, and GitHub signs attestations for each binary.

**Checksums** detect a corrupted or incomplete download. Download `SHA256SUMS` and the binary into one directory, then:

```bash
sha256sum --ignore-missing -c SHA256SUMS     # Linux
shasum -a 256 --ignore-missing -c SHA256SUMS # macOS
```

```powershell
# Windows: compare against the matching line in SHA256SUMS
(Get-FileHash .\spring2-windows-x86_64.exe -Algorithm SHA256).Hash
```

A checksum file downloaded from the same place as the binary proves integrity, not origin. For origin, use attestations.

**Attestations** prove that the file was built by this repository's release workflow from a specific commit. With the [GitHub CLI](https://cli.github.com/):

```bash
gh attestation verify spring2-linux-x86_64.AppImage --repo thisisamirv/SPRING2

# Also check the SBOM attestation
gh attestation verify spring2-linux-x86_64.AppImage --repo thisisamirv/SPRING2 \
  --predicate-type https://cyclonedx.org/bom
```

Verification fails if the file was modified after the release workflow produced it. The SBOM lists the third-party libraries compiled into the executable, the embedded assay reference data, and each component's available license information. For the assay reference, upstream source and terms are linked, but no named license is asserted because third-party restrictions may apply.
