#ifndef SPRING_TESTS_SUPPORT_COMMAND_LINE_H_
#define SPRING_TESTS_SUPPORT_COMMAND_LINE_H_

#include <filesystem>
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

auto spring_binary() -> std::string;
auto system_status(const std::vector<std::string> &args,
                   const std::filesystem::path &capture = {},
                   bool capture_stderr = true) -> int;
struct TarCreateOptions {
  std::filesystem::path directory;
  std::filesystem::path archive;
};
auto tar_create(const TarCreateOptions &options) -> int;
void run_spring(const std::vector<std::string> &args);
} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_COMMAND_LINE_H_
