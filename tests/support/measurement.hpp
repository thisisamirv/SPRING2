#ifndef SPRING_TESTS_SUPPORT_MEASUREMENT_HPP
#define SPRING_TESTS_SUPPORT_MEASUREMENT_HPP

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace benchmark {

constexpr std::size_t kDefaultSize = std::size_t{1024} * 1024U;
constexpr std::size_t kMaxSize = std::size_t{16} * 1024U * 1024U;
constexpr double kMinimumSeconds = 0.001;

struct Options {
  double seconds = 0.2;
  std::size_t samples = 5;
  std::size_t size = kDefaultSize;
};

inline void require(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

inline auto checksum_sink() -> volatile std::uint64_t & {
  static volatile std::uint64_t sink = 0;
  return sink;
}

inline auto checksum() -> std::uint64_t { return checksum_sink(); }

inline void consume(std::uint64_t value) {
  auto &sink = checksum_sink();
  sink = sink ^ value;
}

inline void clobber_memory() {
  std::atomic_signal_fence(std::memory_order_seq_cst);
}

inline auto random_u64(std::uint64_t &state) -> std::uint64_t {
  state += UINT64_C(0x9e3779b97f4a7c15);
  auto value = state;
  value = (value ^ (value >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27U)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

inline auto make_bytes(std::size_t size, std::string_view pattern)
    -> std::vector<unsigned char> {
  constexpr std::array<unsigned char, 4> kDnaSymbols{'A', 'C', 'G', 'T'};
  constexpr std::uint64_t kDnaMask = UINT64_C(3);
  constexpr std::uint64_t kQualityOutlierFrequency = UINT64_C(10);
  constexpr std::uint64_t kQualityOutlierCount = UINT64_C(41);
  constexpr std::uint64_t kQualityBase = UINT64_C(35);
  constexpr std::uint64_t kQualityVariants = UINT64_C(7);
  constexpr unsigned char kQualityOffset = 33;
  require(pattern == "dna" || pattern == "qualities" || pattern == "random",
          "unknown input pattern");
  std::vector<unsigned char> result(size);
  std::uint64_t state = UINT64_C(0x535052494e473200);
  for (auto &value : result) {
    const auto random = random_u64(state);
    if (pattern == "dna") {
      value = kDnaSymbols.at(static_cast<std::size_t>(random & kDnaMask));
    } else if (pattern == "qualities") {
      value = static_cast<unsigned char>(
          kQualityOffset + (random % kQualityOutlierFrequency == 0
                                ? random % kQualityOutlierCount
                                : kQualityBase + (random % kQualityVariants)));
    } else {
      value = static_cast<unsigned char>(random);
    }
  }
  return result;
}

inline auto parse_options(int argc, char *const *argv) -> Options {
  Options result;
  const auto arguments =
      std::span<char *const>(argv, static_cast<std::size_t>(argc));
  auto argument = arguments.begin();
  if (argument != arguments.end()) {
    ++argument;
  }
  while (argument != arguments.end()) {
    const auto value_argument = std::next(argument);
    require(value_argument != arguments.end(), "each option requires a value");
    const std::string name(*argument);
    const std::string value(*value_argument);
    argument = std::next(value_argument);
    std::size_t used = 0;
    if (name == "--seconds") {
      result.seconds = std::stod(value, &used);
    } else if (name == "--samples" || name == "--size") {
      require(!value.empty() && value.front() != '-',
              "expected a positive integer");
      const auto number = std::stoull(value, &used);
      require(number <= SIZE_MAX, "integer is too large for this platform");
      if (name == "--samples") {
        result.samples = static_cast<std::size_t>(number);
      } else {
        result.size = static_cast<std::size_t>(number);
      }
    } else {
      throw std::runtime_error("unknown option: " + name);
    }
    require(used == value.size(), "invalid numeric option");
  }
  require(std::isfinite(result.seconds) && result.seconds >= kMinimumSeconds &&
              result.seconds <= 10,
          "--seconds must be between 0.001 and 10");
  require(result.samples >= 1 && result.samples <= 31,
          "--samples must be between 1 and 31");
  require(result.size >= 1024 && result.size <= kMaxSize,
          "--size must be between 1024 and 16777216 bytes");
  return result;
}

template <typename Function>
inline auto run(std::string_view library, std::string_view name,
                std::string_view unit, double work_per_iteration,
                const Options &options, Function function) -> void {
  require(work_per_iteration > 0 && std::isfinite(work_per_iteration),
          "invalid work count");
  function();
  std::vector<double> elapsed;
  std::vector<double> rates;
  std::vector<std::uint64_t> iterations;
  for (std::size_t sample = 0; sample < options.samples; ++sample) {
    std::uint64_t count = 0;
    const auto start = std::chrono::steady_clock::now();
    double seconds = 0.0;
    while (seconds < options.seconds) {
      clobber_memory();
      function();
      clobber_memory();
      ++count;
      seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                              start)
                    .count();
    }
    elapsed.push_back(seconds);
    iterations.push_back(count);
    rates.push_back(work_per_iteration * static_cast<double>(count) / seconds);
  }
  auto ordered = rates;
  std::ranges::sort(ordered);
  const auto middle = ordered.size() / 2;
  const double median = ordered.size() % 2 == 0
                            ? (ordered.at(middle - 1) + ordered.at(middle)) / 2
                            : ordered.at(middle);
  std::cout << std::setprecision(17)
            << "{\"library\":" << std::quoted(std::string(library))
            << ",\"case\":" << std::quoted(std::string(name))
            << ",\"unit\":" << std::quoted(std::string(unit))
            << ",\"work_per_iteration\":" << work_per_iteration
            << ",\"median_rate\":" << median
            << ",\"min_rate\":" << ordered.front()
            << ",\"max_rate\":" << ordered.back()
            << ",\"checksum\":" << checksum() << ",\"samples\":[";
  for (std::size_t index = 0; index < rates.size(); ++index) {
    if (index != 0) {
      std::cout << ',';
    }
    std::cout << "{\"seconds\":" << elapsed.at(index)
              << ",\"iterations\":" << iterations.at(index)
              << ",\"rate\":" << rates.at(index) << '}';
  }
  std::cout << "]}\n";
}

template <typename Function>
inline auto run_main_impl(int argc, char **argv, std::string_view library,
                          Function function) -> int {
  try {
    function(parse_options(argc, argv));
    return 0;
  } catch (const std::invalid_argument &error) {
    std::cerr << library << " benchmark argument error: " << error.what()
              << '\n';
  } catch (const std::out_of_range &error) {
    std::cerr << library << " benchmark argument range error: " << error.what()
              << '\n';
  } catch (const std::runtime_error &error) {
    std::cerr << library << " benchmark failed: " << error.what() << '\n';
  } catch (const std::exception &error) {
    std::cerr << library << " benchmark failed: " << error.what() << '\n';
  } catch (...) {
    std::cerr << library << " benchmark failed with an unknown exception\n";
  }
  return 1;
}

template <typename Function>
inline auto run_main(int argc, char **argv, std::string_view library,
                     Function function) noexcept -> int {
  try {
    return run_main_impl(argc, argv, library, function);
  } catch (...) {
    return 1;
  }
}

} // namespace benchmark

#endif
