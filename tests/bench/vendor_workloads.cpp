#include "bits.hpp"
#include "libbsc.h"
#include "libdeflate.h"
#include "libsais.h"
#include "measurement.hpp"
#include "pthash.hpp"
#include "xxhash.h"
#include "zlib.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace vendor_libbsc {

namespace {

struct Setting {
  int hash_size;
  int min_length;
  const char *name;
};

constexpr std::array<Setting, 2> settings{
    Setting{.hash_size = 0, .min_length = 0, .name = "lzp_0_0"},
    Setting{.hash_size = 16, .min_length = 128, .name = "lzp_16_128"},
};
constexpr std::array<const char *, 3> patterns{"dna", "qualities", "random"};
constexpr double kBytesPerMebibyte = 1048576.0;

struct Dataset {
  std::string pattern;
  std::vector<unsigned char> input;
  std::array<std::vector<unsigned char>, settings.size()> compressed;
};

auto check_block_size(int block_size, std::size_t capacity) -> void {
  benchmark::require(block_size >= LIBBSC_HEADER_SIZE &&
                         std::cmp_less_equal(block_size, capacity),
                     "libbsc compression failed or returned an invalid size");
}

auto prepare_dataset(const benchmark::Options &options, const char *pattern)
    -> Dataset {
  Dataset dataset;
  dataset.pattern = pattern;
  dataset.input = benchmark::make_bytes(options.size, pattern);
  const int original_size = static_cast<int>(dataset.input.size());
  std::vector<unsigned char> restored(options.size);
  for (std::size_t i = 0; i < settings.size(); ++i) {
    auto &block = dataset.compressed.at(i);
    block.resize(options.size + LIBBSC_HEADER_SIZE);
    const int compressed_size =
        bsc_compress(dataset.input.data(), block.data(), original_size,
                     settings.at(i).hash_size, settings.at(i).min_length);
    check_block_size(compressed_size, block.size());
    block.resize(static_cast<std::size_t>(compressed_size));
    int header_block_size = 0;
    int header_data_size = 0;
    benchmark::require(bsc_block_info(block.data(), compressed_size,
                                      &header_block_size,
                                      &header_data_size) == LIBBSC_NO_ERROR &&
                           header_block_size == compressed_size &&
                           header_data_size == original_size,
                       "libbsc block information mismatch");
    const auto original_block = block;
    benchmark::require(bsc_decompress(block.data(), compressed_size,
                                      restored.data(),
                                      original_size) == LIBBSC_NO_ERROR,
                       "libbsc decompression failed");
    benchmark::require(restored == dataset.input, "libbsc round trip mismatch");
    // Verify that the external decoder did not modify its input buffer.
    // cppcheck-suppress knownConditionTrueFalse
    benchmark::require(block == original_block,
                       "libbsc decompression modified its input");
    benchmark::require(dataset.input ==
                           benchmark::make_bytes(options.size, pattern),
                       "libbsc compression modified its input");
  }
  return dataset;
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  benchmark::require(options.size <= static_cast<std::size_t>(
                                         std::numeric_limits<int>::max()) -
                                         LIBBSC_HEADER_SIZE,
                     "input is too large for libbsc");
  benchmark::require(bsc_init() == LIBBSC_NO_ERROR,
                     "libbsc initialization failed");

  std::vector<Dataset> datasets;
  datasets.reserve(patterns.size());
  std::ranges::transform(patterns, std::back_inserter(datasets),
                         [&options](const char *pattern) {
                           return prepare_dataset(options, pattern);
                         });

  const int original_size = static_cast<int>(options.size);
  const double mib = static_cast<double>(options.size) / kBytesPerMebibyte;
  std::vector<unsigned char> output(options.size + LIBBSC_HEADER_SIZE);
  for (const auto &dataset : datasets) {
    for (std::size_t i = 0; i < settings.size(); ++i) {
      const auto &setting = settings.at(i);
      const auto &block = dataset.compressed.at(i);
      const std::string suffix = dataset.pattern + "_" + setting.name;

      // Out-of-place calls reuse caller buffers; libbsc's internal allocation,
      // copying and any automatic stored-block fallback remain in the timing.
      benchmark::run(
          "libbsc", "compress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int size =
                bsc_compress(dataset.input.data(), output.data(), original_size,
                             setting.hash_size, setting.min_length);
            check_block_size(size, output.size());
            benchmark::consume(static_cast<std::uint64_t>(size) +
                               output.at(static_cast<std::size_t>(size) - 1));
          });
      benchmark::run(
          "libbsc", "decompress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int result =
                bsc_decompress(block.data(), static_cast<int>(block.size()),
                               output.data(), original_size);
            benchmark::require(result == LIBBSC_NO_ERROR,
                               "libbsc decompression failed");
            benchmark::consume(output.front() + output.at(options.size - 1));
          });
    }
  }
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(
      argc, argv, "libbsc",
      [](const benchmark::Options &options) { run_benchmarks(options); });
}

} // namespace vendor_libbsc

