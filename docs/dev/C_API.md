# C API and Library

SPRING2 can be built as a shared library, `libspring2`, with a small C API for **reading** archives from other programs: inspect metadata, verify integrity, and stream FASTQ/FASTA records without running the `spring2` executable. It is meant for downstream tools and language bindings (Python, R, Rust, ...). Compression is not part of the API.

!!! warning "Experimental API (0.x)"
    The API has its own version number (currently **0.1.0**, independent of the SPRING2 release version). While it is 0.x, functions and structures may still change between minor versions, and each 0.x release is binary-compatible only with itself. The first compatibility promise will come with API 1.0.

## Building and installing

The library is off by default. Enable it with `SPRING_BUILD_LIBRARY`:

```bash
cmake -S . -B out/build -G Ninja -DSPRING_BUILD_LIBRARY=ON
cmake --build out/build --parallel
cmake --install out/build --prefix /opt/spring2
```

The install contains:

| File | Purpose |
| --- | --- |
| `lib/libspring2.so.0.1.0` (+ `.so.0`, `.so`) / `libspring2.dylib` / `bin/libspring2.dll` + `lib/libspring2.dll.a` | the shared library (`spring2.dll` with MSVC toolchains) |
| `include/spring2.h` | the only public header (valid C99 and C++) |
| `lib/cmake/spring2/` | CMake package (`find_package(spring2)`) |
| `lib/pkgconfig/spring2.pc` | pkg-config file |

The library contains the whole SPRING2 core and its vendored dependencies and exports **only** `spring2_*` functions, so loading it into another process cannot clash with that process's own zlib or libdeflate. On Windows with GCC it is linked with static runtimes (no `libstdc++`/`libgcc` DLL needed).

## Using it from C and C++

With CMake:

```cmake
cmake_minimum_required(VERSION 3.31)
project(spring2_consumer C)
find_package(spring2 0.1 CONFIG REQUIRED)   # same minor version as built
add_executable(my_tool main.c)
target_link_libraries(my_tool PRIVATE spring2::spring2)
```

With pkg-config: `cc my_tool.c $(pkg-config --cflags --libs spring2)`.

This consumer prints the library version and archive metadata:

```c
#include <spring2.h>
#include <stdio.h>

int main(int argc, char **argv) {
  char *json = NULL;
  if (argc != 2) {
    fprintf(stderr, "usage: %s <archive.sp>\n", argv[0]);
    return 2;
  }
  printf("libspring2 %s (API %d)\n", spring2_version(), spring2_api_version());
  int status = spring2_archive_info_json(argv[1], &json);
  if (status != SPRING2_OK) {
    fprintf(stderr, "%s: %s\n", spring2_status_string(status), spring2_last_error());
    return 1;
  }
  fputs(json, stdout);
  spring2_string_free(json);
  return 0;
}
```

To stream records instead:

```c
#include <spring2.h>
#include <stdio.h>

int main(int argc, char **argv) {
  spring2_reader *reader = NULL;
  spring2_record mate1, mate2;
  const spring2_reader_options options = {
      .lane = SPRING2_LANE_READS, .num_threads = 0};
  if (argc != 2) {
    fprintf(stderr, "usage: %s <archive.sp>\n", argv[0]);
    return 2;
  }
  int status = spring2_reader_open(argv[1], &options, &reader);
  if (status != SPRING2_OK) {
    fprintf(stderr, "%s: %s\n", spring2_status_string(status), spring2_last_error());
    return 1;
  }
  const int paired = spring2_reader_is_paired(reader);
  while ((status = spring2_reader_next(reader, &mate1, paired ? &mate2 : NULL)) == SPRING2_OK) {
    printf("%.*s\n", (int)mate1.id_length, mate1.id);
  }
  if (status == SPRING2_END) {
    status = spring2_reader_verify(reader);   /* compare with the stored digests */
  }
  spring2_reader_close(reader);
  return status < 0 ? 1 : 0;
}
```

## Using it from Python

This `ctypes` example reads a single-end archive, compares its records with the original FASTQ, and checks its metadata and integrity. Save it as `example.py` and run `python example.py <path-to-libspring2> <data/fixtures> <data/mint>` using the repository fixtures.

