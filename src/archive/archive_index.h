#ifndef SPRING_ARCHIVE_INDEX_H_
#define SPRING_ARCHIVE_INDEX_H_

#include "tar_utils.h"
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace spring {

inline constexpr std::string_view kArchiveIndexName = "range_index.meta";

// Entries describe all regular payload members preceding the index, excluding
// the index and integrity manifest. Offsets are relative to the inner tar.
auto serialize_archive_index(const std::vector<tar::Entry> &entries)
    -> std::string;
auto parse_archive_index(std::string_view contents) -> std::vector<tar::Entry>;
auto max_archive_index_size(const std::vector<tar::Entry> &entries) -> uint64_t;
void validate_archive_index(std::string_view contents,
                            const std::vector<tar::Entry> &actual);

struct indexed_archive_selection {
  std::unordered_map<std::string, std::string> members;
  // Only the directory and selected members are checked, not the entire tar.
  bool selected_integrity_verified = false;
};

// Scans tar headers, validates the directory and retains selected payloads.
// When present, the manifest root, member list, directory digest and selected
// payload digests are checked. Unselected payload digests are not checked.
auto read_indexed_archive_selection(
    tar::Reader &reader,
    const std::function<bool(std::string_view)> &select_member)
    -> indexed_archive_selection;

} // namespace spring

#endif // SPRING_ARCHIVE_INDEX_H_
