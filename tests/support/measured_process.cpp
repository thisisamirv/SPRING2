// Child process execution with live output capture and resource metrics.

#include "measured_process.h"

#include "common/environment.h"
#include "common/stream_modes.h"
#include "display_format.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep
// windows.h must precede psapi.h.
#include <errhandlingapi.h>
#include <fileapi.h>
#include <handleapi.h>
#include <minwinbase.h>
#include <minwindef.h>
#include <namedpipeapi.h>
#include <processenv.h>
#include <processthreadsapi.h>
#include <psapi.h>
#include <synchapi.h>
#include <winbase.h>
#include <winnt.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <iterator>
#include <poll.h>
// POSIX kill and signal constants are declared by this header.
// NOLINTNEXTLINE(hicpp-deprecated-headers,modernize-deprecated-headers)
#include <signal.h>
#include <sys/resource.h> // IWYU pragma: keep
#include <sys/time.h>     // IWYU pragma: keep
#include <sys/types.h>    // IWYU pragma: keep
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace test_support {
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kReadChunk = 4096;
#ifndef _WIN32
constexpr int kPollMilliseconds = 100;
#endif

// Splits output on '\n' and '\r' so progress updates appear live in CI logs.
class LineSink {
public:
  LineSink(const RunOptions &options, std::string &captured)
      : echo_(options.echo), captured_(captured) {
    if (!options.log_path.empty()) {
      fs::create_directories(options.log_path.parent_path());
      log_.open(options.log_path, spring::binary_open_mode(std::ios::trunc));
      if (!log_) {
        throw std::runtime_error("Cannot write log " +
                                 options.log_path.string());
      }
    }
  }

  void feed(std::string_view chunk) {
    for (const char current : chunk) {
      const bool after_cr = previous_cr_;
      previous_cr_ = current == '\r';
      if (current == '\n' && after_cr) {
        continue;
      }
      if (current == '\n' || current == '\r') {
        emit();
      } else {
        pending_ += current;
      }
    }
  }

  void finish() {
    if (!pending_.empty()) {
      emit();
    }
  }

private:
  void emit() {
    pending_ += '\n';
    captured_.get() += pending_;
    if (echo_) {
      std::cout << pending_ << std::flush;
    }
    if (log_.is_open()) {
      log_ << pending_ << std::flush;
    }
    pending_.clear();
  }

  bool echo_;
  bool previous_cr_ = false;
  std::reference_wrapper<std::string> captured_;
  std::string pending_;
  std::ofstream log_;
};

using Clock = std::chrono::steady_clock;

auto seconds_since(Clock::time_point start) -> double {
  return std::chrono::duration<double>(Clock::now() - start).count();
}

#ifdef _WIN32

// Quoting rules understood by the Microsoft C runtime's argv parser.
auto quote_argument(const std::wstring &argument) -> std::wstring {
  if (!argument.empty() &&
      argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
    return argument;
  }
  std::wstring quoted = L"\"";
  std::size_t backslashes = 0;
  for (const wchar_t current : argument) {
    if (current == L'\\') {
      ++backslashes;
      continue;
    }
    if (current == L'"') {
      quoted.append((backslashes * 2) + 1, L'\\');
    } else {
      quoted.append(backslashes, L'\\');
    }
    backslashes = 0;
    quoted += current;
  }
  quoted.append(backslashes * 2, L'\\');
  quoted += L'"';
  return quoted;
}

struct Handle {
  HANDLE value = nullptr;
  Handle() = default;
  Handle(const Handle &) = delete;
  auto operator=(const Handle &) -> Handle & = delete;
  Handle(Handle &&) = delete;
  auto operator=(Handle &&) -> Handle & = delete;
  ~Handle() { reset(); }
  void reset() {
    if (value != nullptr) {
      CloseHandle(value);
      value = nullptr;
    }
  }
};

auto filetime_seconds(const FILETIME &time) -> double {
  constexpr double kTicksPerSecond = 1e7;
  ULARGE_INTEGER ticks{};
  ticks.LowPart = time.dwLowDateTime;
  ticks.HighPart = time.dwHighDateTime;
  return static_cast<double>(ticks.QuadPart) / kTicksPerSecond;
}

// Returns true when the timeout expired.
auto execute(const std::vector<std::string> &command, const RunOptions &options,
             LineSink &sink, CommandMetrics &metrics) -> bool {
  std::wstring command_line;
  for (const std::string &argument : command) {
    if (!command_line.empty()) {
      command_line += L' ';
    }
    command_line += quote_argument(fs::path(argument).wstring());
  }

  // A large buffer and a short wait keep the child from stalling on output,
  // which would inflate its measured time.
  constexpr DWORD kPipeBuffer = 1024 * 1024;
  constexpr DWORD kWaitMilliseconds = 10;
  SECURITY_ATTRIBUTES inherit{
      .nLength = sizeof(SECURITY_ATTRIBUTES),
      .lpSecurityDescriptor = nullptr,
      .bInheritHandle = TRUE,
  };
  Handle read_end;
  Handle write_end;
  if (CreatePipe(&read_end.value, &write_end.value, &inherit, kPipeBuffer) ==
          0 ||
      SetHandleInformation(read_end.value, HANDLE_FLAG_INHERIT, 0) == 0) {
    throw std::runtime_error("Cannot create an output pipe.");
  }
  Handle stderr_file;
  if (!options.stderr_path.empty()) {
    stderr_file.value = CreateFileW(
        options.stderr_path.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stderr_file.value == INVALID_HANDLE_VALUE) {
      stderr_file.value = nullptr;
      throw std::runtime_error("Cannot open stderr file " +
                               options.stderr_path.string() + ".");
    }
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  startup.hStdOutput = write_end.value;
  startup.hStdError =
      stderr_file.value != nullptr ? stderr_file.value : write_end.value;
  PROCESS_INFORMATION info{};
  const Clock::time_point start = Clock::now();
  const std::wstring directory = options.working_directory.wstring();
  if (CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, TRUE, 0,
                     nullptr, directory.empty() ? nullptr : directory.c_str(),
                     &startup, &info) == 0) {
    throw std::runtime_error("Cannot start " + command.front() + " (error " +
                             std::to_string(GetLastError()) + ").");
  }
  Handle process;
  process.value = info.hProcess;
  Handle thread;
  thread.value = info.hThread;
  write_end.reset();
  stderr_file.reset();

  std::array<char, kReadChunk> buffer{};
  const auto drain = [&]() -> bool {
    DWORD available = 0;
    DWORD count = 0;
    if (!PeekNamedPipe(read_end.value, nullptr, 0, nullptr, &available,
                       nullptr) ||
        available == 0 ||
        !ReadFile(read_end.value, buffer.data(),
                  static_cast<DWORD>(buffer.size()), &count, nullptr)) {
      return false;
    }
    sink.feed({buffer.data(), count});
    return count > 0;
  };

  bool timed_out = false;
  while (true) {
    if (options.timeout_seconds > 0 &&
        seconds_since(start) >= options.timeout_seconds) {
      timed_out = true;
      TerminateProcess(process.value, 1);
      WaitForSingleObject(process.value, INFINITE);
      break;
    }
    const bool had_output = drain();
    if (options.on_tick) {
      options.on_tick();
    }
    if (WaitForSingleObject(process.value,
                            had_output ? 0 : kWaitMilliseconds) ==
        WAIT_OBJECT_0) {
      break;
    }
  }
  while (drain()) {
  }
  metrics.elapsed_seconds = seconds_since(start);

  DWORD exit_code = 0;
  GetExitCodeProcess(process.value, &exit_code);
  metrics.return_code = static_cast<int>(exit_code);
  FILETIME created{};
  FILETIME exited{};
  FILETIME kernel{};
  FILETIME user{};
  if (GetProcessTimes(process.value, &created, &exited, &kernel, &user) != 0) {
    metrics.user_seconds = filetime_seconds(user);
    metrics.system_seconds = filetime_seconds(kernel);
  }
  PROCESS_MEMORY_COUNTERS counters{};
  if (GetProcessMemoryInfo(process.value, &counters, sizeof(counters))) {
    constexpr std::size_t kBytesPerKibibyte = 1024;
    metrics.max_rss_kb = static_cast<std::int64_t>(counters.PeakWorkingSetSize /
                                                   kBytesPerKibibyte);
  }
  return timed_out;
}

#else

// NOLINTNEXTLINE(misc-include-cleaner)
auto timeval_seconds(const timeval &time) -> double {
  constexpr double kMicrosecondsPerSecond = 1e6;
  return static_cast<double>(time.tv_sec) +
         (static_cast<double>(time.tv_usec) / kMicrosecondsPerSecond);
}

// Returns true when the timeout expired.
auto execute(const std::vector<std::string> &command, const RunOptions &options,
             LineSink &sink, CommandMetrics &metrics) -> bool {
  std::vector<std::string> storage = command;
  std::vector<char *> argv;
  argv.reserve(storage.size() + 1);
  std::ranges::transform(storage, std::back_inserter(argv),
                         // execvp requires mutable character pointers.
                         // cppcheck-suppress constParameterReference
                         [](std::string &argument) { return argument.data(); });
  argv.push_back(nullptr);
  const std::string directory = options.working_directory.string();

  std::array<int, 2> pipe_ends{};
#ifdef __linux__
  if (pipe2(pipe_ends.data(), O_CLOEXEC) != 0) {
#else
  // The fallback cannot set close-on-exec atomically, unlike pipe2.
  // NOLINTNEXTLINE(android-cloexec-pipe)
  if (pipe(pipe_ends.data()) != 0) {
#endif
    throw std::runtime_error("Cannot create an output pipe.");
  }
#ifndef __linux__
  for (const int descriptor : pipe_ends) {
    // POSIX fcntl requires a variadic argument for F_SETFD.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
    if (fcntl(descriptor, F_SETFD, FD_CLOEXEC) == -1) {
      const int error = errno;
      close(pipe_ends.at(0));
      close(pipe_ends.at(1));
      throw std::system_error(error, std::generic_category(),
                              "Cannot set close-on-exec on output pipe.");
    }
  }
#endif
  int stderr_file = -1;
  if (!options.stderr_path.empty()) {
    constexpr mode_t kStderrFileMode = 0600; // NOLINT(misc-include-cleaner)
    // The creation mode is required with O_CREAT.
    stderr_file =
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg,misc-include-cleaner)
        open(options.stderr_path.c_str(),
             // NOLINTNEXTLINE(misc-include-cleaner)
             O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, kStderrFileMode);
    if (stderr_file < 0) {
      close(pipe_ends.at(0));
      close(pipe_ends.at(1));
      throw std::runtime_error("Cannot open stderr file " +
                               options.stderr_path.string() + ".");
    }
  }
  std::cout << std::flush;
  const Clock::time_point start = Clock::now();
  const pid_t child = fork(); // NOLINT(misc-include-cleaner)
  if (child < 0) {
    close(pipe_ends.at(0));
    close(pipe_ends.at(1));
    if (stderr_file >= 0) {
      close(stderr_file);
    }
    throw std::runtime_error("Cannot fork " + command.front() + ".");
  }
  if (child == 0) {
    dup2(pipe_ends.at(1), STDOUT_FILENO);
    dup2(stderr_file >= 0 ? stderr_file : pipe_ends.at(1), STDERR_FILENO);
    if (stderr_file >= 0) {
      close(stderr_file);
    }
    close(pipe_ends.at(0));
    close(pipe_ends.at(1));
    if (directory.empty() || chdir(directory.c_str()) == 0) {
      execvp(argv.front(), argv.data());
    }
    std::perror(argv.front());
    constexpr int kCommandNotFoundStatus = 127;
    _exit(kCommandNotFoundStatus);
  }
  close(pipe_ends.at(1));
  if (stderr_file >= 0) {
    close(stderr_file);
  }

  std::array<char, kReadChunk> buffer{};
  bool timed_out = false;
  bool output_open = true;
  int status = 0;
  rusage usage{};
  while (true) {
    if (!timed_out && options.timeout_seconds > 0 &&
        seconds_since(start) >= options.timeout_seconds) {
      timed_out = true;
      kill(child, SIGKILL); // NOLINT(misc-include-cleaner)
    }
    if (options.on_tick) {
      options.on_tick();
    }
    // NOLINTNEXTLINE(misc-include-cleaner)
    pollfd descriptor{
        .fd = output_open ? pipe_ends.at(0) : -1,
        .events = POLLIN, // NOLINT(misc-include-cleaner)
        .revents = 0,
    };
    // NOLINTNEXTLINE(misc-include-cleaner)
    if (poll(&descriptor, 1, kPollMilliseconds) > 0) {
      // NOLINTNEXTLINE(misc-include-cleaner)
      const ssize_t count = read(pipe_ends.at(0), buffer.data(), buffer.size());
      if (count > 0) {
        sink.feed({buffer.data(), static_cast<std::size_t>(count)});
        continue;
      }
      output_open = count < 0 && errno == EINTR;
    }
    const pid_t finished =
        wait4(child, &status, WNOHANG, &usage); // NOLINT(misc-include-cleaner)
    if (finished == child) {
      break;
    }
    if (finished < 0 && errno != EINTR) {
      close(pipe_ends.at(0));
      throw std::runtime_error("Cannot wait for " + command.front() + ".");
    }
  }
  // Drain what the child wrote before exiting, without waiting on descendants.
  pollfd descriptor{.fd = pipe_ends.at(0), .events = POLLIN, .revents = 0};
  while (output_open && poll(&descriptor, 1, 0) > 0) {
    const ssize_t count = read(pipe_ends.at(0), buffer.data(), buffer.size());
    if (count <= 0) {
      break;
    }
    sink.feed({buffer.data(), static_cast<std::size_t>(count)});
  }
  close(pipe_ends.at(0));
  metrics.elapsed_seconds = seconds_since(start);
  // NOLINTBEGIN(misc-include-cleaner)
  metrics.return_code =
      WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
  // NOLINTEND(misc-include-cleaner)
  metrics.user_seconds = timeval_seconds(usage.ru_utime);
  metrics.system_seconds = timeval_seconds(usage.ru_stime);
#ifdef __APPLE__
  constexpr std::int64_t kBytesPerKibibyte = 1024;
  metrics.max_rss_kb =
      static_cast<std::int64_t>(usage.ru_maxrss / kBytesPerKibibyte);
#else
  // glibc exposes ru_maxrss through an ABI padding union on some targets.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access)
  metrics.max_rss_kb = static_cast<std::int64_t>(usage.ru_maxrss);
#endif
  return timed_out;
}

#endif

} // namespace

