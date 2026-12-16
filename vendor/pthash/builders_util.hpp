#ifndef PTHASH_BUILDERS_UTIL_HPP
#define PTHASH_BUILDERS_UTIL_HPP

/* SPRING2: builder helpers for single_phf (Minimal=false). */

#include "logger.hpp"
#include "pthash_util.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace pthash {

#ifdef PTHASH_ENABLE_LARGE_BUCKET_ID_TYPE
typedef uint64_t bucket_id_type;
#else
typedef uint32_t bucket_id_type;
#endif

typedef uint8_t bucket_size_type;

constexpr bucket_size_type MAX_BUCKET_SIZE =
    (1ULL << 8 * sizeof(bucket_size_type)) - 1;

struct build_timings {
  uint64_t partitioning_microseconds = 0;
  uint64_t mapping_ordering_microseconds = 0;
  uint64_t searching_microseconds = 0;
  uint64_t encoding_microseconds = 0;
};

struct build_configuration {
  double lambda = 4.5;
  double alpha = constants::default_alpha;
  uint64_t avg_partition_size = 0;
  uint64_t num_buckets = constants::invalid_num_buckets;
  uint64_t table_size = constants::invalid_table_size;
  uint64_t seed = constants::invalid_seed;
  uint64_t num_threads = 1;
  uint64_t ram = static_cast<uint64_t>(
      static_cast<double>(constants::available_ram()) * 0.75);
  std::string tmp_dir = constants::default_tmp_dirname;
  bool dense_partitioning = false;
  bool minimal = true;
  bool verbose = true;
};

static inline uint64_t compute_num_buckets(const uint64_t num_keys,
                                           const double avg_bucket_size) {
  assert(avg_bucket_size != 0.0);
  return std::ceil(static_cast<double>(num_keys) / avg_bucket_size);
}

struct seed_runtime_error : public std::runtime_error {
  seed_runtime_error() : std::runtime_error("seed did not work") {}
};

#pragma pack(push, 4)
struct bucket_payload_pair {
  bucket_id_type bucket_id = 0;
  uint64_t payload = 0;

  bucket_payload_pair() = default;
  bucket_payload_pair(bucket_id_type bucket_id, uint64_t payload)
      : bucket_id(bucket_id), payload(payload) {}

  bool operator<(bucket_payload_pair const &other) const {
    return (bucket_id > other.bucket_id) or
           (bucket_id == other.bucket_id and payload < other.payload);
  }
};
#pragma pack(pop)

struct bucket_t {
  void init(uint64_t const *begin, bucket_size_type size) {
    m_begin = begin;
    m_size = size;
  }

  [[nodiscard]] bucket_id_type id() const { return *m_begin; }

  [[nodiscard]] uint64_t const *begin() const { return m_begin + 1; }

  [[nodiscard]] uint64_t const *end() const { return m_begin + 1 + m_size; }

  [[nodiscard]] bucket_size_type size() const { return m_size; }

private:
  uint64_t const *m_begin = nullptr;
  bucket_size_type m_size = 0;
};

template <typename PairsRandomAccessIterator> struct payload_iterator {
  payload_iterator(PairsRandomAccessIterator const &iterator)
      : m_iterator(iterator) {}

  uint64_t operator*() const { return (*m_iterator).payload; }

  void operator++() { ++m_iterator; }

private:
  PairsRandomAccessIterator m_iterator;
};

template <typename Pairs, typename Merger>
void merge_single_block(Pairs const &pairs, Merger &merger, bool verbose) {
  progress_logger logger(pairs.size(), " == merged ", " pairs", verbose);

  uint64_t bucket_size = 1;
  uint64_t num_pairs = pairs.size();
  logger.log();
  for (uint64_t i = 1; i != num_pairs; ++i) {
    if (pairs[i].bucket_id == pairs[i - 1].bucket_id) {
      if (PTHASH_LIKELY(pairs[i].payload != pairs[i - 1].payload)) {
        ++bucket_size;
      } else {
        throw seed_runtime_error();
      }
    } else {
      merger.add(pairs[i - 1].bucket_id, bucket_size,
                 payload_iterator(pairs.begin() + i - bucket_size));
      bucket_size = 1;
    }
    logger.log();
  }

  merger.add(pairs[num_pairs - 1].bucket_id, bucket_size,
             payload_iterator(pairs.end() - bucket_size));
  logger.finalize();
}

