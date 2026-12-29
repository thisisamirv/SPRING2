#ifndef SPRING_PTHASH_HPP
#define SPRING_PTHASH_HPP

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "common/core_utils.h"

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
#include <intrin.h>
#endif

#ifdef _WIN32
#include "pthash_windefs.h"
#include <direct.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#else
#include <io.h>
#endif
#else
#include <dirent.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <fcntl.h>
#include <sys/stat.h>

#if defined(__clang__) || defined(__GNUC__)
[[nodiscard]] static inline auto pthash_likely(bool expression) -> bool {
  return __builtin_expect(expression ? 1 : 0, 1) != 0;
}
#else
[[nodiscard]] static inline auto pthash_likely(bool expression) -> bool {
  return expression;
}
#endif

#include "bits.hpp"
#include "xxhash.h"

namespace pthash {

using clock_type = std::chrono::high_resolution_clock;

namespace constants {

inline constexpr char const *default_tmp_dirname = ".";
static constexpr double default_ram_fraction = 0.75;
static constexpr double bucket_buffer_fraction = 0.999;
static constexpr uint64_t bytes_per_gigabyte = 1'000'000'000;
static constexpr uint64_t bitmap_word_bytes = 8;
static constexpr int max_seed_attempts = 10;
static constexpr uint64_t max_64bit_hash_keys_without_collision_error = 1ULL
                                                                        << 30U;
static constexpr uint64_t mix_multiplier = 0x517cc1b727220a95;
inline constexpr unsigned uint32_bits = std::numeric_limits<uint32_t>::digits;
inline constexpr unsigned uint64_bits = std::numeric_limits<uint64_t>::digits;

static inline auto available_ram() -> uint64_t {
#ifdef _WIN32
  return static_cast<uint64_t>(pthash_win::sysconf(pthash_win::page_size)) *
         static_cast<uint64_t>(pthash_win::sysconf(pthash_win::physical_pages));
#else
  return static_cast<uint64_t>(sysconf(_SC_PAGESIZE)) *
         static_cast<uint64_t>(sysconf(_SC_PHYS_PAGES));
#endif
}
static constexpr double load_factor = 0.94;
static constexpr double average_bucket_size = 4.5;

} // namespace constants

// The multiply-high operation is symmetric for these inputs.
static inline auto mul_high(const uint64_t multiplicand,
                            const uint64_t multiplier) -> uint64_t {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
  return __umulh(multiplier, multiplicand);
#elif defined(__SIZEOF_INT128__)
  return static_cast<uint64_t>(
      (static_cast<__uint128_t>(multiplicand) * multiplier) >>
      constants::uint64_bits);
#else
  const uint64_t multiplicand_low = static_cast<uint32_t>(multiplicand);
  const uint64_t multiplicand_high = multiplicand >> constants::uint32_bits;
  const uint64_t multiplier_low = static_cast<uint32_t>(multiplier);
  const uint64_t multiplier_high = multiplier >> constants::uint32_bits;

  const uint64_t low_low = multiplicand_low * multiplier_low;
  const uint64_t low_high = multiplicand_low * multiplier_high;
  const uint64_t high_low = multiplicand_high * multiplier_low;
  const uint64_t high_high = multiplicand_high * multiplier_high;

  const uint64_t cross = (low_low >> constants::uint32_bits) +
                         static_cast<uint32_t>(low_high) +
                         static_cast<uint32_t>(high_low);

  return high_high + (low_high >> constants::uint32_bits) +
         (high_low >> constants::uint32_bits) +
         (cross >> constants::uint32_bits);
#endif
}

static inline auto remap128(const uint64_t hash, const uint64_t table_size)
    -> uint64_t {
  uint64_t const result = mul_high(hash, table_size);
  assert(result < table_size);
  return result;
}

static inline auto random_value() -> uint64_t {
  unsigned const seed =
      std::chrono::system_clock::now().time_since_epoch().count();
  std::mt19937_64 rng(seed);
  return rng();
}

/* SPRING2: only range_bucketer is used. */

struct range_bucketer {
  range_bucketer() = default;

  void init(const uint64_t num_buckets) {
    if (num_buckets > (1ULL << constants::uint32_bits)) {
      throw std::runtime_error("too many buckets");
    }
    m_num_buckets = num_buckets;
  }

  [[nodiscard]] auto bucket(const uint64_t hash) const -> uint64_t {
    return ((hash >> constants::uint32_bits) * m_num_buckets) >>
           constants::uint32_bits;
  }

  [[nodiscard]] auto num_buckets() const -> uint64_t { return m_num_buckets; }

private:
  uint64_t m_num_buckets = 0;
};

/* SPRING2: helpers for the internal and external single_phf builders. */

using bucket_id_type = uint32_t;

using bucket_size_type = uint8_t;

constexpr bucket_size_type MAX_BUCKET_SIZE =
    std::numeric_limits<bucket_size_type>::max();

struct build_configuration {
  uint64_t ram =
      static_cast<uint64_t>(static_cast<double>(constants::available_ram()) *
                            constants::default_ram_fraction);
  std::string tmp_dir = constants::default_tmp_dirname;
};

static inline auto compute_num_buckets(const uint64_t num_keys) -> uint64_t {
  return std::ceil(static_cast<double>(num_keys) /
                   constants::average_bucket_size);
}

struct seed_runtime_error : public std::runtime_error {
  seed_runtime_error() : std::runtime_error("seed did not work") {}
};

// Records of the temporary pair files are read in place from a memory mapping,
// so they use the natural layout: every record stays 8-byte aligned (a packed
// 12-byte record would make the 64-bit payload a misaligned access).
struct bucket_payload_pair {
  bucket_id_type bucket_id = 0;
  uint64_t payload = 0;

  auto operator<(bucket_payload_pair const &other) const -> bool {
    // External pilot files are filled in increasing bucket order.
    return (bucket_id < other.bucket_id) or
           (bucket_id == other.bucket_id and payload < other.payload);
  }
};
static_assert(alignof(bucket_payload_pair) == alignof(uint64_t));
static_assert(sizeof(bucket_payload_pair) % alignof(uint64_t) == 0);

struct bucket_descriptor {
  bucket_id_type id;
  uint64_t size;
};

struct bucket_t {
  void init(uint64_t const *begin, bucket_size_type size) {
    m_begin = begin;
    m_size = size;
  }

  [[nodiscard]] auto id() const -> bucket_id_type { return *m_begin; }

  [[nodiscard]] auto begin() const -> uint64_t const * {
    return std::next(m_begin);
  }

  [[nodiscard]] auto end() const -> uint64_t const * {
    return std::next(m_begin, static_cast<std::ptrdiff_t>(m_size) + 1);
  }

