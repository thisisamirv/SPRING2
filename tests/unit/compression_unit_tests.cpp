// Compression codecs, storage planning, and related low-level helpers.
#include "../../src/app/command_api.h"
#include "../../src/app/command_internal.h"
#include "../../src/common/bounded_access.h"
#include "../../src/common/hamming_bitset.h"
#include "../../src/common/io_utils.h"
#include "../../src/common/params.h"
#include "../../src/compression/bgzf.h"
#include "../../src/compression/dna_utils.h"
#include "../../src/compression/text_format.h"
#include "../../src/compression/workflow/compression_dispatch.h"
#include "../../src/compression/workflow/storage/compression_storage_disk_space.h"
#include "../../src/compression/workflow/storage/compression_storage_estimator.h"
#include "../../vendor/bits.hpp"
#include "../../vendor/libbsc.h"
#include "../../vendor/libsais.h"
#include "../../vendor/pthash.hpp"
#include "../support/doctest/doctest.h"
#include "compression_storage_types.h"
#include "fs_utils.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <libdeflate.h>
#include <limits>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <zlib.h>

using spring::ARCHIVE_FORMAT_VERSION_V3;
using spring::bgzf_compress_buffer;
using spring::bgzf_eof_block;
using spring::bsc_compress_bytes;
using spring::bsc_decompress_bytes;
using spring::bsc_str_array_compress_bytes;
using spring::build_fasta_layout_block_bytes;
using spring::build_fasta_layout_block_bytes_v3;
using spring::complement_base;
using spring::compress_id_block_bytes;
using spring::decode_fasta_layout_block_bytes;
using spring::extract_gzip_detailed_info;
using spring::fasta_line_segments_are_trivial;
using spring::FastaLineSegments;
using spring::generate_binary_binning_table;
using spring::generate_illumina_binning_table;
using spring::gzip_compress_string;
using spring::read_fastq_block;
using spring::reverse_complement;
using spring::rounded_bitset_size;
using spring::safe_bsc_str_array_decompress_bytes;
namespace detail = spring::detail;

namespace {

constexpr uInt kCrcSeed = 0x12345678U;
constexpr uint32_t kInitialRandomState = 0x12345678U;
constexpr uint32_t kRandomMultiplier = 1664525U;
constexpr uint32_t kRandomIncrement = 1013904223U;
constexpr unsigned kRandomHighByteShift = 24U;
constexpr std::size_t kGzipReadBufferSize = 64;
constexpr std::size_t kGzipHeaderBytes = 10;
constexpr std::size_t kGzipTrailerBytes = 8;
constexpr int kGzipInflateWindowBits = 31;
constexpr std::size_t kGzipFlagsOffset = 3;
constexpr unsigned kByteBits = 8;
constexpr unsigned kByteMask = std::numeric_limits<unsigned char>::max();
constexpr char kGzipOptionalHeaderFlags = 0x1e;
constexpr std::size_t kGzipPayloadSize = 140000;
constexpr std::size_t kGzipHeaderFieldSize = 9000;
constexpr auto kBinaryTruncateMode = static_cast<std::ios::openmode>(
    static_cast<unsigned int>(std::ios::binary) |
    static_cast<unsigned int>(std::ios::trunc));

struct pthash_counting_merger {
  template <typename... Args> void add(const Args &.../*unused*/) {
    calls += static_cast<uint64_t>(sizeof...(Args) == 3);
  }

