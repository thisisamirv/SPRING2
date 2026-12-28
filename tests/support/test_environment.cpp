#include "test_environment.h"

#include "platform.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#ifdef _MSC_VER
// The MSVC CRT declares _putenv_s in stdlib.h.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <stdlib.h>
#endif

namespace test_support {
namespace {

enum class SetEnvResult : std::uint8_t { success, failed, partially_applied };

auto set_env(const std::string &name, const char *value,
             WindowsEnvironmentSync windows_sync) -> SetEnvResult {
#ifdef _WIN32
  if (_putenv_s(name.c_str(), value == nullptr ? "" : value) != 0) {
    return SetEnvResult::failed;
  }
  if (windows_sync == WindowsEnvironmentSync::crt_only) {
    return SetEnvResult::success;
  }
  return spring::platform::set_environment(name.c_str(), value)
             ? SetEnvResult::success
             : SetEnvResult::partially_applied;
#else
  static_cast<void>(windows_sync);
  return spring::platform::set_environment(name.c_str(), value)
             ? SetEnvResult::success
             : SetEnvResult::failed;
#endif
}

void report_restore_failure(const std::string &name) noexcept {
  static_cast<void>(
      std::fputs("Unable to restore environment variable: ", stderr));
  static_cast<void>(std::fputs(name.c_str(), stderr));
  static_cast<void>(std::fputs("\n", stderr));
  std::abort();
}

} // namespace

ScopedEnvVar::ScopedEnvVar(const EnvVar &env)
    : name_(env.name == nullptr ? "" : env.name),
      windows_sync_(env.windows_sync) {
  if (name_.empty() || name_.find('=') != std::string::npos) {
    throw std::invalid_argument("Invalid environment variable name.");
  }
  // NOLINTNEXTLINE(concurrency-mt-unsafe): tests synchronize environment access.
  if (const char *previous = std::getenv(name_.c_str())) {
    prior_ = previous;
  }
  const auto outcome = set_env(name_, env.value, windows_sync_);
  if (outcome != SetEnvResult::success) {
    if (outcome == SetEnvResult::partially_applied &&
        set_env(name_, prior_ ? prior_->c_str() : nullptr, windows_sync_) !=
            SetEnvResult::success) {
      report_restore_failure(name_);
    }
    throw std::runtime_error("Unable to set environment variable: " + name_);
  }
}

ScopedEnvVar::~ScopedEnvVar() noexcept {
  if (set_env(name_, prior_ ? prior_->c_str() : nullptr, windows_sync_) !=
      SetEnvResult::success) {
    report_restore_failure(name_);
  }
}

} // namespace test_support
