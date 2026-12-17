#ifndef SPRING_PTHASH_HPP
#define SPRING_PTHASH_HPP

// pthash_util.hpp
#include <cassert>
#include <chrono>
#include <cstdint>
#include <random>

#if defined(_WIN32)
#include "pthash_windefs.h"
#else
#include <unistd.h>
#endif

#ifndef __builtin_expect
#define __builtin_expect(x, y) (x)
#endif
#define PTHASH_LIKELY(expr) __builtin_expect((bool)(expr), true)

namespace pthash {

typedef std::chrono::high_resolution_clock clock_type;

namespace constants {

static const char *default_tmp_dirname = ".";

static inline uint64_t available_ram() {
#if defined(_WIN32)
  return static_cast<uint64_t>(sysconf(_SC_PAGESIZE)) *
         static_cast<uint64_t>(sysconf(_SC_PHYS_PAGES));
#else
  return static_cast<uint64_t>(sysconf(_SC_PAGESIZE)) *
         static_cast<uint64_t>(sysconf(_SC_PHYS_PAGES));
#endif
}
static const uint64_t invalid_seed = uint64_t(-1);
static const uint64_t invalid_num_buckets = uint64_t(-1);
static const uint64_t invalid_table_size = uint64_t(-1);
static const double default_alpha = 0.94;

static const uint64_t min_partition_size = 100000;

static const uint64_t log2_table_size_per_partition = 12;
static const uint64_t table_size_per_partition =
    1ULL << log2_table_size_per_partition;

constexpr float a = 0.6;
constexpr float b = 0.3;

} // namespace constants

static inline uint64_t mul_high(const uint64_t x, const uint64_t y) {
  const uint64_t x_low = static_cast<uint32_t>(x);
  const uint64_t x_high = x >> 32U;
  const uint64_t y_low = static_cast<uint32_t>(y);
  const uint64_t y_high = y >> 32U;

  const uint64_t low_low = x_low * y_low;
  const uint64_t low_high = x_low * y_high;
  const uint64_t high_low = x_high * y_low;
  const uint64_t high_high = x_high * y_high;

  const uint64_t cross = (low_low >> 32U) + static_cast<uint32_t>(low_high) +
                         static_cast<uint32_t>(high_low);

  return high_high + (low_high >> 32U) + (high_low >> 32U) + (cross >> 32U);
}

static inline uint64_t remap128(const uint64_t hash, const uint64_t n) {
  uint64_t ret = mul_high(hash, n);
  assert(ret < n);
  return ret;
}

static inline uint64_t random_value() {
  unsigned seed = std::chrono::system_clock::now().time_since_epoch().count();
  std::mt19937_64 rng(seed);
  return rng();
}

template <typename DurationType> double to_microseconds(DurationType const &d) {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::microseconds>(d).count());
}

} // namespace pthash

// bucketers.hpp
/* SPRING2: only range_bucketer is used. */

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

// logger.hpp
#include <cassert>
#include <cstdint>
#include <iostream>
#include <ostream>
#include <string>
#include <utility>

namespace pthash {

struct progress_logger {
  progress_logger(uint64_t total_events, std::string prefix = "",
                  std::string suffix = "", bool enable = true)
      : m_total_events(total_events), m_prefix(std::move(prefix)),
        m_suffix(std::move(suffix)) {
    uint64_t perc_fraction = (total_events >= 100000000) ? 100 : 20;
    m_log_step = (total_events + perc_fraction - 1) / perc_fraction;
    if (enable) {
      m_next_event_to_log = m_log_step;
      update(false);
    }
  }

  void log() {
    if (++m_logged_events >= m_next_event_to_log) {
      update(false);
      m_next_event_to_log += m_log_step;

      if (m_next_event_to_log > m_total_events)
        m_next_event_to_log = m_total_events;
    }
  }

  void finalize() {
    if (m_next_event_to_log != static_cast<uint64_t>(-1)) {
      assert(m_next_event_to_log == m_total_events);
      assert(m_logged_events == m_total_events);
      update(true);
    }
  }

  [[nodiscard]] uint64_t total_events() const { return m_total_events; }

  [[nodiscard]] uint64_t logged_events() const { return m_logged_events; }

private:
  void update(bool final) const {
    uint64_t perc = (100 * m_logged_events / m_total_events);
    std::cout << "\r" << m_prefix << perc << "%" << m_suffix;
    if (final) {
      std::cout << std::endl;
    } else {
      std::cout << std::flush;
    }
  }

  uint64_t m_total_events;
  std::string m_prefix;
  std::string m_suffix;
  uint64_t m_logged_events = 0;
  uint64_t m_log_step = 0;
  uint64_t m_next_event_to_log = static_cast<uint64_t>(-1);
};

} // namespace pthash

// builders_util.hpp
/* SPRING2: builder helpers for single_phf (Minimal=false). */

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

// encoders.hpp
/* SPRING2: only the compact pilot encoder is used. */

#include "bits.hpp"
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

// hasher.hpp
/* SPRING2: only xxhash_64 over uint64_t keys is used. */

#include <cstdint>
#include <stdexcept>

#define XXH_INLINE_ALL
#include "xxhash.h"

namespace pthash {

namespace util {

struct high_collision_probability_runtime_error : public std::runtime_error {
  high_collision_probability_runtime_error()
      : std::runtime_error("Using 64-bit hash codes with more than 2^30 keys "
                           "can be dangerous due to "
                           "collisions: use 128-bit hash codes instead.") {}
};

template <typename Hasher>
static inline void check_hash_collision_probability(uint64_t size) {

  if (sizeof(typename Hasher::hash_type) * 8 == 64 and size > (1ULL << 30)) {
    throw high_collision_probability_runtime_error();
  }
}

} // namespace util

constexpr uint64_t mix(const uint64_t val) { return val * 0x517cc1b727220a95; }

struct hash64 {
  hash64() = default;
  hash64(uint64_t hash) : m_hash(hash) {}

  [[nodiscard]] uint64_t first() const { return m_hash; }

  [[nodiscard]] uint64_t second() const { return m_hash; }

  [[nodiscard]] uint64_t mix() const { return ::pthash::mix(m_hash); }

private:
  uint64_t m_hash = 0;
};

struct xxhash_64 {
  typedef hash64 hash_type;

  static hash64 hash(uint64_t const &val, uint64_t seed) {
    return XXH64(&val, sizeof(val), seed);
  }
};

} // namespace pthash

// mm_file.hpp
#ifndef _WIN32
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#else
#include "pthash_windefs.h"
#endif

#include <cstdint>
#include <stdexcept>
#include <string>

