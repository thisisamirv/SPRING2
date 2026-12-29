#ifndef SPRING_BENCH_COMMANDS_H_
#define SPRING_BENCH_COMMANDS_H_

#include <string>
#include <vector>

namespace spring::bench {

auto run_quick(const std::vector<std::string> &args) -> int;
auto run_prepare_inputs() -> int;
auto run_comparison(const std::string &label) -> int;
auto run_report() -> int;
auto run_regression() -> int;
auto run_thread_crc() -> int;
auto run_vendor(const std::vector<std::string> &args) -> int;

} // namespace spring::bench

#endif // SPRING_BENCH_COMMANDS_H_
