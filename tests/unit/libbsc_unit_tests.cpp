#ifdef LIBBSC_STANDALONE_TEST
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#endif

#include "../support/doctest/doctest.h"
#include <libbsc.h>

#include <algorithm>
#include <array>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

#pragma pack(push, 1)
struct OffsetBlockHeader {
  std::int64_t block_offset;
  signed char record_size;
  signed char sorting_contexts;
};

struct StringArrayBlockHeader {
  signed char record_size;
  signed char sorting_contexts;
};
#pragma pack(pop)

auto make_test_directory() -> std::filesystem::path {
  const std::filesystem::path source_path = std::filesystem::absolute(__FILE__);
  const std::filesystem::path test_root =
      source_path.parent_path().parent_path().parent_path();
  const auto unique_id =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path path = test_root / "vendor" / "update" /
                                     "libbsc" /
                                     ("unit-test-" + std::to_string(unique_id));
  std::filesystem::create_directories(path);
  return path;
}

void remove_test_directory(const std::filesystem::path &path) {
  std::error_code error;
  std::filesystem::remove_all(path, error);
}

auto store_block(const std::array<unsigned char, 4> &data)
    -> std::vector<unsigned char> {
  std::vector<unsigned char> block(data.size() + LIBBSC_HEADER_SIZE);
  const int block_size =
      bsc_store(data.data(), block.data(), static_cast<int>(data.size()));
  if (block_size < LIBBSC_NO_ERROR) {
    throw std::runtime_error("Unable to create libbsc test block.");
  }
  block.resize(static_cast<std::size_t>(block_size));
  return block;
}

constexpr std::size_t kMalformedDataSize = 100;
constexpr std::size_t kBscModeOffset = 2 * sizeof(uint32_t);
constexpr std::size_t kBscCompressedChecksumOffset =
    LIBBSC_HEADER_SIZE - (2 * sizeof(uint32_t));
constexpr std::size_t kBscHeaderChecksumOffset =
    LIBBSC_HEADER_SIZE - sizeof(uint32_t);
constexpr std::size_t kSecondTableWordOffset = 1 + sizeof(uint32_t);
constexpr unsigned kAdlerSumBits = 16U;

auto checksum(std::span<const unsigned char> data) -> uint32_t {
  constexpr uint32_t kAdlerBase = 65521;
  uint32_t sum1 = 1;
  uint32_t sum2 = 0;
  for (const auto byte : data) {
    sum1 = (sum1 + byte) % kAdlerBase;
    sum2 = (sum2 + sum1) % kAdlerBase;
  }
  return (sum2 << kAdlerSumBits) | sum1;
}

void set_header_word(std::vector<unsigned char> &block, std::size_t offset,
                     uint32_t value) {
  std::memcpy(std::span(block).subspan(offset).data(), &value, sizeof(value));
}

auto malformed_block(const std::vector<unsigned char> &payload, uint32_t mode)
    -> std::vector<unsigned char> {
  std::vector<unsigned char> block(LIBBSC_HEADER_SIZE + payload.size());
  std::ranges::copy(payload, block.begin() + LIBBSC_HEADER_SIZE);
  set_header_word(block, 0, static_cast<uint32_t>(block.size()));
  set_header_word(block, 4, kMalformedDataSize);
  set_header_word(block, kBscModeOffset, mode);
  set_header_word(block, kBscCompressedChecksumOffset, checksum(payload));
  set_header_word(block, kBscHeaderChecksumOffset,
                  checksum(std::span(block).first(kBscHeaderChecksumOffset)));
  return block;
}

void write_bytes(std::ofstream &output,
                 const std::vector<unsigned char> &bytes) {
  std::vector<char> serialized(bytes.size());
  if (!bytes.empty()) {
    std::memcpy(serialized.data(), bytes.data(), bytes.size());
  }
  output.write(serialized.data(),
               static_cast<std::streamsize>(serialized.size()));
  if (!output) {
    throw std::runtime_error("Unable to write libbsc test archive.");
  }
}

template <typename T>
void write_object(std::ofstream &output, const T &object) {
  static_assert(std::is_trivially_copyable_v<T>);
  std::array<char, sizeof(T)> serialized{};
  std::memcpy(serialized.data(), &object, sizeof(T));
  output.write(serialized.data(),
               static_cast<std::streamsize>(serialized.size()));
}

void write_offset_archive(
    const std::filesystem::path &path, int declared_blocks,
    const std::vector<std::pair<std::int64_t, std::vector<unsigned char>>>
        &blocks) {
  std::ofstream output(path, std::ios::binary);
  write_object(output, declared_blocks);
  for (const auto &[offset, compressed] : blocks) {
    const OffsetBlockHeader header = {
        .block_offset = offset,
        .record_size = 1,
        .sorting_contexts = LIBBSC_CONTEXTS_FOLLOWING,
    };
    write_object(output, header);
    write_bytes(output, compressed);
  }
  if (!output) {
    throw std::runtime_error("Unable to write libbsc test archive.");
  }
}

