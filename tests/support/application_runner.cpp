#include "application_runner.h"
#include "test_environment.h"
#include "test_workspace.h"

#include "bounded_access.h"
#include "environment.h"
#include "platform.h"
#include "test_file_io.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <climits>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ios>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace test_support::application {

namespace fs = std::filesystem;

namespace {

constexpr unsigned kDefaultCompressThreadCap = 8U;
constexpr unsigned kDefaultDecompressThreadCap = 5U;

#ifdef SPRING2_EXECUTABLE
constexpr const char *kSpringExecutable = SPRING2_EXECUTABLE;
#else
constexpr const char *kSpringExecutable = "";
#endif
#ifdef SMOKE_TEST_ASSET_DIR
constexpr const char *kSmokeAssetDir = SMOKE_TEST_ASSET_DIR;
#else
constexpr const char *kSmokeAssetDir = "";
#endif
auto get_env(const char *name) -> std::string {
  const std::optional<std::string> value = test_support::read_process_env(name);
  if (!value.has_value()) {
    return {};
  }
  return *value;
}

struct BinaryLookup {
  const char *env_name = nullptr;
  const char *compiled_path = nullptr;
};

auto resolve_binary_path(BinaryLookup lookup) -> fs::path {
  const std::string env_value = get_env(lookup.env_name);
  if (!env_value.empty()) {
    return {env_value};
  }

  if (lookup.compiled_path != nullptr &&
      !std::string_view(lookup.compiled_path).empty()) {
    return {lookup.compiled_path};
  }

  const std::string build_dir = get_env("BUILD_DIR");
  if (!build_dir.empty()) {
#ifdef _WIN32
    return fs::path(build_dir) / "spring2.exe";
#else
    return fs::path(build_dir) / "spring2";
#endif
  }

  return {};
}

auto spring_binary_path() -> fs::path {
  const fs::path path = resolve_binary_path(
      {.env_name = "SPRING_BIN", .compiled_path = kSpringExecutable});
  INFO("Unable to resolve SPRING smoke-test binary path");
  REQUIRE(!path.empty());
  const std::string missing_message =
      std::string("Missing SPRING binary: ") + path.string();
  INFO(missing_message);
  REQUIRE(fs::exists(path));
  return path;
}

auto preview_binary_path() -> fs::path {
  const fs::path path = resolve_binary_path(
      {.env_name = "SPRING_PREVIEW_BIN", .compiled_path = kSpringExecutable});
  INFO("Unable to resolve SPRING preview binary path");
  REQUIRE(!path.empty());
  const std::string missing_message =
      std::string("Missing SPRING preview binary: ") + path.string();
  INFO(missing_message);
  REQUIRE(fs::exists(path));
  return path;
}

auto split_simple_args(const std::string &value) -> std::vector<std::string> {
  std::istringstream stream(value);
  std::vector<std::string> tokens;
  for (std::string token; stream >> token;) {
    tokens.push_back(token);
  }
  return tokens;
}

auto has_flag(const std::vector<std::string> &args, std::string_view short_flag,
              std::string_view long_flag) -> bool {
  return std::ranges::any_of(args, [&](const std::string &arg) -> bool {
    return arg == short_flag || arg == long_flag;
  });
}

void remove_existing_output_for_compress(const std::vector<std::string> &args) {
  if (!has_flag(args, "-c", "--compress")) {
    return;
  }

  for (std::size_t index = 0; index + 1 < args.size(); ++index) {
    if (spring::at(args, index) == "-o" ||
        spring::at(args, index) == "--output") {
      std::error_code ec;
      fs::remove(fs::path(spring::at(args, index + 1)), ec);
      return;
    }
  }
}

auto prepare_command_args(std::vector<std::string> args)
    -> std::vector<std::string> {
  const std::vector<std::string> extra_args =
      split_simple_args(get_env("SPRING_TEST_ARGS"));
  args.insert(args.begin(), extra_args.begin(), extra_args.end());

  const bool preview_command = has_flag(args, "-p", "--preview");
  if (!preview_command && !has_flag(args, "-v", "--verbose")) {
    args.insert(args.begin(), {"-v", "debug"});
  }

  remove_existing_output_for_compress(args);

  return args;
}

auto build_command_string(const std::vector<std::string> &command_args,
                          const fs::path *capture_path) -> std::string {
  std::ostringstream command;
  bool first = true;
  for (const std::string &arg : command_args) {
    if (!first) {
      command << ' ';
    }
    command << std::quoted(arg);
    first = false;
  }
  if (capture_path != nullptr) {
    command << " [stdout/stderr captured at "
            << std::quoted(capture_path->string()) << ']';
  }
  return command.str();
}

struct CommandRunResult {
  int status = 1;
  std::string command;
  std::string captured;
};

auto run_command_result(const fs::path &executable,
                        std::vector<std::string> args,
                        const fs::path *capture_path = nullptr)
    -> CommandRunResult {
  args = prepare_command_args(std::move(args));

  // When no external capture path is provided, redirect subprocess
  // stdout/stderr to a temp file so it does not flood the console.
  static std::atomic<unsigned> tmp_counter{0};
  fs::path own_capture_path;
  const bool using_own_capture = (capture_path == nullptr);
  if (using_own_capture) {
    const fs::path output_root = test_support::test_workspace_root();
    fs::create_directories(output_root);
    own_capture_path =
        output_root /
        ("spring2_smoke_" + std::to_string(spring::platform::process_id()) +
         "_" + std::to_string(tmp_counter.fetch_add(1)) + ".log");
    capture_path = &own_capture_path;
  }

  std::vector<std::string> command_args =
      split_simple_args(get_env("SPRING_BIN_WRAPPER"));
  command_args.push_back(executable.string());
  command_args.insert(command_args.end(), args.begin(), args.end());

  CommandRunResult result;
  result.command = build_command_string(command_args, capture_path);
  const auto process =
      spring::platform::run_process(command_args, capture_path);
  result.captured = process.launch_error;

  if (using_own_capture) {
    {
      std::ifstream log_file(own_capture_path);
      if (log_file.is_open()) {
        result.captured.append(std::istreambuf_iterator<char>(log_file),
                               std::istreambuf_iterator<char>());
      }
    }
    std::error_code ec;
    fs::remove(own_capture_path, ec);
  }

  result.status = process.status;
  return result;
}

auto run_command_status(const fs::path &executable,
                        std::vector<std::string> args,
                        const fs::path *capture_path = nullptr) -> int {
  return run_command_result(executable, std::move(args), capture_path).status;
}

void run_command(const fs::path &executable, std::vector<std::string> args,
                 const fs::path *capture_path = nullptr) {
  const CommandRunResult result =
      run_command_result(executable, std::move(args), capture_path);
  INFO(result.command);
  INFO(result.captured);
  const std::string failure_message =
      std::string("Smoke command failed: ") + result.command;
  INFO(failure_message);
  REQUIRE(result.status == 0);
}

using test_support::read_file_binary;

auto detect_cpu_threads() -> unsigned {
  const unsigned detected = std::thread::hardware_concurrency();
  return detected == 0 ? 1U : detected;
}

auto capped_threads(const char *env_name, unsigned fallback) -> unsigned {
  const std::string requested_text = get_env(env_name);
  unsigned requested = fallback;
  if (!requested_text.empty()) {
    try {
      std::size_t consumed = 0;
      const auto parsed = std::stoul(requested_text, &consumed);
      if (consumed == requested_text.size() && parsed >= 1UL) {
        requested =
            static_cast<unsigned>(std::min<decltype(parsed)>(parsed, UINT_MAX));
      }
    } catch (const std::exception &) {
      requested = fallback;
    }
  }
  return std::min(requested, detect_cpu_threads());
}

} // namespace

