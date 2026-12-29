#ifndef SPRING_TESTS_SUPPORT_APPLICATION_RUNNER_H_
#define SPRING_TESTS_SUPPORT_APPLICATION_RUNNER_H_

#include "doctest/doctest.h"
#include "test_paths.h"
#include <string>
#include <vector>

namespace test_support::application {

auto asset_path(const std::string &name) -> std::string;
void run_spring(const std::vector<std::string> &args);
auto run_spring_exit_code(const std::vector<std::string> &args) -> int;
auto run_preview_capture(const std::string &archive_path) -> std::string;

struct CapturedRun {
  int status = 0;
  std::string output;
};
auto run_spring_capture(const std::vector<std::string> &args) -> CapturedRun;
auto smoke_compress_threads() -> unsigned;
auto smoke_decompress_threads() -> unsigned;

} // namespace test_support::application

#endif // SPRING_TESTS_SUPPORT_APPLICATION_RUNNER_H_
