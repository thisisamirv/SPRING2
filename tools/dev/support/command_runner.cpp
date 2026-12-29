#include "command_runner.h"
#include "platform.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace spring::dev::tidy {
namespace {
namespace fs = std::filesystem;

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read command output: " + path.string());
  }
  const std::string result{std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read command output: " + path.string());
  }
  return result;
}

class CaptureFiles {
public:
  CaptureFiles(fs::path stdout_path, fs::path stderr_path)
      : stdout_path_(std::move(stdout_path)),
        stderr_path_(std::move(stderr_path)) {}
  ~CaptureFiles() {
    for (const auto &path : {stdout_path_, stderr_path_}) {
      std::error_code error;
      fs::remove(path, error);
      if (error) {
        std::cerr << "Cannot remove command capture " << path.string() << ": "
                  << error.message() << '\n';
      }
    }
  }
  auto stdout_path() const -> const fs::path & { return stdout_path_; }
  auto stderr_path() const -> const fs::path & { return stderr_path_; }

private:
  fs::path stdout_path_;
  fs::path stderr_path_;
};
} // namespace

CommandRunner::CommandRunner()
    : directory_(
          fs::temp_directory_path() /
          ("spring-clang-tidy-" + std::to_string(platform::process_id()))) {
  const auto result = platform::create_private_directory(directory_);
  if (!result.created) {
    throw std::runtime_error("Cannot create command capture directory: " +
                             result.error.message());
  }
}

CommandRunner::~CommandRunner() {
  if (!directory_.empty()) {
    std::error_code error;
    fs::remove(directory_, error);
    if (error) {
      std::cerr << "Cannot remove command capture directory: "
                << error.message() << '\n';
    }
  }
}

auto CommandRunner::run(const std::vector<std::string> &command,
                        bool null_stdin) const -> CommandOutput {
  const auto id = std::to_string(next_id_.fetch_add(1));
  const CaptureFiles files(directory_ / (id + ".stdout"),
                           directory_ / (id + ".stderr"));
  const auto result =
      platform::run_process(command, {.stdout_path = &files.stdout_path(),
                                      .stderr_path = &files.stderr_path(),
                                      .null_stdin = null_stdin});
  if (!result.launch_error.empty()) {
    throw std::runtime_error(result.launch_error);
  }
  return {result.status, read(files.stdout_path()), read(files.stderr_path())};
}

void CommandRunner::close() {
  if (!fs::remove(directory_)) {
    throw std::runtime_error("Cannot remove command capture directory: " +
                             directory_.string());
  }
  directory_.clear();
}
} // namespace spring::dev::tidy
