#ifndef SPRING_TESTS_SUPPORT_FILE_ASSERTIONS_H_
#define SPRING_TESTS_SUPPORT_FILE_ASSERTIONS_H_

#include <string>
#include <string_view>

namespace test_support {

auto normalize_text(const std::string &text) -> std::string;

struct ComparedPaths {
  std::string_view actual;
  std::string_view expected;
};

void expect_text_match(const ComparedPaths &paths);
void expect_gzip_output_matches(const ComparedPaths &paths);
void expect_line_count_match(const ComparedPaths &paths);
void expect_sorted_match(const ComparedPaths &paths);
void expect_files_identical(const std::string &left_path,
                            const std::string &right_path);

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_FILE_ASSERTIONS_H_