namespace mm {

namespace advice {
static const int normal = POSIX_MADV_NORMAL;
static const int random = POSIX_MADV_RANDOM;
static const int sequential = POSIX_MADV_SEQUENTIAL;
} // namespace advice

template <typename T> struct file {
  file() { init(); }

  ~file() {
    try {
      close();
    } catch (...) {
    }
  }

  file(file const &) = delete;
  file &operator=(file const &) = delete;

  file(file &&other) noexcept
      : m_fd(other.m_fd), m_size(other.m_size), m_data(other.m_data) {
    other.init();
  }

  file &operator=(file &&other) noexcept {
    if (this != &other) {
      try {
        close();
      } catch (...) {
      }
      m_fd = other.m_fd;
      m_size = other.m_size;
      m_data = other.m_data;
      other.init();
    }
    return *this;
  }

  [[nodiscard]] bool is_open() const { return m_fd != -1; }

  void close() {
    if (is_open()) {
      if (munmap(const_cast<void *>(static_cast<void const *>(m_data)),
                 m_size) == -1) {
        throw std::runtime_error("munmap failed when closing file");
      }
      ::close(m_fd);
      init();
    }
  }

  [[nodiscard]] size_t bytes() const { return m_size; }

  [[nodiscard]] size_t size() const { return m_size / sizeof(T); }

  [[nodiscard]] T *data() const { return m_data; }

  struct iterator {
    using iterator_category = std::random_access_iterator_tag;

    iterator(T *addr, size_t offset = 0) : m_ptr(addr + offset) {}

    T operator*() { return *m_ptr; }

    void operator++() { ++m_ptr; }

    iterator operator+(uint64_t jump) {
      iterator copy(m_ptr + jump);
      return copy;
    }

    iterator operator-(uint64_t jump) {
      iterator copy(m_ptr - jump);
      return copy;
    }

    bool operator==(iterator const &rhs) const { return m_ptr == rhs.m_ptr; }

    bool operator!=(iterator const &rhs) const { return !((*this) == rhs); }

  private:
    T *m_ptr;
  };

  iterator begin() const { return iterator(m_data); }

  iterator end() const { return iterator(m_data, size()); }

private:
  int m_fd;
  size_t m_size;
  T *m_data;

protected:
  void set_fd(int fd) { m_fd = fd; }
  [[nodiscard]] int fd() const { return m_fd; }
  void set_size(size_t s) { m_size = s; }
  void set_data(T *d) { m_data = d; }

  void init() {
    m_fd = -1;
    m_size = 0;
    m_data = nullptr;
  }

  void check_fd() {
    if (m_fd == -1)
      throw std::runtime_error("cannot open file");
  }
};

template <typename Pointer> Pointer mmap(int fd, size_t size, int prot) {
  static const size_t offset = 0;
  Pointer p =
      static_cast<Pointer>(::mmap(NULL, size, prot, MAP_SHARED, fd, offset));
  if (p == MAP_FAILED)
    throw std::runtime_error("mmap failed");
  return p;
}

template <typename T> struct file_source : public file<T const> {
  typedef file<T const> base;

  file_source() = default;

  file_source(std::string const &path, int adv = advice::normal) {
    open(path, adv);
  }

  void open(std::string const &path, int adv = advice::normal) {
    int fd;
#ifdef O_CLOEXEC
    fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
#else
    fd = ::open(path.c_str(), O_RDONLY);
#endif
    base::set_fd(fd);
    base::check_fd();
    struct stat fs;
    if (fstat(base::fd(), &fs) == -1) {
      throw std::runtime_error("cannot stat file");
    }
    base::set_size(fs.st_size);
    base::set_data(mmap<T const *>(base::fd(), base::bytes(), PROT_READ));
    if (posix_madvise(
            const_cast<void *>(static_cast<void const *>(base::data())),
            base::bytes(), adv)) {
      throw std::runtime_error("madvise failed");
    }
  }
};

template <typename T> struct file_sink : public file<T> {
  typedef file<T> base;

  file_sink() = default;

  file_sink(std::string const &path) { open(path); }

  file_sink(std::string const &path, size_t n) { open(path, n); }

  void open(std::string const &path) {
    static const mode_t mode = 0600;
    int fd;
#ifdef O_CLOEXEC
    fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC, mode);
#else
    fd = ::open(path.c_str(), O_RDWR, mode);
#endif
    base::set_fd(fd);
    base::check_fd();
    struct stat fs;
    if (fstat(base::fd(), &fs) == -1) {
      throw std::runtime_error("cannot stat file");
    }
    base::set_size(fs.st_size);
    base::set_data(
        mmap<T *>(base::fd(), base::bytes(), PROT_READ | PROT_WRITE));
  }

  void open(std::string const &path, size_t n) {
    static const mode_t mode = 0600;
    int fd;
#ifdef O_CLOEXEC
    fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
#else
    fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, mode);
#endif
    base::set_fd(fd);
    base::check_fd();
    base::set_size(n * sizeof(T));
    ftruncate(base::fd(), base::bytes());
    base::set_data(
        mmap<T *>(base::fd(), base::bytes(), PROT_READ | PROT_WRITE));
  }
};

} // namespace mm

// search_util.hpp
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace pthash {

constexpr uint64_t search_cache_size = 1000;

template <size_t... Indices>
constexpr std::array<uint64_t, sizeof...(Indices)>
create_cache(std::index_sequence<Indices...>) {
  return {mix(Indices)...};
}

constexpr auto hashed_pilots_cache =
    create_cache(std::make_index_sequence<search_cache_size>{});

struct search_logger {
  search_logger(uint64_t num_keys, uint64_t num_buckets)
      : m_num_keys(num_keys), m_num_buckets(num_buckets),
        m_step(m_num_buckets > 20 ? m_num_buckets / 20 : 1) {}

  void init() {
    essentials::logger("search starts");
    m_timer.start();
  }

  void update(uint64_t bucket, uint64_t bucket_size) {
    m_placed_keys += bucket_size;
    if (bucket > 0 and bucket % m_step == 0)
      print(bucket);
  }

  void finalize(uint64_t bucket) {
    m_step = bucket - m_bucket;
    print(bucket);
    essentials::logger("search ends");
    std::cout << " == " << m_num_buckets - bucket << " empty buckets ("
              << ((m_num_buckets - bucket) * 100.0) / m_num_buckets << "%)"
              << std::endl;
  }

  [[nodiscard]] uint64_t num_pilots() const { return m_num_pilots; }
  void set_num_pilots(uint64_t v) { m_num_pilots = v; }

  [[nodiscard]] uint64_t num_large_pilots() const { return m_num_large_pilots; }
  void set_num_large_pilots(uint64_t v) { m_num_large_pilots = v; }

private:
  uint64_t m_num_keys;
  uint64_t m_num_buckets;
  uint64_t m_step;
  uint64_t m_bucket = 0;
  uint64_t m_placed_keys = 0;
  uint64_t m_num_pilots = 0;
  uint64_t m_num_large_pilots = 0;

  essentials::timer<std::chrono::high_resolution_clock,
                    std::chrono::milliseconds>
      m_timer;

  void print(uint64_t bucket) {
    m_timer.stop();
    std::stringbuf buffer;
    std::ostream os(&buffer);
    os << m_step << " buckets done in " << std::fixed << std::setprecision(2)
       << m_timer.elapsed() / 1000 << " seconds ("
       << (m_placed_keys * 100.0) / m_num_keys << "% of keys, "
       << (bucket * 100.0) / m_num_buckets << "% of buckets)";
    essentials::logger(buffer.str());
    m_bucket = bucket;
    m_timer.reset();
    m_timer.start();
  }
};

} // namespace pthash

