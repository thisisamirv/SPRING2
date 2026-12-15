// Small RAII helpers for mutex locking used by reorder/encode hot paths.

#ifndef SPRING_RAII_H_
#define SPRING_RAII_H_

#include <mutex>

namespace spring {

// Drop-in replacement for the former OpenMP omp_lock_t wrapper.
class SpringMutex {
public:
  SpringMutex() = default;
  ~SpringMutex() = default;
  SpringMutex(const SpringMutex &) = delete;
  SpringMutex &operator=(const SpringMutex &) = delete;
  SpringMutex(SpringMutex &&) = delete;
  SpringMutex &operator=(SpringMutex &&) = delete;

  void lock() { mutex_.lock(); }
  void unlock() { mutex_.unlock(); }
  bool try_lock() { return mutex_.try_lock(); }

private:
  std::mutex mutex_;
};

// Compatibility alias while call sites migrate off the OpenMP-era name.
using OmpLock = SpringMutex;

} // namespace spring

#endif // SPRING_RAII_H_
