// Unit tests for quality/id reorder hardening and dict-range clamps.

#include "../support/doctest.h"

#include "bitset_dictionary.h"
#include "params.h"
#include "quality_id_reordering.h"
#include "read_reordering_impl.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using namespace spring;
using namespace spring::quality_id_detail;

TEST_CASE("compute_batch_size handles empty inputs") {
  CHECK(compute_batch_size(0, 100) == 0);
  CHECK(compute_batch_size(10, 0) == 0);
  CHECK(compute_batch_size(1, 100) == 100);
  CHECK(compute_batch_size(101, 100) == 200);
}

TEST_CASE("generate_order_se rejects incomplete and duplicate permutations") {
  std::vector<uint32_t> order = {0, 1, 2};
  std::vector<uint32_t> positions(3);
  generate_order_se(order, positions, 3);
  CHECK(positions[0] == 0);
  CHECK(positions[1] == 1);
  CHECK(positions[2] == 2);

  std::vector<uint32_t> incomplete = {0, 1}; // missing spot 2
  CHECK_THROWS_AS(generate_order_se(incomplete, positions, 3),
                  std::runtime_error);

  std::vector<uint32_t> dup = {0, 0, 1};
  CHECK_THROWS_AS(generate_order_se(dup, positions, 3), std::runtime_error);
}

TEST_CASE("generate_order_pe rejects incomplete R1 spot maps") {
  // num_reads=4 → 2 spots; entries are absolute orders, R1 spots are < 2.
  std::vector<uint32_t> order = {0, 2, 1, 3};
  std::vector<uint32_t> positions(2);
  generate_order_pe(order, positions, 4);
  CHECK(positions[0] == 0);
  CHECK(positions[1] == 1);

  std::vector<uint32_t> only_mates = {2, 3, 2, 3}; // no R1 spots
  CHECK_THROWS_AS(generate_order_pe(only_mates, positions, 4),
                  std::runtime_error);
}

TEST_CASE("load_partitioned_batch_from_bytes bounds-checks payloads") {
  std::vector<std::string> strings(2);
  // relative_position=5, string_length=1 — out of range
  std::string corrupt;
  const uint32_t rel = 5;
  const uint32_t len = 1;
  corrupt.append(reinterpret_cast<const char *>(&rel), sizeof(rel));
  corrupt.append(reinterpret_cast<const char *>(&len), sizeof(len));
  corrupt.push_back('A');
  CHECK_THROWS_AS(load_partitioned_batch_from_bytes(corrupt, 2, strings),
                  std::runtime_error);

  // Truncated header
  CHECK_THROWS_AS(
      load_partitioned_batch_from_bytes(std::string(3, '\0'), 2, strings),
      std::runtime_error);
}

TEST_CASE("initialize_reorder_dict_ranges clamps ultra-short reads") {
  std::array<bbhashdict, NUM_DICT_REORDER> dict{};
  initialize_reorder_dict_ranges(dict, 0);
  CHECK(dict[0].start == 0);
  CHECK(dict[0].end == 0);
  CHECK(dict[1].start <= dict[1].end);

  initialize_reorder_dict_ranges(dict, 1);
  CHECK(dict[0].start <= dict[0].end);
  CHECK(dict[1].start <= dict[1].end);

  initialize_reorder_dict_ranges(dict, 2);
  CHECK(dict[0].start <= dict[0].end);
  CHECK(dict[1].start <= dict[1].end);

  initialize_reorder_dict_ranges(dict, 151);
  CHECK(dict[0].start <= dict[0].end);
  CHECK(dict[1].start <= dict[1].end);
}

TEST_CASE("chartobitset uppercases and rejects invalid bases") {
  reorder_global<64> rg(4);
  setglobalarrays(rg);
  auto **const basemask_ptrs =
      const_cast<std::bitset<64> **>(rg.basemask_ptrs.data());

  char lower[] = "acgt";
  std::bitset<64> lower_bits;
  chartobitset(lower, 4, lower_bits, basemask_ptrs);

  char upper[] = "ACGT";
  std::bitset<64> upper_bits;
  chartobitset(upper, 4, upper_bits, basemask_ptrs);
  CHECK(lower_bits == upper_bits);

  char invalid[] = "ACGX";
  std::bitset<64> invalid_bits;
  CHECK_THROWS_AS(chartobitset(invalid, 4, invalid_bits, basemask_ptrs),
                  std::runtime_error);

  char high_bit[] = {'A', static_cast<char>(0x80), 'C', 'T', '\0'};
  CHECK_THROWS_AS(chartobitset(high_bit, 4, invalid_bits, basemask_ptrs),
                  std::runtime_error);
}
