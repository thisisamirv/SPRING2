<!-- markdownlint-disable MD033 -->

# Building SPRING2

This page is the entry point for building SPRING2 from source.

## Requirements

SPRING2 currently requires:

- A C++20-capable compiler
- CMake 3.31 or newer

Supported compiler frontends include:

- GCC
- Clang / Apple Clang
- MSVC

Current CI validation covers Linux, macOS, and native Windows builds.

## Get the Source

```bash
git clone https://github.com/thisisamirv/SPRING2.git
cd SPRING2
```

## Choose a Build Style

By default, GNU-style GCC/Clang x86 builds require **SSE4.1** (`-msse4.1`), not merely the original x86-64/SSE2 baseline. This applies to the application and vendored C/C++ libraries, including libbsc's compile-time SIMD kernels; there is no runtime fallback for a binary compiled with this flag. MSVC and ClangCL instead retain their toolchain architecture defaults (normally SSE2 on x64), and non-x86 builds skip this flag.

The default options are:

```text
-Dspring_optimize_for_native=OFF
-Dspring_optimize_for_portability=ON
```

Use that default only when all destination x86 CPUs support SSE4.1. It does not require AVX2 or POPCNT: the GNU-style Hamming POPCNT and compact-pilot AVX2 kernels are runtime-dispatched with fallbacks, and libdeflate retains CPU-feature dispatch. User/toolchain flags can raise the minimum independently.

For older x86-64 CPUs, use a separate GCC/Clang build directory, disable both tuning options, and explicitly select the original x86-64 (SSE2) baseline:

```bash
cmake -S . -B out/build-x86-64 -G Ninja \
  -Dspring_optimize_for_portability=OFF \
  -Dspring_optimize_for_native=OFF \
  -DCMAKE_C_FLAGS=-march=x86-64 \
  -DCMAKE_CXX_FLAGS=-march=x86-64
cmake --build out/build-x86-64 --parallel
```

Do not combine that recipe with higher-ISA flags such as `-march=native`, `-mavx2`, or toolchain-specific architecture overrides. Disabling both options alone leaves architecture selection to the compiler/toolchain; it does not reset user-supplied flags. Validate on the oldest destination hardware before distributing a fallback build.

For a machine-specific build (potentially requiring AVX2 or newer instructions), switch the options:

```text
-Dspring_optimize_for_native=ON
-Dspring_optimize_for_portability=OFF
```

## Optional: Shared Library (C API)

To build `libspring2` (a shared library exposing the read-side C API) in addition to the executable, add `-DSPRING_BUILD_LIBRARY=ON`. It is off by default and does not change the `spring2` executable. See [C API and Library](LIBRARY.md).

## Output Layout

- Build artifacts go under `out/build/`.
- Installed binaries go under `out/bin/` by default unless you provide a custom prefix.
- On supported hosts, vendored Ninja and NASM under `tools/host/` are used automatically when available.

## Platform Commands

Use the platform-specific command recipes here:

- [Platform Build Commands](BUILDING_PLATFORMS.md)

That guide contains separate sections for:

- Linux
- macOS
- Windows with native MinGW-w64
- Windows with MSVC or ClangCL

## Editor Tooling

If you want a compilation database for editor integration, build once and use `out/build/compile_commands.json`, or the stable copy at `out/clangd/compile_commands.json` when present.

## Installation Alternative

If you do not need to build from source, prefer the prebuilt binaries documented in [Installing SPRING2](INSTALLING.md).
