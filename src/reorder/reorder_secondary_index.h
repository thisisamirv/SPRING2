// Bit-sliced exact Hamming filtering for crowded short-read reorder buckets.

#ifndef SPRING_REORDER_SECONDARY_INDEX_H_
#define SPRING_REORDER_SECONDARY_INDEX_H_

#include "bitset_dictionary.h"
#include "params.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace spring::detail {

static_assert(THRESH_REORDER == 4);
inline constexpr std::size_t kSecondaryWordBits =
    std::numeric_limits<uint64_t>::digits;
inline constexpr std::size_t kSecondaryGroupReads =
    kSecondaryWordBits * kSecondaryWordBits;

class ReorderSecondaryBucket {
public:
  // Every bit omitted from indexed_bits must also be omitted from find's mask.
  ReorderSecondaryBucket(std::span<const uint32_t> ids,
                         std::span<const std::bitset<kSecondaryWordBits>> reads,
                         uint64_t indexed_bits = ~uint64_t{0})
      : ids_(ids.begin(), ids.end()),
        plane_count_(static_cast<std::size_t>(std::popcount(indexed_bits))),
        planes_(((ids.size() + kSecondaryWordBits - 1) / kSecondaryWordBits) *
                plane_count_),
        active_((ids.size() + kSecondaryWordBits - 1) / kSecondaryWordBits,
                std::numeric_limits<uint64_t>::max()),
        nonempty_((active_.size() + kSecondaryWordBits - 1) /
                      kSecondaryWordBits,
                  std::numeric_limits<uint64_t>::max()) {
    if (ids_.size() % kSecondaryWordBits != 0) {
      active_.back() = (uint64_t{1} << (ids_.size() % kSecondaryWordBits)) - 1;
    }
    if (active_.size() % kSecondaryWordBits != 0) {
      nonempty_.back() =
          (uint64_t{1} << (active_.size() % kSecondaryWordBits)) - 1;
    }
    uint64_t remaining_bits = indexed_bits;
    std::size_t plane = 0;
    while (remaining_bits != 0) {
      const auto bit =
          static_cast<std::size_t>(std::countr_zero(remaining_bits));
      plane_for_bit_[bit] = static_cast<uint8_t>(plane++);
      remaining_bits &= remaining_bits - 1;
    }
    for (std::size_t i = 0; i < ids_.size(); ++i) {
      uint64_t value = reads[ids_[i]].to_ullong() & indexed_bits;
      while (value != 0) {
        const auto bit = static_cast<std::size_t>(std::countr_zero(value));
        planes_[(i / kSecondaryWordBits) * plane_count_ +
                plane_for_bit_[bit]] |= uint64_t{1} << (i % kSecondaryWordBits);
        value &= value - 1;
      }
    }
  }

  void erase(uint32_t read_id) {
    const auto found = std::lower_bound(ids_.begin(), ids_.end(), read_id);
    if (found == ids_.end() || *found != read_id) {
      return;
    }
    const auto position = static_cast<std::size_t>(found - ids_.begin());
    const auto block = position / kSecondaryWordBits;
    const uint64_t removed = uint64_t{1} << (position % kSecondaryWordBits);
    const uint64_t previous =
        std::atomic_ref(active_[block])
            .fetch_and(~removed, std::memory_order_relaxed);
    if ((previous & ~removed) == 0) {
      std::atomic_ref(nonempty_[block / kSecondaryWordBits])
          .fetch_and(~(uint64_t{1} << (block % kSecondaryWordBits)),
                     std::memory_order_relaxed);
    }
  }

  template <typename Callback>
  auto find(uint64_t ref, uint64_t mask, uint32_t first_id, uint32_t last_id,
            Callback &&accept) const -> bool {
    const auto first = std::lower_bound(ids_.begin(), ids_.end(), first_id);
    const auto last = std::upper_bound(first, ids_.end(), last_id);
    if (first == last) {
      return false;
    }
    const auto begin = static_cast<std::size_t>(first - ids_.begin());
    const auto end = static_cast<std::size_t>(last - ids_.begin());
    const std::size_t first_block = begin / kSecondaryWordBits;
    std::size_t block = (end - 1) / kSecondaryWordBits;
    while (true) {
      const auto group = block / kSecondaryWordBits;
      uint64_t available_blocks =
          std::atomic_ref(nonempty_[group]).load(std::memory_order_relaxed) &
          (std::numeric_limits<uint64_t>::max() >>
           (kSecondaryWordBits - 1 - block % kSecondaryWordBits));
      if (group == first_block / kSecondaryWordBits) {
        available_blocks &= std::numeric_limits<uint64_t>::max()
                            << (first_block % kSecondaryWordBits);
      }
      if (available_blocks == 0) {
        if (group == first_block / kSecondaryWordBits) {
          break;
        }
        block = group * kSecondaryWordBits - 1;
        continue;
      }
      block = group * kSecondaryWordBits + kSecondaryWordBits - 1 -
              static_cast<std::size_t>(std::countl_zero(available_blocks));
      uint64_t eligible =
          std::atomic_ref(active_[block]).load(std::memory_order_relaxed);
      if (block == first_block) {
        eligible &= std::numeric_limits<uint64_t>::max()
                    << (begin % kSecondaryWordBits);
      }
      if (block == (end - 1) / kSecondaryWordBits &&
          end % kSecondaryWordBits != 0) {
        eligible &= (uint64_t{1} << (end % kSecondaryWordBits)) - 1;
      }
      uint64_t low = 0;
      uint64_t middle = 0;
      uint64_t high = 0;
      const auto filter = [&](const auto &plane_value) {
        uint64_t bits = mask;
        while (bits != 0 && eligible != 0) {
          const auto bit = static_cast<std::size_t>(std::countr_zero(bits));
          uint64_t difference = plane_value(bit);
          if ((ref & (uint64_t{1} << bit)) != 0) {
            difference = ~difference;
          }
          const uint64_t carry_low = low & difference;
          low ^= difference;
          const uint64_t carry_middle = middle & carry_low;
          middle ^= carry_low;
          const uint64_t overflow = high & carry_middle;
          high ^= carry_middle;
          eligible &= ~(overflow | (high & (middle | low)));
          bits &= bits - 1;
        }
      };
      if (plane_count_ == kSecondaryWordBits) {
        filter([&](std::size_t bit) {
          return planes_[block * kSecondaryWordBits + bit];
        });
      } else {
        filter([&](std::size_t bit) {
          return planes_[block * plane_count_ + plane_for_bit_[bit]];
        });
      }
      while (eligible != 0) {
        const auto bit = kSecondaryWordBits - 1 -
                         static_cast<std::size_t>(std::countl_zero(eligible));
        if (accept(ids_[block * kSecondaryWordBits + bit])) {
          return true;
        }
        eligible &= ~std::bit_floor(eligible);
      }
      if (block == first_block) {
        break;
      }
      --block;
    }
    return false;
  }

private:
  std::vector<uint32_t> ids_;
  std::array<uint8_t, kSecondaryWordBits> plane_for_bit_{};
  std::size_t plane_count_ = 0;
  std::vector<uint64_t> planes_;
  mutable std::vector<uint64_t> active_;
  mutable std::vector<uint64_t> nonempty_;
};

