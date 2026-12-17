#ifndef SPRING_VENDOR_BENCHMARK_HPP
#define SPRING_VENDOR_BENCHMARK_HPP

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace benchmark {

struct Options {
  double seconds = 0.2;
  std::size_t samples = 5;
  std::size_t size = 1024 * 1024;
};

inline volatile std::uint64_t sink = 0;

inline void require(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

inline void consume(std::uint64_t value) { sink = sink ^ value; }

inline void clobber_memory() {
#if defined(_MSC_VER)
  _ReadWriteBarrier();
#elif defined(__GNUC__) || defined(__clang__)
  __asm__ __volatile__("" : : : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
}

inline std::uint64_t random_u64(std::uint64_t &state) {
  state += UINT64_C(0x9e3779b97f4a7c15);
  auto value = state;
  value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31);
}

inline std::vector<unsigned char> make_bytes(std::size_t size,
                                             std::string_view pattern) {
  require(pattern == "dna" || pattern == "qualities" || pattern == "random",
          "unknown input pattern");
  std::vector<unsigned char> result(size);
  std::uint64_t state = UINT64_C(0x535052494e473200);
  for (auto &value : result) {
    const auto random = random_u64(state);
    if (pattern == "dna") {
      value = static_cast<unsigned char>("ACGT"[random & 3]);
    } else if (pattern == "qualities") {
      value = static_cast<unsigned char>(
          33 + (random % 10 == 0 ? random % 41 : 35 + random % 7));
    } else {
      value = static_cast<unsigned char>(random);
    }
  }
  return result;
}

inline Options parse_options(int argc, char **argv) {
  Options result;
  for (int i = 1; i < argc; i += 2) {
    require(i + 1 < argc, "each option requires a value");
    const std::string name(argv[i]);
    const std::string value(argv[i + 1]);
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
  require(std::isfinite(result.seconds) && result.seconds >= 0.001 &&
              result.seconds <= 10,
          "--seconds must be between 0.001 and 10");
  require(result.samples >= 1 && result.samples <= 31,
          "--samples must be between 1 and 31");
  require(result.size >= 1024 && result.size <= 16 * 1024 * 1024,
          "--size must be between 1024 and 16777216 bytes");
  return result;
}

template <typename Function>
void run(std::string_view library, std::string_view name, std::string_view unit,
         double work_per_iteration, const Options &options, Function function) {
  require(work_per_iteration > 0 && std::isfinite(work_per_iteration),
          "invalid work count");
  function();
  std::vector<double> elapsed;
  std::vector<double> rates;
  std::vector<std::uint64_t> iterations;
  for (std::size_t sample = 0; sample < options.samples; ++sample) {
    std::uint64_t count = 0;
    const auto start = std::chrono::steady_clock::now();
    double seconds;
    do {
      clobber_memory();
      function();
      clobber_memory();
      ++count;
      seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                              start)
                    .count();
    } while (seconds < options.seconds);
    elapsed.push_back(seconds);
    iterations.push_back(count);
    rates.push_back(work_per_iteration * static_cast<double>(count) / seconds);
  }
  auto ordered = rates;
  std::sort(ordered.begin(), ordered.end());
  const auto middle = ordered.size() / 2;
  const double median = ordered.size() % 2 == 0
                            ? (ordered[middle - 1] + ordered[middle]) / 2
                            : ordered[middle];
  std::cout << std::setprecision(17)
            << "{\"library\":" << std::quoted(std::string(library))
            << ",\"case\":" << std::quoted(std::string(name))
            << ",\"unit\":" << std::quoted(std::string(unit))
            << ",\"work_per_iteration\":" << work_per_iteration
            << ",\"median_rate\":" << median
            << ",\"min_rate\":" << ordered.front()
            << ",\"max_rate\":" << ordered.back() << ",\"checksum\":" << sink
            << ",\"samples\":[";
  for (std::size_t i = 0; i < rates.size(); ++i) {
    if (i != 0) {
      std::cout << ',';
    }
    std::cout << "{\"seconds\":" << elapsed[i]
              << ",\"iterations\":" << iterations[i] << ",\"rate\":" << rates[i]
              << '}';
  }
  std::cout << "]}" << std::endl;
}

template <typename Function>
int run_main(int argc, char **argv, std::string_view library,
             Function function) {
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
  }
  return 1;
}

} // namespace benchmark

#endif
