#ifndef SPRING_TESTS_SUPPORT_BENCHMARK_INPUTS_H_
#define SPRING_TESTS_SUPPORT_BENCHMARK_INPUTS_H_

#include <filesystem>

namespace spring::bench {

auto big_input_path(int mate) -> std::filesystem::path;
void download_big_input(int mate);

} // namespace spring::bench

#endif // SPRING_TESTS_SUPPORT_BENCHMARK_INPUTS_H_
