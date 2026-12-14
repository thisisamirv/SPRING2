// Unit tests for preprocess DNA packing and related hardening.

#include "../support/doctest.h"

#include "preprocess_artifacts.h"

#include <cstdint>
#include <stdexcept>
#include <string>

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
