// DNA/archive I/O / pipeline TUs Implements ATAC-specific preprocessing and
// reconstruction helpers such as terminal adapter stripping and restoration.

#include "assay_atac.h"

#include "assay_detector.h"
#include "bounded_access.h"
#include "dna_utils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace spring {

namespace {

constexpr double kAtacAdapterStrongFraction = 0.05;
constexpr uint32_t ATAC_ADAPTER_MIN_MATCH = 12;
constexpr double kAtacAdapterStrongScore = 90.0;
constexpr double kAtacAdapterMediumFraction = 0.01;
constexpr double kAtacAdapterMediumScore = 70.0;
constexpr double kAtacAdapterWeakFraction = 0.003;
constexpr double kAtacAdapterWeakScore = 35.0;
constexpr double kInternalAtacAdapterScore = 5.0;
constexpr std::size_t kMinInternalAtacLaneSamples = 25000;
constexpr std::size_t kMinDistinctInternalAtacReads = 2;
constexpr double kAtacPromoterStrongRatio = 5.0;
constexpr double kAtacPromoterStrongScore = 15.0;
constexpr double kAtacPromoterModerateRatio = 2.0;
constexpr double kAtacPromoterModerateScore = 10.0;

constexpr std::array<std::string_view, 2> kAtacAdapters = {
    "CTGTCTCTTATACACATCT",
    "AGATGTGTATAAGAGACAG",
};

// Packed as (overlap << 1) | adapter_id into uint8_t.
constexpr uint32_t kMaxEncodableOverlap = 127;

static_assert(kAtacAdapters.at(0).size() <= kMaxEncodableOverlap &&
                  kAtacAdapters.at(1).size() <= kMaxEncodableOverlap,
              "ATAC adapters must fit uint8 packed overlap");
} // namespace

auto score_atac_assay(const AssayDetectionStats &stats, bool reference_loaded)
    -> AssayScoreBreakdown {
  AssayScoreBreakdown result;
  if (stats.r1_lengths.empty() && stats.r2_lengths.empty() &&
      stats.r3_lengths.empty()) {
    return result;
  }

  // Max per-lane rate: PE both-mates hits no longer score as ~2x SE; a signal
  // on only one mate or on multiome R3 still counts at that lane's rate.
  const double atac_adapter_frac =
      max_lane_signal_rate(stats.atac_adapters_r1, stats.atac_adapters_r2,
                           stats.atac_adapters_r3, stats);
  if (atac_adapter_frac > kAtacAdapterStrongFraction) {
    result.score += kAtacAdapterStrongScore;
    result.evidence.emplace_back("Tn5 adapters (>5%)");
  } else if (atac_adapter_frac > kAtacAdapterMediumFraction) {
    result.score += kAtacAdapterMediumScore;
    result.evidence.emplace_back("Tn5 adapters");
  } else if (atac_adapter_frac > kAtacAdapterWeakFraction) {
    result.score += kAtacAdapterWeakScore;
    result.evidence.emplace_back("Tn5 adapters (weak)");
  }

  const std::array<std::size_t, 3> lane_sizes{
      stats.r1_lengths.size(),
      stats.r2_lengths.size(),
      stats.r3_lengths.size(),
  };
  for (std::size_t lane = 0; lane < lane_sizes.size(); ++lane) {
    if (lane_sizes.at(lane) >= kMinInternalAtacLaneSamples &&
        stats.internal_atac_reads.at(lane).size() >=
            kMinDistinctInternalAtacReads) {
      result.score += kInternalAtacAdapterScore;
      result.evidence.emplace_back("internal Tn5 motifs (supporting only)");
      break;
    }
  }

  if (reference_loaded && stats.total_sampled_kmers > 0) {
    const double atac_ref_score =
        static_cast<double>(stats.atac_hits) /
        (static_cast<double>(stats.intron_hits) + 1.0);
    if (atac_ref_score > kAtacPromoterStrongRatio) {
      result.score += kAtacPromoterStrongScore;
      result.evidence.emplace_back("promoter k-mer hits (supporting only)");
    } else if (atac_ref_score > kAtacPromoterModerateRatio) {
      result.score += kAtacPromoterModerateScore;
      result.evidence.emplace_back("promoter k-mer hits (supporting only)");
    }
  }

  return result;
}

auto has_atac_adapter(const std::string &seq) -> bool {
  // Same criterion as terminal strip: only a read-end Tn5/Nextera overlap
  // counts. Anywhere-in-read 12-mers can hit genomic sequence, inflate ATAC
  // classification, and then strip little or nothing.
  if (seq.size() > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  return detect_atac_adapter_tail_info(seq,
                                       static_cast<uint32_t>(seq.size())) != 0;
}

auto has_full_atac_motif(const std::string &seq) -> bool {
  return std::ranges::any_of(kAtacAdapters, [&](std::string_view adapter) {
    return !std::ranges::search(seq, adapter, [](char base, char expected) {
              return dna_ascii_upper(base) == expected;
            }).empty();
  });
}

auto detect_atac_adapter_tail_info(const std::string &read_str,
                                   uint32_t read_length) -> uint8_t {
  // Leave at least one residual base so short-read encode never sees length 0.
  if (read_length <= ATAC_ADAPTER_MIN_MATCH || read_length > read_str.size()) {
    return 0;
  }

  for (std::size_t adapter_id = 0; adapter_id < kAtacAdapters.size();
       ++adapter_id) {
    const std::string_view adapter = kAtacAdapters.at(adapter_id);
    const uint32_t max_overlap = std::min({
        read_length - 1,
        static_cast<uint32_t>(adapter.size()),
        kMaxEncodableOverlap,
    });
    for (uint32_t overlap = max_overlap; overlap >= ATAC_ADAPTER_MIN_MATCH;
         --overlap) {
      const auto read_offset = static_cast<std::size_t>(read_length - overlap);
      bool matches = true;
      for (uint32_t base_index = 0; base_index < overlap; ++base_index) {
        if (dna_ascii_upper(read_str.at(read_offset + base_index)) !=
            spring::at(adapter, base_index)) {
          matches = false;
          break;
        }
      }
      if (matches) {
        return static_cast<uint8_t>((overlap << 1U) |
                                    static_cast<uint32_t>(adapter_id));
      }
      if (overlap == ATAC_ADAPTER_MIN_MATCH) {
        break;
      }
    }
  }

  return 0;
}

} // namespace spring
