// Declares RNA-specific preprocessing and reconstruction helpers such as
// poly-A/T tail stripping and restoration.

#ifndef SPRING_ASSAY_RNA_H_
#define SPRING_ASSAY_RNA_H_

#include "assay_detector.h"
#include "params.h"
#include <cstdint>
#include <string>
#include <string_view>

namespace spring {

inline constexpr std::uint32_t kPolyAtTailMinLen = 20;

inline constexpr std::string_view kWeakCombinedRnaEvidence =
    "weak poly-A/T tails and splice junctions";

struct rna_long_tail {
  uint32_t length = 0;
  char base = '\0';
};

[[nodiscard]] auto detect_long_rna_tail(const std::string &read)
    -> rna_long_tail;

[[nodiscard]] auto
should_enable_rna_tail_stripping(const compression_params &cp) -> bool;

[[nodiscard]] auto score_rna_assay(const AssayDetectionStats &stats,
                                   bool reference_loaded,
                                   bool suppress_poly_a_signal)
    -> AssayScoreBreakdown;

// True when the read ends with a contiguous A or T run longer than
// kPolyAtTailMinLen (same rule as terminal poly-A/T stripping).
[[nodiscard]] auto has_poly_a_tail(const std::string &seq) -> bool;

// Returns packed tail info (run << 1 | is_T) without mutating the read, or 0.
[[nodiscard]] auto detect_rna_tail_info(const std::string &read_str,
                                        uint32_t read_length) -> uint16_t;

auto detect_and_strip_rna_tail(std::string &read_str, uint32_t &read_length)
    -> uint16_t;

void restore_rna_tail(std::string &read_str, std::string *quality_str,
                      uint16_t tail_info, const std::string *tail_qual);

} // namespace spring

#endif // SPRING_ASSAY_RNA_H_