// search.hpp
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace pthash {

template <typename BucketsIterator, typename PilotsBuffer>
void search_sequential(const uint64_t num_keys, const uint64_t num_buckets,
                       const uint64_t num_non_empty_buckets,
                       build_configuration const &config,
                       BucketsIterator &buckets,
                       bits::bit_vector::builder &taken, PilotsBuffer &pilots) {
  const uint64_t max_bucket_size = (*buckets).size();
  const uint64_t table_size = taken.num_bits();

  std::vector<uint64_t> positions;
  positions.reserve(max_bucket_size);

  search_logger log(num_keys, num_buckets);
  if (config.verbose)
    log.init();

  uint64_t processed_buckets = 0;
  for (; processed_buckets < num_non_empty_buckets;
       ++processed_buckets, ++buckets) {
    auto const &bucket = *buckets;
    assert(bucket.size() > 0);

    for (uint64_t pilot = 0; true; ++pilot) {
      uint64_t hashed_pilot = PTHASH_LIKELY(pilot < search_cache_size)
                                  ? hashed_pilots_cache[pilot]
                                  : mix(pilot);

      positions.clear();

      auto bucket_begin = bucket.begin(), bucket_end = bucket.end();
      for (; bucket_begin != bucket_end; ++bucket_begin) {
        uint64_t hash = *bucket_begin;
        uint64_t p = remap128(mix(hash ^ hashed_pilot), table_size);
        if (taken.get(p))
          break;
        positions.push_back(p);
      }

      if (bucket_begin == bucket_end) {

        boost::range::sort(positions);
        auto it = boost::range::adjacent_find(positions);
        if (it != positions.end())
          continue;

        pilots.emplace_back(bucket.id(), pilot);
        for (auto p : positions) {
          assert(taken.get(p) == false);
          taken.set(p, true);
        }
        if (config.verbose)
          log.update(processed_buckets, bucket.size());
        break;
      }
    }
  }

  if (config.verbose)
    log.finalize(processed_buckets);
}

template <typename BucketsIterator, typename PilotsBuffer>
void search_parallel(const uint64_t num_keys, const uint64_t num_buckets,
                     const uint64_t num_non_empty_buckets,
                     build_configuration const &config,
                     BucketsIterator &buckets, bits::bit_vector::builder &taken,
                     PilotsBuffer &pilots) {
  const uint64_t max_bucket_size = (*buckets).size();
  const uint64_t table_size = taken.num_bits();
  const uint64_t num_threads = config.num_threads;

  search_logger log(num_keys, num_buckets);
  if (config.verbose)
    log.init();

  std::mutex taken_mutex;

  auto taken_get = [&](uint64_t p) {
    std::scoped_lock lock(taken_mutex);
    return taken.get(p);
  };

  std::atomic<uint64_t> next_bucket_idx = 0;
  static_assert(next_bucket_idx.is_always_lock_free);

  auto exe = [&](uint64_t local_bucket_idx, bucket_t bucket) {
    std::vector<uint64_t> positions;
    positions.reserve(max_bucket_size);

    while (true) {
      uint64_t pilot = 0;
      bool pilot_checked = false;

      while (true) {
        uint64_t local_next_bucket_idx = next_bucket_idx;

        for (; true; ++pilot) {
          if (PTHASH_LIKELY(!pilot_checked)) {
            uint64_t hashed_pilot = PTHASH_LIKELY(pilot < search_cache_size)
                                        ? hashed_pilots_cache[pilot]
                                        : mix(pilot);

            positions.clear();

            auto bucket_begin = bucket.begin(), bucket_end = bucket.end();
            for (; bucket_begin != bucket_end; ++bucket_begin) {
              uint64_t hash = *bucket_begin;
              uint64_t p = remap128(mix(hash ^ hashed_pilot), table_size);
              if (taken_get(p))
                break;
              positions.push_back(p);
            }

            if (bucket_begin == bucket_end) {
              boost::range::sort(positions);
              auto it = boost::range::adjacent_find(positions);
              if (it != positions.end())
                continue;

              pilot_checked = true;
              break;
            }
          } else {

            for (auto p : positions) {
              if (taken_get(p)) {
                pilot_checked = false;
                break;
              }
            }

            if (pilot_checked)
              break;
          }
        }

        if (local_next_bucket_idx == local_bucket_idx)
          break;

        while (local_next_bucket_idx == next_bucket_idx)
          ;
      }
      assert(local_bucket_idx == next_bucket_idx);

      pilots.emplace_back(bucket.id(), pilot);
      for (auto p : positions) {
        std::scoped_lock lock(taken_mutex);
        assert(taken.get(p) == false);
        taken.set(p, true);
      }
      if (config.verbose)
        log.update(local_bucket_idx, bucket.size());

      local_bucket_idx = next_bucket_idx + num_threads;

      if (local_bucket_idx >= num_non_empty_buckets) {

        ++next_bucket_idx;
        break;
      }

      bucket = (*buckets);
      ++buckets;

      ++next_bucket_idx;
    }
  };

  std::vector<std::thread> threads;
  threads.reserve(num_threads);
  next_bucket_idx = static_cast<uint64_t>(-1);
  for (uint64_t i = 0; i != num_threads and i < num_non_empty_buckets;
       ++i, ++buckets) {
    bucket_t bucket = *buckets;
    threads.emplace_back(exe, i, bucket);
  }

  next_bucket_idx = 0;
  for (auto &t : threads) {
    if (t.joinable())
      t.join();
  }
  assert(next_bucket_idx == num_non_empty_buckets);

  if (config.verbose)
    log.finalize(next_bucket_idx);
}

template <typename BucketsIterator, typename PilotsBuffer>
void search(const uint64_t num_keys, const uint64_t num_buckets,
            const uint64_t num_non_empty_buckets,
            build_configuration const &config, BucketsIterator &buckets,
            bits::bit_vector::builder &taken, PilotsBuffer &pilots) {
  if (config.num_threads > 1) {
    if (config.num_threads > std::thread::hardware_concurrency()) {
      throw std::invalid_argument(
          "parallel search should use at most " +
          std::to_string(std::thread::hardware_concurrency()) + " threads");
    }
    search_parallel(num_keys, num_buckets, num_non_empty_buckets, config,
                    buckets, taken, pilots);
  } else {
    search_sequential(num_keys, num_buckets, num_non_empty_buckets, config,
                      buckets, taken, pilots);
  }
}

} // namespace pthash

// internal_memory_builder_single_phf.hpp
namespace pthash {

template <typename Hasher, typename Bucketer>
struct internal_memory_builder_single_phf {
  typedef Hasher hasher_type;
  typedef Bucketer bucketer_type;

  internal_memory_builder_single_phf() = default;

  template <typename RandomAccessIterator>
  build_timings build_from_keys(RandomAccessIterator keys,
                                const uint64_t num_keys,
                                build_configuration const &config) {
    if (config.seed == constants::invalid_seed) {
      build_configuration actual_config = config;
      for (auto attempt = 0; attempt < 10; ++attempt) {
        actual_config.seed = random_value();
        try {
          return build_from_hashes(
              hash_generator<RandomAccessIterator>(keys, actual_config.seed),
              num_keys, actual_config);
        } catch (seed_runtime_error const &error) {
          std::cout << "attempt " << attempt + 1 << " failed" << std::endl;
        }
      }
      throw seed_runtime_error();
    }
    return build_from_hashes(
        hash_generator<RandomAccessIterator>(keys, config.seed), num_keys,
        config);
  }

