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

// Disk-backed reorder also materializes encoded read bytes per chunk before
// spilling them, so use a lower ceiling than the memory-path chunk size.
inline constexpr uint32_t kMaxDiskReorderChunkReads = 10'000'000;
inline constexpr uint64_t kDiskReorderBitsetBudgetDivisor = 8;

// Bitset<320> footprint used in reorder_main comments (~40 bytes/read).
inline constexpr uint64_t kReorderBitsetBytesPerRead = 40;

// Fraction of the compression memory budget reserved for the bitset array;
// the rest covers MPHF/dicts/singletons and other peaks.
inline constexpr uint64_t kReorderBitsetBudgetDivisor = 2;

// Inputs for sizing a chunk: the compression memory budget and the bytes one
// read occupies in the bitset array (wider bitsets are used for longer reads).
struct reorder_chunk_sizing {
  uint64_t available_memory_bytes = 0;
  uint64_t bytes_per_read = kReorderBitsetBytesPerRead;
};

// Returns the max reads per reorder chunk.
// - available_memory_bytes == 0 → the default (scaled so the ~2 GB working set
//   holds for wide bitsets)
// - otherwise raise to min(floor((budget/2)/bytes_per_read), kMax), but never
//   below that default
inline auto compute_reorder_chunk_reads(const reorder_chunk_sizing &sizing)
    -> uint32_t {
  const uint64_t bytes_per_read = std::max<uint64_t>(sizing.bytes_per_read, 1);
  const auto default_reads =
      bytes_per_read > kReorderBitsetBytesPerRead
          ? static_cast<uint32_t>(uint64_t{kDefaultReorderChunkReads} *
                                  kReorderBitsetBytesPerRead / bytes_per_read)
          : kDefaultReorderChunkReads;
  if (sizing.available_memory_bytes == 0) {
    return default_reads;
  }

  const uint64_t bitset_budget =
      sizing.available_memory_bytes / kReorderBitsetBudgetDivisor;
  const uint64_t from_memory = bitset_budget / bytes_per_read;
  if (from_memory <= default_reads) {
    return default_reads;
  }

  return static_cast<uint32_t>(
      std::min<uint64_t>(from_memory, kMaxReorderChunkReads));
}

// Chunk size for the default 40-byte-per-read bitset.
inline auto compute_reorder_chunk_reads(const uint64_t available_memory_bytes)
    -> uint32_t {
  return compute_reorder_chunk_reads(
      reorder_chunk_sizing{.available_memory_bytes = available_memory_bytes});
}

// Disk-backed chunks retain per-read dictionaries and output metadata in
// addition to the bitset array, so reserve only one eighth of the budget for
// bitsets and partition IDs and cap the result to bound output buffers.
inline auto compute_disk_reorder_chunk_reads(const reorder_chunk_sizing &sizing)
    -> uint32_t {
  const uint64_t bytes_per_read = std::max<uint64_t>(sizing.bytes_per_read, 1);
  if (sizing.available_memory_bytes == 0) {
    return kMaxDiskReorderChunkReads;
  }
  const uint64_t bitset_budget =
      sizing.available_memory_bytes / kDiskReorderBitsetBudgetDivisor;
  const uint64_t from_memory = bitset_budget / bytes_per_read;
  return static_cast<uint32_t>(std::min<uint64_t>(
      std::max<uint64_t>(from_memory, 1), kMaxDiskReorderChunkReads));
}

} // namespace spring

#endif // SPRING_REORDER_CHUNK_CONFIG_H_
