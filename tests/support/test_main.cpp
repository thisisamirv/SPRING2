#include "test_main.h"

#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include <filesystem>
#include <iostream>

TEST_CASE("Test output working directory is under out/tests") {
  CHECK(std::filesystem::equivalent(std::filesystem::current_path(),
                                    SPRING_TEST_OUTPUT_DIR));
}

auto run_spring_tests(int argc, const char *const *argv) -> int {
  try {
    std::filesystem::create_directories(SPRING_TEST_OUTPUT_DIR);
    std::filesystem::current_path(SPRING_TEST_OUTPUT_DIR);
  } catch (const std::filesystem::filesystem_error &error) {
    std::cerr << "Cannot set test output directory: " << error.what() << '\n';
    return 1;
  }
  doctest::Context context(argc, argv);
  return context.run();
}
