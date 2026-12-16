#ifndef PTHASH_UTILS_ENCODERS_HPP
#define PTHASH_UTILS_ENCODERS_HPP

/* SPRING2: only the compact pilot encoder is used. */

#include "compact_vector.hpp"
#include <cstdint>

namespace pthash {

struct compact {
  template <typename Iterator> void encode(Iterator begin, const uint64_t n) {
    if (n == 0)
      return;
    m_values.build(begin, n);
  }

  [[nodiscard]] uint64_t access(uint64_t i) const { return m_values.access(i); }

private:
  bits::compact_vector m_values;
};

} // namespace pthash

#endif
