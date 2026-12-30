#include "environment.h"
#include "executable.h"
#include "platform.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep

#include <consoleapi.h>
#include <minwindef.h>
#include <stringapiset.h>
#include <winnls.h>
#endif

namespace {
namespace fs = std::filesystem;

enum class AnalysisMode : std::uint8_t { standard, deep_host, deep_arm64 };

auto cppcheck_path() -> fs::path {
  const auto configured = spring::read_environment_variable("CPPCHECK");
  const bool has_configured = configured && !configured->empty();
  const std::string name = has_configured ? *configured : "cppcheck";
  const auto result = has_configured && fs::is_regular_file(name)
                          ? std::optional<fs::path>(fs::absolute(name))
                          : spring::dev::find_executable(name);
  if (!result) {
    throw std::runtime_error(
        has_configured ? "CPPCHECK does not point to an executable: " + name
                       : "Missing required command: cppcheck");
  }
  return *result;
}

auto build_command(const fs::path &cppcheck,
                   const std::vector<fs::path> &targets, const fs::path &root,
                   AnalysisMode mode) -> std::vector<std::string> {
  std::vector<std::string> command{
      cppcheck.string(),
      "--quiet",
      "--error-exitcode=1",
      "--inline-suppr",
      mode == AnalysisMode::standard
          ? "--enable=warning,performance,portability,missingInclude"
          : "--enable=warning,performance,portability,missingInclude,style",
      "--library=std,posix,windows",
      "-D__BYTE_ORDER__=__ORDER_LITTLE_ENDIAN__",
      "-D__ORDER_LITTLE_ENDIAN__=1234",
      "-D__ORDER_BIG_ENDIAN__=4321",
      "-DLIBBSC_NO_UNALIGNED_ACCESS",
      "-DOPENSSL_VERSION_NUMBER=0x30000000L",
#ifdef _WIN32
      "-D_WIN32",
      "-DWIN32",
      "-DNOMINMAX",
      "-DWIN32_LEAN_AND_MEAN",
#elif defined(__APPLE__)
      "-D__APPLE__",
#else
      "-D__linux__",
#endif
      "--suppress=missingIncludeSystem",
  };
  const std::string doctest =
      (root / "tests/support/doctest/doctest.h").generic_string();
  // Doctest relies on implicit conversions.
  command.push_back("--suppress=noExplicitConstructor:" + doctest);
  if (mode != AnalysisMode::standard) {
    command.emplace_back("-DMAX_WBITS=15");
    command.emplace_back("-UDOCTEST_CONFIG_DISABLE");
    command.emplace_back("-UDOCTEST_CONFIG_NO_EXCEPTIONS");
    command.emplace_back("-UDOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS");
  }
  if (mode == AnalysisMode::deep_host) {
    command.emplace_back("--max-configs=12");
  } else if (mode == AnalysisMode::deep_arm64) {
#ifdef _WIN32
    command.emplace_back("-D_M_ARM64");
#else
    command.emplace_back("-D__aarch64__");
#endif
    constexpr std::array x86_defines{
        "-U_M_AMD64",     "-U_M_X64",        "-U_M_IX86_FP",   "-U__amd64",
        "-U__x86_64__",   "-ULIBBSC_x86_64", "-U__SSE2__",     "-U__SSE3__",
        "-U__SSSE3__",    "-U__SSE4_1__",    "-U__SSE4_2__",   "-U__AVX__",
        "-U__AVX2__",     "-U__AVX512F__",   "-U__AVX512VL__", "-U__AVX512BW__",
        "-U__AVX512DQ__", "-U__AVX512CD__",
    };
    command.insert(command.end(), x86_defines.begin(), x86_defines.end());
  }
  constexpr std::array includes{
      "include",
      "src",
      "src/app",
      "src/assays",
      "src/archive",
      "src/archive/inspection",
      "src/common",
      "src/compression",
      "src/compression/workflow",
      "src/compression/workflow/storage",
      "src/compression/workflow/grouped_lanes",
      "src/concurrency",
      "src/decompression",
      "src/decompression/workflow",
      "src/encode",
      "src/preprocess",
      "src/reorder",
      "src/resource",
      "tests/support",
      "vendor",
      "tools/dev",
      "tools/dev/support",
      "tools/dev/support/system-stubs",
  };
  for (const char *include : includes) {
    command.emplace_back("-I");
    command.push_back((root / include).string());
  }
  for (const auto &target : targets) {
    if (!fs::is_directory(target)) {
      continue;
    }
    std::vector<fs::path> exclusions;
    for (const auto &entry : fs::recursive_directory_iterator(target)) {
      if (entry.path().filename() == "CMakeFiles" && entry.is_directory()) {
        exclusions.push_back(entry.path());
      }
    }
    std::ranges::sort(exclusions);
    std::ranges::transform(
        exclusions, std::back_inserter(command),
        [](const auto &entry) { return "-i" + entry.string(); });
  }
  std::ranges::transform(targets, std::back_inserter(command),
                         [](const auto &target) { return target.string(); });
  return command;
}

#ifdef _WIN32
auto batch_argument(const std::string &argument) -> std::string {
  if (argument.find_first_of("\"\r\n") != std::string::npos) {
    throw std::runtime_error("A batch argument contains an invalid character.");
  }
  std::string quoted = "\"";
  for (const char character : argument) {
    if (character == '%') {
      quoted += '%';
    }
    quoted += character;
  }
  const auto trailing = argument.find_last_not_of('\\');
  if (trailing != std::string::npos) {
    quoted.append(argument.size() - trailing - 1, '\\');
  }
  return quoted + '"';
}

auto to_oem(const std::string &text) -> std::string {
  const int count =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                          static_cast<int>(text.size()), nullptr, 0);
  if (count == 0) {
    throw std::runtime_error("Invalid UTF-8 in batch command.");
  }
  std::wstring wide(static_cast<std::size_t>(count), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                          static_cast<int>(text.size()), wide.data(),
                          count) != count) {
    throw std::runtime_error("Cannot encode batch command.");
  }
  const UINT console_code_page = GetConsoleCP();
  const UINT code_page =
      console_code_page == 0 ? GetOEMCP() : console_code_page;
  if (code_page == CP_UTF8) {
    return text;
  }
  BOOL substituted = FALSE;
  const int bytes =
      WideCharToMultiByte(code_page, WC_NO_BEST_FIT_CHARS, wide.data(), count,
                          nullptr, 0, nullptr, &substituted);
  if (bytes == 0 || substituted != 0) {
    throw std::runtime_error("A batch command argument cannot be represented "
                             "in the console code page.");
  }
  std::string encoded(static_cast<std::size_t>(bytes), '\0');
  if (WideCharToMultiByte(code_page, WC_NO_BEST_FIT_CHARS, wide.data(), count,
                          encoded.data(), bytes, nullptr,
                          &substituted) != bytes ||
      substituted != 0) {
    throw std::runtime_error("Cannot encode batch command.");
  }
  return encoded;
}

