// Unit tests for decompress archive I/O hardening: memory_cursor bounds,
// num_reads_per_block validation, and noise-table initialization.

#include "../support/doctest.h"

#include "decompress_archive_io.h"
#include "params.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using namespace spring;

TEST_CASE("memory_cursor rejects truncated reads without size_t wrap") {
  const std::vector<char> bytes = {'A', 'B', 'C', 'D'};
  memory_cursor cursor(bytes);

  CHECK(cursor.read<char>("byte") == 'A');
  CHECK(cursor.remaining() == 3);

  char buf[3]{};
  cursor.read_bytes(buf, 3, "tail");
  CHECK(std::string(buf, 3) == "BCD");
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
  char sink[8]{};
  cursor.read_bytes(sink, 8, "all");
  CHECK(cursor.exhausted());
  CHECK_THROWS_AS(cursor.read_bytes(sink, 1, "one past"), std::runtime_error);
  // Runtime (non-constant) huge count: avoid fortified-memcpy compile-time
  // -Werror=restrict on a literal SIZE_MAX that never reaches memcpy.
  volatile size_t wrap_bait = SIZE_MAX;
  CHECK_THROWS_AS(cursor.read_bytes(sink, wrap_bait, "wrap bait"),
                  std::runtime_error);
}

TEST_CASE("resolve_num_reads_per_block validates metadata") {
  compression_params cp;
  cp.encoding.num_reads_per_block = 1000;
  cp.encoding.num_reads_per_block_long = 2000;
  cp.encoding.paired_end = false;
  cp.read_info.num_reads = 10;

  CHECK(resolve_num_reads_per_block(cp, /*long_mode=*/false) == 1000);
  CHECK(resolve_num_reads_per_block(cp, /*long_mode=*/true) == 2000);

  cp.encoding.num_reads_per_block = 0;
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.encoding.num_reads_per_block = -1;
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.encoding.num_reads_per_block = 500;
  cp.encoding.paired_end = true;
  cp.read_info.num_reads = 11; // odd
  CHECK_THROWS_AS((void)resolve_num_reads_per_block(cp, false),
                  std::runtime_error);

  cp.read_info.num_reads = 10;
  CHECK(resolve_num_reads_per_block(cp, false) == 500);
}

TEST_CASE("set_dec_noise_array zero-fills unset entries") {
  std::array<std::array<char, 256>, 256> table{};
  // Poison a slot that must be cleared.
  table[static_cast<uint8_t>('A')][static_cast<uint8_t>('9')] = 'Z';
  table[static_cast<uint8_t>('X')][static_cast<uint8_t>('0')] = 'Z';
  table[255][255] = 'Z';

  set_dec_noise_array(table);

  CHECK(table[static_cast<uint8_t>('A')][static_cast<uint8_t>('0')] == 'C');
  CHECK(table[static_cast<uint8_t>('T')][static_cast<uint8_t>('2')] == 'A');
  CHECK(table[static_cast<uint8_t>('N')][static_cast<uint8_t>('3')] == 'T');
  CHECK(table[static_cast<uint8_t>('A')][static_cast<uint8_t>('9')] == '\0');
  CHECK(table[static_cast<uint8_t>('X')][static_cast<uint8_t>('0')] == '\0');
  CHECK(table[static_cast<uint8_t>('a')][static_cast<uint8_t>('0')] == '\0');
  // High-bit indexes are in-bounds and stay unset (reject path).
  CHECK(table[255][255] == '\0');
  CHECK(table[200][static_cast<uint8_t>('0')] == '\0');
}

TEST_CASE("decode_packed_sequence_chunk_bytes rejects trailing packed bytes") {
  // One base needs at most one packed byte; an extra trailing byte is corrupt.
  const std::vector<char> packed = {static_cast<char>(0x00),
                                    static_cast<char>(0x00)};
  CHECK_THROWS_AS(
      decode_packed_sequence_chunk_bytes(packed, /*tid=*/0,
                                         /*num_bases=*/1,
                                         /*bisulfite_ternary=*/false),
      std::runtime_error);
}

TEST_CASE("decode_packed_sequence_chunk_bytes accepts exact packed length") {
  // 4 bases fill exactly one byte with pack order A,G,C,T (2 bits each).
  const std::vector<char> packed = {static_cast<char>(0b11100100)};
  const std::string decoded = decode_packed_sequence_chunk_bytes(
      packed, /*tid=*/0, /*num_bases=*/4, /*bisulfite_ternary=*/false);
  CHECK(decoded.size() == 4);
}
