#ifndef PTHASH_UTILS_BUCKETERS_HPP
#define PTHASH_UTILS_BUCKETERS_HPP

/* SPRING2: only range_bucketer is used. */

#include "pthash_util.hpp"
#include <stdexcept>
#include <utility>

namespace pthash {

struct range_bucketer {
  range_bucketer() = default;

  void init(const uint64_t num_buckets) {
    if (num_buckets > (1ULL << 32))
      throw std::runtime_error("too many buckets");
    m_num_buckets = num_buckets;
  }

  [[nodiscard]] uint64_t bucket(const uint64_t hash) const {
    return ((hash >> 32) * m_num_buckets) >> 32;
  }

  [[nodiscard]] uint64_t num_buckets() const { return m_num_buckets; }

  void swap(range_bucketer &other) noexcept {
    std::swap(m_num_buckets, other.m_num_buckets);
  }

private:
  uint64_t m_num_buckets = 0;
};

} // namespace pthash

#endif
