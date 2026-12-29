#ifndef SPRING_TESTS_SUPPORT_LOG_TIMINGS_H_
#define SPRING_TESTS_SUPPORT_LOG_TIMINGS_H_

#include <string>
#include <utility>
#include <vector>

namespace test_support {

using StepTimings = std::vector<std::pair<std::string, double>>;
auto parse_step_timings(const std::string &output) -> StepTimings;

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_LOG_TIMINGS_H_