namespace vendor_libsais {

namespace {

// Match the sample spacing used by the retained libbsc BWT wrapper.
auto sampling_stride(int32_t length) -> int32_t {
  constexpr int32_t kBwtTargetSampleCount = 8;
  constexpr unsigned int kByteShift = 8U;
  constexpr unsigned int kHalfWordShift = 16U;
  auto bits = static_cast<std::uint32_t>(length / kBwtTargetSampleCount);
  bits |= bits >> 1U;
  bits |= bits >> 2U;
  bits |= bits >> 4U;
  bits |= bits >> kByteShift;
  bits |= bits >> kHalfWordShift;
  return static_cast<int32_t>((bits >> 1U) + 1U);
}

auto run_pattern(const benchmark::Options &options, const char *pattern)
    -> void {
  const auto input = benchmark::make_bytes(options.size, pattern);
  const auto length = static_cast<int32_t>(input.size());
  const auto stride = sampling_stride(length);
  const auto sample_count = (static_cast<std::size_t>(length - 1) /
                             static_cast<std::size_t>(stride)) +
                            1;
  std::vector<int32_t> forward_workspace(input.size());
  std::vector<int32_t> inverse_workspace(input.size() + 1);
  std::vector<int32_t> samples(sample_count);
  std::vector<unsigned char> transformed(input.size());
  std::vector<unsigned char> sampled(input.size());
  std::vector<unsigned char> output(input.size());

  const auto index = libsais_bwt(input.data(), transformed.data(),
                                 forward_workspace.data(), length);
  benchmark::require(index > 0 && index <= length, "libsais BWT failed");
  benchmark::require(libsais_bwt_aux(input.data(), sampled.data(),
                                     forward_workspace.data(), length, stride,
                                     samples.data()) == 0,
                     "libsais sampled BWT failed");
  benchmark::require(transformed == sampled && samples.front() == index,
                     "libsais BWT variants disagree");
  for (const auto sample : samples) {
    benchmark::require(sample > 0 && sample <= length,
                       "libsais sample index out of range");
  }
  const auto reset_output = [&] {
    for (std::size_t i = 0; i < input.size(); ++i) {
      output.at(i) = static_cast<unsigned char>(input.at(i) ^ UINT8_MAX);
    }
  };
  reset_output();
  benchmark::require(libsais_unbwt(transformed.data(), output.data(),
                                   inverse_workspace.data(), length,
                                   index) == 0,
                     "libsais inverse BWT failed");
  benchmark::require(output == input, "libsais inverse BWT mismatch");
  reset_output();
  benchmark::require(libsais_unbwt_aux(sampled.data(), output.data(),
                                       inverse_workspace.data(), length, stride,
                                       samples.data()) == 0,
                     "libsais sampled inverse BWT failed");
  benchmark::require(output == input, "libsais sampled inverse BWT mismatch");

  const double mib = static_cast<double>(input.size()) / 1048576.0;
  const std::string prefix = std::string(pattern) + "/";
  // Buffers and inverse fixtures are reused; libsais' internal allocations
  // remain part of each call. Out-of-place calls do not require a per-iteration
  // copy.
  benchmark::run("libsais", prefix + "bwt", "MiB/s", mib, options, [&] {
    const auto result = libsais_bwt(input.data(), transformed.data(),
                                    forward_workspace.data(), length);
    benchmark::require(result > 0 && result <= length, "libsais BWT failed");
    benchmark::consume(static_cast<std::uint64_t>(result) + transformed.at(0));
  });
  benchmark::run("libsais", prefix + "bwt_sampled", "MiB/s", mib, options, [&] {
    const auto result =
        libsais_bwt_aux(input.data(), sampled.data(), forward_workspace.data(),
                        length, stride, samples.data());
    benchmark::require(result == 0, "libsais sampled BWT failed");
    benchmark::consume(static_cast<std::uint64_t>(samples.at(0)) +
                       sampled.at(0));
  });
  benchmark::run("libsais", prefix + "unbwt", "MiB/s", mib, options, [&] {
    const auto result = libsais_unbwt(transformed.data(), output.data(),
                                      inverse_workspace.data(), length, index);
    benchmark::require(result == 0, "libsais inverse BWT failed");
    benchmark::consume(output.at(0));
  });
  benchmark::run(
      "libsais", prefix + "unbwt_sampled", "MiB/s", mib, options, [&] {
        const auto result = libsais_unbwt_aux(sampled.data(), output.data(),
                                              inverse_workspace.data(), length,
                                              stride, samples.data());
        benchmark::require(result == 0, "libsais sampled inverse BWT failed");
        benchmark::consume(output.at(0));
      });
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(
      argc, argv, "libsais", [](const benchmark::Options &options) {
        for (const char *pattern : {"dna", "qualities", "random"}) {
          run_pattern(options, pattern);
        }
      });
}

} // namespace vendor_libsais

namespace vendor_libdeflate {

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

auto run(int argc, char **argv) -> int {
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

} // namespace vendor_libdeflate

namespace vendor_zlib {

namespace {

using Bytes = std::vector<unsigned char>;
constexpr std::uint32_t kAdlerModulus = 65521U;
constexpr std::size_t kAdlerBlockSize = 5552;
constexpr unsigned kAdlerSumBits = std::numeric_limits<std::uint16_t>::digits;
constexpr unsigned kBitsPerByte = std::numeric_limits<std::uint8_t>::digits;
constexpr unsigned kZlibHeaderCheckDivisor = 31U;
constexpr std::size_t kZlibHeaderBytes = 2;
constexpr std::size_t kZlibTrailerBytes = sizeof(std::uint32_t);
constexpr int kGzipWindowBits = MAX_WBITS + 16;
constexpr int kFixtureCompressionLevel = 6;
constexpr std::size_t kChecksumChunkSize = 4093;
constexpr double kBytesPerMebibyte = 1024.0 * 1024.0;

auto adler32_reference(std::uint32_t adler, std::span<const unsigned char> data)
    -> std::uint32_t {
  std::uint32_t low_sum = adler & UINT16_MAX;
  std::uint32_t high_sum = adler >> kAdlerSumBits;
  while (!data.empty()) {
    const auto block = std::min<std::size_t>(data.size(), kAdlerBlockSize);
    for (const auto byte : data.first(block)) {
      low_sum += byte;
      high_sum += low_sum;
    }
    low_sum %= kAdlerModulus;
    high_sum %= kAdlerModulus;
    data = data.subspan(block);
  }
  return (high_sum << kAdlerSumBits) | low_sum;
}

auto adler32_chunks(std::uint32_t seed, const Bytes &input) -> std::uint32_t {
  auto checksum = seed;
  const std::span<const unsigned char> input_span(input);
  for (std::size_t offset = 0; offset < input.size();) {
    const auto count = std::min(kChecksumChunkSize, input.size() - offset);
    checksum = adler32_reference(checksum, input_span.subspan(offset, count));
    offset += count;
  }
  return checksum;
}

auto crc32_chunks(std::uint32_t seed, const Bytes &input) -> std::uint32_t {
  auto checksum = static_cast<uLong>(seed);
  const std::span<const unsigned char> input_span(input);
  for (std::size_t offset = 0; offset < input.size();) {
    const auto count = std::min(kChecksumChunkSize, input.size() - offset);
    checksum = crc32(checksum, input_span.subspan(offset, count).data(),
                     static_cast<uInt>(count));
    offset += count;
  }
  return static_cast<std::uint32_t>(checksum);
}

auto raw_deflate(const Bytes &input, libdeflate_compressor *compressor)
    -> Bytes {
  Bytes output(libdeflate_gzip_compress_bound(input.size()));
  const auto size = libdeflate_deflate_compress(
      compressor, input.data(), input.size(), output.data(), output.size());
  benchmark::require(size != 0, "libdeflate raw fixture compression failed");
  output.resize(size);
  return output;
}

auto zlib_wrap(const Bytes &input, libdeflate_compressor *compressor) -> Bytes {
  auto deflate = raw_deflate(input, compressor);
  constexpr unsigned char cmf = 0x78; // DEFLATE, 32 KiB window.
  unsigned char flg = 0x01; // Fastest check bits; no preset dictionary.
  while (((static_cast<unsigned>(cmf) << kBitsPerByte) | flg) %
             kZlibHeaderCheckDivisor !=
         0) {
    ++flg;
  }
  Bytes output(deflate.size() + kZlibHeaderBytes + kZlibTrailerBytes);
  output.at(0) = cmf;
  output.at(1) = flg;
  std::ranges::copy(deflate, output.begin() + kZlibHeaderBytes);
  const auto adler =
      adler32_reference(1, std::span<const unsigned char>(input));
  const auto trailer = output.size() - kZlibTrailerBytes;
  output.at(trailer) = static_cast<unsigned char>(adler >> (3U * kBitsPerByte));
  output.at(trailer + 1) =
      static_cast<unsigned char>(adler >> (2U * kBitsPerByte));
  output.at(trailer + 2) = static_cast<unsigned char>(adler >> kBitsPerByte);
  output.at(trailer + 3) = static_cast<unsigned char>(adler);
  return output;
}

auto gzip_compress(const Bytes &input, libdeflate_compressor *compressor)
    -> Bytes {
  Bytes output(libdeflate_gzip_compress_bound(input.size()));
  const auto size = libdeflate_gzip_compress(
      compressor, input.data(), input.size(), output.data(), output.size());
  benchmark::require(size != 0, "libdeflate gzip fixture compression failed");
  output.resize(size);
  return output;
}

class Compressor {
public:
  Compressor() : value_(libdeflate_alloc_compressor(kFixtureCompressionLevel)) {
    benchmark::require(value_ != nullptr,
                       "could not allocate fixture compressor");
  }
  ~Compressor() noexcept { libdeflate_free_compressor(value_); }
  Compressor(const Compressor &) = delete;
  auto operator=(const Compressor &) -> Compressor & = delete;
  Compressor(Compressor &&) = delete;
  auto operator=(Compressor &&) -> Compressor & = delete;
  [[nodiscard]] auto get() const -> libdeflate_compressor * { return value_; }

private:
  libdeflate_compressor *value_;
};

auto inflate_once(Bytes &compressed, Bytes &output, int window_bits) -> void {
  z_stream stream{};
  benchmark::require(inflateInit2(&stream, window_bits) == Z_OK,
                     "inflateInit2 failed");
  stream.next_in = compressed.data();
  stream.avail_in = static_cast<uInt>(compressed.size());
  stream.next_out = output.data();
  stream.avail_out = static_cast<uInt>(output.size());
  const auto result = inflate(&stream, Z_FINISH);
  const auto total_out = stream.total_out;
  const bool complete = result == Z_STREAM_END && total_out == output.size() &&
                        stream.avail_in == 0;
  const auto ended = inflateEnd(&stream);
  benchmark::require(complete, "inflate did not consume and produce all bytes");
  benchmark::require(ended == Z_OK, "inflateEnd failed");
  benchmark::consume(static_cast<std::uint64_t>(output.front()) ^
                     static_cast<std::uint64_t>(output.back()) ^
                     static_cast<std::uint64_t>(total_out));
}

auto uncompress_once(const Bytes &compressed, Bytes &output) -> void {
  auto output_size = static_cast<uLongf>(output.size());
  const auto result = uncompress(output.data(), &output_size, compressed.data(),
                                 static_cast<uLong>(compressed.size()));
  benchmark::require(result == Z_OK && output_size == output.size(),
                     "uncompress failed");
  benchmark::consume(static_cast<std::uint64_t>(output.front()) ^
                     static_cast<std::uint64_t>(output.back()) ^
                     static_cast<std::uint64_t>(output_size));
}

auto validate_decode(Bytes &compressed, const Bytes &expected, int window_bits,
                     const char *description) -> void {
  Bytes decoded(expected.size());
  inflate_once(compressed, decoded, window_bits);
  benchmark::require(decoded == expected,
                     std::string(description) + " fixture decoded incorrectly");
}

class TemporaryFile {
public:
  TemporaryFile() {
    std::error_code error;
    const auto directory = std::filesystem::temp_directory_path(error);
    benchmark::require(!error, "could not locate temporary directory");
    auto state = static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    state ^=
        static_cast<std::uint64_t>(std::hash<const TemporaryFile *>{}(this));
    constexpr unsigned kFileAttempts = 64;
    for (unsigned attempt = 0; attempt < kFileAttempts; ++attempt) {
      const auto nonce = benchmark::random_u64(state);
      const auto stem = "spring-zlib-bench-" + std::to_string(nonce) + "-" +
                        std::to_string(attempt);
      lock_path_ = directory / (stem + ".lock");
      path_ = directory / (stem + ".gz");
      std::error_code create_error;
      if (std::filesystem::create_directory(lock_path_, create_error)) {
        file_.open(path_, std::ios::binary);
        if (!file_) {
          std::error_code ignored;
          std::filesystem::remove(lock_path_, ignored);
          lock_path_.clear();
          throw std::runtime_error("could not create temporary gzip fixture");
        }
        return;
      }
      if (create_error) {
        throw std::runtime_error("could not create temporary gzip fixture");
      }
    }
    throw std::runtime_error("could not reserve a unique temporary filename");
  }

