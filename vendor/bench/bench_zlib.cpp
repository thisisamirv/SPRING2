#include "benchmark.hpp"

#include <libdeflate.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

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

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "zlib", run_all);
}
