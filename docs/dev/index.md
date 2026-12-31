# Developing SPRING2

## Developer guides

- [Building and testing](TESTING.md), including fuzzing and Valgrind.
- [Formatting and static analysis](LINTING.md), with the [suppression inventory](LINTING.md#lint-and-diagnostic-suppression-inventory).
- [Benchmarks](BENCHMARKS.md).
- [Archive format and maintenance](ARCHIVE_MAINTENANCE.md).
- [C API and library](C_API.md), including development guidance.
- [Assay reference](ASSAY_REFERENCE.md).
- [Vendor maintenance](VENDORS.md).

CI and release workflows install CMake 4.2.0 from checksum-verified native archives. Release artifacts include checksums, an SBOM, and attestations; see [download verification](../user/INSTALLING.md#verify-your-download).

## Code layout

- `src/`: application, archive, compression, decompression, and support code.
- `include/spring2.h` and `src/capi/`: public C API and its implementation.
- `tests/`: unit, integration, smoke, fuzz, benchmark, and compatibility tests.
- `cmake/`: build and test configuration.
- `tools/dev/`: developer and release-maintenance tools; shared helpers and lint stubs are in `tools/dev/support/`.
- `vendor/`: modified dependencies; see [vendor maintenance](VENDORS.md).

Shared C++ process, environment, console, and filesystem helpers live in [`src/common/platform.h`](../../src/common/platform.h) and [`src/common/environment.h`](../../src/common/environment.h); standalone targets using them should link `spring_platform`. The process runner waits without a timeout. On Windows, setting an environment variable through the platform helper does not update the C runtime's `getenv` state; POSIX environment access must be synchronized with mutations.
