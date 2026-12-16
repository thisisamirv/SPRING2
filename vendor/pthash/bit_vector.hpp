#ifndef PTHASH_EXTERNAL_BITS_BIT_VECTOR_HPP
#define PTHASH_EXTERNAL_BITS_BIT_VECTOR_HPP

/* SPRING2: builder-only bit vector for MPHF search (Minimal=false). */

#include <cassert>
#include <cstdint>
#include <vector>

#include "essentials.hpp"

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

#endif
