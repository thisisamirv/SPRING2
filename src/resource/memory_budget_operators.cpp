#include "resource/memory_budget.h"

#include <cstddef>
#include <new>

namespace {

auto allocate_or_throw(const std::size_t size, const std::size_t alignment)
    -> void * {
  for (;;) {
    // The pointee cannot be const: it is returned as mutable storage.
    // NOLINTNEXTLINE(misc-const-correctness)
    void *const allocation =
        spring_memory_budget_aligned_malloc(size, alignment);
    if (allocation != nullptr) {
      return allocation;
    }
    std::new_handler handler = std::get_new_handler();
    if (handler == nullptr) {
      throw std::bad_alloc();
    }
    handler();
  }
}

} // namespace

// Route process-wide C++ heap operators through the tracked allocator.
auto operator new(const std::size_t size) -> void * {
  // May exceed alignof(std::max_align_t), e.g. on arm64 macOS and MSVC.
  return allocate_or_throw(size, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}

auto operator new[](const std::size_t size) -> void * {
  return ::operator new(size);
}

void operator delete(void *address) noexcept {
  spring_memory_budget_free(address);
}

void operator delete[](void *address) noexcept { ::operator delete(address); }

void operator delete(void *address, std::size_t /*unused*/) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address, std::size_t /*unused*/) noexcept {
  ::operator delete(address);
}

auto operator new(const std::size_t size,
                  const std::nothrow_t & /*unused*/) noexcept -> void * {
  try {
    return ::operator new(size);
  } catch (...) {
    return nullptr;
  }
}

auto operator new[](const std::size_t size,
                    const std::nothrow_t & /*unused*/) noexcept -> void * {
  return ::operator new(size, std::nothrow);
}

void operator delete(void *address,
                     const std::nothrow_t & /*unused*/) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address,
                       const std::nothrow_t & /*unused*/) noexcept {
  ::operator delete(address);
}

auto operator new(const std::size_t size, const std::align_val_t alignment)
    -> void * {
  return allocate_or_throw(size, static_cast<std::size_t>(alignment));
}

auto operator new[](const std::size_t size, const std::align_val_t alignment)
    -> void * {
  return ::operator new(size, alignment);
}

void operator delete(void *address, std::align_val_t /*unused*/) noexcept {
  spring_memory_budget_free(address);
}

void operator delete[](void *address, std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

void operator delete(void *address, std::size_t /*unused*/,
                     std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

void operator delete[](void *address, std::size_t /*unused*/,
                       std::align_val_t alignment) noexcept {
  ::operator delete(address, alignment);
}

auto operator new(const std::size_t size, const std::align_val_t alignment,
                  const std::nothrow_t & /*unused*/) noexcept -> void * {
  try {
    return ::operator new(size, alignment);
  } catch (...) {
    return nullptr;
  }
}

auto operator new[](const std::size_t size, const std::align_val_t alignment,
                    const std::nothrow_t & /*unused*/) noexcept -> void * {
  return ::operator new(size, alignment, std::nothrow);
}

void operator delete(void *address, std::align_val_t /*unused*/,
                     const std::nothrow_t & /*unused*/) noexcept {
  ::operator delete(address);
}

void operator delete[](void *address, std::align_val_t alignment,
                       const std::nothrow_t & /*unused*/) noexcept {
  ::operator delete(address, alignment);
}