  ~TemporaryFile() noexcept {
    try {
      if (file_.is_open()) {
        file_.close();
      }
      std::error_code ignored;
      std::filesystem::remove(path_, ignored);
    } catch (...) {
      // Best-effort diagnostic from noexcept cleanup.
      static_cast<void>(
          std::fputs("could not remove temporary gzip fixture\n", stderr));
    }
    try {
      std::error_code ignored;
      std::filesystem::remove(lock_path_, ignored);
    } catch (...) {
      static_cast<void>(
          std::fputs("could not remove temporary gzip lock\n", stderr));
    }
  }
  TemporaryFile(const TemporaryFile &) = delete;
  auto operator=(const TemporaryFile &) -> TemporaryFile & = delete;
  TemporaryFile(TemporaryFile &&) = delete;
  auto operator=(TemporaryFile &&) -> TemporaryFile & = delete;

  auto write(const Bytes &bytes) -> void {
    benchmark::require(file_.is_open(), "temporary fixture is not writable");
    std::string raw_bytes(bytes.size(), '\0');
    std::memcpy(raw_bytes.data(), bytes.data(), bytes.size());
    file_.write(raw_bytes.data(),
                static_cast<std::streamsize>(raw_bytes.size()));
    benchmark::require(file_.good(), "could not write temporary gzip fixture");
    file_.close();
    benchmark::require(file_.good(), "could not close temporary gzip fixture");
  }

