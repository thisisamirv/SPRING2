#include "../support/doctest.h"

#include "assay_atac.h"
#include "assay_detector.h"
#include "assay_rna.h"
#include "assay_sc_atac.h"
#include "params.h"

#include <stdexcept>

using spring::AssayDetectionStats;
using spring::AtacAdapterStripSample;
using spring::compression_params;
using spring::has_atac_adapter;
using spring::kAtacAdapterStripMinSampleReads;
using spring::score_atac_assay;
using spring::score_rna_assay;
using spring::should_consider_atac_adapter_stripping;
using spring::update_atac_adapter_strip_sample;

TEST_CASE("ATAC strip sample waits for min eligible reads before deciding") {
  AtacAdapterStripSample sample;
  CHECK_FALSE(update_atac_adapter_strip_sample(sample, 100, 500,
                                               /*end_of_input=*/false, 1000));
  CHECK_FALSE(sample.decided);
  CHECK(sample.eligible_reads == 100);

  CHECK_FALSE(update_atac_adapter_strip_sample(sample, 100, 0,
                                               /*end_of_input=*/false, 1000));
  CHECK_FALSE(sample.decided);
  CHECK(sample.eligible_reads == 200);

  CHECK(update_atac_adapter_strip_sample(sample, 800, 800,
                                         /*end_of_input=*/false, 1000));
  CHECK(sample.decided);
  CHECK(sample.active);
  CHECK(sample.eligible_reads == 1000);
}

TEST_CASE("ATAC strip sample ignores all-N steps until real eligible reads") {
  AtacAdapterStripSample sample;
  CHECK_FALSE(update_atac_adapter_strip_sample(sample, 0, 0,
                                               /*end_of_input=*/false));
  CHECK_FALSE(sample.decided);

  CHECK(update_atac_adapter_strip_sample(
      sample, kAtacAdapterStripMinSampleReads,
      kAtacAdapterStripMinSampleReads * 2, /*end_of_input=*/false));
  CHECK(sample.decided);
  CHECK(sample.active);
}

TEST_CASE("ATAC strip sample can disable on sparse evidence at EOF") {
  AtacAdapterStripSample sample;
  // Sparse: 14 bases on 1/64 reads ≈ 0.22 avg over the min sample window.
  const uint32_t eligible = kAtacAdapterStripMinSampleReads;
  const uint64_t stripped = (eligible / 64) * 14;
  CHECK(update_atac_adapter_strip_sample(sample, eligible, stripped,
                                         /*end_of_input=*/true));
  CHECK(sample.decided);
  CHECK_FALSE(sample.active);
}

TEST_CASE("ATAC strip sample decides early on short/EOF step") {
  AtacAdapterStripSample sample;
  CHECK(update_atac_adapter_strip_sample(sample, 50, 50 * 12,
                                         /*end_of_input=*/true,
                                         kAtacAdapterStripMinSampleReads));
  CHECK(sample.decided);
  CHECK(sample.active);
}

TEST_CASE("Auto medium-confidence ATAC does not arm stripping") {
  compression_params cp{};
  cp.read_info.assay = "atac";
  cp.read_info.assay_confidence = "medium";
  CHECK_FALSE(should_consider_atac_adapter_stripping(cp, false, true));

  cp.read_info.assay_confidence = "high";
  CHECK(should_consider_atac_adapter_stripping(cp, false, true));

  cp.read_info.assay_confidence = "N/A";
  CHECK(should_consider_atac_adapter_stripping(cp, false, true));
}

TEST_CASE("ATAC adapter detection matches terminal strip, not internal kmers") {
  const std::string internal_only =
      "GCTAGCTAGCTCTGTCTCTTATAGCTAGCTAGCTAGCTAGCTAGCTAGCTAGCTAGCTAG";
  CHECK_FALSE(has_atac_adapter(internal_only));

  const std::string terminal =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT";
  CHECK(has_atac_adapter(terminal));

  const std::string reverse_terminal =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAGATGTGTATAAGAGACAG";
  CHECK(has_atac_adapter(reverse_terminal));

  const std::string lowercase_terminal =
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaactgtctcttatacacatct";
  CHECK(has_atac_adapter(lowercase_terminal));
}

TEST_CASE("ATAC adapter-only read is not stripped to empty") {
  const std::string adapter_only = "CTGTCTCTTATACACATCT"; // 19-mer mosaic end
  CHECK_FALSE(has_atac_adapter(adapter_only));

  std::string read = adapter_only;
  uint32_t len = static_cast<uint32_t>(read.size());
  const uint8_t info = spring::detect_atac_adapter_tail_info(read, len);
  CHECK(info == 0);
  spring::strip_atac_adapter_tail(read, len, info);
  CHECK(len == adapter_only.size());
  CHECK(read == adapter_only);

  // One residual base + full adapter: strip leaves the residual.
  std::string with_residual = "G";
  with_residual += adapter_only;
  len = static_cast<uint32_t>(with_residual.size());
  const uint8_t strip_info =
      spring::detect_atac_adapter_tail_info(with_residual, len);
  CHECK(strip_info != 0);
  spring::strip_atac_adapter_tail(with_residual, len, strip_info);
  CHECK(len == 1);
  CHECK(with_residual == "G");
}