  template <typename RandomAccessIterator>
  build_timings build_from_hashes(RandomAccessIterator hashes,
                                  const uint64_t num_keys,
                                  build_configuration const &config) {
    assert(num_keys > 0);
    util::check_hash_collision_probability<Hasher>(num_keys);

    if (config.alpha == 0 or config.alpha > 1.0) {
      throw std::invalid_argument("load factor must be > 0 and <= 1.0");
    }

    clock_type::time_point start;

    start = clock_type::now();

    build_timings time;

    uint64_t table_size = static_cast<double>(num_keys) / config.alpha;
    if (config.table_size != constants::invalid_table_size)
      table_size = config.table_size;
    assert(table_size >= num_keys);

    const uint64_t num_buckets =
        (config.num_buckets == constants::invalid_num_buckets)
            ? compute_num_buckets(num_keys, config.lambda)
            : config.num_buckets;

    m_seed = config.seed;
    m_num_keys = num_keys;
    m_table_size = table_size;
    m_num_buckets = num_buckets;
    m_bucketer.init(m_num_buckets);

    if (config.verbose) {
      std::cout << "lambda (avg. bucket size) = " << config.lambda << std::endl;
      std::cout << "alpha (load factor) = " << config.alpha << std::endl;
      std::cout << "num_keys = " << num_keys << std::endl;
      std::cout << "table_size = " << table_size << std::endl;
      std::cout << "num_buckets = " << num_buckets << std::endl;
    }

    buckets_t buckets;
    {
      auto step_start = clock_type::now();
      std::vector<pairs_t> pairs_blocks;
      map(hashes, num_keys, pairs_blocks, config);
      auto elapsed = to_microseconds(clock_type::now() - step_start);
      if (config.verbose) {
        std::cout << " == map+sort took: " << elapsed / 1'000'000 << " seconds"
                  << std::endl;
      }
      step_start = clock_type::now();
      merge(pairs_blocks, buckets, config.verbose);
      elapsed = to_microseconds(clock_type::now() - step_start);
      if (config.verbose) {
        std::cout << " == merge+check took: " << elapsed / 1'000'000
                  << " seconds" << std::endl;
      }
    }

    auto buckets_iterator = buckets.begin();
    time.mapping_ordering_microseconds =
        to_microseconds(clock_type::now() - start);
    if (config.verbose) {
      std::cout << " == mapping+ordering took "
                << time.mapping_ordering_microseconds / 1'000'000 << " seconds "
                << std::endl;
      buckets.print_bucket_size_distribution();
    }

    start = clock_type::now();
    {
      m_pilots.resize(num_buckets);
      boost::range::fill(m_pilots, 0);
      bits::bit_vector::builder taken_bvb(m_table_size);
      uint64_t num_non_empty_buckets = buckets.num_buckets();
      pilots_wrapper_t pilots_wrapper(m_pilots);
      search(m_num_keys, m_num_buckets, num_non_empty_buckets, config,
             buckets_iterator, taken_bvb, pilots_wrapper);
    }
    time.searching_microseconds = to_microseconds(clock_type::now() - start);
    if (config.verbose) {
      std::cout << " == search took " << time.searching_microseconds / 1'000'000
                << " seconds" << std::endl;
    }

    return time;
  }

  void set_seed(const uint64_t seed) { m_seed = seed; }

  [[nodiscard]] uint64_t seed() const { return m_seed; }

  [[nodiscard]] uint64_t num_keys() const { return m_num_keys; }

  [[nodiscard]] uint64_t table_size() const { return m_table_size; }

  [[nodiscard]] uint64_t num_partitions() const { return 0; }

  [[nodiscard]] uint64_t avg_partition_size() const { return 0; }

  [[nodiscard]] Bucketer bucketer() const { return m_bucketer; }

  [[nodiscard]] std::vector<uint64_t> const &pilots() const { return m_pilots; }

private:
  uint64_t m_seed = constants::invalid_seed;
  uint64_t m_num_keys = 0;
  uint64_t m_num_buckets = 0;
  uint64_t m_table_size = 0;

  Bucketer m_bucketer;

  std::vector<uint64_t> m_pilots;

  template <typename RandomAccessIterator> struct hash_generator {
    hash_generator(RandomAccessIterator keys, uint64_t seed)
        : m_iterator(keys), m_seed(seed) {}

    auto operator*() { return hasher_type::hash(*m_iterator, m_seed); }

    void operator++() { ++m_iterator; }

    hash_generator operator+(uint64_t offset) const {
      return hash_generator(m_iterator + offset, m_seed);
    }

  private:
    RandomAccessIterator m_iterator;
    uint64_t m_seed;
  };

  typedef std::vector<bucket_payload_pair> pairs_t;

  struct buckets_iterator_t {
    buckets_iterator_t(std::vector<std::vector<uint64_t>> const &buffers)
        : m_buffers_it(buffers.end() - 1), m_bucket_size(buffers.size()) {
      m_bucket.init(m_buffers_it->data(), m_bucket_size);
      skip_empty_buckets();
    }

    void operator++() {
      uint64_t const *begin = m_bucket.begin() + m_bucket_size;
      uint64_t const *end = m_buffers_it->data() + m_buffers_it->size();
      m_bucket.init(begin, m_bucket_size);
      if ((m_bucket.begin() - 1) == end and m_bucket_size != 0) {
        --m_bucket_size;
        if (m_bucket_size != 0)
          --m_buffers_it; // avoid decrementing iterator past begin()
        skip_empty_buckets();
      }
    }

    bucket_t operator*() const { return m_bucket; }

  private:
    std::vector<std::vector<uint64_t>>::const_iterator m_buffers_it;
    bucket_size_type m_bucket_size;
    bucket_t m_bucket;

    void skip_empty_buckets() {
      while (m_bucket_size != 0 and m_buffers_it->empty()) {
        --m_bucket_size;
        if (m_bucket_size == 0)
          break; // avoid decrementing iterator past begin()
        --m_buffers_it;
      }
      if (m_bucket_size != 0)
        m_bucket.init(m_buffers_it->data(), m_bucket_size);
    }
  };

  struct buckets_t {
    buckets_t() : m_buffers(MAX_BUCKET_SIZE) {}

    template <typename HashIterator>
    void add(bucket_id_type bucket_id, uint64_t bucket_size,
             HashIterator hashes) {
      assert(bucket_size > 0);
      uint64_t i = bucket_size - 1;
      assert(i < MAX_BUCKET_SIZE);
      m_buffers[i].push_back(bucket_id);
      for (uint64_t k = 0; k != bucket_size; ++k, ++hashes)
        m_buffers[i].push_back(*hashes);
      ++m_num_buckets;
    }

    [[nodiscard]] uint64_t num_buckets() const { return m_num_buckets; }

    buckets_iterator_t begin() const { return buckets_iterator_t(m_buffers); }

    void print_bucket_size_distribution() {
      uint64_t max_bucket_size = (*(begin())).size();
      std::cout << " == max bucket size = " << max_bucket_size << std::endl;
      for (int64_t i = max_bucket_size - 1; i >= 0; --i) {
        uint64_t t = i + 1;
        uint64_t num_buckets_of_size_t = m_buffers[i].size() / (t + 1);
        std::cout << " == num_buckets of size " << t << " = "
                  << num_buckets_of_size_t << std::endl;
      }
    }

  private:
    std::vector<std::vector<uint64_t>> m_buffers;
    uint64_t m_num_buckets = 0;
  };

  struct pilots_wrapper_t {
    pilots_wrapper_t(std::vector<uint64_t> &pilots) : m_pilots(&pilots) {}

    void emplace_back(bucket_id_type bucket_id, uint64_t pilot) {
      (*m_pilots)[bucket_id] = pilot;
    }

  private:
    std::vector<uint64_t> *m_pilots;
  };

  template <typename RandomAccessIterator>
  void map_sequential(RandomAccessIterator hashes, uint64_t num_keys,
                      std::vector<pairs_t> &pairs_blocks) const {
    pairs_t pairs(num_keys);
    RandomAccessIterator begin = hashes;
    for (uint64_t i = 0; i != num_keys; ++i, ++begin) {
      auto hash = *begin;
      auto bucket_id = m_bucketer.bucket(hash.first());
      pairs[i] = {static_cast<bucket_id_type>(bucket_id), hash.second()};
    }
    boost::range::sort(pairs);
    pairs_blocks.resize(1);
    pairs_blocks.front().swap(pairs);
  }

