// Implements sc-ATAC-specific preprocessing and reconstruction helpers so the
// single-cell ATAC path can be tracked independently from bulk ATAC.

#include "assay_sc_atac.h"

#include "assay_atac.h"
#include "params.h"

#include <cstdint>
#include <string>

namespace spring {

auto should_consider_sc_atac_adapter_stripping(const compression_params &cp,
                                               bool fasta_input) -> bool {
  // Same grouped-lane veto as bulk ATAC: index/read-3 members inherit the
  // primary assay label but must not strip genomic Tn5 tails.
  if (!grouped_archive_allows_atac_adapter_stripping(cp.read_info.note)) {
    return false;
  }
  return !fasta_input && !cp.encoding.long_flag &&
         cp.read_info.assay == "sc-atac" &&
         (cp.read_info.assay_confidence == "N/A" ||
          cp.read_info.assay_confidence.starts_with("high"));
}

auto should_activate_sc_atac_adapter_stripping(uint32_t eligible_reads,
                                               uint64_t stripped_bases,
                                               double min_bases_per_read)
    -> bool {
  return should_activate_atac_adapter_stripping(eligible_reads, stripped_bases,
                                                min_bases_per_read);
}

auto detect_sc_atac_adapter_tail_info(const std::string &read_str,
                                      uint32_t read_length) -> uint8_t {
  return detect_atac_adapter_tail_info(read_str, read_length);
}

auto strip_sc_atac_adapter_tail(std::string &read_str, uint32_t &read_length,
                                uint8_t adapter_info) -> void {
  strip_atac_adapter_tail(read_str, read_length, adapter_info);
}

auto restore_sc_atac_adapter_tail(std::string &read_str,
                                  std::string *quality_str,
                                  uint8_t adapter_info,
                                  const std::string *tail_qual) -> void {
  restore_atac_adapter_tail(read_str, quality_str, adapter_info, tail_qual);
}

} // namespace spring