class TemporaryBatch {
public:
  TemporaryBatch() {
    constexpr unsigned int kMaxAttempts = 100;
    const auto temp = fs::temp_directory_path();
    for (unsigned index = 0; index < kMaxAttempts; ++index) {
      directory_ = temp / ("spring-cppcheck-" +
                           std::to_string(spring::platform::process_id()) +
                           "-" + std::to_string(index));
      path_ = directory_ / "run.cmd";
      const auto created =
          spring::platform::create_private_directory(directory_);
      if (created.created && !created.permission_failed) {
        return;
      }
      if (created.permission_failed ||
          (created.error && created.error != std::errc::file_exists)) {
        throw std::system_error(created.error, "Cannot create batch directory");
      }
    }
    throw std::runtime_error("Cannot allocate a batch directory.");
  }
  TemporaryBatch(const TemporaryBatch &) = delete;
  auto operator=(const TemporaryBatch &) -> TemporaryBatch & = delete;
  TemporaryBatch(TemporaryBatch &&) = delete;
  auto operator=(TemporaryBatch &&) -> TemporaryBatch & = delete;
  ~TemporaryBatch() {
    std::error_code file_error;
    std::error_code directory_error;
    fs::remove(path_, file_error);
    fs::remove(directory_, directory_error);
    if (file_error || directory_error) {
      // Destructors must not throw while reporting cleanup failures.
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
      static_cast<void>(std::fprintf(
          stderr, "Cannot remove temporary cppcheck batch files: %d\n",
          (file_error ? file_error : directory_error).value()));
    }
  }
  [[nodiscard]] auto path() const -> const fs::path & { return path_; }

private:
  fs::path directory_;
  fs::path path_;
};

