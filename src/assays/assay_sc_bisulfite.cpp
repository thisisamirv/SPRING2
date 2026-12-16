// Implements sc-bisulfite-specific policy helpers so single-cell bisulfite
// handling is tracked in its own assay file.

#include "assay_sc_bisulfite.h"

#include "assay_bisulfite.h"
#include "assay_detector.h"
#include "params.h"

namespace spring {

auto is_sc_bisulfite_assay(const compression_params &cp) -> bool {
  return cp.read_info.assay == "sc-bisulfite";
}

auto apply_sc_bisulfite_auto_config(
    compression_params &cp,
    const AssayDetector::DetectionResult &detection_result) -> void {
  if (detection_result.assay != "sc-bisulfite") {
    return;
  }
  apply_bisulfite_encoding_from_detection(cp, detection_result);
}

} // namespace spring
