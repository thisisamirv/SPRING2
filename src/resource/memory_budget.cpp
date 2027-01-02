#include "resource/memory_budget.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#else
#include <pthread.h>
#include <sys/resource.h>
#endif

namespace spring {
namespace {

struct allocation_header {
  void *base = nullptr;
  std::size_t allocation_bytes = 0;
  std::size_t payload_bytes = 0;
};

constexpr uint64_t kUnlimitedBytes = std::numeric_limits<uint64_t>::max();
constexpr uint64_t kFallbackThreadStackBytes = 8ULL * 1024ULL * 1024ULL;

struct memory_budget_state {
  std::atomic<uint64_t> used_bytes{0};
  std::atomic<uint64_t> limit_bytes{kUnlimitedBytes};
  std::atomic<uint64_t> reserved_bytes{0};
  std::atomic<uint64_t> thread_stack_bytes{0};
  std::atomic<uint64_t> denied_allocation_count{0};
  std::atomic<unsigned> active_state{0};
  std::atomic_flag lock;
};

auto memory_budget_state_instance() noexcept -> memory_budget_state & {
  static memory_budget_state state;
  return state;
}

class BudgetLock {
public:
  BudgetLock() noexcept {
    auto &state = memory_budget_state_instance();
    while (state.lock.test_and_set(std::memory_order_acquire)) {
    }
  }
  ~BudgetLock() {
    memory_budget_state_instance().lock.clear(std::memory_order_release);
  }
  BudgetLock(const BudgetLock &) = delete;
  auto operator=(const BudgetLock &) -> BudgetLock & = delete;
  BudgetLock(BudgetLock &&) = delete;
  auto operator=(BudgetLock &&) -> BudgetLock & = delete;
};

auto fits_budget(const uint64_t used, const uint64_t reserved,
                 const uint64_t stacks, const uint64_t charge,
                 const uint64_t limit) noexcept -> bool {
  return reserved <= limit && stacks <= limit - reserved &&
         used <= limit - reserved - stacks &&
         charge <= limit - reserved - stacks - used;
}

auto try_reserve(const std::size_t bytes) noexcept -> bool {
  const auto charge = static_cast<uint64_t>(bytes);
  auto &state = memory_budget_state_instance();
  const BudgetLock lock;
  const uint64_t used = state.used_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved =
      state.reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks =
      state.thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t limit = state.limit_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, charge, limit)) {
    state.denied_allocation_count.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  state.used_bytes.fetch_add(charge, std::memory_order_relaxed);
  return true;
}

// The aligned allocator relies on a manually managed in-band allocation header.
auto allocation_header_for(void *address) noexcept -> allocation_header * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
  return static_cast<allocation_header *>(address) - 1;
}

void release_reserved_allocation(void *base,
                                 const std::size_t allocation_bytes) noexcept {
  // Global delete routes through this allocator, so release the C allocation.
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc)
  std::free(base);
  memory_budget_state_instance().used_bytes.fetch_sub(
      static_cast<uint64_t>(allocation_bytes), std::memory_order_release);
}

auto try_allocate(const std::size_t requested_bytes,
                  const std::size_t requested_alignment) noexcept -> void * {
  const std::size_t payload_bytes = std::max<std::size_t>(requested_bytes, 1);
  const std::size_t alignment =
      std::max(requested_alignment, alignof(allocation_header));
  if ((alignment & (alignment - 1)) != 0 ||
      payload_bytes > std::numeric_limits<std::size_t>::max() -
                          sizeof(allocation_header) - (alignment - 1)) {
    return nullptr;
  }

  const std::size_t allocation_bytes =
      payload_bytes + sizeof(allocation_header) + alignment - 1;
  if (!try_reserve(allocation_bytes)) {
    return nullptr;
  }

  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory,cppcoreguidelines-no-malloc,hicpp-no-malloc)
  void *const base = std::malloc(allocation_bytes);
  if (base == nullptr) {
    memory_budget_state_instance().used_bytes.fetch_sub(
        static_cast<uint64_t>(allocation_bytes), std::memory_order_release);
    return nullptr;
  }

  const std::span<unsigned char> allocation(static_cast<unsigned char *>(base),
                                            allocation_bytes);
  const auto payload_space = allocation.subspan(sizeof(allocation_header));
  void *aligned_payload = payload_space.data();
  std::size_t space = payload_space.size();
  if (std::align(alignment, payload_bytes, aligned_payload, space) == nullptr) {
    release_reserved_allocation(base, allocation_bytes);
    return nullptr;
  }
  auto *const header = allocation_header_for(aligned_payload);
  *header = {
      .base = base,
      .allocation_bytes = allocation_bytes,
      .payload_bytes = payload_bytes,
  };
  return aligned_payload;
}