  [[nodiscard]] auto size() const -> bucket_size_type { return m_size; }

private:
  uint64_t const *m_begin = nullptr;
  bucket_size_type m_size = 0;
};

template <typename PairsRandomAccessIterator> struct payload_iterator {
  explicit payload_iterator(PairsRandomAccessIterator const &iterator)
      : m_iterator(iterator) {}

  auto operator*() const -> uint64_t { return (*m_iterator).payload; }

  void operator++() { ++m_iterator; }

private:
  PairsRandomAccessIterator m_iterator;
};

template <typename Pairs, typename Merger>
void merge_single_block(Pairs const &pairs, Merger &merger) {
  uint64_t bucket_size = 1;
  uint64_t num_pairs = pairs.size();
  if (num_pairs == 0) {
    return;
  }
  auto current_pair = std::next(pairs.begin());
  for (uint64_t pair_index = 1; pair_index != num_pairs;
       ++pair_index, ++current_pair) {
    auto const previous_pair = std::prev(current_pair);
    if (current_pair->bucket_id == previous_pair->bucket_id) {
      if (pthash_likely(current_pair->payload != previous_pair->payload)) {
        ++bucket_size;
      } else {
        throw seed_runtime_error();
      }
    } else {
      merger.add(bucket_descriptor{previous_pair->bucket_id, bucket_size},
                 payload_iterator(std::next(
                     pairs.begin(),
                     static_cast<std::ptrdiff_t>(pair_index - bucket_size))));
      bucket_size = 1;
    }
  }

  merger.add(bucket_descriptor{std::prev(pairs.end())->bucket_id, bucket_size},
             payload_iterator(std::prev(
                 pairs.end(), static_cast<std::ptrdiff_t>(bucket_size))));
}

template <typename Pairs, typename Merger>
void merge_multiple_blocks(std::vector<Pairs> const &pairs_blocks,
                           Merger &merger) {
  // GCC 14 requires typename here for a dependent nested type.
  std::vector<typename Pairs::const_iterator> iterators;
  std::vector<uint32_t> idx_heap;
  iterators.reserve(pairs_blocks.size());
  idx_heap.reserve(pairs_blocks.size());

  auto stdheap_idx_comparator = [&](uint32_t idxa, uint32_t idxb) {
    return (*iterators.at(idxb)) < (*iterators.at(idxa));
  };
  auto advance_heap_head = [&] {
    auto idx = idx_heap.at(0);
    ++iterators.at(idx);
    if (pthash_likely(iterators.at(idx) != pairs_blocks.at(idx).end())) {

      uint64_t pos = 0;
      uint64_t const size = idx_heap.size();
      while ((2 * pos) + 1 < size) {
        uint64_t child_index = (2 * pos) + 1;
        if (child_index + 1 < size and
            stdheap_idx_comparator(idx_heap.at(child_index),
                                   idx_heap.at(child_index + 1))) {
          ++child_index;
        }
        if (stdheap_idx_comparator(idx_heap.at(child_index),
                                   idx_heap.at(pos))) {
          break;
        }
        std::swap(idx_heap.at(pos), idx_heap.at(child_index));
        pos = child_index;
      }
    } else {
      std::pop_heap(idx_heap.begin(), idx_heap.end(), stdheap_idx_comparator);
      idx_heap.pop_back();
    }
  };

  for (uint64_t i = 0; i != pairs_blocks.size(); ++i) {
    iterators.push_back(pairs_blocks.at(i).begin());
    idx_heap.push_back(i);
  }
  std::make_heap(idx_heap.begin(), idx_heap.end(), stdheap_idx_comparator);

  bucket_id_type bucket_id = 0;
  std::vector<uint64_t> bucket_payloads;
  bucket_payloads.reserve(MAX_BUCKET_SIZE);

  {
    bucket_payload_pair pair = (*iterators.at(idx_heap.at(0)));
    bucket_id = pair.bucket_id;
    bucket_payloads.push_back(pair.payload);
    advance_heap_head();
  }

  while (pthash_likely(!idx_heap.empty())) {
    bucket_payload_pair pair = (*iterators.at(idx_heap.at(0)));

    if (pair.bucket_id == bucket_id) {
      if (pthash_likely(pair.payload != bucket_payloads.back())) {
        bucket_payloads.push_back(pair.payload);
      } else {
        throw seed_runtime_error();
      }
    } else {
      merger.add(
          bucket_descriptor{.id = bucket_id, .size = bucket_payloads.size()},
          bucket_payloads.begin());
      bucket_id = pair.bucket_id;
      bucket_payloads.clear();
      bucket_payloads.push_back(pair.payload);
    }
    advance_heap_head();
  }

  merger.add(bucket_descriptor{.id = bucket_id, .size = bucket_payloads.size()},
             bucket_payloads.begin());
}

template <typename Pairs, typename Merger>
void merge(std::vector<Pairs> const &pairs_blocks, Merger &merger) {
  if (pairs_blocks.size() == 1) {
    merge_single_block(pairs_blocks.at(0), merger);
  } else {
    merge_multiple_blocks(pairs_blocks, merger);
  }
}

/* SPRING2: only the compact pilot encoder is used. */

struct compact {
  template <typename Iterator>
  void encode(Iterator begin, const uint64_t count) {
    if (count == 0) {
      return;
    }
    m_values.build(begin, count);
  }

  [[nodiscard]] auto access(uint64_t index) const -> uint64_t {
    return m_values.access(index);
  }