class ReorderSecondaryIndex {
public:
  void build(const bbhashdict &dictionary,
             std::span<const std::bitset<kSecondaryWordBits>> reads,
             uint64_t &budget, uint64_t indexed_bits = ~uint64_t{0}) {
    constexpr uint64_t kMinReadsPerKey = 8;
    constexpr uint32_t kMinBucketSize = 64;
    if (dictionary.numkeys == 0 ||
        dictionary.dict_numreads / dictionary.numkeys < kMinReadsPerKey) {
      return;
    }
    const uint64_t metadata_bytes =
        static_cast<uint64_t>(dictionary.numkeys) *
        sizeof(std::unique_ptr<ReorderSecondaryBucket>);
    const uint64_t candidate_bytes = static_cast<uint64_t>(dictionary.numkeys) *
                                     sizeof(std::pair<uint32_t, uint32_t>);
    if (metadata_bytes > budget / 4 || candidate_bytes > budget / 4) {
      return;
    }

    std::vector<std::pair<uint32_t, uint32_t>> candidates;
    candidates.reserve(dictionary.numkeys);
    for (uint32_t slot = 0; slot < dictionary.numkeys; ++slot) {
      std::array<int64_t, 2> range{};
      dictionary.findpos(range.data(), slot);
      const auto size = static_cast<uint32_t>(range[1] - range[0]);
      if (size >= kMinBucketSize) {
        candidates.emplace_back(size, slot);
      }
    }
    if (candidates.empty()) {
      return;
    }
    const auto bucket_bytes = [](uint32_t size, uint64_t plane_count) {
      return sizeof(ReorderSecondaryBucket) +
             uint64_t{size} * sizeof(uint32_t) +
             ((uint64_t{size} + kSecondaryWordBits - 1) / kSecondaryWordBits) *
                 (plane_count + 1) * sizeof(uint64_t) +
             ((uint64_t{size} + kSecondaryGroupReads - 1) /
              kSecondaryGroupReads) *
                 sizeof(uint64_t);
    };
    uint64_t dense_bytes = metadata_bytes + candidate_bytes;
    for (const auto &[size, slot] : candidates) {
      static_cast<void>(slot);
      dense_bytes += bucket_bytes(size, kSecondaryWordBits);
    }
    if (dense_bytes <= budget) {
      indexed_bits = ~uint64_t{0};
    }
    std::ranges::sort(candidates, std::greater<>());
    buckets_.resize(dictionary.numkeys);
    budget -= metadata_bytes + candidate_bytes;
    for (const auto &[size, slot] : candidates) {
      const uint64_t bytes = bucket_bytes(
          size, static_cast<uint64_t>(std::popcount(indexed_bits)));
      if (bytes > budget) {
        continue;
      }
      std::array<int64_t, 2> range{};
      dictionary.findpos(range.data(), slot);
      const auto ids = dictionary.read_ids().subspan(
          static_cast<std::size_t>(range[0]), size);
      buckets_[slot] =
          std::make_unique<ReorderSecondaryBucket>(ids, reads, indexed_bits);
      budget -= bytes;
      ++bucket_count_;
    }
    budget += candidate_bytes;
  }

  [[nodiscard]] auto bucket_count() const -> std::size_t {
    return bucket_count_;
  }

  [[nodiscard]] auto bucket(uint64_t slot) const
      -> const ReorderSecondaryBucket * {
    return slot < buckets_.size()
               ? buckets_[static_cast<std::size_t>(slot)].get()
               : nullptr;
  }

  void erase(uint64_t slot, uint32_t read_id) {
    if (slot < buckets_.size() && buckets_[static_cast<std::size_t>(slot)]) {
      buckets_[static_cast<std::size_t>(slot)]->erase(read_id);
    }
  }

private:
  std::vector<std::unique_ptr<ReorderSecondaryBucket>> buckets_;
  std::size_t bucket_count_ = 0;
};

} // namespace spring::detail

#endif // SPRING_REORDER_SECONDARY_INDEX_H_