  template <typename RandomAccessIterator>
  void map_parallel(RandomAccessIterator hashes, uint64_t num_keys,
                    std::vector<pairs_t> &pairs_blocks,
                    build_configuration const &config) const {
    pairs_blocks.resize(config.num_threads);
    uint64_t num_keys_per_thread = num_keys / config.num_threads;

    auto exe = [&](uint64_t tid) {
      auto &local_pairs = pairs_blocks[tid];
      RandomAccessIterator begin = hashes + tid * num_keys_per_thread;
      uint64_t local_num_keys = (tid != config.num_threads - 1)
                                    ? num_keys_per_thread
                                    : (num_keys - tid * num_keys_per_thread);
      local_pairs.resize(local_num_keys);
      for (uint64_t local_i = 0; local_i != local_num_keys;
           ++local_i, ++begin) {
        auto hash = *begin;
        auto bucket_id = m_bucketer.bucket(hash.first());
        local_pairs[local_i] = {static_cast<bucket_id_type>(bucket_id),
                                hash.second()};
      }
      boost::range::sort(local_pairs);
    };

    std::vector<std::thread> threads(config.num_threads);
    for (uint64_t i = 0; i != config.num_threads; ++i)
      threads[i] = std::thread(exe, i);
    for (auto &t : threads) {
      if (t.joinable())
        t.join();
    }
  }

  template <typename RandomAccessIterator>
  void map(RandomAccessIterator hashes, uint64_t num_keys,
           std::vector<pairs_t> &pairs_blocks,
           build_configuration const &config) const {
    if (config.num_threads > 1 and num_keys >= config.num_threads) {
      map_parallel(hashes, num_keys, pairs_blocks, config);
    } else {
      map_sequential(hashes, num_keys, pairs_blocks);
    }
  }
};

} // namespace pthash

