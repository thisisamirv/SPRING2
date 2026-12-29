#ifndef SPRING_DEV_LINT_COMMAND_RUNNER_H_
#define SPRING_DEV_LINT_COMMAND_RUNNER_H_

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace spring::dev::tidy {

struct CommandOutput {
  int status = -1;
  std::string stdout_text;
  std::string stderr_text;
};

class CommandRunner {
public:
  CommandRunner();
  CommandRunner(const CommandRunner &) = delete;
  auto operator=(const CommandRunner &) -> CommandRunner & = delete;
  ~CommandRunner();

  auto run(const std::vector<std::string> &command,
           bool null_stdin = false) const -> CommandOutput;
  void close();

private:
  std::filesystem::path directory_;
  mutable std::atomic<unsigned long long> next_id_{0};
};

} // namespace spring::dev::tidy

#endif
