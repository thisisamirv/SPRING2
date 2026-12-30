#include "test_workspace.h"

#include "platform.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace test_support {
namespace fs = std::filesystem;
namespace {
#ifdef SMOKE_TEST_OUTPUT_ROOT
constexpr const char *kSmokeOutputRoot = SMOKE_TEST_OUTPUT_ROOT;
#else
constexpr const char *kSmokeOutputRoot = "";
#endif

auto sanitize_name(std::string name) -> std::string {
  std::ranges::replace_if(
      name,
      [](unsigned char character) -> bool {
        return !std::isalnum(character) && character != '-' && character != '_';
      },
      '_');
  return name;
}

} // namespace

auto test_workspace_root() -> fs::path {
  if (std::string_view(kSmokeOutputRoot).empty()) {
    return fs::temp_directory_path() / "spring2-smoke";
  }
  return {kSmokeOutputRoot};
}

TestWorkspace::TestWorkspace(const std::string &name) {
  static std::atomic<unsigned> counter{0};

  const fs::path root = test_workspace_root();
  fs::create_directories(root);
  dir = root / (sanitize_name(name) + "." +
                std::to_string(spring::platform::process_id()) + "." +
                std::to_string(counter.fetch_add(1)));

  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
}

TestWorkspace::~TestWorkspace() {
  std::error_code ec;
  try {
    fs::remove_all(dir, ec);
  } catch (...) {
    // MSVC's error_code remove_all can still throw while copying the path.
    // Cleanup is best-effort; clear the status and leave the directory behind.
    ec.clear();
  }
}

auto TestWorkspace::path(const std::string &name) const -> std::string {
  return (dir / name).string();
}

} // namespace test_support
