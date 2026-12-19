// Fast masked Hamming distance helpers for reorder/encode bitset kernels.

#ifndef SPRING_HAMMING_BITSET_H_
#define SPRING_HAMMING_BITSET_H_

#include <algorithm>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace spring {
namespace detail {

inline size_t popcount_u64(uint64_t value) noexcept {
  return static_cast<size_t>(std::popcount(value));
}

template <size_t N> inline constexpr size_t bitset_limb_count() noexcept {
  return (N + 63) / 64;
}

// Load std::bitset limbs as uint64_t words (LSB-first). Layout matches the
// major STLs (libstdc++, libc++, MSVC) used in SPRING2 CI; unit-tested against
// bitset::count().
template <size_t N>
inline void load_bitset_limbs(const std::bitset<N> &bits,
                              uint64_t *limbs) noexcept {
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t nbytes = (N + 7) / 8;
  std::memset(limbs, 0, nlimbs * sizeof(uint64_t));
  std::memcpy(limbs, &bits, (std::min)(nbytes, nlimbs * sizeof(uint64_t)));
}

template <size_t NLimbs>
inline size_t popcount_limbs_scalar(const uint64_t *limbs) noexcept {
  size_t total = 0;
  size_t index = 0;
#if defined(__AVX2__)
  for (; index + 4 <= NLimbs; index += 4) {
    const __m256i vec =
        _mm256_loadu_si256(reinterpret_cast<const __m256i *>(limbs + index));
    alignas(32) uint64_t tmp[4];
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(tmp), vec);
    total += popcount_u64(tmp[0]);
    total += popcount_u64(tmp[1]);
    total += popcount_u64(tmp[2]);
    total += popcount_u64(tmp[3]);
  }
#endif
  for (; index < NLimbs; ++index) {
    total += popcount_u64(limbs[index]);
  }
  return total;
}

#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) &&         \
    (defined(__x86_64__) || defined(__i386__)) && !defined(__POPCNT__)
template <size_t NLimbs>
__attribute__((target("popcnt"))) inline size_t
popcount_limbs_hardware(const uint64_t *limbs) noexcept {
  size_t total = 0;
  for (size_t index = 0; index < NLimbs; ++index) {
    total += static_cast<size_t>(std::popcount(limbs[index]));
  }
  return total;
}
#endif

template <size_t NLimbs>
inline size_t popcount_limbs(const uint64_t *limbs) noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) &&         \
    (defined(__x86_64__) || defined(__i386__)) && !defined(__POPCNT__)
  if (__builtin_cpu_supports("popcnt")) {
    return popcount_limbs_hardware<NLimbs>(limbs);
  }
#endif
  return popcount_limbs_scalar<NLimbs>(limbs);
}

template <size_t N>
inline size_t masked_hamming_limbs(const uint64_t *ref_limbs,
                                   const uint64_t *read_limbs,
                                   const uint64_t *mask_limbs) noexcept {
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  uint64_t diff[storage];
  size_t index = 0;
#if defined(__AVX2__)
  for (; index + 4 <= nlimbs; index += 4) {
    const __m256i ref = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(ref_limbs + index));
    const __m256i rd = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(read_limbs + index));
    const __m256i mask = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(mask_limbs + index));
    const __m256i xored = _mm256_and_si256(_mm256_xor_si256(ref, rd), mask);
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(diff + index), xored);
  }
#endif
  for (; index < nlimbs; ++index) {
    diff[index] = (ref_limbs[index] ^ read_limbs[index]) & mask_limbs[index];
  }
  return popcount_limbs<storage>(diff);
}

// DNA (non-bisulfite) masked Hamming via limb XOR and popcount.
template <size_t N>
inline size_t masked_hamming_dna(const std::bitset<N> &ref,
                                 const std::bitset<N> &read,
                                 const std::bitset<N> &length_mask) noexcept {
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  uint64_t ref_limbs[storage];
  uint64_t read_limbs[storage];
  uint64_t mask_limbs[storage];
  load_bitset_limbs(ref, ref_limbs);
  load_bitset_limbs(read, read_limbs);
  load_bitset_limbs(length_mask, mask_limbs);
  return masked_hamming_limbs<N>(ref_limbs, read_limbs, mask_limbs);
}

// Bisulfite-aware masked Hamming (needs bit shifts on the bitset).
template <size_t N>
inline size_t masked_hamming_bisulfite(const std::bitset<N> &ref,
                                       const std::bitset<N> &read,
                                       const std::bitset<N> &length_mask,
                                       const std::bitset<N> &mask_lsb,
                                       char depleted_base) noexcept {
  std::bitset<N> diff = ref ^ read;
  if (depleted_base == 'C') {
    diff &= ~((ref >> 1) & (read >> 1) & mask_lsb);
  } else if (depleted_base == 'G') {
    diff &= ~((~ref >> 1) & (~read >> 1) & mask_lsb);
  }
  diff &= length_mask;
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  uint64_t limbs[storage];
  load_bitset_limbs(diff, limbs);
  return popcount_limbs<storage>(limbs);
}

template <size_t N>
inline size_t
masked_hamming(const std::bitset<N> &ref, const std::bitset<N> &read,
               const std::bitset<N> &length_mask, char depleted_base,
               const std::bitset<N> *mask_lsb) noexcept {
  if (depleted_base == 'C' || depleted_base == 'G') {
    return masked_hamming_bisulfite(ref, read, length_mask,
                                    mask_lsb ? *mask_lsb : std::bitset<N>{},
                                    depleted_base);
  }
  return masked_hamming_dna(ref, read, length_mask);
}

// Score every candidate into out_hamming[i] (no early exit) for ILP / SIMD.
template <size_t N>
inline void
batch_masked_hamming(const std::bitset<N> &ref, const std::bitset<N> *reads,
                     const uint32_t *candidate_ids, size_t candidate_count,
                     const std::bitset<N> *length_masks_for_candidates,
                     char depleted_base, const std::bitset<N> *mask_lsb,
                     size_t *out_hamming) noexcept {
  if (candidate_count == 0) {
    return;
  }

  if (depleted_base == 'C' || depleted_base == 'G') {
    const std::bitset<N> &lsb = mask_lsb ? *mask_lsb : std::bitset<N>{};
    for (size_t index = 0; index < candidate_count; ++index) {
      out_hamming[index] = masked_hamming_bisulfite(
          ref, reads[candidate_ids[index]], length_masks_for_candidates[index],
          lsb, depleted_base);
    }
    return;
  }

  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  uint64_t ref_limbs[storage];
  load_bitset_limbs(ref, ref_limbs);
  for (size_t index = 0; index < candidate_count; ++index) {
    uint64_t read_limbs[storage];
    uint64_t mask_limbs[storage];
    load_bitset_limbs(reads[candidate_ids[index]], read_limbs);
    load_bitset_limbs(length_masks_for_candidates[index], mask_limbs);
    out_hamming[index] =
        masked_hamming_limbs<N>(ref_limbs, read_limbs, mask_limbs);
  }
}

// First index with hamming <= thresh; returns count if none.
inline size_t first_hamming_accept(const size_t *hamming, size_t count,
                                   size_t thresh) noexcept {
  for (size_t index = 0; index < count; ++index) {
    if (hamming[index] <= thresh) {
      return index;
    }
  }
  return count;
}

} // namespace detail
} // namespace spring

#endif // SPRING_HAMMING_BITSET_H_