  uint64_t calls = 0;
};

auto make_test_directory(const char *tag) -> std::filesystem::path {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  // Build with append (not operator+) to avoid a GCC 14 -Warray-bounds false
  // positive on SSO string temporaries under -Werror.
  std::string name = "spring2-compression-io-";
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
  REQUIRE(inflateInit2(&stream, kGzipInflateWindowBits) == Z_OK);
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
  constexpr std::size_t kMaxBgzfBlockBytes = 65536;
  const auto blocks = bgzf_compress_buffer(input, level);
  REQUIRE(blocks.size() > 1);
  std::string decoded;
  for (const auto &block : blocks) {
    CHECK(block.size() <= kMaxBgzfBlockBytes);
    decoded += decompress_gzip_member(block, input.size());
  }
  CHECK(decoded == input);
}

auto read_gzip_until_end(gzFile file,
                         std::array<char, kGzipReadBufferSize> &buffer) -> int {
  while (true) {
    const int count =
        gzread(file, buffer.data(), static_cast<unsigned>(buffer.size()));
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
    const auto byte =
        static_cast<uint8_t>(repetitive ? static_cast<uint32_t>(i % 5)
                                        : state >> kRandomHighByteShift);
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
  for (uInt length = 0; length < data.size(); ++length) {
    const auto unaligned = std::span(data).subspan(1);
    CHECK(crc32(kCrcSeed, unaligned.data(), length) ==
          libdeflate_crc32(kCrcSeed, unaligned.data(), length));
  }
}

TEST_CASE("libdeflate gzip and BGZF round trip at every compression level") {
  std::string input(kGzipPayloadSize, '\0');
  uint32_t state = kInitialRandomState;
  for (std::size_t i = 0; i < input.size() / 2; ++i) {
    state = (state * kRandomMultiplier) + kRandomIncrement;
    input.at(i) = static_cast<char>(state >> kRandomHighByteShift);
  }
  constexpr std::string_view kBases = "ACGT";
  for (std::size_t i = input.size() / 2; i < input.size(); ++i) {
    input.at(i) = kBases.at(i % kBases.size());
  }

  constexpr int kMaxCompressionLevel = 9;
  for (int level = 1; level <= kMaxCompressionLevel; ++level) {
    INFO("compression level ", level);
    const std::string gzip = gzip_compress_string(input, level);
    CHECK(decompress_gzip_member(gzip, input.size()) == input);
    const std::string empty_gzip = gzip_compress_string("", level);
    CHECK(decompress_gzip_member(empty_gzip, 0).empty());
    check_bgzf_round_trip(input, level);
  }
}

TEST_CASE("zlib fast inflate handles zero and nonzero length extra bits") {
  // Fixed-Huffman matches include lengths 3 (zero extra bits) and 12 (one).
  constexpr std::array<Bytef, 29> kCompressed{
      0x73, 0x04, 0x02, 0x64, 0x30, 0x0a, 0x46, 0x81, 0xa3, 0xa3,
      0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3,
      0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0xa3, 0x23, 0x00,
  };
  auto compressed = kCompressed;
  constexpr std::size_t kOutputSize = 552;
  std::vector<Bytef> output(kOutputSize + 1);
  z_stream stream{};
  REQUIRE(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
  stream.next_in = compressed.data();
  stream.avail_in = static_cast<uInt>(compressed.size());
  stream.next_out = output.data();
  stream.avail_out = static_cast<uInt>(output.size());
  const int result = inflate(&stream, Z_FINISH);
  const auto decoded_size = stream.total_out;
  const int end_result = inflateEnd(&stream);
  CHECK(result == Z_STREAM_END);
  CHECK(end_result == Z_OK);
  REQUIRE(decoded_size == kOutputSize);
  CHECK(std::ranges::all_of(std::span(output).first(kOutputSize),
                            [](Bytef value) { return value == 'A'; }));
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
      value = static_cast<char>(state >> kRandomHighByteShift);
    }
    std::string input;
    input.reserve(kPatternBytes);
    while (input.size() < kPatternBytes) {
      input += pattern;
      // A few literals between repeats so block boundaries vary.
      state = (state * kRandomMultiplier) + kRandomIncrement;
      input.push_back(static_cast<char>(state >> kRandomHighByteShift));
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
  constexpr std::size_t kLargeInputSize = std::size_t{2} * 1024U * 1024U;
  std::string input(kLargeInputSize, '\0');
  constexpr std::size_t kPatternMultiplier = 131U;
  constexpr std::size_t kPatternDivisor = 127U;
  std::size_t index = 0;
  for (char &byte : input) {
    byte = static_cast<char>(
        ((index * kPatternMultiplier) + (index / kPatternDivisor)) & kByteMask);
    ++index;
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
  constexpr std::size_t kLargeReadBufferSize = 4096;
  std::array<char, kLargeReadBufferSize> buffer{};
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
  REQUIRE(compressed.size() >= kGzipTrailerBytes);
  flip_low_bit(compressed, compressed.size() - kGzipTrailerBytes);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::array<char, kGzipReadBufferSize> buffer{};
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
  header = member.substr(0, kGzipHeaderBytes);
  header.at(kGzipFlagsOffset) = kGzipOptionalHeaderFlags;
  header.append("\x03\x00xyz", sizeof("\x03\x00xyz") - 1);
  header.append(kGzipHeaderFieldSize, 'n');
  header.push_back('\0');
  header.append(kGzipHeaderFieldSize, 'c');
  header.push_back('\0');
  std::vector<Bytef> header_bytes(header.size());
  std::memcpy(header_bytes.data(), header.data(), header.size());
  const uLong header_crc =
      crc32(0, header_bytes.data(), static_cast<uInt>(header_bytes.size()));
  header.push_back(static_cast<char>(header_crc & kByteMask));
  header.push_back(static_cast<char>((header_crc >> kByteBits) & kByteMask));
  return header + member.substr(kGzipHeaderBytes);
}

} // namespace

TEST_CASE("zlib gzip input handles optional headers and header CRC") {
  const auto dir = make_test_directory("gzip-header");
  std::filesystem::create_directories(dir);
  const auto path = dir / "header.gz";
  const std::string payload = "gzip optional header test";
  const std::string member = gzip_compress_string(payload, 1);
  REQUIRE(member.size() >= kGzipHeaderBytes);
  std::string header;
  const std::string compressed = optional_header_gzip_member(member, header);
  {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.write(compressed.data(),
                      static_cast<std::streamsize>(compressed.size())));
  }
  gzFile file = gzopen(path.string().c_str(), "rb");
  REQUIRE(file != nullptr);
  std::array<char, kGzipReadBufferSize> buffer{};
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
  REQUIRE(member.size() >= kGzipHeaderBytes);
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
  std::array<char, kGzipReadBufferSize> buffer{};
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
  CHECK_THROWS_AS(bsc_decompress_bytes(compressed, input.size() - 1),
                  std::runtime_error);
}

TEST_CASE(
    "flat BSC string-array decoding respects bounds and malformed input") {
  std::array<std::string, 3> input{"AC", "", "GT"};
  const std::array<uint32_t, 3> lengths{2, 0, 2};
  const auto compressed =
      bsc_str_array_compress_bytes(input.data(), 3, lengths.data());
  const std::string_view bytes(compressed.data(), compressed.size());
  CHECK(spring::bsc_str_array_decompress_flat_bytes(bytes, "test", 4) ==
        "ACGT");
  CHECK_THROWS_AS(spring::bsc_str_array_decompress_flat_bytes(bytes, "test", 3),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::bsc_str_array_decompress_flat_bytes(
                      bytes.substr(0, bytes.size() - 1), "test", 4),
                  std::runtime_error);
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
    value = kBases.at((state >> kRandomHighByteShift) & 3U);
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
  constexpr std::size_t kInputBytes = 64;
  std::array<unsigned char, kInputBytes> data{};
  uint32_t state = kLcgSeed;
  for (unsigned char &value : data) {
    state = (state * kLcgMultiplier) + kLcgIncrement;
    value = static_cast<unsigned char>(state >> kRandomHighByteShift);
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
  constexpr int32_t kMaxBlocks = 40;
  constexpr uint32_t kInputAlphabetMask = 7U;
  uint32_t state = kSeed;
  // Block counts straddle the 8- and 16-way kernels and their remainders.
  for (int32_t blocks = 1; blocks <= kMaxBlocks; ++blocks) {
    for (const int32_t tail : {1, 2, 3, 31, 32, 33, 63, 64}) {
      const int32_t length = (kRate * (blocks - 1)) + tail;
      INFO("blocks ", blocks, " length ", length);
      std::vector<uint8_t> input(static_cast<size_t>(length));
      for (uint8_t &value : input) {
        state = (state * kMultiplier) + kIncrement;
        value = static_cast<uint8_t>((state >> kRandomHighByteShift) &
                                     kInputAlphabetMask);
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
        (i % kPeriod) < (kPeriod / 2) ? (state >> kRandomHighByteShift)
                                      : (i >> 3U));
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
  constexpr std::size_t kInputBytes = 256;
  const std::array<std::array<int, 2>, 5> settings{
      std::array<int, 2>{15, 72}, std::array<int, 2>{16, 4},
      std::array<int, 2>{16, 16}, std::array<int, 2>{17, 128},
      std::array<int, 2>{0, 128},
  };
  std::array<unsigned char, kInputBytes> input{};
  std::array<unsigned char, kInputBytes + LIBBSC_HEADER_SIZE> output{};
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
                                  1, decoded);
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
      std::string_view(restored_bytes.data(), restored_bytes.size()), 3,
      decoded);
  REQUIRE(decoded.size() == 3);
  CHECK(decoded.at(0) == segments.at(0));
  CHECK(decoded.at(1) == segments.at(1));
  CHECK(decoded.at(2) == segments.at(2));
  CHECK(fasta_line_segments_are_trivial(decoded.at(0), kWrapWidth));
  CHECK_FALSE(fasta_line_segments_are_trivial(decoded.at(1), 200));
  CHECK(fasta_line_segments_are_trivial(decoded.at(2), 0));
}

TEST_CASE("FASTA layout format 3 supports more than 65535 segments") {
  constexpr std::size_t kSegmentCount = 70000;
  FastaLineSegments segments(1);
  segments.at(0).assign(kSegmentCount, 4);
  const auto bytes = build_fasta_layout_block_bytes_v3(segments, 0, 1);
  FastaLineSegments decoded;
  decode_fasta_layout_block_bytes(std::string_view(bytes.data(), bytes.size()),
                                  1, decoded, ARCHIVE_FORMAT_VERSION_V3);
  CHECK(decoded == segments);
}

TEST_CASE("FASTA layout rejects a truncated 32-bit segment count") {
  const std::string bytes("\xff\xff\xff\xff", 4);
  FastaLineSegments decoded;
  CHECK_THROWS_AS(decode_fasta_layout_block_bytes(bytes, 1, decoded,
                                                  ARCHIVE_FORMAT_VERSION_V3),
                  std::runtime_error);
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
  constexpr int kTokenPairCount = 256;
  constexpr std::size_t kCharactersPerPair = 2;
  std::string id;
  id.reserve(kTokenPairCount * kCharactersPerPair);
  for (int i = 0; i < kTokenPairCount; ++i) {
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
           kGzipHeaderBytes,
           kGzipHeaderBytes +
               ((compressed.size() - kGzipHeaderBytes - kGzipTrailerBytes) / 2),
           compressed.size() - kGzipTrailerBytes,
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
  constexpr std::size_t kLastByte = std::numeric_limits<uint8_t>::max();
  constexpr std::size_t kByteValues = kLastByte + 1;
  constexpr int kLowQuality = 20;
  constexpr int kHighQuality = 40;
  std::array<char, kByteValues> illumina{};
  generate_illumina_binning_table(illumina.data());
  CHECK(illumina.at(127) == static_cast<char>(33 + 40));
  CHECK(illumina.at(kLastByte) == static_cast<char>(33 + 40));

  std::array<char, kByteValues> binary{};
  generate_binary_binning_table(binary.data(), kLowQuality, kHighQuality, 2);
  CHECK(binary.at(0) == static_cast<char>(33 + 2));
  CHECK(binary.at(kLastByte) == static_cast<char>(33 + 40));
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

TEST_CASE("limb Hamming matches bitset XOR+count for DNA masks") {
  constexpr size_t kMaskBits = 256;
  constexpr size_t kMaskWidth = 200;
  constexpr size_t kMaskedDiffFirst = 10;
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
  spring::at(ref, kMaskedDiffFirst) = true;
  spring::at(read, kMaskedDiffFirst) = false;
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
  constexpr size_t kReferencePeriod = 3;
  constexpr size_t kReadPeriod = 5;
  constexpr size_t kMaskPeriod = 7;
  std::bitset<kBits> ref;
  std::bitset<kBits> read;
  std::bitset<kBits> length_mask;
  for (size_t bit = 0; bit < kBits; ++bit) {
    spring::at(ref, bit) = bit % kReferencePeriod == 0;
    spring::at(read, bit) = bit % kReadPeriod == 0;
    spring::at(length_mask, bit) = bit % kMaskPeriod != 0;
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
  constexpr uint64_t kMaxWidth = 16;
  constexpr size_t kValuesPerGroup = 8;
  for (uint64_t width = 1; width <= kMaxWidth; ++width) {
    const uint64_t mask = (uint64_t{1} << width) - 1;
    for (const size_t size : {
             size_t{0},
             kValuesPerGroup - 1,
             kValuesPerGroup,
             kValuesPerGroup + 1,
             (2 * kValuesPerGroup) - 1,
             2 * kValuesPerGroup,
             (2 * kValuesPerGroup) + 1,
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
      CHECK(count == size - (size % kValuesPerGroup));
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
  constexpr std::size_t kKeyCount = 4096;
  std::vector<uint64_t> keys(kKeyCount);
  for (uint64_t i = 0; i < keys.size(); ++i) {
    keys.at(static_cast<std::size_t>(i)) = i;
  }

  const auto dir = make_test_directory("pthash-small-pair-buffer");
  pthash::build_configuration config;
  config.tmp_dir = dir.string();

  const auto table_size = static_cast<uint64_t>(
      static_cast<double>(keys.size()) / pthash::constants::load_factor);
  const uint64_t bitmap_taken_bytes =
      sizeof(uint64_t) * essentials::words_for(table_size);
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

TEST_CASE("text format checksum can be removed after a quality change") {
  spring::text_format_recorder recorder;
  recorder.configure(false, false, true);
  for (const char *line : {"@r", "AC", "+", "II"}) {
    recorder.note_line(line, true);
    if (*line == '+') {
      recorder.note_plus_line(line, "@r");
    }
  }
  const auto encoded = recorder.serialize(true);
  const std::string original(encoded.begin(), encoded.end());
  const auto adjusted = spring::text_format_without_checksum(original);
  spring::text_format_restorer before(original, false, false);
  spring::text_format_restorer after(adjusted, false, false);
  const std::string changed = "@r\nAC\n+\n!!\n";
  CHECK(before.restore(changed) == changed);
  CHECK_FALSE(before.matches_original());
  CHECK(after.restore(changed) == changed);
  CHECK(after.matches_original());
  CHECK_THROWS_AS(spring::text_format_without_checksum("broken"),
                  std::runtime_error);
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
  constexpr uint8_t kVarintContinuationWithMaxPayload = UINT8_MAX;
  const auto record = [](const std::initializer_list<uint8_t> tail) {
    constexpr std::size_t kHeaderBytes = 15;
    std::string bytes(kHeaderBytes, '\0');
    bytes.at(0) = 1;
    bytes.at(3) = 4;
    std::ranges::transform(tail, std::back_inserter(bytes), [](uint8_t byte) {
      return static_cast<char>(byte);
    });
    return bytes;
  };
  const auto reject = [](const std::string &bytes) {
    CHECK_THROWS_AS((void)spring::text_format_restorer(bytes, false, false),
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
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      0x01,
      0,
  }));                          // Plus line addition overflows.
  reject(record({0, 0, 0, 0})); // Trailing bytes.
  reject(record({
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      kVarintContinuationWithMaxPayload,
      0x02,
  })); // A varint larger than uint64_t.
}

namespace {
constexpr uint64_t kHundredMiB = 100ULL * 1024ULL * 1024ULL;
} // namespace

// Compression storage planning tests.

namespace {
constexpr double kBytesPerGiB = 1024.0 * 1024.0 * 1024.0;
constexpr double kGenerousMemoryBudgetGiB = 1024.0;

auto sample_asset_path(const std::string &name) -> std::string {
#ifdef UNIT_TEST_ASSET_DIR
  return (std::filesystem::path(UNIT_TEST_ASSET_DIR) / name).generic_string();
#else
  return (std::filesystem::path("..") / ".." / "data" / "fixtures" / name)
      .generic_string();
#endif
}

auto bytes_to_gib(const uint64_t bytes) -> double {
  return static_cast<double>(bytes) / kBytesPerGiB;
}

} // namespace

TEST_CASE("Compression storage plan uses peak intermediate memory margin") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan baseline_plan =
      spring::build_compression_storage_plan(input_paths,
                                             kGenerousMemoryBudgetGiB);

  CHECK(baseline_plan.estimated_input_bytes > 0);
  CHECK(baseline_plan.estimated_peak_intermediate_bytes >
        baseline_plan.estimated_input_bytes);
  CHECK(baseline_plan.safety_margin_bytes > 0);
  CHECK(baseline_plan.required_peak_memory_bytes >
        baseline_plan.estimated_peak_intermediate_bytes);

  const uint64_t one_mebibyte = 1024ULL * 1024ULL;
  REQUIRE(baseline_plan.required_peak_memory_bytes > one_mebibyte);

  const spring::compression_storage_plan below_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes -
                                    one_mebibyte));
  CHECK(below_threshold_plan.selected_path ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan above_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes +
                                    one_mebibyte));
  CHECK(above_threshold_plan.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage route override bypasses auto planner") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan tiny_budget_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK(tiny_budget_memory.selected_path ==
        spring::compression_storage_path::memory_path);

  const spring::compression_storage_plan huge_budget_disk =
      spring::build_compression_storage_plan(
          input_paths, kGenerousMemoryBudgetGiB,
          spring::CompressionStorageRoute::disk);
  CHECK(huge_budget_disk.selected_path ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.reordering ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.encoding ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.quality_id ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.stream_compression ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.archive_staging ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan forced_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK_FALSE(forced_memory.stages.requires_disk_workspace());
  CHECK(forced_memory.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Automatic storage planning allocates stages independently") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = kHundredMiB,
      .available_memory_bytes = 750 * mib,
  };
  const auto mixed =
      spring::build_compression_storage_plan_from_resources(resources);

  CHECK(mixed.automatic);
  CHECK(mixed.estimated_archive_size_bytes < mixed.estimated_input_bytes);
  CHECK(mixed.stage_disk_estimates.preprocessing_bytes > 0);
  CHECK(mixed.stage_input_estimates.preprocessing_bytes == kHundredMiB);
  CHECK(mixed.stage_input_estimates.reordering_bytes == kHundredMiB);
  CHECK(mixed.stage_input_estimates.encoding_bytes == kHundredMiB);
  CHECK(mixed.stage_input_estimates.quality_id_bytes == kHundredMiB);
  CHECK(mixed.stage_input_estimates.stream_compression_bytes == kHundredMiB);
  CHECK(mixed.stage_input_estimates.archive_staging_bytes == kHundredMiB);
  CHECK(mixed.stage_memory_estimates.preprocessing_bytes == 456 * mib);
  CHECK(mixed.stage_memory_estimates.reordering_bytes == 756 * mib);
  CHECK(mixed.stage_memory_estimates.encoding_bytes == 656 * mib);
  CHECK(mixed.stage_memory_estimates.quality_id_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.stream_compression_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.archive_staging_bytes == 456 * mib);
  CHECK(mixed.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.reordering == spring::compression_storage_path::disk_path);
  CHECK(mixed.stages.encoding == spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.quality_id ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.stream_compression ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.archive_staging ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.selected_path == spring::compression_storage_path::disk_path);

  const auto all_memory =
      spring::build_compression_storage_plan_from_resources({
          .estimated_input_bytes = kHundredMiB,
          .available_memory_bytes = 1012 * mib,
      });
  CHECK_FALSE(all_memory.stages.requires_disk_workspace());
  CHECK(all_memory.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Archive size estimates use compressed and plain input sizes") {
  constexpr uint64_t kib = 1024ULL;
  constexpr uint64_t mib = 1024ULL * kib;
  constexpr uint64_t kExpectedArchiveOverhead = uint64_t{64} * kib;
  constexpr uint64_t kCompressedInputRatioNumerator = 7;
  constexpr uint64_t kCompressedInputRatioDenominator = 10;

  CHECK(spring::estimate_archive_output_size_bytes(kHundredMiB) ==
        (uint64_t{50} * mib) + kExpectedArchiveOverhead);
  CHECK(spring::estimate_archive_output_size_bytes(kHundredMiB,
                                                   uint64_t{20} * mib, 0) ==
        (uint64_t{14} * mib) + kExpectedArchiveOverhead);
  CHECK(spring::estimate_archive_output_size_bytes(
            kHundredMiB, uint64_t{20} * mib, uint64_t{40} * mib) ==
        (uint64_t{34} * mib) + kExpectedArchiveOverhead);
  const uint64_t maximum = std::numeric_limits<uint64_t>::max();
  const uint64_t scaled_maximum =
      ((maximum / kCompressedInputRatioDenominator) *
       kCompressedInputRatioNumerator) +
      (((maximum % kCompressedInputRatioDenominator) *
        kCompressedInputRatioNumerator) /
       kCompressedInputRatioDenominator);
  CHECK(spring::estimate_archive_output_size_bytes(maximum, maximum, 0) ==
        scaled_maximum + kExpectedArchiveOverhead);

  const auto gzip_fixture = sample_asset_path("fixture_10_R1.fastq.gz");
  const uint64_t gzip_bytes = std::filesystem::file_size(gzip_fixture);
  const auto archive_sizes =
      spring::estimate_compression_archive_input_sizes({gzip_fixture}, nullptr);
  CHECK(archive_sizes.gzip_compressed_bytes == gzip_bytes);
  CHECK(archive_sizes.plain_bytes == 0);
}

TEST_CASE("Automatic storage rechecks oversized stage inputs") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t kModerateStageInput = uint64_t{200} * mib;
  constexpr uint64_t kLargeStageInput = uint64_t{2} * mib * mib;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = kHundredMiB,
      .available_memory_bytes = uint64_t{750} * mib,
  };
  auto plan = spring::build_compression_storage_plan_from_resources(resources);

  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, kModerateStageInput));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes ==
        kModerateStageInput);

  CHECK(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, kLargeStageInput));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes ==
        kLargeStageInput);
  CHECK(plan.stage_disk_estimates.preprocessing_bytes == kLargeStageInput);
}

