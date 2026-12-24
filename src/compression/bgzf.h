// Declares structures and APIs for handling BGZF (Block Gzipped Format) data,
// enabling random access or multi-threaded reading of compressed inputs.

#ifndef SPRING_BGZF_H_
#define SPRING_BGZF_H_

#include <string>
#include <vector>

struct libdeflate_compressor;

namespace spring {

// Force libdeflate's lazy CRC32 CPU-dispatch to complete on one thread before
// parallel gzip/BGZF work. First callers race on the volatile crc32_impl
// function pointer otherwise (TSan: crc32.c:108).
void ensure_libdeflate_cpu_dispatch_ready();

// 28-byte empty BGZF EOF marker (BSIZE == 27). Append once at the end of a
// complete BGZF stream so htslib-style readers do not treat it as truncated.
auto bgzf_eof_block() -> std::string;

// Borrows a libdeflate compressor from a process-wide free list and returns it
// on destruction. Allocating one per call costs about 650 KB of mallocs and
// page faults at levels 2-9; libdeflate re-initialises all per-stream state on
// every compress call, so reuse never changes the output. (A thread_local cache
// was avoided on purpose: its destructors race pool shutdown on MinGW.)
class CompressorLease {
public:
  explicit CompressorLease(int level);
  ~CompressorLease();
  CompressorLease(const CompressorLease &) = delete;
  auto operator=(const CompressorLease &) -> CompressorLease & = delete;
  CompressorLease(CompressorLease &&) = delete;
  auto operator=(CompressorLease &&) -> CompressorLease & = delete;

  [[nodiscard]] auto get() const -> libdeflate_compressor * {
    return compressor_;
  }

private:
  libdeflate_compressor *compressor_ = nullptr;
  int level_ = 0;
};

auto bgzf_compress_buffer(const std::string &buffer, int level = 6)
    -> std::vector<std::string>;

} // namespace spring

#endif
