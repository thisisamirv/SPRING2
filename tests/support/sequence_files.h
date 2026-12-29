#ifndef SPRING_TESTS_SUPPORT_SEQUENCE_FILES_H_
#define SPRING_TESTS_SUPPORT_SEQUENCE_FILES_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace test_support {

auto max_read_length(const std::filesystem::path &fastq) -> std::size_t;
auto decompressed_size(const std::filesystem::path &path) -> std::int64_t;
auto fastq_match(const std::vector<std::filesystem::path> &inputs,
                 const std::vector<std::filesystem::path> &outputs) -> bool;

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_SEQUENCE_FILES_H_
