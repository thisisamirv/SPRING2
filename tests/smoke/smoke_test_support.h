#ifndef SPRING2_TESTS_SMOKE_SMOKE_TEST_SUPPORT_H
#define SPRING2_TESTS_SMOKE_SMOKE_TEST_SUPPORT_H

#include "../support/doctest.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#ifndef SPRING2_EXECUTABLE
#define SPRING2_EXECUTABLE "" // NOLINT(cppcoreguidelines-macro-usage)
#endif

#ifndef SMOKE_TEST_ASSET_DIR
#define SMOKE_TEST_ASSET_DIR "" // NOLINT(cppcoreguidelines-macro-usage)
#endif

#ifndef SMOKE_TEST_OUTPUT_ROOT
#define SMOKE_TEST_OUTPUT_ROOT "" // NOLINT(cppcoreguidelines-macro-usage)
#endif

namespace smoke_test_support {

struct SmokeWorkspace {
  explicit SmokeWorkspace(const std::string &name);
  ~SmokeWorkspace();

  SmokeWorkspace(const SmokeWorkspace &) = delete;
  auto operator=(const SmokeWorkspace &) -> SmokeWorkspace & = delete;
  SmokeWorkspace(SmokeWorkspace &&) = delete;
  auto operator=(SmokeWorkspace &&) -> SmokeWorkspace & = delete;

  [[nodiscard]] auto path(const std::string &name) const -> std::string;

private:
  std::filesystem::path dir;
};

auto asset_path(const std::string &name) -> std::string;
void run_spring(const std::vector<std::string> &args);
// Returns the process exit code (0 on success). Does not REQUIRE success.
auto run_spring_exit_code(const std::vector<std::string> &args) -> int;
auto run_preview_capture(const std::string &archive_path) -> std::string;

// Named fields so actual/expected paths cannot be swapped at the call site.
struct ComparedPaths {
  std::string_view actual;
  std::string_view expected;
};

void expect_text_match(const ComparedPaths &paths);
void expect_gzip_output_matches(const ComparedPaths &paths);
void expect_line_count_match(const ComparedPaths &paths);
void expect_sorted_match(const ComparedPaths &paths);
void expect_files_identical(const std::string &left_path,
                            const std::string &right_path);

// Temporarily set or clear an environment variable; restores prior value on
// destruction (including when the variable was previously unset).
struct ScopedEnvVar {
  ScopedEnvVar(const char *name, const char *value);
  ~ScopedEnvVar();

  ScopedEnvVar(const ScopedEnvVar &) = delete;
  auto operator=(const ScopedEnvVar &) -> ScopedEnvVar & = delete;
  ScopedEnvVar(ScopedEnvVar &&) = delete;
  auto operator=(ScopedEnvVar &&) -> ScopedEnvVar & = delete;

private:
  const char *name;
  bool had_prior;
  std::string prior;
};

auto smoke_compress_threads() -> unsigned;
auto smoke_decompress_threads() -> unsigned;

} // namespace smoke_test_support

#endif
