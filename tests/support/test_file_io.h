#ifndef SPRING2_TESTS_SUPPORT_TEST_FILE_IO_H
#define SPRING2_TESTS_SUPPORT_TEST_FILE_IO_H

#include "doctest/doctest.h"
#include <filesystem>
#include <string>

namespace test_support {

auto read_file_binary(const std::filesystem::path &path) -> std::string;
auto read_gzip_file_binary(const std::filesystem::path &path) -> std::string;

inline void check_bytes_equal(const std::string &actual,
                              const std::string &expected,
                              const char *description = "") {
  const bool match = (actual == expected);
  CHECK_MESSAGE(match, "Content mismatch ["
                           << description << "]: actual=" << actual.size()
                           << " bytes, expected=" << expected.size()
                           << " bytes");
}

} // namespace test_support

#endif // SPRING2_TESTS_SUPPORT_TEST_FILE_IO_H
