#include "test_environment.h"

#include "doctest/doctest.h"
#include "environment.h"
#include "platform.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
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

auto read_prior_environment(const std::string &name)
    -> std::optional<std::string> {
#ifdef _WIN32
  std::size_t required = 0;
  if (getenv_s(&required, nullptr, 0, name.c_str()) != 0) {
    throw std::runtime_error("Unable to read environment variable: " + name);
  }
  if (required == 0) {
    return std::nullopt;
  }
  std::string value(required, '\0');
  std::size_t copied = 0;
  if (getenv_s(&copied, value.data(), value.size(), name.c_str()) != 0) {
    throw std::runtime_error("Unable to read environment variable: " + name);
  }
  if (copied == 0) {
    return std::nullopt;
  }
  value.resize(copied - 1);
  return value;
#else
  return spring::read_environment_variable(name);
#endif
}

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
  prior_ = read_prior_environment(name_);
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

auto read_process_env(const char *name) -> std::optional<std::string> {
  auto value = spring::read_environment_variable(name);
#ifdef _WIN32
  if (value.has_value() && value->empty()) {
    return std::nullopt;
  }
#endif
  return value;
}

ScopedProcessEnvVar::ScopedProcessEnvVar(const char *name, const char *value)
    : name_(name), had_prior_(false) {
  if (const std::optional<std::string> existing = read_process_env(name);
      existing.has_value()) {
    had_prior_ = true;
    prior_ = *existing;
  }
  CHECK_MESSAGE(spring::platform::set_environment(name, value),
                "Unable to set environment variable: " << name);
}

ScopedProcessEnvVar::~ScopedProcessEnvVar() {
  if (had_prior_) {
    CHECK_MESSAGE(spring::platform::set_environment(name_, prior_.c_str()),
                  "Unable to restore environment variable: " << name_);
  } else {
    CHECK_MESSAGE(spring::platform::set_environment(name_, nullptr),
                  "Unable to restore environment variable: " << name_);
  }
}

} // namespace test_support