auto CommandMetrics::cpu_percent() const -> std::optional<std::string> {
  if (!user_seconds || !system_seconds || elapsed_seconds <= 0) {
    return std::nullopt;
  }
  constexpr double kPercent = 100;
  return format_fixed((*user_seconds + *system_seconds) / elapsed_seconds *
                          kPercent,
                      0) +
         "%";
}

auto execute_process(const std::vector<std::string> &command,
                     const RunOptions &options) -> CommandMetrics {
  CommandMetrics metrics;
  LineSink sink(options, metrics.output);
  const bool timed_out = execute(command, options, sink, metrics);
  sink.finish();
  if (timed_out) {
    throw CommandError(command.front() + " exceeded " +
                           format_fixed(options.timeout_seconds,
                                        options.timeout_seconds < 1 ? 3 : 0) +
                           " seconds.",
                       metrics.output);
  }
  if (options.check && metrics.return_code != 0) {
    std::string joined;
    for (const std::string &argument : command) {
      joined += argument + ' ';
    }
    throw CommandError("Command failed with exit code " +
                           std::to_string(metrics.return_code) + ": " + joined,
                       metrics.output);
  }
  return metrics;
}

auto find_executable(const std::string &name) -> std::optional<fs::path> {
#ifdef _WIN32
  constexpr char kSeparator = ';';
  const std::array<std::string, 3> suffixes{".exe", ".bat", ".cmd"};
#else
  constexpr char kSeparator = ':';
  const std::array<std::string, 1> suffixes{""};
#endif
  const std::string search =
      spring::read_environment_variable("PATH").value_or("");
  std::size_t begin = 0;
  while (begin <= search.size()) {
    const std::size_t end =
        std::min(search.find(kSeparator, begin), search.size());
    const fs::path directory = search.substr(begin, end - begin);
    for (const std::string &suffix : suffixes) {
      std::error_code error;
      fs::path candidate = directory / (name + suffix);
      if (!directory.empty() && fs::is_regular_file(candidate, error)) {
        return candidate;
      }
    }
    begin = end + 1;
  }
  return std::nullopt;
}

} // namespace test_support
