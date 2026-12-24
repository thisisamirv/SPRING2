// Merged unit tests. Sources: common_io_hardening_unit_tests.cpp,
// dna_parse_unit_tests.cpp
#include "../../src/common/bgzf.h"
#include "../../src/common/bounded_access.h"
#include "../../src/common/bundle_manifest.h"
#include "../../src/common/hamming_bitset.h"
#include "../../src/common/interrupt_watchdog.h"
#include "../../src/common/io_utils.h"
#include "../../src/common/json_writer.h"
#include "../../src/common/memory_budget.h"
#include "../../src/common/text_format.h"
#include "../../src/common/thread_pool.h"
#include "../../vendor/scripts/bits.hpp"
#include "../../vendor/scripts/libbsc.h"
#include "../../vendor/scripts/libsais.h"
#include "../../vendor/scripts/pthash.hpp"

#include "../support/doctest.h"
#include "dna_utils.h"
#include "parse_utils.h"
#include "progress.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <ios>
#include <latch>
#include <libdeflate.h>
#include <limits>
#include <new>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <zlib.h>

// --- from common_io_hardening_unit_tests.cpp ---

using spring::bgzf_compress_buffer;
using spring::bgzf_eof_block;
using spring::bsc_compress_bytes;
using spring::bsc_decompress_bytes;
using spring::bsc_str_array_compress_bytes;
using spring::build_fasta_layout_block_bytes;
using spring::complement_base;
using spring::compress_id_block_bytes;
using spring::decode_fasta_layout_block_bytes;
using spring::default_parallel_thread_count;
using spring::FastaLineSegments;
using spring::ScopedParallelThreadBudget;
namespace detail = spring::detail;
using spring::extract_gzip_detailed_info;
using spring::fasta_line_segments_are_trivial;
using spring::format_uint_with_commas;
using spring::generate_binary_binning_table;
using spring::generate_illumina_binning_table;
using spring::gzip_compress_string;
using spring::has_suffix;
using spring::is_cli_option_token;
using spring::parallel_for;
using spring::parse_double_or_throw;
using spring::parse_int_or_throw;
using spring::read_bundle_manifest_from_string;
using spring::read_fastq_block;
using spring::reverse_complement;
using spring::safe_bsc_str_array_decompress_bytes;

namespace {

constexpr uInt kCrcSeed = 0x12345678U;
constexpr uint32_t kInitialRandomState = 0x12345678U;
constexpr uint32_t kRandomMultiplier = 1664525U;
constexpr uint32_t kRandomIncrement = 1013904223U;
constexpr std::size_t kGzipPayloadSize = 140000;
constexpr std::size_t kGzipHeaderFieldSize = 9000;
constexpr auto kBinaryTruncateMode = static_cast<std::ios::openmode>(
    static_cast<unsigned int>(std::ios::binary) |
    static_cast<unsigned int>(std::ios::trunc));

auto watchdog_timeout_state() noexcept -> std::atomic<bool> & {
  static std::atomic<bool> timed_out{false};
  return timed_out;
}

void mark_interrupt_watchdog_timeout() noexcept {
  watchdog_timeout_state().store(true, std::memory_order_relaxed);
}

struct pthash_counting_merger {
  template <typename... Args> void add(Args... /*unused*/) {
    calls += static_cast<uint64_t>(sizeof...(Args) == 3);
  }

  uint64_t calls = 0;
};

auto make_test_directory(const char *tag) -> std::filesystem::path {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  // Build with append (not operator+) to avoid a GCC 14 -Warray-bounds false
  // positive on SSO string temporaries under -Werror.
  std::string name = "spring2-common-io-";
  name.append(tag);
  name.push_back('-');
  name.append(std::to_string(tick));
  const auto path = std::filesystem::temp_directory_path() / name;
  std::filesystem::create_directories(path);
  return path;
}

auto flip_low_bit(std::string &value, std::size_t index) -> void {
  const auto byte = static_cast<unsigned char>(value.at(index));
  value.at(index) = static_cast<char>(byte ^ 1U);
}

auto decompress_gzip_member(const std::string &compressed,
                            std::size_t output_size) -> std::string {
  z_stream stream{};
  REQUIRE(inflateInit2(&stream, 31) == Z_OK);
  std::vector<Bytef> compressed_bytes(compressed.size());
  std::memcpy(compressed_bytes.data(), compressed.data(), compressed.size());
  std::vector<Bytef> output_bytes(output_size + 1);
  stream.next_in = compressed_bytes.data();
  stream.avail_in = static_cast<uInt>(compressed_bytes.size());
  stream.next_out = output_bytes.data();
  stream.avail_out = static_cast<uInt>(output_bytes.size());
  const int inflate_result = inflate(&stream, Z_FINISH);
  const uInt remaining_input = stream.avail_in;
  const auto total_output = static_cast<std::size_t>(stream.total_out);
  const int end_result = inflateEnd(&stream);
  CHECK(inflate_result == Z_STREAM_END);
  CHECK(remaining_input == 0);
  CHECK(end_result == Z_OK);
  return {output_bytes.begin(),
          output_bytes.begin() + static_cast<std::ptrdiff_t>(total_output)};
}

auto check_bgzf_round_trip(const std::string &input, int level) -> void {
  const auto blocks = bgzf_compress_buffer(input, level);
  REQUIRE(blocks.size() > 1);
  std::string decoded;
  for (const auto &block : blocks) {
    CHECK(block.size() <= 65536);
    decoded += decompress_gzip_member(block, input.size());
  }
  CHECK(decoded == input);
}

auto read_gzip_until_end(gzFile file, std::array<char, 64> &buffer) -> int {
  int count = 0;
  while (true) {
    count = gzread(file, buffer.data(), static_cast<unsigned>(buffer.size()));
    if (count <= 0) {
      return count;
    }
  }
}

auto check_libsais_round_trip(int32_t length, bool repetitive) -> void {
  constexpr int32_t kSampleRate = 128;
  const auto size = static_cast<std::size_t>(length > 0 ? length : 1);
  std::vector<uint8_t> input(size);
  uint32_t state = kInitialRandomState;
  for (int32_t i = 0; i < length; ++i) {
    state = (state * kRandomMultiplier) + kRandomIncrement;
    const auto byte = static_cast<uint8_t>(
        repetitive ? static_cast<uint32_t>(i % 5) : state >> 24U);
    input.at(static_cast<std::size_t>(i)) = byte;
  }

  std::vector<int32_t> workspace(size + 1);
  std::vector<uint8_t> transformed(size);
  const int32_t index =
      libsais_bwt(input.data(), transformed.data(), workspace.data(), length);
  REQUIRE(index >= 0);

  auto sampled = input;
  const auto sample_count = static_cast<std::size_t>(
      length > 0 ? ((length - 1) / kSampleRate) + 1 : 1);
  std::vector<int32_t> samples(sample_count);
  REQUIRE(libsais_bwt_aux(sampled.data(), sampled.data(), workspace.data(),
                          length, kSampleRate, samples.data()) == 0);
  CHECK(sampled == transformed);
  CHECK(samples.front() == index);

  REQUIRE(libsais_unbwt(transformed.data(), transformed.data(),
                        workspace.data(), length, index) == 0);
  CHECK(transformed == input);
  REQUIRE(libsais_unbwt_aux(sampled.data(), sampled.data(), workspace.data(),
                            length, kSampleRate, samples.data()) == 0);
  CHECK(sampled == input);
}

} // namespace

TEST_CASE("zlib CRC handles null and unaligned buffers") {
  alignas(8) const std::array<Bytef, 10> data{
      0, '1', '2', '3', '4', '5', '6', '7', '8', '9',
  };
  CHECK(crc32(123, nullptr, 0) == 0);
  for (uInt length = 0; length <= 9; ++length) {
    const auto unaligned = std::span(data).subspan(1);
    CHECK(crc32(kCrcSeed, unaligned.data(), length) ==
          libdeflate_crc32(kCrcSeed, unaligned.data(), length));
  }
}

TEST_CASE("strict memory budget accounts C and C++ heap allocations") {
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  REQUIRE(baseline < std::numeric_limits<uint64_t>::max() - 512);
  {
    const spring::ScopedMemoryBudget budget(baseline + 512, 0);
    auto *allocation =
        static_cast<unsigned char *>(spring_memory_budget_calloc(8, 1));
    REQUIRE(allocation != nullptr);
    CHECK(std::all_of(allocation, allocation + 8,
                      [](const unsigned char byte) { return byte == 0; }));
    allocation[0] = 0x5a;

    auto *resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, 32));
    REQUIRE(resized != nullptr);
    CHECK(resized[0] == 0x5a);
    spring_memory_budget_free(resized);

    CHECK(spring_memory_budget_malloc(1024) == nullptr);
    const auto allocate_large = [] {
      void *const large = ::operator new(1024);
      ::operator delete(large);
    };
    CHECK_THROWS_AS(allocate_large(), std::bad_alloc);

    CHECK(libdeflate_alloc_compressor(6) == nullptr);
    z_stream stream{};
    CHECK(inflateInit2_(&stream, MAX_WBITS, ZLIB_VERSION,
                        static_cast<int>(sizeof(z_stream))) == Z_MEM_ERROR);
    std::array<unsigned char, 256> bwt_data{};
    std::array<unsigned char, 512> bwt_output{};
    CHECK(bsc_compress(bwt_data.data(), bwt_output.data(),
                       static_cast<int>(bwt_data.size()), 0,
                       0) == LIBBSC_NOT_ENOUGH_MEMORY);
  }
  CHECK(spring::memory_budget_used_bytes() +
            spring::memory_budget_thread_stack_bytes() ==
        baseline);
  CHECK(spring::estimate_thread_stack_reservation_bytes(1) > 0);
}

