#ifndef SPRING_TESTS_SUPPORT_DISPLAY_FORMAT_H_
#define SPRING_TESTS_SUPPORT_DISPLAY_FORMAT_H_

#include <cstddef>
#include <cstdint>
#include <ios>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace test_support {

inline auto format_fixed(double value, int decimals) -> std::string {
  std::ostringstream out;
  out.setf(std::ios::fixed);
  out.precision(decimals);
  out << value;
  return out.str();
}

inline auto format_thousands(std::int64_t value) -> std::string {
  std::string digits = std::to_string(value);
  for (auto position = static_cast<std::ptrdiff_t>(digits.size()) - 3;
       position > 0; position -= 3) {
    digits.insert(static_cast<std::size_t>(position), 1, ',');
  }
  return digits;
}

inline void print_line(std::string_view text = {}) {
  std::cout << text << std::endl;
}

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_DISPLAY_FORMAT_H_
