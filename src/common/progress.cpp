// Provides cross-platform, console-based
// progress reporting and ETA estimation during compression and decompression
// stages.

#include "progress.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>

namespace spring {

namespace {
auto log_level_state() -> log_level & {
  static log_level level = log_level::quiet;
  return level;
}

auto global_progress_bar() -> std::atomic<ProgressBar *> & {
  static std::atomic<ProgressBar *> bar{nullptr};
  return bar;
}

auto interrupt_flag() -> std::atomic<bool> & {
  static std::atomic<bool> flag{false};
  return flag;
}

auto error_output_enabled() -> std::atomic<bool> & {
  static std::atomic<bool> enabled{true};
  return enabled;
}

constexpr float kProgressRenderStep = 0.01F;
constexpr int kProgressBarWidth = 40;
constexpr int kProgressLabelWidth = 20;
constexpr double kProgressPercentScale = 100.0;
} // namespace

void request_interrupt() noexcept {
  interrupt_flag().store(true, std::memory_order_relaxed);
}

auto interrupt_requested() noexcept -> bool {
  return interrupt_flag().load(std::memory_order_relaxed);
}

void clear_interrupt() noexcept {
  interrupt_flag().store(false, std::memory_order_relaxed);
}

void throw_if_interrupted() {
  if (interrupt_requested()) {
    throw std::runtime_error("Interrupted");
  }
}

void Logger::set_level(log_level level) { log_level_state() = level; }

void Logger::set_error_output_enabled(bool enabled) {
  error_output_enabled().store(enabled, std::memory_order_relaxed);
}

auto Logger::is_info_enabled() -> bool {
  return static_cast<int>(log_level_state()) >=
         static_cast<int>(log_level::info);
}

auto Logger::is_debug_enabled() -> bool {
  return static_cast<int>(log_level_state()) >=
         static_cast<int>(log_level::debug);
}

auto ProgressBar::GlobalInstance() -> ProgressBar * {
  return global_progress_bar().load(std::memory_order_acquire);
}

void ProgressBar::SetGlobalInstance(ProgressBar *instance) {
  global_progress_bar().store(instance, std::memory_order_release);
}

// Concurrent callers (e.g. parallel dictionary builds) must not interleave the
// pieces of one line, so each message is written with a single insertion.
void Logger::log_info(const std::string &msg) {
  if (is_info_enabled()) {
    std::cout << (msg + '\n') << std::flush;
  }
}

void Logger::log_debug(const std::string &msg) {
  if (is_debug_enabled()) {
    std::cout << ("[DEBUG] " + msg + '\n') << std::flush;
  }
}

void Logger::log_warning(const std::string &msg) {
  // Match info: quiet mode (default CLI / tests) stays silent; -v shows
  // warnings.
  if (!is_info_enabled()) {
    return;
  }
  std::cout << ("WARNING: " + msg + '\n') << std::flush;
}

void Logger::log_error(const std::string &msg) {
  // Errors go to cerr unless a host (the C library) has turned that off.
  if (!error_output_enabled().load(std::memory_order_relaxed)) {
    return;
  }
  std::cerr << msg << '\n' << std::flush;
}

ProgressBar::ProgressBar(bool enabled) : enabled_(enabled) {
  if (enabled_ && !Logger::is_info_enabled()) {
    // Initial empty bar
    render(0.0F);
  }
}

ProgressBar::~ProgressBar() {
  try {
    if (GlobalInstance() == this) {
      SetGlobalInstance(nullptr);
    }

    if (enabled_ && !Logger::is_info_enabled()) {
      finalize();
    }
  } catch (const std::exception &error) {
    // iostream and mutex failures must not escape a destructor.
    (void)error.what();
  }
}

void ProgressBar::set_stage(const std::string &label, stage_range stage) {
  const std::scoped_lock<std::mutex> lock(mutex_);
  current_label_ = label;
  stage_start_ = stage.start_pct;
  stage_end_ = stage.end_pct;
}

void ProgressBar::update(float stage_progress) {
  if (!enabled_ || Logger::is_info_enabled()) {
    return;
  }

  const std::scoped_lock<std::mutex> lock(mutex_);
  const float clamped_stage_progress = std::clamp(stage_progress, 0.0F, 1.0F);
  const float global_pct =
      stage_start_ + (clamped_stage_progress * (stage_end_ - stage_start_));

  // Throttle rendering to 1% increments or significant changes
  if (std::abs(global_pct - last_rendered_pct_) >= kProgressRenderStep ||
      global_pct >= 1.0F) {
    render(global_pct);
    last_rendered_pct_ = global_pct;
  }
}

void ProgressBar::finalize() {
  if (!enabled_ || Logger::is_info_enabled()) {
    return;
  }

  const std::scoped_lock<std::mutex> lock(mutex_);
  if (finalized_) {
    return;
  }

  render(1.0F);
  std::cout << '\n' << std::flush;
  finalized_ = true;
}

void ProgressBar::render(float global_progress) {
  const int pos = static_cast<int>(kProgressBarWidth * global_progress);

  std::cout << "\r" << std::left << std::setw(kProgressLabelWidth)
            << current_label_ << " [";
  for (int i = 0; i < kProgressBarWidth; ++i) {
    if (i < pos) {
      std::cout << "=";
    } else if (i == pos) {
      std::cout << ">";
    } else {
      std::cout << " ";
    }
  }
  std::cout << "] " << static_cast<int>(global_progress * kProgressPercentScale)
            << "%" << std::flush;
}

} // namespace spring
