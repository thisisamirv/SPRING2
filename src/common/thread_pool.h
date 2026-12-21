// Shared std::jthread work queue and static-schedule parallel_for used for
// application parallelism.

#ifndef SPRING_THREAD_POOL_H_
#define SPRING_THREAD_POOL_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace spring {

// Default worker count from hardware_concurrency (at least 1).
auto default_parallel_thread_count() -> int;

// Thread-local parallel budget (typically CLI -t). parallel_for propagates
// the active budget to its worker tasks. 0 means "use hardware".
class ScopedParallelThreadBudget {
public:
  explicit ScopedParallelThreadBudget(int thread_count);
  ~ScopedParallelThreadBudget();

  ScopedParallelThreadBudget(const ScopedParallelThreadBudget &) = delete;
  auto operator=(const ScopedParallelThreadBudget &)
      -> ScopedParallelThreadBudget & = delete;
  ScopedParallelThreadBudget(ScopedParallelThreadBudget &&) = delete;
  auto operator=(ScopedParallelThreadBudget &&)
      -> ScopedParallelThreadBudget & = delete;

  static auto current() -> int;

private:
  int previous_;
};

// Marks the current thread as running parallel_for work for its lifetime, so a
// parallel_for called from it spawns its own threads instead of queueing on
// the shared pool (whose workers may all be waiting on this thread).
class ScopedWorkerThreadMark {
public:
  ScopedWorkerThreadMark();
  ~ScopedWorkerThreadMark();

  ScopedWorkerThreadMark(const ScopedWorkerThreadMark &) = delete;
  auto operator=(const ScopedWorkerThreadMark &)
      -> ScopedWorkerThreadMark & = delete;
  ScopedWorkerThreadMark(ScopedWorkerThreadMark &&) = delete;
  auto operator=(ScopedWorkerThreadMark &&)
      -> ScopedWorkerThreadMark & = delete;

private:
  bool previous_;
};

// Whether destroying the pool joins its workers.
enum class ThreadPoolLifetime : std::uint8_t {
  kJoinOnDestruction,
  kLeakAtExit,
};

// Process-wide pool sized from hardware_concurrency (at least 1).
class ThreadPool {
public:
  explicit ThreadPool(
      int worker_count,
      ThreadPoolLifetime lifetime = ThreadPoolLifetime::kJoinOnDestruction);
  ~ThreadPool();

  ThreadPool(const ThreadPool &) = delete;
  auto operator=(const ThreadPool &) -> ThreadPool & = delete;
  ThreadPool(ThreadPool &&) = delete;
  auto operator=(ThreadPool &&) -> ThreadPool & = delete;

  [[nodiscard]] auto worker_count() const noexcept -> int;

  // Task exceptions are rethrown by the returned future's get().
  [[nodiscard]] auto submit(std::function<void()> task) -> std::future<void>;

  static auto shared() -> ThreadPool &;

  // True while executing a task on a shared-pool worker (for nest detection).
  static auto on_worker_thread() noexcept -> bool;

private:
  struct Impl;
  Impl *impl_;
  ThreadPoolLifetime lifetime_;
};

namespace detail {

inline constexpr int64_t kDefaultParallelGrain = 4096;

// Work size and the minimum items each thread should receive.
struct parallel_workload {
  int64_t count;
  int64_t min_grain;
};

inline auto effective_parallel_threads(int num_threads,
                                       const parallel_workload &workload)
    -> int {
  const int64_t count = workload.count;
  const int64_t min_grain = workload.min_grain;
  int threads = std::max(1, num_threads);
  if (count <= 0) {
    return 1;
  }
  if (static_cast<int64_t>(threads) > count) {
    threads = static_cast<int>(count);
  }
  // When min_grain > 1, keep work per shard roughly >= grain (serial if
  // count < grain).
  if (min_grain > 1) {
    threads = static_cast<int>(
        std::min<int64_t>(threads, std::max<int64_t>(1, count / min_grain)));
  }
  return threads;
}

} // namespace detail

// Static partition of [begin, end) across num_threads contiguous shards.
// min_grain: when count >= min_grain, caps threads so each gets ~min_grain
// items. Use min_grain=1 for heavy per-index work (one encode shard per
// thread). The 2-arg overload uses ScopedParallelThreadBudget + grain 4096.
template <typename Fn>
void parallel_for(int64_t begin, int64_t end, int num_threads, Fn &&fn,
                  int64_t min_grain = 1) {
  // Bind once: every shard invokes the same callable as an lvalue, so it is
  // never moved from across parallel iterations.
  auto &&task = std::forward<Fn>(fn);
  const int inherited_thread_budget = ScopedParallelThreadBudget::current();
  if (begin >= end) {
    return;
  }

  const int64_t count = end - begin;
  const int threads = detail::effective_parallel_threads(
      num_threads, {.count = count, .min_grain = min_grain});
  if (threads <= 1) {
    for (int64_t index = begin; index < end; ++index) {
      task(index);
    }
    return;
  }

  std::mutex exception_mutex;
  std::exception_ptr first_exception;
  auto capture_exception = [&](const std::exception_ptr &ptr) {
    std::scoped_lock const lock(exception_mutex);
    if (!first_exception) {
      first_exception = ptr;
    }
  };

  auto run_shard = [&](int shard) {
    const ScopedParallelThreadBudget thread_budget(inherited_thread_budget);
    const int64_t shard_begin =
        begin + ((count * static_cast<int64_t>(shard)) / threads);
    const int64_t shard_end =
        begin + ((count * static_cast<int64_t>(shard + 1)) / threads);
    try {
      for (int64_t index = shard_begin; index < shard_end; ++index) {
        task(index);
      }
    } catch (...) {
      capture_exception(std::current_exception());
    }
  };

  // Nested parallel_for on a pool worker must not wait on the same pool.
  if (ThreadPool::on_worker_thread()) {
    std::vector<std::jthread> workers;
    workers.reserve(static_cast<size_t>(threads - 1));
    for (int shard = 1; shard < threads; ++shard) {
      workers.emplace_back([&, shard] {
        // These threads count as workers too, so a deeper parallel_for also
        // spawns threads instead of queueing on a pool they may be blocking.
        const ScopedWorkerThreadMark worker_mark;
        run_shard(shard);
      });
    }
    run_shard(0);
    workers.clear();
  } else {
    ThreadPool &pool = ThreadPool::shared();
    std::vector<std::future<void>> futures;
    futures.reserve(static_cast<size_t>(threads - 1));
    try {
      for (int shard = 1; shard < threads; ++shard) {
        futures.push_back(pool.submit([&, shard] { run_shard(shard); }));
      }
    } catch (...) {
      // Queued shards reference this stack frame; let them finish first.
      for (const auto &queued : futures) {
        queued.wait();
      }
      throw;
    }
    run_shard(0);
    for (auto &future : futures) {
      future.get();
    }
  }

  if (first_exception) {
    std::rethrow_exception(first_exception);
  }
}

template <typename Fn> void parallel_for(int64_t begin, int64_t end, Fn &&fn) {
  parallel_for(begin, end, ScopedParallelThreadBudget::current(),
               std::forward<Fn>(fn), detail::kDefaultParallelGrain);
}

} // namespace spring

#endif // SPRING_THREAD_POOL_H_
