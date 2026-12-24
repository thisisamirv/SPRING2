// Declares the BBHash-based dictionary structures and construction helpers used
// to index packed reads during reordering and encoding.

#ifndef SPRING_BITSET_DICTIONARY_H_
#define SPRING_BITSET_DICTIONARY_H_

#include "bounded_access.h"
#include "dna_utils.h"
#include "parse_utils.h"
#include "progress.h"
#include "pthash.hpp"
#include "resource/disk_manager.h"
#include "resource/memory_budget.h"
#include "thread_pool.h"
#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <ios>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace spring {

using boophf_t = pthash::single_phf;

// Pure cache hint; compilers without a prefetch builtin just skip it.
inline void prefetch_for_read(const void *address) {
#if defined(__GNUC__) || defined(__clang__)
  __builtin_prefetch(address, 0, 1);
#else
  static_cast<void>(address);
#endif
}

class bbhashdict {
public:
  // These members are the established cross-stage BBHash representation and
  // are read directly by encode/reorder callers outside this header.
  std::unique_ptr<boophf_t> bphf;
  int start{0};
  int end{0};
  uint32_t numkeys{0};
  uint32_t dict_numreads{0}; // Number of reads long enough to participate here.
  std::vector<uint32_t> startpos;
  std::vector<uint32_t> read_id;
  // Immutable after construction; rejects most non-member probes before locks.
  std::vector<uint8_t> key_fingerprints;

  [[nodiscard]] auto read_ids() const -> std::span<const uint32_t> {
    return read_id;
  }

  [[nodiscard]] auto lookup(uint64_t key) const -> uint64_t {
    if (numkeys == 0) {
      return numkeys;
    }
    const auto result = bphf->lookup(key);
    if (result.position >= numkeys ||
        spring::at(key_fingerprints,
                   static_cast<std::size_t>(result.position)) !=
            result.fingerprint) {
      return numkeys;
    }
    return result.position;
  }

  // Cache hints for a lookup(key) that will run a few probes later. They only
  // touch memory and never change what lookup() returns.
  void prefetch_lookup_pilot(uint64_t key) const {
    if (numkeys != 0) {
      bphf->prefetch_pilot(key);
    }
  }
  void prefetch_lookup_slot(uint64_t key) const {
    if (numkeys == 0) {
      return;
    }
    const auto result = bphf->lookup(key);
    if (result.position < numkeys &&
        result.position < key_fingerprints.size() &&
        result.position < empty_bin.size()) {
      prefetch_for_read(&key_fingerprints.at(result.position));
      prefetch_for_read(&empty_bin.at(result.position));
    }
  }

  // std::vector<bool> packs bits into shared words which is not safe for
  // concurrent read/write on different elements (they share the same byte).
  // Use uint8_t so each element has its own byte and threads can safely
  // access adjacent entries with different dict_locks shards. Same-bin
  // unlock/locked races still need atomic loads/stores via the helpers below.
  mutable std::vector<uint8_t> empty_bin;
  [[nodiscard]] auto is_empty_bin(uint64_t startposidx) const -> bool {
    return std::atomic_ref(
               spring::at(empty_bin, static_cast<std::size_t>(startposidx)))
               .load(std::memory_order_relaxed) != 0;
  }
  void mark_empty_bin(uint64_t startposidx) {
    std::atomic_ref(
        spring::at(empty_bin, static_cast<std::size_t>(startposidx)))
        .store(1, std::memory_order_relaxed);
  }
  void findpos(int64_t *dictidx, const uint64_t &startposidx) const;
  void remove(const int64_t *dictidx, const uint64_t &startposidx,
              int64_t read_id_to_remove);

  bbhashdict() = default;
  bbhashdict(const bbhashdict &) = delete;
  auto operator=(const bbhashdict &) -> bbhashdict & = delete;
  bbhashdict(bbhashdict &&) noexcept = default;
  auto operator=(bbhashdict &&) noexcept -> bbhashdict & = default;
  ~bbhashdict() = default;
};

