// spring-bench command dispatch.

#include "benchmark_commands.h"

#include <cstddef>
#include <exception>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace spring::bench {

namespace {

constexpr std::string_view kUsage =
    "Usage: spring-bench <command>\n"
    "  quick [input_fastq]  small lossless round trip\n"
    "  regression           CI performance guard and JSON report\n"
    "  prepare-inputs       download the large paired-end inputs\n"
    "  thread-crc           compare CRCs across thread counts\n"
    "  memory|disk|legacy   comparison run that stores a JSON result\n"
    "  report               print tables from the stored results\n"
    "  vendor [options]     compare vendored-library benchmarks to baseline";

auto dispatch(const std::string &command, const std::vector<std::string> &args)
    -> int {
  if (command == "quick") {
    return run_quick(args);
  }
  if (command == "vendor") {
    return run_vendor(args);
  }
  if (!args.empty()) {
    throw std::runtime_error(command + " takes no arguments.");
  }
  if (command == "regression") {
    return run_regression();
  }
  if (command == "prepare-inputs") {
    return run_prepare_inputs();
  }
  if (command == "thread-crc") {
    return run_thread_crc();
  }
  if (command == "memory") {
    return run_comparison("current_memory");
  }
  if (command == "disk") {
    return run_comparison("current_disk");
  }
  if (command == "legacy") {
    return run_comparison("legacy");
  }
  if (command == "report") {
    return run_report();
  }
  std::cerr << kUsage << '\n';
  return 2;
}

} // namespace
} // namespace spring::bench

// All exceptions from dispatch are caught at this program boundary.
// NOLINTNEXTLINE(bugprone-exception-escape)
auto main(int argc, char **argv) -> int {
  try {
    if (argc <= 1) {
      std::cerr << spring::bench::kUsage << '\n';
      return 2;
    }
    const auto arguments =
        std::span(argv, static_cast<std::size_t>(argc)).subspan(1);
    const auto remaining = arguments.subspan(1);
    const std::vector<std::string> args(remaining.begin(), remaining.end());
    return spring::bench::dispatch(arguments.front(), args);
  } catch (const std::exception &error) {
    std::cerr << "spring-bench: " << error.what() << '\n';
    return 1;
  } catch (...) {
    std::cerr << "spring-bench: unknown error\n";
    return 1;
  }
}