  void prefetch(uint64_t index) const { m_values.prefetch(index); }

private:
  bits::compact_vector m_values;
};

/* SPRING2: only xxhash_64 over uint64_t keys is used. */

namespace util {

using disk_write_guard = void (*)(std::ostream &, const std::filesystem::path &,
                                  std::string_view);

inline auto temporary_disk_write_guard() -> disk_write_guard & {
  static disk_write_guard guard = nullptr;
  return guard;
}

inline void set_temporary_disk_write_guard(disk_write_guard guard) {
  temporary_disk_write_guard() = guard;
}

inline void write_temporary_file(std::ostream &out,
                                 const std::filesystem::path &path,
                                 const char *data, std::streamsize size) {
  if (const auto guard = temporary_disk_write_guard(); guard != nullptr) {
    guard(out, path, {data, static_cast<std::size_t>(size)});
  } else {
    out.write(data, size);
    if (!out) {
      throw std::runtime_error("cannot write temporary file");
    }
  }
}

// std::ostream::write only accepts char pointers; every call site serializes
// the trivially copyable object representation of a vector's elements.
template <typename T>
inline void write_temporary_objects(std::ostream &out,
                                    const std::filesystem::path &path,
                                    std::vector<T> const &objects) {
  write_temporary_file(
      out, path, spring::byte_ptr(objects.data()),
      static_cast<std::streamsize>(objects.size() * sizeof(T)));
}

inline void close_temporary_file(std::ofstream &out) {
  out.close();
  if (!out) {
    throw std::runtime_error("cannot close temporary file");
  }
}

static inline void remove_temporary_file(const std::string &filename) noexcept {
  if (std::remove(filename.c_str()) != 0 && errno != ENOENT) {
    std::perror(filename.c_str());
  }
}

static inline void
remove_temporary_directory(const std::string &dirname) noexcept {
#ifdef _WIN32
  const int result = _rmdir(dirname.c_str());
#else
  const int result = rmdir(dirname.c_str());
#endif
  if (result != 0 && errno != ENOENT) {
    std::perror(dirname.c_str());
  }
}

static inline auto create_temporary_directory(const std::string &parent)
    -> std::string {
  static std::atomic<uint64_t> counter{0};
  for (;;) {
    const auto tick = clock_type::now().time_since_epoch().count();
    const auto serial = counter.fetch_add(1, std::memory_order_relaxed);
    const auto path =
        std::filesystem::path(parent) /
        ("pthash.tmp." + std::to_string(tick) + "." + std::to_string(serial));
    std::error_code error;
    if (std::filesystem::create_directory(path, error)) {
      return path.string();
    }
    if (error) {
      throw std::filesystem::filesystem_error(
          "Cannot create pthash temporary directory", path, error);
    }
  }
}

struct high_collision_probability_runtime_error : public std::runtime_error {
  high_collision_probability_runtime_error()
      : std::runtime_error("Using 64-bit hash codes with more than 2^30 keys "
                           "can be dangerous due to "
                           "collisions: use 128-bit hash codes instead.") {}
};

static inline void check_hash_collision_probability(uint64_t size) {
  if (size > constants::max_64bit_hash_keys_without_collision_error) {
    throw high_collision_probability_runtime_error();
  }
}

} // namespace util

constexpr auto mix(const uint64_t value) -> uint64_t {
  return value * constants::mix_multiplier;
}

struct xxhash_64 {
  static auto hash(uint64_t val, uint64_t seed) -> uint64_t {
    return XXH64_uint64(val, seed);
  }
};

} // namespace pthash

namespace mm {

namespace advice {
static const int normal = POSIX_MADV_NORMAL;
static const int sequential = POSIX_MADV_SEQUENTIAL;
} // namespace advice

constexpr std::ofstream::openmode binary_output_mode =
    static_cast<std::ofstream::openmode>(
        static_cast<unsigned int>(std::ofstream::out) |
        static_cast<unsigned int>(std::ofstream::binary));

static inline auto open_read_only_file(char const *path, int flags) -> int {
#ifdef _WIN32
  return ::_open(path, flags);
#else
  return ::open(path, flags);
#endif
}

static inline auto close_file_descriptor(int descriptor) -> int {
#ifdef _WIN32
  return ::_close(descriptor);
#else
  return ::close(descriptor);
#endif
}

template <typename T> struct file {
  file() = default;

  ~file() { close_noexcept(); }

  file(file const &) = delete;
  auto operator=(file const &) -> file & = delete;

  file(file &&other) noexcept
      : m_fd(other.m_fd), m_size(other.m_size), m_data(other.m_data) {
    other.init();
  }

  auto operator=(file &&other) noexcept -> file & {
    if (this != &other) {
      close_noexcept();
      m_fd = other.m_fd;
      m_size = other.m_size;
      m_data = other.m_data;
      other.init();
    }
    return *this;
  }

  [[nodiscard]] auto is_open() const -> bool { return m_fd != -1; }

  void close() {
    if (is_open()) {
      if (munmap(m_data, m_size) == -1) {
        throw std::runtime_error("munmap failed when closing file");
      }
      close_file_descriptor(m_fd);
      init();
    }
  }

  [[nodiscard]] auto bytes() const -> size_t { return m_size; }

  [[nodiscard]] auto size() const -> size_t { return m_size / sizeof(T); }

  [[nodiscard]] auto data() const -> T * { return static_cast<T *>(m_data); }

private:
  int m_fd = -1;
  size_t m_size = 0;
  // The mapping is kept mutable because munmap() requires a non-const pointer.
  void *m_data = nullptr;

protected:
  void set_fd(int descriptor) { m_fd = descriptor; }
  [[nodiscard]] auto fd() const -> int { return m_fd; }
  void set_size(size_t size_bytes) { m_size = size_bytes; }
  void set_data(void *data) { m_data = data; }

  void init() {
    m_fd = -1;
    m_size = 0;
    m_data = nullptr;
  }

  void close_noexcept() noexcept {
    if (is_open() && munmap(m_data, m_size) != -1) {
      (void)close_file_descriptor(m_fd);
      init();
    }
  }

  void check_fd() {
    if (m_fd == -1) {
      throw std::runtime_error("cannot open file");
    }
  }
};

template <typename Pointer>
auto mmap(int descriptor, size_t size, int prot) -> Pointer {
#ifdef _WIN32
  auto *const mapped_region = pthash_win::map_file(
      {.descriptor = descriptor, .length = size, .protection = prot});
  if (mapped_region == nullptr) {
#else
  static const size_t offset = 0;
  auto *const mapped_region =
      ::mmap(nullptr, size, prot, MAP_SHARED, descriptor, offset);
  if (mapped_region == MAP_FAILED) {
#endif
    throw std::runtime_error("mmap failed");
  }
  return static_cast<Pointer>(mapped_region);
}

template <typename T> struct file_source : public file<T const> {
  using base = file<T const>;

  file_source() = default;

  explicit file_source(std::string const &path, int adv = advice::normal) {
    open(path, adv);
  }

  void open(std::string const &path,
            [[maybe_unused]] int adv = advice::normal) {
    int fd = 0;
#ifdef O_CLOEXEC
    fd = open_read_only_file(path.c_str(), O_RDONLY | O_CLOEXEC);
#else
    fd = open_read_only_file(path.c_str(), O_RDONLY);
#endif
    base::set_fd(fd);
    base::check_fd();
    struct stat fs{};
    if (fstat(base::fd(), &fs) == -1) {
      throw std::runtime_error("cannot stat file");
    }
    base::set_size(fs.st_size);
    void *const mapping = mmap<void *>(base::fd(), base::bytes(), PROT_READ);
    base::set_data(mapping);
#ifndef _WIN32
    if (posix_madvise(mapping, base::bytes(), adv)) {
      throw std::runtime_error("madvise failed");
    }
#endif
  }
};

} // namespace mm

namespace pthash {

constexpr uint64_t search_cache_size = 1000;

template <size_t... Indices>
constexpr auto create_cache(std::index_sequence<Indices...> /*unused*/)
    -> std::array<uint64_t, sizeof...(Indices)> {
  return {mix(Indices)...};
}

constexpr auto hashed_pilots_cache =
    create_cache(std::make_index_sequence<search_cache_size>{});

template <typename BucketsIterator, typename PilotsBuffer>
void search_sequential(const uint64_t num_non_empty_buckets,
                       BucketsIterator &buckets,
                       bits::bit_vector::builder &taken, PilotsBuffer &pilots) {
  const uint64_t max_bucket_size = (*buckets).size();
  const uint64_t table_size = taken.num_bits();

  std::vector<uint64_t> positions;
  positions.reserve(max_bucket_size);

  uint64_t processed_buckets = 0;
  for (; processed_buckets < num_non_empty_buckets;
       ++processed_buckets, ++buckets) {
    auto const &bucket = *buckets;
    assert(bucket.size() > 0);

    for (uint64_t pilot = 0; true; ++pilot) {
      uint64_t const hashed_pilot = pthash_likely(pilot < search_cache_size)
                                        ? hashed_pilots_cache.at(pilot)
                                        : mix(pilot);

      positions.clear();

      auto bucket_begin = bucket.begin();
      auto bucket_end = bucket.end();
      for (; bucket_begin != bucket_end; ++bucket_begin) {
        uint64_t hash = *bucket_begin;
        uint64_t const position =
            remap128(mix(hash ^ hashed_pilot), table_size);
        if (taken.get(position)) {
          break;
        }
        positions.push_back(position);
      }

      if (bucket_begin == bucket_end) {

        std::ranges::sort(positions);
        auto const it = std::ranges::adjacent_find(positions);
        if (it != positions.end()) {
          continue;
        }

        pilots.emplace_back(bucket.id(), pilot);
        for (auto const position : positions) {
          assert(taken.get(position) == false);
          taken.set(position);
        }
        break;
      }
    }
  }
}

struct internal_memory_builder_single_phf {
  internal_memory_builder_single_phf() = default;

