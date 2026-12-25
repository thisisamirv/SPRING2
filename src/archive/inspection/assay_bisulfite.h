// Declares bisulfite-specific policy helpers so ternary handling is tracked in
// a dedicated assay file.

#ifndef SPRING_ASSAY_BISULFITE_H_
#define SPRING_ASSAY_BISULFITE_H_

#include "assay_detector.h"
#include <string_view>

namespace spring {

void note_bisulfite_pair(AssayDetectionStats &stats, std::string_view r1,
                         std::string_view r2);

[[nodiscard]] auto score_bisulfite_assay(const AssayDetectionStats &stats)
    -> BisulfiteDetectionScore;

} // namespace spring

#endif // SPRING_ASSAY_BISULFITE_H_
