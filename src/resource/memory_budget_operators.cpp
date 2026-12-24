#include "resource/memory_budget.h"

#include <cstddef>
#include <new>

namespace {

auto allocate_or_throw(const std::size_t size, const std::size_t alignment)
    -> void * {
  for (;;) {
    void *const allocation =
        alignment <= alignof(std::max_align_t)
            ? spring_memory_budget_malloc(size)
            : spring_memory_budget_aligned_malloc(size, alignment);
    if (allocation != nullptr) {
      return allocation;
    }
    const std::new_handler handler = std::get_new_handler();
    if (handler == nullptr) {
      throw std::bad_alloc();
    }
    handler();
  }
}

} // namespace

// Route process-wide C++ heap operators through the tracked allocator.
void *operator new(const std::size_t size) {
  return allocate_or_throw(size, alignof(std::max_align_t));
}

void *operator new[](const std::size_t size) { return ::operator new(size); }

void operator delete(void *address) noexcept {
  spring_memory_budget_free(address);
}

void operator delete[](void *address) noexcept { ::operator delete(address); }

void operator delete(void *address, std::size_t) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address, std::size_t) noexcept {
  ::operator delete(address);
}

void *operator new(const std::size_t size, const std::nothrow_t &) noexcept {
  try {
    return ::operator new(size);
  } catch (...) {
    return nullptr;
  }
}

void *operator new[](const std::size_t size, const std::nothrow_t &) noexcept {
  return ::operator new(size, std::nothrow);
}

void operator delete(void *address, const std::nothrow_t &) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address, const std::nothrow_t &) noexcept {
  ::operator delete(address);
}

void *operator new(const std::size_t size, const std::align_val_t alignment) {
  return allocate_or_throw(size, static_cast<std::size_t>(alignment));
}

void *operator new[](const std::size_t size, const std::align_val_t alignment) {
  return ::operator new(size, alignment);
}

void operator delete(void *address, std::align_val_t) noexcept {
  spring_memory_budget_free(address);
}

void operator delete[](void *address, std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

void operator delete(void *address, std::size_t,
                     std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

void operator delete[](void *address, std::size_t,
                       std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

void *operator new(const std::size_t size, const std::align_val_t alignment,
                   const std::nothrow_t &) noexcept {
  try {
    return ::operator new(size, alignment);
  } catch (...) {
    return nullptr;
  }
}

void *operator new[](const std::size_t size, const std::align_val_t alignment,
                     const std::nothrow_t &) noexcept {
  return ::operator new(size, alignment, std::nothrow);
}

void operator delete(void *address, std::align_val_t,
                     const std::nothrow_t &) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address, std::align_val_t alignment,
                       const std::nothrow_t &) noexcept {
  ::operator delete(address, alignment);
}
