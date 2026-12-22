// DNA/archive I/O / pipeline TUs Implements bisulfite-specific policy helpers
// so ternary handling is tracked in a dedicated assay file.

#include "assay_bisulfite.h"

#include "assay_detector.h"
#include "bounded_access.h"
#include "dna_utils.h"
#include "params.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

namespace spring {

namespace {

constexpr double kStrongDepletionScore = 80.0;
constexpr double kModerateDepletionScore = 40.0;
constexpr double kMaxDepletedFraction = 0.10;
constexpr double kMinComplementaryFraction = 0.20;

auto read_depleted_base(std::string_view read) -> char {
  if (read.size() < 40) {
    return 'N';
  }
  // Ignore common Illumina adapter read-through when scoring composition.
  constexpr std::string_view kAdapterPrefix = "AGATCGGAAGAGC";
  const auto adapter =
      std::ranges::search(read, kAdapterPrefix, [](char base, char expected) {
        return dna_ascii_upper(base) == expected;
      });
  read =
      read.substr(0, static_cast<std::size_t>(adapter.begin() - read.begin()));

  std::uint64_t cytosine = 0;
  std::uint64_t thymine = 0;
  std::uint64_t guanine = 0;
  std::uint64_t adenine = 0;
  for (const char base : read) {
    switch (dna_ascii_upper(base)) {
    case 'C':
      ++cytosine;
      break;
    case 'T':
      ++thymine;
      break;
    case 'G':
      ++guanine;
      break;
    case 'A':
      ++adenine;
      break;
    default:
      break;
    }
  }
  if (cytosine + thymine < 20 || guanine + adenine < 20) {
    return 'N';
  }
  const double c_ratio =
      static_cast<double>(cytosine) / static_cast<double>(cytosine + thymine);
  const double g_ratio =
      static_cast<double>(guanine) / static_cast<double>(guanine + adenine);
  if (c_ratio <= kMaxDepletedFraction && g_ratio >= kMinComplementaryFraction) {
    return 'C';
  }
  if (g_ratio <= kMaxDepletedFraction && c_ratio >= kMinComplementaryFraction) {
    return 'G';
  }
  return 'N';
}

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

void note_bisulfite_pair(AssayDetectionStats &stats, std::string_view r1,
                         std::string_view r2) {
  const char first = read_depleted_base(r1);
  const char second = read_depleted_base(r2);
  if (first == 'C' && second == 'G') {
    ++stats.bisulfite_cg_pairs;
  } else if (first == 'G' && second == 'C') {
    ++stats.bisulfite_gc_pairs;
  }
}

auto score_bisulfite_assay(const AssayDetectionStats &stats)
    -> BisulfiteDetectionScore {
  BisulfiteDetectionScore result;
  // Aggregate depletion has no fragment-count floor; its base-count checks
  // already require enough C/T or G/A observations for a reliable ratio.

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

  constexpr uint64_t kMinMixedSamplePairs = 200;
  constexpr uint64_t kMinMixedOrientationPairs = 10;
  constexpr double kMinMixedOrientationFraction = 0.05;
  const uint64_t smaller_orientation =
      std::min(stats.bisulfite_cg_pairs, stats.bisulfite_gc_pairs);
  if (stats.total_reads >= kMinMixedSamplePairs &&
      smaller_orientation >= kMinMixedOrientationPairs &&
      static_cast<double>(smaller_orientation) /
              static_cast<double>(stats.total_reads) >=
          kMinMixedOrientationFraction) {
    result.breakdown.score =
        std::max(result.breakdown.score, kStrongDepletionScore);
    result.breakdown.evidence.emplace_back("mixed-strand C/G-depletion");
    // A mixed population cannot use one depleted alphabet per stream.
    result.depleted_base_by_stream = {'N', 'N'};
  }

  result.c_ratio = combine_stream_ratios(r1_c_ratio, stats.r1_C + stats.r1_T,
                                         r2_c_ratio, stats.r2_C + stats.r2_T);
  result.g_ratio = combine_stream_ratios(r1_g_ratio, stats.r1_G + stats.r1_A,
                                         r2_g_ratio, stats.r2_G + stats.r2_A);
  return result;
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
