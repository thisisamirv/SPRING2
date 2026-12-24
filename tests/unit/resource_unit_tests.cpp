#include "../../src/resource/disk_budget.h"
#include "../../src/resource/disk_manager.h"
#include "../../src/resource/memory_budget.h"
#include "../support/doctest.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <libdeflate.h>
#include <limits>
#include <new>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <zlib.h>

#include "libbsc.h"

TEST_CASE("temporary disk reserve scales conservatively with filesystem size") {
  constexpr uint64_t mebibyte = 1024ULL * 1024ULL;
  CHECK(spring::disk_space_safety_reserve_bytes(100 * mebibyte) ==
        16 * mebibyte);
  CHECK(spring::disk_space_safety_reserve_bytes(10ULL * 1024ULL * mebibyte) ==
        (10ULL * 1024ULL * mebibyte) / 100);
  CHECK(spring::disk_space_safety_reserve_bytes(
            200ULL * 1024ULL * 1024ULL * mebibyte) == 1024ULL * mebibyte);
}

TEST_CASE("disk write guard permits writes that preserve filesystem reserve") {
  std::ostringstream output;
  const auto path =
      std::filesystem::temp_directory_path() / "spring-disk-guard-test";
  spring::write_disk_bytes(output, path, "guarded data");
  CHECK(output.str() == "guarded data");
}

TEST_CASE("disk budget rejects writes that would consume the safety reserve") {
  const auto path =
      std::filesystem::temp_directory_path() / "spring-disk-budget-test";
  CHECK_THROWS_AS(static_cast<void>(spring::reserve_disk_write(
                      path, std::numeric_limits<uint64_t>::max())),
                  std::runtime_error);
}

TEST_CASE("strict memory budget accounts C and C++ heap allocations") {
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  REQUIRE(baseline < std::numeric_limits<uint64_t>::max() - 512);
  {
    const spring::ScopedMemoryBudget budget(baseline + 512, 0);
    auto *allocation =
        static_cast<unsigned char *>(spring_memory_budget_calloc(8, 1));
    REQUIRE(allocation != nullptr);
    CHECK(std::all_of(allocation, allocation + 8,
                      [](const unsigned char byte) { return byte == 0; }));
    allocation[0] = 0x5a;

    auto *resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, 32));
    REQUIRE(resized != nullptr);
    CHECK(resized[0] == 0x5a);
    spring_memory_budget_free(resized);

    CHECK(spring_memory_budget_malloc(1024) == nullptr);
    const auto allocate_large = [] {
      void *const large = ::operator new(1024);
      ::operator delete(large);
    };
    CHECK_THROWS_AS(allocate_large(), std::bad_alloc);

    CHECK(libdeflate_alloc_compressor(6) == nullptr);
    z_stream stream{};
    CHECK(inflateInit2_(&stream, MAX_WBITS, ZLIB_VERSION,
                        static_cast<int>(sizeof(z_stream))) == Z_MEM_ERROR);
    std::array<unsigned char, 256> bwt_data{};
    std::array<unsigned char, 512> bwt_output{};
    CHECK(bsc_compress(bwt_data.data(), bwt_output.data(),
                       static_cast<int>(bwt_data.size()), 0,
                       0) == LIBBSC_NOT_ENOUGH_MEMORY);
  }
  CHECK(spring::memory_budget_used_bytes() +
            spring::memory_budget_thread_stack_bytes() ==
        baseline);
  CHECK(spring::estimate_thread_stack_reservation_bytes(1) > 0);
}

TEST_CASE("shrinking a tracked allocation needs no additional budget") {
  auto *allocation =
      static_cast<unsigned char *>(spring_memory_budget_malloc(256));
  REQUIRE(allocation != nullptr);
  allocation[0] = 0x5a;
  const uint64_t limit = spring::memory_budget_used_bytes() +
                         spring::memory_budget_thread_stack_bytes();
  unsigned char *resized = nullptr;
  unsigned char *regrown = nullptr;
  uint64_t used_after = 0;
  {
    const spring::ScopedMemoryBudget budget(limit, 0);
    resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, 16));
    if (resized != nullptr) {
      regrown = static_cast<unsigned char *>(
          spring_memory_budget_realloc(resized, 128));
    }
    used_after = spring::memory_budget_used_bytes();
  }
  REQUIRE(resized == allocation);
  REQUIRE(regrown == allocation);
  CHECK(regrown[0] == 0x5a);
  CHECK(used_after + spring::memory_budget_thread_stack_bytes() == limit);
  spring_memory_budget_free(regrown);
}

