#ifndef SPRING_TESTS_SUPPORT_MEASURED_PROCESS_H_
#define SPRING_TESTS_SUPPORT_MEASURED_PROCESS_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_support {

struct CommandMetrics {
  int return_code = 0;
  double elapsed_seconds = 0.0;
  std::optional<double> user_seconds;
  std::optional<double> system_seconds;
  std::optional<std::int64_t> max_rss_kb;
  std::string output;

  [[nodiscard]] auto cpu_percent() const -> std::optional<std::string>;
};

struct RunOptions {
  std::filesystem::path log_path;
  std::filesystem::path stderr_path;
  std::filesystem::path working_directory;
  bool echo = true;
  bool check = true;
  double timeout_seconds = 0.0;
  std::function<void()> on_tick;
};

class CommandError : public std::runtime_error {
public:
  CommandError(const std::string &message, std::string output)
      : std::runtime_error(message), output_(std::move(output)) {}
  [[nodiscard]] auto output() const -> const std::string & { return output_; }

private:
  std::string output_;
};

// An empty working directory inherits the caller's current directory.
auto execute_process(const std::vector<std::string> &command,
                     const RunOptions &options = {}) -> CommandMetrics;
auto find_executable(const std::string &name)
    -> std::optional<std::filesystem::path>;

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_MEASURED_PROCESS_H_
