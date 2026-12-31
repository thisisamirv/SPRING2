#include "archive_fixtures.h"

#include "archive/archive_index.h"
#include "archive/fs_utils.h"
#include "archive/tar_utils.h"
#include "common/params.h"
#include "doctest/doctest.h"
#include <fstream>
#include <ios>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace test_support {

void corrupt_sequence_digest(
    std::unordered_map<std::string, std::string> &members) {
  REQUIRE(members.contains("cp.bin"));
  spring::compression_params cp{};
  std::istringstream cp_input(members.at("cp.bin"), std::ios::binary);
  spring::read_compression_params(cp_input, cp);
  REQUIRE(cp.read_info.digests_present);
  cp.read_info.sequence_crc.at(0) ^= 1U;
  std::ostringstream cp_output(std::ios::binary);
  spring::write_compression_params(cp_output, cp);
  members.at("cp.bin") = cp_output.str();
  members.erase("integrity.meta");
  members.erase(std::string(spring::kArchiveIndexName));
}

auto memory_tar_sources(
    const std::unordered_map<std::string, std::string> &members)
    -> std::vector<spring::tar_archive_source> {
  std::vector<spring::tar_archive_source> sources;
  sources.reserve(members.size());
  for (const auto &[name, contents] : members) {
    sources.push_back({
        .archive_path = name,
        .disk_path = {},
        .contents = contents,
        .from_memory = true,
    });
  }
  return sources;
}

auto read_manifest_value(const ManifestLookup &lookup) -> std::string {
  const auto &[manifest_path, key] = lookup;
  std::ifstream input(manifest_path, std::ios::binary);
  if (!input.is_open()) {
    return "";
  }

  std::string line;
  const std::string prefix = key + "=";
  while (std::getline(input, line)) {
    if (line.starts_with(prefix)) {
      return line.substr(prefix.size());
    }
  }
  return "";
}

void create_tar_with_entry(const TarEntry &entry) {
  const auto &[archive_path, entry_path, contents] = entry;
  // Intentionally bypasses fs_utils path validation so security tests can
  // craft absolute/escaping member names.
  spring::tar::Writer writer{spring::tar::FromFile{archive_path}};
  writer.add_file_bytes(entry_path, contents);
  writer.finish();
}

} // namespace test_support
