// Implements single-cell RNA-specific helpers used for barcode-prefix handling
// and grouped index identifier reconstruction.

#include "assay_sc_rna.h"

#include "params.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {

namespace {

auto text_contains(std::string_view text, std::string_view needle) -> bool {
  return !std::ranges::search(text, needle).empty();
}

} // namespace

auto is_grouped_index_archive_note(const std::string &note) -> bool {
  return text_contains(note, "index-group");
}

auto is_grouped_read3_archive_note(const std::string &note) -> bool {
  return text_contains(note, "read3-group");
}

auto should_enable_sc_rna_cb_prefix_stripping(const compression_params &cp)
    -> bool {
  // Index and read-3 grouped members inherit the primary assay label for
  // metadata consistency; never strip CB prefixes from those lanes.
  if (cp.encoding.long_flag || !cp.encoding.preserve_order ||
      cp.encoding.cb_prefix_source_external || cp.encoding.cb_len == 0 ||
      cp.read_info.assay != "sc-rna" ||
      is_grouped_index_archive_note(cp.read_info.note) ||
      is_grouped_read3_archive_note(cp.read_info.note)) {
    return false;
  }

  // Explicit `-y sc-rna` stores confidence "N/A": the user opted into the
  // assay, so the default --cb-len 16 (or an explicit length) is intentional.
  if (cp.read_info.assay_confidence == "N/A") {
    return true;
  }

  // Auto-detected sc-rna: require high confidence and an explicit --cb-len so
  // a misclassification (or wrong kit length) cannot silently strip genomic
  // R1 prefixes with the default of 16.
  return cp.encoding.cb_len_was_explicit &&
         cp.read_info.assay_confidence.starts_with("high");
}

auto should_enable_grouped_sc_rna_index_suffix_stripping(
    const compression_params &cp) -> bool {
  return !cp.encoding.long_flag && cp.encoding.preserve_order &&
         cp.encoding.preserve_id && cp.read_info.assay == "sc-rna" &&
         is_grouped_index_archive_note(cp.read_info.note);
}

auto strip_grouped_sc_rna_index_suffix_from_id(std::string &id,
                                               const std::string &stream_1_seq,
                                               const std::string *stream_2_seq)
    -> bool {
  const std::size_t last_colon = id.rfind(':');
  if (last_colon == std::string::npos || last_colon + 1 >= id.size()) {
    return false;
  }

  std::string_view suffix{id};
  suffix.remove_prefix(last_colon + 1);
  if (stream_2_seq != nullptr) {
    const std::size_t plus = suffix.find('+');
    if (plus == std::string::npos || plus == 0 || plus + 1 >= suffix.size()) {
      return false;
    }
    if (suffix.substr(0, plus) != stream_1_seq) {
      return false;
    }
    if (suffix.substr(plus + 1) != *stream_2_seq) {
      return false;
    }
  } else if (suffix != stream_1_seq) {
    return false;
  }

  id.resize(last_colon + 1);
  return true;
}

auto append_grouped_sc_rna_index_suffix_to_id(std::string &id,
                                              const std::string &index_read_1,
                                              const std::string *index_read_2)
    -> void {
  if (id.empty()) {
    throw std::runtime_error("Corrupt grouped sc-RNA index metadata: empty ID");
  }
  // IDs that still carry the barcode (written before strip enablement latched)
  // do not end in ':'; leave them unchanged. Stripped IDs end with ':'.
  if (id.back() != ':') {
    return;
  }

  id.append(index_read_1);
  if (index_read_2 != nullptr) {
    id.push_back('+');
    id.append(*index_read_2);
  }
}

} // namespace spring