  [[nodiscard]] auto path() const -> const std::filesystem::path & {
    return path_;
  }

private:
  std::filesystem::path path_;
  std::filesystem::path lock_path_;
  std::ofstream file_;
};

struct GzipCloser {
  auto operator()(std::remove_pointer_t<gzFile> *file) const noexcept -> void {
    if (file != nullptr) {
      gzclose(file);
    }
  }
};

class GzipReader {
public:
  explicit GzipReader(const char *path) : file_(gzopen(path, "rb")) {
    benchmark::require(file_ != nullptr, "gzopen failed");
  }
  ~GzipReader() noexcept = default;
  GzipReader(const GzipReader &) = delete;
  auto operator=(const GzipReader &) -> GzipReader & = delete;
  GzipReader(GzipReader &&) = delete;
  auto operator=(GzipReader &&) -> GzipReader & = delete;

  auto read_all(Bytes &output) -> std::size_t {
    std::size_t total = 0;
    while (total < output.size()) {
      const auto remaining = output.size() - total;
      const auto request = static_cast<unsigned>(std::min<std::size_t>(
          remaining, std::numeric_limits<unsigned>::max()));
      const int count = gzread(
          file_.get(), std::span<unsigned char>(output).subspan(total).data(),
          request);
      benchmark::require(count >= 0, "gzread failed before end of file");
      if (count == 0) {
        break;
      }
      total += static_cast<std::size_t>(count);
    }
    unsigned char extra = 0;
    const int trailing = gzread(file_.get(), &extra, 1);
    int error = Z_OK;
    gzerror(file_.get(), &error);
    benchmark::require(trailing == 0 && error == Z_OK,
                       "gzip stream did not end cleanly");
    const int close_result = gzclose(file_.release());
    benchmark::require(close_result == Z_OK, "gzclose failed");
    return total;
  }

private:
  std::unique_ptr<std::remove_pointer_t<gzFile>, GzipCloser> file_;
};

auto read_gzip_file(const std::filesystem::path &path, Bytes &output) -> void {
  GzipReader reader(path.string().c_str());
  const auto total = reader.read_all(output);
  benchmark::require(total == output.size(),
                     "gzip file returned wrong byte count");
  benchmark::consume(static_cast<std::uint64_t>(output.front()) ^
                     static_cast<std::uint64_t>(output.back()) ^
                     static_cast<std::uint64_t>(total));
}

auto run_pattern(const benchmark::Options &options, const char *pattern,
                 const Compressor &compressor) -> void {
  const auto input = benchmark::make_bytes(options.size, pattern);
  const double mib_per_iteration =
      static_cast<double>(input.size()) / kBytesPerMebibyte;
  auto raw = raw_deflate(input, compressor.get());
  auto wrapped = zlib_wrap(input, compressor.get());
  auto gzip = gzip_compress(input, compressor.get());

  validate_decode(raw, input, -MAX_WBITS, "raw DEFLATE");
  validate_decode(wrapped, input, MAX_WBITS, "zlib-wrapped DEFLATE");
  validate_decode(gzip, input, kGzipWindowBits, "gzip");
  Bytes decoded(input.size());
  uncompress_once(wrapped, decoded);
  benchmark::require(decoded == input,
                     "uncompress fixture decoded incorrectly");

  const std::string suffix = " (" + std::string(pattern) + ")";
  benchmark::run("zlib", "raw inflate: init/end + allocation timed" + suffix,
                 "MiB/s", mib_per_iteration, options,
                 [&] { inflate_once(raw, decoded, -MAX_WBITS); });
  benchmark::run("zlib", "zlib inflate: init/end + allocation timed" + suffix,
                 "MiB/s", mib_per_iteration, options,
                 [&] { inflate_once(wrapped, decoded, MAX_WBITS); });
  benchmark::run("zlib", "gzip inflate: init/end + allocation timed" + suffix,
                 "MiB/s", mib_per_iteration, options,
                 [&] { inflate_once(gzip, decoded, kGzipWindowBits); });
  benchmark::run("zlib", "uncompress: allocation/init/end timed" + suffix,
                 "MiB/s", mib_per_iteration, options,
                 [&] { uncompress_once(wrapped, decoded); });
}

auto run_checksum_cases(const benchmark::Options &options) -> void {
  const auto input = benchmark::make_bytes(options.size, "random");
  const double mib_per_iteration =
      static_cast<double>(input.size()) / kBytesPerMebibyte;
  constexpr std::uint32_t crc_seed = UINT32_C(0x13579bdf);
  const auto crc_full = static_cast<std::uint32_t>(
      crc32(crc_seed, input.data(), static_cast<uInt>(input.size())));
  const auto crc_incremental = crc32_chunks(crc_seed, input);
  benchmark::require(crc_full == crc_incremental,
                     "seeded incremental CRC-32 validation failed");
  benchmark::require(crc_full ==
                         libdeflate_crc32(crc_seed, input.data(), input.size()),
                     "zlib and libdeflate CRC-32 disagree");
  benchmark::run("zlib", "CRC-32: seeded one-shot", "MiB/s", mib_per_iteration,
                 options, [&] {
                   benchmark::consume(crc32(crc_seed, input.data(),
                                            static_cast<uInt>(input.size())));
                 });
  benchmark::run("zlib", "CRC-32: seeded 4093-byte incremental", "MiB/s",
                 mib_per_iteration, options,
                 [&] { benchmark::consume(crc32_chunks(crc_seed, input)); });

  constexpr std::uint32_t adler_seed = UINT32_C(0x12345678);
  const auto adler_full =
      adler32_reference(adler_seed, std::span<const unsigned char>(input));
  const auto adler_incremental = adler32_chunks(adler_seed, input);
  benchmark::require(adler_full == adler_incremental,
                     "seeded incremental Adler-32 validation failed");
  benchmark::require(
      adler32_reference(1, std::span<const unsigned char>(input)) ==
          adler32_chunks(1, input),
      "Adler-32 default-seed validation failed");
}

auto run_gzip_file_case(const benchmark::Options &options,
                        const Compressor &compressor) -> void {
  const auto input = benchmark::make_bytes(options.size, "dna");
  const double mib_per_iteration =
      static_cast<double>(input.size()) / kBytesPerMebibyte;
  const auto middle = input.size() / 2;
  const std::span<const unsigned char> input_span(input);
  const Bytes first(input_span.first(middle).begin(),
                    input_span.first(middle).end());
  const Bytes second(input_span.subspan(middle).begin(),
                     input_span.subspan(middle).end());
  const auto first_member = gzip_compress(first, compressor.get());
  const auto second_member = gzip_compress(second, compressor.get());
  Bytes members;
  members.reserve(first_member.size() + second_member.size());
  members.insert(members.end(), first_member.begin(), first_member.end());
  members.insert(members.end(), second_member.begin(), second_member.end());

  TemporaryFile file;
  file.write(members);
  Bytes decoded(input.size());
  read_gzip_file(file.path(), decoded);
  benchmark::require(decoded == input,
                     "concatenated gzip file decoded bytes incorrectly");
  benchmark::run("zlib",
                 "gzip file read: 2 concatenated members "
                 "(open/read/close timed; cached I/O likely)",
                 "MiB/s", mib_per_iteration, options,
                 [&] { read_gzip_file(file.path(), decoded); });
}

auto run_all(const benchmark::Options &options) -> void {
  const Compressor compressor;
  for (const char *pattern : {"dna", "qualities", "random"}) {
    run_pattern(options, pattern, compressor);
  }
  run_checksum_cases(options);
  run_gzip_file_case(options, compressor);
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "zlib", run_all);
}

} // namespace vendor_zlib

namespace vendor_pthash {

namespace {

class TemporaryDirectory {
public:
  TemporaryDirectory() {
    const auto parent = std::filesystem::temp_directory_path();
    std::random_device random;
    constexpr unsigned kDirectoryAttempts = 128;
    for (unsigned attempt = 0; attempt != kDirectoryAttempts; ++attempt) {
      const auto name =
          std::string("spring-pthash-bench-") +
          std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()) +
          "-" + std::to_string(random()) + "-" + std::to_string(attempt);
      auto candidate = parent / name;
      std::error_code error;
      if (std::filesystem::create_directory(candidate, error)) {
        path_ = std::move(candidate);
        return;
      }
      if (error) {
        throw std::filesystem::filesystem_error(
            "cannot create pthash benchmark directory", candidate, error);
      }
    }
    throw std::runtime_error(
        "cannot choose a unique pthash benchmark directory");
  }

