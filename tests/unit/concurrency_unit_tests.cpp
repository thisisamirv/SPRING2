// Concurrency and interrupt-handling unit tests.
#include "../../src/concurrency/interrupt.h"
#include "../../src/concurrency/interrupt_watchdog.h"
#include "../../src/concurrency/thread_pool.h"
#include "../support/doctest/doctest.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <latch>
#include <stdexcept>
#include <thread>
#include <vector>

using spring::default_parallel_thread_count;
using spring::parallel_for;
using spring::ScopedParallelThreadBudget;
namespace detail = spring::detail;

namespace {
auto watchdog_timeout_state() noexcept -> std::atomic<bool> & {
  static std::atomic<bool> timed_out{false};
  return timed_out;
}

void mark_interrupt_watchdog_timeout() noexcept {
  watchdog_timeout_state().store(true, std::memory_order_relaxed);
}

TEST_CASE("parallel_for visits every index exactly once") {
  CHECK(default_parallel_thread_count() >= 1);
  constexpr int64_t index_count = 1000;
  std::vector<std::atomic<int>> hits(static_cast<size_t>(index_count));
  for (auto &hit : hits) {
    hit.store(0, std::memory_order_relaxed);
  }
  parallel_for(0, index_count, 4, [&](int64_t index) {
    hits.at(static_cast<size_t>(index)).fetch_add(1, std::memory_order_relaxed);
  });
  for (int64_t index = 0; index < index_count; ++index) {
    CHECK(hits.at(static_cast<size_t>(index)).load() == 1);
  }
}

TEST_CASE("parallel_for with one thread runs serially") {
  constexpr int64_t kEndIndex = 10;
  int sum = 0;
  parallel_for(0, kEndIndex, 1,
               [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == 45);
}

TEST_CASE("parallel_for propagates worker exceptions") {
  CHECK_THROWS_AS(parallel_for(0, 8, 4,
                               [](int64_t index) {
                                 if (index == 5) {
                                   throw std::runtime_error("boom");
                                 }
                               }),
                  std::runtime_error);
}

TEST_CASE("parallel_for observes interruption between work items") {
  constexpr int64_t kWorkItemCount = 100;
  std::atomic<int> completed{0};
  spring::clear_interrupt();
  CHECK_THROWS_AS(parallel_for(0, kWorkItemCount, 1,
                               [&](int64_t) {
                                 ++completed;
                                 spring::request_interrupt();
                               }),
                  std::runtime_error);
  CHECK(completed.load() == 1);

  spring::request_interrupt();
  CHECK_THROWS_AS(
      parallel_for(0, kWorkItemCount, 4, [&](int64_t) { ++completed; }),
      std::runtime_error);
  spring::clear_interrupt();
  CHECK(completed.load() == 1);

  parallel_for(0, 1, 1, [&](int64_t) { ++completed; });
  CHECK(completed.load() == 2);
}

TEST_CASE("ThreadPool propagates task exceptions and remains usable") {
  spring::ThreadPool pool(1);
  auto failed_task =
      pool.submit([] { throw std::runtime_error("task failed"); });
  CHECK_THROWS_AS(failed_task.get(), std::runtime_error);

  std::atomic<bool> completed{false};
  auto succeeding_task = pool.submit([&completed] { completed.store(true); });
  succeeding_task.get();
  CHECK(completed.load());
}

TEST_CASE("ScopedParallelThreadBudget caps two-arg parallel_for") {
  constexpr int64_t index_count = 20000;
  std::atomic<int> max_seen{0};
  std::atomic<int> active{0};
  {
    const ScopedParallelThreadBudget budget(2);
    CHECK(ScopedParallelThreadBudget::current() == 2);
    parallel_for(0, index_count, [&](int64_t) {
      const int now = active.fetch_add(1, std::memory_order_relaxed) + 1;
      int prev = max_seen.load(std::memory_order_relaxed);
      while (now > prev && !max_seen.compare_exchange_weak(
                               prev, now, std::memory_order_relaxed)) {
      }
      constexpr int kWorkerPauseUs = 50;
      std::this_thread::sleep_for(std::chrono::microseconds(kWorkerPauseUs));
      active.fetch_sub(1, std::memory_order_relaxed);
    });
  }
  CHECK(ScopedParallelThreadBudget::current() ==
        default_parallel_thread_count());
  // Grain may reduce below budget; never exceed it.
  CHECK(max_seen.load() <= 2);
  CHECK(max_seen.load() >= 1);
}

TEST_CASE("ScopedParallelThreadBudget restores nested budgets") {
  const int initial = ScopedParallelThreadBudget::current();
  {
    const ScopedParallelThreadBudget outer(3);
    CHECK(ScopedParallelThreadBudget::current() == 3);
    {
      const ScopedParallelThreadBudget inner(0);
      CHECK(ScopedParallelThreadBudget::current() == 1);
    }
    CHECK(ScopedParallelThreadBudget::current() == 3);
  }
  CHECK(ScopedParallelThreadBudget::current() == initial);
}

TEST_CASE("ScopedParallelThreadBudget is isolated across workflows") {
  std::latch scopes_ready(2);
  std::latch start_workflows(1);
  std::latch workflows_finished(2);
  std::array<std::atomic<bool>, 2> budget_mismatch{};
  for (auto &mismatch : budget_mismatch) {
    mismatch.store(false);
  }

  const auto run_workflow = [&](int index, int thread_count) {
    const ScopedParallelThreadBudget budget(thread_count);
    scopes_ready.count_down();
    start_workflows.wait();

    if (ScopedParallelThreadBudget::current() != thread_count) {
      budget_mismatch.at(static_cast<size_t>(index)).store(true);
    }
    parallel_for(0, 3 * detail::kDefaultParallelGrain, [&](int64_t) {
      if (ScopedParallelThreadBudget::current() != thread_count) {
        budget_mismatch.at(static_cast<size_t>(index)).store(true);
      }
    });

    workflows_finished.count_down();
    workflows_finished.wait();
  };

  std::thread first_workflow(run_workflow, 0, 2);
  std::thread second_workflow(run_workflow, 1, 3);
  scopes_ready.wait();
  start_workflows.count_down();
  first_workflow.join();
  second_workflow.join();

  CHECK_FALSE(budget_mismatch.at(0).load());
  CHECK_FALSE(budget_mismatch.at(1).load());
  CHECK(ScopedParallelThreadBudget::current() ==
        default_parallel_thread_count());
}

TEST_CASE("parallel_for grain size falls back to serial for tiny ranges") {
  int sum = 0;
  // Below default grain (4096): two-arg overload must run serially.
  constexpr int64_t kTinyRange = 100;
  parallel_for(0, kTinyRange,
               [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == kTinyRange * (kTinyRange - 1) / 2);
}

TEST_CASE("parallel_for nested three levels deep completes") {
  constexpr int kInnerWorkItems = 4;
  std::atomic<int> leaves{0};
  const int outer = spring::default_parallel_thread_count() * 2;
  spring::parallel_for(
      0, outer, outer,
      [&](int64_t) {
        spring::parallel_for(
            0, kInnerWorkItems, kInnerWorkItems,
            [&](int64_t) {
              spring::parallel_for(
                  0, kInnerWorkItems, kInnerWorkItems,
                  [&](int64_t) { ++leaves; }, 1);
            },
            1);
      },
      1);
  CHECK(leaves.load() == outer * kInnerWorkItems * kInnerWorkItems);
}

TEST_CASE("interrupt watchdog invokes its timeout handler") {
  constexpr auto kWatchdogTimeout = std::chrono::milliseconds(40);
  spring::clear_interrupt();
  watchdog_timeout_state().store(false, std::memory_order_relaxed);
  const auto start = std::chrono::steady_clock::now();
  {
    const spring::InterruptWatchdog watchdog(kWatchdogTimeout,
                                             mark_interrupt_watchdog_timeout);
    spring::request_interrupt();
    const auto test_deadline = start + std::chrono::seconds(2);
    while (!watchdog_timeout_state().load(std::memory_order_relaxed) &&
           std::chrono::steady_clock::now() < test_deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(watchdog_timeout_state().load(std::memory_order_relaxed));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
  }
  spring::clear_interrupt();
}

} // namespace
