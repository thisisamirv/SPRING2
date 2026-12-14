// Unit tests for preprocess DNA packing and related hardening.

#include "../support/doctest.h"

#include "preprocess_artifacts.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using namespace spring;

TEST_CASE("append_encoded_dna_bits uppercases lowercase ACGT") {
  std::string upper_buf;
  std::string lower_buf;
  append_encoded_dna_bits(upper_buf, "ACGT");
  append_encoded_dna_bits(lower_buf, "acgt");
  CHECK(upper_buf == lower_buf);
  CHECK(upper_buf.size() == sizeof(uint16_t) + 1);
}

TEST_CASE("append_encoded_dna_n_bits uppercases lowercase and encodes N") {
  std::string upper_buf;
  std::string lower_buf;
  append_encoded_dna_n_bits(upper_buf, "ACGTN");
  append_encoded_dna_n_bits(lower_buf, "acgtn");
  CHECK(upper_buf == lower_buf);
}

TEST_CASE("append_encoded_dna_bits rejects non-ACGT") {
  std::string buf;
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, "ACGN"), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, std::string(1, '\x80')),
                  std::runtime_error);
}

TEST_CASE("append_encoded_dna_n_bits rejects invalid bases") {
  std::string buf;
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, "ACGX"), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, std::string(1, '\xff')),
                  std::runtime_error);
}

TEST_CASE("append_encoded_dna_bits rejects oversized reads") {
  std::string buf;
  const std::string too_long(static_cast<size_t>(65536), 'A');
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, too_long), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, too_long), std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes rejects length past string size") {
  std::string values[1] = {"ACGT"};
  uint32_t lengths[1] = {8};
  CHECK_THROWS_AS(build_raw_string_block_bytes(values, 1, lengths),
                  std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes copies prefix by length") {
  std::string values[2] = {"ACGTAAAA", "TT"};
  uint32_t lengths[2] = {4, 2};
  const std::vector<char> bytes =
      build_raw_string_block_bytes(values, 2, lengths);
  CHECK(std::string(bytes.begin(), bytes.end()) == "ACGTTT");
}
