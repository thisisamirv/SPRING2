#include "legacy_assay_decode.h"

#include "archive_record_reconstruction.h"
#include "params.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {

void reject_unsupported_assay_extensions(
    const decompression_archive_artifact &artifact,
    const compression_params &cp) {
  if (cp.encoding.long_flag && cp.encoding.poly_at_stripped) {
    throw std::runtime_error(
        "Unsupported post-1.4 assay-specific encoding: long-read RNA tails");
  }
  for (const auto &[name, contents] : artifact.files) {
    static_cast<void>(contents);
    const std::string_view member(name);
    if (member == "rna_segments.bin" || member.starts_with("tail_sparse_") ||
        member.starts_with("tail_inferred_") ||
        member.starts_with("rna_tail_") ||
        member.starts_with("read_unaligned.txt.rna.") ||
        member.starts_with("read_unaligned.txt.rna_split.") ||
        member.starts_with("read_lengths.bin.rna_len.") ||
        member.starts_with("read_pos.bin.rna_pos.")) {
      throw std::runtime_error(
          "Unsupported post-1.4 assay-specific RNA encoding: " + name);
    }
  }
}

void restore_rna_tail(std::string &read, std::string *quality,
                      uint16_t tail_info, const std::string *tail_quality) {
  if (tail_info == 0) {
    return;
  }
  const uint32_t length = static_cast<uint32_t>(tail_info) >> 1U;
  if (tail_quality != nullptr && tail_quality->size() != length) {
    throw std::runtime_error(
        "Corrupt RNA tail metadata: quality length does not match run");
  }
  read.append(length, (tail_info & 1U) != 0U ? 'T' : 'A');
  if (quality != nullptr) {
    if (tail_quality != nullptr) {
      quality->append(*tail_quality);
    } else {
      quality->append(length, 'I');
    }
  }
}

void restore_atac_adapter_tail(std::string &read, std::string *quality,
                               uint8_t adapter_info,
                               const std::string *tail_quality) {
  if (adapter_info == 0) {
    return;
  }
  constexpr std::array<std::string_view, 2> adapters = {
      "CTGTCTCTTATACACATCT",
      "AGATGTGTATAAGAGACAG",
  };
  const auto adapter = adapters.at(adapter_info & 1U);
  const uint32_t length = static_cast<uint32_t>(adapter_info) >> 1U;
  if (length > adapter.size()) {
    throw std::runtime_error(
        "Corrupt ATAC adapter metadata: overlap exceeds adapter length");
  }
  if (tail_quality != nullptr && tail_quality->size() != length) {
    throw std::runtime_error(
        "Corrupt ATAC adapter metadata: quality length does not match overlap");
  }
  read.append(adapter.substr(0, length));
  if (quality != nullptr) {
    if (tail_quality != nullptr) {
      quality->append(*tail_quality);
    } else {
      quality->append(length, 'I');
    }
  }
}

void append_grouped_sc_rna_index_suffix_to_id(std::string &read_id,
                                              const std::string &index_read_1,
                                              const std::string *index_read_2) {
  if (read_id.empty()) {
    throw std::runtime_error("Corrupt grouped sc-RNA index metadata: empty ID");
  }
  if (read_id.back() != ':') {
    return;
  }
  read_id.append(index_read_1);
  if (index_read_2 != nullptr) {
    read_id.push_back('+');
    read_id.append(*index_read_2);
  }
}

} // namespace spring
