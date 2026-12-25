// Declares ATAC-specific preprocessing and reconstruction helpers such as
// terminal adapter stripping and restoration.

#ifndef SPRING_ASSAY_ATAC_H_
#define SPRING_ASSAY_ATAC_H_

#include "assay_detector.h"
#include <cstdint>
#include <string>

namespace spring {

[[nodiscard]] auto score_atac_assay(const AssayDetectionStats &stats,
                                    bool reference_loaded)
    -> AssayScoreBreakdown;

// True when the read ends with a Tn5/Nextera mosaic-end overlap of at least
// ATAC_ADAPTER_MIN_MATCH bases (same rule as terminal adapter stripping).
[[nodiscard]] auto has_atac_adapter(const std::string &seq) -> bool;

// Full mosaic-end matches require separate terminal-adapter classification.
[[nodiscard]] auto has_full_atac_motif(const std::string &seq) -> bool;

auto detect_atac_adapter_tail_info(const std::string &read_str,
                                   uint32_t read_length) -> uint8_t;

} // namespace spring

#endif // SPRING_ASSAY_ATAC_H_