TEST_CASE(
    "Automatic stage recheck reacts to reduced memory without larger input") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t kAvailableMiB = 1024;
  auto plan = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = kHundredMiB,
      .available_memory_bytes = kAvailableMiB * mib,
  });
  REQUIRE(plan.stages.preprocessing ==
          spring::compression_storage_path::memory_path);
  plan.available_memory_bytes = kHundredMiB;
  CHECK(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, kHundredMiB));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
}

TEST_CASE("Explicit storage routes bypass input-size estimation") {
  const spring::string_list nonexistent_input = {
      "missing-compression-estimator-input.fastq",
  };
  const auto memory_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::memory);
  CHECK(memory_plan.estimated_input_bytes == 0);
  CHECK(memory_plan.selected_path ==
        spring::compression_storage_path::memory_path);
  auto explicit_memory_plan = memory_plan;
  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      explicit_memory_plan, spring::compression_stage::preprocessing,
      std::numeric_limits<uint64_t>::max()));
  CHECK(explicit_memory_plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);

  auto disk_estimates_plan = memory_plan;
  spring::initialize_compression_disk_space_estimates(
      disk_estimates_plan, {sample_asset_path("fixture_4.fastq")}, nullptr);
  CHECK(disk_estimates_plan.disk_space_estimates_initialized);
  CHECK(disk_estimates_plan.estimated_archive_size_bytes >
        disk_estimates_plan.estimated_input_bytes);

  const auto disk_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::disk);
  CHECK(disk_plan.estimated_input_bytes == 0);
  CHECK(disk_plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE(
    "Compression storage auto route treats unknown memory as unavailable") {
  for (const uint64_t input_bytes :
       {uint64_t{0}, uint64_t{1}, uint64_t{1024} << 20U}) {
    const auto plan = spring::build_compression_storage_plan_from_resources(
        {.estimated_input_bytes = input_bytes, .available_memory_bytes = 0});
    CHECK(plan.available_memory_bytes == 0);
    CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  }

  const auto rounded_to_zero = spring::build_compression_storage_plan(
      {sample_asset_path("fixture_4.fastq")}, bytes_to_gib(1) / 2);
  CHECK(rounded_to_zero.available_memory_bytes == 0);
  CHECK(rounded_to_zero.selected_path ==
        spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression storage auto route includes the full safety margin") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t kTransitionInputBytes = 256 * mib;
  constexpr uint64_t minimum_peak_bytes = 896 * mib;
  constexpr uint64_t transition_peak_bytes = 1792 * mib;
  constexpr uint64_t larger_peak_bytes = 3584 * mib;
  constexpr uint64_t kMinimumInputMiB = 128;
  constexpr uint64_t kLargerInputMiB = 512;
  constexpr uint64_t kRoundedPeakIncrement = 7;
  uint64_t input_bytes = kMinimumInputMiB * mib;
  uint64_t required_bytes = minimum_peak_bytes;

  SUBCASE("minimum safety margin") {}
  SUBCASE("exact transition to peak-based safety margin") {
    input_bytes = kTransitionInputBytes;
    required_bytes = transition_peak_bytes;
  }
  SUBCASE("one byte above the safety margin transition") {
    input_bytes = kTransitionInputBytes + 1;
    required_bytes = transition_peak_bytes + kRoundedPeakIncrement;
  }
  SUBCASE("peak-based safety margin") {
    input_bytes = kLargerInputMiB * mib;
    required_bytes = larger_peak_bytes;
  }

  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes - 1,
  });
  CHECK(below.required_peak_memory_bytes == required_bytes);
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes,
  });
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);

  const auto above = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes + 1,
  });
  CHECK(above.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage explicit routes override resource boundaries") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t kInputBytes = 128 * mib;
  constexpr uint64_t minimum_peak_bytes = 1152 * mib;
  for (const uint64_t available_bytes : {
           uint64_t{0},
           uint64_t{1},
           minimum_peak_bytes - 1,
           minimum_peak_bytes,
           minimum_peak_bytes + 1,
       }) {
    const auto memory = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = kInputBytes,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::memory);
    CHECK(memory.selected_path ==
          spring::compression_storage_path::memory_path);
    CHECK(memory.available_memory_bytes == available_bytes);

    const auto disk = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = kInputBytes,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::disk);
    CHECK(disk.selected_path == spring::compression_storage_path::disk_path);
    CHECK(disk.required_peak_memory_bytes == memory.required_peak_memory_bytes);
  }
}

