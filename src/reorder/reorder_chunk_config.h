// Chooses the reorder chunk read cap from the compression memory budget.
// Default 50M is the safe floor; larger budgets may raise it (never lower it).

#ifndef SPRING_REORDER_CHUNK_CONFIG_H_
#define SPRING_REORDER_CHUNK_CONFIG_H_

#include <algorithm>
#include <cstdint>

namespace spring {

// Safe default / floor: ~2 GB bitset working set at 40 bytes/read.
inline constexpr uint32_t kDefaultReorderChunkReads = 50'000'000;

// Hard ceiling so one chunk cannot consume an entire large-memory host.
inline constexpr uint32_t kMaxReorderChunkReads = 250'000'000;

// Bitset<320> footprint used in reorder_main comments (~40 bytes/read).
inline constexpr uint64_t kReorderBitsetBytesPerRead = 40;

// Fraction of the compression memory budget reserved for the bitset array;
// the rest covers MPHF/dicts/singletons and other peaks.
inline constexpr uint64_t kReorderBitsetBudgetDivisor = 2;

// Returns the max reads per reorder chunk.
// - available_memory_bytes == 0 → kDefaultReorderChunkReads
// - otherwise raise to min(floor((budget/2)/40), kMaxReorderChunkReads),
//   but never below kDefaultReorderChunkReads
inline auto compute_reorder_chunk_reads(uint64_t available_memory_bytes)
    -> uint32_t {
  if (available_memory_bytes == 0) {
    return kDefaultReorderChunkReads;
  }

  const uint64_t bitset_budget =
      available_memory_bytes / kReorderBitsetBudgetDivisor;
  const uint64_t from_memory = bitset_budget / kReorderBitsetBytesPerRead;
  if (from_memory <= kDefaultReorderChunkReads) {
    return kDefaultReorderChunkReads;
  }

  return static_cast<uint32_t>(
      std::min<uint64_t>(from_memory, kMaxReorderChunkReads));
}

} // namespace spring

#endif // SPRING_REORDER_CHUNK_CONFIG_H_