void write_string_array_archive(
    const std::filesystem::path &path, int declared_blocks,
    const std::vector<std::vector<unsigned char>> &blocks) {
  std::ofstream output(path, std::ios::binary);
  write_object(output, declared_blocks);
  for (const auto &compressed : blocks) {
    const StringArrayBlockHeader header = {
        .record_size = 1,
        .sorting_contexts = LIBBSC_CONTEXTS_FOLLOWING,
    };
    write_object(output, header);
    write_bytes(output, compressed);
  }
  if (!output) {
    throw std::runtime_error("Unable to write libbsc test archive.");
  }
}

} // namespace

TEST_CASE("libbsc initialization is safe during concurrent decoding") {
  constexpr std::size_t kThreadCount = 4;
  constexpr int kIterations = 8;
  constexpr std::size_t kInputSize = 20000;
  constexpr std::size_t kPeriod = 199;
  std::vector<unsigned char> input(kInputSize, 'A');
  for (std::size_t i = 0; i < input.size(); i += kPeriod) {
    input.at(i) = 'C';
  }
  std::barrier init_start(static_cast<std::ptrdiff_t>(kThreadCount));
  std::array<int, kThreadCount> init_results{};
  std::array<std::thread, kThreadCount> threads;
  for (std::size_t i = 0; i < threads.size(); ++i) {
    threads.at(i) = std::thread([&, i] {
      init_start.arrive_and_wait();
      init_results.at(i) = bsc_init();
    });
  }
  for (auto &thread : threads) {
    thread.join();
  }
  REQUIRE(std::ranges::all_of(
      init_results, [](int result) { return result == LIBBSC_NO_ERROR; }));
  std::vector<unsigned char> compressed(input.size() + LIBBSC_HEADER_SIZE);
  const int compressed_size = bsc_compress(
      input.data(), compressed.data(), static_cast<int>(input.size()), 0, 0);
  REQUIRE(compressed_size > LIBBSC_HEADER_SIZE);
  uint32_t mode = 0;
  std::memcpy(&mode, std::span(compressed).subspan(kBscModeOffset).data(),
              sizeof(mode));
  REQUIRE(mode != 0);

  std::barrier start(static_cast<std::ptrdiff_t>(kThreadCount));
  std::array<bool, kThreadCount> succeeded{};
  for (std::size_t i = 0; i < threads.size(); ++i) {
    threads.at(i) = std::thread([&, i] {
      std::vector<unsigned char> output(input.size());
      start.arrive_and_wait();
      bool ok = true;
      for (int iteration = 0; iteration < kIterations; ++iteration) {
        ok = bsc_init() == LIBBSC_NO_ERROR && ok;
        ok = bsc_decompress(compressed.data(), compressed_size, output.data(),
                            static_cast<int>(output.size())) ==
                 LIBBSC_NO_ERROR &&
             ok && output == input;
      }
      succeeded.at(i) = ok;
    });
  }
  for (auto &thread : threads) {
    thread.join();
  }
  CHECK(std::ranges::all_of(succeeded, [](bool value) { return value; }));
}

TEST_CASE("libbsc rejects malformed stored and compressed blocks") {
  constexpr uint32_t kBwtStaticCoderMode = 33;
  constexpr unsigned char kMaxByteValue =
      std::numeric_limits<unsigned char>::max();
  constexpr std::size_t kOversizedTableBytes = 19;
  REQUIRE(bsc_init() == LIBBSC_NO_ERROR);
  std::vector<std::vector<unsigned char>> blocks;
  blocks.push_back(malformed_block({}, 0));
  blocks.push_back(malformed_block({kMaxByteValue, 0}, kBwtStaticCoderMode));
  blocks.push_back(malformed_block({1, 0}, kBwtStaticCoderMode));
  blocks.push_back(
      malformed_block({1, 0, 0, 0, 0, 0, 0, 0}, kBwtStaticCoderMode));
  blocks.push_back(malformed_block({1, kMaxByteValue}, kBwtStaticCoderMode));
  blocks.push_back(
      malformed_block({2, 0, 0, 0, 0, 0, 0, 0, 0, 0}, kBwtStaticCoderMode));
  std::vector<unsigned char> oversized_table(kOversizedTableBytes, 0);
  oversized_table.at(0) = 2;
  set_header_word(oversized_table, 1, kMalformedDataSize + 1);
  set_header_word(oversized_table, kSecondTableWordOffset, 1);
  blocks.push_back(malformed_block(oversized_table, kBwtStaticCoderMode));

  for (const auto &block : blocks) {
    std::array<unsigned char, kMalformedDataSize> output{};
    CHECK(bsc_decompress(block.data(), static_cast<int>(block.size()),
                         output.data(), static_cast<int>(output.size())) ==
          LIBBSC_DATA_CORRUPT);
    std::array<unsigned char, kMalformedDataSize> inplace{};
    std::ranges::copy(block, inplace.begin());
    CHECK(bsc_decompress(inplace.data(), static_cast<int>(block.size()),
                         inplace.data(), static_cast<int>(inplace.size())) ==
          LIBBSC_DATA_CORRUPT);
  }
}

