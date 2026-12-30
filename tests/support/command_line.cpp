#include "command_line.h"

#include "doctest/doctest.h"
#include "platform.h"
#include <atomic>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace test_support {
namespace fs = std::filesystem;
namespace {
#ifdef SPRING2_EXECUTABLE
constexpr const char *kSpringExecutable = SPRING2_EXECUTABLE;
#else
constexpr const char *kSpringExecutable = "spring2";
#endif

} // namespace

ScopedCoutCapture::ScopedCoutCapture(std::ostream &output)
    : previous_(std::cout.rdbuf(output.rdbuf())) {}

ScopedCoutCapture::~ScopedCoutCapture() noexcept {
  try {
    std::cout.rdbuf(previous_);
  } catch (...) {
    std::terminate();
  }
}

auto shell_quote(const std::string &value) -> std::string {
#ifdef _WIN32
  if (value.find_first_of(" \t\"&|<>^%") == std::string::npos) {
    return value;
  }
  std::string quoted = "\"";
  std::size_t backslash_count = 0;
  for (const char ch : value) {
    if (ch == '\\') {
      ++backslash_count;
      continue;
    }
    if (ch == '"') {
      quoted.append((backslash_count * 2) + 1, '\\');
      quoted.push_back('"');
      backslash_count = 0;
      continue;
    }
    quoted.append(backslash_count, '\\');
    backslash_count = 0;
    quoted.push_back(ch);
  }
  quoted.append(backslash_count * 2, '\\');
  quoted.push_back('"');
  return quoted;
#else
  std::string quoted = "'";
  for (const char ch : value) {
    if (ch == '\'') {
      quoted += "'\\''";
      continue;
    }
    quoted.push_back(ch);
  }
  quoted.push_back('\'');
  return quoted;
#endif
}

auto spring_exe() -> std::string { return shell_quote(kSpringExecutable); }

auto spring_command(const std::vector<std::string> &args) -> std::string {
  std::ostringstream command;
  command << spring_exe();
  for (const std::string &arg : args) {
    command << ' ' << shell_quote(arg);
  }
  return command.str();
}

auto system_status(const std::string &cmd) -> int {
  // Integration tests intentionally invoke the platform command processor.
#ifdef _WIN32
  // cmd.exe strips the first and last quote of a line that starts with a
  // quote, which breaks a quoted executable path containing spaces; wrapping
  // the whole command in one more pair of quotes keeps it intact.
  const std::string wrapped = "\"" + cmd + "\"";
  // NOLINTNEXTLINE(bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe)
  const int status = std::system(wrapped.c_str());
#else
  // NOLINTNEXTLINE(bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe)
  const int status = std::system(cmd.c_str());
#endif
  return spring::platform::normalize_process_status(status);
}

void run_spring(const std::string &cmd) {
  static std::atomic<unsigned> counter{0};
  const fs::path tmp_log =
      fs::temp_directory_path() /
      ("spring2_int_" + std::to_string(counter.fetch_add(1)) + ".log");

  const std::string redirect_cmd =
      cmd + " > " + shell_quote(tmp_log.string()) + " 2>&1";
  const int status = system_status(redirect_cmd);

  std::string captured;
  {
    std::ifstream log_input(tmp_log, std::ios::binary);
    if (log_input.is_open()) {
      captured.assign(std::istreambuf_iterator<char>(log_input),
                      std::istreambuf_iterator<char>());
    }
  }
  std::error_code error;
  fs::remove(tmp_log, error);

  INFO("spring2 output:\n" << captured);
  REQUIRE(status == 0);
}

} // namespace test_support
