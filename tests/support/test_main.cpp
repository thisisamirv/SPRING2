#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>

TEST_CASE("Test output working directory is under out/tests") {
  CHECK(std::filesystem::equivalent(std::filesystem::current_path(),
                                    SPRING_TEST_OUTPUT_DIR));
}

TEST_CASE("doctest translates active and missing exceptions") {
  CHECK(doctest::detail::translateActiveException() ==
        doctest::String("no active exception"));
  try {
    throw std::runtime_error("translation test");
  } catch (...) {
    CHECK(doctest::detail::translateActiveException() ==
          doctest::String("translation test"));
  }
}

TEST_CASE("doctest custom translators handle active and missing exceptions") {
  const doctest::detail::ExceptionTranslator<const std::invalid_argument &>
      translator([](const std::invalid_argument &) -> doctest::String {
        return "custom exception";
      });
  doctest::String result;
  CHECK_FALSE(translator.translate(result));
  try {
    throw std::invalid_argument("custom");
  } catch (...) {
    CHECK(translator.translate(result));
    CHECK(result == doctest::String("custom exception"));
  }
  try {
    throw std::runtime_error("unmatched");
  } catch (...) {
    CHECK_FALSE(translator.translate(result));
  }
}

// The standard main signature requires mutable argv.
// NOLINTNEXTLINE(misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    std::filesystem::create_directories(SPRING_TEST_OUTPUT_DIR);
    std::filesystem::current_path(SPRING_TEST_OUTPUT_DIR);
    doctest::Context context(argc, argv);
    return context.run();
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs("Test runner error: ", stderr));
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(
        std::fputs("Test runner error: unknown exception\n", stderr));
    return 1;
  }
}