TEST_CASE("tracked allocation denials are observable") {
  const uint64_t denied_before =
      spring::memory_budget_denied_allocation_count();
  const uint64_t limit = spring::memory_budget_used_bytes() +
                         spring::memory_budget_thread_stack_bytes();
  void *allocation = nullptr;
  {
    const spring::ScopedMemoryBudget budget(limit, 0);
    allocation = spring_memory_budget_malloc(64);
  }
  CHECK(allocation == nullptr);
  CHECK(spring::memory_budget_denied_allocation_count() == denied_before + 1);
}

TEST_CASE("thread stack reservations persist across memory budgets") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ScopedThreadStackReservation existing;
    REQUIRE(existing.try_reserve(1));
    const uint64_t existing_stacks = spring::memory_budget_thread_stack_bytes();
    const uint64_t limit = spring::memory_budget_used_bytes() + existing_stacks;
    bool extra_admitted = true;
    uint64_t recorded_reserved = 0;
    {
      const spring::ScopedMemoryBudget budget(limit, 0);
      spring::ScopedThreadStackReservation extra;
      extra_admitted = extra.try_reserve(1);
      recorded_reserved = spring::memory_budget_reserved_bytes();
    }
    CHECK_FALSE(extra_admitted);
    CHECK(recorded_reserved == existing_stacks);
    CHECK(existing_stacks > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("thread pool reserves stacks for its lifetime") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ThreadPool pool(1);
    CHECK(spring::memory_budget_thread_stack_bytes() > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("concurrent allocations respect successive memory budgets") {
  constexpr std::size_t kLargeAllocation = 16384;
  constexpr uint64_t kLowHeadroom = 1024;
  std::atomic<bool> started{false};
  std::atomic<unsigned> low_epoch{0};
  std::atomic<unsigned> acknowledged{0};
  std::atomic<bool> exceeded{false};
  std::jthread allocator([&](const std::stop_token stop) {
    while (!started.load(std::memory_order_acquire) && !stop.stop_requested()) {
      std::this_thread::yield();
    }
    while (!stop.stop_requested()) {
      void *const allocation = spring_memory_budget_malloc(kLargeAllocation);
      const unsigned epoch = low_epoch.load(std::memory_order_acquire);
      if (allocation != nullptr && epoch != 0) {
        exceeded.store(true, std::memory_order_relaxed);
      }
      spring_memory_budget_free(allocation);
      if (epoch != 0) {
        acknowledged.store(epoch, std::memory_order_release);
        while (low_epoch.load(std::memory_order_acquire) == epoch &&
               !stop.stop_requested()) {
          std::this_thread::yield();
        }
      }
    }
  });
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  started.store(true, std::memory_order_release);
  unsigned completed = 0;
  for (unsigned epoch = 1; epoch <= 1000; ++epoch) {
    {
      const spring::ScopedMemoryBudget high(baseline + 65536, 0);
    }
    try {
      const spring::ScopedMemoryBudget low(baseline + kLowHeadroom, 0);
      low_epoch.store(epoch, std::memory_order_release);
      while (acknowledged.load(std::memory_order_acquire) != epoch) {
        std::this_thread::yield();
      }
      low_epoch.store(0, std::memory_order_release);
      ++completed;
    } catch (const std::runtime_error &) {
      // An allocation already admitted under the previous budget may be live.
    }
  }
  allocator.request_stop();
  allocator.join();
  CHECK(completed > 0);
  CHECK_FALSE(exceeded.load(std::memory_order_relaxed));
}