// external_memory_builder_single_phf.hpp
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace pthash {

template <typename Hasher, typename Bucketer>
struct external_memory_builder_single_phf {
  typedef Hasher hasher_type;
  typedef Bucketer bucketer_type;

  external_memory_builder_single_phf() = default;

  external_memory_builder_single_phf(
      external_memory_builder_single_phf const &) = delete;

  external_memory_builder_single_phf &
  operator=(external_memory_builder_single_phf const &) = delete;

  external_memory_builder_single_phf(
      external_memory_builder_single_phf &&) noexcept = default;
  external_memory_builder_single_phf &
  operator=(external_memory_builder_single_phf &&) noexcept = default;

  ~external_memory_builder_single_phf() {
    if (m_pilots_filename != "")
      std::remove(m_pilots_filename.c_str());
    m_pilots_filename = "";
  }

  template <typename Iterator>
  build_timings build_from_keys(Iterator keys, const uint64_t num_keys,
                                build_configuration const &config) {
    assert(num_keys > 0);
    util::check_hash_collision_probability<Hasher>(num_keys);

    if (config.alpha == 0 or config.alpha > 1.0) {
      throw std::invalid_argument("load factor must be > 0 and <= 1.0");
    }

    build_timings time;
    uint64_t table_size = static_cast<double>(num_keys) / config.alpha;
    const uint64_t num_buckets =
        (config.num_buckets == constants::invalid_num_buckets)
            ? compute_num_buckets(num_keys, config.lambda)
            : config.num_buckets;

#ifndef PTHASH_ENABLE_LARGE_BUCKET_ID_TYPE
    if (num_buckets >= (1ULL << (sizeof(bucket_id_type) * 8))) {
      throw std::runtime_error(
          "using too many buckets: recompile the library with 'cmake .. "
          "-D PTHASH_ENABLE_LARGE_BUCKET_ID_TYPE=On' to change bucket_id_type "
          "to uint64_t or "
          "use a smaller lambda");
    }
#endif

    m_num_keys = num_keys;
    m_table_size = table_size;
    m_num_buckets = num_buckets;
    m_seed =
        config.seed == constants::invalid_seed ? random_value() : config.seed;
    m_bucketer.init(num_buckets);

    uint64_t ram = config.ram;
    uint64_t bitmap_taken_bytes = 8 * ((table_size + 63) / 64);
    uint64_t hashed_pilots_cache_bytes = search_cache_size * sizeof(uint64_t);
    if (bitmap_taken_bytes + hashed_pilots_cache_bytes >= ram) {
      std::stringstream ss;
      ss << "not enough RAM available, the bitmap alone takes "
         << static_cast<double>(bitmap_taken_bytes) / 1'000'000'000
         << " GB of space.";
      throw std::runtime_error(ss.str());
    }

    if (config.verbose) {
      constexpr uint64_t GB = 1'000'000'000;
      uint64_t peak =
          num_keys * (sizeof(bucket_payload_pair) + sizeof(uint64_t)) +
          (num_keys + num_buckets) * sizeof(uint64_t);
      std::cout << "lambda (avg. bucket size) = " << config.lambda << std::endl;
      std::cout << "alpha = " << config.alpha << std::endl;
      std::cout << "num_keys = " << num_keys << std::endl;
      std::cout << "table_size = " << table_size << std::endl;
      std::cout << "num_buckets = " << num_buckets << std::endl;
      std::cout << "using " << static_cast<double>(ram) / GB << " GB of RAM"
                << " (" << static_cast<double>(bitmap_taken_bytes) / GB
                << " GB occupied by the bitmap)" << std::endl;
      std::cout << "using a peak of " << static_cast<double>(peak) / GB
                << " GB of disk space" << std::endl;
    }

    uint64_t run_identifier = clock_type::now().time_since_epoch().count();
    temporary_files_manager tfm(config.tmp_dir, run_identifier);

    uint64_t num_non_empty_buckets = 0;

    try {
      auto start = clock_type::now();
      {
        auto step_start = clock_type::now();
        std::vector<pairs_t> pairs_blocks;
        map(keys, num_keys, pairs_blocks, tfm, config);
        auto step_stop = clock_type::now();
        if (config.verbose) {
          std::cout << " == map+sort " << tfm.get_num_pairs_files()
                    << " files(s) took: "
                    << to_microseconds(step_stop - step_start) / 1'000'000
                    << " seconds" << std::endl;
        }
        step_start = clock_type::now();
        buckets_t buckets = tfm.buckets(config);
        merge(pairs_blocks, buckets, config.verbose);
        buckets.flush();
        for (auto &pairs_block : pairs_blocks)
          pairs_block.close();
        num_non_empty_buckets = buckets.num_buckets();
        tfm.remove_all_pairs_files();
        step_stop = clock_type::now();
        if (config.verbose) {
          std::cout << " == merge+check took: "
                    << to_microseconds(step_stop - step_start) / 1'000'000
                    << " seconds" << std::endl;
          std::cout << " == max bucket size = " << int(tfm.max_bucket_size())
                    << std::endl;
        }
      }
      auto stop = clock_type::now();
      time.mapping_ordering_microseconds = to_microseconds(stop - start);
      if (config.verbose) {
        std::cout << " == map+ordering took "
                  << time.mapping_ordering_microseconds << " seconds"
                  << std::endl;
      }
    } catch (...) {
      tfm.remove_all_pairs_files();
      tfm.remove_all_merge_files();
      throw;
    }

    try {
      auto start = clock_type::now();
      bits::bit_vector::builder taken_bvb(m_table_size);

      {
        auto buckets_iterator = tfm.buckets_iterator();

        uint64_t ram_for_pilots =
            ram - bitmap_taken_bytes - hashed_pilots_cache_bytes;
        auto pilots = tfm.get_multifile_pairs_writer(num_non_empty_buckets,
                                                     ram_for_pilots, 1, 0);

        search(m_num_keys, m_num_buckets, num_non_empty_buckets, config,
               buckets_iterator, taken_bvb, pilots);

        pilots.flush();
        buckets_iterator.close();

        pilots_merger_t pilots_merger(tfm.get_pilots_filename(), ram);
        merge(tfm.pairs_blocks(), pilots_merger, false);
        pilots_merger.finalize_and_close(m_num_buckets);

        if (m_pilots_filename != "")
          std::remove(m_pilots_filename.c_str());
        m_pilots_filename = tfm.get_pilots_filename();

        tfm.remove_all_pairs_files();
        tfm.remove_all_merge_files();
      }

      auto stop = clock_type::now();
      time.searching_microseconds = to_microseconds(stop - start);
      if (config.verbose) {
        std::cout << " == search took " << time.searching_microseconds
                  << " seconds" << std::endl;
      }
    } catch (...) {
      tfm.remove_all_pairs_files();
      tfm.remove_all_merge_files();
      throw;
    }

    return time;
  }

  [[nodiscard]] uint64_t seed() const { return m_seed; }

  [[nodiscard]] uint64_t num_keys() const { return m_num_keys; }

  [[nodiscard]] uint64_t table_size() const { return m_table_size; }

  [[nodiscard]] uint64_t num_partitions() const { return 0; }

  [[nodiscard]] uint64_t avg_partition_size() const { return 0; }

  [[nodiscard]] Bucketer bucketer() const { return m_bucketer; }

  [[nodiscard]] mm::file_source<uint64_t> pilots() const {
    return mm::file_source<uint64_t>(m_pilots_filename);
  }

private:
  uint64_t m_seed = 0;
  uint64_t m_num_keys = 0;
  uint64_t m_table_size = 0;
  uint64_t m_num_buckets = 0;

  Bucketer m_bucketer;

  std::string m_pilots_filename;

  template <typename T> struct buffer_t {
    buffer_t(uint64_t ram) : m_buffer_capacity(ram / sizeof(T)) {
      m_buffer.reserve(m_buffer_capacity);
      assert(m_buffer_capacity > 0);
    }

    template <class... _Args> void emplace_back(_Args &&...__args) {
      m_buffer.emplace_back(std::forward<_Args>(__args)...);
      if (--m_buffer_capacity == 0)
        flush();
    }

    void flush() {
      if (!m_buffer.empty()) {
        uint64_t buffer_size = m_buffer.size();
        flush_impl(m_buffer);
        m_buffer_capacity += buffer_size;
        m_buffer.clear();
      }
    }

  protected:
    virtual void flush_impl(std::vector<T> &buffer) = 0;

  private:
    uint64_t m_buffer_capacity;
    std::vector<T> m_buffer;
  };

  template <typename T> struct buffered_file_t : buffer_t<T> {
    buffered_file_t(std::string const &filename, uint64_t ram)
        : buffer_t<T>(ram) {
      m_out.open(filename, std::ofstream::out | std::ofstream::binary);
      if (!m_out.is_open())
        throw std::runtime_error("cannot open binary file in write mode");
    }

    void close() {
      buffer_t<T>::flush();
      m_out.close();
    }

  protected:
    void flush_impl(std::vector<T> &buffer) {
      m_out.write(reinterpret_cast<char const *>(buffer.data()),
                  buffer.size() * sizeof(T));
    }

  private:
    std::ofstream m_out;
  };

  template <typename T> struct memory_view {
    typedef T *iterator;
    typedef const T *const_iterator;

    memory_view() = default;
    memory_view(T *begin, uint64_t size)
        : m_begin(begin), m_end(begin + size) {}

    [[nodiscard]] T *begin() const { return m_begin; }
    [[nodiscard]] T *end() const { return m_end; }
    [[nodiscard]] T &operator[](uint64_t pos) const { return *(m_begin + pos); }
    [[nodiscard]] uint64_t size() const {
      return std::distance(m_begin, m_end);
    }

  protected:
    void set_begin_end(T *begin, T *end) {
      m_begin = begin;
      m_end = end;
    }
    T *begin_ptr() const { return m_begin; }
    T *end_ptr() const { return m_end; }

  private:
    T *m_begin = nullptr;
    T *m_end = nullptr;
  };

  template <typename T> struct reader_t : memory_view<const T> {
    void open(std::string const &filename) {
      if (m_is.is_open())
        m_is.close();
      m_is.open(filename, mm::advice::sequential);
      if (!m_is.is_open())
        throw std::runtime_error("cannot open temporary file (read)");
      memory_view<const T>::set_begin_end(m_is.data(),
                                          m_is.data() + m_is.size());
    }

    void close() { m_is.close(); }

  private:
    mm::file_source<T> m_is;
  };

  typedef reader_t<bucket_payload_pair> pairs_t;

  struct pairs_merger_t {
    pairs_merger_t(std::string const &filename, uint64_t ram)
        : m_buffer(filename, ram) {}

    template <typename HashIterator>
    void add(bucket_id_type bucket_id, bucket_size_type bucket_size,
             HashIterator hashes) {
      for (uint64_t k = 0; k != bucket_size; ++k, ++hashes) {
        m_buffer.emplace_back(bucket_id, *hashes);
      }
    }

    void close() { m_buffer.close(); }

  private:
    buffered_file_t<bucket_payload_pair> m_buffer;
  };

  struct buckets_t {
    buckets_t(std::vector<std::string> const &filenames, uint64_t ram,
              std::vector<bool> &used_bucket_sizes)
        : m_filenames(filenames), m_buffers(filenames.size()),
          m_buffer_capacity(ram / (sizeof(uint64_t) * 2)),
          m_ram(ram / (sizeof(uint64_t) * 2)),
          m_used_bucket_sizes(&used_bucket_sizes), m_outs(filenames.size()) {
      assert(m_filenames.size() == m_used_bucket_sizes->size());
      m_non_empty_buckets.reserve(filenames.size());
      for (uint64_t i = 0; i != filenames.size(); ++i) {
        if ((*m_used_bucket_sizes)[i]) {
          throw std::runtime_error("One of the output files is already open");
        }
      }
    }

    template <typename HashIterator>
    void add(bucket_id_type bucket_id, bucket_size_type bucket_size,
             HashIterator hashes) {
      assert(bucket_size > 0 and bucket_size <= MAX_BUCKET_SIZE);
      ensure_capacity(bucket_size);
      uint64_t i = bucket_size - 1;
      if (m_buffers[i].empty())
        m_non_empty_buckets.push_back(bucket_size - 1);
      m_buffers[i].push_back(bucket_id);
      for (uint64_t k = 0; k != bucket_size; ++k, ++hashes)
        m_buffers[i].push_back(*hashes);
      m_buffer_capacity -= bucket_size + 1;
      ++m_num_buckets;
    }

    [[nodiscard]] uint64_t num_buckets() const { return m_num_buckets; }

    void flush() {
      for (uint64_t i = 0; i != m_buffers.size(); ++i)
        flush_i(i);
      m_non_empty_buckets.clear();
    }

  private:
    void ensure_capacity(uint64_t bucket_size) {
      if (bucket_size + 1 > m_buffer_capacity) {
        boost::range::sort(m_non_empty_buckets, [&](uint64_t i, uint64_t j) {
          return m_buffers[i].size() < m_buffers[j].size();
        });

        uint64_t target =
            std::max((uint64_t)std::ceil(0.999 * m_ram), bucket_size + 1);
        while (m_buffer_capacity < target) {
          flush_i(m_non_empty_buckets.back());
          m_non_empty_buckets.pop_back();
        }
      }
    }

    void flush_i(uint64_t i) {
      if (m_buffers[i].size() == 0)
        return;
      if (!(*m_used_bucket_sizes)[i]) {
        m_outs[i].open(m_filenames[i].c_str(),
                       std::ofstream::out | std::ofstream::binary);
        if (!m_outs[i].is_open()) {
          throw std::runtime_error("cannot open temporary file (write)");
        }
        (*m_used_bucket_sizes)[i] = true;
      }
      m_outs[i].write(reinterpret_cast<char const *>(m_buffers[i].data()),
                      m_buffers[i].size() * sizeof(uint64_t));
      m_buffer_capacity += m_buffers[i].size();
      std::vector<uint64_t>().swap(m_buffers[i]);
    }

    std::vector<std::string> m_filenames;
    std::vector<std::vector<uint64_t>> m_buffers;
    uint64_t m_buffer_capacity = 0;
    uint64_t m_ram;
    std::vector<uint64_t> m_non_empty_buckets;
    std::vector<bool> *m_used_bucket_sizes;
    std::vector<std::ofstream> m_outs;
    uint64_t m_num_buckets = 0;
  };

  struct buckets_iterator_t {
    buckets_iterator_t(
        std::vector<std::pair<bucket_size_type, std::string>> const
            &sizes_filenames)
        : m_sizes(sizes_filenames.size()), m_sources(sizes_filenames.size()),
          m_pos(sizes_filenames.size()) {
      for (uint64_t i = 0, i_end = m_pos; i < i_end; ++i) {
        m_sizes[i] = sizes_filenames[i].first;
        m_sources[i].open(sizes_filenames[i].second, mm::advice::sequential);
        assert(i == 0 or m_sizes[i - 1] < m_sizes[i]);
      }
      read_next_file();
    }

    void close() {
      for (auto &is : m_sources)
        is.close();
    }

    bucket_t operator*() {
      bucket_t bucket;
      bucket.init(m_it, m_bucket_size);
      return bucket;
    }

    void operator++() {
      m_it += m_bucket_size + 1;
      if (m_it >= m_end)
        read_next_file();
    }

  private:
    void read_next_file() {
      if (m_pos == 0) {
        m_it = m_end;
        return;
      }
      --m_pos;
      m_bucket_size = m_sizes[m_pos];
      m_it = m_sources[m_pos].data();
      m_end = m_it + m_sources[m_pos].size();
    }

    uint64_t m_pos;
    std::vector<bucket_size_type> m_sizes;
    std::vector<mm::file_source<uint64_t>> m_sources;
    bucket_size_type m_bucket_size;
    uint64_t const *m_it;
    uint64_t const *m_end;
  };

  struct pilots_merger_t {
    pilots_merger_t(std::string const &filename, uint64_t ram)
        : m_buffer(filename, ram) {}

    template <typename HashIterator>
    void add(bucket_id_type bucket_id, bucket_size_type bucket_size,
             HashIterator hashes) {
      assert(bucket_size == 1);
      (void)bucket_size;
      emplace_back_and_fill(bucket_id, *hashes);
    }

    void finalize_and_close(uint64_t num_buckets) {
      if (m_next_bucket_id < num_buckets)
        emplace_back_and_fill(num_buckets - 1, 0);
      m_buffer.close();
    }

  private:
    void emplace_back_and_fill(bucket_id_type bucket_id, uint64_t pilot) {
      assert(m_next_bucket_id <= bucket_id);
      while (m_next_bucket_id++ < bucket_id)
        m_buffer.emplace_back(0);
      m_buffer.emplace_back(pilot);
    }

    buffered_file_t<uint64_t> m_buffer;
    uint64_t m_next_bucket_id = 0;
  };

  struct multifile_pairs_writer : buffer_t<bucket_payload_pair> {
    multifile_pairs_writer(std::vector<std::string> const &filenames,
                           uint64_t &num_pairs_files, uint64_t num_pairs,
                           uint64_t ram, uint64_t num_threads_sort = 1,
                           uint64_t ram_parallel_merge = 0)
        : buffer_t<bucket_payload_pair>(get_balanced_ram(num_pairs, ram)),
          m_filenames(filenames), m_num_pairs_files(&num_pairs_files),
          m_num_threads_sort(num_threads_sort),
          m_ram_parallel_merge(ram_parallel_merge) {
      assert(num_threads_sort > 1 or ram_parallel_merge == 0);
    }

  protected:
    void flush_impl(std::vector<bucket_payload_pair> &buffer) {
      const uint64_t size = buffer.size();

      if (m_num_threads_sort > 1) {
        std::vector<memory_view<bucket_payload_pair>> blocks;
        uint64_t num_keys_per_thread =
            (size + m_num_threads_sort - 1) / m_num_threads_sort;
        for (uint64_t i = 0; i != m_num_threads_sort; ++i) {
          auto *begin = buffer.data() + i * num_keys_per_thread;
          auto *end =
              buffer.data() + std::min((i + 1) * num_keys_per_thread, size);
          uint64_t block_size = std::distance(begin, end);
          blocks.emplace_back(begin, block_size);
        }

        auto exe = [&](uint64_t tid) {
          assert(tid < blocks.size());
          boost::range::sort(blocks[tid]);
        };

        std::vector<std::thread> threads(m_num_threads_sort);
        for (uint64_t i = 0; i != m_num_threads_sort; ++i) {
          threads[i] = std::thread(exe, i);
        }
        for (uint64_t i = 0; i != m_num_threads_sort; ++i) {
          if (threads[i].joinable())
            threads[i].join();
        }
        pairs_merger_t pairs_merger(m_filenames[*m_num_pairs_files],
                                    m_ram_parallel_merge);
        ++(*m_num_pairs_files);
        merge(blocks, pairs_merger, false);
        pairs_merger.close();
      } else {
        std::ofstream out(m_filenames[*m_num_pairs_files],
                          std::ofstream::out | std::ofstream::binary);
        if (!out.is_open())
          throw std::runtime_error("cannot open temporary file (write)");
        ++(*m_num_pairs_files);
        boost::range::sort(buffer);
        out.write(reinterpret_cast<char const *>(buffer.data()),
                  size * sizeof(bucket_payload_pair));
        out.close();
      }
    }

  private:
    std::vector<std::string> m_filenames;
    uint64_t *m_num_pairs_files;
    uint64_t m_num_threads_sort;
    uint64_t m_ram_parallel_merge;

    static uint64_t get_balanced_ram(uint64_t num_pairs, uint64_t ram) {
      uint64_t num_pairs_per_file = ram / sizeof(bucket_payload_pair);
      uint64_t num_temporary_files =
          (num_pairs + num_pairs_per_file - 1) / num_pairs_per_file;
      uint64_t balanced_num_pairs_per_temporary_file =
          (num_pairs + num_temporary_files - 1) / num_temporary_files;
      uint64_t balanced_ram =
          balanced_num_pairs_per_temporary_file * sizeof(bucket_payload_pair);
      assert(balanced_ram <= ram);

      return balanced_ram;
    }
  };

  struct temporary_files_manager {
    temporary_files_manager(std::string dir_name, uint64_t run_identifier)
        : m_dir_name(std::move(dir_name)), m_run_identifier(run_identifier),
          m_used_bucket_sizes(MAX_BUCKET_SIZE) {
      boost::range::fill(m_used_bucket_sizes, false);
    }

    multifile_pairs_writer
    get_multifile_pairs_writer(uint64_t num_pairs, uint64_t ram,
                               uint64_t num_threads_sort = 1,
                               uint64_t ram_parallel_merge = 0) {
      uint64_t num_pairs_per_file = ram / sizeof(bucket_payload_pair);
      uint64_t num_temporary_files =
          (num_pairs + num_pairs_per_file - 1) / num_pairs_per_file;
      std::vector<std::string> filenames;
      filenames.reserve(num_temporary_files);
      for (uint64_t i = 0; i < num_temporary_files; ++i) {
        filenames.emplace_back(get_pairs_filename(m_num_pairs_files + i));
      }
      return multifile_pairs_writer(filenames, m_num_pairs_files, num_pairs,
                                    ram, num_threads_sort, ram_parallel_merge);
    }

    [[nodiscard]] uint64_t get_num_pairs_files() const {
      return m_num_pairs_files;
    }

    void remove_all_pairs_files() {
      while (m_num_pairs_files > 0) {
        std::remove(get_pairs_filename(--m_num_pairs_files).c_str());
      }
    }

    void remove_all_merge_files() {
      for (uint64_t i = 0; i != MAX_BUCKET_SIZE; ++i) {
        if (m_used_bucket_sizes[i]) {
          std::remove(get_buckets_filename(i + 1).c_str());
          m_used_bucket_sizes[i] = false;
        }
      }
    }

    [[nodiscard]] std::vector<pairs_t> pairs_blocks() const {
      std::vector<pairs_t> result(m_num_pairs_files);
      for (uint64_t i = 0; i != m_num_pairs_files; ++i)
        result[i].open(get_pairs_filename(i));
      return result;
    };

    [[nodiscard]] buckets_t buckets(build_configuration const &config) {
      std::vector<std::string> filenames;
      filenames.reserve(MAX_BUCKET_SIZE);
      for (uint64_t bucket_size = 1; bucket_size <= MAX_BUCKET_SIZE;
           ++bucket_size) {
        filenames.emplace_back(get_buckets_filename(bucket_size));
      }
      return buckets_t(filenames, config.ram, m_used_bucket_sizes);
    }

    [[nodiscard]] buckets_iterator_t buckets_iterator() {
      std::vector<std::pair<bucket_size_type, std::string>> sizes_filenames;
      for (uint64_t i = 0; i != MAX_BUCKET_SIZE; ++i) {
        if (m_used_bucket_sizes[i]) {
          uint64_t bucket_size = i + 1;
          sizes_filenames.emplace_back(
              static_cast<bucket_size_type>(bucket_size),
              get_buckets_filename(bucket_size));
        }
      }
      assert(sizes_filenames.size() > 0);
      return buckets_iterator_t(sizes_filenames);
    }

    [[nodiscard]] bucket_size_type max_bucket_size() {
      bucket_size_type bucket_size = 0;
      for (uint64_t i = 0, i_end = m_used_bucket_sizes.size(); i < i_end; ++i) {
        if (m_used_bucket_sizes[i])
          bucket_size = i;
      }
      return bucket_size + 1;
    }

    [[nodiscard]] std::string get_pilots_filename() const {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.tmp.run" << m_run_identifier
               << ".pilots"
               << ".bin";
      return filename.str();
    }

  private:
    [[nodiscard]] std::string get_pairs_filename(uint32_t file_id) const {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.tmp.run" << m_run_identifier
               << ".pairs" << file_id << ".bin";
      return filename.str();
    }

    [[nodiscard]] std::string
    get_buckets_filename(bucket_size_type bucket_size) const {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.tmp.run" << m_run_identifier << ".size"
               << static_cast<uint32_t>(bucket_size) << ".bin";
      return filename.str();
    }

    std::string m_dir_name;
    uint64_t m_run_identifier;
    uint64_t m_num_pairs_files = 0;
    std::vector<bool> m_used_bucket_sizes;
  };

  template <typename Iterator>
  void map(Iterator keys, uint64_t num_keys, std::vector<pairs_t> &pairs_blocks,
           temporary_files_manager &tfm, build_configuration const &config) {
    progress_logger logger(num_keys, " == processed ", " keys from input",
                           config.verbose);

    uint64_t ram = config.ram;
    uint64_t ram_parallel_merge = 0;
    uint64_t num_threads = config.num_threads;
    if (num_threads > num_keys)
      num_threads = num_keys;
    if (num_threads > 1) {
      ram_parallel_merge = ram * 0.01;
      assert(ram_parallel_merge >=
             MAX_BUCKET_SIZE * sizeof(bucket_payload_pair));
    }

    auto writer = tfm.get_multifile_pairs_writer(
        num_keys, ram - ram_parallel_merge, num_threads, ram_parallel_merge);
    try {
      for (uint64_t i = 0; i != num_keys; ++i, ++keys) {
        auto const &key = *keys;
        auto hash = hasher_type::hash(key, m_seed);
        bucket_id_type bucket_id = m_bucketer.bucket(hash.first());
        writer.emplace_back(bucket_id, hash.second());
        logger.log();
      }
      writer.flush();
      logger.finalize();
    } catch (std::runtime_error const &e) {
      throw e;
    }

    auto tmp = tfm.pairs_blocks();
    pairs_blocks.swap(tmp);
  }
};

} // namespace pthash

