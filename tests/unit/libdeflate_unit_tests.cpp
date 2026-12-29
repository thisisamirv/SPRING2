#include "../../vendor/libdeflate.h"
#include "../support/doctest/doctest.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <thread>
#include <vector>

namespace {

constexpr std::size_t kInputSize = 8192;
constexpr std::size_t kInputFirstMultiplier = 37;
constexpr std::size_t kInputShift = 3;
constexpr std::size_t kInputSecondMultiplier = 19;
constexpr std::size_t kInputGroupSize = 97;
constexpr std::size_t kInputGroupCount = 7;
constexpr std::size_t kInputThirdMultiplier = 31;
constexpr std::uint32_t kCrcPolynomial = 0xedb88320U;
constexpr std::uint32_t kCrcTestSeed = 0x12345678U;
constexpr std::uint32_t kCrcOffsetMultiplier = 31;
constexpr std::uint32_t kCrcDataMultiplier = 53;
constexpr std::size_t kCrcTestBufferSize = 65544;
constexpr std::size_t kCrcIncrementalSplit = 333;
constexpr std::size_t kCrcLength16383 = 16383;
constexpr std::size_t kCrcLength16384 = 16384;
constexpr std::size_t kCrcLength16385 = 16385;
constexpr std::size_t kCrcLength32767 = 32767;
constexpr std::size_t kCrcLength32768 = 32768;
constexpr std::size_t kCrcLength32769 = 32769;
constexpr std::size_t kCrcLength65537 = 65537;
constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
constexpr std::uint8_t kOutputSentinel = 0xa5;
constexpr unsigned kThreadCount = 12;
constexpr unsigned kCrcIterations = 200;
constexpr std::uint32_t kCrcThreadSeedMultiplier = 101;
constexpr std::size_t kMax16BitInput = UINT16_MAX;
constexpr std::size_t kBoundAt65535Input = 65623;
constexpr unsigned kBitsPerByte = std::numeric_limits<std::uint8_t>::digits;
constexpr std::size_t kSmallOutputBytes = 32;
constexpr std::size_t kEmptyGzipBytes = 23;
constexpr std::size_t kCrcAlignmentOffsets = 8;
constexpr std::size_t kOutputExtraBytes = 1024;
constexpr int kHighestTestedCompressionLevel = 9;

auto make_libdeflate_test_input(std::size_t size = kInputSize)
    -> std::vector<std::uint8_t> {
  std::vector<std::uint8_t> input(size);
  for (std::size_t i = 0; i < input.size(); ++i) {
    input.at(i) = static_cast<std::uint8_t>(
        ((i * kInputFirstMultiplier) +
         ((i >> kInputShift) * kInputSecondMultiplier) +
         (((i / kInputGroupSize) % kInputGroupCount) * kInputThirdMultiplier)) &
        static_cast<unsigned>(std::numeric_limits<std::uint8_t>::max()));
  }
  return input;
}

auto reference_crc32(std::uint32_t crc, std::span<const std::uint8_t> data)
    -> std::uint32_t {
  crc = ~crc;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (unsigned bit = 0; bit < kBitsPerByte; ++bit) {
      crc = (crc >> 1U) ^ (kCrcPolynomial & (0U - (crc & 1U)));
    }
  }
  return ~crc;
}

#if defined(_WIN64) && defined(__GNUC__) && defined(__x86_64__)
DOCTEST_NOINLINE auto crc32_with_stack_padding(const std::uint8_t *data,
                                               std::size_t length,
                                               std::size_t padding)
    -> std::uint32_t {
  auto *scratch =
      static_cast<volatile unsigned char *>(__builtin_alloca(padding));
  scratch[0] = 0;
  const std::uint32_t crc = libdeflate_crc32(0, data, length);
  return crc + scratch[0];
}
#endif

auto output_hash(std::span<const std::uint8_t> data) -> std::uint64_t {
  return std::accumulate(data.begin(), data.end(), kFnvOffsetBasis,
                         [](std::uint64_t hash, std::uint8_t byte) {
                           return (hash ^ byte) * kFnvPrime;
                         });
}

} // namespace

TEST_CASE("libdeflate gzip compression bounds saturate without overflow") {
  CHECK(libdeflate_gzip_compress_bound(0) == kEmptyGzipBytes);
  CHECK(libdeflate_gzip_compress_bound(kMax16BitInput) == kBoundAt65535Input);
  CHECK(
      libdeflate_gzip_compress_bound(std::numeric_limits<std::size_t>::max()) ==
      std::numeric_limits<std::size_t>::max());
  CHECK(libdeflate_gzip_compress_bound(std::numeric_limits<std::size_t>::max() -
                                       64) ==
        std::numeric_limits<std::size_t>::max());
}