TEST_CASE("libbsc bounds legacy LZP output and block tables") {
  REQUIRE(bsc_init() == LIBBSC_NO_ERROR);
  constexpr std::size_t kSize = 1024;
  constexpr unsigned char kMatchFlag = 0xf2;
  constexpr unsigned char kLengthChunk = 254;
  constexpr unsigned char kGuard = 0x5a;
  constexpr std::size_t kMatchFlagOffset = 12;
  constexpr std::size_t kLengthChunkCount = 5;
  constexpr unsigned kLzpMinLength = 4;
  constexpr unsigned kLzpHashSize = 10;
  constexpr unsigned kLzpMinLengthShift = 8;
  constexpr unsigned kLzpHashSizeShift = 16;
  constexpr std::size_t kGuardBytes = 32;
  for (const int kind : {0, 1}) {
    std::vector<unsigned char> payload(kSize, 'A');
    if (kind == 0) {
      payload.at(0) = 1;
      payload.at(kMatchFlagOffset) = kMatchFlag;
      std::fill_n(std::next(payload.begin(),
                            static_cast<std::ptrdiff_t>(kMatchFlagOffset + 1)),
                  kLengthChunkCount, kLengthChunk);
      payload.at(kMatchFlagOffset + 1 + kLengthChunkCount) = 0;
    } else {
      payload.at(0) = 2;
      set_header_word(payload, 1, kMalformedDataSize);
      set_header_word(payload, kSecondTableWordOffset,
                      static_cast<uint32_t>(std::numeric_limits<int>::max()));
    }
    std::vector<unsigned char> compressed(kSize + LIBBSC_HEADER_SIZE);
    const int size = bsc_compress(payload.data(), compressed.data(),
                                  static_cast<int>(payload.size()), 0, 0);
    REQUIRE(size > LIBBSC_HEADER_SIZE);
    compressed.resize(static_cast<std::size_t>(size));
    uint32_t mode = 0;
    std::memcpy(&mode, std::span(compressed).subspan(kBscModeOffset).data(),
                sizeof(mode));
    REQUIRE(mode != 0);
    set_header_word(compressed, kBscModeOffset,
                    mode | (kLzpHashSize << kLzpHashSizeShift) |
                        (kLzpMinLength << kLzpMinLengthShift));
    set_header_word(
        compressed, kBscHeaderChecksumOffset,
        checksum(std::span(compressed).first(kBscHeaderChecksumOffset)));

    std::vector<unsigned char> output(kSize + kGuardBytes, kGuard);
    CHECK(bsc_decompress(compressed.data(), size, output.data(),
                         static_cast<int>(kSize)) < LIBBSC_NO_ERROR);
    CHECK(std::ranges::all_of(
        std::span(output).subspan(kSize),
        [](unsigned char value) { return value == kGuard; }));
  }
}

TEST_CASE("libbsc default BWT in-memory round trip") {
  REQUIRE(bsc_init() == LIBBSC_NO_ERROR);

  constexpr std::size_t kInputSize = 100000;
  constexpr std::size_t kPeriod = 199;
  std::vector<unsigned char> input(kInputSize, 'A');
  for (std::size_t i = 0; i < input.size(); i += kPeriod) {
    input.at(i) = 'C';
  }

  std::vector<unsigned char> compressed(input.size() + LIBBSC_HEADER_SIZE);
  const int compressed_size = bsc_compress(
      input.data(), compressed.data(), static_cast<int>(input.size()), 0, 0);
  REQUIRE(compressed_size > LIBBSC_HEADER_SIZE);

  std::vector<unsigned char> output(input.size());
  REQUIRE(bsc_decompress(compressed.data(), compressed_size, output.data(),
                         static_cast<int>(output.size())) == LIBBSC_NO_ERROR);
  CHECK(output == input);
}