  TemporaryDirectory(const TemporaryDirectory &) = delete;
  auto operator=(const TemporaryDirectory &) -> TemporaryDirectory & = delete;
  TemporaryDirectory(TemporaryDirectory &&) = delete;
  auto operator=(TemporaryDirectory &&) -> TemporaryDirectory & = delete;

  ~TemporaryDirectory() noexcept {
    try {
      if (!path_.empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
      }
    } catch (...) {
      // Best-effort diagnostic from noexcept cleanup.
      static_cast<void>(
          std::fputs("could not remove temporary pthash directory\n", stderr));
    }
  }

  [[nodiscard]] auto path() const -> const std::filesystem::path & {
    return path_;
  }

private:
  std::filesystem::path path_;
};

// The retained internal builder reports seed retries to stdout.
class RedirectBuilderOutput {
public:
  RedirectBuilderOutput() : previous_(std::cout.rdbuf(std::cerr.rdbuf())) {}
  RedirectBuilderOutput(const RedirectBuilderOutput &) = delete;
  auto operator=(const RedirectBuilderOutput &)
      -> RedirectBuilderOutput & = delete;
  RedirectBuilderOutput(RedirectBuilderOutput &&) = delete;
  auto operator=(RedirectBuilderOutput &&) -> RedirectBuilderOutput & = delete;

