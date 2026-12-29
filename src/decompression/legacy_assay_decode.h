#ifndef SPRING_LEGACY_ASSAY_DECODE_H_
#define SPRING_LEGACY_ASSAY_DECODE_H_

#include <cstdint>
#include <string>

namespace spring {

struct compression_params;
struct decompression_archive_artifact;

void reject_unsupported_assay_extensions(
    const decompression_archive_artifact &artifact,
    const compression_params &cp);
void restore_rna_tail(std::string &read, std::string *quality,
                      uint16_t tail_info, const std::string *tail_quality);
void restore_atac_adapter_tail(std::string &read, std::string *quality,
                               uint8_t adapter_info,
                               const std::string *tail_quality);
void append_grouped_sc_rna_index_suffix_to_id(std::string &read_id,
                                              const std::string &index_read_1,
                                              const std::string *index_read_2);

} // namespace spring

#endif // SPRING_LEGACY_ASSAY_DECODE_H_
