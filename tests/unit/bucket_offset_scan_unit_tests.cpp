// Unit tests for per-thread bucket-offset scan partitioning.
// Documents the uint32 overflow that corrupted startpos on large dictionaries.

#include "../support/doctest.h"

#include "../../src/common/bitset_dictionary.h"

#include <cstdint>

namespace {

uint32_t wrapping_uint32_bound(int thread_id, uint32_t scan_length,
                               int thread_count) {
  return static_cast<uint32_t>(thread_id) * scan_length / thread_count;
}

} // namespace

TEST_CASE("split_thread_range uses 64-bit math on the overflowing PR example") {
  // ~96.1M MPHF keys with -t 120: thread 45 * scan_length exceeds 2^32 - 1.
  const uint32_t scan_length = 96'135'622;
  const int thread_id = 45;
  const int thread_count = 120;

  const uint64_t product = static_cast<uint64_t>(thread_id) * scan_length;
  CHECK(product > 0xFFFFFFFFull);

  const uint64_t expected_begin = product / thread_count;
  const uint32_t wrapped =
      wrapping_uint32_bound(thread_id, scan_length, thread_count);
  CHECK(wrapped != static_cast<uint32_t>(expected_begin));
  CHECK(wrapped == 259464);

  const auto range =
      spring::detail::split_thread_range(scan_length, thread_id, thread_count);
  CHECK(range.begin == expected_begin);
  CHECK(range.end ==
        static_cast<uint64_t>(thread_id + 1) * scan_length / thread_count);
  CHECK(range.begin < range.end);
}

TEST_CASE("64-bit scan ranges partition [0, scan_length) without gaps") {
  const uint32_t scan_length = 96'135'622;
  const int thread_count = 120;
  uint64_t previous_end = 0;
  int wrapping_mismatches = 0;
  for (int thread_id = 0; thread_id < thread_count; ++thread_id) {
    const auto range = spring::detail::split_thread_range(
        scan_length, thread_id, thread_count);
    CHECK(range.begin == previous_end);
    CHECK(range.end >= range.begin);
    if (wrapping_uint32_bound(thread_id, scan_length, thread_count) !=
        static_cast<uint32_t>(range.begin)) {
      ++wrapping_mismatches;
    }
    previous_end = range.end;
  }
  CHECK(previous_end == scan_length);
  CHECK(wrapping_mismatches > 0);
}

TEST_CASE("split_thread_range last thread covers the remainder") {
  const auto range = spring::detail::split_thread_range(10, 2, 3);
  CHECK(range.begin == 6);
  CHECK(range.end == 10);
}
