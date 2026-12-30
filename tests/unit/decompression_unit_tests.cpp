// Unit tests for decompression archive I/O hardening: memory_cursor bounds,
// num_reads_per_block validation, and noise-table initialization.

#include "../support/doctest/doctest.h"
#include "archive_record_reconstruction.h"
#include "decompress_archive_io.h"
#include "io_utils.h"
#include "params.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using spring::compression_params;
using spring::decode_packed_sequence_chunk_bytes;
using spring::memory_cursor;
using spring::resolve_num_reads_per_block;
using spring::set_dec_noise_array;

TEST_CASE("memory_cursor rejects truncated reads without size_t wrap") {
  const std::vector<char> bytes = {'A', 'B', 'C', 'D'};
  memory_cursor cursor(bytes);

  CHECK(cursor.read<char>("byte") == 'A');
  CHECK(cursor.remaining() == 3);

  std::array<char, 3> buf{};
  cursor.read_bytes(buf.data(), buf.size(), "tail");
  CHECK(std::string(buf.data(), buf.size()) == "BCD");
  cursor.ensure_exhausted("fully consumed");

  CHECK_THROWS_AS(cursor.read<char>("past end"), std::runtime_error);

  memory_cursor short_cursor(bytes);
  CHECK_THROWS_AS(short_cursor.read<uint64_t>("too wide"), std::runtime_error);

  memory_cursor leftover(bytes);
  leftover.read<char>("first");
  CHECK_THROWS_AS(leftover.ensure_exhausted("leftover"), std::runtime_error);
}

TEST_CASE("memory_cursor ensure_available survives near-end large counts") {
  constexpr std::size_t kBufferBytes = 8;
  const std::vector<char> bytes(kBufferBytes, 'x');
  memory_cursor cursor(bytes);
  // Exhaust with exact remaining, then any positive count must fail without
  // wrapping offset_ + count.
  std::array<char, kBufferBytes> sink{};
  cursor.read_bytes(sink.data(), sink.size(), "all");
  CHECK(cursor.exhausted());
  CHECK_THROWS_AS(cursor.read_bytes(sink.data(), 1, "one past"),
                  std::runtime_error);
  // Runtime (non-constant) huge count: avoid fortified-memcpy compile-time
  // -Werror=restrict on a literal SIZE_MAX that never reaches memcpy.
  const volatile size_t wrap_bait = SIZE_MAX;
  CHECK_THROWS_AS(cursor.read_bytes(sink.data(), wrap_bait, "wrap bait"),
                  std::runtime_error);
}

TEST_CASE("resolve_num_reads_per_block validates metadata") {
  constexpr int kShortReadsPerBlock = 1000;
  constexpr int kLongReadsPerBlock = 2000;
  constexpr int kPairedReadsPerBlock = 500;
  constexpr int kEvenReadCount = 10;
  compression_params cp;
  cp.encoding.num_reads_per_block = kShortReadsPerBlock;
  cp.encoding.num_reads_per_block_long = kLongReadsPerBlock;
  cp.encoding.paired_end = false;
  cp.read_info.num_reads = kEvenReadCount;

  CHECK(resolve_num_reads_per_block(cp, /*long_mode=*/false) ==
        kShortReadsPerBlock);
  CHECK(resolve_num_reads_per_block(cp, /*long_mode=*/true) ==
        kLongReadsPerBlock);

  cp.encoding.num_reads_per_block = 0;
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.encoding.num_reads_per_block = -1;
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.encoding.num_reads_per_block = kPairedReadsPerBlock;
  cp.encoding.paired_end = true;
  cp.read_info.num_reads = kEvenReadCount + 1;
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.read_info.num_reads = kEvenReadCount;
  CHECK(resolve_num_reads_per_block(cp, false) == kPairedReadsPerBlock);

  // Compression only writes small block sizes; a huge value is corrupt
  // metadata.
  cp.encoding.paired_end = false;
  cp.encoding.num_reads_per_block = std::numeric_limits<int>::max();
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);
}

