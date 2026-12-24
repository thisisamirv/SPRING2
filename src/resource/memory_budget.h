#ifndef SPRING_MEMORY_BUDGET_H_
#define SPRING_MEMORY_BUDGET_H_

#include <stddef.h>

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>

namespace spring {

class ScopedMemoryBudget {
public:
  ScopedMemoryBudget(uint64_t limit_bytes, uint64_t reserved_bytes);
  ScopedMemoryBudget(const ScopedMemoryBudget &) = delete;
  auto operator=(const ScopedMemoryBudget &) -> ScopedMemoryBudget & = delete;
  ScopedMemoryBudget(ScopedMemoryBudget &&) = delete;
  auto operator=(ScopedMemoryBudget &&) -> ScopedMemoryBudget & = delete;
  ~ScopedMemoryBudget();
};

class ScopedThreadStackReservation {
public:
  ScopedThreadStackReservation() = default;
  ScopedThreadStackReservation(const ScopedThreadStackReservation &) = delete;
  auto operator=(const ScopedThreadStackReservation &)
      -> ScopedThreadStackReservation & = delete;
  ScopedThreadStackReservation(ScopedThreadStackReservation &&) = delete;
  auto operator=(ScopedThreadStackReservation &&)
      -> ScopedThreadStackReservation & = delete;
  ~ScopedThreadStackReservation();

  [[nodiscard]] auto try_reserve(std::size_t thread_count) noexcept -> bool;

private:
  uint64_t bytes_ = 0;
};

auto memory_budget_is_active() noexcept -> bool;
auto memory_budget_limit_bytes() noexcept -> uint64_t;
auto memory_budget_used_bytes() noexcept -> uint64_t;
auto memory_budget_reserved_bytes() noexcept -> uint64_t;
auto memory_budget_thread_stack_bytes() noexcept -> uint64_t;
auto memory_budget_available_bytes() noexcept -> uint64_t;
auto memory_budget_denied_allocation_count() noexcept -> uint64_t;
auto estimate_thread_stack_reservation_bytes(
    std::size_t worker_threads) noexcept -> uint64_t;

} // namespace spring

extern "C" {
#endif

void *spring_memory_budget_malloc(size_t size);
void *spring_memory_budget_aligned_malloc(size_t size, size_t alignment);
void *spring_memory_budget_calloc(size_t count, size_t size);
void *spring_memory_budget_realloc(void *address, size_t size);
void spring_memory_budget_free(void *address);

#ifdef __cplusplus
}
#endif

#endif // SPRING_MEMORY_BUDGET_H_