auto asset_path(const std::string &name) -> std::string {
  const fs::path path = fs::path(kSmokeAssetDir) / name;
  const std::string message =
      std::string("Missing smoke asset: ") + path.string();
  INFO(message);
  REQUIRE(fs::exists(path));
  return path.string();
}

void run_spring(const std::vector<std::string> &args) {
  run_command(spring_binary_path(), args);
}

auto run_spring_exit_code(const std::vector<std::string> &args) -> int {
  return run_command_status(spring_binary_path(), args);
}

auto run_preview_capture(const std::string &archive_path) -> std::string {
  const fs::path archive_fs_path(archive_path);
  const fs::path capture_path =
      archive_fs_path.parent_path() /
      (archive_fs_path.filename().string() + ".preview.out");
  run_command(preview_binary_path(), {"-p", archive_path}, &capture_path);
  return read_file_binary(capture_path);
}

auto run_spring_capture(const std::vector<std::string> &args) -> CapturedRun {
  CommandRunResult result = run_command_result(spring_binary_path(), args);
  return {.status = result.status, .output = std::move(result.captured)};
}

auto smoke_compress_threads() -> unsigned {
  return capped_threads("SMOKE_THREADS_COMPRESS", kDefaultCompressThreadCap);
}

auto smoke_decompress_threads() -> unsigned {
  return capped_threads("SMOKE_THREADS_DECOMPRESS",
                        kDefaultDecompressThreadCap);
}

} // namespace test_support::application
