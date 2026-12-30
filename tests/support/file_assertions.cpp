#include "file_assertions.h"

#include "doctest/doctest.h"
#include "test_file_io.h"
#include <algorithm>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

namespace test_support {
namespace {

auto normalize_text_impl(const std::string &text) -> std::string {
  std::string normalized;
  normalized.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text.at(i) == '\r' && i + 1 < text.size() && text.at(i + 1) == '\n') {
      continue;
    }
    normalized.push_back(text.at(i));
  }
  return normalized;
}

auto split_lines(const std::string &text) -> std::vector<std::string> {
  std::vector<std::string> lines;
  std::istringstream stream(text);
  for (std::string line; std::getline(stream, line);) {
    lines.push_back(line);
  }
  return lines;
}

} // namespace

auto normalize_text(const std::string &text) -> std::string {
  return normalize_text_impl(text);
}

void expect_text_match(const ComparedPaths &paths) {
  const std::string actual = normalize_text(read_file_binary(paths.actual));
  const std::string expected = normalize_text(read_file_binary(paths.expected));
  CHECK(actual == expected);
}

void expect_gzip_output_matches(const ComparedPaths &paths) {
  const std::string actual =
      normalize_text(read_gzip_file_binary(paths.actual));
  const std::string expected = normalize_text(read_file_binary(paths.expected));
  CHECK(actual == expected);
}

void expect_line_count_match(const ComparedPaths &paths) {
  const auto actual_lines =
      split_lines(normalize_text(read_file_binary(paths.actual)));
  const auto expected_lines =
      split_lines(normalize_text(read_file_binary(paths.expected)));
  CHECK(actual_lines.size() == expected_lines.size());
}

void expect_sorted_match(const ComparedPaths &paths) {
  auto actual_lines =
      split_lines(normalize_text(read_file_binary(paths.actual)));
  auto expected_lines =
      split_lines(normalize_text(read_file_binary(paths.expected)));
  std::ranges::sort(actual_lines);
  std::ranges::sort(expected_lines);
  CHECK(actual_lines == expected_lines);
}

void expect_files_identical(const std::string &left_path,
                            const std::string &right_path) {
  const std::string left = read_file_binary(left_path);
  const std::string right = read_file_binary(right_path);
  const bool match = left == right;
  CHECK_MESSAGE(match, "Binary mismatch: "
                           << left_path << " (" << left.size() << " bytes) vs "
                           << right_path << " (" << right.size() << " bytes)");
}

} // namespace test_support
