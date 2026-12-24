#include "interrupt.h"

#include <atomic>
#include <stdexcept>

namespace spring {

namespace {
auto interrupt_flag() -> std::atomic<bool> & {
  static std::atomic<bool> flag{false};
  return flag;
}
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

} // namespace spring
