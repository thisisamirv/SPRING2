#ifndef SPRING_DEV_LINT_COMPILE_DATABASE_H_
#define SPRING_DEV_LINT_COMPILE_DATABASE_H_

#include "json.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace spring::dev::tidy {

struct CompileDatabase {
  test_support::Json entries;
  std::map<std::string, std::string> fingerprints;
  std::map<std::string, std::size_t> command_counts;
};

auto split_command(const std::string &command) -> std::vector<std::string>;
auto sanitize_arguments(const std::vector<std::string> &arguments)
    -> std::vector<std::string>;
auto normalize_path(const std::filesystem::path &path) -> std::string;
auto read_compile_database(const std::filesystem::path &source)
    -> test_support::Json;
auto compile_database_uses_msvc_driver(const test_support::Json &entries)
    -> bool;
auto sanitize_compile_database(test_support::Json entries) -> CompileDatabase;

} // namespace spring::dev::tidy

#endif
