// Builds and updates the BBHash-backed read
// dictionaries used by Spring's reorder and encode stages for candidate lookup
// by packed read keys.

#include "bitset_dictionary.h"

#include "bounded_access.h"
#include "params.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>

namespace spring {

namespace {

constexpr std::size_t kBucketRangeSlots = 2;

struct tail_marker_update {
  int64_t logical_end;
  int64_t original_bin_size;
};

auto bucket_tail_marker(std::span<const uint32_t> read_ids,
                        const uint32_t bucket_end_index) -> uint32_t {
  return spring::at(read_ids, static_cast<std::size_t>(bucket_end_index) - 1);
}

auto logical_bin_end(std::span<const uint32_t> read_ids,
                     const int64_t bin_begin, const uint32_t bucket_end_index)
    -> int64_t {
  const uint32_t tail_marker = bucket_tail_marker(read_ids, bucket_end_index);

  if (tail_marker == MAX_NUM_READS) {
    return static_cast<int64_t>(bucket_end_index) - 1;
  }

  if (tail_marker == MAX_NUM_READS + 1) {
    return bin_begin +
           spring::at(read_ids, static_cast<std::size_t>(bucket_end_index) - 2);
  }

  return bucket_end_index;
}

void update_tail_marker_after_remove(std::span<uint32_t> read_ids,
                                     const tail_marker_update &update,
                                     const uint32_t bucket_end_index) {
  const uint32_t tail_marker = bucket_tail_marker(read_ids, bucket_end_index);
  const auto end_index = static_cast<std::size_t>(bucket_end_index);

  if (std::cmp_equal(update.logical_end, bucket_end_index)) {
    spring::at(read_ids, end_index - 1) = MAX_NUM_READS;
    return;
  }

  if (tail_marker == MAX_NUM_READS) {
    spring::at(read_ids, end_index - 1) = MAX_NUM_READS + 1;
    spring::at(read_ids, end_index - 2) =
        static_cast<uint32_t>(update.original_bin_size - 1);
    return;
  }

  --spring::at(read_ids, end_index - 2);
}

auto read_ids_of(const bbhashdict &dictionary) -> std::span<const uint32_t> {
  return dictionary.read_ids();
}

auto mutable_read_ids_of(bbhashdict &dictionary) -> std::span<uint32_t> {
  return dictionary.read_id;
}

auto bucket_starts_of(const bbhashdict &dictionary)
    -> std::span<const uint32_t> {
  return dictionary.startpos;
}

} // namespace

void bbhashdict::findpos(int64_t *dictidx, const uint64_t &startposidx) const {
  const std::span<const uint32_t> positions = bucket_starts_of(*this);
  const auto slot = static_cast<std::size_t>(startposidx);
  const int64_t bin_begin =
      std::min<int64_t>(spring::at(positions, slot), dict_numreads);
  const uint32_t bucket_end_index =
      std::min<uint32_t>(spring::at(positions, slot + 1), dict_numreads);

  const std::span<int64_t> range(dictidx, kBucketRangeSlots);
  spring::at(range, 0) = bin_begin;
  if (std::cmp_less(bin_begin, bucket_end_index) &&
      !is_empty_bin(startposidx)) {
    spring::at(range, 1) =
        logical_bin_end(read_ids_of(*this), bin_begin, bucket_end_index);
  } else {
    spring::at(range, 1) = bin_begin;
  }
}

void bbhashdict::remove(const int64_t *dictidx, const uint64_t &startposidx,
                        const int64_t read_id_to_remove) {
  if (!detail::valid_bucket_range(*this, dictidx)) {
    mark_empty_bin(startposidx);
    return;
  }

  const std::span<const int64_t> range(dictidx, kBucketRangeSlots);
  const int64_t bin_begin = spring::at(range, 0);
  const int64_t logical_end = spring::at(range, 1);
  const int64_t bin_size = logical_end - bin_begin;

  if (bin_size == 1) {
    // Only empty the bin when its single entry really is the read being
    // removed; a miss must not drop an unrelated read (as in the >=2 path).
    if (std::cmp_equal(spring::at(mutable_read_ids_of(*this),
                                  static_cast<std::size_t>(bin_begin)),
                       read_id_to_remove)) {
      mark_empty_bin(startposidx);
    }
    return;
  }

  const std::span<uint32_t> bucket_read_ids = mutable_read_ids_of(*this);
  const std::span<uint32_t> bin = bucket_read_ids.subspan(
      static_cast<std::size_t>(bin_begin), static_cast<std::size_t>(bin_size));
  const auto remove_it = std::ranges::lower_bound(
      bin, read_id_to_remove,
      [](const uint32_t lhs, const int64_t rhs) -> bool {
        return std::cmp_less(lhs, rhs);
      });
  if (remove_it == bin.end() ||
      std::cmp_not_equal(*remove_it, read_id_to_remove)) {
    // Miss: do not shrink the logical bin (would drop an unrelated entry).
    return;
  }
  const auto remove_offset =
      static_cast<std::size_t>(std::ranges::distance(bin.begin(), remove_it));

  for (std::size_t index = remove_offset; index + 1 < bin.size(); ++index) {
    spring::at(bin, index) = spring::at(bin, index + 1);
  }

  const uint32_t bucket_end_index = spring::at(
      bucket_starts_of(*this), static_cast<std::size_t>(startposidx) + 1);
  update_tail_marker_after_remove(
      bucket_read_ids,
      {.logical_end = logical_end, .original_bin_size = bin_size},
      bucket_end_index);
}

} // namespace spring
