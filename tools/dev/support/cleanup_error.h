#ifndef SPRING_DEV_CLEANUP_ERROR_H_
#define SPRING_DEV_CLEANUP_ERROR_H_

#include <array>
#include <charconv>
#include <cstdio>
#include <limits>
#include <system_error>

namespace spring::dev {

inline void report_cleanup_error(const char *message, int value) noexcept {
  std::array<char, std::numeric_limits<int>::digits10 + 3> buffer{};
  const auto result = std::to_chars(buffer.data(), &buffer.back(), value);
  static_cast<void>(std::fputs(message, stderr));
  if (result.ec == std::errc{}) {
    static_cast<void>(std::fputs(buffer.data(), stderr));
  } else {
    static_cast<void>(std::fputs("error code unavailable", stderr));
  }
  static_cast<void>(std::fputc('\n', stderr));
}

} // namespace spring::dev

#endif