void release_allocation(void *address) noexcept {
  if (address == nullptr) {
    return;
  }
  allocation_header *const header = allocation_header_for(address);
  void *const base = header->base;
  const std::size_t allocation_bytes = header->allocation_bytes;
  header->base = nullptr;
  release_reserved_allocation(base, allocation_bytes);
}

auto saturating_multiply(const uint64_t value,
                         const uint64_t multiplier) noexcept -> uint64_t {
  if (value == 0 || multiplier == 0) {
    return 0;
  }
  if (value > kUnlimitedBytes / multiplier) {
    return kUnlimitedBytes;
  }
  return value * multiplier;
}

auto default_thread_stack_bytes() noexcept -> uint64_t {
#ifdef _WIN32
  return kFallbackThreadStackBytes;
#else
  // NOLINTNEXTLINE(misc-include-cleaner): declared by <pthread.h>.
  pthread_attr_t attributes{};
  std::size_t stack_bytes = 0;
  if (pthread_attr_init(&attributes) == 0) {
    const int result = pthread_attr_getstacksize(&attributes, &stack_bytes);
    (void)pthread_attr_destroy(&attributes);
    if (result == 0 && stack_bytes > 0) {
      return static_cast<uint64_t>(stack_bytes);
    }
  }
  return kFallbackThreadStackBytes;
#endif
}

auto main_thread_stack_bytes() noexcept -> uint64_t {
#ifdef _WIN32
  return kFallbackThreadStackBytes;
#else
  struct rlimit stack_limit{};
  if (getrlimit(RLIMIT_STACK, &stack_limit) == 0 &&
      stack_limit.rlim_cur != RLIM_INFINITY && stack_limit.rlim_cur > 0) {
    return static_cast<uint64_t>(stack_limit.rlim_cur);
  }
  return default_thread_stack_bytes();
#endif
}

} // namespace

ScopedMemoryBudget::ScopedMemoryBudget(const uint64_t limit_bytes,
                                       const uint64_t reserved_bytes) {
  auto &state = memory_budget_state_instance();
  bool already_active = false;
  bool insufficient = false;
  {
    const BudgetLock lock;
    already_active = state.active_state.load(std::memory_order_relaxed) != 0;
    const uint64_t used = state.used_bytes.load(std::memory_order_relaxed);
    const uint64_t stacks =
        state.thread_stack_bytes.load(std::memory_order_relaxed);
    insufficient = !fits_budget(used, reserved_bytes, stacks, 0, limit_bytes);
    if (!already_active && !insufficient) {
      state.reserved_bytes.store(reserved_bytes, std::memory_order_relaxed);
      state.limit_bytes.store(limit_bytes, std::memory_order_relaxed);
      state.active_state.store(2, std::memory_order_release);
    }
  }
  if (already_active) {
    throw std::runtime_error("A strict memory budget is already active.");
  }
  if (insufficient) {
    throw std::runtime_error(
        "The strict memory budget cannot cover current allocations and "
        "reserved thread stacks.");
  }
}

ScopedMemoryBudget::~ScopedMemoryBudget() {
  auto &state = memory_budget_state_instance();
  const BudgetLock lock;
  state.limit_bytes.store(kUnlimitedBytes, std::memory_order_relaxed);
  state.reserved_bytes.store(0, std::memory_order_relaxed);
  state.active_state.store(0, std::memory_order_release);
}

auto ScopedThreadStackReservation::try_reserve(
    const std::size_t thread_count) noexcept -> bool {
  if (bytes_ != 0) {
    return false;
  }
  const uint64_t bytes =
      saturating_multiply(default_thread_stack_bytes(), thread_count);
  if (bytes == kUnlimitedBytes) {
    return false;
  }
  auto &state = memory_budget_state_instance();
  const BudgetLock lock;
  const uint64_t used = state.used_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved =
      state.reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks =
      state.thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t limit = state.limit_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, bytes, limit)) {
    return false;
  }
  state.thread_stack_bytes.fetch_add(bytes, std::memory_order_relaxed);
  bytes_ = bytes;
  return true;
}

