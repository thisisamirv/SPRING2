// Implements RNA-specific preprocessing and reconstruction helpers such as
// poly-A/T tail stripping and restoration.

#include "assay_rna.h"

#include "assay_detector.h"
#include "dna_utils.h"
#include "interrupt.h"
#include "params.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

namespace {

auto text_contains(std::string_view text, std::string_view needle) -> bool {
  return !std::ranges::search(text, needle).empty();
}

constexpr double kPolyAStrongFraction = 0.05;
constexpr double kPolyAStrongScore = 80.0;
constexpr double kPolyAModerateFraction = 0.015;
constexpr double kPolyAModerateScore = 60.0;
constexpr double kExonStrongRatio = 10.0;
constexpr double kExonStrongScore = 60.0;
constexpr double kExonModerateRatio = 5.0;
constexpr double kExonModerateScore = 30.0;
constexpr std::uint64_t kMinJunctionReads = 10;
constexpr double kMinJunctionReadFraction = 0.001;
constexpr double kJunctionScore = 40.0;
constexpr std::size_t kMinWeakRnaLaneSamples = 25000;
constexpr std::uint64_t kMinWeakJunctionReads = 25;
constexpr std::uint64_t kMinWeakTailReads = 50;
constexpr double kMinWeakJunctionFraction = 0.0001;
constexpr double kMinWeakTailFraction = 0.003;
constexpr double kWeakCombinedRnaScore = 25.0;
constexpr std::uint32_t kMaxPackedTailRun = 32767U;

} // namespace

auto should_enable_rna_tail_stripping(const compression_params &cp) -> bool {
  // Grouped index/read-3 members may inherit the primary assay label; do not
  // apply genomic poly-A/T stripping to those lanes.
  if (text_contains(cp.read_info.note, "index-group") ||
      text_contains(cp.read_info.note, "read3-group")) {
    return false;
  }
  if (cp.encoding.fasta_mode && cp.read_info.assay == "sc-rna") {
    return false;
  }
  return cp.read_info.assay == "rna" ||
         (!cp.encoding.long_flag && cp.read_info.assay == "sc-rna");
}

auto detect_long_rna_tail(const std::string &read) -> rna_long_tail {
  if (read.size() <= POLY_AT_TAIL_MIN_LEN || read.size() > MAX_READ_LEN_LONG) {
    return {};
  }
  const char base = read.back();
  if (base != 'A' && base != 'T' && base != 'a' && base != 't') {
    return {};
  }
  uint32_t run = 0;
  for (size_t i = 0; i < read.size(); ++i) {
    if ((i & 0xfffU) == 0) {
      throw_if_interrupted();
    }
    if (read.at(i) == 'N' || read.at(i) == 'n') {
      return {};
    }
    run = read.at(i) == base ? run + 1U : 0U;
  }
  if (run <= POLY_AT_TAIL_MIN_LEN || run == read.size()) {
    return {};
  }
  return {.length = run, .base = base};
}

auto score_rna_assay(const AssayDetectionStats &stats, bool reference_loaded,
                     bool suppress_poly_a_signal) -> AssayScoreBreakdown {
  AssayScoreBreakdown result;
  if (stats.r1_lengths.empty() && stats.r2_lengths.empty() &&
      stats.r3_lengths.empty()) {
    return result;
  }

  // Max per-lane rate: PE both-mates hits no longer score as ~2x SE; a signal
  // on only one mate (typical sc-RNA poly-A on R2) or R3 is preserved.
  // Thresholds are calibrated to contiguous-run rates (same as strip).
  const double poly_a_frac =
      max_lane_signal_rate(stats.poly_a_tails_r1, stats.poly_a_tails_r2,
                           stats.poly_a_tails_r3, stats);
  if (!suppress_poly_a_signal) {
    if (poly_a_frac > kPolyAStrongFraction) {
      result.score += kPolyAStrongScore;
      result.evidence.emplace_back("poly-A/T tails (>5%)");
    } else if (poly_a_frac > kPolyAModerateFraction) {
      result.score += kPolyAModerateScore;
      result.evidence.emplace_back("poly-A/T tails");
    }
  }

  if (reference_loaded && stats.total_sampled_kmers > 0) {
    const double rna_ref_score = static_cast<double>(stats.rna_hits) /
                                 (static_cast<double>(stats.intron_hits) + 1.0);
    if (rna_ref_score > kExonStrongRatio) {
      result.score += kExonStrongScore;
      result.evidence.emplace_back("exon alignment");
    } else if (rna_ref_score > kExonModerateRatio) {
      result.score += kExonModerateScore;
    }
  }

  const auto lane_has_junction_support = [](std::uint64_t reads,
                                            const std::vector<int> &lengths) {
    return reads >= kMinJunctionReads &&
           lengths.size() >= kMinLaneSamplesForSignalRate &&
           static_cast<double>(reads) / static_cast<double>(lengths.size()) >=
               kMinJunctionReadFraction;
  };
  const bool strong_junctions =
      (lane_has_junction_support(stats.rna_junction_reads_r1,
                                 stats.r1_lengths) ||
       lane_has_junction_support(stats.rna_junction_reads_r2,
                                 stats.r2_lengths) ||
       lane_has_junction_support(stats.rna_junction_reads_r3,
                                 stats.r3_lengths)) &&
      std::popcount(stats.rna_junction_transcripts) >= 2;
  if (strong_junctions) {
    result.score += kJunctionScore;
    result.evidence.emplace_back("genome-screened splice junctions");
  } else if (!suppress_poly_a_signal &&
             result.score < kMinimumSpecialtyAssayScore) {
    struct LaneEvidence {
      std::uint64_t junction_reads;
      std::uint64_t tail_reads;
      std::uint64_t transcripts;
      std::size_t sampled_reads;
    };
    const std::array lanes{
        LaneEvidence{
            .junction_reads = stats.rna_junction_reads_r1,
            .tail_reads = stats.poly_a_tails_r1,
            .transcripts = stats.rna_junction_transcripts_by_lane.at(0),
            .sampled_reads = stats.r1_lengths.size(),
        },
        LaneEvidence{
            .junction_reads = stats.rna_junction_reads_r2,
            .tail_reads = stats.poly_a_tails_r2,
            .transcripts = stats.rna_junction_transcripts_by_lane.at(1),
            .sampled_reads = stats.r2_lengths.size(),
        },
        LaneEvidence{
            .junction_reads = stats.rna_junction_reads_r3,
            .tail_reads = stats.poly_a_tails_r3,
            .transcripts = stats.rna_junction_transcripts_by_lane.at(2),
            .sampled_reads = stats.r3_lengths.size(),
        },
    };
    const bool combined =
        std::ranges::any_of(lanes, [](const LaneEvidence &lane) {
          if (lane.sampled_reads < kMinWeakRnaLaneSamples ||
              lane.junction_reads < kMinWeakJunctionReads ||
              lane.tail_reads < kMinWeakTailReads ||
              std::popcount(lane.transcripts) < 2) {
            return false;
          }
          const auto reads = static_cast<double>(lane.sampled_reads);
          return static_cast<double>(lane.junction_reads) / reads >=
                     kMinWeakJunctionFraction &&
                 static_cast<double>(lane.tail_reads) / reads >=
                     kMinWeakTailFraction;
        });
    if (combined) {
      result.score += kWeakCombinedRnaScore;
      result.evidence.emplace_back(kWeakCombinedRnaEvidence);
    }
  }

  return result;
}

