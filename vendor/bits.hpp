#ifndef SPRING_BITS_HPP
#define SPRING_BITS_HPP

// essentials.hpp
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

// bit_vector.hpp
/* SPRING2: builder-only bit vector for MPHF search (Minimal=false). */

#include <cassert>
#include <cstdint>
#include <vector>

namespace bits {

struct bit_vector {
  struct builder {
    builder() { clear(); }

    builder(uint64_t num_bits, bool init = 0) { resize(num_bits, init); }

    void clear() {
      m_num_bits = 0;
      m_data.clear();
    }

    void resize(uint64_t num_bits, bool init = 0) {
      m_num_bits = num_bits;
      m_data.resize(essentials::words_for<uint64_t>(num_bits),
                    init ? ~uint64_t(0) : uint64_t(0));
      if (num_bits && init && (num_bits & 63)) {
        m_data.back() >>= 64 - (num_bits & 63);
      }
    }

    void set(uint64_t pos, bool b = true) {
      assert(pos < num_bits());
      uint64_t word = pos >> 6;
      uint64_t pos_in_word = pos & 63;
      m_data[word] &= ~(uint64_t(1) << pos_in_word);
      m_data[word] |= uint64_t(b) << pos_in_word;
    }

    [[nodiscard]] uint64_t get(uint64_t pos) const {
      assert(pos < num_bits());
      uint64_t word = pos >> 6;
      uint64_t pos_in_word = pos & 63;
      return m_data[word] >> pos_in_word & uint64_t(1);
    }

    [[nodiscard]] uint64_t num_bits() const { return m_num_bits; }

  private:
    uint64_t m_num_bits = 0;
    std::vector<uint64_t> m_data;
  };
};

} // namespace bits

// compact_vector.hpp
/* SPRING2: compact_vector slimmed to pilot encode/access. */

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace bits {

struct compact_vector {
  struct builder {
    builder() = default;

    builder(uint64_t n, uint64_t w) { resize(n, w); }

    void resize(uint64_t n, uint64_t w) {
      m_size = n;
      m_width = w;
      m_mask = -(w == 64) | ((uint64_t(1) << w) - 1);
      m_data.resize(essentials::words_for(m_size * m_width) + 1, 0);
    }

    template <typename Iterator>
    builder(Iterator begin, uint64_t n, uint64_t w) : builder(n, w) {
      fill(begin, n);
    }

    template <typename Iterator> void fill(Iterator begin, uint64_t n) {
      if (m_width == 0)
        throw std::runtime_error("width must be > 0");
      for (uint64_t i = 0; i != n; ++i, ++begin) {
        set(i, *begin);
      }
    }

    void set(uint64_t i, uint64_t v) {
      assert(m_width != 0);
      assert(i < m_size);

      uint64_t pos = i * m_width;
      uint64_t block = pos >> 6;
      uint64_t shift = pos & 63;

      m_data[block] &= ~(m_mask << shift);
      m_data[block] |= v << shift;

      // Only spill into the next word when the field crosses a 64-bit boundary.
      // When shift==0, res_shift would be 64 and >> 64 is undefined.
      if (shift != 0) {
        uint64_t res_shift = 64 - shift;
        if (res_shift < m_width) {
          m_data[block + 1] &= ~(m_mask >> res_shift);
          m_data[block + 1] |= v >> res_shift;
        }
      }
    }

    void build(compact_vector &cv) {
      cv.m_size = m_size;
      cv.m_width = m_width;
      cv.m_mask = m_mask;
      cv.m_data = std::move(m_data);
      builder().swap(*this);
    }

    void swap(builder &other) noexcept {
      std::swap(m_size, other.m_size);
      std::swap(m_width, other.m_width);
      std::swap(m_mask, other.m_mask);
      m_data.swap(other.m_data);
    }

  private:
    uint64_t m_size = 0;
    uint64_t m_width = 0;
    uint64_t m_mask = 0;
    std::vector<uint64_t> m_data;
  };

  compact_vector() = default;

  template <typename Iterator> void build(Iterator begin, uint64_t n) {
    assert(n > 0);
    uint64_t max = *std::max_element(begin, begin + n);
    uint64_t width = max == 0 ? 1 : std::ceil(std::log2(max + 1));
    build(begin, n, width);
  }

  template <typename Iterator>
  void build(Iterator begin, uint64_t n, uint64_t w) {
    compact_vector::builder builder(begin, n, w);
    builder.build(*this);
  }

  [[nodiscard]] uint64_t access(uint64_t i) const {
    assert(i < size());
    uint64_t pos = i * m_width;
    const char *ptr = reinterpret_cast<const char *>(m_data.data());
    uint64_t word;
    std::memcpy(&word, ptr + (pos >> 3), sizeof(uint64_t));
    return (word >> (pos & 7)) & m_mask;
  }

  [[nodiscard]] uint64_t size() const { return m_size; }

  [[nodiscard]] uint64_t num_bytes() const {
    return sizeof(m_size) + sizeof(m_width) + sizeof(m_mask) +
           essentials::vec_bytes(m_data);
  }

private:
  uint64_t m_size = 0;
  uint64_t m_width = 0;
  uint64_t m_mask = 0;
  std::vector<uint64_t> m_data;
};

} // namespace bits

#endif
