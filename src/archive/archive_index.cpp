#include "archive_index.h"

#include "archive_integrity.h"
#include "fs_utils.h"
#include "sha256.h"
#include "tar_utils.h"
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace spring {
namespace {

constexpr std::string_view kHeader = "version=SPRING2_RANGE_INDEX_V1\n";
constexpr uint64_t kTarBlockSize = 512;

auto parse_number(std::string_view text) -> uint64_t {
  uint64_t value = 0;
  const auto *const text_begin = text.data();
  const auto *const text_end =
      std::next(text_begin, static_cast<std::ptrdiff_t>(text.size()));
  const auto [end, error] = std::from_chars(text_begin, text_end, value);
  if (text.empty() || (text.size() > 1 && text.front() == '0') ||
      error != std::errc{} || end != text_end) {
    throw std::runtime_error("Invalid range index number.");
  }
  return value;
}

void check_entry(const tar::Entry &entry) {
  validate_archive_entry_name(entry.path);
  if (entry.path != normalize_archive_entry_name(entry.path) ||
      entry.path.find_first_of("\t\r\n") != std::string::npos ||
      entry.path.find('\0') != std::string::npos ||
      entry.path == kArchiveIndexName || entry.path == kIntegrityManifestName ||
      entry.type != tar::EntryType::Regular ||
      entry.payload_offset < kTarBlockSize ||
      entry.payload_offset % kTarBlockSize != 0 ||
      entry.size >
          std::numeric_limits<uint64_t>::max() - entry.payload_offset) {
    throw std::runtime_error("Invalid range index entry: " + entry.path);
  }
}

void check_entries(const std::vector<tar::Entry> &entries) {
  std::unordered_set<std::string> names;
  uint64_t previous_end = 0;
  for (const auto &entry : entries) {
    check_entry(entry);
    if (!names.insert(entry.path).second ||
        entry.payload_offset < previous_end) {
      throw std::runtime_error("Duplicate or overlapping range index entry: " +
                               entry.path);
    }
    previous_end = entry.payload_offset + entry.size;
  }
}

} // namespace

auto serialize_archive_index(const std::vector<tar::Entry> &entries)
    -> std::string {
  check_entries(entries);
  std::string result(kHeader);
  for (const auto &entry : entries) {
    result.append(entry.path);
    result.push_back('\t');
    result.append(std::to_string(entry.payload_offset));
    result.push_back('\t');
    result.append(std::to_string(entry.size));
    result.push_back('\n');
  }
  return result;
}

auto max_archive_index_size(const std::vector<tar::Entry> &entries)
    -> uint64_t {
  // Two uint64 decimal values, two tabs and a newline per member.
  constexpr uint64_t kMaxNumbersAndSeparators = 43;
  uint64_t size = kHeader.size();
  for (const auto &entry : entries) {
    if (size >
            std::numeric_limits<uint64_t>::max() - kMaxNumbersAndSeparators ||
        entry.path.size() > std::numeric_limits<uint64_t>::max() -
                                kMaxNumbersAndSeparators - size) {
      throw std::runtime_error("Range index size overflow.");
    }
    size += static_cast<uint64_t>(entry.path.size()) + kMaxNumbersAndSeparators;
  }
  return size;
}

auto parse_archive_index(std::string_view contents) -> std::vector<tar::Entry> {
  if (!contents.starts_with(kHeader)) {
    throw std::runtime_error("Unsupported or invalid range index version.");
  }
  contents.remove_prefix(kHeader.size());
  std::vector<tar::Entry> entries;
  while (!contents.empty()) {
    const auto end = contents.find('\n');
    if (end == std::string_view::npos) {
      throw std::runtime_error("Truncated range index.");
    }
    const auto line = contents.substr(0, end);
    contents.remove_prefix(end + 1);
    const auto first = line.find('\t');
    const auto second =
        first == std::string_view::npos ? first : line.find('\t', first + 1);
    if (first == std::string_view::npos || second == std::string_view::npos ||
        line.find('\t', second + 1) != std::string_view::npos) {
      throw std::runtime_error("Invalid range index entry.");
    }
    entries.push_back({
        .path = std::string(line.substr(0, first)),
        .type = tar::EntryType::Regular,
        .size = parse_number(line.substr(second + 1)),
        .payload_offset =
            parse_number(line.substr(first + 1, second - first - 1)),
    });
  }
  check_entries(entries);
  return entries;
}

void validate_archive_index(std::string_view contents,
                            const std::vector<tar::Entry> &actual) {
  const auto entries = parse_archive_index(contents);
  if (entries.size() != actual.size()) {
    throw std::runtime_error(
        "Range index member count does not match archive.");
  }
  for (size_t i = 0; i < entries.size(); ++i) {
    if (entries.at(i).path != actual.at(i).path ||
        entries.at(i).size != actual.at(i).size ||
        entries.at(i).payload_offset != actual.at(i).payload_offset) {
      throw std::runtime_error("Range index does not match archive members.");
    }
  }
}

auto read_indexed_archive_selection(
    tar::Reader &reader,
    const std::function<bool(std::string_view)> &select_member)
    -> indexed_archive_selection {
  if (!select_member) {
    throw std::invalid_argument("Indexed archive selection requires a filter.");
  }
  indexed_archive_selection result;
  std::vector<tar::Entry> actual;
  std::unordered_set<std::string> names;
  std::optional<std::string> index;
  std::optional<std::string> manifest_contents;
  tar::Entry entry;
  while (reader.next(entry)) {
    const auto name = normalize_archive_entry_name(entry.path);
    if (name.empty() || entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error("Archive contains unsupported entry type: " +
                               name);
    }
    validate_archive_entry_name(name);
    if (!names.insert(name).second) {
      throw std::runtime_error("Duplicate archive member: " + name);
    }
    if (name == kArchiveIndexName) {
      if (entry.size > max_archive_index_size(actual)) {
        throw std::runtime_error(
            "Range index is too large for archive members.");
      }
      index = reader.read_payload();
    } else if (name == kIntegrityManifestName) {
      manifest_contents = reader.read_payload();
    } else {
      entry.path = name;
      actual.push_back(entry);
      if (select_member(name)) {
        result.members.emplace(name, reader.read_payload());
      } else {
        reader.skip_payload();
      }
    }
  }
  if (!index) {
    throw std::runtime_error("Unsupported archive: range index is absent.");
  }
  validate_archive_index(*index, actual);
  if (!manifest_contents) {
    return result;
  }
  const auto manifest = parse_integrity_manifest(*manifest_contents);
  if (manifest.members.size() != actual.size() + 1) {
    throw std::runtime_error("Integrity manifest member count mismatch.");
  }
  for (const auto &expected : manifest.members) {
    if (!names.contains(expected.path) ||
        expected.path == kIntegrityManifestName) {
      throw std::runtime_error("Integrity manifest member mismatch: " +
                               expected.path);
    }
    if (expected.path == kArchiveIndexName) {
      if (sha256_bytes(*index) != expected.digest) {
        throw std::runtime_error("Range index integrity digest mismatch.");
      }
    } else if (const auto member = result.members.find(expected.path);
               member != result.members.end() &&
               sha256_bytes(member->second) != expected.digest) {
      throw std::runtime_error("Archive member integrity digest mismatch: " +
                               expected.path);
    }
  }
  result.selected_integrity_verified = true;
  return result;
}

} // namespace spring
