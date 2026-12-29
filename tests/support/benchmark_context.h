#ifndef SPRING_BENCH_CONTEXT_H_
#define SPRING_BENCH_CONTEXT_H_

#include "display_format.h"
#include "measured_process.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spring::bench {

namespace fs = std::filesystem;

using test_support::CommandError;
using test_support::CommandMetrics;
using test_support::find_executable;
using test_support::format_fixed;
using test_support::format_thousands;
using test_support::print_line;
using test_support::RunOptions;

inline constexpr std::string_view kDiskPathSelectionMessage =
    "Disk-backed compression path selected based on estimated peak working "
    "memory and available memory.";

auto root_dir() -> fs::path;
auto env_value(const char *name) -> std::optional<std::string>;
auto env_or(const char *name, const std::string &fallback) -> std::string;
auto spring_binary() -> fs::path;
void ensure_spring_binary(const fs::path &binary);
auto run_process(const std::vector<std::string> &command,
                 const RunOptions &options = {}) -> CommandMetrics;

} // namespace spring::bench

#endif // SPRING_BENCH_CONTEXT_H_