```python
import ctypes
import json
import sys
from pathlib import Path

SPRING2_OK = 0
SPRING2_ERROR_IO = -2
SPRING2_LANE_READS = 0


class ReaderOptions(ctypes.Structure):
    _fields_ = [
        ("lane", ctypes.c_int),
        ("num_threads", ctypes.c_int),
    ]


class Record(ctypes.Structure):
    _fields_ = [
        ("id", ctypes.c_void_p),
        ("id_length", ctypes.c_size_t),
        ("sequence", ctypes.c_void_p),
        ("sequence_length", ctypes.c_size_t),
        ("quality", ctypes.c_void_p),
        ("quality_length", ctypes.c_size_t),
    ]


def load(path: str) -> ctypes.CDLL:
    lib = ctypes.CDLL(path)
    reader_p = ctypes.c_void_p
    lib.spring2_version.restype = ctypes.c_char_p
    lib.spring2_last_error.restype = ctypes.c_char_p
    lib.spring2_string_free.argtypes = [ctypes.c_void_p]
    lib.spring2_string_free.restype = None
    lib.spring2_archive_info_json.argtypes = [
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_void_p),
    ]
    lib.spring2_reader_open.argtypes = [
        ctypes.c_char_p,
        ctypes.POINTER(ReaderOptions),
        ctypes.POINTER(reader_p),
    ]
    lib.spring2_reader_close.argtypes = [reader_p]
    lib.spring2_reader_close.restype = None
    lib.spring2_reader_is_paired.argtypes = [reader_p]
    lib.spring2_reader_next.argtypes = [
        reader_p,
        ctypes.POINTER(Record),
        ctypes.POINTER(Record),
    ]
    lib.spring2_reader_verify.argtypes = [reader_p]
    return lib


def check(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    library, data_dir, mint_dir = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    lib = load(library)
    archive = str(mint_dir / "1.4.0" / "dna_se_fastq.sp").encode()
    source = (data_dir / "fixture_4.fastq").read_bytes().splitlines()

    check(lib.spring2_version().decode(), "empty version")
    text = ctypes.c_void_p()
    check(
        lib.spring2_archive_info_json(archive, ctypes.byref(text)) == SPRING2_OK, "info"
    )
    info = json.loads(ctypes.string_at(text).decode("utf-8"))
    lib.spring2_string_free(text)
    check(info["command"] == "preview", "preview document")
    check(info["archive"]["layout"] == "standard", "layout")

    reader = ctypes.c_void_p()
    options = ReaderOptions(lane=SPRING2_LANE_READS, num_threads=1)
    status = lib.spring2_reader_open(archive, ctypes.byref(options), ctypes.byref(reader))
    check(status == SPRING2_OK, "open")
    check(lib.spring2_reader_is_paired(reader) == 0, "single-end")

    record = Record()
    index = 0
    while lib.spring2_reader_next(reader, ctypes.byref(record), None) == SPRING2_OK:
        expected = source[index * 4 : index * 4 + 4]
        got = (
            ctypes.string_at(record.id, record.id_length),
            ctypes.string_at(record.sequence, record.sequence_length),
            ctypes.string_at(record.quality, record.quality_length),
        )
        check(got == (expected[0], expected[1], expected[3]), f"record {index} differs")
        index += 1
    check(index * 4 == len(source), "record count differs")
    check(lib.spring2_reader_verify(reader) == SPRING2_OK, "verify")
    lib.spring2_reader_close(reader)

    reader = ctypes.c_void_p(1)
    status = lib.spring2_reader_open(b"no/such/file.sp", ctypes.byref(options), ctypes.byref(reader))
    check(status == SPRING2_ERROR_IO, "missing file status")
    check(not reader.value, "reader reset on failure")
    check(lib.spring2_last_error(), "error message")
    print(f"OK: {index} records, libspring2 {lib.spring2_version().decode()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
```

Always pass `argtypes`/`restype` for pointer arguments (including `spring2_reader_close`), otherwise ctypes truncates pointers to 32 bits on 64-bit platforms.

## API summary

| Function | Purpose |
| --- | --- |
| `spring2_api_version()`, `spring2_version()` | API version (`MAJOR*10000 + MINOR*100 + PATCH`) and SPRING2 release version of the loaded library |
| `spring2_status_string()`, `spring2_last_error()` | name of a status code; thread-local message for the latest failure |
| `spring2_archive_info_json()` | archive metadata as JSON (the `spring2 --preview --json` document) |
| `spring2_archive_verify_json()` | full integrity check (the `spring2 --preview --audit --json` document) |
| `spring2_string_free()` | release strings returned by the two functions above |
| `spring2_reader_open()`, `spring2_reader_open_range()`, `spring2_reader_close()` | open a whole-lane or range reader, or release it |
| `spring2_reader_is_paired()` | whether the lane yields read pairs |
| `spring2_reader_next()` | next record or pair |
| `spring2_reader_verify()` | after the stream ended, compare with the stored digests |

Rules of the road (the full contract is in the header):