namespace detail {

inline void install_external_mphf_disk_write_guard() {
  static const bool installed = [] {
    pthash::util::set_temporary_disk_write_guard(
        [](std::ostream &output, const std::filesystem::path &path,
           const std::string_view bytes) {
          write_disk_bytes(output, path, bytes);
        });
    return true;
  }();
  static_cast<void>(installed);
}

struct external_mphf_ram_request {
  uint64_t default_limit;
  uint64_t available_memory;
  int num_dictionaries;
};

inline auto external_mphf_ram_limit(const external_mphf_ram_request &request)
    -> uint64_t {
  constexpr uint64_t kUnknownMemoryLimit = 64ULL << 20U;
  const uint64_t per_builder =
      request.available_memory == 0
          ? kUnknownMemoryLimit
          : request.available_memory / 2U /
                static_cast<uint64_t>(request.num_dictionaries);
  return std::min(request.default_limit, per_builder);
}

struct thread_range {
  uint64_t begin;
  uint64_t end;
};

inline auto split_thread_range(const uint64_t item_count, const int thread_id,
                               const int thread_count) -> thread_range {
  thread_range range{};
  range.begin = static_cast<uint64_t>(thread_id) * item_count / thread_count;
  range.end = static_cast<uint64_t>(thread_id + 1) * item_count / thread_count;
  if (thread_id == thread_count - 1) {
    range.end = item_count;
  }
  return range;
}

inline auto valid_bucket_range(const bbhashdict &dictionary,
                               const int64_t *dictidx) -> bool {
  const std::span<const int64_t, 2> range(dictidx, 2);
  // dictidx[1] <= dictidx[0] covers both empty ranges (==) and inverted ones
  // (<).  An empty range means the bucket has no live elements; the tail
  // marker at dictidx[0] must not be used as a read index.
  if (spring::at(range, 0) < 0 ||
      spring::at(range, 1) <= spring::at(range, 0)) {
    return false;
  }

  const auto begin = static_cast<uint64_t>(spring::at(range, 0));
  const auto end = static_cast<uint64_t>(spring::at(range, 1));
  return begin < dictionary.dict_numreads && end <= dictionary.dict_numreads;
}

inline constexpr uint64_t kOddBitMask = 0x5555555555555555ULL;

inline void apply_bisulfite_depleted_key_mask(uint64_t &key,
                                              const char depleted_base) {
  if (depleted_base == 'C') {
    key &= ~((key >> 1U) & kOddBitMask);
  } else if (depleted_base == 'G') {
    key &= ~((~key >> 1U) & kOddBitMask);
  }
}

struct dictionary_key_settings {
  int start_base;
  uint32_t read_count;
  int bits_per_base;
  uint32_t stream0_read_count;
};

template <size_t bitset_size>
void compute_dictionary_keys(std::bitset<bitset_size> *read_bits,
                             const std::bitset<bitset_size> &index_mask,
                             const dictionary_key_settings &settings,
                             uint64_t *dictionary_keys,
                             std::span<const char, 2> depleted_base_by_stream) {
  const std::bitset<bitset_size> local_index_mask = index_mask;
  const uint32_t local_read_count = settings.read_count;
  const int local_bits_per_base = settings.bits_per_base;
  const int local_start_base = settings.start_base;
  const uint32_t local_stream0_read_count = settings.stream0_read_count;
  const char depleted0 = spring::at(depleted_base_by_stream, 0);
  const char depleted1 = spring::at(depleted_base_by_stream, 1);
  const std::span<std::bitset<bitset_size>> local_read_bits(read_bits,
                                                            local_read_count);
  const std::span<uint64_t> local_dictionary_keys(dictionary_keys,
                                                  local_read_count);
  parallel_for(
      0, static_cast<int64_t>(local_read_count), [&](int64_t read_index) {
        const auto local_index = static_cast<std::size_t>(read_index);
        std::bitset<bitset_size> masked_read_bits =
            spring::at(local_read_bits, local_index) & local_index_mask;
        uint64_t key =
            (masked_read_bits >> (local_bits_per_base * local_start_base))
                .to_ullong();
        const char depleted_base =
            std::cmp_less(read_index, local_stream0_read_count) ? depleted0
                                                                : depleted1;
        apply_bisulfite_depleted_key_mask(key, depleted_base);
        spring::at(local_dictionary_keys, local_index) = key;
      });
}

inline auto compact_dictionary_keys(std::span<uint64_t> keys,
                                    std::span<const uint16_t> lengths,
                                    const int dictionary_end) -> uint32_t {
  const auto read_count = keys.size();
  uint32_t eligible_read_count = 0;
  for (uint32_t read_index = 0; read_index < read_count; read_index++) {
    if (std::cmp_greater(spring::at(lengths, read_index), dictionary_end)) {
      spring::at(keys, eligible_read_count) = spring::at(keys, read_index);
      eligible_read_count++;
    }
  }

  return eligible_read_count;
}

inline void merge_sorted_key_ranges(const uint64_t *source_keys,
                                    uint64_t *destination_keys,
                                    const uint64_t left_begin,
                                    const uint64_t left_end,
                                    const uint64_t right_end) {
  const std::span<const uint64_t> source(source_keys,
                                         static_cast<std::size_t>(right_end));
  const std::span<uint64_t> destination(destination_keys,
                                        static_cast<std::size_t>(right_end));
  std::ranges::merge(
      source.subspan(static_cast<std::size_t>(left_begin),
                     static_cast<std::size_t>(left_end - left_begin)),
      source.subspan(static_cast<std::size_t>(left_end),
                     static_cast<std::size_t>(right_end - left_end)),
      destination
          .subspan(static_cast<std::size_t>(left_begin),
                   static_cast<std::size_t>(right_end - left_begin))
          .begin());
}

inline auto sort_and_deduplicate_keys(uint64_t *dictionary_keys,
                                      const uint32_t key_count) -> uint32_t {
  std::span<uint64_t> keys(dictionary_keys, key_count);
  if (key_count < 2) {
    return key_count;
  }

  // Honour the caller's -t budget; chunks beyond it would only add merge work.
  const int chunk_count = static_cast<int>(std::max<int64_t>(
      1, std::min<int64_t>(ScopedParallelThreadBudget::current(), key_count)));
  if (chunk_count == 1) {
    std::ranges::sort(keys);
  } else {
    std::vector<uint64_t> scratch(key_count);
    std::vector<uint64_t> chunk_boundaries(static_cast<size_t>(chunk_count) +
                                           1);
    for (int chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
      spring::at(chunk_boundaries, static_cast<std::size_t>(chunk_index)) =
          split_thread_range(key_count, chunk_index, chunk_count).begin;
    }
    spring::at(chunk_boundaries, static_cast<std::size_t>(chunk_count)) =
        key_count;
    // One task per chunk: the default 4096-item grain would run all of them on
    // a single thread, since there are only a handful of chunks.
    parallel_for(
        0, chunk_count, chunk_count,
        [&](int64_t chunk_index) {
          const auto chunk = static_cast<std::size_t>(chunk_index);
          const uint64_t begin = spring::at(chunk_boundaries, chunk);
          const uint64_t end = spring::at(chunk_boundaries, chunk + 1);
          if (begin < end) {
            std::ranges::sort(
                keys.subspan(static_cast<std::size_t>(begin),
                             static_cast<std::size_t>(end - begin)));
          }
        },
        1);

    uint64_t *source_keys = dictionary_keys;
    uint64_t *destination_keys = scratch.data();
    for (int merge_width = 1; merge_width < chunk_count; merge_width *= 2) {
      const int merge_count =
          (chunk_count + (2 * merge_width) - 1) / (2 * merge_width);
      parallel_for(
          0, merge_count, merge_count,
          [&](int64_t merge_index) {
            const int left_chunk =
                static_cast<int>(merge_index) * 2 * merge_width;
            const int middle_chunk =
                std::min(left_chunk + merge_width, chunk_count);
            const int right_chunk =
                std::min(left_chunk + (2 * merge_width), chunk_count);
            const auto left = static_cast<std::size_t>(left_chunk);
            const auto middle = static_cast<std::size_t>(middle_chunk);
            const auto right = static_cast<std::size_t>(right_chunk);
            const uint64_t left_begin = spring::at(chunk_boundaries, left);
            const uint64_t middle_end = spring::at(chunk_boundaries, middle);
            const uint64_t right_end = spring::at(chunk_boundaries, right);
            if (middle_chunk == right_chunk) {
              const std::span<const uint64_t> source(source_keys, key_count);
              const std::span<uint64_t> destination(destination_keys,
                                                    key_count);
              std::ranges::copy(
                  source.subspan(
                      static_cast<std::size_t>(left_begin),
                      static_cast<std::size_t>(right_end - left_begin)),
                  destination
                      .subspan(static_cast<std::size_t>(left_begin),
                               static_cast<std::size_t>(right_end - left_begin))
                      .begin());
            } else {
              merge_sorted_key_ranges(source_keys, destination_keys, left_begin,
                                      middle_end, right_end);
            }
          },
          1);
      std::swap(source_keys, destination_keys);
    }

    if (source_keys != dictionary_keys) {
      const std::span<const uint64_t> source(source_keys, key_count);
      std::ranges::copy(source, keys.begin());
    }
  }

  uint32_t unique_key_index = 0;
  for (uint32_t key_index = 1; key_index < key_count; key_index++) {
    if (spring::at(keys, key_index) != spring::at(keys, unique_key_index)) {
      ++unique_key_index;
      spring::at(keys, unique_key_index) = spring::at(keys, key_index);
    }
  }

  return unique_key_index + 1;
}

inline auto compute_hash_values(const bbhashdict &dictionary,
                                std::span<const uint64_t> keys,
                                const int dict_index) -> std::vector<uint64_t> {
  const auto key_count = keys.size();
  std::vector<uint64_t> hash_values(static_cast<size_t>(key_count), 0);
  if (key_count == 0) {
    return hash_values;
  }

  const bbhashdict *local_dictionary = &dictionary;
  const std::span<const uint64_t> local_keys(keys);
  const std::span<uint64_t> local_hash_values(hash_values);
  parallel_for(0, static_cast<int64_t>(key_count), [&](int64_t key_index) {
    const auto index = static_cast<std::size_t>(key_index);
    spring::at(local_hash_values, index) =
        (*local_dictionary->bphf)(spring::at(local_keys, index));
  });

  for (uint32_t key_index = 0; key_index < key_count; key_index++) {
    if (spring::at(hash_values, key_index) >= dictionary.numkeys) {
      SPRING_LOG_DEBUG(
          "block_id=dict-hash-compute:" + std::to_string(dict_index) +
          ", hash out-of-range: expected_bytes=" +
          std::to_string(dictionary.numkeys) + ", actual_bytes=" +
          std::to_string(spring::at(hash_values, key_index)) +
          ", index=" + std::to_string(key_index));
    }
  }
  return hash_values;
}

inline void count_bucket_sizes(bbhashdict &dictionary,
                               const std::vector<uint64_t> &hash_values,
                               const int dict_index) {
  bbhashdict *local_dictionary = &dictionary;
  const std::vector<uint64_t> *local_hash_values = &hash_values;
  uint32_t *const startpos_raw = dictionary.startpos.data();
  const std::span<uint32_t> startpos(
      startpos_raw, static_cast<std::size_t>(dictionary.numkeys) + 1);
  parallel_for(
      0, static_cast<int64_t>(local_hash_values->size()),
      [&](int64_t hash_index) {
        const uint64_t current_hash = spring::at(
            *local_hash_values, static_cast<std::size_t>(hash_index));
        if (current_hash >= local_dictionary->numkeys) {
          SPRING_LOG_DEBUG(
              "block_id=dict-bucket-count:" + std::to_string(dict_index) +
              ", hash out-of-range: expected_bytes=" +
              std::to_string(local_dictionary->numkeys) +
              ", actual_bytes=" + std::to_string(current_hash) +
              ", index=" + std::to_string(hash_index));
        } else {
          std::atomic_ref<uint32_t>(
              spring::at(startpos, static_cast<std::size_t>(current_hash + 1)))
              .fetch_add(1, std::memory_order_relaxed);
        }
      });
}

inline void finalize_bucket_offsets(bbhashdict &dictionary) {
  dictionary.empty_bin.assign(dictionary.numkeys, 0);
  const bbhashdict *local_dictionary = &dictionary;
  const std::span<uint32_t> startpos(
      dictionary.startpos.data(),
      static_cast<std::size_t>(dictionary.numkeys) + 1);
  const std::span<uint8_t> empty_bin(dictionary.empty_bin);

  parallel_for(0, static_cast<int64_t>(local_dictionary->numkeys),
               [&](int64_t key_index) {
                 const auto index = static_cast<std::size_t>(key_index);
                 if (spring::at(startpos, index + 1) == 0) {
                   spring::at(empty_bin, index) = 1;
                 }
               });

  // Prefix-sum counts at startpos[1..numkeys] into cumulative ends. Must
  // include startpos[numkeys] so bucket_starts[numkeys] (used to sort the last
  // bucket) is the total dict_numreads, not the raw last-bucket count.
  // Serial on purpose: a parallel prefix over numkeys is not worthwhile.
  const uint32_t scan_length = local_dictionary->numkeys;
  uint32_t running_sum = 0;
  for (uint32_t key_index = 1; key_index <= scan_length; ++key_index) {
    running_sum += spring::at(startpos, key_index);
    spring::at(startpos, key_index) = running_sum;
  }
}

struct bucket_population_settings {
  int dict_index;
  uint32_t numreads;
};

inline void
populate_bucket_read_ids(bbhashdict &dictionary, const uint16_t *read_lengths,
                         const std::vector<uint64_t> &hash_values,
                         const bucket_population_settings &settings) {
  const auto [dict_index, numreads] = settings;
  // BBHash consumes this storage as a contiguous native array.
  dictionary.read_id.assign(dictionary.dict_numreads, 0);

  // Save bucket starts so we can sort each populated bucket range after
  // parallel placement and preserve ascending read-id order.
  std::vector<uint32_t> bucket_starts(static_cast<size_t>(dictionary.numkeys) +
                                      1);
  const std::span<const uint16_t> read_length_values(read_lengths, numreads);
  const std::span<const uint64_t> hash_value_span(hash_values);
  const std::span<uint32_t> startpos(
      dictionary.startpos.data(),
      static_cast<std::size_t>(dictionary.numkeys) + 1);
  std::copy_n(dictionary.startpos.data(), dictionary.numkeys + 1,
              bucket_starts.begin());

  std::vector<uint32_t> eligible_read_ids;
  eligible_read_ids.reserve(dictionary.dict_numreads);
  for (uint32_t read_index = 0; read_index < numreads; read_index++) {
    if (std::cmp_greater(spring::at(read_length_values, read_index),
                         dictionary.end)) {
      eligible_read_ids.push_back(read_index);
    }
  }

  const uint32_t usable_count =
      std::min<uint32_t>(static_cast<uint32_t>(hash_values.size()),
                         static_cast<uint32_t>(eligible_read_ids.size()));

  bbhashdict *local_dictionary = &dictionary;
  const std::span<const uint32_t> local_eligible_read_ids(eligible_read_ids);
  const std::span<uint32_t> read_ids(dictionary.read_id.data(),
                                     dictionary.dict_numreads);

  parallel_for(0, static_cast<int64_t>(usable_count), [&](int64_t hash_index) {
    const auto hash_position = static_cast<std::size_t>(hash_index);
    const uint64_t current_hash = spring::at(hash_value_span, hash_position);
    if (current_hash >= local_dictionary->numkeys) {
      SPRING_LOG_DEBUG(
          "block_id=dict-bucket-populate:" + std::to_string(dict_index) +
          ", hash out-of-range: expected_bytes=" +
          std::to_string(local_dictionary->numkeys) +
          ", actual_bytes=" + std::to_string(current_hash) +
          ", index=" + std::to_string(hash_index));
      return;
    }

    const uint32_t insert_index =
        std::atomic_ref<uint32_t>(
            spring::at(startpos, static_cast<std::size_t>(current_hash)))
            .fetch_add(1, std::memory_order_relaxed);

    spring::at(read_ids, static_cast<std::size_t>(insert_index)) =
        spring::at(local_eligible_read_ids, hash_position);
  });

  if (usable_count < static_cast<uint32_t>(hash_values.size())) {
    SPRING_LOG_DEBUG(
        "block_id=dict-bucket-populate:" + std::to_string(dict_index) +
        ", exhausted source reads: expected_bytes=" +
        std::to_string(hash_values.size()) +
        ", actual_bytes=" + std::to_string(usable_count));
  }

  const std::span<const uint32_t> bucket_start_values(bucket_starts);
  parallel_for(0, static_cast<int64_t>(local_dictionary->numkeys),
               [&](int64_t bucket_index) {
                 const auto index = static_cast<std::size_t>(bucket_index);
                 const uint32_t begin = spring::at(bucket_start_values, index);
                 const uint32_t end =
                     spring::at(bucket_start_values, index + 1);
                 if (end > begin + 1) {
                   std::ranges::sort(
                       read_ids.subspan(static_cast<std::size_t>(begin),
                                        static_cast<std::size_t>(end - begin)));
                 }
               });
}

inline void restore_bucket_starts(bbhashdict &dictionary) {
  const std::span<uint32_t> startpos(
      dictionary.startpos.data(),
      static_cast<std::size_t>(dictionary.numkeys) + 1);
  for (int64_t key_index = dictionary.numkeys; key_index >= 1; key_index--) {
    const auto index = static_cast<std::size_t>(key_index);
    spring::at(startpos, index) = spring::at(startpos, index - 1);
  }
  spring::at(startpos, 0) = 0;
}

} // namespace detail