TEST_CASE("libdeflate zero-length compression avoids null pointer arithmetic") {
  auto *compressor = libdeflate_alloc_compressor(1);
  REQUIRE(compressor != nullptr);

  std::array<std::uint8_t, kSmallOutputBytes> output{};
  const std::size_t raw_size = libdeflate_deflate_compress(
      compressor, nullptr, 0, output.data(), output.size());
  REQUIRE(raw_size == 5);
  CHECK(output.at(0) == 1);
  CHECK(output.at(1) == 0);
  CHECK(output.at(2) == 0);
  CHECK(output.at(3) == 0xff);
  CHECK(output.at(4) == 0xff);
  CHECK(libdeflate_deflate_compress(compressor, output.data(), 1, nullptr, 0) ==
        0);
  CHECK(libdeflate_deflate_compress(compressor, nullptr, 0, nullptr, 0) == 0);
  CHECK(libdeflate_gzip_compress(compressor, nullptr, 0, nullptr, 0) == 0);

  const std::size_t gzip_size = libdeflate_gzip_compress(
      compressor, nullptr, 0, output.data(), output.size());
  CHECK(gzip_size == kEmptyGzipBytes);
  libdeflate_free_compressor(compressor);
}

TEST_CASE("libdeflate rejects oversized compression input before reading it") {
  auto *compressor = libdeflate_alloc_compressor(1);
  REQUIRE(compressor != nullptr);

  const std::uint8_t input = 0;
  std::array<std::uint8_t, kSmallOutputBytes> output{};
  output.fill(kOutputSentinel);
  const std::size_t too_large =
      static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) +
      std::size_t{1};
  CHECK(libdeflate_deflate_compress(compressor, &input, too_large,
                                    output.data(), output.size()) == 0);
  CHECK(libdeflate_gzip_compress(compressor, &input, too_large, output.data(),
                                 output.size()) == 0);
  CHECK(output.at(0) == kOutputSentinel);
  libdeflate_free_compressor(compressor);
}

TEST_CASE("libdeflate CRC32 covers seed, alignment, and boundary lengths") {
  std::vector<std::uint8_t> storage(kCrcTestBufferSize);
  for (std::size_t i = 0; i < storage.size(); ++i) {
    storage.at(i) =
        static_cast<std::uint8_t>((i * kCrcDataMultiplier) + (i >> 2U));
  }
  constexpr std::array<std::size_t, 24> lengths = {
      0,
      1,
      2,
      7,
      8,
      9,
      15,
      16,
      31,
      32,
      63,
      64,
      127,
      255,
      256,
      kCrcLength16383,
      kCrcLength16384,
      kCrcLength16385,
      kCrcLength32767,
      kCrcLength32768,
      kCrcLength32769,
      kMax16BitInput,
      kMax16BitInput + 1,
      kCrcLength65537,
  };

  for (std::size_t offset = 0; offset < kCrcAlignmentOffsets; ++offset) {
    for (const std::size_t length : lengths) {
      const auto *data = std::addressof(storage.at(offset));
      const auto seed = static_cast<std::uint32_t>(
          kCrcTestSeed + (offset * kCrcOffsetMultiplier) + length);
      CHECK(libdeflate_crc32(seed, data, length) ==
            reference_crc32(seed, std::span(data, length)));
    }
  }

  const std::uint32_t first =
      libdeflate_crc32(0, storage.data(), kCrcIncrementalSplit);
  CHECK(libdeflate_crc32(first,
                         std::addressof(storage.at(kCrcIncrementalSplit)),
                         storage.size() - kCrcIncrementalSplit) ==
        reference_crc32(0, std::span<const std::uint8_t>(storage)));
}

#if defined(_WIN64) && defined(__GNUC__) && defined(__x86_64__)
TEST_CASE("libdeflate CRC32 handles both Windows x64 stack alignments") {
  std::vector<std::uint8_t> storage(140000);
  for (std::size_t i = 0; i < storage.size(); ++i) {
    storage.at(i) = static_cast<std::uint8_t>(i * kCrcDataMultiplier);
  }
  const auto expected = reference_crc32(0, storage);
  CHECK(crc32_with_stack_padding(storage.data(), storage.size(), 1) ==
        expected);
  CHECK(crc32_with_stack_padding(storage.data(), storage.size(), 17) ==
        expected);
}
#endif

