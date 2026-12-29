// Shared declarations for the spring-bench benchmark runner.

#ifndef SPRING_BENCH_RUNNER_COMMON_H_
#define SPRING_BENCH_RUNNER_COMMON_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace spring::bench {

namespace fs = std::filesystem;

// ---- Processes (process.cpp) ----

struct CommandMetrics {
  int return_code = 0;
  double elapsed_seconds = 0.0;
  std::optional<double> user_seconds;
  std::optional<double> system_seconds;
  std::optional<std::int64_t> max_rss_kb;
  std::string output; // Merged stdout/stderr, one '\n' per line or '\r' update.

  [[nodiscard]] auto cpu_percent() const -> std::optional<std::string>;
};

struct RunOptions {
  fs::path log_path;
  fs::path stderr_path;
  bool echo = true;
  bool check = true; // Throw on a non-zero exit status.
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

// Runs a command from the repository root; command[0] is searched on PATH.
auto run_process(const std::vector<std::string> &command,
                 const RunOptions &options = {}) -> CommandMetrics;
auto find_executable(const std::string &name) -> std::optional<fs::path>;

// ---- JSON (json.cpp) ----

class Json {
public:
  using Array = std::vector<Json>;
  struct Object {
    std::vector<std::string> keys;
    std::vector<Json> values;
  };

  Json() = default;
  Json(bool value) : data_(value) {}
  Json(int value) : data_(static_cast<std::int64_t>(value)) {}
  Json(std::int64_t value) : data_(value) {}
  Json(std::uint64_t value) : data_(value) {}
  Json(double value) : data_(value) {}
  Json(const char *value) : data_(std::string(value)) {}
  Json(std::string value) : data_(std::move(value)) {}
  Json(Array value) : data_(std::move(value)) {}
  template <typename T> Json(const std::optional<T> &value) {
    if (value) {
      *this = Json(*value);
    }
  }

  static auto object() -> Json;
  static auto parse(std::string_view text) -> Json;

  // Adds or replaces an object member.
  auto set(const std::string &key, Json value) -> Json &;
  [[nodiscard]] auto at(const std::string &key) const -> const Json &;
  [[nodiscard]] auto items() const -> const Array &;
  [[nodiscard]] auto number() const -> double;
  [[nodiscard]] auto integer() const -> std::int64_t;
  [[nodiscard]] auto string() const -> const std::string &;
  // Writes a pretty-printed document with sorted object keys.
  void save(const fs::path &path, int precision = 12) const;

private:
  std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double,
               std::string, Array, Object>
      data_ = nullptr;
  friend struct JsonAccess;
};

// ---- Shared helpers (common.cpp) ----

inline constexpr std::string_view kDiskPathSelectionMessage =
    "Disk-backed compression path selected based on estimated peak working "
    "memory and available memory.";

auto root_dir() -> fs::path;
auto env_value(const char *name) -> std::optional<std::string>;
auto env_or(const char *name, const std::string &fallback) -> std::string;
auto spring_binary() -> fs::path;
void ensure_spring_binary(const fs::path &binary);
void print_line(std::string_view text = {});
auto format_fixed(double value, int decimals) -> std::string;
auto format_thousands(std::int64_t value) -> std::string;

using StepTimings = std::vector<std::pair<std::string, double>>;
auto parse_step_timings(const std::string &output) -> StepTimings;

// The big paired-end inputs shared by the comparison and thread benchmarks.
auto big_input_path(int mate) -> fs::path;
void download_big_input(int mate);

auto max_read_length(const fs::path &fastq) -> std::size_t;
auto decompressed_size(const fs::path &path) -> std::int64_t;
// Compares FASTQ content, treating every "+..." separator line as "+".
auto fastq_match(const std::vector<fs::path> &inputs,
                 const std::vector<fs::path> &outputs) -> bool;

// ---- Subcommands ----

auto run_quick(const std::vector<std::string> &args) -> int;
auto run_prepare_inputs() -> int;
auto run_comparison(const std::string &label) -> int;
auto run_report() -> int;
auto run_regression() -> int;
auto run_thread_crc() -> int;
auto run_vendor(const std::vector<std::string> &args) -> int;

} // namespace spring::bench

#endif // SPRING_BENCH_RUNNER_COMMON_H_
