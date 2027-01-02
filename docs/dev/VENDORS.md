# SPRING2 Vendored Libraries

Most of these are extensively modified, amalgamated, and pruned derivatives, not untouched upstream distributions. We have removed unused APIs, algorithms, configuration branches, utility code, and build/export machinery, and specialized those implementations for SPRING2's actual callers. The goal is a lean, efficient dependency set optimized for SPRING2, while preserving required compression, hashing, archive compatibility, and supported-platform behavior. LLMs with clang-tidy were also used extensively for improving code readability to ease maintenance and modification.

The modified libraries' APIs intentionally differ from upstream and are not drop-in replacements for the original libraries. An upstream version below identifies their starting point, not a promise that the full feature set or API remains available.

## Directory Structure

| Path | Contents |
| --- | --- |
| [vendor/](../../vendor/) | Compiled C/C++ sources and headers, including header-only dependencies. |
| [vendor/tables/](../../vendor/tables/) | Library-prefixed `.inc` tables and fixed data used by libbsc, libdeflate, and zlib. |
| [cmake/Vendors.cmake](../../cmake/Vendors.cmake) | Library build targets and retained compiler/platform workarounds. |
| [vendor/LICENSE](../../vendor/LICENSE) | Consolidated third-party license terms, grouped by library. |
| [tests/bench/](../../tests/bench/) | Vendored-library benchmarks and recorded baseline results; see the [benchmark guide](BENCHMARKS.md). |

Most consolidated sources are continuous translation units rather than concatenations with embedded file boundaries. Includes and platform setup are grouped at the top, redundant private header guards are removed, and adjacent identical namespaces are combined. Tables are included at their definition sites, rather than being embedded in the implementation files.

Integrated dependencies are built with the project. Internal libraries use `POSITION_INDEPENDENT_CODE ON` for enterprise Linux (PIE) compatibility.

CMake enforces libdeflate's minimum C compiler versions: GCC 4.9, Clang 3.9, Apple Clang build 8000000, and MSVC 19.0 (including clang-cl's compatibility version).

## Original Versions and Upstream Repositories

| Library | Original version / revision | Role in SPRING2 |
| --- | --- | --- |
| [libbsc][libbsc-upstream] | 3.3.12 | Block compression/decompression and legacy archive readers. |
| [libsais][libsais-upstream] | 2.10.4 | BWT and inverse BWT for libbsc. |
| [libdeflate][libdeflate-upstream] | 1.25 | Gzip/deflate output and CRC32. |
| [Cloudflare zlib][zlib-upstream] | 1.2.8 | Cloudflare fork used for gzip input, inflate, and checksums. |
| [pthash][pthash-upstream] | Commit `1bbe0af` | In-memory and disk-backed perfect-hash construction. |
| [bits][bits-upstream] | Commit `10bfac0` | Slimmed bit-vector, compact-vector, and helper code for pthash. |
| [xxHash][xxhash-upstream] | 0.8.3 | Seeded hashing of 64-bit keys for pthash. |
| [cpp-httplib][httplib-upstream] | 0.73.0 | HTTPS client for the Linux OpenSSL metadata fallback. |

Library links point to the upstream GitHub repositories. The versions and revisions identify the original bases before SPRING2-specific modifications.

The [cpp-httplib header](../../vendor/httplib.h) and OpenSSL 3 provide a fallback HTTPS client in a separately loaded Linux module. Its license is included in [LICENSE](../../vendor/LICENSE). The header is specialized for Linux and the metadata GET client; server, WebSocket, event-stream, and non-GET public APIs are removed, as are alternative TLS backends and optional response compression. Windows uses WinHTTP and macOS uses NSURLSession instead. The metadata client does not follow redirects or configure a proxy.

## Selective Upstream Backports

The original versions above remain the provenance baselines. These correctness fixes have been adapted without restoring removed APIs or importing upstream performance/model rewrites:

