// Unit tests for encoder hardening: metadata underflow, order bounds,
// writecontig range/noise checks, and encoder dict window clamping.

#include "../support/doctest.h"

#include "encoder.h"
#include "encoder_impl.h"
#include "params.h"
#include "read_reordering.h"

#include <array>
#include <cstdint>
#include <list>
#include <stdexcept>
#include <string>
#include <vector>

using namespace spring;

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
  std::vector<uint32_t> order_s = {
      0,  // singleton clean order
      99, // N-read order — out of range for total=4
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
  CHECK(order_s[0] == 2);
}

TEST_CASE("writecontig bounds-checks before indexing ref") {
  encoder_global eg{};
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";

  std::list<contig_reads> overshoot = {
      contig_reads{"ACGTA", /*pos=*/1, 'd', 0, 5},
  };
  CHECK_THROWS_AS(writecontig(ref, overshoot, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> negative = {
      contig_reads{"AC", /*pos=*/-1, 'd', 0, 2},
  };
  CHECK_THROWS_AS(writecontig(ref, negative, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> ok = {
      contig_reads{"ACGT", /*pos=*/0, 'd', 0, 4},
  };
  writecontig(ref, ok, metadata, eg, abs_pos);
  CHECK(abs_pos == 4);
  CHECK(metadata.position_entries.size() == 1);
  CHECK(metadata.position_entries[0] == 0);
}

TEST_CASE("writecontig rejects unsupported noise substitutions") {
  encoder_global eg{};
  // Leave enc_noise unset so A->C has no code.
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{"CCGT", /*pos=*/0, 'd', 0, 4},
  };
  CHECK_THROWS_AS(writecontig(ref, mismatch, metadata, eg, abs_pos),
                  std::runtime_error);
}

TEST_CASE("writecontig encodes uppercase noise for lowercase read bases") {
  encoder_global eg{};
  eg.enc_noise[static_cast<uint8_t>('A')][static_cast<uint8_t>('C')] = '0';
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{"cCGT", /*pos=*/0, 'd', 0, 4},
  };
  writecontig(ref, mismatch, metadata, eg, abs_pos);
  REQUIRE(metadata.noise_serialized.size() >= 2);
  CHECK(metadata.noise_serialized[0] == '0');
  CHECK(metadata.noise_serialized.back() == '\n');
}

TEST_CASE("initialize_encoder_dict_ranges clamps ultra-short max_readlen") {
  std::array<bbhashdict, NUM_DICT_ENCODER> dict{};
  initialize_encoder_dict_ranges(dict, 1);
  CHECK(dict[0].start == 0);
  CHECK(dict[0].end == 0);
  CHECK(dict[1].start == 0);
  CHECK(dict[1].end == 0);
  CHECK(dict[1].start <= dict[1].end);

  CHECK_THROWS_AS(initialize_encoder_dict_ranges(dict, 0), std::runtime_error);
}