auto run_batch(const std::vector<std::string> &command)
    -> spring::platform::ProcessResult {
  const TemporaryBatch batch;
  const std::string path = batch.path().string();
  if (path.find_first_of("%!") != std::string::npos) {
    throw std::runtime_error("The temporary directory cannot contain '%' or "
                             "'!' for a batch command.");
  }
  std::string line = "@";
  for (const auto &argument : command) {
    if (line.size() > 1) {
      line += ' ';
    }
    line += batch_argument(argument);
  }
  const std::string encoded = to_oem(line + "\r\n");
  std::ofstream output(batch.path(), std::ios::binary);
  output.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
  output.close();
  if (!output) {
    throw std::runtime_error("Cannot write temporary cppcheck batch file.");
  }
  const auto comspec = spring::read_environment_variable("COMSPEC");
  const auto interpreter = spring::dev::find_executable(
      comspec && !comspec->empty() ? *comspec : "cmd");
  if (!interpreter) {
    throw std::runtime_error("Cannot find the Windows command interpreter.");
  }
  return spring::platform::run_process(
      {interpreter->string(), "/d", "/v:off", "/c", path}, nullptr);
}
#endif

auto run_cppcheck(const std::vector<std::string> &command)
    -> spring::platform::ProcessResult {
#ifdef _WIN32
  std::string extension = fs::path(command.front()).extension().string();
  std::ranges::transform(extension, extension.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  if (extension == ".bat" || extension == ".cmd") {
    return run_batch(command);
  }
#endif
  return spring::platform::run_process(command, nullptr);
}
} // namespace

// The standard main signature requires mutable argv.
// NOLINTNEXTLINE(misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    const fs::path root(SPRING_DEV_ROOT_DIR);
    const fs::path cppcheck = cppcheck_path();
    std::vector<fs::path> targets;
    bool deep = false;
    const auto arguments = std::span(argv, static_cast<std::size_t>(argc));
    for (const char *argument : arguments.subspan(arguments.empty() ? 0 : 1)) {
      if (std::string(argument) == "--deep") {
        deep = true;
      } else {
        targets.push_back(fs::weakly_canonical(root / argument));
      }
    }
    if (targets.empty()) {
      targets = {root / "src", root / "vendor", root / "tests"};
    }
    fs::current_path(root);
    const auto run = [&](AnalysisMode mode, const char *description) {
      std::cout << "Running cppcheck " << description << "on " << targets.size()
                << " targets...\n"
                << std::flush;
      const auto result =
          run_cppcheck(build_command(cppcheck, targets, root, mode));
      if (!result.launch_error.empty()) {
        std::cerr << result.launch_error << '\n';
      }
      return result.status;
    };
    if (!deep) {
      return run(AnalysisMode::standard, "");
    }
    const int host_status = run(AnalysisMode::deep_host, "(deep host) ");
    const int arm_status = run(AnalysisMode::deep_arm64, "(ARM64) ");
    return host_status != 0 ? host_status : arm_status;
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(std::fputs("cppcheck: unknown error\n", stderr));
    return 1;
  }
}
