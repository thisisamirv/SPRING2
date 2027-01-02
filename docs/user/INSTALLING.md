# Installing SPRING2

This page covers installing SPRING2 from prebuilt release artifacts. If you want to compile from source instead, see [Building SPRING2](BUILD.md).

## Download Releases

Download platform artifacts from the GitHub releases page:

- <https://github.com/thisisamirv/SPRING2/releases>

Available release artifacts currently include:

- Linux AppImages for `x86_64` and `ARM64`
- macOS `.app` bundles packaged as zip archives for `arm64` and `x86_64`
- Windows standalone executables for `x86_64` and `ARM64`

### x86-64 CPU Requirements

The released x86-64 assets require **SSE4.1**. ARM64 releases are not affected. Most modern CPUs support this architecture.

For older x86-64 CPUs, see the [SSE2 source-build instructions](BUILD.md#older-x86-64-cpus-sse2).

## Conda (bioconda)

If you are using conda environments, install SPRING2 with:

```bash
conda install --channel bioconda spring2
```

Optional: create a dedicated environment first.

```bash
conda create --name spring2-env --channel bioconda spring2
conda activate spring2-env
spring2 --version
```

## Linux

Linux releases provide portable AppImages for `x86_64` and `arm64`. Check your architecture with `uname -m`, then download the matching file from the [releases page](https://github.com/thisisamirv/SPRING2/releases) or the [AppImage catalog](https://appimage.github.io/spring2/):

- `spring2-x86_64.AppImage`
- `spring2-arm64.AppImage` (also called `aarch64`)

For example, to download and run the latest x86-64 release:

```bash
curl -fLO https://github.com/thisisamirv/SPRING2/releases/latest/download/spring2-x86_64.AppImage
chmod +x spring2-x86_64.AppImage
./spring2-x86_64.AppImage --version
```

For ARM64, replace `x86_64` with `arm64` in the commands.

If you prefer, you can keep the AppImage in a tools directory and invoke it from there.

AppImages include update information for tools such as [AppImageUpdate](https://github.com/AppImage/AppImageUpdate); matching `.zsync` files are published with the release. Stable builds check stable releases; prerelease builds check both stable and prerelease versions.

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
sha256sum --ignore-missing --check SHA256SUMS                 # Linux
shasum --algorithm 256 --ignore-missing --check SHA256SUMS    # macOS
```

```powershell
# Windows: compare against the matching line in SHA256SUMS
(Get-FileHash .\spring2-windows-x86_64.exe -Algorithm SHA256).Hash
```

A checksum file downloaded from the same place as the binary proves integrity, not origin. For origin, use attestations.

**Attestations** prove that the file was built by this repository's release workflow from a specific commit. With the [GitHub CLI](https://cli.github.com/):

```bash
# Use the filename of the downloaded AppImage.
gh attestation verify spring2-x86_64.AppImage --repo thisisamirv/SPRING2

# Also check the SBOM attestation
gh attestation verify spring2-x86_64.AppImage --repo thisisamirv/SPRING2 \
  --predicate-type https://cyclonedx.org/bom
```

Verification fails if the file was modified after the release workflow produced it. The SBOM lists the third-party libraries compiled into the executable, the embedded assay reference data, and each component's available license information. For the assay reference, upstream source and terms are linked, but no named license is asserted because third-party restrictions may apply.
