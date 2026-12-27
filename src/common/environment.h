// Owned environment-variable reads shared by configuration code.

#ifndef SPRING_ENVIRONMENT_H_
#define SPRING_ENVIRONMENT_H_

#include <cstdlib> // IWYU pragma: keep
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// windows.h must precede the leaf SDK headers, which are not self-contained.
#include <windows.h> // IWYU pragma: keep

#include <errhandlingapi.h>
#include <minwindef.h>
#include <processenv.h>
#include <winerror.h>
#endif

namespace spring {

// Returns nullopt when a variable is absent and an empty string when it is
// present but empty. On POSIX, callers must ensure the process environment is
// not being mutated concurrently while this function reads/copies the value.
[[nodiscard]] inline auto
read_environment_variable(const std::string_view variable_name)
    -> std::optional<std::string> {
  const std::string owned_name(variable_name);
#ifdef _WIN32
  SetLastError(ERROR_SUCCESS);
  DWORD required_size = GetEnvironmentVariableA(owned_name.c_str(), nullptr, 0);
  if (required_size == 0) {
    const DWORD error = GetLastError();
    if (error == ERROR_ENVVAR_NOT_FOUND) {
      return std::nullopt;
    }
    if (error == ERROR_SUCCESS) {
      return std::string{};
    }
    throw std::system_error(static_cast<int>(error), std::system_category(),
                            "Failed to read environment variable.");
  }

  for (;;) {
    std::string value(required_size, '\0');
    SetLastError(ERROR_SUCCESS);
    const DWORD copied_size = GetEnvironmentVariableA(
        owned_name.c_str(), value.data(), required_size);
    if (copied_size == 0) {
      const DWORD error = GetLastError();
      if (error == ERROR_ENVVAR_NOT_FOUND) {
        return std::nullopt;
      }
      if (error == ERROR_SUCCESS) {
        return std::string{};
      }
      if (error != ERROR_INSUFFICIENT_BUFFER) {
        throw std::system_error(static_cast<int>(error), std::system_category(),
                                "Failed to read environment variable.");
      }
      SetLastError(ERROR_SUCCESS);
      required_size = GetEnvironmentVariableA(owned_name.c_str(), nullptr, 0);
      if (required_size == 0) {
        return std::nullopt;
      }
      continue;
    }
    if (copied_size < required_size) {
      value.resize(copied_size);
      return value;
    }
    required_size = copied_size + 1;
  }
#else
  // POSIX getenv storage is invalidated by concurrent environment mutation.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char *const value = std::getenv(owned_name.c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
#endif
}

} // namespace spring

#endif // SPRING_ENVIRONMENT_H_
