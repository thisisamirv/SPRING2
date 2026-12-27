# Building SPRING2

These instructions build SPRING2 from source. For prebuilt binaries, see [Installing SPRING2](INSTALLING.md).

## Requirements

Install Git, Python 3, CMake 3.31 or newer, and a C++20 compiler. The Linux, macOS, and MinGW commands below also require Ninja. Make sure these tools are available on your `PATH`.

Get the source and enter the directory before running the build commands:

```bash
git clone https://github.com/thisisamirv/SPRING2.git
cd SPRING2
```

## Linux

For example, on Debian or Ubuntu, install the compiler, Python, Ninja, and the
libcurl and OpenSSL 3 development headers:

```bash
sudo apt-get update
sudo apt-get install --assume-yes build-essential python3 ninja-build libcurl4-openssl-dev libssl-dev
```

Install CMake separately if your distribution provides a version older than 3.31. Then build and install:

```bash
cmake -S . -B out/build -G Ninja
cmake --build out/build --parallel
cmake --install out/build --prefix out
```

The executable is `out/bin/spring2`. Keep the installed
`out/lib/spring2_metadata_openssl.so` module with it; some systems install it
under `lib64` instead.

## macOS

Install Xcode Command Line Tools and, using Homebrew, CMake, Ninja, and Python:

```bash
xcode-select --install
brew install cmake ninja python
```

Then build and install:

```bash
cmake -S . -B out/build -G Ninja
cmake --build out/build --parallel
cmake --install out/build --prefix out
```

The executable is `out/bin/spring2`.

## Windows: MinGW-w64

Use 64-bit Windows. Install a POSIX-threaded WinLibs UCRT toolchain, CMake, Python 3, and Ninja. In PowerShell, select the compilers and build:

```powershell
$env:CC = "gcc"
$env:CXX = "g++"
cmake -S . -B out\build -G Ninja
cmake --build out\build --parallel
cmake --install out\build --prefix out
```

The executable and any required runtime DLLs are installed in `out\bin`.

MinGW executables always link the C++ runtime statically, even with `-DSPRING_STATIC_RUNTIMES=OFF`: a runtime DLL would bypass the allocator that tracks SPRING2's memory budget and crash the program.

## Windows: Visual Studio

Use 64-bit Windows. Install Visual Studio with C++ development tools, CMake, and Python 3. Choose the generator for your installed Visual Studio version; for example:

```powershell
cmake -S . -B out\build-msvc -G "Visual Studio 18 2026" -A x64
cmake --build out\build-msvc --config Release --parallel
cmake --install out\build-msvc --config Release --prefix out
```

The executable is `out\bin\spring2.exe`. To use ClangCL, install its Visual Studio components and add `-T ClangCL` to the configure command.

## CPU compatibility

By default, x86 builds with GCC or Clang require **SSE4.1** on every machine that runs the binary. MSVC and ClangCL builds use their toolchain defaults; non-x86 builds are unaffected. Check the target machine before distributing a binary.

### Older x86-64 CPUs (SSE2)

For a GCC or Clang build targeting the original x86-64 SSE2 baseline, configure a separate build directory:

```bash
cmake -S . -B out/build-x86-64 -G Ninja -Dspring_optimize_for_portability=OFF -Dspring_optimize_for_native=OFF -DCMAKE_C_FLAGS=-march=x86-64 -DCMAKE_CXX_FLAGS=-march=x86-64
cmake --build out/build-x86-64 --parallel
cmake --install out/build-x86-64 --prefix out
```

Do not add higher-ISA compiler flags such as `-march=native` or `-mavx2`. Validate the resulting binary on the oldest target hardware.

### Machine-specific builds

To optimize for the build machine instead, add `-Dspring_optimize_for_native=ON -Dspring_optimize_for_portability=OFF` to the configure command. The resulting binary may not run on older CPUs.

## Optional: C API library

To build the shared library alongside the executable, add `-DSPRING_BUILD_LIBRARY=ON` to the configure command. See the [C API and Library Guide](C_API.md).