  ~RedirectBuilderOutput() noexcept {
    try {
      std::cout.rdbuf(previous_);
    } catch (...) {
      static_cast<void>(
          std::fputs("could not restore pthash builder output\n", stderr));
    }
  }

private:
  std::streambuf *previous_;
};

auto validate(const pthash::single_phf &phf,
              const std::vector<std::uint64_t> &keys) -> void {
  benchmark::require(phf.table_size() >= keys.size(),
                     "invalid pthash table size");
  std::vector<bool> occupied(phf.table_size(), false);
  for (const auto key : keys) {
    const auto slot = phf(key);
    benchmark::require(slot < phf.table_size(), "pthash lookup out of range");
    benchmark::require(!occupied.at(slot), "pthash lookup collision");
    benchmark::require(phf(key) == slot, "inconsistent pthash lookup");
    occupied.at(slot) = true;
  }
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  constexpr std::size_t kMinKeyCount = 1024;
  constexpr std::uint64_t kBitmapWordBits =
      std::numeric_limits<std::uint64_t>::digits;
  constexpr std::uint64_t kMinScratchBytes = 4096;
  constexpr std::uint64_t kMinMappingRamBytes = std::uint64_t{256} * 1024U;
  const std::size_t count =
      std::max<std::size_t>(kMinKeyCount, options.size / sizeof(std::uint64_t));
  std::vector<std::uint64_t> keys(count);
  std::uint64_t state = UINT64_C(0x535052494e473200);
  std::ranges::generate(keys,
                        [&state] { return benchmark::random_u64(state); });
  auto sorted_keys = keys;
  std::ranges::sort(sorted_keys);
  benchmark::require(std::ranges::adjacent_find(sorted_keys) ==
                         sorted_keys.end(),
                     "benchmark keys are not unique");
  sorted_keys.clear();
  sorted_keys.shrink_to_fit();

  const auto table_size = static_cast<std::uint64_t>(
      static_cast<double>(count) / pthash::constants::load_factor);
  const auto bitmap_bytes =
      sizeof(std::uint64_t) *
      ((table_size + kBitmapWordBits - 1) / kBitmapWordBits);
  const auto minimum_ram = bitmap_bytes +
                           (pthash::search_cache_size * sizeof(std::uint64_t)) +
                           kMinScratchBytes;
  pthash::build_configuration config;
  // Four mapping runs at the default size, while keeping small inputs
  // practical.
  config.ram = std::max<std::uint64_t>({
      kMinMappingRamBytes,
      count * sizeof(pthash::bucket_payload_pair) / 4U,
      minimum_ram,
  });
  const TemporaryDirectory directory;
  config.tmp_dir = directory.path().string();

  pthash::single_phf internal;
  pthash::single_phf external;
  const auto build_internal = [&] {
    pthash::single_phf next;
    {
      const RedirectBuilderOutput redirect;
      next.build_in_internal_memory(keys.begin(), keys.size());
    }
    internal = std::move(next);
    benchmark::consume(internal.table_size());
  };
  const auto build_external = [&] {
    pthash::single_phf next;
    next.build_in_external_memory(keys.begin(), keys.size(), config);
    external = std::move(next);
    benchmark::consume(external.table_size());
  };

  // The key sequence is deterministic; each construction chooses its own seed.
  build_internal();
  build_external();
  validate(internal, keys);
  validate(external, keys);

  const auto work = static_cast<double>(count);
  benchmark::run("pthash", "build_internal", "keys/s", work, options,
                 build_internal);
  validate(internal, keys);
  benchmark::run("pthash", "build_external", "keys/s", work, options,
                 build_external);
  validate(external, keys);

  auto lookup = [&](const pthash::single_phf &phf) {
    const std::uint64_t checksum = std::accumulate(
        keys.begin(), keys.end(), std::uint64_t{0},
        [&](std::uint64_t sum, const auto key) { return sum + phf(key); });
    benchmark::consume(checksum);
  };
  benchmark::run("pthash", "lookup_internal", "keys/s", work, options,
                 [&] { lookup(internal); });
  benchmark::run("pthash", "lookup_external", "keys/s", work, options,
                 [&] { lookup(external); });
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "pthash", run_benchmarks);
}

} // namespace vendor_pthash

namespace vendor_bits {

namespace {

constexpr double kPerMillion = 1'000'000.0;
constexpr std::size_t kMaxRandomQueries = 1U << 20U;
constexpr std::array<std::uint64_t, 8> kWidths = {4, 8, 11, 12, 13, 16, 24, 32};
constexpr std::array<std::uint64_t, 4> kBoundaryPositions = {
    0,
    1,
    essentials::word_bits - 2,
    essentials::word_bits - 1,
};
constexpr std::uint64_t kBitCountBeyondWord = essentials::word_bits + 1;
constexpr std::uint64_t kBitsPerByte =
    std::numeric_limits<std::uint8_t>::digits;

struct ValueOptions {
  std::size_t count;
  std::uint64_t width;
};

struct IndexOptions {
  std::size_t count;
  std::size_t dataset_size;
  std::uint64_t seed;
};

auto make_values(ValueOptions options) -> std::vector<std::uint64_t> {
  const std::uint64_t mask =
      (static_cast<std::uint64_t>(1) << options.width) - 1;
  std::vector<std::uint64_t> values(options.count);
  std::uint64_t state = UINT64_C(0x4249545342454e43);
  std::ranges::generate(
      values, [&state, mask] { return benchmark::random_u64(state) & mask; });
  // Ensure compact_vector::build infers the requested fixed width.
  values.back() = mask;
  return values;
}

auto make_random_indices(IndexOptions options) -> std::vector<std::size_t> {
  std::vector<std::size_t> indices(options.count);
  std::ranges::generate(indices, [&options] {
    return static_cast<std::size_t>(benchmark::random_u64(options.seed) %
                                    options.dataset_size);
  });
  return indices;
}

auto validate_bit_boundaries(std::uint64_t bit_count) -> void {
  std::vector<std::uint64_t> positions(kBoundaryPositions.begin(),
                                       kBoundaryPositions.end());
  positions.push_back(essentials::word_bits);
  positions.push_back(kBitCountBeyondWord);
  positions.push_back(bit_count - 2);
  positions.push_back(bit_count - 1);
  std::ranges::sort(positions);
  const auto unique_tail = std::ranges::unique(positions);
  positions.erase(unique_tail.begin(), unique_tail.end());

  bits::bit_vector::builder builder(bit_count);
  for (const auto position : positions) {
    benchmark::require(builder.get(position) == 0,
                       "bit builder was not zero-initialized");
  }
  for (const auto position : positions) {
    builder.set(position);
  }
  for (const auto position : positions) {
    benchmark::require(builder.get(position) == 1,
                       "bit builder boundary set/get failed");
  }
}

auto run_bits(const benchmark::Options &options) -> void {
  // --size is bytes: the bit-vector dataset has size * 8 addressable bits.
  const auto bit_count =
      static_cast<std::uint64_t>(options.size) * kBitsPerByte;
  validate_bit_boundaries(bit_count);

  benchmark::run("bits", "builder.zero_initialize", "Mbits/s",
                 static_cast<double>(bit_count) / kPerMillion, options,
                 [bit_count] {
                   const bits::bit_vector::builder builder(bit_count);
                   benchmark::consume(builder.get(bit_count - 1));
                 });

  const auto set_count = (bit_count + 3) / 4;
  benchmark::run(
      "bits", "builder.set_every_fourth", "Mvalues/s",
      static_cast<double>(set_count) / kPerMillion, options, [bit_count] {
        bits::bit_vector::builder builder(bit_count);
        for (std::uint64_t position = 0; position < bit_count; position += 4) {
          builder.set(position);
        }
        benchmark::consume(builder.get(bit_count - 4));
      });

  bits::bit_vector::builder bit_data(bit_count);
  for (std::uint64_t position = 0; position < bit_count; position += 4) {
    bit_data.set(position);
  }
  const auto bit_query_count = std::min<std::size_t>(
      static_cast<std::size_t>(bit_count), kMaxRandomQueries);
  const auto random_bit_indices = make_random_indices({
      .count = bit_query_count,
      .dataset_size = static_cast<std::size_t>(bit_count),
      .seed = UINT64_C(0x4249545341434345),
  });
  benchmark::run("bits", "builder.get_contiguous", "Mvalues/s",
                 static_cast<double>(bit_count) / kPerMillion, options,
                 [&bit_data, bit_count] {
                   std::uint64_t checksum = 0;
                   for (std::uint64_t position = 0; position < bit_count;
                        ++position) {
                     checksum += bit_data.get(position);
                   }
                   benchmark::consume(checksum);
                 });
  benchmark::run("bits", "builder.get_pseudorandom_bounded", "Mvalues/s",
                 static_cast<double>(bit_query_count) / kPerMillion, options,
                 [&bit_data, &random_bit_indices] {
                   const std::uint64_t checksum = std::accumulate(
                       random_bit_indices.begin(), random_bit_indices.end(),
                       std::uint64_t{0}, [&](std::uint64_t sum, auto index) {
                         return sum + bit_data.get(index);
                       });
                   benchmark::consume(checksum);
                 });

  // A raw uint64_t input dataset uses approximately --size bytes. The
  // compact payload is smaller and varies with the encoded width.
  const auto value_count = options.size / sizeof(std::uint64_t);
  const auto compact_query_count =
      std::min<std::size_t>(value_count, kMaxRandomQueries);
  for (const auto width : kWidths) {
    const auto values = make_values({.count = value_count, .width = width});
    bits::compact_vector packed;
    packed.build(values.begin(), values.size());
    for (std::size_t index = 0; index < value_count; ++index) {
      benchmark::require(packed.access(index) == values.at(index),
                         "compact_vector packed value mismatch");
    }

    const auto width_label = std::to_string(width);
    const auto build_name = "compact.build.width_" + width_label;
    benchmark::run("bits", build_name, "Mvalues/s",
                   static_cast<double>(value_count) / kPerMillion, options,
                   [&values] {
                     bits::compact_vector result;
                     result.build(values.begin(), values.size());
                     benchmark::consume(result.access(values.size() - 1));
                   });

    const auto contiguous_name =
        "compact.access_contiguous.width_" + width_label;
    benchmark::run("bits", contiguous_name, "Mvalues/s",
                   static_cast<double>(value_count) / kPerMillion, options,
                   [&packed, value_count] {
                     std::uint64_t checksum = 0;
                     for (std::size_t index = 0; index < value_count; ++index) {
                       checksum += packed.access(index);
                     }
                     benchmark::consume(checksum);
                   });

    const auto random_indices = make_random_indices({
        .count = compact_query_count,
        .dataset_size = value_count,
        .seed = UINT64_C(0x5041434b45440000) + width,
    });
    const auto random_name =
        "compact.access_pseudorandom_bounded.width_" + width_label;
    benchmark::run("bits", random_name, "Mvalues/s",
                   static_cast<double>(compact_query_count) / kPerMillion,
                   options, [&packed, &random_indices] {
                     const std::uint64_t checksum = std::accumulate(
                         random_indices.begin(), random_indices.end(),
                         std::uint64_t{0}, [&](std::uint64_t sum, auto index) {
                           return sum + packed.access(index);
                         });
                     benchmark::consume(checksum);
                   });
  }
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "bits", run_bits);
}

} // namespace vendor_bits

namespace vendor_xxhash {

namespace {

constexpr std::uint64_t seed = UINT64_C(0x123456789abcdef0);
constexpr unsigned int kWordBitCount = 64U;
constexpr std::size_t kBytesPerWord = 8;
constexpr std::size_t kBitsPerByte = 8;

auto rotate_left(std::uint64_t value, unsigned int amount) -> std::uint64_t {
  return (value << amount) | (value >> (kWordBitCount - amount));
}

// Scalar XXH64 for an eight-byte buffer, interpreting bytes in little-endian
// order as specified by XXH64, independently of the host's byte order.
auto reference_hash(const std::array<unsigned char, kBytesPerWord> &bytes,
                    std::uint64_t hash_seed) -> std::uint64_t {
  constexpr unsigned int kLaneRotation = 31;
  constexpr unsigned int kHashRotation = 27;
  constexpr unsigned int kFirstAvalancheShift = 33;
  constexpr unsigned int kSecondAvalancheShift = 29;
  constexpr unsigned int kFinalAvalancheShift = 32;
  constexpr std::uint64_t p1 = UINT64_C(0x9e3779b185ebca87);
  constexpr std::uint64_t p2 = UINT64_C(0xc2b2ae3d27d4eb4f);
  constexpr std::uint64_t p3 = UINT64_C(0x165667b19e3779f9);
  constexpr std::uint64_t p4 = UINT64_C(0x85ebca77c2b2ae63);
  constexpr std::uint64_t p5 = UINT64_C(0x27d4eb2f165667c5);

  std::uint64_t lane = 0;
  for (std::size_t byte_index = 0; byte_index < bytes.size(); ++byte_index) {
    lane |= static_cast<std::uint64_t>(bytes.at(byte_index))
            << (kBitsPerByte * byte_index);
  }
  lane = rotate_left(lane * p2, kLaneRotation) * p1;
  std::uint64_t hash = (hash_seed + p5 + kBytesPerWord) ^ lane;
  hash = (rotate_left(hash, kHashRotation) * p1) + p4;
  hash ^= hash >> kFirstAvalancheShift;
  hash *= p2;
  hash ^= hash >> kSecondAvalancheShift;
  hash *= p3;
  return hash ^ (hash >> kFinalAvalancheShift);
}

auto validate() -> void {
  constexpr unsigned int kRandomTestCases = 256;
  constexpr std::array<std::uint64_t, 6> values{
      0,
      1,
      UINT64_MAX,
      UINT64_C(0x8000000000000000),
      UINT64_C(0x0123456789abcdef),
      UINT64_C(0xfedcba9876543210),
  };
  constexpr std::array<std::uint64_t, 4> seeds{0, 1, seed, UINT64_MAX};
  const auto check = [](std::uint64_t value, std::uint64_t hash_seed) {
    const auto bytes =
        std::bit_cast<std::array<unsigned char, kBytesPerWord>>(value);
    benchmark::require(
        XXH64_uint64(value, hash_seed) == reference_hash(bytes, hash_seed),
        "XXH64_uint64 differs from scalar byte-buffer reference");
  };
  for (const auto value : values) {
    for (const auto hash_seed : seeds) {
      check(value, hash_seed);
    }
  }
  std::uint64_t state = seed;
  for (unsigned int i = 0; i < kRandomTestCases; ++i) {
    const auto value = benchmark::random_u64(state);
    const auto hash_seed = benchmark::random_u64(state);
    check(value, hash_seed);
  }
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  validate();
  // --size is an input byte budget; a partial uint64_t is not a key.
  const std::size_t key_count = options.size / sizeof(std::uint64_t);
  const double million_keys = static_cast<double>(key_count) / 1e6;
  std::vector<std::uint64_t> sequential(key_count);
  std::vector<std::uint64_t> random(key_count);
  std::uint64_t random_state = seed;
  for (std::size_t i = 0; i < key_count; ++i) {
    sequential.at(i) = static_cast<std::uint64_t>(i);
    random.at(i) = benchmark::random_u64(random_state);
  }

  const auto run_keys = [&](const char *name,
                            const std::vector<std::uint64_t> &keys) {
    benchmark::run("xxhash", name, "Mkeys/s", million_keys, options, [&] {
      std::uint64_t sum0 = 0;
      std::uint64_t sum1 = 0;
      std::uint64_t sum2 = 0;
      std::uint64_t sum3 = 0;
      std::size_t key_index = 0;
      for (; key_index + 4 <= keys.size(); key_index += 4) {
        sum0 += XXH64_uint64(keys.at(key_index), seed);
        sum1 += XXH64_uint64(keys.at(key_index + 1), seed);
        sum2 += XXH64_uint64(keys.at(key_index + 2), seed);
        sum3 += XXH64_uint64(keys.at(key_index + 3), seed);
      }
      for (; key_index < keys.size(); ++key_index) {
        sum0 += XXH64_uint64(keys.at(key_index), seed);
      }
      benchmark::consume(sum0 + sum1 + sum2 + sum3);
    });
  };

  run_keys("sequential_fixed_seed", sequential);
  run_keys("random_fixed_seed", random);

  // This is serial dependency throughput, not raw CPU cycles or ns/hash.
  // Carrying state between batches also prevents precomputing the chain.
  std::uint64_t chain = seed;
  benchmark::run("xxhash", "dependency_chain", "Mhashes/s", million_keys,
                 options, [&] {
                   auto value = chain;
                   for (std::size_t i = 0; i < key_count; ++i) {
                     value = XXH64_uint64(value, seed);
                   }
                   chain = value;
                   benchmark::consume(value);
                 });
}

} // namespace

auto run(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "xxhash", run_benchmarks);
}

} // namespace vendor_xxhash

} // namespace

