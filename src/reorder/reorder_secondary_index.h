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

class ReorderSecondaryBucket {
public:
  // Every bit omitted from indexed_bits must also be omitted from find's mask.
  ReorderSecondaryBucket(std::span<const uint32_t> ids,
                         std::span<const std::bitset<64>> reads,
                         uint64_t indexed_bits = ~uint64_t{0})
      : ids_(ids.begin(), ids.end()),
        plane_count_(static_cast<std::size_t>(std::popcount(indexed_bits))),
        planes_(((ids.size() + 63) / 64) * plane_count_),
        active_((ids.size() + 63) / 64, std::numeric_limits<uint64_t>::max()),
        nonempty_((active_.size() + 63) / 64,
                  std::numeric_limits<uint64_t>::max()) {
    if (ids_.size() % 64 != 0) {
      active_.back() = (uint64_t{1} << (ids_.size() % 64)) - 1;
    }
    if (active_.size() % 64 != 0) {
      nonempty_.back() = (uint64_t{1} << (active_.size() % 64)) - 1;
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
        planes_[(i / 64) * plane_count_ + plane_for_bit_[bit]] |= uint64_t{1}
                                                                  << (i % 64);
        value &= value - 1;
      }
    }
  }

  void erase(uint32_t id) {
    const auto found = std::lower_bound(ids_.begin(), ids_.end(), id);
    if (found == ids_.end() || *found != id) {
      return;
    }
    const auto position = static_cast<std::size_t>(found - ids_.begin());
    const auto block = position / 64;
    const uint64_t removed = uint64_t{1} << (position % 64);
    const uint64_t previous =
        std::atomic_ref(active_[block])
            .fetch_and(~removed, std::memory_order_relaxed);
    if ((previous & ~removed) == 0) {
      std::atomic_ref(nonempty_[block / 64])
          .fetch_and(~(uint64_t{1} << (block % 64)), std::memory_order_relaxed);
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
    const std::size_t first_block = begin / 64;
    std::size_t block = (end - 1) / 64;
    while (true) {
      const auto group = block / 64;
      uint64_t available_blocks =
          std::atomic_ref(nonempty_[group]).load(std::memory_order_relaxed) &
          (std::numeric_limits<uint64_t>::max() >> (63 - block % 64));
      if (group == first_block / 64) {
        available_blocks &= std::numeric_limits<uint64_t>::max()
                            << (first_block % 64);
      }
      if (available_blocks == 0) {
        if (group == first_block / 64) {
          break;
        }
        block = group * 64 - 1;
        continue;
      }
      block = group * 64 +
              static_cast<std::size_t>(63 - std::countl_zero(available_blocks));
      uint64_t eligible =
          std::atomic_ref(active_[block]).load(std::memory_order_relaxed);
      if (block == first_block) {
        eligible &= std::numeric_limits<uint64_t>::max() << (begin % 64);
      }
      if (block == (end - 1) / 64 && end % 64 != 0) {
        eligible &= (uint64_t{1} << (end % 64)) - 1;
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
      if (plane_count_ == 64) {
        filter([&](std::size_t bit) { return planes_[block * 64 + bit]; });
      } else {
        filter([&](std::size_t bit) {
          return planes_[block * plane_count_ + plane_for_bit_[bit]];
        });
      }
      while (eligible != 0) {
        const auto bit =
            static_cast<std::size_t>(63 - std::countl_zero(eligible));
        if (accept(ids_[block * 64 + bit])) {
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
  std::array<uint8_t, 64> plane_for_bit_{};
  std::size_t plane_count_ = 0;
  std::vector<uint64_t> planes_;
  mutable std::vector<uint64_t> active_;
  mutable std::vector<uint64_t> nonempty_;
};

class ReorderSecondaryIndex {
public:
  void build(const bbhashdict &dictionary,
             std::span<const std::bitset<64>> reads, uint64_t &budget,
             uint64_t indexed_bits = ~uint64_t{0}) {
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
             ((uint64_t{size} + 63) / 64) * (plane_count + 1) *
                 sizeof(uint64_t) +
             ((uint64_t{size} + 4095) / 4096) * sizeof(uint64_t);
    };
    uint64_t dense_bytes = metadata_bytes + candidate_bytes;
    for (const auto &[size, slot] : candidates) {
      static_cast<void>(slot);
      dense_bytes += bucket_bytes(size, 64);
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

  void erase(uint64_t slot, uint32_t id) {
    if (slot < buckets_.size() && buckets_[static_cast<std::size_t>(slot)]) {
      buckets_[static_cast<std::size_t>(slot)]->erase(id);
    }
  }

private:
  std::vector<std::unique_ptr<ReorderSecondaryBucket>> buckets_;
  std::size_t bucket_count_ = 0;
};

} // namespace spring::detail

#endif // SPRING_REORDER_SECONDARY_INDEX_H_
