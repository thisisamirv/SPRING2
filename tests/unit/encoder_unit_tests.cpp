// Unit tests for encoder hardening: metadata underflow, order bounds,
// writecontig range/noise checks, and encoder dict window clamping.

#include "../support/doctest.h"
#include "encoder.h"
#include "encoder_impl.h"
#include "params.h"
#include "read_reordering.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <ios>
#include <limits>
#include <list>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using spring::bbhashdict;
using spring::compression_params;
using spring::contig_reads;
using spring::correct_order;
using spring::encoded_metadata_buffer;
using spring::encoder_global;
using spring::getDataParams;
using spring::initialize_encoder_dict_ranges;
using spring::NUM_DICT_ENCODER;
using spring::reorder_encoder_artifact;
using spring::writecontig;

TEST_CASE(
    "buffer value reads reject overflowing offsets without modifying state") {
  const uint32_t expected = 1;
  std::string buffer(sizeof(expected), '\0');
  std::memcpy(buffer.data(), &expected, sizeof(expected));
  uint32_t value = 0;
  size_t offset = std::numeric_limits<size_t>::max();
  CHECK_FALSE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(offset == std::numeric_limits<size_t>::max());
  CHECK(value == 0);

  offset = 0;
  REQUIRE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(value == expected);
  CHECK(offset == buffer.size());
  CHECK_FALSE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(offset == buffer.size());
}

TEST_CASE("buffer record reads reject oversized payloads and preserve output") {
  const uint32_t record_size = std::numeric_limits<uint32_t>::max();
  std::string buffer(sizeof(record_size), '\0');
  std::memcpy(buffer.data(), &record_size, sizeof(record_size));
  std::string value = "unchanged";
  size_t offset = 0;
  CHECK_FALSE(spring::detail::read_buffer_record(buffer, offset, value));
  CHECK(value == "unchanged");
  CHECK(offset == buffer.size());

  const uint32_t empty_size = 0;
  std::memcpy(buffer.data(), &empty_size, sizeof(empty_size));
  offset = 0;
  REQUIRE(spring::detail::read_buffer_record(buffer, offset, value));
  CHECK(value.empty());
  CHECK(offset == buffer.size());
}

TEST_CASE("position merge rejects partial records and failed input") {
  const uint64_t position = 12;
  std::string bytes(sizeof(position), '\0');
  std::memcpy(bytes.data(), &position, sizeof(position));
  std::istringstream valid(bytes);
  std::ostringstream merged;
  spring::detail::merge_position_entries(valid, merged, 3);
  REQUIRE(merged.str().size() == sizeof(position));
  uint64_t result = 0;
  std::memcpy(&result, merged.str().data(), sizeof(result));
  CHECK(result == 15);

  std::istringstream partial(bytes + bytes.substr(0, 4));
  std::ostringstream partial_output;
  CHECK_THROWS_AS(
      spring::detail::merge_position_entries(partial, partial_output, 0),
      std::runtime_error);
  std::istringstream failed;
  failed.setstate(std::ios::badbit);
  std::ostringstream failed_output;
  CHECK_THROWS_AS(
      spring::detail::merge_position_entries(failed, failed_output, 0),
      std::runtime_error);
}

TEST_CASE("getDataParams rejects underflowing read-count metadata") {
  compression_params cp;
  cp.read_info.num_reads_clean[0] = 10;
  cp.read_info.num_reads_clean[1] = 0;
  cp.read_info.num_reads = 12;

  reorder_encoder_artifact artifact;
  artifact.singleton_count = 11; // > clean

  encoder_global eg;
  CHECK_THROWS_AS(getDataParams(eg, cp, artifact), std::runtime_error);

  artifact.singleton_count = 3;
  cp.read_info.num_reads = 9; // clean(10) > total(9)
  CHECK_THROWS_AS(getDataParams(eg, cp, artifact), std::runtime_error);

  cp.read_info.num_reads = 12;
  getDataParams(eg, cp, artifact);
  CHECK(eg.numreads_s == 3);
  CHECK(eg.numreads == 7);
  CHECK(eg.numreads_N == 2);
}

TEST_CASE("correct_order rejects out-of-range order ids") {
  encoder_global eg;
  eg.numreads = 2;
  eg.numreads_s = 1;
  eg.numreads_N = 1;

  reorder_encoder_artifact artifact;
  constexpr uint32_t kOutOfRangeOrderId = 99;
  std::vector<uint32_t> order_s = {
      0, // singleton clean order
      kOutOfRangeOrderId,
  };

  CHECK_THROWS_AS(correct_order(order_s.data(), eg, artifact),
                  std::runtime_error);

  // Valid N-read order, but singleton order is OOB for cumulative size (3).
  order_s = {3, 1};
  CHECK_THROWS_AS(correct_order(order_s.data(), eg, artifact),
                  std::runtime_error);

  // total=4 positions with N at absolute index 0; singleton was clean-index 1
  // and must shift by one inserted N slot → absolute index 2.
  order_s = {1, 0};
  correct_order(order_s.data(), eg, artifact);
  CHECK(order_s.at(0) == 2);
}

TEST_CASE("writecontig bounds-checks before indexing ref") {
  const encoder_global eg{};
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";

  std::list<contig_reads> overshoot = {
      contig_reads{
          .read = "ACGTA",
          .pos = 1,
          .RC = 'd',
          .order = 0,
          .read_length = 5,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, overshoot, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> negative = {
      contig_reads{
          .read = "AC",
          .pos = -1,
          .RC = 'd',
          .order = 0,
          .read_length = 2,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, negative, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> ok = {
      contig_reads{
          .read = "ACGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  writecontig(ref, ok, metadata, eg, abs_pos);
  CHECK(abs_pos == 4);
  CHECK(metadata.position_entries.size() == 1);
  CHECK(metadata.position_entries.at(0) == 0);
}

TEST_CASE("writecontig rejects unsupported noise substitutions") {
  const encoder_global eg{};
  // Leave enc_noise unset so A->C has no code.
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{
          .read = "CCGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, mismatch, metadata, eg, abs_pos),
                  std::runtime_error);
}

TEST_CASE("writecontig encodes uppercase noise for lowercase read bases") {
  encoder_global eg{};
  eg.enc_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('C')) =
      '0';
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{
          .read = "cCGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  writecontig(ref, mismatch, metadata, eg, abs_pos);
  REQUIRE(metadata.noise_serialized.size() >= 2);
  CHECK(metadata.noise_serialized.at(0) == '0');
  CHECK(metadata.noise_serialized.back() == '\n');
}

TEST_CASE("initialize_encoder_dict_ranges clamps ultra-short max_readlen") {
  std::array<bbhashdict, NUM_DICT_ENCODER> dict{};
  initialize_encoder_dict_ranges(dict, 1);
  CHECK(dict.at(0).start == 0);
  CHECK(dict.at(0).end == 0);
  CHECK(dict.at(1).start == 0);
  CHECK(dict.at(1).end == 0);
  CHECK(dict.at(1).start <= dict.at(1).end);

  CHECK_THROWS_AS(initialize_encoder_dict_ranges(dict, 0), std::runtime_error);
}
