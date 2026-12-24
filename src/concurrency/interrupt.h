#ifndef SPRING_INTERRUPT_H
#define SPRING_INTERRUPT_H

namespace spring {

// Signal handlers may only request interruption; long-running work polls it.
void request_interrupt() noexcept;
auto interrupt_requested() noexcept -> bool;
void clear_interrupt() noexcept;
void throw_if_interrupted();

} // namespace spring

#endif // SPRING_INTERRUPT_H
