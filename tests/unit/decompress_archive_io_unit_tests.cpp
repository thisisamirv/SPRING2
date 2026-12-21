// Unit tests for decompress archive I/O hardening: memory_cursor bounds,
// num_reads_per_block validation, and noise-table initialization.

#include "../support/doctest.h"
#include "decompress_archive_io.h"
#include "params.h"
#include <array>
#include <cstddef>
#include <cstdint>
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
  const std::vector<char> bytes(8, 'x');
  memory_cursor cursor(bytes);
  // Exhaust with exact remaining, then any positive count must fail without
  // wrapping offset_ + count.
  std::array<char, 8> sink{};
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
  compression_params cp;
  cp.encoding.num_reads_per_block = kShortReadsPerBlock;
  cp.encoding.num_reads_per_block_long = kLongReadsPerBlock;
  cp.encoding.paired_end = false;
  cp.read_info.num_reads = 10;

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
  cp.read_info.num_reads = 11; // odd
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.read_info.num_reads = 10;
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

TEST_CASE("set_dec_noise_array zero-fills unset entries") {
  std::array<std::array<char, 256>, 256> table{};
  // Poison a slot that must be cleared.
  table.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('9')) = 'Z';
  table.at(static_cast<uint8_t>('X')).at(static_cast<uint8_t>('0')) = 'Z';
  table.at(255).at(255) = 'Z';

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
  CHECK(table.at(255).at(255) == '\0');
  CHECK(table.at(200).at(static_cast<uint8_t>('0')) == '\0');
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
