// Implements the shared jthread work queue.

#include "thread_pool.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace spring {

namespace {

int clamp_worker_count(int requested) {
  if (requested <= 0) {
    const unsigned hardware = std::thread::hardware_concurrency();
    return hardware == 0 ? 1 : static_cast<int>(hardware);
  }
  return requested;
}

} // namespace

struct ThreadPool::Impl {
  explicit Impl(int worker_count)
      : worker_count_(clamp_worker_count(worker_count)), stop_(false) {
    workers_.reserve(static_cast<size_t>(worker_count_));
    for (int index = 0; index < worker_count_; ++index) {
      workers_.emplace_back([this](std::stop_token stop_token) {
        for (;;) {
          std::function<void()> task;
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
          task();
        }
      });
    }
  }

  ~Impl() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stop_ = true;
    }
    condition_.notify_all();
    workers_.clear();
  }

  void submit(std::function<void()> task) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stop_) {
        throw std::runtime_error("ThreadPool is stopped");
      }
      tasks_.push_back(std::move(task));
    }
    condition_.notify_one();
  }

  int worker_count_;
  std::mutex mutex_;
  std::condition_variable_any condition_;
  std::deque<std::function<void()>> tasks_;
  std::vector<std::jthread> workers_;
  bool stop_;
};

ThreadPool::ThreadPool(int worker_count) : impl_(new Impl(worker_count)) {}

ThreadPool::~ThreadPool() { delete impl_; }

int ThreadPool::worker_count() const noexcept { return impl_->worker_count_; }

void ThreadPool::submit(std::function<void()> task) {
  impl_->submit(std::move(task));
}

ThreadPool &ThreadPool::shared() {
  static ThreadPool pool(default_parallel_thread_count());
  return pool;
}

int default_parallel_thread_count() {
  const unsigned hardware = std::thread::hardware_concurrency();
  return hardware == 0 ? 1 : static_cast<int>(hardware);
}

} // namespace spring
