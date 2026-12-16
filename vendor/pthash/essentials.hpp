#ifndef PTHASH_EXTERNAL_BITS_ESSENTIALS_HPP
#define PTHASH_EXTERNAL_BITS_ESSENTIALS_HPP

/* SPRING2: essentials slimmed to symbols used by pthash builders. */

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace boost {
namespace range {
template <typename Range> auto min_element(Range &r) {
  return std::min_element(std::begin(r), std::end(r));
}
template <typename Range> auto max_element(Range &r) {
  return std::max_element(std::begin(r), std::end(r));
}
template <typename Range, typename T> void fill(Range &r, T const &v) {
  std::fill(std::begin(r), std::end(r), v);
}
template <typename Range> void sort(Range &r) {
  std::sort(std::begin(r), std::end(r));
}
template <typename Range, typename Compare> void sort(Range &r, Compare comp) {
  std::sort(std::begin(r), std::end(r), comp);
}
template <typename Range> auto adjacent_find(Range &r) {
  return std::adjacent_find(std::begin(r), std::end(r));
}
template <typename Range, typename OutIt> void copy(Range const &r, OutIt out) {
  std::copy(std::begin(r), std::end(r), out);
}
} // namespace range
} // namespace boost

namespace essentials {

[[maybe_unused]] static void logger(std::string const &msg) {
  std::cout << msg << std::endl;
}

template <typename WordType = uint64_t>
static uint64_t words_for(uint64_t bits) {
  uint64_t word_bits = sizeof(WordType) * 8;
  return (bits + word_bits - 1) / word_bits;
}

template <typename T> static size_t vec_bytes(T const &vec) {
  using value_type = typename T::value_type;
  return vec.size() * sizeof(value_type) + sizeof(typename T::size_type);
}

template <typename ClockType, typename DurationType> struct timer {
  void start() { m_start = ClockType::now(); }

  void stop() {
    m_stop = ClockType::now();
    auto elapsed = std::chrono::duration_cast<DurationType>(m_stop - m_start);
    m_timings.push_back(static_cast<double>(elapsed.count()));
  }

  void reset() { m_timings.clear(); }

  double elapsed() {
    double sum = 0.0;
    for (double v : m_timings)
      sum += v;
    return sum;
  }

private:
  typename ClockType::time_point m_start;
  typename ClockType::time_point m_stop;
  std::vector<double> m_timings;
};

} // namespace essentials

#endif
