#include "../scripts/libdeflate.h"
#include "../scripts/zlib.h"

#include "benchmark.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

void inflate_with_zlib(const std::vector<unsigned char> &compressed,
                       std::vector<unsigned char> &output, int window_bits) {
  z_stream stream{};
  stream.next_in =
      reinterpret_cast<Bytef *>(const_cast<unsigned char *>(compressed.data()));
  stream.avail_in = static_cast<uInt>(compressed.size());
  stream.next_out = reinterpret_cast<Bytef *>(output.data());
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

void validate_crc32(const std::vector<unsigned char> &input) {
  const std::uint32_t seeds[] = {0u, 0x12345678u, 0xffffffffu};
  for (const std::uint32_t seed : seeds) {
    std::uint32_t libdeflate_crc = seed;
    std::uint32_t zlib_crc = seed;
    std::size_t offset = 0;
    while (offset < input.size()) {
      const std::size_t chunk = std::min<std::size_t>(
          127u + ((offset * 17u) % 997u), input.size() - offset);
      libdeflate_crc =
          libdeflate_crc32(libdeflate_crc, input.data() + offset, chunk);
      zlib_crc = static_cast<std::uint32_t>(crc32(
          zlib_crc, reinterpret_cast<const Bytef *>(input.data() + offset),
          static_cast<uInt>(chunk)));
      offset += chunk;
    }
    benchmark::require(libdeflate_crc == zlib_crc,
                       "libdeflate CRC32 differs from seeded zlib CRC32");
  }

  benchmark::consume(libdeflate_crc32(0u, input.data(), input.size()));
}

void validate_compression(const std::vector<unsigned char> &input,
                          const std::vector<unsigned char> &compressed,
                          int window_bits) {
  std::vector<unsigned char> inflated(input.size());
  inflate_with_zlib(compressed, inflated, window_bits);
  benchmark::require(inflated == input,
                     "independent zlib inflate differs from input");
}

} // namespace

int main(int argc, char **argv) {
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
                         input.size() / 1048576.0, options, [&input]() {
                           benchmark::consume(libdeflate_crc32(0u, input.data(),
                                                               input.size()));
                         });

          for (int level = 1; level <= 9; ++level) {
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
            validate_compression(input, raw_output, -MAX_WBITS);

            benchmark::run(
                "libdeflate",
                std::string("raw/") + pattern + "/l" + std::to_string(level),
                "MiB/s", input.size() / 1048576.0, options, [&]() {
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
            validate_compression(input, gzip_output, MAX_WBITS | 16);

            benchmark::run(
                "libdeflate",
                std::string("gzip/") + pattern + "/l" + std::to_string(level),
                "MiB/s", input.size() / 1048576.0, options, [&]() {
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