template <size_t bitset_size>
void stringtobitset(const std::string &sequence, const uint16_t readlen,
                    std::bitset<bitset_size> &packed_bits,
                    const std::bitset<bitset_size> *const *basemask) {
  const std::span<const std::bitset<bitset_size> *const> mask_rows(basemask,
                                                                   readlen);
  for (uint16_t i = 0; i < readlen; ++i) {
    const auto index = static_cast<std::size_t>(i);
    const auto upper =
        static_cast<unsigned char>(dna_ascii_upper(sequence.at(index)));
    // Uppercase ACGTN are < 128, so both 128- and 256-wide basemask tables are
    // safe. Reject high-bit / non-DNA before indexing.
    if (upper >= 128 || (upper != 'A' && upper != 'C' && upper != 'G' &&
                         upper != 'T' && upper != 'N')) {
      throw std::runtime_error(std::string("Invalid DNA base '") +
                               sequence.at(index) +
                               "' while packing bitset (expected ACGTN)");
    }
    const std::span<const std::bitset<bitset_size>> base_masks(
        spring::at(mask_rows, index), 256);
    packed_bits |= spring::at(base_masks, upper);
  }
}

template <size_t bitset_size>
void generateindexmasks(std::span<std::bitset<bitset_size>> masks,
                        std::span<const bbhashdict> dictionaries, int bpb) {
  const auto numdict = static_cast<int>(masks.size());
  for (int j = 0; j < numdict; j++) {
    spring::at(masks, static_cast<std::size_t>(j)).reset();
  }
  for (int j = 0; j < numdict; j++) {
    for (int i =
             bpb * spring::at(dictionaries, static_cast<std::size_t>(j)).start;
         i <
         bpb * (spring::at(dictionaries, static_cast<std::size_t>(j)).end + 1);
         i++) {
      spring::at(masks, static_cast<std::size_t>(j))
          .set(static_cast<std::size_t>(i));
    }
  }
}

