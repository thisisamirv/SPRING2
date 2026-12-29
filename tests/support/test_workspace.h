#ifndef SPRING_TESTS_SUPPORT_TEST_WORKSPACE_H_
#define SPRING_TESTS_SUPPORT_TEST_WORKSPACE_H_

#include <filesystem>
#include <string>

namespace test_support {

auto test_workspace_root() -> std::filesystem::path;

struct TestWorkspace {
  explicit TestWorkspace(const std::string &name);
  ~TestWorkspace();

  TestWorkspace(const TestWorkspace &) = delete;
  auto operator=(const TestWorkspace &) -> TestWorkspace & = delete;
  TestWorkspace(TestWorkspace &&) = delete;
  auto operator=(TestWorkspace &&) -> TestWorkspace & = delete;

  [[nodiscard]] auto path(const std::string &name) const -> std::string;

private:
  std::filesystem::path dir;
};

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_TEST_WORKSPACE_H_