TEST_CASE("libdeflate CRC32 is safe under concurrent cold dispatch") {
  const auto input = make_libdeflate_test_input();
  const std::uint32_t expected =
      reference_crc32(0, std::span<const std::uint8_t>(input));
  std::atomic<bool> valid{true};
  std::vector<std::thread> threads;
  threads.reserve(kThreadCount);
  for (unsigned i = 0; i < kThreadCount; ++i) {
    threads.emplace_back([&, i] {
      for (unsigned iteration = 0; iteration < kCrcIterations; ++iteration) {
        const std::size_t offset = i & 7U;
        const auto *data = std::addressof(input.at(offset));
        const std::size_t length = input.size() - offset;
        const std::uint32_t seed = (i * kCrcThreadSeedMultiplier) + iteration;
        const std::uint32_t actual = libdeflate_crc32(seed, data, length);
        if (actual != reference_crc32(seed, std::span(data, length)) ||
            (i == 0 && iteration == 0 && actual != expected)) {
          valid.store(false, std::memory_order_relaxed);
        }
      }
    });
  }
  for (auto &thread : threads) {
    thread.join();
  }
  CHECK(valid.load(std::memory_order_relaxed));
}

TEST_CASE(
    "libdeflate output remains byte-identical across levels 1 through 9") {
  constexpr std::array<std::uint64_t, 9> raw_hashes = {
      0xf552d3daa7716b0aULL, 0x2aeb104ce84e4cf0ULL, 0x61e34c8ff640408aULL,
      0x0a88022471a237e8ULL, 0x38bdc7bc1b9034f0ULL, 0xc3544fa6f227298eULL,
      0xc3544fa6f227298eULL, 0x19935235c25c311fULL, 0x19935235c25c311fULL,
  };
  constexpr std::array<std::uint64_t, 9> gzip_hashes = {
      0xcef050dad4b12cd7ULL, 0x00bb28537de6cc53ULL, 0x5ecab4b6983fd9a1ULL,
      0x12c188e1f9913fdbULL, 0x3ee7df450f31ebedULL, 0x37222fb1aae0d277ULL,
      0x37222fb1aae0d277ULL, 0x1edeb536a0af16faULL, 0x1edeb536a0af16faULL,
  };
  const auto input = make_libdeflate_test_input();
  std::vector<std::uint8_t> output((input.size() * 2) + kOutputExtraBytes);

  for (int level = 1; level <= kHighestTestedCompressionLevel; ++level) {
    auto *compressor = libdeflate_alloc_compressor(level);
    REQUIRE(compressor != nullptr);
    const std::size_t raw_size = libdeflate_deflate_compress(
        compressor, input.data(), input.size(), output.data(), output.size());
    REQUIRE(raw_size > 0);
    CHECK(output_hash(std::span<const std::uint8_t>(output.data(), raw_size)) ==
          raw_hashes.at(static_cast<std::size_t>(level - 1)));

    const std::size_t gzip_size = libdeflate_gzip_compress(
        compressor, input.data(), input.size(), output.data(), output.size());
    REQUIRE(gzip_size > 0);
    CHECK(
        output_hash(std::span<const std::uint8_t>(output.data(), gzip_size)) ==
        gzip_hashes.at(static_cast<std::size_t>(level - 1)));
    libdeflate_free_compressor(compressor);
  }
}

TEST_CASE("libdeflate preserves matchfinder output across sliding windows") {
  constexpr std::size_t kMultiWindowInputSize = 131199;
  constexpr std::array<int, 2> levels = {1, 6};
  constexpr std::array<std::uint64_t, 2> raw_hashes = {
      0x64c7c704f44b3d37ULL,
      0x3d6acbcfabb63909ULL,
  };
  constexpr std::array<std::uint64_t, 2> gzip_hashes = {
      0xc8cb63d89db35c2aULL,
      0x7d3f0b3597eb2a5aULL,
  };
  const auto input = make_libdeflate_test_input(kMultiWindowInputSize);
  std::vector<std::uint8_t> output((input.size() * 2) + kOutputExtraBytes);

  for (std::size_t i = 0; i < levels.size(); ++i) {
    auto *compressor = libdeflate_alloc_compressor(levels.at(i));
    REQUIRE(compressor != nullptr);
    const std::size_t raw_size = libdeflate_deflate_compress(
        compressor, input.data(), input.size(), output.data(), output.size());
    REQUIRE(raw_size > 0);
    CHECK(output_hash(std::span<const std::uint8_t>(output.data(), raw_size)) ==
          raw_hashes.at(i));

    const std::size_t gzip_size = libdeflate_gzip_compress(
        compressor, input.data(), input.size(), output.data(), output.size());
    REQUIRE(gzip_size > 0);
    CHECK(output_hash(std::span<const std::uint8_t>(
              output.data(), gzip_size)) == gzip_hashes.at(i));
    libdeflate_free_compressor(compressor);
  }
}