TEST_CASE("shrinking a tracked allocation needs no additional budget") {
  auto *allocation =
      static_cast<unsigned char *>(spring_memory_budget_malloc(256));
  REQUIRE(allocation != nullptr);
  allocation[0] = 0x5a;
  const uint64_t limit = spring::memory_budget_used_bytes() +
                         spring::memory_budget_thread_stack_bytes();
  unsigned char *resized = nullptr;
  unsigned char *regrown = nullptr;
  uint64_t used_after = 0;
  {
    const spring::ScopedMemoryBudget budget(limit, 0);
    resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, 16));
    if (resized != nullptr) {
      regrown = static_cast<unsigned char *>(
          spring_memory_budget_realloc(resized, 128));
    }
    used_after = spring::memory_budget_used_bytes();
  }
  REQUIRE(resized == allocation);
  REQUIRE(regrown == allocation);
  CHECK(regrown[0] == 0x5a);
  CHECK(used_after + spring::memory_budget_thread_stack_bytes() == limit);
  spring_memory_budget_free(regrown);
}

TEST_CASE("thread stack reservations persist across memory budgets") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ScopedThreadStackReservation existing;
    REQUIRE(existing.try_reserve(1));
    const uint64_t existing_stacks = spring::memory_budget_thread_stack_bytes();
    const uint64_t limit = spring::memory_budget_used_bytes() + existing_stacks;
    bool extra_admitted = true;
    uint64_t recorded_reserved = 0;
    {
      const spring::ScopedMemoryBudget budget(limit, 0);
      spring::ScopedThreadStackReservation extra;
      extra_admitted = extra.try_reserve(1);
      recorded_reserved = spring::memory_budget_reserved_bytes();
    }
    CHECK_FALSE(extra_admitted);
    CHECK(recorded_reserved == existing_stacks);
    CHECK(existing_stacks > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("thread pool reserves stacks for its lifetime") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ThreadPool pool(1);
    CHECK(spring::memory_budget_thread_stack_bytes() > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("concurrent allocations respect successive memory budgets") {
  constexpr std::size_t kLargeAllocation = 16384;
  constexpr uint64_t kLowHeadroom = 1024;
  std::atomic<bool> started{false};
  std::atomic<unsigned> low_epoch{0};
  std::atomic<unsigned> acknowledged{0};
  std::atomic<bool> exceeded{false};
  std::jthread allocator([&](const std::stop_token stop) {
    while (!started.load(std::memory_order_acquire) && !stop.stop_requested()) {
      std::this_thread::yield();
    }
    while (!stop.stop_requested()) {
      void *const allocation = spring_memory_budget_malloc(kLargeAllocation);
      const unsigned epoch = low_epoch.load(std::memory_order_acquire);
      if (allocation != nullptr && epoch != 0) {
        exceeded.store(true, std::memory_order_relaxed);
      }
      spring_memory_budget_free(allocation);
      if (epoch != 0) {
        acknowledged.store(epoch, std::memory_order_release);
        while (low_epoch.load(std::memory_order_acquire) == epoch &&
               !stop.stop_requested()) {
          std::this_thread::yield();
        }
      }
    }
  });
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  started.store(true, std::memory_order_release);
  unsigned completed = 0;
  for (unsigned epoch = 1; epoch <= 1000; ++epoch) {
    {
      const spring::ScopedMemoryBudget high(baseline + 65536, 0);
    }
    try {
      const spring::ScopedMemoryBudget low(baseline + kLowHeadroom, 0);
      low_epoch.store(epoch, std::memory_order_release);
      while (acknowledged.load(std::memory_order_acquire) != epoch) {
        std::this_thread::yield();
      }
      low_epoch.store(0, std::memory_order_release);
      ++completed;
    } catch (const std::runtime_error &) {
      // An allocation already admitted under the previous budget may be live.
    }
  }
  allocator.request_stop();
  allocator.join();
  CHECK(completed > 0);
  CHECK_FALSE(exceeded.load(std::memory_order_relaxed));
}

TEST_CASE("libdeflate gzip and BGZF round trip at every compression level") {
  std::string input(kGzipPayloadSize, '\0');
  uint32_t state = kInitialRandomState;
  for (std::size_t i = 0; i < input.size() / 2; ++i) {
    state = (state * kRandomMultiplier) + kRandomIncrement;
    input.at(i) = static_cast<char>(state >> 24U);
  }
  constexpr std::string_view kBases = "ACGT";
  for (std::size_t i = input.size() / 2; i < input.size(); ++i) {
    input.at(i) = kBases.at(i % kBases.size());
  }

  for (int level = 1; level <= 9; ++level) {
    INFO("compression level ", level);
    const std::string gzip = gzip_compress_string(input, level);
    CHECK(decompress_gzip_member(gzip, input.size()) == input);
    const std::string empty_gzip = gzip_compress_string("", level);
    CHECK(decompress_gzip_member(empty_gzip, 0).empty());
    check_bgzf_round_trip(input, level);
  }
}

TEST_CASE("zlib inflate handles matches at every distance class") {
  // Periodic data forces matches at distance == period, covering the
  // single-byte fill, the short-distance byte loop, and the 8/16-byte copies.
  constexpr std::array<std::size_t, 16> kPeriods = {
      1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 100, 300, 4096, 32000,
  };
  constexpr std::size_t kPatternBytes = 300000;
  uint32_t state = kInitialRandomState;
  for (const std::size_t period : kPeriods) {
    INFO("period ", period);
    std::string pattern(period, '\0');
    for (char &value : pattern) {
      state = (state * kRandomMultiplier) + kRandomIncrement;
      value = static_cast<char>(state >> 24U);
    }
    std::string input;
    input.reserve(kPatternBytes);
    while (input.size() < kPatternBytes) {
      input += pattern;
      // A few literals between repeats so block boundaries vary.
      state = (state * kRandomMultiplier) + kRandomIncrement;
      input.push_back(static_cast<char>(state >> 24U));
    }
    for (const int level : {1, 6, 9}) {
      const std::string gzip = gzip_compress_string(input, level);
      CHECK(decompress_gzip_member(gzip, input.size()) == input);
    }
  }
}

TEST_CASE("zlib gzip input handles concatenated members") {
  const auto dir = make_test_directory("gzip-input");
  std::filesystem::create_directories(dir);
  const auto path = dir / "input";
  const std::string first = "first member";
  const std::string second = "second member";
  const std::string compressed =
      gzip_compress_string(first, 1) + gzip_compress_string(second, 1);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::string decoded;
  std::array<char, 3> buffer{};
  int count = 0;
  while ((count = gzread(file, buffer.data(),
                         static_cast<unsigned>(buffer.size()))) > 0) {
    decoded.append(buffer.data(), static_cast<std::size_t>(count));
  }
  CHECK(count == 0);
  CHECK(decoded == first + second);
  CHECK(gzoffset(file) == static_cast<z_off_t>(compressed.size()));
  CHECK(gzclose(file) == Z_OK);

  std::filesystem::remove_all(dir);
}

TEST_CASE("zlib gzip input handles plain files") {
  const auto dir = make_test_directory("plain-input");
  std::filesystem::create_directories(dir);
  const auto path = dir / "input";
  const std::string plain = "first member";
  {
    std::ofstream out(path, kBinaryTruncateMode);
    REQUIRE(
        out.write(plain.data(), static_cast<std::streamsize>(plain.size())));
  }
  CHECK(gzopen(path.string().c_str(), "wb") == nullptr);
  gzFile file = gzopen(path.string().c_str(), "r");
  REQUIRE(file != nullptr);
  CHECK(gzbuffer(file, (std::numeric_limits<unsigned>::max() / 2U) + 1U) == -1);
  CHECK(gzbuffer(file, 8) == 0);
  std::string decoded;
  std::array<char, 3> buffer{};
  int count = 0;
  while ((count = gzread(file, buffer.data(),
                         static_cast<unsigned>(buffer.size()))) > 0) {
    decoded.append(buffer.data(), static_cast<std::size_t>(count));
  }
  CHECK(count == 0);
  CHECK(decoded == plain);
  CHECK(gzclose(file) == Z_OK);
  std::filesystem::remove_all(dir);
}

TEST_CASE("zlib gzip input handles a large member") {
  const auto dir = make_test_directory("gzip-large-input");
  std::filesystem::create_directories(dir);
  const auto path = dir / "input";
  std::string input(2U * 1024U * 1024U, '\0');
  for (std::size_t i = 0; i < input.size(); ++i) {
    input[i] = static_cast<char>((i * 131U + i / 127U) & 0xffU);
  }
  const std::string compressed = gzip_compress_string(input, 6);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::string decoded;
  decoded.reserve(input.size());
  std::array<char, 4096> buffer{};
  int count = 0;
  while ((count = gzread(file, buffer.data(),
                         static_cast<unsigned>(buffer.size()))) > 0) {
    decoded.append(buffer.data(), static_cast<std::size_t>(count));
  }
  CHECK(count == 0);
  CHECK(decoded == input);
  CHECK(gzoffset(file) == static_cast<z_off_t>(compressed.size()));
  CHECK(gzclose(file) == Z_OK);
  std::filesystem::remove_all(dir);
}

TEST_CASE("zlib gzip input reports an invalid checksum") {
  const auto dir = make_test_directory("gzip-crc");
  std::filesystem::create_directories(dir);
  const auto path = dir / "corrupt.gz";
  std::string compressed = gzip_compress_string("gzip checksum test", 1);
  REQUIRE(compressed.size() >= 8);
  flip_low_bit(compressed, compressed.size() - 8);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::array<char, 64> buffer{};
  const int count = read_gzip_until_end(file, buffer);
  CHECK(count == -1);
  int error = Z_OK;
  CHECK(gzerror(file, &error) != nullptr);
  CHECK(error == Z_DATA_ERROR);
  CHECK(gzclose(file) == Z_OK);
  std::filesystem::remove_all(dir);
}

namespace {

auto optional_header_gzip_member(const std::string &member, std::string &header)
    -> std::string {
  header = member.substr(0, 10);
  header.at(3) = 0x1e;
  header.append("\x03\x00xyz", 5);
  header.append(kGzipHeaderFieldSize, 'n');
  header.push_back('\0');
  header.append(kGzipHeaderFieldSize, 'c');
  header.push_back('\0');
  std::vector<Bytef> header_bytes(header.size());
  std::memcpy(header_bytes.data(), header.data(), header.size());
  const uLong header_crc =
      crc32(0, header_bytes.data(), static_cast<uInt>(header_bytes.size()));
  header.push_back(static_cast<char>(header_crc & 0xffU));
  header.push_back(static_cast<char>((header_crc >> 8U) & 0xffU));
  return header + member.substr(10);
}

} // namespace

TEST_CASE("zlib gzip input handles optional headers and header CRC") {
  const auto dir = make_test_directory("gzip-header");
  std::filesystem::create_directories(dir);
  const auto path = dir / "header.gz";
  const std::string payload = "gzip optional header test";
  const std::string member = gzip_compress_string(payload, 1);
  REQUIRE(member.size() >= 10);
  std::string header;
  const std::string compressed = optional_header_gzip_member(member, header);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::array<char, 64> buffer{};
  const int count =
      gzread(file, buffer.data(), static_cast<unsigned>(buffer.size()));
  REQUIRE(count == static_cast<int>(payload.size()));
  CHECK(std::string(buffer.data(), static_cast<std::size_t>(count)) == payload);
  CHECK(gzread(file, buffer.data(), static_cast<unsigned>(buffer.size())) == 0);
  CHECK(gzclose(file) == Z_OK);

  std::filesystem::remove_all(dir);
}

TEST_CASE("zlib gzip input rejects an invalid optional header CRC") {
  const auto dir = make_test_directory("gzip-header-crc");
  std::filesystem::create_directories(dir);
  const auto path = dir / "header.gz";
  const std::string member =
      gzip_compress_string("gzip optional header test", 1);
  REQUIRE(member.size() >= 10);
  std::string header;
  std::string corrupt_header = optional_header_gzip_member(member, header);
  flip_low_bit(corrupt_header, header.size() - 1);
  {
    std::ofstream out(path, kBinaryTruncateMode);
    REQUIRE(out.write(corrupt_header.data(),
                      static_cast<std::streamsize>(corrupt_header.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::array<char, 64> buffer{};
  CHECK(gzread(file, buffer.data(), static_cast<unsigned>(buffer.size())) ==
        -1);
  int error = Z_OK;
  CHECK(gzerror(file, &error) != nullptr);
  CHECK(error == Z_DATA_ERROR);
  CHECK(gzclose(file) == Z_OK);
  std::filesystem::remove_all(dir);
}

TEST_CASE("bsc_compress_bytes round-trips through bsc_decompress_bytes") {
  const std::vector<char> input = {
      'A', 'C', 'G', 'T', 'A', 'C', 'G', 'T',
      'N', 'N', 'A', 'A', 'C', 'C', 'G', 'G',
  };
  const std::vector<char> compressed = bsc_compress_bytes(input);
  REQUIRE_FALSE(compressed.empty());
  const std::vector<char> restored = bsc_decompress_bytes(compressed);
  CHECK(restored == input);
}

TEST_CASE("multi-block BSC compression round-trips in block order") {
  constexpr std::size_t kBlockBytes = static_cast<std::size_t>(25U) << 20U;
  constexpr std::size_t kStringBytes = 64U << 10U;
  const std::size_t total = (2 * kBlockBytes) + 7;

  std::vector<char> input(total);
  constexpr uint32_t kLcgSeed = 12345U;
  constexpr uint32_t kLcgMultiplier = 1664525U;
  constexpr uint32_t kLcgIncrement = 1013904223U;
  constexpr std::array<char, 4> kBases = {'A', 'C', 'G', 'T'};
  uint32_t state = kLcgSeed;
  for (char &value : input) {
    state = (state * kLcgMultiplier) + kLcgIncrement;
    value = kBases.at((state >> 24U) & 3U);
  }
  const std::vector<char> compressed = bsc_compress_bytes(input);
  CHECK(bsc_decompress_bytes(compressed) == input);

  // Strings straddle the block boundaries, so each block starts mid-string.
  const std::size_t string_count = (total + kStringBytes - 1) / kStringBytes;
  std::vector<std::string> strings(string_count);
  std::vector<uint32_t> lengths(string_count);
  for (std::size_t index = 0; index < string_count; ++index) {
    const std::size_t begin = index * kStringBytes;
    const std::size_t length = std::min(kStringBytes, total - begin);
    strings.at(index).assign(input.begin() + static_cast<std::ptrdiff_t>(begin),
                             input.begin() +
                                 static_cast<std::ptrdiff_t>(begin + length));
    lengths.at(index) = static_cast<uint32_t>(length);
  }
  const std::vector<char> compressed_strings = bsc_str_array_compress_bytes(
      strings.data(), static_cast<uint32_t>(string_count), lengths.data());
  std::vector<std::string> decoded(string_count);
  std::vector<uint32_t> decoded_lengths = lengths;
  safe_bsc_str_array_decompress_bytes(
      std::string_view(compressed_strings.data(), compressed_strings.size()),
      "multi-block", decoded.data(), static_cast<uint32_t>(string_count),
      decoded_lengths.data());
  CHECK(decoded == strings);
}

TEST_CASE("libdeflate_crc32 short inputs match zlib crc32 and chaining") {
  constexpr uint32_t kLcgSeed = 0x9e3779b9U;
  constexpr uint32_t kLcgMultiplier = 1664525U;
  constexpr uint32_t kLcgIncrement = 1013904223U;
  constexpr std::array<uint32_t, 3> kInitialCrcs = {0U, 1U, 0xdeadbeefU};
  std::array<unsigned char, 64> data{};
  uint32_t state = kLcgSeed;
  for (unsigned char &value : data) {
    state = (state * kLcgMultiplier) + kLcgIncrement;
    value = static_cast<unsigned char>(state >> 24U);
  }
  const std::span<const unsigned char> bytes(data);
  for (size_t length = 0; length <= bytes.size(); ++length) {
    for (const uint32_t initial : kInitialCrcs) {
      const auto expected = static_cast<uint32_t>(
          crc32(initial, bytes.data(), static_cast<uInt>(length)));
      CHECK(libdeflate_crc32(initial, bytes.data(), length) == expected);
    }
    // Splitting at any point must give the same CRC as one call.
    const uint32_t whole = libdeflate_crc32(0, bytes.data(), length);
    for (size_t split = 0; split <= length; split += 3) {
      const uint32_t first = libdeflate_crc32(0, bytes.data(), split);
      CHECK(libdeflate_crc32(first, bytes.subspan(split).data(),
                             length - split) == whole);
    }
  }
}

TEST_CASE("libsais sampled inverse BWT handles every block count") {
  constexpr int32_t kRate = 64;
  constexpr uint32_t kSeed = 4242U;
  constexpr uint32_t kMultiplier = 1664525U;
  constexpr uint32_t kIncrement = 1013904223U;
  uint32_t state = kSeed;
  // Block counts straddle the 8- and 16-way kernels and their remainders.
  for (int32_t blocks = 1; blocks <= 40; ++blocks) {
    for (const int32_t tail : {1, 2, 3, 31, 32, 33, 63, 64}) {
      const int32_t length = (kRate * (blocks - 1)) + tail;
      INFO("blocks ", blocks, " length ", length);
      std::vector<uint8_t> input(static_cast<size_t>(length));
      for (uint8_t &value : input) {
        state = (state * kMultiplier) + kIncrement;
        value = static_cast<uint8_t>((state >> 24U) & 7U);
      }
      std::vector<uint8_t> transformed(input.size());
      std::vector<int32_t> workspace(input.size() + 1);
      std::vector<int32_t> samples(static_cast<size_t>(blocks) + 2);
      REQUIRE(libsais_bwt_aux(input.data(), transformed.data(),
                              workspace.data(), length, kRate,
                              samples.data()) == 0);
      std::vector<uint8_t> restored(transformed);
      REQUIRE(libsais_unbwt_aux(restored.data(), restored.data(),
                                workspace.data(), length, kRate,
                                samples.data()) == 0);
      CHECK(restored == input);
    }
  }
}

TEST_CASE("libbsc sub-block coding is identical with and without a runner") {
  constexpr size_t kBytes = static_cast<size_t>(3) << 20U; // 4+ QLFC sub-blocks
  constexpr uint32_t kSeed = 99U;
  constexpr uint32_t kMultiplier = 1664525U;
  constexpr uint32_t kIncrement = 1013904223U;
  constexpr size_t kPeriod = 7000;
  std::vector<unsigned char> input(kBytes);
  uint32_t state = kSeed;
  for (size_t i = 0; i < kBytes; ++i) {
    state = (state * kMultiplier) + kIncrement;
    // Mix noisy and repetitive stretches so some sub-blocks barely compress.
    input.at(i) = static_cast<unsigned char>(
        (i % kPeriod) < (kPeriod / 2) ? (state >> 24U) : (i >> 3U));
  }

  static_cast<void>(bsc_compress_bytes(std::vector<char>{'x'})); // init libbsc
  const bsc_parallel_for_fn original = bsc_get_parallel_for();
  const auto threaded_runner = [](int count, bsc_task_fn task,
                                  void *context) -> void {
    std::vector<std::jthread> workers;
    workers.reserve(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index) {
      workers.emplace_back([=] { task(context, index); });
    }
  };

  const auto compress_with = [&](bsc_parallel_for_fn runner) {
    bsc_set_parallel_for(runner);
    std::vector<unsigned char> output(kBytes + LIBBSC_HEADER_SIZE);
    const int size = ::bsc_compress(input.data(), output.data(),
                                    static_cast<int>(kBytes), 0, 0);
    REQUIRE(size > 0);
    output.resize(static_cast<size_t>(size));
    return output;
  };
  const std::vector<unsigned char> serial = compress_with(nullptr);
  const std::vector<unsigned char> threaded = compress_with(threaded_runner);
  CHECK(serial == threaded);

  const std::array<bsc_parallel_for_fn, 2> runners = {nullptr, threaded_runner};
  for (const bsc_parallel_for_fn runner : runners) {
    bsc_set_parallel_for(runner);
    std::vector<unsigned char> block(serial);
    block.resize(std::max(block.size(), kBytes));
    REQUIRE(::bsc_decompress(block.data(), static_cast<int>(serial.size()),
                             block.data(), static_cast<int>(kBytes)) >= 0);
    block.resize(kBytes);
    CHECK(block == input);
  }
  bsc_set_parallel_for(original);
}

TEST_CASE("libbsc rejects unused LZP compression settings") {
  const std::array<std::array<int, 2>, 5> settings{
      std::array<int, 2>{15, 72}, std::array<int, 2>{16, 4},
      std::array<int, 2>{16, 16}, std::array<int, 2>{17, 128},
      std::array<int, 2>{0, 128},
  };
  std::array<unsigned char, 256> input{};
  std::array<unsigned char, 256 + LIBBSC_HEADER_SIZE> output{};
  for (const auto &setting : settings) {
    for (const bool inplace : {false, true}) {
      INFO("hash size ", setting.at(0), ", minimum length ", setting.at(1),
           ", in-place ", inplace);
      CHECK(::bsc_compress(input.data(), inplace ? input.data() : output.data(),
                           static_cast<int>(input.size()), setting.at(0),
                           setting.at(1)) == LIBBSC_BAD_PARAMETER);
    }
  }
}

TEST_CASE("libsais BWT variants preserve binary data") {
  for (const int32_t length : {0, 1, 2, 31, 4096, 65537, 270000}) {
    INFO("length ", length);
    for (const bool repetitive : {false, true}) {
      INFO("repetitive ", repetitive);
      check_libsais_round_trip(length, repetitive);
    }
  }
}

TEST_CASE("FASTA layout decodes segment lengths with high bytes") {
  const FastaLineSegments segments = {{0x80, 0xFF, 0x0C1BF580U}};
  const auto bytes = build_fasta_layout_block_bytes(segments, 0, 1);
  FastaLineSegments decoded;
  decode_fasta_layout_block_bytes(std::string_view(bytes.data(), bytes.size()),
                                  decoded, 1);
  CHECK(decoded == segments);
}

TEST_CASE("FASTA layout round-trips blank and wrap segments") {
  constexpr uint32_t kWrapWidth = 100;
  FastaLineSegments segments = {
      {kWrapWidth},
      {kWrapWidth, 0, kWrapWidth},
      {0},
  };
  const auto bytes = build_fasta_layout_block_bytes(segments, 0, 3);
  REQUIRE_FALSE(bytes.empty());
  const auto compressed = bsc_compress_bytes(bytes);
  const auto restored_bytes = bsc_decompress_bytes(compressed);
  FastaLineSegments decoded;
  decode_fasta_layout_block_bytes(
      std::string_view(restored_bytes.data(), restored_bytes.size()), decoded,
      3);
  REQUIRE(decoded.size() == 3);
  CHECK(decoded.at(0) == segments.at(0));
  CHECK(decoded.at(1) == segments.at(1));
  CHECK(decoded.at(2) == segments.at(2));
  CHECK(fasta_line_segments_are_trivial(decoded.at(0), kWrapWidth));
  CHECK_FALSE(fasta_line_segments_are_trivial(decoded.at(1), 200));
  CHECK(fasta_line_segments_are_trivial(decoded.at(2), 0));
}

TEST_CASE("safe_bsc_str_array_decompress accepts trailing empty strings") {
  std::array<std::string, 3> values{"abc", "de", ""};
  std::array<uint32_t, 3> lengths{3, 2, 0};
  const std::vector<char> compressed =
      bsc_str_array_compress_bytes(values.data(), 3, lengths.data());
  REQUIRE_FALSE(compressed.empty());

  std::array<std::string, 3> decoded;
  std::array<uint32_t, 3> decoded_lengths{3, 2, 0};
  CHECK_NOTHROW(safe_bsc_str_array_decompress_bytes(
      std::string_view(compressed.data(), compressed.size()), "test-trailing",
      decoded.data(), 3, decoded_lengths.data()));
  CHECK(decoded.at(0) == "abc");
  CHECK(decoded.at(1) == "de");
  CHECK(decoded.at(2).empty());
}

TEST_CASE("safe_bsc_str_array_decompress accepts all-empty payload") {
  std::array<std::string, 2> values{"", ""};
  std::array<uint32_t, 2> lengths{0, 0};
  const std::vector<char> compressed =
      bsc_str_array_compress_bytes(values.data(), 2, lengths.data());
  // All-empty may compress to header-only / empty payload.
  std::array<std::string, 2> decoded;
  std::array<uint32_t, 2> decoded_lengths{0, 0};
  CHECK_NOTHROW(safe_bsc_str_array_decompress_bytes(
      std::string_view(compressed.data(), compressed.size()), "test-all-empty",
      decoded.data(), 2, decoded_lengths.data()));
  CHECK(decoded.at(0).empty());
  CHECK(decoded.at(1).empty());
}

TEST_CASE("compress_id_block_bytes rejects more than 255 token pairs") {
  std::string id;
  id.reserve(512);
  for (int i = 0; i < 256; ++i) {
    id.push_back('a');
    id.push_back('!');
  }
  std::array<std::string, 1> ids{id};
  CHECK_THROWS_AS(compress_id_block_bytes(ids.data(), 1, false),
                  std::runtime_error);
}

TEST_CASE("extract_gzip_detailed_info counts concatenated gzip members") {
  const auto dir = make_test_directory("members");
  const auto path = dir / "concat.fastq.gz";
  {
    const std::string member_a = gzip_compress_string("@a\nACGT\n+\nIIII\n", 1);
    const std::string member_b = gzip_compress_string("@b\nTGCA\n+\nIIII\n", 1);
    std::ofstream out(path, std::ios::binary);
    out.write(member_a.data(), static_cast<std::streamsize>(member_a.size()));
    out.write(member_b.data(), static_cast<std::streamsize>(member_b.size()));
  }

  bool is_gzipped = false;
  bool is_bgzf = false;
  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;
  extract_gzip_detailed_info(path.string(), is_gzipped, flg, mtime, xfl, os,
                             name, is_bgzf, bgzf_block_size, uncompressed_size,
                             compressed_size, member_count);
  CHECK(is_gzipped);
  CHECK(member_count == 2);
  CHECK(uncompressed_size == 30);

  std::filesystem::remove_all(dir);
}

TEST_CASE("gzip size probe rejects truncated members") {
  const auto dir = make_test_directory("truncated-gzip");
  const auto path = dir / "truncated.gz";
  const std::string compressed =
      gzip_compress_string(std::string(4096, 'A'), 1);
  for (const std::size_t length : {
           std::size_t{10},
           10 + ((compressed.size() - 18) / 2),
           compressed.size() - 8,
           compressed.size() - 1,
       }) {
    CAPTURE(length);
    {
      std::ofstream out(path, std::ios::binary);
      out.write(compressed.data(), static_cast<std::streamsize>(length));
    }
    bool is_gzipped = false;
    bool is_bgzf = false;
    uint8_t flg = 0;
    uint32_t mtime = 0;
    uint8_t xfl = 0;
    uint8_t os = 0;
    std::string name;
    uint16_t bgzf_block_size = 0;
    uint64_t uncompressed_size = 0;
    uint64_t compressed_size = 0;
    uint32_t member_count = 0;
    CHECK_THROWS_AS(extract_gzip_detailed_info(
                        path.string(), is_gzipped, flg, mtime, xfl, os, name,
                        is_bgzf, bgzf_block_size, uncompressed_size,
                        compressed_size, member_count),
                    std::runtime_error);
  }
  std::filesystem::remove_all(dir);
}

TEST_CASE("sequence lengths reject values beyond uint32 range") {
  const auto max_length = std::numeric_limits<uint32_t>::max();
  CHECK(spring::detail::checked_sequence_length(max_length, "FASTQ") ==
        max_length);
  if constexpr (sizeof(std::size_t) > sizeof(uint32_t)) {
    const auto too_long = static_cast<std::size_t>(max_length) + 1;
    CHECK_THROWS_AS(spring::detail::checked_sequence_length(too_long, "FASTQ"),
                    std::runtime_error);
    CHECK_THROWS_AS(spring::detail::checked_sequence_length(too_long, "FASTA"),
                    std::runtime_error);
  }
}

TEST_CASE("pthash temporary file writes and closes report failure") {
  std::ostringstream failed;
  failed.setstate(std::ios::badbit);
  CHECK_THROWS_AS(pthash::util::write_temporary_file(
                      failed,
                      std::filesystem::temp_directory_path() /
                          "spring-pthash-write-failure",
                      "x", 1),
                  std::runtime_error);
  std::ofstream unopened;
  CHECK_THROWS_AS(pthash::util::close_temporary_file(unopened),
                  std::runtime_error);
}

TEST_CASE("quality binning tables cover full uint8_t range") {
  std::array<char, 256> illumina{};
  generate_illumina_binning_table(illumina.data());
  CHECK(illumina.at(127) == static_cast<char>(33 + 40));
  CHECK(illumina.at(255) == static_cast<char>(33 + 40));

  std::array<char, 256> binary{};
  generate_binary_binning_table(binary.data(), 20, 40, 2);
  CHECK(binary.at(0) == static_cast<char>(33 + 2));
  CHECK(binary.at(255) == static_cast<char>(33 + 40));
}

TEST_CASE("bgzf_eof_block is 28 bytes with BSIZE 27") {
  const std::string eof = bgzf_eof_block();
  REQUIRE(eof.size() == 28);
  CHECK(static_cast<unsigned char>(eof.at(0)) == 0x1f);
  CHECK(static_cast<unsigned char>(eof.at(1)) == 0x8b);
  CHECK(static_cast<unsigned char>(eof.at(16)) == 0x1b);
  CHECK(static_cast<unsigned char>(eof.at(17)) == 0x00);
}

TEST_CASE("read_fastq_block concatenates wrapped FASTA sequences") {
  std::istringstream input(">r1\nACGT\nTGCA\n>r2\nAA\n");
  std::array<std::string, 2> ids;
  std::array<std::string, 2> reads;
  std::array<uint32_t, 2> lengths{0, 0};
  std::array<uint8_t, 2> contains_n{0, 0};
  const uint32_t count = read_fastq_block(
      &input, ids.data(), reads.data(), nullptr, 2, true, lengths.data(),
      contains_n.data(), nullptr, nullptr, nullptr, false, nullptr);
  REQUIRE(count == 2);
  CHECK(ids.at(0) == ">r1");
  CHECK(reads.at(0) == "ACGTTGCA");
  CHECK(lengths.at(0) == 8);
  CHECK(ids.at(1) == ">r2");
  CHECK(reads.at(1) == "AA");
  CHECK(lengths.at(1) == 2);
}

TEST_CASE("read_fastq_block keeps quality-less @ FASTA two-line records") {
  std::istringstream input("@r1\nACGT\n@r2\nTTAA\n");
  std::array<std::string, 2> ids;
  std::array<std::string, 2> reads;
  std::array<uint32_t, 2> lengths{0, 0};
  const uint32_t count = read_fastq_block(
      &input, ids.data(), reads.data(), nullptr, 2, true, lengths.data(),
      nullptr, nullptr, nullptr, nullptr, false, nullptr);
  REQUIRE(count == 2);
  CHECK(ids.at(0) == "@r1");
  CHECK(reads.at(0) == "ACGT");
  CHECK(lengths.at(0) == 4);
  CHECK(ids.at(1) == "@r2");
  CHECK(reads.at(1) == "TTAA");
  CHECK(lengths.at(1) == 4);
}

TEST_CASE("bundle_manifest rejects trailing junk in alias CRC fields") {
  const std::string text = "version=SPRING2_BUNDLE_V1\n"
                           "read_archive=reads.sp\n"
                           "has_r3=1\n"
                           "read3_archive=\n"
                           "read3_alias_source=R1\n"
                           "read3_alias_digests=1\n"
                           "read3_alias_sequence_crc=12abc\n"
                           "read3_alias_quality_crc=22\n"
                           "read3_alias_id_crc=33\n"
                           "has_index=0\n"
                           "index_archive=\n"
                           "has_i2=0\n"
                           "r1_name=r1.fastq\n"
                           "r2_name=r2.fastq\n"
                           "r3_name=r3.fastq\n"
                           "i1_name=\n"
                           "i2_name=\n";
  CHECK_THROWS_AS(read_bundle_manifest_from_string(text), std::runtime_error);
}

// --- from dna_parse_unit_tests.cpp ---

namespace {

TEST_CASE("Testing reverse_complement") {
  SUBCASE("Standard DNA sequences") {
    CHECK(reverse_complement("ATGC", 4) == "GCAT");
    CHECK(reverse_complement("GCTA", 4) == "TAGC");
    CHECK(reverse_complement("AAAA", 4) == "TTTT");
    CHECK(reverse_complement("CCCC", 4) == "GGGG");
  }

  SUBCASE("Sequences with N") { CHECK(reverse_complement("ANN", 3) == "NNT"); }

  SUBCASE("Lowercase FASTQ bases complement correctly") {
    CHECK(reverse_complement("atgc", 4) == "GCAT");
    CHECK(complement_base('a') == 'T');
    CHECK(complement_base('c') == 'G');
    CHECK(complement_base('g') == 'C');
    CHECK(complement_base('t') == 'A');
    CHECK(complement_base('n') == 'N');
  }

  SUBCASE("High-bit bytes do not OOB chartorevchar") {
    CHECK(complement_base(static_cast<char>(0x80)) == 'N');
    CHECK(complement_base(static_cast<char>(0xFF)) == 'N');
  }

  SUBCASE("Empty string") { CHECK(reverse_complement("", 0) == ""); }
}

TEST_CASE("Testing suffix check") {
  CHECK(has_suffix("filename.fastq.gz", ".gz") == true);
  CHECK(has_suffix("filename.fastq.gz", ".fastq.gz") == true);
  CHECK(has_suffix("filename.fastq.gz", ".fastq") == false);
  CHECK(has_suffix("filename.fastq.gz", "") == true);
  CHECK(has_suffix("", ".gz") == false);
}

TEST_CASE("Testing integer parsing") {
  CHECK(parse_int_or_throw("123", "err") == 123);
  CHECK(parse_int_or_throw("-456", "err") == -456);
  CHECK_THROWS_AS(parse_int_or_throw("abc", "err"), std::runtime_error);
  CHECK_THROWS_AS(parse_int_or_throw("", "err"), std::runtime_error);
}

TEST_CASE("Testing double parsing") {
  constexpr double kParsedPositive = 1.23;
  constexpr double kParsedNegative = 4.56;
  CHECK(parse_double_or_throw("1.23", "err") ==
        doctest::Approx(kParsedPositive));
  CHECK(parse_double_or_throw("-4.56", "err") ==
        doctest::Approx(-kParsedNegative));
  CHECK_THROWS_AS(parse_double_or_throw("abc", "err"), std::runtime_error);
}

TEST_CASE("format_uint_with_commas groups thousands") {
  CHECK(format_uint_with_commas(0) == "0");
  CHECK(format_uint_with_commas(12) == "12");
  CHECK(format_uint_with_commas(999) == "999");
  CHECK(format_uint_with_commas(1000) == "1,000");
  CHECK(format_uint_with_commas(241219622) == "241,219,622");
  CHECK(format_uint_with_commas(13584361348ULL) == "13,584,361,348");
}

TEST_CASE("limb Hamming matches bitset XOR+count for DNA masks") {
  constexpr size_t kMaskBits = 256;
  constexpr size_t kMaskWidth = 200;
  constexpr size_t kMaskedDiffA = 50;
  constexpr size_t kMaskedDiffB = 100;
  constexpr size_t kUnmaskedDiff = 220;
  std::bitset<kMaskBits> ref;
  std::bitset<kMaskBits> read;
  std::bitset<kMaskBits> mask;
  for (size_t bit_index = 0; bit_index < kMaskWidth; ++bit_index) {
    spring::at(mask, bit_index) = true;
  }
  // Differ in 3 masked positions and 1 unmasked (ignored).
  spring::at(ref, 10) = true;
  spring::at(read, 10) = false;
  spring::at(ref, kMaskedDiffA) = true;
  spring::at(read, kMaskedDiffA) = false;
  spring::at(ref, kMaskedDiffB) = true;
  spring::at(read, kMaskedDiffB) = false;
  spring::at(ref, kUnmaskedDiff) = true;
  spring::at(read, kUnmaskedDiff) = false;
  const size_t limb =
      detail::masked_hamming_dna(detail::hamming_inputs<kMaskBits>{
          .ref = ref,
          .read = read,
          .length_mask = mask,
      });
  const size_t classic = ((ref ^ read) & mask).count();
  CHECK(limb == classic);
  CHECK(limb == 3);

  std::array<uint64_t, detail::bitset_limb_count<kMaskBits>()> limbs{};
  detail::load_bitset_limbs(mask, limbs.data());
  CHECK(detail::popcount_limbs<detail::bitset_limb_count<kMaskBits>()>(
            limbs.data()) == mask.count());
}

TEST_CASE("Hamming popcount dispatch and fallback match bitset counts") {
  constexpr size_t kBits = 130;
  constexpr size_t kLimbs = detail::bitset_limb_count<kBits>();
  std::bitset<kBits> ref;
  std::bitset<kBits> read;
  std::bitset<kBits> length_mask;
  std::bitset<kBits> mask_lsb;
  for (size_t bit = 0; bit < kBits; ++bit) {
    spring::at(ref, bit) = bit % 3 == 0;
    spring::at(read, bit) = bit % 5 == 0;
    spring::at(length_mask, bit) = bit % 7 != 0;
    spring::at(mask_lsb, bit) = bit % 2 == 0;
  }
  const auto diff = (ref ^ read) & length_mask;
  std::array<uint64_t, kLimbs> limbs{};
  detail::load_bitset_limbs(diff, limbs.data());
  CHECK(detail::popcount_limbs_scalar<kLimbs>(limbs.data()) == diff.count());
  CHECK(detail::popcount_limbs<kLimbs>(limbs.data()) == diff.count());
  const detail::hamming_inputs<kBits> inputs{
      .ref = ref,
      .read = read,
      .length_mask = length_mask,
  };
  CHECK(detail::masked_hamming_dna(inputs) == diff.count());

  const auto c_diff =
      ((ref ^ read) & ~((ref >> 1) & (read >> 1) & mask_lsb)) & length_mask;
  const auto g_diff =
      ((ref ^ read) & ~((~ref >> 1) & (~read >> 1) & mask_lsb)) & length_mask;
  CHECK(detail::masked_hamming_bisulfite(inputs, mask_lsb, 'C') ==
        c_diff.count());
  CHECK(detail::masked_hamming_bisulfite(inputs, mask_lsb, 'G') ==
        g_diff.count());
}

TEST_CASE("parallel_for visits every index exactly once") {
  CHECK(default_parallel_thread_count() >= 1);
  constexpr int64_t index_count = 1000;
  std::vector<std::atomic<int>> hits(static_cast<size_t>(index_count));
  for (auto &hit : hits) {
    hit.store(0, std::memory_order_relaxed);
  }
  parallel_for(0, index_count, 4, [&](int64_t index) {
    hits.at(static_cast<size_t>(index)).fetch_add(1, std::memory_order_relaxed);
  });
  for (int64_t index = 0; index < index_count; ++index) {
    CHECK(hits.at(static_cast<size_t>(index)).load() == 1);
  }
}

TEST_CASE("parallel_for with one thread runs serially") {
  int sum = 0;
  parallel_for(0, 10, 1,
               [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == 45);
}

TEST_CASE("parallel_for propagates worker exceptions") {
  CHECK_THROWS_AS(parallel_for(0, 8, 4,
                               [](int64_t index) {
                                 if (index == 5) {
                                   throw std::runtime_error("boom");
                                 }
                               }),
                  std::runtime_error);
}

TEST_CASE("ThreadPool propagates task exceptions and remains usable") {
  spring::ThreadPool pool(1);
  auto failed_task =
      pool.submit([] { throw std::runtime_error("task failed"); });
  CHECK_THROWS_AS(failed_task.get(), std::runtime_error);

  std::atomic<bool> completed{false};
  auto succeeding_task = pool.submit([&completed] { completed.store(true); });
  succeeding_task.get();
  CHECK(completed.load());
}

TEST_CASE("ScopedParallelThreadBudget caps two-arg parallel_for") {
  constexpr int64_t index_count = 20000;
  std::atomic<int> max_seen{0};
  std::atomic<int> active{0};
  {
    const ScopedParallelThreadBudget budget(2);
    CHECK(ScopedParallelThreadBudget::current() == 2);
    parallel_for(0, index_count, [&](int64_t) {
      const int now = active.fetch_add(1, std::memory_order_relaxed) + 1;
      int prev = max_seen.load(std::memory_order_relaxed);
      while (now > prev && !max_seen.compare_exchange_weak(
                               prev, now, std::memory_order_relaxed)) {
      }
      constexpr int kWorkerPauseUs = 50;
      std::this_thread::sleep_for(std::chrono::microseconds(kWorkerPauseUs));
      active.fetch_sub(1, std::memory_order_relaxed);
    });
  }
  CHECK(ScopedParallelThreadBudget::current() ==
        default_parallel_thread_count());
  // Grain may reduce below budget; never exceed it.
  CHECK(max_seen.load() <= 2);
  CHECK(max_seen.load() >= 1);
}

TEST_CASE("ScopedParallelThreadBudget is isolated across workflows") {
  std::latch scopes_ready(2);
  std::latch start_workflows(1);
  std::latch workflows_finished(2);
  std::array<std::atomic<bool>, 2> budget_mismatch{};
  for (auto &mismatch : budget_mismatch) {
    mismatch.store(false);
  }

  const auto run_workflow = [&](int index, int thread_count) {
    const ScopedParallelThreadBudget budget(thread_count);
    scopes_ready.count_down();
    start_workflows.wait();

    if (ScopedParallelThreadBudget::current() != thread_count) {
      budget_mismatch.at(static_cast<size_t>(index)).store(true);
    }
    parallel_for(0, 3 * detail::kDefaultParallelGrain, [&](int64_t) {
      if (ScopedParallelThreadBudget::current() != thread_count) {
        budget_mismatch.at(static_cast<size_t>(index)).store(true);
      }
    });

    workflows_finished.count_down();
    workflows_finished.wait();
  };

  std::thread first_workflow(run_workflow, 0, 2);
  std::thread second_workflow(run_workflow, 1, 3);
  scopes_ready.wait();
  start_workflows.count_down();
  first_workflow.join();
  second_workflow.join();

  CHECK_FALSE(budget_mismatch.at(0).load());
  CHECK_FALSE(budget_mismatch.at(1).load());
  CHECK(ScopedParallelThreadBudget::current() ==
        default_parallel_thread_count());
}

TEST_CASE("parallel_for grain size falls back to serial for tiny ranges") {
  int sum = 0;
  // Below default grain (4096): two-arg overload must run serially.
  constexpr int64_t kTinyRange = 100;
  parallel_for(0, kTinyRange,
               [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == 4950);
}

TEST_CASE("is_cli_option_token treats numeric literals as values") {
  CHECK(is_cli_option_token("-t"));
  CHECK(is_cli_option_token("--threads"));
  CHECK(is_cli_option_token("--"));
  CHECK_FALSE(is_cli_option_token("sample.sp"));
  CHECK_FALSE(is_cli_option_token("-5"));
  CHECK_FALSE(is_cli_option_token("-1.5"));
  CHECK_FALSE(is_cli_option_token("-.5"));
  CHECK_FALSE(is_cli_option_token("+3"));
  CHECK(is_cli_option_token("-out.sp"));
  CHECK(is_cli_option_token("--5"));
}

TEST_CASE("compact vector packs grouped values across word boundaries") {
  constexpr std::array<std::size_t, 15> sizes = {
      1, 2, 3, 4, 7, 15, 16, 17, 31, 32, 33, 63, 64, 65, 129,
  };
  for (const unsigned width : {
           1U,  2U,  3U,  4U,  5U,  6U,  7U,  8U,  9U,  10U, 11U,
           12U, 13U, 14U, 15U, 16U, 17U, 32U, 48U, 53U, 63U,
       }) {
    const uint64_t mask = (uint64_t{1} << width) - 1;
    for (const std::size_t size : sizes) {
      CAPTURE(width);
      CAPTURE(size);
      std::vector<uint64_t> values(size);
      for (std::size_t index = 0; index < size; ++index) {
        values.at(index) = (index * UINT64_C(0x9e3779b97f4a7c15)) & mask;
      }
      values.front() = mask;
      bits::compact_vector packed;
      packed.build(values.begin(), values.size());
      const std::deque<uint64_t> noncontiguous(values.begin(), values.end());
      bits::compact_vector scalar_packed;
      scalar_packed.build(noncontiguous.begin(), noncontiguous.size());
      for (std::size_t index = 0; index < size; ++index) {
        CHECK(packed.access(index) == values.at(index));
        CHECK(scalar_packed.access(index) == values.at(index));
      }
    }
  }
  const std::vector<uint64_t> zeros(33, 0);
  bits::compact_vector packed_zeros;
  packed_zeros.build(zeros.begin(), zeros.size());
  for (std::size_t index = 0; index < zeros.size(); ++index) {
    CHECK(packed_zeros.access(index) == 0);
  }
}

TEST_CASE("compact vector retains full-width values") {
  for (const auto &values : {
           std::vector<uint64_t>{uint64_t{1} << 63U, 1, 0},
           std::vector<uint64_t>{std::numeric_limits<uint64_t>::max(), 42, 0},
       }) {
    bits::compact_vector packed;
    packed.build(values.begin(), values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
      CHECK(packed.access(index) == values.at(index));
    }
  }
}

#if (!defined(_M_ARM64EC) &&                                                   \
     ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64))) ||  \
    defined(__x86_64__) || (defined(_M_X64) && !defined(_M_ARM64EC)) ||        \
    (defined(__i386__) && defined(__SSE2__)) ||                                \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
namespace {
auto check_simd_packing(uint64_t (*pack)(const uint64_t *, uint64_t,
                                         std::vector<uint64_t> &, uint64_t))
    -> void {
  for (uint64_t width = 1; width <= 16; ++width) {
    const uint64_t mask = (uint64_t{1} << width) - 1;
    for (const size_t size : {
             size_t{0},
             size_t{7},
             size_t{8},
             size_t{9},
             size_t{15},
             size_t{16},
             size_t{17},
             size_t{65},
         }) {
      CAPTURE(width);
      CAPTURE(size);
      std::vector<uint64_t> values(size);
      for (size_t index = 0; index < size; ++index) {
        values.at(index) = (index * UINT64_C(0x9e3779b97f4a7c15)) & mask;
      }
      std::vector<uint64_t> actual(essentials::words_for(size * width) + 1, 0);
      std::vector<uint64_t> expected(actual.size(), 0);
      const auto count = pack(values.data(), size, actual, width);
      CHECK(count == size - (size % 8));
      uint64_t position = 0;
      for (uint64_t index = 0; index < count; ++index) {
        bits::detail::write_packed_group(expected, values.at(index), position,
                                         width);
      }
      CHECK(actual == expected);
    }
  }
}
} // namespace
#endif

#if defined(__x86_64__) || (defined(_M_X64) && !defined(_M_ARM64EC)) ||        \
    (defined(__i386__) && defined(__SSE2__)) ||                                \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
TEST_CASE("SSE2 packing matches scalar packing including partial blocks") {
  check_simd_packing(bits::detail::pack_sse2);
}
#endif

#if !defined(_M_ARM64EC) &&                                                    \
    ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64))
TEST_CASE("NEON packing matches scalar packing including partial blocks") {
  check_simd_packing(bits::detail::pack_neon);
}
#endif

TEST_CASE("pthash multiply-high handles boundary and mixed-bit values") {
  struct Product {
    uint64_t left;
    uint64_t right;
    uint64_t high;
  };
  constexpr std::array<Product, 7> products = {
      Product{.left = 0, .right = 0, .high = 0},
      Product{.left = 1, .right = UINT64_MAX, .high = 0},
      Product{.left = UINT64_MAX, .right = UINT64_MAX, .high = UINT64_MAX - 1},
      Product{.left = UINT64_C(0x8000000000000000), .right = 2, .high = 1},
      Product{
          .left = UINT64_C(0x123456789abcdef0),
          .right = UINT64_C(0xfedcba9876543210),
          .high = UINT64_C(0x121fa00ad77d7422),
      },
      Product{
          .left = UINT64_C(0xffffffff),
          .right = UINT64_MAX,
          .high = UINT64_C(0xfffffffe),
      },
      Product{
          .left = UINT64_MAX,
          .right = UINT64_C(0x100000001),
          .high = UINT64_C(0x100000000),
      },
  };
  for (const auto &product : products) {
    CHECK(pthash::mul_high(product.left, product.right) == product.high);
    CHECK(pthash::mul_high(product.right, product.left) == product.high);
  }
}

TEST_CASE("pthash merge skips an empty single pair block") {
  const std::vector<std::vector<pthash::bucket_payload_pair>> pair_blocks(1);
  pthash_counting_merger merger;

  pthash::merge(pair_blocks, merger);

  CHECK(merger.calls == 0);
}

TEST_CASE("pthash external build rejects insufficient pilot pair buffer and "
          "cleans up") {
  std::vector<uint64_t> keys(4096);
  for (uint64_t i = 0; i < keys.size(); ++i) {
    keys.at(static_cast<std::size_t>(i)) = i;
  }

  const auto dir = make_test_directory("pthash-small-pair-buffer");
  pthash::build_configuration config;
  config.tmp_dir = dir.string();

  const auto table_size = static_cast<uint64_t>(
      static_cast<double>(keys.size()) / pthash::constants::load_factor);
  const uint64_t bitmap_taken_bytes = 8 * ((table_size + 63) / 64);
  const uint64_t hashed_pilots_cache_bytes =
      pthash::search_cache_size * sizeof(uint64_t);
  config.ram = bitmap_taken_bytes + hashed_pilots_cache_bytes +
               sizeof(pthash::bucket_payload_pair) - 1;

  pthash::single_phf builder;
  CHECK_THROWS_WITH(
      builder.build_in_external_memory(keys.data(), keys.size(), config),
      "not enough RAM available for a pair buffer");
  CHECK(std::filesystem::is_empty(dir));
  CHECK(std::filesystem::remove(dir));
}

auto render_json(const std::function<void(spring::json_writer &)> &build)
    -> std::string {
  std::ostringstream out;
  spring::json_writer writer(out);
  build(writer);
  writer.finish();
  return out.str();
}

TEST_CASE("json_writer emits nested objects and arrays deterministically") {
  const std::string json = render_json([](spring::json_writer &writer) -> void {
    writer.begin_object();
    writer.field("name", "spring2");
    writer.field("count", 3);
    writer.field("big", std::numeric_limits<uint64_t>::max());
    writer.field("flag", true);
    writer.field_null("missing");
    writer.key("items");
    writer.begin_array();
    writer.value(1);
    writer.value("two");
    writer.begin_object();
    writer.end_object();
    writer.end_array();
    writer.key("empty");
    writer.begin_array();
    writer.end_array();
    writer.end_object();
  });
  CHECK(json == "{\n"
                "  \"name\": \"spring2\",\n"
                "  \"count\": 3,\n"
                "  \"big\": 18446744073709551615,\n"
                "  \"flag\": true,\n"
                "  \"missing\": null,\n"
                "  \"items\": [\n"
                "    1,\n"
                "    \"two\",\n"
                "    {}\n"
                "  ],\n"
                "  \"empty\": []\n"
                "}\n");
}

TEST_CASE("json_writer escapes control characters, quotes and backslashes") {
  const std::string json = render_json([](spring::json_writer &writer) -> void {
    writer.value(std::string_view("a\"b\\c\n\r\t\b\f\x01\x1f/", 13));
  });
  CHECK(json == "\"a\\\"b\\\\c\\n\\r\\t\\b\\f\\u0001\\u001f/\"\n");
}

TEST_CASE("json_writer keeps valid UTF-8 and replaces invalid bytes") {
  // U+00E9 (2 bytes), U+20AC (3 bytes), U+1F600 (4 bytes) pass through.
  const std::string valid = "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80";
  CHECK(render_json([&](spring::json_writer &writer) -> void {
          writer.value(valid);
        }) == "\"" + valid + "\"\n");

  const std::array<std::string_view, 6> invalid = {
      std::string_view("\xFF", 1),             // not a lead byte
      std::string_view("\xC3", 1),             // truncated 2-byte sequence
      std::string_view("\xC0\xAF", 2),         // overlong '/'
      std::string_view("\xED\xA0\x80", 3),     // UTF-16 surrogate
      std::string_view("\xF4\x90\x80\x80", 4), // above U+10FFFF
      std::string_view("\xE2\x82", 2),         // truncated 3-byte sequence
  };
  for (const std::string_view bytes : invalid) {
    const std::string json = render_json(
        [&](spring::json_writer &writer) -> void { writer.value(bytes); });
    CAPTURE(bytes.size());
    CHECK(json.find("\\ufffd") != std::string::npos);
    // Only ASCII remains, so the document is valid UTF-8 by construction.
    for (const char character : json) {
      CHECK(static_cast<unsigned char>(character) < 0x80);
    }
  }
}

TEST_CASE("json_writer writes finite doubles and nulls for non-finite") {
  constexpr double kHalfAndQuarter = 2.5;
  constexpr double kNegativeEighth = -0.125;
  const std::string json =
      render_json([&](spring::json_writer &writer) -> void {
        writer.begin_array();
        writer.value(kHalfAndQuarter);
        writer.value(kNegativeEighth);
        writer.value(std::numeric_limits<double>::quiet_NaN());
        writer.value(std::numeric_limits<double>::infinity());
        writer.end_array();
      });
  CHECK(json == "[\n  2.5,\n  -0.125,\n  null,\n  null\n]\n");
}

TEST_CASE("json_writer rejects structural misuse") {
  std::ostringstream out;
  {
    spring::json_writer writer(out);
    writer.begin_object();
    CHECK_THROWS_AS(writer.value(1), std::logic_error);
    CHECK_THROWS_AS(writer.end_array(), std::logic_error);
    writer.key("k");
    CHECK_THROWS_AS(writer.key("again"), std::logic_error);
    CHECK_THROWS_AS(writer.end_object(), std::logic_error);
    writer.value(1);
    writer.end_object();
    CHECK_THROWS_AS(writer.value(2), std::logic_error);
    writer.finish();
  }
  {
    spring::json_writer writer(out);
    CHECK_THROWS_AS(writer.finish(), std::logic_error);
    writer.begin_array();
    CHECK_THROWS_AS(writer.key("x"), std::logic_error);
    CHECK_THROWS_AS(writer.finish(), std::logic_error);
  }
}

TEST_CASE("empty FASTA records with zero lines need an explicit layout") {
  CHECK_FALSE(spring::fasta_line_segments_are_trivial({}, 0));
  CHECK(spring::fasta_line_segments_are_trivial({}, 5));
  CHECK(spring::fasta_line_segments_are_trivial({0}, 0));
  CHECK_FALSE(spring::fasta_line_segments_are_trivial({60, 40}, 100));
}

TEST_CASE(
    "read_fastq_block tolerates one trailing blank line only at the end") {
  std::array<std::string, 4> ids;
  std::array<std::string, 4> reads;
  std::array<std::string, 4> qualities;
  const auto read_all = [&](const std::string &text) -> uint32_t {
    std::istringstream input(text);
    return spring::read_fastq_block(&input, ids.data(), reads.data(),
                                    qualities.data(), 4, false);
  };
  CHECK(read_all("@r1\nACGT\n+\nIIII\n\n") == 1);
  // An empty header in the middle of the file is still read as a record.
  CHECK(read_all("@r1\nACGT\n+\nIIII\n\nAC\n+\nII\n") == 2);
  CHECK(ids.at(1).empty());
}

TEST_CASE("read_fastq_block reports inputs the archive normalises") {
  const auto observe =
      [](const std::string &text,
         const bool plus_has_id) -> spring::fastq_format_notes {
    std::istringstream input(text);
    std::array<std::string, 3> ids;
    std::array<std::string, 3> reads;
    std::array<std::string, 3> qualities;
    spring::fastq_format_notes notes;
    notes.plus_repeats_id = plus_has_id;
    bool saw_crlf = false;
    (void)spring::read_fastq_block(
        &input, ids.data(), reads.data(), qualities.data(), 3, false, nullptr,
        nullptr, nullptr, nullptr, nullptr, false, &saw_crlf, nullptr, &notes);
    return notes;
  };
  const auto canonical = observe("@a\nAC\n+\nII\n@b\nGT\n+\nII\n", false);
  CHECK_FALSE(canonical.nonstandard_plus);
  CHECK_FALSE(canonical.missing_final_newline);
  CHECK_FALSE(canonical.saw_crlf_line);

  CHECK(observe("@a\nAC\n+\nII\n@b\nGT\n+b\nII\n", false).nonstandard_plus);
  CHECK(observe("@a\nAC\n+a\nII\n@b\nGT\n+\nII\n", true).nonstandard_plus);
  CHECK_FALSE(
      observe("@a\nAC\n+a\nII\n@b\nGT\n+b\nII\n", true).nonstandard_plus);
  CHECK(observe("@a\nAC\n+\nII", false).missing_final_newline);

  const auto mixed = observe("@a\r\nAC\r\n+\r\nII\r\n@b\nGT\n+\nII\n", false);
  CHECK(mixed.saw_crlf_line);
  CHECK(mixed.saw_lf_line);
}

TEST_CASE("text_format_recorder drops free-form '+' text with stripped IDs") {
  const auto record = [](const bool keep_plus_text) -> std::string {
    spring::text_format_recorder recorder;
    recorder.configure(false, false, keep_plus_text);
    for (const char *line : {"@secret", "AC", "+secret note", "II"}) {
      recorder.note_line(line, true);
      if (*line == '+') {
        recorder.note_plus_line(line, "@secret");
      }
    }
    const std::vector<char> bytes = recorder.serialize(false);
    return {bytes.begin(), bytes.end()};
  };
  CHECK(record(true).find("secret note") != std::string::npos);
  CHECK(record(false).find("secret") == std::string::npos);
}

TEST_CASE("text format metadata rejects malformed exception records") {
  const auto record = [](const std::initializer_list<uint8_t> tail) {
    std::string bytes(15, '\0');
    bytes.at(0) = 1;
    bytes.at(3) = 4;
    for (const uint8_t byte : tail) {
      bytes.push_back(static_cast<char>(byte));
    }
    return bytes;
  };
  const auto reject = [](const std::string &bytes) {
    CHECK_THROWS_AS(spring::text_format_restorer(bytes, false, false),
                    std::runtime_error);
  };

  spring::text_format_restorer valid(record({1, 2, 1, 1, 1, 2, 0}), false,
                                     false);
  CHECK(valid.restore("@a\nAC\n+\nII\n") == "@a\nAC\r\n+a\nII\n");
  CHECK(valid.matches_original());

  auto unknown_flags = record({0, 0, 0});
  unknown_flags.at(1) = 4;
  reject(unknown_flags);
  reject(record({1, 1, 0, 0}));            // Run crosses its declared section.
  reject(record({0, 1, 0, 0}));            // Unused byte in the run section.
  reject(record({1, 2, 0, 0, 0}));         // Zero-length run.
  reject(record({1, 2, 4, 1, 0}));         // Run extends beyond the stream.
  reject(record({0, 0, 1, 4, 0}));         // Plus line outside the stream.
  reject(record({0, 0, 1, 2, 2}));         // Unknown plus-entry kind.
  reject(record({0, 0, 2, 2, 0, 0, 0}));   // Duplicate plus line.
  reject(record({0, 0, 1, 2, 1, 3, '+'})); // Truncated plus text.
  reject(record({
      0,
      0,
      2,
      2,
      0,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0x01,
      0,
  }));                          // Plus line addition overflows.
  reject(record({0, 0, 0, 0})); // Trailing bytes.
  reject(record({
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0xFF,
      0x02,
  })); // A varint larger than uint64_t.
}

TEST_CASE("bundle_manifest rejects file names that carry a path") {
  const auto manifest_with_name = [](const std::string &name) -> std::string {
    return "version=SPRING2_BUNDLE_V1\nread_archive=reads.sp\nhas_r3=0\n"
           "read3_archive=\nread3_alias_source=\nhas_index=0\nindex_archive=\n"
           "has_i2=0\nr1_name=" +
           name + "\nr2_name=r2.fastq\nr3_name=\ni1_name=\ni2_name=\n";
  };
  CHECK_NOTHROW(spring::read_bundle_manifest_from_string(
      manifest_with_name("sample:1.fastq")));
  for (const char *unsafe :
       {"../escape.fq", "dir/r1.fq", "dir\\r1.fq", "..", "."}) {
    CAPTURE(unsafe);
    CHECK_THROWS_AS(
        spring::read_bundle_manifest_from_string(manifest_with_name(unsafe)),
        std::runtime_error);
  }
}

TEST_CASE("parallel_for nested three levels deep completes") {
  std::atomic<int> leaves{0};
  const int outer = spring::default_parallel_thread_count() * 2;
  spring::parallel_for(
      0, outer, outer,
      [&](int64_t) {
        spring::parallel_for(
            0, 4, 4,
            [&](int64_t) {
              spring::parallel_for(0, 4, 4, [&](int64_t) { ++leaves; }, 1);
            },
            1);
      },
      1);
  CHECK(leaves.load() == outer * 16);
}

TEST_CASE("interrupt watchdog invokes its timeout handler") {
  constexpr auto kWatchdogTimeout = std::chrono::milliseconds(40);
  spring::clear_interrupt();
  watchdog_timeout_state().store(false, std::memory_order_relaxed);
  const auto start = std::chrono::steady_clock::now();
  {
    const spring::InterruptWatchdog watchdog(kWatchdogTimeout,
                                             mark_interrupt_watchdog_timeout);
    spring::request_interrupt();
    const auto test_deadline = start + std::chrono::seconds(2);
    while (!watchdog_timeout_state().load(std::memory_order_relaxed) &&
           std::chrono::steady_clock::now() < test_deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(watchdog_timeout_state().load(std::memory_order_relaxed));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
  }
  spring::clear_interrupt();
}

} // namespace