TEST_CASE("memory_cursor read_string validates the length before allocating") {
  const std::vector<char> bytes = {'A', 'C', 'G', 'T'};
  memory_cursor cursor(bytes);
  std::string value = "previous value";
  cursor.read_string(value, 2, "head");
  CHECK(value == "AC");
  cursor.read_string(value, 0, "empty");
  CHECK(value.empty());
  const volatile size_t huge = SIZE_MAX / 2;
  CHECK_THROWS_AS(cursor.read_string(value, huge, "too long"),
                  std::runtime_error);
  cursor.read_string(value, 2, "tail");
  CHECK(value == "GT");
  cursor.ensure_exhausted("done");
}

TEST_CASE("memory_cursor rejects noise lines without a terminator") {
  const std::vector<char> bytes = {'\n', '0', '\n', '1'};
  memory_cursor cursor(bytes);
  CHECK(cursor.read_line("noise").empty());
  CHECK(cursor.read_line("noise") == "0");
  CHECK_THROWS_AS(static_cast<void>(cursor.read_line("noise")),
                  std::runtime_error);
  const std::vector<char> empty;
  memory_cursor empty_cursor(empty);
  CHECK_THROWS_AS(static_cast<void>(empty_cursor.read_line("noise")),
                  std::runtime_error);
}

TEST_CASE("monolithic ID block counts do not wrap or exceed metadata") {
  constexpr std::size_t kBlockCount = 256;
  constexpr uint32_t kReadsPerBlock = 16'777'216;
  spring::decompression_archive_artifact artifact;
  artifact.files["ids.bsc"] = "";
  const std::array<uint64_t, kBlockCount> lengths{};
  const auto blocks = spring::slice_monolithic_id_blocks(
      artifact, "ids.bsc", lengths, std::numeric_limits<uint32_t>::max(),
      kReadsPerBlock);
  CHECK(blocks.size() == kBlockCount);
  CHECK_THROWS_AS(
      spring::slice_monolithic_id_blocks(artifact, "ids.bsc", lengths, 1, 0),
      std::runtime_error);
  CHECK_THROWS_AS(spring::slice_monolithic_id_blocks(
                      artifact, "ids.bsc", lengths, kBlockCount + 1, 1),
                  std::runtime_error);
  const auto compressed = spring::bsc_compress_bytes({'a', 'b', 'c'});
  artifact.files["ids.bsc"] = std::string(compressed.begin(), compressed.end());
  const std::array<uint64_t, 2> valid_lengths{1, 2};
  const auto valid = spring::slice_monolithic_id_blocks(artifact, "ids.bsc",
                                                        valid_lengths, 2, 1);
  REQUIRE(valid.size() == 2);
  CHECK(valid.at(0) == "a");
  CHECK(valid.at(1) == "bc");
  const std::array<uint64_t, 2> truncated_lengths{1, 3};
  CHECK_THROWS_AS(spring::slice_monolithic_id_blocks(artifact, "ids.bsc",
                                                     truncated_lengths, 2, 1),
                  std::runtime_error);
}

TEST_CASE("reference reads validate bounds before allocating") {
  spring::decompression_archive_artifact artifact;
  const uint64_t packed_size = 1;
  std::vector<char> packed(sizeof(packed_size) + 1, '\0');
  std::memcpy(packed.data(), &packed_size, sizeof(packed_size));
  const auto compressed = spring::bsc_compress_bytes(packed);
  artifact.files["reference.bsc"] =
      std::string(compressed.begin(), compressed.end());
  compression_params cp{};
  cp.read_info.file_len_seq_thr.at(0) = 4;
  const spring::reference_sequence_store reference(artifact, "reference", 1, 1,
                                                   cp);

  CHECK(reference.read({0, 4}) == "AAAA");
  CHECK(reference.read({2, 2}) == "AA");
  CHECK_THROWS_WITH_AS(
      static_cast<void>(
          reference.read({0, std::numeric_limits<uint32_t>::max()})),
      "Corrupt archive: reference read exceeds sequence bounds.",
      std::runtime_error);
  CHECK_THROWS_AS(static_cast<void>(reference.read(
                      {std::numeric_limits<uint64_t>::max(), 1})),
                  std::runtime_error);
  CHECK_THROWS_AS(static_cast<void>(reference.read({4, 0})),
                  std::runtime_error);
}

