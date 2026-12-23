// Declares the progress tracking functionality for terminal output, including
// formatted bars, logging interfaces, and ETA calculations.

#ifndef SPRING_PROGRESS_H
#define SPRING_PROGRESS_H

#include <cstdint>
#include <mutex>
#include <string>

namespace spring {

enum class log_level : uint8_t { quiet = 0, info = 1, debug = 2 };

// Cooperative interrupt handling. The signal handler may only call
// request_interrupt() (async-signal-safe). Long-running work polls via
// throw_if_interrupted(); the CLI watchdog force-exits if a request is still
// pending after its deadline.
void request_interrupt() noexcept;
auto interrupt_requested() noexcept -> bool;
void clear_interrupt() noexcept;
void throw_if_interrupted();

class Logger {
public:
  static void set_level(log_level level);
  // Libraries embedding SPRING2 turn this off so nothing reaches stderr.
  static void set_error_output_enabled(bool enabled);
  static auto is_info_enabled() -> bool;
  static auto is_debug_enabled() -> bool;

  static void log_info(const std::string &msg);
  static void log_debug(const std::string &msg);
  static void log_warning(const std::string &msg);
  static void log_error(const std::string &msg);
};

struct stage_range {
  float start_pct;
  float end_pct;
};

class ProgressBar {
public:
  explicit ProgressBar(bool enabled);
  ~ProgressBar();
  ProgressBar(const ProgressBar &) = delete;
  auto operator=(const ProgressBar &) -> ProgressBar & = delete;
  ProgressBar(ProgressBar &&) = delete;
  auto operator=(ProgressBar &&) -> ProgressBar & = delete;

  void set_stage(const std::string &label, stage_range stage);
  void update(float stage_progress); // stage_progress is 0.0 to 1.0
  void finalize();

  static auto GlobalInstance() -> ProgressBar *;
  static void SetGlobalInstance(ProgressBar *instance);

private:
  void render(float global_progress);

  bool enabled_;
  std::string current_label_;
  float stage_start_ = 0.0F;
  float stage_end_ = 1.0F;
  float last_rendered_pct_ = -1.0F;
  bool finalized_ = false;
  std::mutex mutex_;
};

} // namespace spring

// Keep logging arguments unevaluated when the configured level suppresses them.
#define SPRING_LOG_INFO(msg) /* NOLINT(cppcoreguidelines-macro-usage) */       \
  ((void)(spring::Logger::is_info_enabled()                                    \
              ? (spring::Logger::log_info((msg)), 0)                           \
              : 0))

#define SPRING_LOG_DEBUG(msg) /* NOLINT(cppcoreguidelines-macro-usage) */      \
  ((void)(spring::Logger::is_debug_enabled()                                   \
              ? (spring::Logger::log_debug((msg)), 0)                          \
              : 0))

#endif // SPRING_PROGRESS_H