  struct hash_build_parameters {
    uint64_t num_keys;
    uint64_t seed;
  };

  template <typename RandomAccessIterator>
  void build_from_keys(RandomAccessIterator keys, const uint64_t num_keys) {
    for (auto attempt = 0; attempt < constants::max_seed_attempts; ++attempt) {
      const uint64_t seed = random_value();
      try {
        build_from_hashes(hash_generator<RandomAccessIterator>(keys, seed),
                          {.num_keys = num_keys, .seed = seed});
        return;
      } catch (seed_runtime_error const &) {
        std::cout << "attempt " << attempt + 1 << " failed" << '\n';
      }
    }
    throw seed_runtime_error();
  }

  template <typename RandomAccessIterator>
  void build_from_hashes(RandomAccessIterator hashes,
                         const hash_build_parameters &parameters) {
    const uint64_t num_keys = parameters.num_keys;
    const uint64_t seed = parameters.seed;
    assert(num_keys > 0);
    util::check_hash_collision_probability(num_keys);

    auto const table_size = static_cast<uint64_t>(
        static_cast<double>(num_keys) / constants::load_factor);
    assert(table_size >= num_keys);

    const uint64_t num_buckets = compute_num_buckets(num_keys);

    m_seed = seed;
    m_table_size = table_size;
    m_bucketer.init(num_buckets);

    buckets_t buckets;
    {
      std::vector<pairs_t> pairs_blocks;
      map_sequential(hashes, num_keys, pairs_blocks);
      merge(pairs_blocks, buckets);
    }

    auto buckets_iterator = buckets.begin();

    {
      m_pilots.resize(num_buckets);
      std::ranges::fill(m_pilots, 0);
      bits::bit_vector::builder taken_bvb(m_table_size);
      uint64_t const num_non_empty_buckets = buckets.num_buckets();
      pilots_wrapper_t pilots_wrapper(m_pilots);
      search_sequential(num_non_empty_buckets, buckets_iterator, taken_bvb,
                        pilots_wrapper);
    }
  }

  [[nodiscard]] auto seed() const -> uint64_t { return m_seed; }

  [[nodiscard]] auto table_size() const -> uint64_t { return m_table_size; }

  [[nodiscard]] auto bucketer() const -> range_bucketer { return m_bucketer; }

  [[nodiscard]] auto pilots() const -> std::vector<uint64_t> const & {
    return m_pilots;
  }

private:
  uint64_t m_seed = 0;
  uint64_t m_table_size = 0;

  range_bucketer m_bucketer;

  std::vector<uint64_t> m_pilots;

  template <typename RandomAccessIterator> struct hash_generator {
    hash_generator(RandomAccessIterator keys, uint64_t seed)
        : m_iterator(keys), m_seed(seed) {}

    auto operator*() { return xxhash_64::hash(*m_iterator, m_seed); }

    void operator++() { ++m_iterator; }

    auto operator+(uint64_t offset) const -> hash_generator {
      using difference_type =
          std::iterator_traits<RandomAccessIterator>::difference_type;
      return hash_generator(
          std::next(m_iterator, static_cast<difference_type>(offset)), m_seed);
    }

  private:
    RandomAccessIterator m_iterator;
    uint64_t m_seed;
  };

  using pairs_t = std::vector<bucket_payload_pair>;

  struct buckets_iterator_t {
    explicit buckets_iterator_t(
        std::vector<std::vector<uint64_t>> const &buffers)
        : m_buffers_it(std::prev(buffers.end())),
          m_bucket_size(buffers.size()) {
      m_bucket.init(m_buffers_it->data(), m_bucket_size);
      skip_empty_buckets();
    }

    void operator++() {
      uint64_t const *begin = std::next(
          m_bucket.begin(), static_cast<std::ptrdiff_t>(m_bucket_size));
      uint64_t const *end =
          std::next(m_buffers_it->data(),
                    static_cast<std::ptrdiff_t>(m_buffers_it->size()));
      m_bucket.init(begin, m_bucket_size);
      if (std::prev(m_bucket.begin()) == end and m_bucket_size != 0) {
        --m_bucket_size;
        if (m_bucket_size != 0) {
          --m_buffers_it; // avoid decrementing iterator past begin()
        }
        skip_empty_buckets();
      }
    }

    auto operator*() const -> bucket_t { return m_bucket; }

  private:
    std::vector<std::vector<uint64_t>>::const_iterator m_buffers_it;
    bucket_size_type m_bucket_size;
    bucket_t m_bucket;

