// DNA/archive I/O / pipeline TUs Implements bisulfite-specific policy helpers
// so ternary handling is tracked in a dedicated assay file.

#include "assay_bisulfite.h"

#include "assay_detector.h"
#include "bounded_access.h"
#include "params.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <tuple>

namespace spring {

namespace {

constexpr double kStrongDepletionScore = 80.0;
constexpr double kModerateDepletionScore = 40.0;

// Prefer the stream's own ratio when the mate has no observations of that
// alphabet pair; never let 0/(0+1) collapse min() to 0 for SE / sparse mates.
auto combine_stream_ratios(double r1_ratio, uint64_t r1_obs, double r2_ratio,
                           uint64_t r2_obs) -> double {
  const auto [ratio_1, obs_1, ratio_2, obs_2] =
      std::make_tuple(r1_ratio, r1_obs, r2_ratio, r2_obs);
  const bool r1_ok = obs_1 > 0;
  const bool r2_ok = obs_2 > 0;
  if (r1_ok && r2_ok) {
    return std::min(ratio_1, ratio_2);
  }
  if (r1_ok) {
    return ratio_1;
  }
  if (r2_ok) {
    return ratio_2;
  }
  return 1.0;
}

} // namespace

auto score_bisulfite_assay(const AssayDetectionStats &stats)
    -> BisulfiteDetectionScore {
  BisulfiteDetectionScore result;
  // No fragment-count floor (unlike a previous >=500 gate): ATAC/RNA have none,
  // and the per-stream base-count checks below already require enough C/T or
  // G/A observations for a reliable depletion ratio.

  const double r1_c_ratio =
      static_cast<double>(stats.r1_C) /
      (static_cast<double>(stats.r1_C + stats.r1_T) + 1.0);
  const double r2_c_ratio =
      static_cast<double>(stats.r2_C) /
      (static_cast<double>(stats.r2_C + stats.r2_T) + 1.0);
  const double r1_g_ratio =
      static_cast<double>(stats.r1_G) /
      (static_cast<double>(stats.r1_G + stats.r1_A) + 1.0);
  const double r2_g_ratio =
      static_cast<double>(stats.r2_G) /
      (static_cast<double>(stats.r2_G + stats.r2_A) + 1.0);

  // Require the complementary alphabet so pure poly-A (fake G-depletion) or
  // poly-T (fake C-depletion) mates cannot score as bisulfite conversion.
  const bool r1_c_ctx = (stats.r1_A + stats.r1_G) > 100;
  const bool r1_g_ctx = (stats.r1_C + stats.r1_T) > 100;
  const bool r2_c_ctx = (stats.r2_A + stats.r2_G) > 100;
  const bool r2_g_ctx = (stats.r2_C + stats.r2_T) > 100;

  const bool r1_c_strong =
      r1_c_ctx && (stats.r1_C + stats.r1_T > 100) && (r1_c_ratio <= 0.10);
  const bool r1_g_strong =
      r1_g_ctx && (stats.r1_G + stats.r1_A > 100) && (r1_g_ratio <= 0.10);
  const bool r2_c_strong =
      r2_c_ctx && (stats.r2_C + stats.r2_T > 100) && (r2_c_ratio <= 0.10);
  const bool r2_g_strong =
      r2_g_ctx && (stats.r2_G + stats.r2_A > 100) && (r2_g_ratio <= 0.10);

  const bool r1_c_moderate =
      r1_c_ctx && (stats.r1_C + stats.r1_T > 100) && (r1_c_ratio <= 0.15);
  const bool r1_g_moderate =
      r1_g_ctx && (stats.r1_G + stats.r1_A > 100) && (r1_g_ratio <= 0.15);
  const bool r2_c_moderate =
      r2_c_ctx && (stats.r2_C + stats.r2_T > 100) && (r2_c_ratio <= 0.15);
  const bool r2_g_moderate =
      r2_g_ctx && (stats.r2_G + stats.r2_A > 100) && (r2_g_ratio <= 0.15);

  // When C and G both qualify on one stream, keep the more depleted base
  // (lower ratio). Exact ties fall back to C for a stable choice.
  const auto choose_depleted = [](bool c_hit, bool g_hit, double c_ratio,
                                  double g_ratio) -> char {
    if (c_hit && g_hit) {
      return (c_ratio <= g_ratio) ? 'C' : 'G';
    }
    return c_hit ? 'C' : 'G';
  };

  if (r1_c_strong || r1_g_strong) {
    const char depleted =
        choose_depleted(r1_c_strong, r1_g_strong, r1_c_ratio, r1_g_ratio);
    result.breakdown.score += kStrongDepletionScore;
    result.breakdown.evidence.push_back("R1 " + std::string(1, depleted) +
                                        "-depletion");
    result.depleted_base_by_stream.at(0) = depleted;
  } else if (r1_c_moderate || r1_g_moderate) {
    const char depleted =
        choose_depleted(r1_c_moderate, r1_g_moderate, r1_c_ratio, r1_g_ratio);
    result.breakdown.score += kModerateDepletionScore;
    result.breakdown.evidence.push_back(
        "R1 moderate " + std::string(1, depleted) + "-depletion");
    result.depleted_base_by_stream.at(0) = depleted;
  }

  if (r2_c_strong || r2_g_strong) {
    const char depleted =
        choose_depleted(r2_c_strong, r2_g_strong, r2_c_ratio, r2_g_ratio);
    result.breakdown.score += kStrongDepletionScore;
    result.breakdown.evidence.push_back("R2 " + std::string(1, depleted) +
                                        "-depletion");
    result.depleted_base_by_stream.at(1) = depleted;
  } else if (r2_c_moderate || r2_g_moderate) {
    const char depleted =
        choose_depleted(r2_c_moderate, r2_g_moderate, r2_c_ratio, r2_g_ratio);
    result.breakdown.score += kModerateDepletionScore;
    result.breakdown.evidence.push_back(
        "R2 moderate " + std::string(1, depleted) + "-depletion");
    result.depleted_base_by_stream.at(1) = depleted;
  }

  // Single-end (no R2 bases sampled): mirror stream 0 into stream 1 so
  // downstream PE-shaped paths see a consistent pair. For true PE, leave an
  // un-signaled mate as 'N' so it is not forced onto the other mate's alphabet.
  const bool r2_absent =
      (stats.r2_C + stats.r2_T + stats.r2_G + stats.r2_A) == 0;
  if (r2_absent) {
    result.depleted_base_by_stream.at(1) = result.depleted_base_by_stream.at(0);
  }

  result.c_ratio = combine_stream_ratios(r1_c_ratio, stats.r1_C + stats.r1_T,
                                         r2_c_ratio, stats.r2_C + stats.r2_T);
  result.g_ratio = combine_stream_ratios(r1_g_ratio, stats.r1_G + stats.r1_A,
                                         r2_g_ratio, stats.r2_G + stats.r2_A);
  return result;
}

auto is_bisulfite_assay(const compression_params &cp) -> bool {
  // Bulk and sc-bisulfite share depleted-base / ternary encoding policy.
  return cp.read_info.assay == "bisulfite" ||
         cp.read_info.assay == "sc-bisulfite";
}

auto apply_bisulfite_encoding_from_detection(
    compression_params &cp,
    const AssayDetector::DetectionResult &detection_result) -> void {
  const char d0 = detection_result.depleted_base_by_stream.at(0);
  const char d1 = detection_result.depleted_base_by_stream.at(1);
  const bool strong_depletion =
      detection_result.c_ratio < 0.05 || detection_result.g_ratio < 0.05;
  // Contig consensus and dictionary keys need one consistent alphabet.
  // Enable reorder masks + ternary packing only when both streams share the
  // same depleted base C or G (SE mirrors into d1). Directional PE (C vs G)
  // keeps DNA-equivalent encoding: mixed masks inflate noise via false
  // matches, and a single ternary alphabet constantly escapes.
  if (strong_depletion && d0 == d1 && (d0 == 'C' || d0 == 'G')) {
    spring::at(cp.encoding.depleted_base_by_stream, 0) = d0;
    spring::at(cp.encoding.depleted_base_by_stream, 1) = d1;
    cp.encoding.bisulfite_ternary = true;
    cp.encoding.bisulfite_ternary_escape_base = d0;
  } else {
    cp.encoding.depleted_base_by_stream[0] = 'N';
    cp.encoding.depleted_base_by_stream[1] = 'N';
    cp.encoding.bisulfite_ternary = false;
    cp.encoding.bisulfite_ternary_escape_base = 'C';
  }
}

auto apply_bisulfite_auto_config(
    compression_params &cp,
    const AssayDetector::DetectionResult &detection_result) -> void {
  if (detection_result.assay != "bisulfite") {
    return;
  }
  apply_bisulfite_encoding_from_detection(cp, detection_result);
}

} // namespace spring