TEST_CASE("Grouped compression planning accounts for additional memory") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t kAvailableGiB = 8;
  constexpr uint64_t kMiBPerGiB = 1024;
  constexpr uint64_t primary_bytes = 128 * mib;
  constexpr uint64_t secondary_bytes = 64 * mib;
  spring::compression_storage_resources resources{
      .estimated_input_bytes = primary_bytes + secondary_bytes,
      .available_memory_bytes = kAvailableGiB * kMiBPerGiB * mib,
      .grouped_primary_bytes = primary_bytes,
      .grouped_secondary_bytes = secondary_bytes,
      .grouped = true,
      .shared_order = true,
  };
  const auto shared =
      spring::build_compression_storage_plan_from_resources(resources);
  REQUIRE(shared.estimated_grouped_memory_bytes > 0);
  REQUIRE(shared.estimated_grouped_disk_bytes > 0);
  resources.shared_order = false;
  const auto grouped =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(shared.required_peak_memory_bytes > grouped.required_peak_memory_bytes);
  resources.grouped = false;
  const auto standard =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(grouped.required_peak_memory_bytes >
        standard.required_peak_memory_bytes);
  resources.grouped = true;
  resources.shared_order = true;
  resources.available_memory_bytes = shared.required_peak_memory_bytes - 1;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::disk_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::memory)
            .selected_path == spring::compression_storage_path::memory_path);
  resources.available_memory_bytes = shared.required_peak_memory_bytes;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::memory_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::disk)
            .selected_path == spring::compression_storage_path::disk_path);
  resources.estimated_input_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_primary_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_secondary_bytes = std::numeric_limits<uint64_t>::max();
  resources.available_memory_bytes = std::numeric_limits<uint64_t>::max() - 1;
  const auto saturated =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(saturated.required_peak_memory_bytes ==
        std::numeric_limits<uint64_t>::max());
  CHECK(saturated.selected_path == spring::compression_storage_path::disk_path);

  const std::string fixture = sample_asset_path("fixture_4.fastq");
  const spring::grouped_compression_inputs inputs{
      .secondary_paths = {fixture},
      .shared_order = true,
  };
  const auto file_plan = spring::build_compression_storage_plan(
      {fixture}, kGenerousMemoryBudgetGiB,
      spring::CompressionStorageRoute::automatic, &inputs);
  CHECK(file_plan.estimated_input_bytes ==
        2 * spring::estimate_total_input_size_bytes({fixture}));
  CHECK(file_plan.estimated_grouped_memory_bytes > 0);
}