struct dictionary_construction_settings {
  int numdict = 0;
  uint32_t numreads = 0;
  int bpb = 0;
  std::span<const char, 2> depleted_base_by_stream;
  uint32_t stream0_read_count = 0;
  bool use_external_mphf = false;
  std::string mphf_tmp_dir;
  uint64_t available_memory_bytes = 0;
};

template <size_t bitset_size>
void constructdictionary(std::bitset<bitset_size> *read, bbhashdict *dict,
                         uint16_t *read_lengths,
                         const dictionary_construction_settings &settings) {
  const int numdict = settings.numdict;
  const uint32_t numreads = settings.numreads;
  const int bpb = settings.bpb;
  const std::span<const char, 2> depleted_base_by_stream =
      settings.depleted_base_by_stream;
  const uint32_t stream0_read_count = settings.stream0_read_count;
  const bool use_external_mphf = settings.use_external_mphf;
  const std::string &mphf_tmp_dir = settings.mphf_tmp_dir;
  auto format_seconds = [](const std::chrono::steady_clock::duration &value) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3)
           << std::chrono::duration<double>(value).count();
    return stream.str();
  };

  std::vector<std::bitset<bitset_size>> index_masks(
      static_cast<size_t>(numdict));
  const std::span<std::bitset<bitset_size>> index_mask_span(index_masks);
  const std::span<std::bitset<bitset_size>> reads(
      read, static_cast<std::size_t>(numreads));
  const std::span<bbhashdict> dictionaries(dict,
                                           static_cast<std::size_t>(numdict));
  const std::span<const uint16_t> read_length_values(
      read_lengths, static_cast<std::size_t>(numreads));
  generateindexmasks<bitset_size>(index_masks, dictionaries, bpb);

  // The dictionaries are independent, and each one is dominated by a serial
  // MPHF build, so they are built side by side. Plain threads are used because
  // a nested parallel_for on a pool worker would spawn extra threads anyway.
  const auto build_dictionary = [&](const int dict_index) -> void {
    bbhashdict &current_dict =
        spring::at(dictionaries, static_cast<std::size_t>(dict_index));
    std::vector<uint64_t> dictionary_keys(numreads, 0);
    uint64_t *dictionary_keys_data = dictionary_keys.data();

    detail::compute_dictionary_keys<bitset_size>(
        read, spring::at(index_mask_span, static_cast<std::size_t>(dict_index)),
        {
            .start_base = current_dict.start,
            .read_count = numreads,
            .bits_per_base = bpb,
            .stream0_read_count = stream0_read_count,
        },
        dictionary_keys_data, depleted_base_by_stream);

    // Keep only reads that are long enough for this dictionary.
    current_dict.dict_numreads = detail::compact_dictionary_keys(
        dictionary_keys, read_length_values, current_dict.end);

    // Preserve compacted key order for read-id bucket population after MPHF
    // build, while dictionary_keys_data is sorted/deduplicated for MPHF input.
    std::vector<uint64_t> compacted_keys;
    const std::span<const uint64_t> compacted_key_span(
        dictionary_keys_data, current_dict.dict_numreads);
    compacted_keys.assign(compacted_key_span.begin(), compacted_key_span.end());

    current_dict.numkeys = detail::sort_and_deduplicate_keys(
        dictionary_keys_data, current_dict.dict_numreads);

    if (current_dict.numkeys == 0) {
      current_dict.bphf.reset();
      current_dict.key_fingerprints.clear();
      current_dict.startpos.assign(1, 0);
      current_dict.read_id.clear();
      return;
    }

    SPRING_LOG_INFO(std::string("Dictionary ") +
                    std::to_string(dict_index + 1) + " of " +
                    std::to_string(numdict) + ": Building MPHF for " +
                    format_uint_with_commas(current_dict.numkeys) + " keys...");
    current_dict.bphf = std::make_unique<boophf_t>();
    const uint32_t unique_key_count = current_dict.numkeys;
    SPRING_LOG_INFO("  Building MPHF...");
    // The pthash external-memory builder is designed for large key sets.
    // For small sets, the internal builder is both faster and more reliable.
    constexpr uint64_t kExternalMphfMinKeys = 1'000'000;
    const bool use_external = use_external_mphf && !mphf_tmp_dir.empty() &&
                              current_dict.numkeys >= kExternalMphfMinKeys;
    const auto mphf_build_start = std::chrono::steady_clock::now();
    if (use_external) {
      detail::install_external_mphf_disk_write_guard();
      pthash::build_configuration config;
      config.tmp_dir = mphf_tmp_dir;
      config.ram = detail::external_mphf_ram_limit({
          .default_limit = config.ram,
          .available_memory = settings.available_memory_bytes,
          .num_dictionaries = numdict,
      });
      current_dict.bphf->build_in_external_memory(dictionary_keys_data,
                                                  current_dict.numkeys, config);
    } else {
      current_dict.bphf->build_in_internal_memory(dictionary_keys_data,
                                                  current_dict.numkeys);
    }
    const auto mphf_build_end = std::chrono::steady_clock::now();
    current_dict.numkeys =
        static_cast<uint32_t>(current_dict.bphf->table_size());
    current_dict.key_fingerprints.assign(current_dict.numkeys, 0);
    const std::span<const uint64_t> key_values(dictionary_keys_data,
                                               unique_key_count);
    const std::span<uint8_t> fingerprints(current_dict.key_fingerprints);
    parallel_for(
        0, static_cast<int64_t>(unique_key_count), [&](int64_t key_index) {
          const auto index = static_cast<std::size_t>(key_index);
          const auto result =
              current_dict.bphf->lookup(spring::at(key_values, index));
          spring::at(fingerprints, static_cast<std::size_t>(result.position)) =
              result.fingerprint;
        });
    // table_size() is MPHF bucket slots (often slightly above key count), not
    // a wall-clock — older "Done. (T=…)" wording looked like a multi-million
    // second timer.
    SPRING_LOG_INFO("  MPHF ready (table_size=" +
                    format_uint_with_commas(current_dict.numkeys) + ")");
    SPRING_LOG_INFO("  MPHF build time: " +
                    format_seconds(mphf_build_end - mphf_build_start) + " s");

    SPRING_LOG_INFO("  Computing hash values in memory...");
    const auto hash_pass_start = std::chrono::steady_clock::now();
    const std::vector<uint64_t> hash_values =
        detail::compute_hash_values(current_dict, compacted_keys, dict_index);
    const auto hash_pass_end = std::chrono::steady_clock::now();
    SPRING_LOG_INFO("  Hash pass time: " +
                    format_seconds(hash_pass_end - hash_pass_start) + " s");

    // BBHash requires numkeys + 1 contiguous cumulative offsets.
    current_dict.startpos.assign(
        static_cast<std::size_t>(current_dict.numkeys) + 1, 0);
    detail::count_bucket_sizes(current_dict, hash_values, dict_index);
    detail::finalize_bucket_offsets(current_dict);
    detail::populate_bucket_read_ids(
        current_dict, read_lengths, hash_values,
        {.dict_index = dict_index, .numreads = numreads});
    detail::restore_bucket_starts(current_dict);
  };

  // The builders run on plain std::jthreads, which start with a fresh
  // thread-local budget; hand each its share of the caller's -t value so -t 1
  // stays single-threaded and larger values are not exceeded.
  const int thread_budget = ScopedParallelThreadBudget::current();
  const int builder_count = std::min(numdict, thread_budget);
  ScopedThreadStackReservation builder_stacks;
  const bool use_parallel_builders =
      builder_count > 1 &&
      builder_stacks.try_reserve(static_cast<std::size_t>(builder_count));
  if (!use_parallel_builders) {
    if (builder_count > 1) {
      Logger::log_warning(
          "Insufficient memory for dictionary-builder stacks; building "
          "dictionaries serially.");
    }
    for (int dict_index = 0; dict_index < numdict; dict_index++) {
      build_dictionary(dict_index);
    }
  } else {
    const int per_builder_budget = std::max(1, thread_budget / builder_count);
    std::vector<std::exception_ptr> failures(static_cast<std::size_t>(numdict));
    std::atomic<int> next_dictionary{0};
    {
      std::vector<std::jthread> builders;
      builders.reserve(static_cast<std::size_t>(builder_count));
      for (int worker_index = 0; worker_index < builder_count; worker_index++) {
        builders.emplace_back([&]() -> void {
          const ScopedParallelThreadBudget budget(per_builder_budget);
          const ScopedWorkerThreadMark worker_mark;
          for (;;) {
            const int dict_index =
                next_dictionary.fetch_add(1, std::memory_order_relaxed);
            if (dict_index >= numdict) {
              return;
            }
            try {
              build_dictionary(dict_index);
            } catch (...) {
              failures.at(static_cast<std::size_t>(dict_index)) =
                  std::current_exception();
            }
          }
        });
      }
    }
    for (const std::exception_ptr &failure : failures) {
      if (failure) {
        std::rethrow_exception(failure);
      }
    }
  }

  SPRING_LOG_INFO("  Dictionary finalization done.");
}

