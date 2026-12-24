#include "resource/memory_budget.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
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
std::atomic<uint64_t> g_used_bytes{0};
std::atomic<uint64_t> g_limit_bytes{kUnlimitedBytes};
std::atomic<uint64_t> g_reserved_bytes{0};
std::atomic<uint64_t> g_thread_stack_bytes{0};
std::atomic<uint64_t> g_denied_allocation_count{0};
std::atomic<unsigned> g_budget_state{0};
std::atomic_flag g_budget_lock = ATOMIC_FLAG_INIT;

class BudgetLock {
public:
  BudgetLock() noexcept {
    while (g_budget_lock.test_and_set(std::memory_order_acquire)) {
    }
  }
  ~BudgetLock() { g_budget_lock.clear(std::memory_order_release); }
  BudgetLock(const BudgetLock &) = delete;
  auto operator=(const BudgetLock &) -> BudgetLock & = delete;
};

auto fits_budget(const uint64_t used, const uint64_t reserved,
                 const uint64_t stacks, const uint64_t charge,
                 const uint64_t limit) noexcept -> bool {
  return reserved <= limit && stacks <= limit - reserved &&
         used <= limit - reserved - stacks &&
         charge <= limit - reserved - stacks - used;
}

auto try_reserve(const std::size_t bytes) noexcept -> bool {
  const uint64_t charge = static_cast<uint64_t>(bytes);
  const BudgetLock lock;
  const uint64_t used = g_used_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved = g_reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks = g_thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t limit = g_limit_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, charge, limit)) {
    g_denied_allocation_count.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  g_used_bytes.fetch_add(charge, std::memory_order_relaxed);
  return true;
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

  void *const base = std::malloc(allocation_bytes);
  if (base == nullptr) {
    g_used_bytes.fetch_sub(static_cast<uint64_t>(allocation_bytes),
                           std::memory_order_release);
    return nullptr;
  }

  const uintptr_t first_payload =
      reinterpret_cast<uintptr_t>(base) + sizeof(allocation_header);
  const uintptr_t aligned_payload = (first_payload + alignment - 1) &
                                    ~(static_cast<uintptr_t>(alignment) - 1);
  auto *const header =
      reinterpret_cast<allocation_header *>(aligned_payload) - 1;
  *header = {base, allocation_bytes, payload_bytes};
  return reinterpret_cast<void *>(aligned_payload);
}

auto allocation_header_for(void *address) noexcept -> allocation_header * {
  return reinterpret_cast<allocation_header *>(address) - 1;
}

void release_allocation(void *address) noexcept {
  if (address == nullptr) {
    return;
  }
  allocation_header *const header = allocation_header_for(address);
  void *const base = header->base;
  const uint64_t allocation_bytes =
      static_cast<uint64_t>(header->allocation_bytes);
  header->base = nullptr;
  std::free(base);
  g_used_bytes.fetch_sub(allocation_bytes, std::memory_order_release);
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
  bool already_active = false;
  bool insufficient = false;
  {
    const BudgetLock lock;
    already_active = g_budget_state.load(std::memory_order_relaxed) != 0;
    const uint64_t used = g_used_bytes.load(std::memory_order_relaxed);
    const uint64_t stacks =
        g_thread_stack_bytes.load(std::memory_order_relaxed);
    insufficient = !fits_budget(used, reserved_bytes, stacks, 0, limit_bytes);
    if (!already_active && !insufficient) {
      g_reserved_bytes.store(reserved_bytes, std::memory_order_relaxed);
      g_limit_bytes.store(limit_bytes, std::memory_order_relaxed);
      g_budget_state.store(2, std::memory_order_release);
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
  const BudgetLock lock;
  g_limit_bytes.store(kUnlimitedBytes, std::memory_order_relaxed);
  g_reserved_bytes.store(0, std::memory_order_relaxed);
  g_budget_state.store(0, std::memory_order_release);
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
  const BudgetLock lock;
  const uint64_t used = g_used_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved = g_reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks = g_thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t limit = g_limit_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, bytes, limit)) {
    return false;
  }
  g_thread_stack_bytes.fetch_add(bytes, std::memory_order_relaxed);
  bytes_ = bytes;
  return true;
}

ScopedThreadStackReservation::~ScopedThreadStackReservation() {
  g_thread_stack_bytes.fetch_sub(bytes_, std::memory_order_relaxed);
}

auto memory_budget_is_active() noexcept -> bool {
  return g_budget_state.load(std::memory_order_acquire) == 2;
}

auto memory_budget_limit_bytes() noexcept -> uint64_t {
  return g_limit_bytes.load(std::memory_order_relaxed);
}

auto memory_budget_used_bytes() noexcept -> uint64_t {
  return g_used_bytes.load(std::memory_order_relaxed);
}

auto memory_budget_reserved_bytes() noexcept -> uint64_t {
  const BudgetLock lock;
  return g_reserved_bytes.load(std::memory_order_relaxed) +
         g_thread_stack_bytes.load(std::memory_order_relaxed);
}

auto memory_budget_thread_stack_bytes() noexcept -> uint64_t {
  return g_thread_stack_bytes.load(std::memory_order_relaxed);
}

auto memory_budget_available_bytes() noexcept -> uint64_t {
  const BudgetLock lock;
  if (g_budget_state.load(std::memory_order_relaxed) == 0) {
    return kUnlimitedBytes;
  }
  const uint64_t limit = g_limit_bytes.load(std::memory_order_relaxed);
  const uint64_t reserved = g_reserved_bytes.load(std::memory_order_relaxed);
  const uint64_t stacks = g_thread_stack_bytes.load(std::memory_order_relaxed);
  const uint64_t used = g_used_bytes.load(std::memory_order_relaxed);
  if (!fits_budget(used, reserved, stacks, 0, limit)) {
    return 0;
  }
  return limit - reserved - stacks - used;
}

auto memory_budget_denied_allocation_count() noexcept -> uint64_t {
  return g_denied_allocation_count.load(std::memory_order_relaxed);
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

void *spring_memory_budget_malloc(const size_t size) {
  return spring::try_allocate(size, alignof(std::max_align_t));
}

void *spring_memory_budget_aligned_malloc(const size_t size,
                                          const size_t alignment) {
  return spring::try_allocate(size, alignment);
}

void *spring_memory_budget_calloc(const size_t count, const size_t size) {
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

void *spring_memory_budget_realloc(void *address, const size_t size) {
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
