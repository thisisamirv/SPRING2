#include "lint_cache.h"
#include "platform.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace tidy = spring::dev::tidy;

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

void write(const fs::path &path, const std::string &text) {
  std::ofstream output(path, std::ios::binary);
  output << text;
  output.close();
  require(static_cast<bool>(output), "Cannot write test file.");
}

auto escape(const std::string &path) -> std::string {
  std::string result;
  for (const char ch : path) {
    if (ch == ' ') {
      result += '\\';
    } else if (ch == '$') {
      result += '$';
    }
    result += ch;
  }
  return result;
}

void test_dependencies() {
  const auto dependencies = tidy::parse_dependency_file(
      "spring-tidy: alpha\\ beta.h dir/$$cash.h \\\n"
      " other.h \\\r\nfinal.h\n");
  require(dependencies == std::vector<fs::path>{"alpha beta.h", "dir/$cash.h",
                                                "other.h", "final.h"},
          "Makefile dependencies were parsed incorrectly.");
  const auto cl = tidy::dependency_tracking_args("capture.d", true);
  const auto gcc = tidy::dependency_tracking_args("capture.d", false);
  require(cl.size() == 10 && cl[1] == "--extra-arg=-MT" &&
              cl.back() == "--extra-arg=capture.d" && gcc.size() == 5 &&
              gcc[0] == "--extra-arg=-Wp,-MD,spring-tidy.d",
          "Dependency tracking arguments differ across compiler drivers.");
}

void test_cache() {
  const auto root = fs::temp_directory_path() /
                    ("spring-lint-cache-test-" +
                     std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Test directory already exists.");
  const auto dep = root / "source $ with spaces.cpp";
  write(dep, "original");
  const auto original_time = fs::last_write_time(dep);
  const auto cache_dir = root / "cache";
  tidy::LintCache cache(cache_dir, "tool fingerprint");
  tidy::LintJob job{
      "test", {"clang-tidy", dep.string()}, true, "compile entry", false};
  const auto key = cache.key_for(job);
  require(!cache.is_fresh(key), "Missing cache entry was treated as fresh.");
  write(cache.dependency_path(key),
        "spring-tidy: " + escape(dep.string()) + "\n");
  cache.record(key);
  require(cache.is_fresh(key), "Unchanged dependencies were not reused.");
  fs::last_write_time(dep, original_time + std::chrono::seconds(5));
  require(cache.is_fresh(key),
          "Timestamp-only changes invalidated clean results.");
  write(dep, "modified");
  fs::last_write_time(dep, original_time + std::chrono::seconds(10));
  require(!cache.is_fresh(key), "Changed dependency was incorrectly reused.");
  job.cache_salt = "different compile entry";
  require(cache.key_for(job) != key,
          "Compile-command changes did not change cache key.");
  const auto no_deps = cache.key_for(job);
  write(cache.dependency_path(no_deps), "spring-tidy:\n");
  cache.record(no_deps);
  require(!cache.is_fresh(no_deps), "Empty dependency list was cached.");
  fs::remove(cache.dependency_path(no_deps));
  fs::remove(cache.dependency_path(key));
  fs::remove(cache_dir / (key + ".json"));
  fs::remove(cache_dir);
  fs::remove(dep);
  require(fs::remove(root), "Cannot remove test directory.");
}
} // namespace

auto main() -> int {
  try {
    test_dependencies();
    test_cache();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
