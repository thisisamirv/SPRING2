#include "bounded_access.h"
#include "executable.h"
#include "platform.h"

#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;

auto run(const std::vector<std::string> &command) -> int {
  const auto result = spring::platform::run_process(command, nullptr);
  if (!result.launch_error.empty()) {
    std::cerr << result.launch_error << '\n';
  }
  return result.status;
}

auto find_smoke_test(const fs::path &build) -> fs::path {
  for (const char *name : {
           "smoke-tests",
           "smoke-tests.exe",
           "Release/smoke-tests",
           "Release/smoke-tests.exe",
           "Debug/smoke-tests",
           "Debug/smoke-tests.exe",
           "RelWithDebInfo/smoke-tests",
           "RelWithDebInfo/smoke-tests.exe",
       }) {
    const fs::path candidate = build / name;
    if (fs::is_regular_file(candidate)) {
      return candidate;
    }
  }
  throw std::runtime_error("Expected smoke test binary under " +
                           build.string());
}

void set_environment(const char *name, const std::string &value) {
  if (!spring::platform::set_environment(name, value.c_str())) {
    throw std::runtime_error(
        std::string("Unable to set environment variable: ") + name);
  }
}
} // namespace

// The standard main signature requires mutable argv.
// NOLINTNEXTLINE(misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    const fs::path root(SPRING_DEV_ROOT_DIR);
    fs::path build = root / "out" / "build";
    constexpr std::string_view kBuildDirPrefix = "--build-dir=";
    const auto arguments = std::span(argv, static_cast<std::size_t>(argc));
    for (std::size_t index = 1; index < arguments.size(); ++index) {
      const std::string_view arg(spring::at(arguments, index));
      if (arg == "--help" || arg == "-h") {
        std::cout << "Usage: spring-valgrind-smoke [--build-dir DIR]\n";
        return 0;
      }
      if ((arg == "--build-dir" || arg == "-b") &&
          index + 1 < arguments.size()) {
        build = spring::at(arguments, ++index);
      } else if (arg.starts_with(kBuildDirPrefix) &&
                 arg.size() > kBuildDirPrefix.size()) {
        build = std::string(arg.substr(kBuildDirPrefix.size()));
      } else {
        throw std::runtime_error("Invalid argument: " + std::string(arg));
      }
    }
    build = fs::absolute(build);
    if (!spring::dev::find_executable("valgrind")) {
      throw std::runtime_error("Missing required command: valgrind");
    }
    if (!fs::is_directory(build)) {
      throw std::runtime_error(
          "Expected build directory at " + build.string() +
          "\nConfigure SPRING2 first, for example: cmake -S " + root.string() +
          " -B " + build.string());
    }
    fs::current_path(root);
    const auto cmake = spring::dev::find_executable("cmake");
    if (!cmake) {
      throw std::runtime_error("Missing required command: cmake");
    }
    const int build_status = run({
        cmake->string(),
        "--build",
        build.string(),
        "--target",
        "smoke-tests",
        "--parallel",
    });
    if (build_status != 0) {
      return build_status;
    }
    const auto smoke = find_smoke_test(build);
    set_environment("SPRING_BIN_WRAPPER",
                    "valgrind --leak-check=full "
                    "--show-leak-kinds=definite,indirect,possible "
                    "--errors-for-leak-kinds=definite,indirect "
                    "--error-exitcode=1 --quiet");
    set_environment("RUNNING_ON_VALGRIND", "1");
    set_environment("BUILD_DIR", build.string());
    return run({smoke.string()});
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(std::fputs("valgrind: unknown error\n", stderr));
    return 1;
  }
}
