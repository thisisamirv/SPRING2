#ifndef SPRING_TESTS_SUPPORT_FILESYSTEM_HELPERS_H_
#define SPRING_TESTS_SUPPORT_FILESYSTEM_HELPERS_H_

#include <filesystem>
#include <string>

namespace test_support {

auto data_root() -> std::string;
auto asset_path(const std::string &relative) -> std::string;
auto sample_asset_path(const std::string &name) -> std::string;

struct ScopedDirectoryCleanup {
  explicit ScopedDirectoryCleanup(std::filesystem::path cleanup_path);
  ~ScopedDirectoryCleanup() noexcept;

  ScopedDirectoryCleanup(const ScopedDirectoryCleanup &) = delete;
  auto operator=(const ScopedDirectoryCleanup &)
      -> ScopedDirectoryCleanup & = delete;
  ScopedDirectoryCleanup(ScopedDirectoryCleanup &&) = delete;
  auto operator=(ScopedDirectoryCleanup &&)
      -> ScopedDirectoryCleanup & = delete;

  std::filesystem::path path;
};

struct FileReplacement {
  std::string path;
  std::string from;
  std::string to;
};
void replace_exact_in_file(const FileReplacement &replacement);

struct ScopedCurrentPath {
  explicit ScopedCurrentPath(const std::string &path);
  ~ScopedCurrentPath() noexcept;

  ScopedCurrentPath(const ScopedCurrentPath &) = delete;
  auto operator=(const ScopedCurrentPath &) -> ScopedCurrentPath & = delete;
  ScopedCurrentPath(ScopedCurrentPath &&) = delete;
  auto operator=(ScopedCurrentPath &&) -> ScopedCurrentPath & = delete;

private:
  std::filesystem::path original;
};

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_FILESYSTEM_HELPERS_H_
