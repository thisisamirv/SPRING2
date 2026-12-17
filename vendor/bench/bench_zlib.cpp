#include "benchmark.hpp"

#include <libdeflate.h>
#include <zlib.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using Bytes = std::vector<unsigned char>;

std::uint32_t adler32_reference(std::uint32_t adler, const unsigned char *data,
                                std::size_t size) {
  constexpr std::uint32_t modulus = 65521;
  std::uint32_t a = adler & 0xffffU;
  std::uint32_t b = adler >> 16U;
  while (size != 0) {
    const auto block = std::min<std::size_t>(size, 5552);
    size -= block;
    for (std::size_t i = 0; i < block; ++i) {
      a += data[i];
      b += a;
    }
    a %= modulus;
    b %= modulus;
    data += block;
  }
  return (b << 16U) | a;
}

std::uint32_t adler32_chunks(std::uint32_t seed, const Bytes &input) {
  auto checksum = seed;
  constexpr std::size_t chunk_size = 4093;
  for (std::size_t offset = 0; offset < input.size();) {
    const auto count = std::min(chunk_size, input.size() - offset);
    checksum = adler32_reference(checksum, input.data() + offset, count);
    offset += count;
  }
  return checksum;
}

std::uint32_t crc32_chunks(std::uint32_t seed, const Bytes &input) {
  auto checksum = static_cast<uLong>(seed);
  constexpr std::size_t chunk_size = 4093;
  for (std::size_t offset = 0; offset < input.size();) {
    const auto count = std::min(chunk_size, input.size() - offset);
    checksum = crc32(checksum, input.data() + offset, static_cast<uInt>(count));
    offset += count;
  }
  return static_cast<std::uint32_t>(checksum);
}

Bytes raw_deflate(const Bytes &input, libdeflate_compressor *compressor) {
  Bytes output(libdeflate_gzip_compress_bound(input.size()));
  const auto size = libdeflate_deflate_compress(
      compressor, input.data(), input.size(), output.data(), output.size());
  benchmark::require(size != 0, "libdeflate raw fixture compression failed");
  output.resize(size);
  return output;
}

Bytes zlib_wrap(const Bytes &input, libdeflate_compressor *compressor) {
  auto deflate = raw_deflate(input, compressor);
  constexpr unsigned char cmf = 0x78; // DEFLATE, 32 KiB window.
  unsigned char flg = 0x01; // Fastest check bits; no preset dictionary.
  while (((static_cast<unsigned>(cmf) << 8U) | flg) % 31U != 0) {
    ++flg;
  }
  Bytes output(deflate.size() + 6);
  output[0] = cmf;
  output[1] = flg;
  std::copy(deflate.begin(), deflate.end(), output.begin() + 2);
  const auto adler = adler32_reference(1, input.data(), input.size());
  const auto trailer = output.size() - 4;
  output[trailer] = static_cast<unsigned char>(adler >> 24U);
  output[trailer + 1] = static_cast<unsigned char>(adler >> 16U);
  output[trailer + 2] = static_cast<unsigned char>(adler >> 8U);
  output[trailer + 3] = static_cast<unsigned char>(adler);
  return output;
}

Bytes gzip_compress(const Bytes &input, libdeflate_compressor *compressor) {
  Bytes output(libdeflate_gzip_compress_bound(input.size()));
  const auto size = libdeflate_gzip_compress(
      compressor, input.data(), input.size(), output.data(), output.size());
  benchmark::require(size != 0, "libdeflate gzip fixture compression failed");
  output.resize(size);
  return output;
}

class Compressor {
public:
  Compressor() : value_(libdeflate_alloc_compressor(6)) {
    benchmark::require(value_ != nullptr,
                       "could not allocate fixture compressor");
  }
  ~Compressor() { libdeflate_free_compressor(value_); }
  Compressor(const Compressor &) = delete;
  Compressor &operator=(const Compressor &) = delete;
  libdeflate_compressor *get() const { return value_; }

private:
  libdeflate_compressor *value_;
};

void inflate_once(Bytes &compressed, Bytes &output, int window_bits) {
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
  benchmark::consume(output.front() ^ output.back() ^
                     static_cast<std::uint64_t>(total_out));
}

void uncompress_once(const Bytes &compressed, Bytes &output) {
  uLongf output_size = static_cast<uLongf>(output.size());
  const auto result = uncompress(output.data(), &output_size, compressed.data(),
                                 static_cast<uLong>(compressed.size()));
  benchmark::require(result == Z_OK && output_size == output.size(),
                     "uncompress failed");
  benchmark::consume(output.front() ^ output.back() ^
                     static_cast<std::uint64_t>(output_size));
}