- **libbsc:** [legacy-reader validation from 3.4.1](https://github.com/IlyaGrebnov/libbsc/commit/6542faafd0c235975e77e219c77f8227f770fe91) checks declared block counts and decoded output extents, rejecting missing complete final blocks as well as short reads.
- **libsais:** [inverse-BWT safety work](https://github.com/IlyaGrebnov/libsais/commit/2f44d9322e8ba8adc5863e4270c4dc1f2a26cafc) is adapted to the retained implementation by initializing its permutation workspace and sentinel row. The specialized workspace and sampled APIs remain unchanged. Applicable LLVM exceptions are included in [LICENSE](../../vendor/LICENSE).
- **libdeflate:** selected 1.27 fixes provide [saturating bounds](https://github.com/ebiggers/libdeflate/commit/ffd66b7d8cad0098d389b573f96440f7c3dc3536), [input/output size hardening](https://github.com/ebiggers/libdeflate/commit/ba5c52d90b7cad0436ecc894f0b391bcc74492d0), [empty-input handling](https://github.com/ebiggers/libdeflate/commit/a2537aae058cdb1f8463d60c6c1a5167f19006b1), [scalar CRC loop arithmetic](https://github.com/ebiggers/libdeflate/commit/67ee6eabdea71707758742d4f72473941bcf666d), and [concurrent initialization](https://github.com/ebiggers/libdeflate/commit/572a6f6e4d25fd9b28cad2188364239b77dcc18c). CRC dispatch and x86 CPU-feature state use GCC/Clang atomics or MSVC Interlocked operations while preserving the C99 build; ARM feature detection runs during CRC dispatch.

Cloudflare zlib, pthash, bits, and xxHash receive no upstream implementation changes in this backport set.

## SPRING2-Specific Pruning and Modifications

### libbsc and libsais

[libbsc.cpp](../../vendor/libbsc.cpp) and [libbsc.h](../../vendor/libbsc.h) retain compression, decompression, and the legacy archive readers. Compression uses BWT/static QLFC and accepts either disabled LZP `(0, 0)` or hash size 16/minimum length 128. Decoding still supports legacy LZP parameters.

Unused sorter/coder selection, inert feature arguments, adaptive QLFC mixers, custom allocator hooks, DLL exports, and unused runtime CPU dispatch have been removed. The tables needed by static coding, compile-time SIMD paths, and sanitizer-safe paths remain.

Local decoder hardening validates stored-block sizes, compressed-block tables, index trailers, QLFC input and output bounds, and legacy LZP block tables, match lengths, and buffer extents before accessing them.

[libsais.c](../../vendor/libsais.c) and [libsais.h](../../vendor/libsais.h) are separate sources compiled into libbsc, whose default allocator they use. They retain sampled and unsampled BWT and inverse BWT, without unused extra-workspace or caller-supplied/output byte-frequency APIs.

libbsc's allocation wrappers, including those used by libsais, use SPRING2's [tracked heap allocator](../../src/resource/memory_budget.h). On Windows this replaces the previous `VirtualAlloc`/`VirtualFree` path; zero-initialized allocations use the tracked `calloc` wrapper.

Both libraries use serial implementations; retained internal libsais helpers use the `_serial` suffix. libbsc stays thread-free but exposes `bsc_set_parallel_for(runner)` (and `bsc_get_parallel_for()`): when SPRING2 installs a runner, the independent QLFC sub-blocks of one block (up to 16 for a 25 MiB block) are coded concurrently on compress and decompress. The compressed bytes and the stream layout do not depend on the runner; without one everything runs serially as before. The inverse BWT in libsais decodes all of a block's interleaved chains (up to 16) in one pass instead of an 8-way pass plus a narrower one, and uses 2^19 fast-bit buckets. Its workspace initialisation is unchanged.

### pthash, bits, and xxHash

[pthash.hpp](../../vendor/pthash.hpp) retains both in-memory and disk-backed builders. They are serial and non-minimal, specialized to 64-bit keys, the range bucketer, compact pilots, load factor 0.94, and average bucket size 4.5. The in-memory builder orders (bucket, hash) pairs with a counting sort by bucket id plus a tiny sort inside each bucket instead of one comparison sort; the resulting order is the same. Only disk-backed RAM/temp-directory configuration remains. Unused template/configuration plumbing, internal verbose/progress logging, and timing reports have been removed; seed retries and their failure notices remain. The disk-backed builder's (bucket, payload) pair record uses its natural 16-byte, 8-aligned layout (the former 4-byte packing produced misaligned references, a UBSan finding) and is guarded by a `static_assert`. Its temporary-file writes accept the destination path and use SPRING2's live filesystem-space guard, so external-memory buckets and intermediate pairs keep the configured filesystem safety reserve.

The lookup API can return the table position and a fingerprint from the same seeded xxHash calculation. SPRING2 dictionaries use this to filter absent probes before locking; the position-only call operator keeps its existing mapping. `single_phf::prefetch_pilot(key)` and `bits::compact_vector::prefetch(index)` are cache hints only: they hash a key and touch the pilot entry a later lookup will read, so the reorder shift search can overlap those misses without changing any lookup result. Disk-backed builders report temporary-file write and close failures. SPRING2's [dictionary caller](../../src/compression/bitset_dictionary.h) handles empty key sets without invoking pthash. Each external build reserves its own temporary directory atomically. SPRING2 divides half of its available-memory budget among concurrent dictionary builders; when that budget is unknown, each builder is capped at 64 MiB. The budget limits pthash's buffers, not the memory used by the rest of the compression pipeline.

[bits.hpp](../../vendor/bits.hpp) retains only the zero-initialized, set-only bit builder, compact pilot packing/access, and helpers needed by those builders. Pilot widths up to 16 bits use grouped packing, with runtime-dispatched AVX2 on supported x86 GCC/Clang targets outside the MSVC ABI, SSE2 on supported x86 targets, NEON on supported ARM64 targets, and a portable scalar fallback. Compact-vector widths use exact integer bit widths and support values through `UINT64_MAX`, including fields crossing word boundaries.

[xxhash.h](../../vendor/xxhash.h) retains only `XXH64_uint64(value, seed)`, equivalent to hashing one native-representation 64-bit key with XXH64 on little- and big-endian platforms. Arbitrary-length hashing, unaligned memory access, unused hash algorithms, streaming APIs, and export scaffolding have been removed.

SPRING2's own logging/timing and application-level parallelism are unchanged; removing unused library threading options does not make SPRING2 itself single-threaded.

### libdeflate

[libdeflate.c](../../vendor/libdeflate.c) and [libdeflate.h](../../vendor/libdeflate.h) retain gzip/deflate compression at levels 1-9 and CRC32. The static-only API exposes just the six functions used by SPRING2; `libdeflate_gzip_compress_bound` takes only the input size.

CRC templates and the hash-table match finder are specialized to their fixed amalgamation parameters. Unused template fallbacks, generated helpers, constants, CPU-feature probes, and standalone-header scaffolding have been removed without removing the retained compression strategies or platform implementations. Byte-at-a-time CRC uses the first 256 entries of the slicing-by-eight table instead of a duplicate table.

CPU feature probing and accelerated ARM operations use compiler intrinsics instead of local inline assembly, retaining runtime dispatch and portable software fallbacks.

The aligned compressor allocator uses SPRING2's tracked heap allocator. The wide-vector CRC folding helpers are forced inline, including the AVX2 and AVX-512 variants: in unoptimized MinGW GCC builds, out-of-line vector arguments can otherwise generate aligned stores on a stack guaranteed to be only 16-byte aligned, causing an AVX2 CRC32 crash. The Windows x64 regression test exercises both stack alignments.

`libdeflate_crc32` handles inputs of 1-15 bytes (such as the 4-byte length prefixes in SPRING2's record digests) with a slice-by-8 step before the vector kernels, whose short-input path is a byte loop. The CRC value is unchanged; a zero-length call still runs the dispatcher.

### Cloudflare zlib

[zlib.c](../../vendor/zlib.c) and [zlib.h](../../vendor/zlib.h) provide gzip input and inflate; gzip output uses libdeflate. The build enables `ZLIB_CONST` for zlib and its consumers so stream inputs remain read-only. Checked-in CRC and fixed-Huffman tables replace unused table-generation code.

The default inflate allocator and gzip-reader state and buffers use SPRING2's tracked heap allocator. The libbsc, libdeflate, and zlib build targets link the shared budget implementation, so these allocations participate in the active compression memory budget.

Unused utility/configuration scaffolding, write-only inflate state, and unread public stream fields have been removed. Dictionary-required streams still return `Z_NEED_DICT`, and invalid distances remain errors. The gzip trailer CRC is computed with `libdeflate_crc32` (the zlib target links libdeflate), and `inflate_fast` refills a 64-bit bit buffer with one 8-byte load per symbol and copies matches 8 or 16 bytes at a time when the distance allows. This raises the fast path's minimum input to 8 bytes and its minimum output space to 274 bytes; the output is byte-for-byte what the previous decoder produced. The public `crc32()` keeps the table implementation. `gzbuffer(file, size)` is provided for read handles, with the standard zlib contract (valid only before the first read; the size sets the input buffer and the doubled output buffer). Sizes whose doubled value overflows are rejected. SPRING2 uses it to read gzip input with 128 KiB buffers instead of the 8 KiB default. SPRING2's [gzip size probe](../../src/common/io_utils.cpp) checks zlib errors at end-of-input so truncated members do not produce partial size estimates.

## Maintenance and Licensing

- Keep vendored licenses, versions, and the component list in `tools/dev/generate_sbom.cpp` in sync.
- Treat these copies as SPRING2-specific implementations. Do not overwrite them with upstream releases without reviewing and reapplying the pruning, API changes, and platform workarounds.
- Vendored libraries use CMake's standard optimization flags for the selected build type; do not force optimization levels per target.
- Preserve required legacy decoding, compression levels, both pthash builders, portable hashing semantics, and supported scalar/SIMD paths when making further changes.
- Validate changes with the project build and regression suites. For compression or hashing changes, also compare against the previous implementation; check byte-identical output where required and old/new archive compatibility.
- Keep large tables in [vendor/tables/](../../vendor/tables/) and build logic in [cmake/Vendors.cmake](../../cmake/Vendors.cmake).
- Preserve source/table copyright and attribution notices. [LICENSE](../../vendor/LICENSE) contains every retained library's license terms; identical Apache 2.0 terms are shared by libbsc and libsais, with applicable LLVM exceptions for newer libsais backports. Source-file notices are consolidated at the top without dropping distinct attributions or license terms.

See the [development guide](index.md) for general build and developer-tool workflows.

[libbsc-upstream]: https://github.com/IlyaGrebnov/libbsc
[libsais-upstream]: https://github.com/IlyaGrebnov/libsais
[libdeflate-upstream]: https://github.com/ebiggers/libdeflate
[zlib-upstream]: https://github.com/cloudflare/zlib
[pthash-upstream]: https://github.com/jermp/pthash
[bits-upstream]: https://github.com/jermp/bits
[xxhash-upstream]: https://github.com/Cyan4973/xxHash
[httplib-upstream]: https://github.com/yhirose/cpp-httplib