    void skip_empty_buckets() {
      while (m_bucket_size != 0 and m_buffers_it->empty()) {
        --m_bucket_size;
        if (m_bucket_size == 0) {
          break; // avoid decrementing iterator past begin()
        }
        --m_buffers_it;
      }
      if (m_bucket_size != 0) {
        m_bucket.init(m_buffers_it->data(), m_bucket_size);
      }
    }
  };

  struct buckets_t {
    buckets_t() : m_buffers(MAX_BUCKET_SIZE) {}

    template <typename HashIterator>
    void add(bucket_descriptor bucket, HashIterator hashes) {
      const uint64_t bucket_size = bucket.size;
      assert(bucket_size > 0);
      uint64_t const bucket_index = bucket_size - 1;
      assert(bucket_index < MAX_BUCKET_SIZE);
      m_buffers.at(bucket_index).push_back(bucket.id);
      for (uint64_t k = 0; k != bucket_size; ++k, ++hashes) {
        m_buffers.at(bucket_index).push_back(*hashes);
      }
      ++m_num_buckets;
    }

    [[nodiscard]] auto num_buckets() const -> uint64_t { return m_num_buckets; }

    [[nodiscard]] auto begin() const -> buckets_iterator_t {
      auto iterator = buckets_iterator_t(m_buffers);
      return iterator;
    }

  private:
    std::vector<std::vector<uint64_t>> m_buffers;
    uint64_t m_num_buckets = 0;
  };

  struct pilots_wrapper_t {
    explicit pilots_wrapper_t(std::vector<uint64_t> &pilots)
        : m_pilots(&pilots) {}

    void emplace_back(bucket_id_type bucket_id, uint64_t pilot) {
      m_pilots->at(bucket_id) = pilot;
    }

  private:
    std::vector<uint64_t> *m_pilots;
  };

  template <typename RandomAccessIterator>
  void map_sequential(RandomAccessIterator hashes, uint64_t num_keys,
                      std::vector<pairs_t> &pairs_blocks) const {
    // Counting sort by bucket id (descending, the historical in-memory bucket
    // order; disk-backed pilot merging requires the default ascending order),
    // then each bucket's few payloads are sorted ascending. This is the same
    // order a full comparison sort of (bucket, payload) pairs produces, in
    // linear time.
    const uint64_t num_buckets = m_bucketer.num_buckets();
    std::vector<uint64_t> bucket_start(num_buckets, 0);
    {
      RandomAccessIterator begin = hashes;
      for (uint64_t i = 0; i != num_keys; ++i, ++begin) {
        ++bucket_start.at(m_bucketer.bucket(*begin));
      }
    }
    uint64_t running = 0;
    for (uint64_t bucket = num_buckets; bucket-- > 0;) {
      const uint64_t size = bucket_start.at(bucket);
      bucket_start.at(bucket) = running;
      running += size;
    }

    pairs_t pairs(num_keys);
    {
      RandomAccessIterator begin = hashes;
      for (uint64_t i = 0; i != num_keys; ++i, ++begin) {
        const uint64_t hash = *begin;
        const auto bucket_id = m_bucketer.bucket(hash);
        pairs.at(bucket_start.at(bucket_id)++) = {
            .bucket_id = static_cast<bucket_id_type>(bucket_id),
            .payload = hash,
        };
      }
    }
    for (uint64_t first = 0; first < num_keys;) {
      uint64_t last = first + 1;
      while (last < num_keys &&
             pairs.at(last).bucket_id == pairs.at(first).bucket_id) {
        ++last;
      }
      if (last - first > 1) {
        std::sort(std::next(pairs.begin(), static_cast<std::ptrdiff_t>(first)),
                  std::next(pairs.begin(), static_cast<std::ptrdiff_t>(last)),
                  [](const bucket_payload_pair &left,
                     const bucket_payload_pair &right) {
                    return left.payload < right.payload;
                  });
      }
      first = last;
    }
    pairs_blocks.resize(1);
    pairs_blocks.front().swap(pairs);
  }
};

struct external_memory_builder_single_phf {
  external_memory_builder_single_phf() = default;

  external_memory_builder_single_phf(
      external_memory_builder_single_phf const &) = delete;

  auto operator=(external_memory_builder_single_phf const &)
      -> external_memory_builder_single_phf & = delete;

  external_memory_builder_single_phf(
      external_memory_builder_single_phf &&) noexcept = default;
  auto operator=(external_memory_builder_single_phf &&) noexcept
      -> external_memory_builder_single_phf & = default;

  ~external_memory_builder_single_phf() {
    if (!m_pilots_filename.empty()) {
      util::remove_temporary_file(m_pilots_filename);
    }
    if (!m_temporary_directory.empty()) {
      util::remove_temporary_directory(m_temporary_directory);
    }
  }

  template <typename Iterator>
  void build_from_keys(Iterator keys, const uint64_t num_keys,
                       build_configuration const &config) {
    assert(num_keys > 0);
    util::check_hash_collision_probability(num_keys);

    auto const table_size = static_cast<uint64_t>(
        static_cast<double>(num_keys) / constants::load_factor);
    const uint64_t num_buckets = compute_num_buckets(num_keys);

    m_table_size = table_size;
    m_num_buckets = num_buckets;
    m_seed = random_value();
    m_bucketer.init(num_buckets);

    uint64_t const ram = config.ram;
    uint64_t const bitmap_taken_bytes =
        constants::bitmap_word_bytes *
        ((table_size + (constants::uint64_bits - 1)) / constants::uint64_bits);
    uint64_t const hashed_pilots_cache_bytes =
        search_cache_size * sizeof(uint64_t);
    if (bitmap_taken_bytes + hashed_pilots_cache_bytes >= ram) {
      std::stringstream ss;
      ss << "not enough RAM available, the bitmap alone takes "
         << static_cast<double>(bitmap_taken_bytes) /
                constants::bytes_per_gigabyte
         << " GB of space.";
      throw std::runtime_error(ss.str());
    }

    temporary_files_manager tfm(config.tmp_dir);

    uint64_t num_non_empty_buckets = 0;

    try {
      {
        std::vector<pairs_t> pairs_blocks;
        map(keys, num_keys, pairs_blocks, tfm, config);
        buckets_t buckets = tfm.buckets(config);
        merge(pairs_blocks, buckets);
        buckets.flush();
        for (auto &pairs_block : pairs_blocks) {
          pairs_block.close();
        }
        num_non_empty_buckets = buckets.num_buckets();
        tfm.remove_all_pairs_files();
      }
    } catch (...) {
      tfm.remove_all_pairs_files();
      tfm.remove_all_merge_files();
      throw;
    }

    try {
      bits::bit_vector::builder taken_bvb(m_table_size);

      {
        {
          auto buckets_iterator = tfm.buckets_iterator();

          uint64_t const ram_for_pilots =
              ram - bitmap_taken_bytes - hashed_pilots_cache_bytes;
          auto pilots = tfm.get_multifile_pairs_writer(num_non_empty_buckets,
                                                       ram_for_pilots);

          search_sequential(num_non_empty_buckets, buckets_iterator, taken_bvb,
                            pilots);

          pilots.flush();
          buckets_iterator.close();
        }

        const uint64_t merger_ram = std::min(ram - bitmap_taken_bytes,
                                             m_num_buckets * sizeof(uint64_t));
        pilots_merger_t pilots_merger(tfm.get_pilots_filename(), merger_ram);
        merge(tfm.pairs_blocks(), pilots_merger);
        pilots_merger.finalize_and_close(m_num_buckets);

        if (!m_pilots_filename.empty()) {
          util::remove_temporary_file(m_pilots_filename);
        }
        if (!m_temporary_directory.empty()) {
          util::remove_temporary_directory(m_temporary_directory);
        }
        m_pilots_filename = tfm.get_pilots_filename();

        tfm.remove_all_pairs_files();
        tfm.remove_all_merge_files();
        m_temporary_directory = tfm.release_directory();
      }

    } catch (...) {
      tfm.remove_all_pairs_files();
      tfm.remove_all_merge_files();
      throw;
    }
  }

