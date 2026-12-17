# SPRING2 Vendored Libraries

These are extensively modified, amalgamated, and pruned derivatives, not untouched upstream distributions. We have removed unused APIs, algorithms, configuration branches, utility code, and build/export machinery, and specialized the remaining implementations for SPRING2's actual callers. The goal is a lean, efficient dependency set optimized for SPRING2, while preserving required compression, hashing, archive compatibility, and supported-platform behavior.

The local APIs intentionally differ from upstream and are not drop-in replacements for the original libraries. An upstream version below identifies the starting point, not a promise that its full feature set or API remains available.

## Directory Structure

| Path | Contents |
| --- | --- |
| [scripts/](scripts/) | Compiled C/C++ sources and headers, including header-only dependencies. Despite the directory name, these are library implementations, not standalone command-line scripts. |
| [cmake/](cmake/) | Per-library build modules, including retained compiler/platform workarounds. |
| [tables/](tables/) | Large, library-prefixed `.inc` lookup tables used by libbsc, libdeflate, and zlib. |
| [CMakeLists.txt](CMakeLists.txt) | Dispatches to the requested library's CMake module. |
| [LICENSE](LICENSE) | Consolidated third-party license terms, grouped by library. |
| [README.md](README.md) | Structure, provenance, and maintenance notes for these modified copies. |
| [bench/](bench/) | Reusable standalone per-library benchmarks and recorded baseline results. |

Consolidated sources are continuous translation units rather than concatenations with embedded file boundaries. Includes and platform setup are grouped at the top, redundant private header guards are removed, and adjacent identical namespaces are combined. Large tables remain included at their definition sites through `../tables/`, rather than being embedded in the implementation files.

Dependencies are built with the project. Internal libraries use `POSITION_INDEPENDENT_CODE ON` for enterprise Linux (PIE) compatibility.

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

Library links point to the upstream GitHub repositories. The versions and revisions identify the original bases before SPRING2-specific modifications.

## SPRING2-Specific Pruning and Modifications

### libbsc and libsais

[libbsc.cpp](scripts/libbsc.cpp) and [libbsc.h](scripts/libbsc.h) retain compression, decompression, and the legacy archive readers. Compression uses BWT/static QLFC and accepts either disabled LZP `(0, 0)` or hash size 16/minimum length 128. Decoding still supports legacy LZP parameters.

Unused sorter/coder selection, inert feature arguments, adaptive QLFC mixers, custom allocator hooks, DLL exports, and unused runtime CPU dispatch have been removed. The tables needed by static coding, compile-time SIMD paths, and sanitizer-safe paths remain.

[libsais.c](scripts/libsais.c) and [libsais.h](scripts/libsais.h) are separate sources compiled into libbsc, whose default allocator they use. They retain sampled and unsampled BWT and inverse BWT, without unused extra-workspace or caller-supplied/output byte-frequency APIs.

Both libraries run without OpenMP. OpenMP code has been removed; the former `SPRING_DISABLE_LIBBSC_OPENMP=OFF` configuration is no longer supported.

### pthash, bits, and xxHash

[pthash.hpp](scripts/pthash.hpp) retains both in-memory and disk-backed builders. They are serial and non-minimal, specialized to 64-bit keys, the range bucketer, compact pilots, load factor 0.94, and average bucket size 4.5. Only disk-backed RAM/temp-directory configuration remains. Unused template/configuration plumbing, internal verbose/progress logging, and timing reports have been removed; seed retries and their failure notices remain.

[bits.hpp](scripts/bits.hpp) retains only the zero-initialized, set-only bit builder, compact pilot packing/access, and helpers needed by those builders.

[xxhash.h](scripts/xxhash.h) retains only `XXH64_uint64(value, seed)`, equivalent to hashing one native-representation 64-bit key with XXH64 on little- and big-endian platforms. Arbitrary-length hashing, unaligned memory access, unused hash algorithms, streaming APIs, and export scaffolding have been removed.

SPRING2's own logging/timing and application-level parallelism are unchanged; removing unused library threading options does not make SPRING2 itself single-threaded.

### libdeflate

[libdeflate.c](scripts/libdeflate.c) and [libdeflate.h](scripts/libdeflate.h) retain gzip/deflate compression at levels 1-9 and CRC32. The static-only API exposes just the six functions used by SPRING2; `libdeflate_gzip_compress_bound` takes only the input size.

CRC templates and the hash-table match finder are specialized to their fixed amalgamation parameters. Unused template fallbacks, generated helpers, constants, CPU-feature probes, and standalone-header scaffolding have been removed without removing the retained compression strategies or platform implementations. Byte-at-a-time CRC uses the first 256 entries of the slicing-by-eight table instead of a duplicate table.

### Cloudflare zlib

[zlib.c](scripts/zlib.c) and [zlib.h](scripts/zlib.h) provide gzip input and inflate; gzip output uses libdeflate. Checked-in CRC and fixed-Huffman tables replace unused table-generation code.

Unused utility/configuration scaffolding, write-only inflate state, and unread public stream fields have been removed. Dictionary-required streams still return `Z_NEED_DICT`, and invalid distances remain errors.

## Maintenance and Licensing

- Treat these copies as SPRING2-specific implementations. Do not overwrite them with upstream releases without reviewing and reapplying the pruning, API changes, and platform workarounds.
- Preserve required legacy decoding, compression levels, both pthash builders, portable hashing semantics, and supported scalar/SIMD paths when making further changes.
- Validate changes with the project build and regression suites. For compression or hashing changes, also compare against the previous implementation; check byte-identical output where required and old/new archive compatibility.
- Keep large tables in [tables/](tables/) and build logic in [cmake/](cmake/).
- Preserve source/table copyright and attribution notices. [LICENSE](LICENSE) contains every retained library's license terms; identical Apache 2.0 terms are shared by libbsc and libsais. Source-file notices are consolidated at the top without dropping distinct attributions or license terms.

See the [development guide](../docs/dev/DEVELOPMENT.md) for general build and developer-tool workflows.

[libbsc-upstream]: https://github.com/IlyaGrebnov/libbsc
[libsais-upstream]: https://github.com/IlyaGrebnov/libsais
[libdeflate-upstream]: https://github.com/ebiggers/libdeflate
[zlib-upstream]: https://github.com/cloudflare/zlib
[pthash-upstream]: https://github.com/jermp/pthash
[bits-upstream]: https://github.com/jermp/bits
[xxhash-upstream]: https://github.com/Cyan4973/xxHash
