#include "command_line.h"

#include "doctest/doctest.h"
#include "platform.h"
#include <algorithm>
#include <atomic>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep
// windows.h must precede the dependent Win32 headers.
#include <errhandlingapi.h>
#include <minwindef.h>
#include <processenv.h>
#endif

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

auto spring_binary() -> std::string { return kSpringExecutable; }

auto system_status(const std::vector<std::string> &args,
                   const fs::path &capture, bool capture_stderr) -> int {
#ifdef _WIN32
  auto command = args;
  if (!command.empty() && command.front() == "tar") {
    const DWORD required =
        SearchPathW(nullptr, L"tar", L".exe", 0, nullptr, nullptr);
    if (required == 0) {
      throw std::system_error(static_cast<int>(GetLastError()),
                              std::system_category(), "Cannot find tar");
    }
    std::wstring path(required, L'\0');
    const DWORD length =
        SearchPathW(nullptr, L"tar", L".exe", required, path.data(), nullptr);
    if (length == 0 || length >= required) {
      throw std::runtime_error("Cannot resolve tar executable");
    }
    path.resize(length);
    const auto utf8 = fs::path(path).u8string();
    command.front() = std::string(utf8.begin(), utf8.end());
  }
#else
  const auto &command = args;
#endif
  const auto result = spring::platform::run_process(
      command, {
                   .stdout_path = capture.empty() ? nullptr : &capture,
                   .capture_stderr = capture_stderr,
                   .inherit_stderr = !capture_stderr,
               });
  if (!result.launch_error.empty()) {
    throw std::runtime_error(result.launch_error);
  }
  return result.status;
}

auto tar_create(const TarCreateOptions &options) -> int {
  std::vector<std::string> names;
  for (const auto &entry : fs::directory_iterator(options.directory)) {
    const auto name = entry.path().filename().string();
#ifndef _WIN32
    if (name.starts_with('.')) {
      continue;
    }
#endif
    names.push_back(name);
  }
  std::ranges::sort(names);
  const auto absolute_archive = fs::absolute(options.archive);
  const auto relative_archive =
      absolute_archive.lexically_relative(fs::current_path());
  const auto archive_path = relative_archive.empty()
                                ? absolute_archive
                                : fs::path(".") / relative_archive;
  std::vector<std::string> args{
      "tar", "-C", options.directory.string(), "-cf", archive_path.string(),
      "--",
  };
  args.insert(args.end(), names.begin(), names.end());
  return system_status(args);
}

void run_spring(const std::vector<std::string> &args) {
  static std::atomic<unsigned> counter{0};
  const fs::path tmp_log =
      fs::temp_directory_path() /
      ("spring2_int_" + std::to_string(spring::platform::process_id()) + "_" +
       std::to_string(counter.fetch_add(1)) + ".log");
  const int status = system_status(args, tmp_log);
  std::ifstream input(tmp_log, std::ios::binary);
  const std::string captured{std::istreambuf_iterator<char>(input),
                             std::istreambuf_iterator<char>()};
  if (!input && !input.eof()) {
    throw std::runtime_error("Cannot read command output: " + tmp_log.string());
  }
  input.close();
  std::error_code error;
  fs::remove(tmp_log, error);
  if (error) {
    throw std::system_error(error, "Cannot remove command output");
  }
  INFO("spring2 output:\n" << captured);
  REQUIRE(status == 0);
}

} // namespace test_support
