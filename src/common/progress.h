// Declares the progress tracking functionality for terminal output, including
// formatted bars, logging interfaces, and ETA calculations.

#ifndef SPRING_PROGRESS_H
#define SPRING_PROGRESS_H

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

namespace spring {

enum class log_level : uint8_t { quiet = 0, info = 1, debug = 2 };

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

  template <typename MessageFactory>
  static void log_info_lazy(MessageFactory &&make_message) {
    if (is_info_enabled()) {
      log_info(std::forward<MessageFactory>(make_message)());
    }
  }

  template <typename MessageFactory>
  static void log_debug_lazy(MessageFactory &&make_message) {
    if (is_debug_enabled()) {
      log_debug(std::forward<MessageFactory>(make_message)());
    }
  }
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

#endif // SPRING_PROGRESS_H