// single_phf.hpp
/* SPRING2: single_phf with Minimal=false (no free-slot / elias-fano mapper). */

namespace pthash {

template <typename Hasher, typename Bucketer, typename Encoder, bool Minimal>
struct single_phf {
  static_assert(!Minimal, "SPRING2 pthash carve keeps Minimal=false only "
                          "(free-slot elias-fano mapper removed).");
  typedef Encoder encoder_type;
  static constexpr bool minimal = Minimal;

  template <typename Iterator>
  build_timings build_in_internal_memory(Iterator keys, const uint64_t num_keys,
                                         build_configuration const &config) {
    build_configuration build_config = set_build_configuration(config);
    internal_memory_builder_single_phf<Hasher, Bucketer> builder;
    auto timings = builder.build_from_keys(keys, num_keys, build_config);
    timings.encoding_microseconds = build(builder, build_config);
    return timings;
  }

  template <typename Iterator>
  build_timings build_in_external_memory(Iterator keys, const uint64_t num_keys,
                                         build_configuration const &config) {
    build_configuration build_config = set_build_configuration(config);
    external_memory_builder_single_phf<Hasher, Bucketer> builder;
    auto timings = builder.build_from_keys(keys, num_keys, build_config);
    timings.encoding_microseconds = build(builder, build_config);
    return timings;
  }

