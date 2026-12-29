#ifndef SPRING_TESTS_SUPPORT_COMMAND_LINE_H_
#define SPRING_TESTS_SUPPORT_COMMAND_LINE_H_

#include <iosfwd>
#include <string>
#include <vector>

namespace test_support {

class ScopedCoutCapture {
public:
  explicit ScopedCoutCapture(std::ostream &output);
  ~ScopedCoutCapture() noexcept;
  ScopedCoutCapture(const ScopedCoutCapture &) = delete;
  auto operator=(const ScopedCoutCapture &) -> ScopedCoutCapture & = delete;
  ScopedCoutCapture(ScopedCoutCapture &&) = delete;
  auto operator=(ScopedCoutCapture &&) -> ScopedCoutCapture & = delete;

private:
  std::streambuf *previous_;
};

auto shell_quote(const std::string &value) -> std::string;
auto spring_exe() -> std::string;
inline auto q(const std::string &value) -> std::string {
  return shell_quote(value);
}
auto spring_command(const std::vector<std::string> &args) -> std::string;
auto system_status(const std::string &cmd) -> int;
void run_spring(const std::string &cmd);

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_COMMAND_LINE_H_