template <size_t bitset_size>
void generatemasks(std::bitset<bitset_size> **mask, const int max_readlen,
                   const int bpb) {
  const auto row_count = static_cast<std::size_t>(max_readlen);
  const std::span<std::bitset<bitset_size> *> mask_rows(mask, row_count);
  // Zero trailing positions so shifted reads can be compared consistently.
  for (int i = 0; i < max_readlen; i++) {
    auto row = std::span<std::bitset<bitset_size>>(
        spring::at(mask_rows, static_cast<std::size_t>(i)), row_count);
    for (int j = 0; j < max_readlen; j++) {
      spring::at(row, static_cast<std::size_t>(j)).reset();
      for (int k = bpb * i; k < (bpb * max_readlen) - (bpb * j); k++) {
        spring::at(row, static_cast<std::size_t>(j))
            .set(static_cast<std::size_t>(k));
      }
    }
  }
}

template <size_t bitset_size>
void chartobitset(const char *sequence, const int readlen,
                  std::bitset<bitset_size> &packed_bits,
                  const std::bitset<bitset_size> *const *basemask) {
  packed_bits.reset();
  const std::span<const char> bases(sequence,
                                    static_cast<std::size_t>(readlen));
  const std::span<const std::bitset<bitset_size> *const> mask_rows(
      basemask, static_cast<std::size_t>(readlen));
  for (int i = 0; i < readlen; i++) {
    const auto index = static_cast<std::size_t>(i);
    const auto upper =
        static_cast<unsigned char>(dna_ascii_upper(spring::at(bases, index)));
    // Match stringtobitset: uppercase then reject before indexing so both
    // 128- and 256-wide basemask tables stay in-bounds.
    if (upper >= 128 || (upper != 'A' && upper != 'C' && upper != 'G' &&
                         upper != 'T' && upper != 'N')) {
      throw std::runtime_error(std::string("Invalid DNA base '") +
                               spring::at(bases, index) +
                               "' while packing bitset (expected ACGTN)");
    }
    const std::span<const std::bitset<bitset_size>> base_masks(
        spring::at(mask_rows, index), 256);
    packed_bits |= spring::at(base_masks, upper);
  }
}

} // namespace spring

#endif // SPRING_BITSET_DICTIONARY_H_
