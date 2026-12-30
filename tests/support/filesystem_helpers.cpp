#include "filesystem_helpers.h"

#include "common/stream_modes.h"
#include "doctest/doctest.h"
#include "test_file_io.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <new>
#include <string>
#include <system_error>
#include <utility>

namespace test_support {
namespace fs = std::filesystem;

auto data_root() -> std::string {
#ifdef INTEGRATION_TEST_ASSET_DIR
  return fs::path(INTEGRATION_TEST_ASSET_DIR).generic_string();
#else
  return (fs::path("..") / ".." / "data" / "fixtures").generic_string();
#endif
}

auto asset_path(const std::string &relative) -> std::string {
  return (fs::path(data_root()) / relative).generic_string();
}

auto sample_asset_path(const std::string &name) -> std::string {
#ifdef INTEGRATION_TEST_ASSET_DIR
  return (fs::path(INTEGRATION_TEST_ASSET_DIR) / name).generic_string();
#else
  return (fs::path("..") / ".." / "data" / "fixtures" / name).generic_string();
#endif
}

ScopedDirectoryCleanup::ScopedDirectoryCleanup(fs::path cleanup_path)
    : path(std::move(cleanup_path)) {}

ScopedDirectoryCleanup::~ScopedDirectoryCleanup() noexcept {
  std::error_code error;
  try {
    fs::remove_all(path, error);
  } catch (const std::bad_alloc &) {
    static_cast<void>(
        std::fputs("Failed to clean up integration test directory.\n", stderr));
    return;
  }
  if (error) {
    static_cast<void>(
        std::fputs("Failed to clean up integration test directory.\n", stderr));
  }
}

void replace_exact_in_file(const FileReplacement &replacement) {
  const auto &[path, from, to] = replacement;
  std::string contents = read_file_binary(path);
  REQUIRE(!contents.empty());
  const std::size_t pos = contents.find(from);
  REQUIRE(pos != std::string::npos);
  REQUIRE(contents.find(from, pos + 1) == std::string::npos);
  contents.replace(pos, from.size(), to);

  std::ofstream output(path, spring::binary_open_mode());
  REQUIRE(output.is_open());
  output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

ScopedCurrentPath::ScopedCurrentPath(const std::string &path)
    : original(fs::current_path()) {
  fs::current_path(path);
}

ScopedCurrentPath::~ScopedCurrentPath() noexcept {
  std::error_code error;
  fs::current_path(original, error);
}

} // namespace test_support
