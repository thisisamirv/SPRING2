// Shared std::jthread work queue and static-schedule parallel_for used for
// application parallelism (replaces OpenMP parallel fors).

#ifndef SPRING_THREAD_POOL_H_
#define SPRING_THREAD_POOL_H_

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace spring {

// Default worker count for heuristics that previously used the former OpenMP
// maximum-thread query.
int default_parallel_thread_count();

// Process-wide pool sized from hardware_concurrency (at least 1).
class ThreadPool {
public:
  explicit ThreadPool(int worker_count);
  ~ThreadPool();

  ThreadPool(const ThreadPool &) = delete;
  ThreadPool &operator=(const ThreadPool &) = delete;

  int worker_count() const noexcept;

  void submit(std::function<void()> task);

  static ThreadPool &shared();

private:
  struct Impl;
  Impl *impl_;
};

// Static partition of [begin, end) across num_threads contiguous shards.
// Template so capturing lambdas work without std::function conversion (which
// clangd/MSVC STL often mishandle in headers under Windows).
template <typename Fn>
void parallel_for(int64_t begin, int64_t end, int num_threads, Fn &&fn) {
  if (begin >= end) {
    return;
  }

  const int64_t count = end - begin;
  int threads = std::max(1, num_threads);
  if (static_cast<int64_t>(threads) > count) {
    threads = static_cast<int>(count);
  }
  if (threads <= 1) {
    for (int64_t index = begin; index < end; ++index) {
      fn(index);
    }
    return;
  }

  // Fork-join on dedicated jthreads (caller runs shard 0).
  std::mutex exception_mutex;
  std::exception_ptr first_exception;
  auto capture_exception = [&](std::exception_ptr ptr) {
    std::lock_guard<std::mutex> lock(exception_mutex);
    if (!first_exception) {
      first_exception = std::move(ptr);
    }
  };

  auto run_shard = [&](int shard) {
    const int64_t shard_begin =
        begin + (count * static_cast<int64_t>(shard)) / threads;
    const int64_t shard_end =
        begin + (count * static_cast<int64_t>(shard + 1)) / threads;
    try {
      for (int64_t index = shard_begin; index < shard_end; ++index) {
        fn(index);
      }
    } catch (...) {
      capture_exception(std::current_exception());
    }
  };

  std::vector<std::jthread> workers;
  workers.reserve(static_cast<size_t>(threads - 1));
  for (int shard = 1; shard < threads; ++shard) {
    workers.emplace_back([&, shard] { run_shard(shard); });
  }
  run_shard(0);
  workers.clear(); // join

  if (first_exception) {
    std::rethrow_exception(first_exception);
  }
}

template <typename Fn> void parallel_for(int64_t begin, int64_t end, Fn &&fn) {
  parallel_for(begin, end, default_parallel_thread_count(),
               std::forward<Fn>(fn));
}

} // namespace spring

#endif // SPRING_THREAD_POOL_H_
