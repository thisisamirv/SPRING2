// Small RAII helpers for mutex locking used by reorder/encode hot paths.

#ifndef SPRING_RAII_H_
#define SPRING_RAII_H_

#include <mutex>

namespace spring {

class SpringMutex {
public:
  SpringMutex() = default;
  ~SpringMutex() = default;
  SpringMutex(const SpringMutex &) = delete;
  auto operator=(const SpringMutex &) -> SpringMutex & = delete;
  SpringMutex(SpringMutex &&) = delete;
  auto operator=(SpringMutex &&) -> SpringMutex & = delete;

  void lock() { mutex_.lock(); }
  void unlock() { mutex_.unlock(); }
  auto try_lock() -> bool { return mutex_.try_lock(); }

private:
  std::mutex mutex_;
};

} // namespace spring

#endif // SPRING_RAII_H_
