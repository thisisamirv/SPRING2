// Implements the shared jthread work queue
// and parallel thread budget.

#include "thread_pool.h"

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace spring {

namespace {

auto clamp_worker_count(int requested) -> int {
  if (requested <= 0) {
    const unsigned hardware = std::thread::hardware_concurrency();
    return hardware == 0 ? 1 : static_cast<int>(hardware);
  }
  return requested;
}

// 0 => use hardware default via default_parallel_thread_count().
auto parallel_thread_budget() -> int & {
  static thread_local int budget = 0;
  return budget;
}

auto on_pool_worker_flag() -> bool & {
  thread_local bool on_worker = false;
  return on_worker;
}

} // namespace

ScopedParallelThreadBudget::ScopedParallelThreadBudget(int thread_count)
    : previous_(parallel_thread_budget()) {
  parallel_thread_budget() = std::max(1, thread_count);
}

ScopedParallelThreadBudget::~ScopedParallelThreadBudget() {
  parallel_thread_budget() = previous_;
}

auto ScopedParallelThreadBudget::current() -> int {
  const int budget = parallel_thread_budget();
  return budget > 0 ? budget : default_parallel_thread_count();
}

ScopedWorkerThreadMark::ScopedWorkerThreadMark()
    : previous_(on_pool_worker_flag()) {
  on_pool_worker_flag() = true;
}

ScopedWorkerThreadMark::~ScopedWorkerThreadMark() {
  on_pool_worker_flag() = previous_;
}

struct ThreadPool::Impl {
  using Task = std::packaged_task<void()>;

  explicit Impl(int worker_count)
      : worker_count_(clamp_worker_count(worker_count)) {
    workers_.reserve(static_cast<std::size_t>(worker_count_));
    for (int index = 0; index < worker_count_; ++index) {
      workers_.emplace_back([this](const std::stop_token &stop_token) {
        for (;;) {
          Task task;
          {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, stop_token,
                            [this] { return stop_ || !tasks_.empty(); });
            if ((stop_ || stop_token.stop_requested()) && tasks_.empty()) {
              return;
            }
            if (tasks_.empty()) {
              continue;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
          }
          on_pool_worker_flag() = true;
          task();
          on_pool_worker_flag() = false;
        }
      });
    }
  }

  Impl(const Impl &) = delete;
  auto operator=(const Impl &) -> Impl & = delete;
  Impl(Impl &&) = delete;
  auto operator=(Impl &&) -> Impl & = delete;

  ~Impl() {
    {
      const std::scoped_lock lock(mutex_);
      stop_ = true;
    }
    condition_.notify_all();
    workers_.clear();
  }

  auto submit(std::function<void()> task) -> std::future<void> {
    Task packaged_task(std::move(task));
    std::future<void> result = packaged_task.get_future();
    {
      const std::scoped_lock lock(mutex_);
      if (stop_) {
        throw std::runtime_error("ThreadPool is stopped");
      }
      tasks_.push_back(std::move(packaged_task));
    }
    condition_.notify_one();
    return result;
  }

  [[nodiscard]] auto worker_count() const -> int { return worker_count_; }

private:
  int worker_count_;
  std::mutex mutex_;
  std::condition_variable_any condition_;
  std::deque<Task> tasks_;
  std::vector<std::jthread> workers_;
  bool stop_ = false;
};

ThreadPool::ThreadPool(int worker_count, ThreadPoolLifetime lifetime)
    : impl_(new Impl(worker_count)), lifetime_(lifetime) {}

ThreadPool::~ThreadPool() {
  if (lifetime_ == ThreadPoolLifetime::kJoinOnDestruction) {
    delete impl_;
  }
}

auto ThreadPool::worker_count() const noexcept -> int {
  return impl_->worker_count();
}

auto ThreadPool::submit(std::function<void()> task) -> std::future<void> {
  return impl_->submit(std::move(task));
}

auto ThreadPool::on_worker_thread() noexcept -> bool {
  return on_pool_worker_flag();
}

auto ThreadPool::shared() -> ThreadPool & {
  // Size to hardware so queued work from -t <= cores stays busy; larger -t
  // still works via the task queue. Workers are never joined at exit: joining
  // during static destruction (or DLL_PROCESS_DETACH under the loader lock)
  // can deadlock, and the OS reclaims the idle threads.
  static ThreadPool pool(default_parallel_thread_count(),
                         ThreadPoolLifetime::kLeakAtExit);
  return pool;
}

auto default_parallel_thread_count() -> int {
  const unsigned hardware = std::thread::hardware_concurrency();
  return hardware == 0 ? 1 : static_cast<int>(hardware);
}

} // namespace spring