- **Status codes.** Success is `>= 0`: `SPRING2_OK`, `SPRING2_END` (stream exhausted) and `SPRING2_SKIPPED` (nothing verifiable, for example read order was stripped). Failures are negative: `INVALID_ARGUMENT`, `IO`, `FORMAT`, `UNSUPPORTED` (unsupported creator version or absent lane), `INTEGRITY`, `STATE`, `NO_MEMORY`, `INTERNAL`. The categories are coarse; the message from `spring2_last_error()` carries the detail.
- **Records.** `id` is the header line exactly as in the original file (including `@` or `>`). Strings are not NUL-terminated; use the length fields. Pointers stay valid until the next `spring2_reader_next()` or `spring2_reader_close()` on the same reader. `quality_length` is 0 for FASTA or when quality was discarded.
- **Pairs.** On paired lanes pass both `mate1` and `mate2`; on single lanes `mate2` must be `NULL`.
- **Errors can appear late.** Decoding runs in background threads, so a corrupt archive may fail part-way through the stream. Whole-lane opening checks its container integrity manifest when present.
- **Threads.** One reader must not be used from two threads at once. Different readers and the stateless functions are independent. `num_threads = 0` uses the thread count chosen at compression time.
- **Output.** The library never prints to stdout or stderr.
- **Paths** are passed to the platform's narrow-character file API (UTF-8 on Linux and macOS; on Windows the process code page, which is UTF-8 only if the application manifest opts in).

## Versioning and compatibility

- `SPRING2_API_VERSION_*` in the header is the API version. The shared library's `SONAME` is `libspring2.so.<API major>` and the CMake package is version-checked with *same minor version* while the major is 0.
- Archive compatibility follows the [Archive Format Specification](ARCHIVE_MAINTENANCE.md): the library reads the same archives as the matching `spring2` release.
- Only the C API is installed. The C++ classes behind it (`SpringReader` and friends) are internal for now, so their layout can change freely.

## Positional ranges

`spring2_reader_open_range(path, &options, start, end, &reader)` opens a zero-based half-open range `[start, end)` in the selected lane's sequential output order. Paired lanes count pairs; single lanes and aliased R3 count records. The order matches the input only when the archive preserved it. Empty in-bounds ranges are valid; reversed and out-of-bounds ranges are errors. Only indexed format 3 archives support ranges. Older and unindexed archives remain available through the sequential reader.

For example, the C streaming example above can read records 100 through 199 by replacing its `spring2_reader_open()` call with:

```c
int status = spring2_reader_open_range(argv[1], &options, 100, 200, &reader);
```

Its existing loop handles the range like a whole-lane reader. Verification returns `SPRING2_SKIPPED` after the range ends.

In the Python example, add this declaration in `load()`:

```python
lib.spring2_reader_open_range.argtypes = [
    ctypes.c_char_p,
    ctypes.POINTER(ReaderOptions),
    ctypes.c_uint64,
    ctypes.c_uint64,
    ctypes.POINTER(reader_p),
]
lib.spring2_reader_open_range.restype = ctypes.c_int
```

Then open an indexed format 3 archive with `lib.spring2_reader_open_range(archive, ctypes.byref(options), 100, 200, ctypes.byref(reader))`. Check the returned status before reading, as in the Python example.

Opening validates the selected inner directory against its tar headers and, when its integrity manifest is present, checks the manifest root and member list, directory digest, and selected member digests. For grouped archives it also checks the outer manifest root and member list and the `bundle.meta` digest when the outer manifest is present; it does not hash the entire inner archive as an outer member. If a manifest is absent, its checks are skipped. Unselected payloads and whole-stream record digests are not verified; after range EOF `spring2_reader_verify()` returns `SPRING2_SKIPPED`. Use the full archive audit for whole-archive verification.

Only intersecting read blocks are reconstructed, but shared sequence or ID streams may still be read and decoded in full. Opening scans tar headers and may therefore read more than the requested block payloads.

## Current limits

- Read side only: no compression, no writing of archives.
- Raw `cp.bin` fields are not exposed (use the JSON documents instead).
- Platform status: the library is built and tested in CI on Linux and macOS (GCC/Clang) and Windows x64 with MinGW GCC, MSVC, and ClangCL.

## Developing the C API

The optional read-side API is declared in `include/spring2.h`. Export only `spring2_*` C functions and prevent exceptions from crossing the ABI. Update `SPRING2_API_VERSION_*` for API changes; while the major version is 0, ABI changes require a minor bump. Expose metadata through versioned preview/audit JSON rather than new ABI-dependent structs.

Configure with both `SPRING_BUILD_LIBRARY=ON` and `SPRING_BUILD_TESTS=ON`, build the library and C API tests, then run:

```bash
ctest --test-dir <build-dir> --output-on-failure --tests-regex '^capi'
```