void validate_decode(Bytes &compressed, const Bytes &expected, int window_bits,
                     const char *description) {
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
    state ^= reinterpret_cast<std::uintptr_t>(this);
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
      const auto nonce = benchmark::random_u64(state);
      path_ = directory / ("spring-zlib-bench-" + std::to_string(nonce) + "-" +
                           std::to_string(attempt) + ".gz");
#if defined(_WIN32)
      const int descriptor = _open(path_.string().c_str(),
                                   _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                                   _S_IREAD | _S_IWRITE);
#else
      const int descriptor =
          ::open(path_.c_str(), O_CREAT | O_EXCL | O_WRONLY, S_IRUSR | S_IWUSR);
#endif
      if (descriptor >= 0) {
#if defined(_WIN32)
        file_ = _fdopen(descriptor, "wb");
#else
        file_ = ::fdopen(descriptor, "wb");
#endif
        if (file_ == nullptr) {
#if defined(_WIN32)
          _close(descriptor);
#else
          ::close(descriptor);
#endif
          std::error_code ignored;
          std::filesystem::remove(path_, ignored);
          throw std::runtime_error("could not open temporary gzip fixture");
        }
        return;
      }
      if (errno != EEXIST) {
        throw std::runtime_error("could not create temporary gzip fixture");
      }
    }
    throw std::runtime_error("could not reserve a unique temporary filename");
  }

  ~TemporaryFile() {
    if (file_ != nullptr) {
      std::fclose(file_);
    }
    std::error_code ignored;
    std::filesystem::remove(path_, ignored);
  }
  TemporaryFile(const TemporaryFile &) = delete;
  TemporaryFile &operator=(const TemporaryFile &) = delete;

  void write(const Bytes &bytes) {
    benchmark::require(file_ != nullptr, "temporary fixture is not writable");
    std::size_t written = 0;
    while (written < bytes.size()) {
      const auto count =
          std::fwrite(bytes.data() + written, 1, bytes.size() - written, file_);
      benchmark::require(count != 0, "could not write temporary gzip fixture");
      written += count;
    }
    const int close_result = std::fclose(file_);
    file_ = nullptr;
    benchmark::require(close_result == 0,
                       "could not close temporary gzip fixture");
  }

  const std::filesystem::path &path() const { return path_; }

private:
  std::filesystem::path path_;
  std::FILE *file_ = nullptr;
};

class GzipReader {
public:
  explicit GzipReader(const char *path) : file_(gzopen(path, "rb")) {
    benchmark::require(file_ != nullptr, "gzopen failed");
  }
  ~GzipReader() {
    if (file_ != nullptr) {
      gzclose(file_);
    }
  }
  GzipReader(const GzipReader &) = delete;
  GzipReader &operator=(const GzipReader &) = delete;

  std::size_t read_all(Bytes &output) {
    std::size_t total = 0;
    while (total < output.size()) {
      const auto remaining = output.size() - total;
      const auto request = static_cast<unsigned>(std::min<std::size_t>(
          remaining, std::numeric_limits<unsigned>::max()));
      const int count = gzread(file_, output.data() + total, request);
      benchmark::require(count >= 0, "gzread failed before end of file");
      if (count == 0) {
        break;
      }
      total += static_cast<std::size_t>(count);
    }
    unsigned char extra = 0;
    const int trailing = gzread(file_, &extra, 1);
    int error = Z_OK;
    gzerror(file_, &error);
    benchmark::require(trailing == 0 && error == Z_OK,
                       "gzip stream did not end cleanly");
    const int close_result = gzclose(file_);
    file_ = nullptr;
    benchmark::require(close_result == Z_OK, "gzclose failed");
    return total;
  }

private:
  gzFile file_;
};

void read_gzip_file(const std::filesystem::path &path, Bytes &output) {
  GzipReader reader(path.string().c_str());
  const auto total = reader.read_all(output);
  benchmark::require(total == output.size(),
                     "gzip file returned wrong byte count");
  benchmark::consume(output.front() ^ output.back() ^
                     static_cast<std::uint64_t>(total));
}

void run_pattern(const benchmark::Options &options, const char *pattern,
                 Compressor &compressor) {
  const auto input = benchmark::make_bytes(options.size, pattern);
  const double mib_per_iteration =
      static_cast<double>(input.size()) / (1024.0 * 1024.0);
  auto raw = raw_deflate(input, compressor.get());
  auto wrapped = zlib_wrap(input, compressor.get());
  auto gzip = gzip_compress(input, compressor.get());

  validate_decode(raw, input, -MAX_WBITS, "raw DEFLATE");
  validate_decode(wrapped, input, MAX_WBITS, "zlib-wrapped DEFLATE");
  validate_decode(gzip, input, MAX_WBITS + 16, "gzip");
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
                 [&] { inflate_once(gzip, decoded, MAX_WBITS + 16); });
  benchmark::run("zlib", "uncompress: allocation/init/end timed" + suffix,
                 "MiB/s", mib_per_iteration, options,
                 [&] { uncompress_once(wrapped, decoded); });
}

void run_checksum_cases(const benchmark::Options &options) {
  const auto input = benchmark::make_bytes(options.size, "random");
  const double mib_per_iteration =
      static_cast<double>(input.size()) / (1024.0 * 1024.0);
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
      adler32_reference(adler_seed, input.data(), input.size());
  const auto adler_incremental = adler32_chunks(adler_seed, input);
  benchmark::require(adler_full == adler_incremental,
                     "seeded incremental Adler-32 validation failed");
  benchmark::require(adler32_reference(1, input.data(), input.size()) ==
                         adler32_chunks(1, input),
                     "Adler-32 default-seed validation failed");
}

void run_gzip_file_case(const benchmark::Options &options,
                        Compressor &compressor) {
  const auto input = benchmark::make_bytes(options.size, "dna");
  const double mib_per_iteration =
      static_cast<double>(input.size()) / (1024.0 * 1024.0);
  const auto middle = input.size() / 2;
  Bytes first(input.begin(), input.begin() + middle);
  Bytes second(input.begin() + middle, input.end());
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

void run_all(const benchmark::Options &options) {
  Compressor compressor;
  for (const char *pattern : {"dna", "qualities", "random"}) {
    run_pattern(options, pattern, compressor);
  }
  run_checksum_cases(options);
  run_gzip_file_case(options, compressor);
}

} // namespace

int main(int argc, char **argv) {
  return benchmark::run_main(argc, argv, "zlib", run_all);
}