template <typename Pairs, typename Merger>
void merge_multiple_blocks(std::vector<Pairs> const &pairs_blocks,
                           Merger &merger, bool verbose) {
  uint64_t num_pairs = std::accumulate(
      pairs_blocks.begin(), pairs_blocks.end(), static_cast<uint64_t>(0),
      [](uint64_t sum, Pairs const &pairs) { return sum + pairs.size(); });
  progress_logger logger(num_pairs, " == merged ", " pairs", verbose);

  std::vector<typename Pairs::const_iterator> iterators;
  std::vector<uint32_t> idx_heap;
  iterators.reserve(pairs_blocks.size());
  idx_heap.reserve(pairs_blocks.size());

  auto stdheap_idx_comparator = [&](uint32_t idxa, uint32_t idxb) {
    return !((*iterators[idxa]) < (*iterators[idxb]));
  };
  auto advance_heap_head = [&]() {
    auto idx = idx_heap[0];
    ++iterators[idx];
    if (PTHASH_LIKELY(iterators[idx] != pairs_blocks[idx].end())) {

      uint64_t pos = 0;
      uint64_t size = idx_heap.size();
      while (2 * pos + 1 < size) {
        uint64_t i = 2 * pos + 1;
        if (i + 1 < size and
            stdheap_idx_comparator(idx_heap[i], idx_heap[i + 1]))
          ++i;
        if (stdheap_idx_comparator(idx_heap[i], idx_heap[pos]))
          break;
        std::swap(idx_heap[pos], idx_heap[i]);
        pos = i;
      }
    } else {
      std::pop_heap(idx_heap.begin(), idx_heap.end(), stdheap_idx_comparator);
      idx_heap.pop_back();
    }
  };

  for (uint64_t i = 0; i != pairs_blocks.size(); ++i) {
    iterators.push_back(pairs_blocks[i].begin());
    idx_heap.push_back(i);
  }
  std::make_heap(idx_heap.begin(), idx_heap.end(), stdheap_idx_comparator);

  bucket_id_type bucket_id;
  std::vector<uint64_t> bucket_payloads;
  bucket_payloads.reserve(MAX_BUCKET_SIZE);

  {
    bucket_payload_pair pair = (*iterators[idx_heap[0]]);
    bucket_id = pair.bucket_id;
    bucket_payloads.push_back(pair.payload);
    advance_heap_head();
    logger.log();
  }

  for (uint64_t i = 0; (PTHASH_LIKELY(idx_heap.size()));
       ++i, advance_heap_head()) {
    bucket_payload_pair pair = (*iterators[idx_heap[0]]);

    if (pair.bucket_id == bucket_id) {
      if (PTHASH_LIKELY(pair.payload != bucket_payloads.back())) {
        bucket_payloads.push_back(pair.payload);
      } else {
        throw seed_runtime_error();
      }
    } else {
      merger.add(bucket_id, bucket_payloads.size(), bucket_payloads.begin());
      bucket_id = pair.bucket_id;
      bucket_payloads.clear();
      bucket_payloads.push_back(pair.payload);
    }
    logger.log();
  }

  merger.add(bucket_id, bucket_payloads.size(), bucket_payloads.begin());
  logger.finalize();
}

template <typename Pairs, typename Merger>
void merge(std::vector<Pairs> const &pairs_blocks, Merger &merger,
           bool verbose) {
  if (pairs_blocks.size() == 1) {
    merge_single_block(pairs_blocks[0], merger, verbose);
  } else {
    merge_multiple_blocks(pairs_blocks, merger, verbose);
  }
}

} // namespace pthash

#endif
