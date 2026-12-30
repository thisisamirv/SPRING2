#include "benchmark_context.h"
#include "common/environment.h"
#include "measured_process.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#ifndef SPRING_BENCH_ROOT_DIR
#define SPRING_BENCH_ROOT_DIR "."
#endif

namespace spring::bench {

auto root_dir() -> fs::path {
  return env_or("SPRING_BENCH_ROOT", SPRING_BENCH_ROOT_DIR);
}

auto env_value(const char *name) -> std::optional<std::string> {
  auto value = spring::read_environment_variable(name);
  if (!value || value->empty()) {
    return std::nullopt;
  }
  return value;
}

auto env_or(const char *name, const std::string &fallback) -> std::string {
  return env_value(name).value_or(fallback);
}

auto spring_binary() -> fs::path {
  if (const auto configured = env_value("SPRING_BIN")) {
    return fs::absolute(*configured);
  }
#ifdef _WIN32
  const std::string name = "spring2.exe";
#else
  const std::string name = "spring2";
#endif
  const fs::path build = root_dir() / "out" / "build";
  if (!fs::exists(build / name)) {
    // Multi-config generators place binaries in a config subdirectory.
    for (const char *config :
         {"Debug", "Release", "RelWithDebInfo", "MinSizeRel"}) {
      if (fs::exists(build / config / name)) {
        return build / config / name;
      }
    }
  }
  return build / name;
}

void ensure_spring_binary(const fs::path &binary) {
  if (fs::exists(binary)) {
    return;
  }
  const std::string build = (root_dir() / "out" / "build").string();
  std::vector<std::string> configure{
      "cmake", "-S", root_dir().string(), "-B", build,
  };
  if (find_executable("ninja")) {
    configure.insert(configure.end(), {"-G", "Ninja"});
  }
  run_process(configure);
  run_process({"cmake", "--build", build, "--target", "spring2", "--parallel"});
}

auto run_process(const std::vector<std::string> &command,
                 const RunOptions &options) -> CommandMetrics {
  RunOptions configured = options;
  if (configured.working_directory.empty()) {
    configured.working_directory = root_dir();
  }
  return test_support::execute_process(command, configured);
}

} // namespace spring::bench