TEST_CASE("PE ATAC adapter rate uses max per-mate rate not hits/fragments") {
  // Both mates at 5%: old hits/fragments = 10/100 = 10% (>5% → 90). Max mate
  // rate stays 5% (>1% → 70), matching SE at the same per-read rate.
  AssayDetectionStats pe;
  pe.total_reads = 100;
  pe.r1_lengths.assign(100, 50);
  pe.r2_lengths.assign(100, 50);
  pe.atac_adapters_r1 = 5;
  pe.atac_adapters_r2 = 5;
  const auto pe_score = score_atac_assay(pe, /*reference_loaded=*/false);
  CHECK(pe_score.score == 70.0);

  AssayDetectionStats se;
  se.total_reads = 100;
  se.r1_lengths.assign(100, 50);
  se.atac_adapters_r1 = 5;
  const auto se_score = score_atac_assay(se, /*reference_loaded=*/false);
  CHECK(se_score.score == pe_score.score);

  // R3-only adapters at 5% match SE/PE rate (multiome chemistry lane).
  AssayDetectionStats r3_only;
  r3_only.total_reads = 100;
  r3_only.r1_lengths.assign(100, 50);
  r3_only.r3_lengths.assign(100, 50);
  r3_only.atac_adapters_r3 = 5;
  CHECK(score_atac_assay(r3_only, false).score == pe_score.score);
}

TEST_CASE("Lane signal rate ignores undersampled lanes") {
  using spring::kMinLaneSamplesForSignalRate;
  using spring::max_lane_signal_rate;

  AssayDetectionStats tiny_r3;
  tiny_r3.total_reads = 100;
  tiny_r3.r1_lengths.assign(100, 50);
  tiny_r3.r3_lengths.assign(kMinLaneSamplesForSignalRate - 1, 50);
  tiny_r3.atac_adapters_r3 =
      kMinLaneSamplesForSignalRate - 1; // rate would be 1.0
  CHECK(max_lane_signal_rate(0, 0, tiny_r3.atac_adapters_r3, tiny_r3) == 0.0);
  CHECK(score_atac_assay(tiny_r3, false).score == 0.0);

  AssayDetectionStats enough_r3;
  enough_r3.total_reads = 100;
  enough_r3.r1_lengths.assign(100, 50);
  enough_r3.r3_lengths.assign(kMinLaneSamplesForSignalRate, 50);
  enough_r3.atac_adapters_r3 = 5; // 10% of 50
  CHECK(max_lane_signal_rate(0, 0, enough_r3.atac_adapters_r3, enough_r3) ==
        doctest::Approx(5.0 / kMinLaneSamplesForSignalRate));
}

TEST_CASE("ATAC detect rejects read_length past string size") {
  const std::string read =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT";
  CHECK(spring::detect_atac_adapter_tail_info(
            read, static_cast<uint32_t>(read.size())) != 0);
  CHECK(spring::detect_atac_adapter_tail_info(
            read, static_cast<uint32_t>(read.size()) + 10) == 0);
}

TEST_CASE("ATAC restore throws when quality length mismatches overlap") {
  std::string seq = "ACGT";
  std::string qual = "IIII";
  const std::string bad_qual = "II"; // too short for overlap packed in info
  // Build a valid adapter_info for overlap 12, adapter 0.
  const uint8_t info = static_cast<uint8_t>(12u << 1);
  CHECK_THROWS_AS(
      spring::restore_atac_adapter_tail(seq, &qual, info, &bad_qual),
      std::runtime_error);
}

TEST_CASE("sc-ATAC consider respects grouped archive notes") {
  compression_params cp{};
  cp.read_info.assay = "sc-atac";
  cp.read_info.assay_confidence = "N/A";
  CHECK(spring::should_consider_sc_atac_adapter_stripping(cp, false));
  cp.read_info.note = "index-group";
  CHECK_FALSE(spring::should_consider_sc_atac_adapter_stripping(cp, false));
  cp.read_info.note = "read3-group";
  CHECK_FALSE(spring::should_consider_sc_atac_adapter_stripping(cp, false));
}

TEST_CASE("PE poly-A on one mate is not diluted by the other") {
  AssayDetectionStats pe;
  pe.total_reads = 100;
  pe.r1_lengths.assign(100, 28); // barcode mate: no poly-A
  pe.r2_lengths.assign(100, 90);
  pe.poly_a_tails_r2 = 12; // 12% of R2 — should stay >5% high band
  const auto pe_score = score_rna_assay(pe, /*reference_loaded=*/false,
                                        /*suppress_poly_a_signal=*/false);
  CHECK(pe_score.score == 80.0);

  // Both mates at 3%: old hits/fragments = 6%. Max rate = 3% → medium band.
  AssayDetectionStats both;
  both.total_reads = 100;
  both.r1_lengths.assign(100, 50);
  both.r2_lengths.assign(100, 50);
  both.poly_a_tails_r1 = 3;
  both.poly_a_tails_r2 = 3;
  const auto both_score = score_rna_assay(both, false, false);
  CHECK(both_score.score == 60.0);
}
