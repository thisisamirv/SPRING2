#ifndef SPRING_TESTS_SUPPORT_ARCHIVE_FIXTURES_H_
#define SPRING_TESTS_SUPPORT_ARCHIVE_FIXTURES_H_

#include <string>
#include <unordered_map>
#include <vector>

namespace spring {
struct tar_archive_source;
}

namespace test_support {

inline constexpr int kIntegrityRecords = 100;

void corrupt_sequence_digest(
    std::unordered_map<std::string, std::string> &members);
auto memory_tar_sources(
    const std::unordered_map<std::string, std::string> &members)
    -> std::vector<spring::tar_archive_source>;

struct ManifestLookup {
  std::string manifest_path;
  std::string key;
};
auto read_manifest_value(const ManifestLookup &lookup) -> std::string;

struct TarEntry {
  std::string archive_path;
  std::string entry_path;
  std::string contents;
};
void create_tar_with_entry(const TarEntry &entry);

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_ARCHIVE_FIXTURES_H_