ScopedThreadStackReservation::~ScopedThreadStackReservation() {
  memory_budget_state_instance().thread_stack_bytes.fetch_sub(
      bytes_, std::memory_order_relaxed);
}

auto memory_budget_is_active() noexcept -> bool {
  return memory_budget_state_instance().active_state.load(
             std::memory_order_acquire) == 2;
}

auto memory_budget_limit_bytes() noexcept -> uint64_t {
  return memory_budget_state_instance().limit_bytes.load(
      std::memory_order_relaxed);
}

auto memory_budget_used_bytes() noexcept -> uint64_t {
  return memory_budget_state_instance().used_bytes.load(
      std::memory_order_relaxed);
}

auto memory_budget_reserved_bytes() noexcept -> uint64_t {
  const auto &state = memory_budget_state_instance();
  const BudgetLock lock;
  return state.reserved_bytes.load(std::memory_order_relaxed) +
         state.thread_stack_bytes.load(std::memory_order_relaxed);
}

auto memory_budget_thread_stack_bytes() noexcept -> uint64_t {
  return memory_budget_state_instance().thread_stack_bytes.load(
      std::memory_order_relaxed);
}

auto memory_budget_available_bytes() noexcept -> uint64_t {
  const auto &state = memory_budget_state_instance();
  const BudgetLock lock;
  if (state.active_state.load(std::memory_order_relaxed) == 0) {
    return kUnlimitedBytes;
  }
  const uint64_t limit = state.limit_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved =
      state.reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks =
      state.thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t used = state.used_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, 0, limit)) {
    return 0;
  }
  return limit - reserved - stacks - used;
}

auto memory_budget_denied_allocation_count() noexcept -> uint64_t {
  return memory_budget_state_instance().denied_allocation_count.load(
      std::memory_order_relaxed);
}

auto estimate_thread_stack_reservation_bytes(
    const std::size_t worker_threads) noexcept -> uint64_t {
  const uint64_t worker_stack_bytes = default_thread_stack_bytes();
  const uint64_t main_stack_bytes = main_thread_stack_bytes();
  const uint64_t worker_reservation = saturating_multiply(
      worker_stack_bytes, static_cast<uint64_t>(worker_threads));
  if (worker_reservation > kUnlimitedBytes - main_stack_bytes) {
    return kUnlimitedBytes;
  }
  return main_stack_bytes + worker_reservation;
}

} // namespace spring

extern "C" {

auto spring_memory_budget_malloc(const size_t size) -> void * {
  return spring::try_allocate(size, alignof(std::max_align_t));
}

auto spring_memory_budget_aligned_malloc(const size_t size,
                                         const size_t alignment) -> void * {
  return spring::try_allocate(size, alignment);
}

auto spring_memory_budget_calloc(const size_t count, const size_t size)
    -> void * {
  if (size != 0 && count > std::numeric_limits<size_t>::max() / size) {
    return nullptr;
  }
  const size_t bytes = count * size;
  void *const allocation =
      spring::try_allocate(bytes, alignof(std::max_align_t));
  if (allocation != nullptr) {
    std::memset(allocation, 0, bytes);
  }
  return allocation;
}

auto spring_memory_budget_realloc(void *address, const size_t size) -> void * {
  if (address == nullptr) {
    return spring_memory_budget_malloc(size);
  }
  if (size == 0) {
    spring_memory_budget_free(address);
    return nullptr;
  }
  const auto *const old_header = spring::allocation_header_for(address);
  const size_t old_size = old_header->payload_bytes;
  if (size <= old_size) {
    return address;
  }
  void *const replacement = spring_memory_budget_malloc(size);
  if (replacement == nullptr) {
    return nullptr;
  }
  std::memcpy(replacement, address, std::min(old_size, size));
  spring_memory_budget_free(address);
  return replacement;
}

void spring_memory_budget_free(void *address) {
  spring::release_allocation(address);
}

} // extern "C"