auto detect_rna_tail_info(const std::string &read_str, uint32_t read_length)
    -> uint16_t {
  if (read_length <= POLY_AT_TAIL_MIN_LEN || read_length > read_str.size()) {
    return 0;
  }
  const char last = dna_ascii_upper(read_str.at(read_length - 1U));
  if (last != 'A' && last != 'T') {
    return 0;
  }
  uint32_t run = 0;
  while (run < read_length &&
         dna_ascii_upper(read_str.at(read_length - 1U - run)) == last) {
    ++run;
  }
  // Leave at least one residual base so short-read encode never sees length 0.
  // Packed as (run << 1) | is_T into uint16_t — reject runs that would shift
  // out of range (short-read MAX_READ_LEN is 511; this guards misuse).
  if (run <= POLY_AT_TAIL_MIN_LEN || run >= read_length ||
      run > kMaxPackedTailRun) {
    return 0;
  }
  const unsigned is_t_bit = (last == 'T') ? 1U : 0U;
  return static_cast<uint16_t>((run << 1U) | is_t_bit);
}

auto has_poly_a_tail(const std::string &seq) -> bool {
  // Same criterion as strip: contiguous terminal A/T run >
  // POLY_AT_TAIL_MIN_LEN. Composition counts in a fixed window can label RNA
  // from non-strippable tails.
  if (seq.size() > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  if (detect_rna_tail_info(seq, static_cast<uint32_t>(seq.size())) != 0) {
    return true;
  }
  if (seq.size() <= kMaxPackedTailRun) {
    return false;
  }
  const char last = dna_ascii_upper(seq.back());
  if (last != 'A' && last != 'T') {
    return false;
  }
  size_t run = 0;
  while (run < seq.size() &&
         dna_ascii_upper(seq.at(seq.size() - 1U - run)) == last) {
    if ((run & 0xfffU) == 0) {
      throw_if_interrupted();
    }
    ++run;
  }
  return run > kMaxPackedTailRun && run < seq.size();
}

auto detect_and_strip_rna_tail(std::string &read_str, uint32_t &read_length)
    -> uint16_t {
  const uint16_t tail_info = detect_rna_tail_info(read_str, read_length);
  if (tail_info == 0) {
    return 0;
  }
  const uint32_t run = static_cast<uint32_t>(tail_info) >> 1U;
  read_length -= run;
  read_str.resize(read_length);
  return tail_info;
}

auto restore_rna_tail(std::string &read_str, std::string *quality_str,
                      uint16_t tail_info, const std::string *tail_qual)
    -> void {
  if (tail_info == 0) {
    return;
  }
  const auto packed = static_cast<unsigned>(tail_info);
  const char base = ((packed & 1U) != 0U) ? 'T' : 'A';
  const uint32_t run = packed >> 1U;
  if (tail_qual != nullptr &&
      tail_qual->size() != static_cast<std::size_t>(run)) {
    throw std::runtime_error(
        "Corrupt RNA tail metadata: quality length does not match run");
  }
  read_str.append(run, base);
  if (quality_str != nullptr) {
    if (tail_qual != nullptr) {
      quality_str->append(*tail_qual);
    } else {
      quality_str->append(run, 'I');
    }
  }
}

} // namespace spring
