#ifndef SPRING_TEST_FAILURE_INJECTION_H_
#define SPRING_TEST_FAILURE_INJECTION_H_

#ifdef SPRING_ENABLE_TEST_FAILURE_INJECTION
#include <cstdlib>
#endif
#include <string_view>

namespace spring::test_hooks {

inline auto failure_requested(const std::string_view point) noexcept -> bool {
#ifdef SPRING_ENABLE_TEST_FAILURE_INJECTION
  const char *configured = std::getenv("SPRING_TEST_FAILURE_POINT");
  return configured != nullptr && point == configured;
#else
  static_cast<void>(point);
  return false;
#endif
}

} // namespace spring::test_hooks

#endif // SPRING_TEST_FAILURE_INJECTION_H_