  template <typename Builder>
  uint64_t build(Builder const &builder, build_configuration const &config) {
    auto start = clock_type::now();

    if (Minimal != config.minimal) {
      throw std::runtime_error(
          "template parameter 'Minimal' must be equal to config.minimal");
    }

    m_seed = builder.seed();
    m_num_keys = builder.num_keys();
    m_table_size = builder.table_size();
    m_bucketer = builder.bucketer();
    m_pilots.encode(builder.pilots().data(), m_bucketer.num_buckets());
    auto stop = clock_type::now();

    return to_microseconds(stop - start);
  }

  template <typename T> uint64_t operator()(T const &key) const {
    auto hash = Hasher::hash(key, m_seed);
    return position(hash);
  }

  uint64_t position(Hasher::hash_type hash) const {
    const uint64_t bucket = m_bucketer.bucket(hash.first());
    const uint64_t pilot = m_pilots.access(bucket);
    const uint64_t hashed_pilot = mix(pilot);
    return remap128(mix(hash.second() ^ hashed_pilot), m_table_size);
  }

  [[nodiscard]] uint64_t table_size() const { return m_table_size; }

private:
  static build_configuration
  set_build_configuration(build_configuration const &config) {
    build_configuration build_config = config;
    if (config.minimal != Minimal) {
      if (config.verbose) {
        std::cout << "setting config.verbose = " << (Minimal ? "true" : "false")
                  << std::endl;
      }
      build_config.minimal = Minimal;
    }
    return build_config;
  }

  uint64_t m_seed = 0;
  uint64_t m_num_keys = 0;
  uint64_t m_table_size = 0;
  Bucketer m_bucketer;
  Encoder m_pilots;
};

} // namespace pthash

#endif