  [[nodiscard]] auto seed() const -> uint64_t { return m_seed; }

  [[nodiscard]] auto table_size() const -> uint64_t { return m_table_size; }

  [[nodiscard]] auto bucketer() const -> range_bucketer { return m_bucketer; }

  [[nodiscard]] auto pilots() const -> mm::file_source<uint64_t> {
    auto source = mm::file_source<uint64_t>(m_pilots_filename);
    return source;
  }

private:
  uint64_t m_seed = 0;
  uint64_t m_table_size = 0;
  uint64_t m_num_buckets = 0;

  range_bucketer m_bucketer;

  std::string m_pilots_filename;
  std::string m_temporary_directory;

  template <typename T> struct buffer_t {
    explicit buffer_t(uint64_t ram) : m_buffer_capacity(ram / sizeof(T)) {
      m_buffer.reserve(m_buffer_capacity);
      assert(m_buffer_capacity > 0);
    }

    virtual ~buffer_t() = default;

    buffer_t(buffer_t const &) = delete;
    auto operator=(buffer_t const &) -> buffer_t & = delete;
    buffer_t(buffer_t &&) = delete;
    auto operator=(buffer_t &&) -> buffer_t & = delete;

    template <class... Args> void emplace_back(Args &&..._args) {
      m_buffer.emplace_back(std::forward<Args>(_args)...);
      if (--m_buffer_capacity == 0) {
        flush();
      }
    }

    void flush() {
      if (!m_buffer.empty()) {
        uint64_t const buffer_size = m_buffer.size();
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
    buffered_file_t(std::string filename, uint64_t ram)
        : buffer_t<T>(ram), m_filename(std::move(filename)) {
      m_out.open(m_filename, mm::binary_output_mode);
      if (!m_out.is_open()) {
        throw std::runtime_error("cannot open binary file in write mode");
      }
    }

    void close() {
      buffer_t<T>::flush();
      util::close_temporary_file(m_out);
    }

  protected:
    void flush_impl(std::vector<T> &buffer) override {
      util::write_temporary_objects(m_out, m_filename, buffer);
    }

  private:
    std::string m_filename;
    std::ofstream m_out;
  };

  template <typename T> struct memory_view {
    using iterator = T *;
    using const_iterator = T *;

    memory_view() = default;
    [[nodiscard]] auto begin() const -> T * { return m_begin; }
    [[nodiscard]] auto end() const -> T * { return m_end; }
    [[nodiscard]] auto operator[](uint64_t pos) const -> T & {
      return *std::next(m_begin, static_cast<std::ptrdiff_t>(pos));
    }
    [[nodiscard]] auto size() const -> uint64_t {
      return std::distance(m_begin, m_end);
    }

  protected:
    void set_begin_end(T *begin, T *end) {
      m_begin = begin;
      m_end = end;
    }

  private:
    T *m_begin = nullptr;
    T *m_end = nullptr;
  };

  template <typename T> struct reader_t : memory_view<const T> {
    void open(std::string const &filename) {
      if (m_is.is_open()) {
        m_is.close();
      }
      m_is.open(filename, mm::advice::sequential);
      if (!m_is.is_open()) {
        throw std::runtime_error("cannot open temporary file (read)");
      }
      memory_view<const T>::set_begin_end(
          m_is.data(),
          std::next(m_is.data(), static_cast<std::ptrdiff_t>(m_is.size())));
    }

    void close() { m_is.close(); }

  private:
    mm::file_source<T> m_is;
  };

  using pairs_t = reader_t<bucket_payload_pair>;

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
        if (m_used_bucket_sizes->at(i)) {
          throw std::runtime_error("One of the output files is already open");
        }
      }
    }

    template <typename HashIterator>
    void add(bucket_descriptor bucket, HashIterator hashes) {
      const auto bucket_size = static_cast<bucket_size_type>(bucket.size);
      assert(bucket_size > 0 and bucket_size <= MAX_BUCKET_SIZE);
      ensure_capacity(bucket_size);
      uint64_t const bucket_index = bucket_size - 1;
      if (m_buffers.at(bucket_index).empty()) {
        m_non_empty_buckets.push_back(bucket_size - 1);
      }
      m_buffers.at(bucket_index).push_back(bucket.id);
      for (uint64_t k = 0; k != bucket_size; ++k, ++hashes) {
        m_buffers.at(bucket_index).push_back(*hashes);
      }
      m_buffer_capacity -= bucket_size + 1;
      ++m_num_buckets;
    }

    [[nodiscard]] auto num_buckets() const -> uint64_t { return m_num_buckets; }

    void flush() {
      for (uint64_t i = 0; i != m_buffers.size(); ++i) {
        flush_i(i);
      }
      for (auto &out : m_outs) {
        if (out.is_open()) {
          util::close_temporary_file(out);
        }
      }
      m_non_empty_buckets.clear();
    }

  private:
    void ensure_capacity(uint64_t bucket_size) {
      if (bucket_size + 1 > m_buffer_capacity) {
        std::ranges::sort(
            m_non_empty_buckets, [&](uint64_t left, uint64_t right) {
              return m_buffers.at(left).size() < m_buffers.at(right).size();
            });

        uint64_t const target = std::max(
            static_cast<uint64_t>(std::ceil(constants::bucket_buffer_fraction *
                                            static_cast<double>(m_ram))),
            bucket_size + 1);
        while (m_buffer_capacity < target) {
          flush_i(m_non_empty_buckets.back());
          m_non_empty_buckets.pop_back();
        }
      }
    }