TEST_CASE("Compression storage zero input still reserves the safety margin") {
  constexpr uint64_t minimum_margin = 256ULL * 1024ULL * 1024ULL;
  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = 0,
      .available_memory_bytes = minimum_margin - 1,
  });
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources(
      {.estimated_input_bytes = 0, .available_memory_bytes = minimum_margin});
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage saturated estimates cannot wrap into memory") {
  constexpr uint64_t maximum = std::numeric_limits<uint64_t>::max();
  uint64_t input_bytes = maximum;
  SUBCASE("peak intermediate multiplication overflows") {}
  SUBCASE("only the combined memory requirement overflows") {
    input_bytes = maximum / 4;
  }
  const auto plan = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = maximum - 1,
  });
  CHECK(plan.required_peak_memory_bytes == maximum);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression workspace dir honors --tmp-dir/-w override") {
  const std::filesystem::path archive = "outdir/sample.sp";
  const auto default_work =
      spring::resolve_compression_workspace_dir(archive, "", ".work-tmp");
  CHECK(default_work == std::filesystem::path("outdir/sample.sp.work-tmp"));

  const auto overridden = spring::resolve_compression_workspace_dir(
      archive, "/dev/shm", ".work-tmp");
  CHECK(overridden.parent_path() == std::filesystem::path("/dev/shm"));
  CHECK(overridden.filename().string().starts_with("sample.sp."));
  CHECK(overridden.filename().string().ends_with(".work-tmp"));

  const auto grouped = spring::resolve_compression_workspace_dir(
      archive, "/tmp/spring-work", ".grouped-tmp");
  CHECK(grouped.parent_path() == std::filesystem::path("/tmp/spring-work"));
  CHECK(grouped.filename().string().ends_with(".grouped-tmp"));

  // The same archive file name in different directories must not share a
  // workspace inside one --tmp-dir.
  const auto other = spring::resolve_compression_workspace_dir(
      "elsewhere/sample.sp", "/dev/shm", ".work-tmp");
  CHECK(other != overridden);
  CHECK(spring::resolve_compression_workspace_dir(archive, "/dev/shm",
                                                  ".work-tmp") == overridden);
}

// Compression workflow memory and disk policy tests.
TEST_CASE("rounded_bitset_size rejects zero encoded bits") {
  constexpr std::size_t kBitsetStep = 64;
  CHECK_THROWS_AS((void)rounded_bitset_size(0), std::runtime_error);
  CHECK(rounded_bitset_size(1) == kBitsetStep);
  CHECK(rounded_bitset_size(kBitsetStep) == kBitsetStep);
  CHECK(rounded_bitset_size(kBitsetStep + 1) == 2 * kBitsetStep);
}
