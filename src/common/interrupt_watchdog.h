#ifndef SPRING_INTERRUPT_WATCHDOG_H
#define SPRING_INTERRUPT_WATCHDOG_H

#include <chrono>
#include <thread>

namespace spring {

class InterruptWatchdog {
public:
  using TimeoutHandler = void (*)() noexcept;

  InterruptWatchdog(std::chrono::milliseconds timeout,
                    TimeoutHandler timeout_handler);
  ~InterruptWatchdog() = default;

  InterruptWatchdog(const InterruptWatchdog &) = delete;
  auto operator=(const InterruptWatchdog &) -> InterruptWatchdog & = delete;
  InterruptWatchdog(InterruptWatchdog &&) = delete;
  auto operator=(InterruptWatchdog &&) -> InterruptWatchdog & = delete;

private:
  std::jthread worker_;
};

} // namespace spring

#endif // SPRING_INTERRUPT_WATCHDOG_H