    void flush_i(uint64_t index) {
      if (m_buffers.at(index).empty()) {
        return;
      }
      if (!m_used_bucket_sizes->at(index)) {
        m_outs.at(index).open(m_filenames.at(index).c_str(),
                              mm::binary_output_mode);
        if (!m_outs.at(index).is_open()) {
          throw std::runtime_error("cannot open temporary file (write)");
        }
        m_used_bucket_sizes->at(index) = true;
      }
      util::write_temporary_objects(m_outs.at(index), m_filenames.at(index),
                                    m_buffers.at(index));
      m_buffer_capacity += m_buffers.at(index).size();
      std::vector<uint64_t>().swap(m_buffers.at(index));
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
    explicit buckets_iterator_t(
        std::vector<std::pair<bucket_size_type, std::string>> const
            &sizes_filenames)
        : m_pos(sizes_filenames.size()), m_sizes(sizes_filenames.size()),
          m_sources(sizes_filenames.size()) {
      for (uint64_t i = 0, i_end = m_pos; i < i_end; ++i) {
        m_sizes.at(i) = sizes_filenames.at(i).first;
        m_sources.at(i).open(sizes_filenames.at(i).second,
                             mm::advice::sequential);
        assert(i == 0 or m_sizes.at(i - 1) < m_sizes.at(i));
      }
      read_next_file();
    }

    void close() {
      for (auto &is : m_sources) {
        is.close();
      }
    }

    auto operator*() -> bucket_t {
      bucket_t bucket;
      bucket.init(m_it, m_bucket_size);
      return bucket;
    }

    void operator++() {
      m_it = std::next(m_it, static_cast<std::ptrdiff_t>(m_bucket_size) + 1);
      if (m_it >= m_end) {
        read_next_file();
      }
    }

  private:
    void read_next_file() {
      if (m_pos == 0) {
        m_it = m_end;
        return;
      }
      --m_pos;
      m_bucket_size = m_sizes.at(m_pos);
      m_it = m_sources.at(m_pos).data();
      m_end = std::next(
          m_it, static_cast<std::ptrdiff_t>(m_sources.at(m_pos).size()));
    }

    uint64_t m_pos;
    std::vector<bucket_size_type> m_sizes;
    std::vector<mm::file_source<uint64_t>> m_sources;
    bucket_size_type m_bucket_size{};
    uint64_t const *m_it{};
    uint64_t const *m_end{};
  };

  struct pilots_merger_t {
    pilots_merger_t(std::string const &filename, uint64_t ram)
        : m_buffer(filename, ram) {}

    template <typename HashIterator>
    void add(bucket_descriptor bucket, HashIterator hashes) {
      assert(bucket.size == 1);
      fill_until(bucket.id);
      m_buffer.emplace_back(*hashes);
    }

    void finalize_and_close(uint64_t num_buckets) {
      if (m_next_bucket_id < num_buckets) {
        fill_until(num_buckets - 1);
        m_buffer.emplace_back(0);
      }
      m_buffer.close();
    }

  private:
    void fill_until(bucket_id_type bucket_id) {
      assert(m_next_bucket_id <= bucket_id);
      while (m_next_bucket_id++ < bucket_id) {
        m_buffer.emplace_back(0);
      }
    }

    buffered_file_t<uint64_t> m_buffer;
    uint64_t m_next_bucket_id = 0;
  };

  struct multifile_pairs_writer : buffer_t<bucket_payload_pair> {
    multifile_pairs_writer(std::vector<std::string> const &filenames,
                           uint64_t &num_pairs_files, uint64_t num_pairs,
                           uint64_t ram)
        : buffer_t<bucket_payload_pair>(
              get_balanced_ram({.pair_count = num_pairs, .ram_budget = ram})),
          m_filenames(filenames), m_num_pairs_files(&num_pairs_files) {}

  protected:
    void flush_impl(std::vector<bucket_payload_pair> &buffer) override {
      std::ofstream out(m_filenames.at(*m_num_pairs_files),
                        mm::binary_output_mode);
      if (!out.is_open()) {
        throw std::runtime_error("cannot open temporary file (write)");
      }
      ++(*m_num_pairs_files);
      std::ranges::sort(buffer, [](auto const &left, auto const &right) {
        return left < right;
      });
      util::write_temporary_objects(out, m_filenames.at(*m_num_pairs_files - 1),
                                    buffer);
      util::close_temporary_file(out);
    }

  private:
    struct balanced_ram_parameters {
      uint64_t pair_count;
      uint64_t ram_budget;
    };

    std::vector<std::string> m_filenames;
    uint64_t *m_num_pairs_files;
    static auto get_balanced_ram(balanced_ram_parameters parameters)
        -> uint64_t {
      if (parameters.ram_budget < sizeof(bucket_payload_pair)) {
        throw std::runtime_error("not enough RAM available for a pair buffer");
      }
      if (parameters.pair_count == 0) {
        return sizeof(bucket_payload_pair);
      }
      uint64_t const num_pairs_per_file =
          parameters.ram_budget / sizeof(bucket_payload_pair);
      uint64_t num_temporary_files = parameters.pair_count / num_pairs_per_file;
      if (parameters.pair_count % num_pairs_per_file != 0) {
        ++num_temporary_files;
      }
      if (num_temporary_files == 0) {
        throw std::runtime_error("invalid temporary pair file count");
      }
      uint64_t balanced_num_pairs_per_temporary_file =
          parameters.pair_count / num_temporary_files;
      if (parameters.pair_count % num_temporary_files != 0) {
        ++balanced_num_pairs_per_temporary_file;
      }
      uint64_t const balanced_ram =
          balanced_num_pairs_per_temporary_file * sizeof(bucket_payload_pair);
      assert(balanced_ram <= parameters.ram_budget);

      return balanced_ram;
    }
  };

  struct temporary_files_manager {
    explicit temporary_files_manager(const std::string &dir_name)
        : m_dir_name(util::create_temporary_directory(dir_name)),
          m_used_bucket_sizes(MAX_BUCKET_SIZE) {}

    temporary_files_manager(const temporary_files_manager &) = delete;
    auto operator=(const temporary_files_manager &)
        -> temporary_files_manager & = delete;
    temporary_files_manager(temporary_files_manager &&) = delete;
    auto operator=(temporary_files_manager &&)
        -> temporary_files_manager & = delete;

    ~temporary_files_manager() {
      try {
        if (!m_dir_name.empty()) {
          remove_all_pairs_files();
          remove_all_merge_files();
          util::remove_temporary_file(get_pilots_filename());
          util::remove_temporary_directory(m_dir_name);
        }
      } catch (const std::exception &error) {
        if (std::fputs(error.what(), stderr) == EOF ||
            std::fputc('\n', stderr) == EOF) {
          std::perror("Cannot report pthash cleanup failure");
        }
      }
    }

