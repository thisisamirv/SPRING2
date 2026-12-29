// pipeline TUs enable-all remainder Implements background and multi-threaded
// BGZF (Block Gzip Format) handling used to read and process gzipped FASTQ
// inputs efficiently.

#include "bgzf.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <libdeflate.h>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace spring {

void ensure_libdeflate_cpu_dispatch_ready() {
  static std::once_flag once;
  std::call_once(once, [] {
    // Non-null pointer required: libdeflate_crc32 returns early on NULL
    // without running the arch dispatcher.
    static const unsigned char kByte = 0;
    (void)libdeflate_crc32(0, &kByte, 0);
  });
}

namespace {

// BGZF block = 10-byte gzip header + 8-byte extra (XLEN/BC/BSIZE) + deflate
// payload + 8-byte trailer. Total size must be <= 65536 so BSIZE (= size - 1)
// fits in uint16_t.
constexpr size_t kBgzfMaxBlockSize = 65536;
constexpr size_t kBgzfGzipHeaderWithExtra = 18;
constexpr size_t kBgzfGzipTrailer = 8;
constexpr size_t kBgzfMaxCompressedPayload =
    kBgzfMaxBlockSize - kBgzfGzipHeaderWithExtra - kBgzfGzipTrailer; // 65510
// Leave headroom for incompressible expansion (same default as htslib).
constexpr size_t kBgzfMaxUncompressed = 0xff00;
constexpr size_t kGzipHeaderBytes = 10;
constexpr size_t kBgzfEofBytes = 28;
constexpr unsigned kByteMask = 0xffU;
constexpr unsigned kBitsPerByte = 8U;

// Empty BGZF EOF marker: gzip header + BC extra with BSIZE=27 + empty stored
// deflate block + zero CRC/ISIZE. Total 28 bytes.
constexpr std::array<unsigned char, kBgzfEofBytes> kBgzfEofBlock = {
    0x1f, 0x8b, 0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff,
    0x06, 0x00, 'B',  'C',  0x02, 0x00, 0x1b, 0x00, 0x03, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

constexpr std::array<unsigned char, kGzipHeaderBytes> kGzipHeader = {
    0x1f, 0x8b, 0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff,
};

void append_bytes(std::string &output, std::span<const unsigned char> bytes) {
  std::ranges::transform(
      bytes, std::back_inserter(output),
      [](unsigned char byte) { return static_cast<char>(byte); });
}

template <std::size_t Width>
void append_le(std::string &output, uint32_t value) {
  for (std::size_t byte_index = 0; byte_index < Width; ++byte_index) {
    output.push_back(static_cast<char>(value & kByteMask));
    value >>= kBitsPerByte;
  }
}

} // namespace

auto bgzf_eof_block() -> std::string {
  std::string block;
  block.reserve(kBgzfEofBlock.size());
  append_bytes(block, kBgzfEofBlock);
  return block;
}

namespace {

// libdeflate levels run 0-12.
constexpr int kMaxCompressorLevel = 12;

struct compressor_free_list {
  std::mutex mutex;
  std::array<std::vector<libdeflate_compressor *>, kMaxCompressorLevel + 1>
      idle_by_level;
  compressor_free_list() = default;
  compressor_free_list(const compressor_free_list &) = delete;
  auto operator=(const compressor_free_list &)
      -> compressor_free_list & = delete;
  compressor_free_list(compressor_free_list &&) = delete;
  auto operator=(compressor_free_list &&) -> compressor_free_list & = delete;
  ~compressor_free_list() {
    for (const std::vector<libdeflate_compressor *> &idle : idle_by_level) {
      for (libdeflate_compressor *compressor : idle) {
        libdeflate_free_compressor(compressor);
      }
    }
  }
};

auto free_list() -> compressor_free_list & {
  static compressor_free_list list;
  return list;
}

} // namespace

CompressorLease::CompressorLease(const int level) : level_(level) {
  ensure_libdeflate_cpu_dispatch_ready();
  if (level < 0 || level > kMaxCompressorLevel) {
    throw std::runtime_error("Failed to allocate libdeflate compressor");
  }
  {
    compressor_free_list &list = free_list();
    const std::scoped_lock lock(list.mutex);
    std::vector<libdeflate_compressor *> &idle =
        list.idle_by_level.at(static_cast<size_t>(level));
    if (!idle.empty()) {
      compressor_ = idle.back();
      idle.pop_back();
      return;
    }
  }
  compressor_ = libdeflate_alloc_compressor(level);
  if (compressor_ == nullptr) {
    throw std::runtime_error("Failed to allocate libdeflate compressor");
  }
}

CompressorLease::~CompressorLease() {
  if (compressor_ == nullptr) {
    return;
  }
  compressor_free_list &list = free_list();
  const std::scoped_lock lock(list.mutex);
  try {
    list.idle_by_level.at(static_cast<size_t>(level_)).push_back(compressor_);
  } catch (...) {
    libdeflate_free_compressor(compressor_);
  }
}

auto bgzf_compress_buffer(const std::string &buffer, int level)
    -> std::vector<std::string> {
  if (buffer.empty()) {
    return {};
  }

  const CompressorLease lease(level);
  libdeflate_compressor *compressor = lease.get();
  std::vector<std::string> blocks;
  const std::span<const char> input(buffer.data(), buffer.size());
  std::size_t offset = 0;
  std::vector<char> compressed_buf(kBgzfMaxCompressedPayload);

  while (offset < input.size()) {
    const std::size_t remaining = input.size() - offset;
    std::size_t to_compress = std::min(remaining, kBgzfMaxUncompressed);
    size_t compressed_size = 0;

    // Cap the deflate output to the max payload that still fits in a BGZF
    // block. If the chunk is incompressible, shrink and retry.
    while (true) {
      const auto chunk = input.subspan(offset, to_compress);
      compressed_size = libdeflate_deflate_compress(
          compressor, chunk.data(), chunk.size(), compressed_buf.data(),
          compressed_buf.size());
      if (compressed_size != 0) {
        break;
      }
      if (to_compress <= 1) {
        throw std::runtime_error("BGZF block compression failed");
      }
      to_compress /= 2;
    }

    const size_t block_size =
        kBgzfGzipHeaderWithExtra + compressed_size + kBgzfGzipTrailer;
    if (block_size > kBgzfMaxBlockSize) {
      throw std::runtime_error("BGZF block exceeds 64 KiB limit");
    }

    const auto chunk = input.subspan(offset, to_compress);
    std::string block;
    block.reserve(block_size);
    append_bytes(block, kGzipHeader);
    constexpr uint16_t kExtraLength = 6;
    constexpr uint16_t kSubfieldLength = 2;
    const auto block_size_field = static_cast<uint16_t>(block_size - 1);
    append_le<sizeof(kExtraLength)>(block, kExtraLength);
    block.push_back('B');
    block.push_back('C');
    append_le<sizeof(kSubfieldLength)>(block, kSubfieldLength);
    append_le<sizeof(block_size_field)>(block, block_size_field);
    block.append(compressed_buf.data(), compressed_size);
    const uint32_t crc = libdeflate_crc32(0, chunk.data(), chunk.size());
    const auto uncompressed_size = static_cast<uint32_t>(to_compress);
    append_le<sizeof(crc)>(block, crc);
    append_le<sizeof(uncompressed_size)>(block, uncompressed_size);

    blocks.push_back(std::move(block));
    offset += to_compress;
  }

  return blocks;
}

} // namespace spring
