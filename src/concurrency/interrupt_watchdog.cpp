#include "interrupt_watchdog.h"

#include "interrupt.h"

#include <chrono>
#include <new>
#include <stdexcept>
#include <stop_token>
#include <thread>

namespace spring {
namespace {

constexpr auto kInterruptPollInterval = std::chrono::milliseconds(10);

} // namespace

InterruptWatchdog::InterruptWatchdog(const std::chrono::milliseconds timeout,
                                     const TimeoutHandler timeout_handler) {
  if (timeout <= std::chrono::milliseconds::zero()) {
    throw std::invalid_argument("Interrupt watchdog timeout must be positive.");
  }
  if (timeout_handler == nullptr) {
    throw std::invalid_argument("Interrupt watchdog handler cannot be null.");
  }
  if (!stack_reservation_.try_reserve(1)) {
    throw std::bad_alloc();
  }

  worker_ =
      std::jthread([timeout, timeout_handler](const std::stop_token &stop) {
        while (!stop.stop_requested()) {
          if (!interrupt_requested()) {
            std::this_thread::sleep_for(kInterruptPollInterval);
            continue;
          }

          const auto deadline = std::chrono::steady_clock::now() + timeout;
          while (!stop.stop_requested() && interrupt_requested()) {
            if (std::chrono::steady_clock::now() >= deadline) {
              timeout_handler();
              return;
            }
            std::this_thread::sleep_for(kInterruptPollInterval);
          }
        }
      });
}

} // namespace spring