    auto release_directory() -> std::string {
      return std::exchange(m_dir_name, {});
    }

    auto get_multifile_pairs_writer(uint64_t num_pairs, uint64_t ram)
        -> multifile_pairs_writer {
      if (ram < sizeof(bucket_payload_pair)) {
        throw std::runtime_error("not enough RAM available for a pair buffer");
      }
      uint64_t const num_pairs_per_file = ram / sizeof(bucket_payload_pair);
      uint64_t num_temporary_files = num_pairs / num_pairs_per_file;
      if (num_pairs % num_pairs_per_file != 0) {
        ++num_temporary_files;
      }
      std::vector<std::string> filenames;
      filenames.reserve(num_temporary_files);
      for (uint64_t i = 0; i < num_temporary_files; ++i) {
        filenames.emplace_back(get_pairs_filename(m_num_pairs_files + i));
      }
      return {filenames, m_num_pairs_files, num_pairs, ram};
    }

    void remove_all_pairs_files() {
      while (m_num_pairs_files > 0) {
        util::remove_temporary_file(get_pairs_filename(--m_num_pairs_files));
      }
    }

    void remove_all_merge_files() {
      for (uint64_t i = 0; i != MAX_BUCKET_SIZE; ++i) {
        if (m_used_bucket_sizes.at(i)) {
          util::remove_temporary_file(get_buckets_filename(i + 1));
          m_used_bucket_sizes.at(i) = false;
        }
      }
    }

    [[nodiscard]] auto pairs_blocks() const -> std::vector<pairs_t> {
      std::vector<pairs_t> result(m_num_pairs_files);
      for (uint64_t i = 0; i != m_num_pairs_files; ++i) {
        result.at(i).open(get_pairs_filename(i));
      }
      return result;
    };

    [[nodiscard]] auto buckets(build_configuration const &config) -> buckets_t {
      std::vector<std::string> filenames;
      filenames.reserve(MAX_BUCKET_SIZE);
      for (uint64_t bucket_size = 1; bucket_size <= MAX_BUCKET_SIZE;
           ++bucket_size) {
        filenames.emplace_back(get_buckets_filename(bucket_size));
      }
      return {filenames, config.ram, m_used_bucket_sizes};
    }

    [[nodiscard]] auto buckets_iterator() -> buckets_iterator_t {
      std::vector<std::pair<bucket_size_type, std::string>> sizes_filenames;
      for (uint64_t i = 0; i != MAX_BUCKET_SIZE; ++i) {
        if (m_used_bucket_sizes.at(i)) {
          uint64_t const bucket_size = i + 1;
          sizes_filenames.emplace_back(
              static_cast<bucket_size_type>(bucket_size),
              get_buckets_filename(bucket_size));
        }
      }
      assert(!sizes_filenames.empty());
      auto iterator = buckets_iterator_t(sizes_filenames);
      return iterator;
    }

    [[nodiscard]] auto get_pilots_filename() const -> std::string {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.pilots"
               << ".bin";
      return filename.str();
    }

  private:
    [[nodiscard]] auto get_pairs_filename(uint32_t file_id) const
        -> std::string {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.pairs" << file_id << ".bin";
      return filename.str();
    }

    [[nodiscard]] auto get_buckets_filename(bucket_size_type bucket_size) const
        -> std::string {
      std::stringstream filename;
      filename << m_dir_name << "/pthash.size"
               << static_cast<uint32_t>(bucket_size) << ".bin";
      return filename.str();
    }

    std::string m_dir_name;
    uint64_t m_num_pairs_files = 0;
    std::vector<bool> m_used_bucket_sizes;
  };

  template <typename Iterator>
  void map(Iterator keys, uint64_t num_keys, std::vector<pairs_t> &pairs_blocks,
           temporary_files_manager &tfm, build_configuration const &config) {
    auto writer = tfm.get_multifile_pairs_writer(num_keys, config.ram);
    try {
      for (uint64_t i = 0; i != num_keys; ++i, ++keys) {
        auto const &key = *keys;
        const uint64_t hash = xxhash_64::hash(key, m_seed);
        bucket_id_type bucket_id = m_bucketer.bucket(hash);
        writer.emplace_back(
            bucket_payload_pair{.bucket_id = bucket_id, .payload = hash});
      }
      writer.flush();
    } catch (std::runtime_error const &e) {
      throw e;
    }

    auto tmp = tfm.pairs_blocks();
    pairs_blocks.swap(tmp);
  }
};

/* SPRING2: single_phf with no free-slot / elias-fano mapper. */

struct single_phf {
  struct lookup_result {
    uint64_t position;
    uint8_t fingerprint;
  };

  template <typename Iterator>
  void build_in_internal_memory(Iterator keys, const uint64_t num_keys) {
    internal_memory_builder_single_phf builder;
    builder.build_from_keys(keys, num_keys);
    build(builder);
  }

  template <typename Iterator>
  void build_in_external_memory(Iterator keys, const uint64_t num_keys,
                                build_configuration const &config) {
    external_memory_builder_single_phf builder;
    builder.build_from_keys(keys, num_keys, config);
    build(builder);
  }

  template <typename Builder> void build(Builder const &builder) {
    m_seed = builder.seed();
    m_table_size = builder.table_size();
    m_bucketer = builder.bucketer();
    m_pilots.encode(builder.pilots().data(), m_bucketer.num_buckets());
  }

  [[nodiscard]] auto lookup(uint64_t key) const -> lookup_result {
    const uint64_t hash = xxhash_64::hash(key, m_seed);
    const uint64_t bucket = m_bucketer.bucket(hash);
    const uint64_t pilot = m_pilots.access(bucket);
    const uint64_t hashed_pilot = mix(pilot);
    return {
        .position = remap128(mix(hash ^ hashed_pilot), m_table_size),
        .fingerprint = static_cast<uint8_t>(hash),
    };
  }

  auto operator()(uint64_t key) const -> uint64_t {
    return lookup(key).position;
  }

  // Cache hint for a later lookup(key): touches the pilot entry only.
  void prefetch_pilot(uint64_t key) const {
    m_pilots.prefetch(m_bucketer.bucket(xxhash_64::hash(key, m_seed)));
  }

  [[nodiscard]] auto table_size() const -> uint64_t { return m_table_size; }

private:
  uint64_t m_seed = 0;
  uint64_t m_table_size = 0;
  range_bucketer m_bucketer;
  compact m_pilots;
};

} // namespace pthash

#endif