TEST_CASE("legacy reference rejects excessive declared base counts") {
  spring::decompression_archive_artifact artifact;
  const auto compressed = spring::bsc_compress_bytes(std::vector<char>{0});
  artifact.files["reference.0.bsc"] =
      std::string(compressed.begin(), compressed.end());
  compression_params cp{};
  cp.read_info.legacy_spring = true;
  cp.read_info.file_len_seq_thr.at(0) = std::numeric_limits<uint64_t>::max();
  CHECK_THROWS_WITH_AS(
      spring::reference_sequence_store(artifact, "reference", 1, 1, cp),
      "Corrupt archive: legacy sequence chunk decoded base count mismatch.",
      std::runtime_error);
}

TEST_CASE("set_dec_noise_array zero-fills unset entries") {
  constexpr std::size_t kLastByteValue = std::numeric_limits<uint8_t>::max();
  constexpr std::size_t kByteValueCount = kLastByteValue + 1;
  constexpr std::size_t kUnsetHighByte = 200;
  std::array<std::array<char, kByteValueCount>, kByteValueCount> table{};
  // Poison a slot that must be cleared.
  table.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('9')) = 'Z';
  table.at(static_cast<uint8_t>('X')).at(static_cast<uint8_t>('0')) = 'Z';
  table.at(kLastByteValue).at(kLastByteValue) = 'Z';

  set_dec_noise_array(table);

  CHECK(table.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('0')) ==
        'C');
  CHECK(table.at(static_cast<uint8_t>('T')).at(static_cast<uint8_t>('2')) ==
        'A');
  CHECK(table.at(static_cast<uint8_t>('N')).at(static_cast<uint8_t>('3')) ==
        'T');
  CHECK(table.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('9')) ==
        '\0');
  CHECK(table.at(static_cast<uint8_t>('X')).at(static_cast<uint8_t>('0')) ==
        '\0');
  CHECK(table.at(static_cast<uint8_t>('a')).at(static_cast<uint8_t>('0')) ==
        '\0');
  // High-bit indexes are in-bounds and stay unset (reject path).
  CHECK(table.at(kLastByteValue).at(kLastByteValue) == '\0');
  CHECK(table.at(kUnsetHighByte).at(static_cast<uint8_t>('0')) == '\0');
}

TEST_CASE("decode_packed_sequence_chunk_bytes rejects trailing packed bytes") {
  // One base needs at most one packed byte; an extra trailing byte is corrupt.
  const std::vector<char> packed = {
      static_cast<char>(0x00),
      static_cast<char>(0x00),
  };
  CHECK_THROWS_AS(
      decode_packed_sequence_chunk_bytes(packed, /*encoding_thread_id=*/0,
                                         /*num_bases=*/1,
                                         /*bisulfite_ternary=*/false),
      std::runtime_error);
}

TEST_CASE("decode_packed_sequence_chunk_bytes accepts exact packed length") {
  // 4 bases fill exactly one byte with pack order A,G,C,T (2 bits each).
  const std::vector<char> packed = {static_cast<char>(0b11100100)};
  const std::string decoded = decode_packed_sequence_chunk_bytes(
      packed, /*encoding_thread_id=*/0, /*num_bases=*/4,
      /*bisulfite_ternary=*/false);
  CHECK(decoded.size() == 4);
}

TEST_CASE("decode_packed_sequence_chunk_bytes rejects absurd base counts "
          "as corruption") {
  const std::vector<char> packed = {static_cast<char>(0)};
  for (const bool ternary : {false, true}) {
    // Must be a runtime_error, not a length_error/bad_alloc from reserve().
    CHECK_THROWS_AS(decode_packed_sequence_chunk_bytes(
                        packed, /*encoding_thread_id=*/0,
                        std::numeric_limits<uint64_t>::max(), ternary),
                    std::runtime_error);
  }
}
