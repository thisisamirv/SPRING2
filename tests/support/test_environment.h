#ifndef SPRING2_TESTS_SUPPORT_TEST_ENVIRONMENT_H
#define SPRING2_TESTS_SUPPORT_TEST_ENVIRONMENT_H

#include <cstdint>
#include <optional>
#include <string>

namespace test_support {

enum class WindowsEnvironmentSync : std::uint8_t { crt_only, crt_and_process };

struct EnvVar {
  const char *name = nullptr;
  const char *value = nullptr;
  WindowsEnvironmentSync windows_sync = WindowsEnvironmentSync::crt_and_process;
};

// The process environment must not be accessed concurrently while overridden.
class ScopedEnvVar {
public:
  explicit ScopedEnvVar(const EnvVar &env);
  ~ScopedEnvVar() noexcept;

  ScopedEnvVar(const ScopedEnvVar &) = delete;
  auto operator=(const ScopedEnvVar &) -> ScopedEnvVar & = delete;
  ScopedEnvVar(ScopedEnvVar &&) = delete;
  auto operator=(ScopedEnvVar &&) -> ScopedEnvVar & = delete;

private:
  std::string name_;
  std::optional<std::string> prior_;
  WindowsEnvironmentSync windows_sync_;
};

} // namespace test_support

#endif // SPRING2_TESTS_SUPPORT_TEST_ENVIRONMENT_H