// The standard main signature requires mutable argv.
// NOLINTNEXTLINE(misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    if (argc < 2) {
      std::cerr << "Usage: vendor-bench LIBRARY [options]\n";
      return 2;
    }
    const auto command_line = std::span(argv, static_cast<std::size_t>(argc));
    const std::string_view library(command_line.subspan(1).front());
    const auto remaining = command_line.subspan(2);
    std::vector<char *> arguments;
    arguments.reserve(command_line.size());
    arguments.push_back(command_line.front());
    arguments.insert(arguments.end(), remaining.begin(), remaining.end());
    const int count = static_cast<int>(arguments.size());
    if (library == "libbsc") {
      return vendor_libbsc::run(count, arguments.data());
    }
    if (library == "libsais") {
      return vendor_libsais::run(count, arguments.data());
    }
    if (library == "libdeflate") {
      return vendor_libdeflate::run(count, arguments.data());
    }
    if (library == "zlib") {
      return vendor_zlib::run(count, arguments.data());
    }
    if (library == "pthash") {
      return vendor_pthash::run(count, arguments.data());
    }
    if (library == "bits") {
      return vendor_bits::run(count, arguments.data());
    }
    if (library == "xxhash") {
      return vendor_xxhash::run(count, arguments.data());
    }
    std::cerr << "Unknown library: " << library << '\n';
    return 2;
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs("vendor-bench: ", stderr));
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(std::fputs("vendor-bench: unknown error\n", stderr));
    return 1;
  }
}
