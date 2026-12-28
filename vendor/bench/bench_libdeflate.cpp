#include "../scripts/libdeflate.h"
#include "../scripts/zlib.h"

#include "benchmark.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

constexpr double kBytesPerMebibyte = 1048576.0;
constexpr int kGzipWindowBits = MAX_WBITS + 16;
constexpr int kMaxCompressionLevel = 9;
constexpr std::size_t kChecksumChunkBase = 127;
constexpr std::size_t kChecksumChunkMultiplier = 17;
constexpr std::size_t kChecksumChunkRange = 997;

auto inflate_with_zlib(const std::vector<unsigned char> &compressed,
                       std::vector<unsigned char> &output, int window_bits)
    -> void {
  auto input = compressed;
  z_stream stream{};
  stream.next_in = input.data();
  stream.avail_in = static_cast<uInt>(input.size());
  stream.next_out = output.data();
  stream.avail_out = static_cast<uInt>(output.size());

  benchmark::require(inflateInit2(&stream, window_bits) == Z_OK,
                     "zlib inflate initialization failed");
  const int status = inflate(&stream, Z_FINISH);
  benchmark::require(status == Z_STREAM_END,
                     "independent zlib inflate did not reach stream end");
  benchmark::require(stream.total_out == output.size(),
                     "zlib inflate output size mismatch");
  benchmark::require(inflateEnd(&stream) == Z_OK,
                     "zlib inflate cleanup failed");
}

auto validate_crc32(const std::vector<unsigned char> &input) -> void {
  constexpr std::array<std::uint32_t, 3> seeds{
      UINT32_C(0),
      UINT32_C(0x12345678),
      UINT32_C(0xffffffff),
  };
  for (const std::uint32_t seed : seeds) {
    std::uint32_t libdeflate_crc = seed;
    std::uint32_t zlib_crc = seed;
    std::size_t offset = 0;
    while (offset < input.size()) {
      const std::size_t chunk = std::min<std::size_t>(
          kChecksumChunkBase +
              ((offset * kChecksumChunkMultiplier) % kChecksumChunkRange),
          input.size() - offset);
      libdeflate_crc = libdeflate_crc32(
          libdeflate_crc,
          std::span<const unsigned char>(input).subspan(offset, chunk).data(),
          chunk);
      zlib_crc = static_cast<std::uint32_t>(crc32(
          zlib_crc,
          std::span<const unsigned char>(input).subspan(offset, chunk).data(),
          static_cast<uInt>(chunk)));
      offset += chunk;
    }
    benchmark::require(libdeflate_crc == zlib_crc,
                       "libdeflate CRC32 differs from seeded zlib CRC32");
  }

  benchmark::consume(libdeflate_crc32(UINT32_C(0), input.data(), input.size()));
}

auto validate_compression(const std::vector<unsigned char> &input,
                          int window_bits,
                          const std::vector<unsigned char> &compressed)
    -> void {
  std::vector<unsigned char> inflated(input.size());
  inflate_with_zlib(compressed, inflated, window_bits);
  benchmark::require(inflated == input,
                     "independent zlib inflate differs from input");
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(
      argc, argv, "libdeflate", [](const benchmark::Options &options) {
        const std::size_t bound = libdeflate_gzip_compress_bound(options.size);
        benchmark::require(bound >= options.size && bound > 0,
                           "libdeflate gzip bound is invalid");

        for (const char *pattern : {"dna", "qualities", "random"}) {
          const std::vector<unsigned char> input =
              benchmark::make_bytes(options.size, pattern);

          // Compressor allocation and all independent zlib validation happen
          // before benchmark::run timing; neither allocation nor validation is
          // timed.
          validate_crc32(input);

          benchmark::run("libdeflate", std::string("crc32/") + pattern, "MiB/s",
                         static_cast<double>(input.size()) / kBytesPerMebibyte,
                         options, [&input] {
                           benchmark::consume(libdeflate_crc32(
                               UINT32_C(0), input.data(), input.size()));
                         });

          for (int level = 1; level <= kMaxCompressionLevel; ++level) {
            libdeflate_compressor *compressor =
                libdeflate_alloc_compressor(level);
            benchmark::require(compressor != nullptr,
                               "libdeflate compressor allocation failed");
            std::vector<unsigned char> raw_output(bound);
            std::vector<unsigned char> gzip_output(bound);

            const std::size_t raw_size = libdeflate_deflate_compress(
                compressor, input.data(), input.size(), raw_output.data(),
                bound);
            benchmark::require(
                raw_size > 0 && raw_size <= bound,
                "libdeflate raw compression return/size is invalid");
            raw_output.resize(raw_size);
            validate_compression(input, -MAX_WBITS, raw_output);

            benchmark::run(
                "libdeflate",
                std::string("raw/") + pattern + "/l" + std::to_string(level),
                "MiB/s", static_cast<double>(input.size()) / kBytesPerMebibyte,
                options, [&] {
                  const std::size_t size = libdeflate_deflate_compress(
                      compressor, input.data(), input.size(), raw_output.data(),
                      bound);
                  benchmark::require(
                      size > 0 && size <= bound,
                      "libdeflate raw timed output size is invalid");
                  benchmark::consume(static_cast<std::uint64_t>(size));
                });

            const std::size_t gzip_size =
                libdeflate_gzip_compress(compressor, input.data(), input.size(),
                                         gzip_output.data(), bound);
            benchmark::require(
                gzip_size > 0 && gzip_size <= bound,
                "libdeflate gzip compression return/size is invalid");
            gzip_output.resize(gzip_size);
            validate_compression(input, kGzipWindowBits, gzip_output);

            benchmark::run(
                "libdeflate",
                std::string("gzip/") + pattern + "/l" + std::to_string(level),
                "MiB/s", static_cast<double>(input.size()) / kBytesPerMebibyte,
                options, [&] {
                  const std::size_t size = libdeflate_gzip_compress(
                      compressor, input.data(), input.size(),
                      gzip_output.data(), bound);
                  benchmark::require(
                      size > 0 && size <= bound,
                      "libdeflate gzip timed output size is invalid");
                  benchmark::consume(static_cast<std::uint64_t>(size));
                });

            libdeflate_free_compressor(compressor);
          }
        }
      });
}