TEST_CASE("libbsc legacy LZP round trip") {
  REQUIRE(bsc_init() == LIBBSC_NO_ERROR);
  constexpr std::size_t kInputSize = 100000;
  constexpr std::size_t kPeriod = 199;
  constexpr int kLzpHashSize = 16;
  constexpr int kLzpMinLength = 128;
  std::vector<unsigned char> input(kInputSize, 'A');
  for (std::size_t i = 0; i < input.size(); i += kPeriod) {
    input.at(i) = 'C';
  }
  std::vector<unsigned char> compressed(input.size() + LIBBSC_HEADER_SIZE);
  const int size =
      bsc_compress(input.data(), compressed.data(),
                   static_cast<int>(input.size()), kLzpHashSize, kLzpMinLength);
  REQUIRE(size > LIBBSC_HEADER_SIZE);
  std::vector<unsigned char> output(input.size());
  CHECK(bsc_decompress(compressed.data(), size, output.data(),
                       static_cast<int>(output.size())) == LIBBSC_NO_ERROR);
  CHECK(output == input);
}

TEST_CASE("libbsc legacy readers reject missing complete final blocks") {
  const std::array<unsigned char, 4> first = {'A', 'C', 'G', 'T'};
  const std::vector<unsigned char> compressed = store_block(first);
  const std::filesystem::path directory = make_test_directory();

  const auto offset_archive = directory / "offset.bsc";
  const auto offset_output = directory / "offset.out";
  write_offset_archive(offset_archive, 2, {{0, compressed}});
  CHECK_THROWS_AS(spring::bsc::BSC_decompress(offset_archive.string().c_str(),
                                              offset_output.string().c_str()),
                  std::runtime_error);

  const auto string_archive = directory / "strings.bsc";
  write_string_array_archive(string_archive, 2, {compressed});
  std::array<std::string, 2> strings;
  std::array<uint32_t, 2> lengths = {4, 4};
  CHECK_THROWS_AS(spring::bsc::BSC_str_array_decompress(
                      string_archive.string().c_str(), strings.data(),
                      static_cast<uint32_t>(strings.size()), lengths.data()),
                  std::runtime_error);
  remove_test_directory(directory);
}

TEST_CASE("libbsc offset reader rejects incomplete output coverage") {
  const std::array<unsigned char, 4> first = {'A', 'C', 'G', 'T'};
  const std::array<unsigned char, 4> second = {'T', 'G', 'C', 'A'};
  const std::filesystem::path directory = make_test_directory();
  const auto archive = directory / "gap.bsc";
  const auto output = directory / "gap.out";
  constexpr std::int64_t kSecondBlockOffset = 5;
  write_offset_archive(
      archive, 2,
      {{0, store_block(first)}, {kSecondBlockOffset, store_block(second)}});

  CHECK_THROWS_AS(spring::bsc::BSC_decompress(archive.string().c_str(),
                                              output.string().c_str()),
                  std::runtime_error);
  remove_test_directory(directory);
}

TEST_CASE("libbsc string-array reader rejects incomplete output extent") {
  const std::array<unsigned char, 4> first = {'A', 'C', 'G', 'T'};
  const std::filesystem::path directory = make_test_directory();
  const auto archive = directory / "short-strings.bsc";
  write_string_array_archive(archive, 1, {store_block(first)});
  std::array<std::string, 2> strings;
  std::array<uint32_t, 2> lengths = {4, 4};

  CHECK_THROWS_AS(spring::bsc::BSC_str_array_decompress(
                      archive.string().c_str(), strings.data(),
                      static_cast<uint32_t>(strings.size()), lengths.data()),
                  std::runtime_error);
  remove_test_directory(directory);
}

TEST_CASE("libbsc legacy readers accept complete two-block archives") {
  const std::array<unsigned char, 4> first = {'A', 'C', 'G', 'T'};
  const std::array<unsigned char, 4> second = {'T', 'G', 'C', 'A'};
  const std::filesystem::path directory = make_test_directory();

  const auto offset_archive = directory / "complete-offset.bsc";
  const auto offset_output = directory / "complete-offset.out";
  write_offset_archive(offset_archive, 2,
                       {{0, store_block(first)}, {4, store_block(second)}});
  spring::bsc::BSC_decompress(offset_archive.string().c_str(),
                              offset_output.string().c_str());
  std::ifstream output(offset_output, std::ios::binary);
  const std::string restored((std::istreambuf_iterator<char>(output)),
                             std::istreambuf_iterator<char>());
  CHECK(restored == "ACGTTGCA");
  output.close();

  const auto string_archive = directory / "complete-strings.bsc";
  write_string_array_archive(string_archive, 2,
                             {store_block(first), store_block(second)});
  std::array<std::string, 2> strings;
  std::array<uint32_t, 2> lengths = {4, 4};
  spring::bsc::BSC_str_array_decompress(
      string_archive.string().c_str(), strings.data(),
      static_cast<uint32_t>(strings.size()), lengths.data());
  CHECK(strings.at(0) == "ACGT");
  CHECK(strings.at(1) == "TGCA");
  remove_test_directory(directory);
}
