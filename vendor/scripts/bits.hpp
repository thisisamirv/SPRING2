#ifndef SPRING_BITS_HPP
#define SPRING_BITS_HPP

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

/* SPRING2: essentials slimmed to symbols used by pthash builders. */

namespace essentials {

constexpr uint64_t word_bits = sizeof(uint64_t) * 8;

static auto words_for(uint64_t bits) -> uint64_t {
  return (bits + word_bits - 1) / word_bits;
}

} // namespace essentials

/* SPRING2: builder-only bit vector for MPHF search (Minimal=false). */

namespace bits {

struct bit_vector {
  struct builder {
    explicit builder(uint64_t num_bits)
        : m_num_bits(num_bits), m_data(essentials::words_for(num_bits), 0) {}

    void set(uint64_t pos) {
      assert(pos < num_bits());
      const uint64_t word = pos / essentials::word_bits;
      const uint64_t pos_in_word = pos % essentials::word_bits;
      m_data.at(word) |= uint64_t{1} << pos_in_word;
    }

    [[nodiscard]] auto get(uint64_t pos) const -> uint64_t {
      assert(pos < num_bits());
      const uint64_t word = pos / essentials::word_bits;
      const uint64_t pos_in_word = pos % essentials::word_bits;
      return m_data.at(word) >> pos_in_word & uint64_t{1};
    }

    [[nodiscard]] auto num_bits() const -> uint64_t { return m_num_bits; }

  private:
    uint64_t m_num_bits = 0;
    std::vector<uint64_t> m_data;
  };
};

/* SPRING2: compact_vector slimmed to pilot encode/access. */

struct compact_vector {
private:
  struct builder {
    struct geometry {
      uint64_t size;
      uint64_t width;
    };

    struct entry {
      uint64_t index;
      uint64_t value;
    };

    template <typename Iterator>
    builder(Iterator begin, geometry dimensions)
        : m_size(dimensions.size), m_width(dimensions.width),
          m_mask(m_width == essentials::word_bits
                     ? std::numeric_limits<uint64_t>::max()
                     : ((uint64_t{1} << m_width) - 1)),
          m_data(essentials::words_for(m_size * m_width) + 1, 0) {
      if (m_width == 0) {
        throw std::runtime_error("width must be > 0");
      }
      for (uint64_t index = 0; index != m_size; ++index, ++begin) {
        set({index, *begin});
      }
    }

    void build(compact_vector &cv) {
      cv.m_size = m_size;
      cv.m_width = m_width;
      cv.m_mask = m_mask;
      cv.m_data = std::move(m_data);
    }

  private:
    void set(entry item) {
      assert(m_width != 0);
      assert(item.index < m_size);

      const uint64_t pos = item.index * m_width;
      const uint64_t block = pos / essentials::word_bits;
      const uint64_t shift = pos % essentials::word_bits;

      m_data.at(block) &= ~(m_mask << shift);
      m_data.at(block) |= item.value << shift;

      // Only spill into the next word when the field crosses a 64-bit boundary.
      // When shift==0, res_shift would be 64 and >> 64 is undefined.
      if (shift != 0) {
        const uint64_t res_shift = essentials::word_bits - shift;
        if (res_shift < m_width) {
          m_data.at(block + 1) &= ~(m_mask >> res_shift);
          m_data.at(block + 1) |= item.value >> res_shift;
        }
      }
    }

    uint64_t m_size = 0;
    uint64_t m_width = 0;
    uint64_t m_mask = 0;
    std::vector<uint64_t> m_data;
  };

public:
  template <typename Iterator> void build(Iterator begin, uint64_t size) {
    assert(size > 0);
    const uint64_t max = *std::max_element(begin, begin + size);
    const uint64_t width =
        max == 0 ? 1 : static_cast<uint64_t>(std::ceil(std::log2(max + 1)));
    compact_vector::builder builder(begin, {size, width});
    builder.build(*this);
  }

  [[nodiscard]] auto access(uint64_t index) const -> uint64_t {
    assert(index < m_size);
    const uint64_t pos = index * m_width;
    const auto bytes = std::as_bytes(std::span{m_data});
    uint64_t word = 0;
    std::memcpy(&word, bytes.subspan(pos / 8).data(), sizeof(uint64_t));
    return (word >> (pos % 8)) & m_mask;
  }

private:
  uint64_t m_size = 0;
  uint64_t m_width = 0;
  uint64_t m_mask = 0;
  std::vector<uint64_t> m_data;
};

} // namespace bits

#endif
