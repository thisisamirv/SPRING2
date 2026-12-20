// Declares single-cell RNA-specific helpers used for barcode-prefix handling
// and grouped index identifier reconstruction.

#ifndef SPRING_ASSAY_SC_RNA_H_
#define SPRING_ASSAY_SC_RNA_H_

#include "params.h"
#include <string>

namespace spring {

[[nodiscard]] auto is_grouped_index_archive_note(const std::string &note)
    -> bool;
[[nodiscard]] auto is_grouped_read3_archive_note(const std::string &note)
    -> bool;

[[nodiscard]] auto
should_enable_sc_rna_cb_prefix_stripping(const compression_params &cp) -> bool;

[[nodiscard]] auto should_enable_grouped_sc_rna_index_suffix_stripping(
    const compression_params &cp) -> bool;

// Strips a trailing index token after the last ':' when it matches the index
// read sequence(s). For paired indexes, stream_2_seq must be non-null and the
// suffix must equal stream_1_seq + '+' + *stream_2_seq (both sides verified).
auto strip_grouped_sc_rna_index_suffix_from_id(std::string &id,
                                               const std::string &stream_1_seq,
                                               const std::string *stream_2_seq)
    -> bool;

// Restores a stripped trailing index token. No-op when id does not end in ':'
// (unstripped IDs written before strip enablement). Empty ids throw.
void append_grouped_sc_rna_index_suffix_to_id(std::string &id,
                                              const std::string &index_read_1,
                                              const std::string *index_read_2);

} // namespace spring

#endif // SPRING_ASSAY_SC_RNA_H_
