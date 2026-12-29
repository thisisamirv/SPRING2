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

// Restores the process environment without synchronizing the Windows CRT.
class ScopedProcessEnvVar {
public:
  ScopedProcessEnvVar(const char *name, const char *value);
  ~ScopedProcessEnvVar() noexcept;

  ScopedProcessEnvVar(const ScopedProcessEnvVar &) = delete;
  auto operator=(const ScopedProcessEnvVar &) -> ScopedProcessEnvVar & = delete;
  ScopedProcessEnvVar(ScopedProcessEnvVar &&) = delete;
  auto operator=(ScopedProcessEnvVar &&) -> ScopedProcessEnvVar & = delete;

private:
  const char *name_;
  bool had_prior_;
  std::string prior_;
};

auto read_process_env(const char *name) -> std::optional<std::string>;

} // namespace test_support

#endif // SPRING2_TESTS_SUPPORT_TEST_ENVIRONMENT_H
