// Fast masked Hamming distance helpers for reorder/encode bitset kernels.

#ifndef SPRING_HAMMING_BITSET_H_
#define SPRING_HAMMING_BITSET_H_

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "bounded_access.h"

#ifdef __AVX2__
#include <immintrin.h>
#endif

namespace spring::detail {

inline constexpr size_t kBitsPerWord = 64;

inline auto popcount_u64(uint64_t value) noexcept -> size_t {
  return static_cast<size_t>(std::popcount(value));
}

template <size_t N> constexpr auto bitset_limb_count() noexcept -> size_t {
  return (N + kBitsPerWord - 1) / kBitsPerWord;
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
// This low-level routine requires contiguous raw limbs for AVX2 loads.
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
inline auto popcount_limbs_scalar(const uint64_t *limbs) noexcept -> size_t {
  size_t total = 0;
  size_t index = 0;
#ifdef __AVX2__
  for (; index + 4 <= NLimbs; index += 4) {
    const __m256i vec =
        _mm256_loadu_si256(reinterpret_cast<const __m256i *>(limbs + index));
    alignas(32) std::array<uint64_t, 4> tmp{};
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(tmp.data()), vec);
    total += popcount_u64(tmp.at(0));
    total += popcount_u64(tmp.at(1));
    total += popcount_u64(tmp.at(2));
    total += popcount_u64(tmp.at(3));
  }
#endif
  for (; index < NLimbs; ++index) {
    total += popcount_u64(limbs[index]);
  }
  return total;
}
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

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
inline auto popcount_limbs(const uint64_t *limbs) noexcept -> size_t {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) &&         \
    (defined(__x86_64__) || defined(__i386__)) && !defined(__POPCNT__)
  if (__builtin_cpu_supports("popcnt")) {
    return popcount_limbs_hardware<NLimbs>(limbs);
  }
#endif
  return popcount_limbs_scalar<NLimbs>(limbs);
}

template <size_t N>
// SIMD loads/stores operate on contiguous native limb buffers.
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
inline auto masked_hamming_limbs(const uint64_t *ref_limbs,
                                 const uint64_t *read_limbs,
                                 const uint64_t *mask_limbs) noexcept
    -> size_t {
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  std::array<uint64_t, storage> diff{};
  size_t index = 0;
#ifdef __AVX2__
  for (; index + 4 <= nlimbs; index += 4) {
    const __m256i ref = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(ref_limbs + index));
    const __m256i rd = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(read_limbs + index));
    const __m256i mask = _mm256_loadu_si256(
        reinterpret_cast<const __m256i *>(mask_limbs + index));
    const __m256i xored = _mm256_and_si256(_mm256_xor_si256(ref, rd), mask);
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(diff.data() + index),
                        xored);
  }
#endif
  for (; index < nlimbs; ++index) {
    diff[index] = (ref_limbs[index] ^ read_limbs[index]) & mask_limbs[index];
  }
  return popcount_limbs<storage>(diff.data());
}
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

// DNA (non-bisulfite) masked Hamming via limb XOR and popcount.
template <size_t N>
// These operands intentionally follow reference/read/mask order.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline auto masked_hamming_dna(const std::bitset<N> &ref,
                               const std::bitset<N> &read,
                               const std::bitset<N> &length_mask) noexcept
    -> size_t {
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  std::array<uint64_t, storage> ref_limbs{};
  std::array<uint64_t, storage> read_limbs{};
  std::array<uint64_t, storage> mask_limbs{};
  load_bitset_limbs(ref, ref_limbs.data());
  load_bitset_limbs(read, read_limbs.data());
  load_bitset_limbs(length_mask, mask_limbs.data());
  return masked_hamming_limbs<N>(ref_limbs.data(), read_limbs.data(),
                                 mask_limbs.data());
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// Bisulfite-aware masked Hamming (needs bit shifts on the bitset).
template <size_t N>
// Bisulfite masking operands use the same reference/read/length ordering.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline auto masked_hamming_bisulfite(const std::bitset<N> &ref,
                                     const std::bitset<N> &read,
                                     const std::bitset<N> &length_mask,
                                     const std::bitset<N> &mask_lsb,
                                     char depleted_base) noexcept -> size_t {
  std::bitset<N> diff = ref ^ read;
  if (depleted_base == 'C') {
    diff &= ~((ref >> 1) & (read >> 1) & mask_lsb);
  } else if (depleted_base == 'G') {
    diff &= ~((~ref >> 1) & (~read >> 1) & mask_lsb);
  }
  diff &= length_mask;
  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  std::array<uint64_t, storage> limbs{};
  load_bitset_limbs(diff, limbs.data());
  return popcount_limbs<storage>(limbs.data());
}
// NOLINTEND(bugprone-easily-swappable-parameters)

template <size_t N>
inline auto
masked_hamming(const std::bitset<N> &ref, const std::bitset<N> &read,
               const std::bitset<N> &length_mask, char depleted_base,
               const std::bitset<N> *mask_lsb) noexcept -> size_t {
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
                     size_t *out_hamming) {
  if (candidate_count == 0) {
    return;
  }

  const std::span<const uint32_t> candidate_values(candidate_ids,
                                                   candidate_count);
  const std::span<const std::bitset<N>> length_masks(
      length_masks_for_candidates, candidate_count);
  const std::span<size_t> hamming_values(out_hamming, candidate_count);
  if (depleted_base == 'C' || depleted_base == 'G') {
    const std::bitset<N> &lsb = mask_lsb ? *mask_lsb : std::bitset<N>{};
    for (size_t index = 0; index < candidate_count; ++index) {
      // The API has no read-array extent parameter, so valid candidate IDs are
      // a caller precondition inherited from this raw-pointer interface.
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
      const auto &read = reads[spring::at(candidate_values, index)];
      spring::at(hamming_values, index) = masked_hamming_bisulfite(
          ref, read, spring::at(length_masks, index), lsb, depleted_base);
    }
    return;
  }

  constexpr size_t nlimbs = bitset_limb_count<N>();
  constexpr size_t storage = nlimbs == 0 ? 1 : nlimbs;
  std::array<uint64_t, storage> ref_limbs{};
  load_bitset_limbs(ref, ref_limbs.data());
  for (size_t index = 0; index < candidate_count; ++index) {
    std::array<uint64_t, storage> read_limbs{};
    std::array<uint64_t, storage> mask_limbs{};
    // See the caller-owned read-array extent contract above.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
    load_bitset_limbs(reads[spring::at(candidate_values, index)],
                      read_limbs.data());
    load_bitset_limbs(spring::at(length_masks, index), mask_limbs.data());
    spring::at(hamming_values, index) = masked_hamming_limbs<N>(
        ref_limbs.data(), read_limbs.data(), mask_limbs.data());
  }
}

// First index with hamming <= thresh; returns count if none.
// Hamming threshold and item count share a scalar type but distinct meanings.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline auto first_hamming_accept(const size_t *hamming, size_t count,
                                 size_t thresh) -> size_t {
  const std::span<const size_t> values(hamming, count);
  for (size_t index = 0; index < count; ++index) {
    if (spring::at(values, index) <= thresh) {
      return index;
    }
  }
  return count;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace spring::detail

#endif // SPRING_HAMMING_BITSET_H_
