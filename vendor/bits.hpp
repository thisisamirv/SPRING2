#ifndef SPRING_BITS_HPP
#define SPRING_BITS_HPP

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__x86_64__) || (defined(_M_X64) && !defined(_M_ARM64EC)) ||        \
    (defined(__i386__) && defined(__SSE2__)) ||                                \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define SPRING_BITS_SSE2
#endif

#if (defined(__x86_64__) || defined(__i386__)) &&                              \
    (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#include <immintrin.h>
#define SPRING_BITS_RUNTIME_AVX2
#endif

#if !defined(_M_ARM64EC) &&                                                    \
    ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64))
#include <arm_neon.h>
#define SPRING_BITS_NEON
#endif

/* SPRING2: essentials slimmed to symbols used by pthash builders. */

namespace essentials {

constexpr uint64_t word_bits = std::numeric_limits<uint64_t>::digits;

static auto words_for(uint64_t bits) -> uint64_t {
  return (bits + word_bits - 1) / word_bits;
}

} // namespace essentials

/* SPRING2: builder-only bit vector for MPHF search (Minimal=false). */

namespace bits {

namespace detail {

#if defined(SPRING_BITS_RUNTIME_AVX2) || defined(SPRING_BITS_SSE2) ||          \
    defined(SPRING_BITS_NEON)
constexpr uint64_t kSimd128BatchValues = 8;
constexpr uint64_t kSimdMinimumInputValues = 16;
#endif
#ifdef SPRING_BITS_RUNTIME_AVX2
constexpr uint64_t kSimd256BatchValues = 16;
#endif
constexpr uint64_t kSimdMaximumFieldBits = 16;

inline void write_packed_group(std::vector<uint64_t> &data, uint64_t value,
                               uint64_t &position, uint64_t width) {
  const uint64_t block = position / essentials::word_bits;
  const uint64_t shift = position % essentials::word_bits;
  data.at(block) |= value << shift;
  if (shift > essentials::word_bits - width) {
    data.at(block + 1) |= value >> (essentials::word_bits - shift);
  }
  position += width;
}

#ifdef SPRING_BITS_SSE2
inline auto pack_sse2(const uint64_t *values, uint64_t size,
                      std::vector<uint64_t> &data, uint64_t width) -> uint64_t {
  const std::span<const uint64_t> input(values, static_cast<size_t>(size));
  const auto shift1 = _mm_cvtsi32_si128(static_cast<int>(width));
  const auto shift2 = _mm_cvtsi32_si128(static_cast<int>(2 * width));
  const auto shift3 = _mm_cvtsi32_si128(static_cast<int>(3 * width));
  uint64_t index = 0;
  uint64_t position = 0;
  for (; size - index >= kSimd128BatchValues; index += kSimd128BatchValues) {
    __m128i chunk0;
    __m128i chunk1;
    __m128i chunk2;
    __m128i chunk3;
    const auto chunk =
        input.subspan(static_cast<size_t>(index), kSimd128BatchValues);
    std::memcpy(&chunk0, chunk.data(), sizeof(chunk0));
    std::memcpy(&chunk1, chunk.subspan(2).data(), sizeof(chunk1));
    std::memcpy(&chunk2, chunk.subspan(4).data(), sizeof(chunk2));
    std::memcpy(&chunk3, chunk.subspan(6).data(), sizeof(chunk3));
    const auto v0 = _mm_unpacklo_epi64(chunk0, chunk2);
    const auto v1 = _mm_unpackhi_epi64(chunk0, chunk2);
    const auto v2 = _mm_unpacklo_epi64(chunk1, chunk3);
    const auto v3 = _mm_unpackhi_epi64(chunk1, chunk3);
    const auto packed = _mm_or_si128(
        _mm_or_si128(v0, _mm_sll_epi64(v1, shift1)),
        _mm_or_si128(_mm_sll_epi64(v2, shift2), _mm_sll_epi64(v3, shift3)));
    std::array<uint64_t, 2> groups{};
    std::memcpy(groups.data(), &packed, sizeof(packed));
    for (const uint64_t group : groups) {
      write_packed_group(data, group, position, 4 * width);
    }
  }
  return index;
}
#endif

#ifdef SPRING_BITS_NEON
inline auto pack_neon(const uint64_t *values, uint64_t size,
                      std::vector<uint64_t> &data, uint64_t width) -> uint64_t {
  const std::span<const uint64_t> input(values, static_cast<size_t>(size));
  const auto shift1 = vdupq_n_s64(static_cast<int64_t>(width));
  const auto shift2 = vdupq_n_s64(static_cast<int64_t>(2 * width));
  const auto shift3 = vdupq_n_s64(static_cast<int64_t>(3 * width));
  uint64_t index = 0;
  uint64_t position = 0;
  for (; size - index >= kSimd128BatchValues; index += kSimd128BatchValues) {
    const auto chunk =
        input.subspan(static_cast<size_t>(index), kSimd128BatchValues);
    const auto chunk0 = vld1q_u64(chunk.data());
    const auto chunk1 = vld1q_u64(chunk.subspan(2).data());
    const auto chunk2 = vld1q_u64(chunk.subspan(4).data());
    const auto chunk3 = vld1q_u64(chunk.subspan(6).data());
    const auto v0 = vuzp1q_u64(chunk0, chunk2);
    const auto v1 = vuzp2q_u64(chunk0, chunk2);
    const auto v2 = vuzp1q_u64(chunk1, chunk3);
    const auto v3 = vuzp2q_u64(chunk1, chunk3);
    const auto packed =
        vorrq_u64(vorrq_u64(v0, vshlq_u64(v1, shift1)),
                  vorrq_u64(vshlq_u64(v2, shift2), vshlq_u64(v3, shift3)));
    std::array<uint64_t, 2> groups{};
    vst1q_u64(groups.data(), packed);
    for (const uint64_t group : groups) {
      write_packed_group(data, group, position, 4 * width);
    }
  }
  return index;
}
#endif

#ifdef SPRING_BITS_RUNTIME_AVX2
__attribute__((target("avx2"))) inline auto
pack_avx2(const uint64_t *values, uint64_t size, std::vector<uint64_t> &data,
          uint64_t width) -> uint64_t {
  const std::span<const uint64_t> input(values, static_cast<size_t>(size));
  const auto shift1 = _mm_cvtsi64_si128(static_cast<int64_t>(width));
  const auto shift2 = _mm_cvtsi64_si128(static_cast<int64_t>(2 * width));
  const auto shift3 = _mm_cvtsi64_si128(static_cast<int64_t>(3 * width));
  uint64_t index = 0;
  uint64_t position = 0;
  for (; size - index >= kSimd256BatchValues; index += kSimd256BatchValues) {
    __m256i chunk0;
    __m256i chunk1;
    __m256i chunk2;
    __m256i chunk3;
    const auto chunk =
        input.subspan(static_cast<size_t>(index), kSimd256BatchValues);
    std::memcpy(&chunk0, chunk.data(), sizeof(chunk0));
    std::memcpy(&chunk1, chunk.subspan(4).data(), sizeof(chunk1));
    std::memcpy(&chunk2, chunk.subspan(kSimd128BatchValues).data(),
                sizeof(chunk2));
    std::memcpy(&chunk3, chunk.subspan(12).data(), sizeof(chunk3));
    // Transpose 16 values into four independent groups of four.
    const auto ab0 = _mm256_unpacklo_epi64(chunk0, chunk1);
    const auto ab1 = _mm256_unpackhi_epi64(chunk0, chunk1);
    const auto cd0 = _mm256_unpacklo_epi64(chunk2, chunk3);
    const auto cd1 = _mm256_unpackhi_epi64(chunk2, chunk3);
    const auto v0 = _mm256_permute2x128_si256(ab0, cd0, 0x20);
    const auto v1 = _mm256_permute2x128_si256(ab1, cd1, 0x20);
    const auto v2 = _mm256_permute2x128_si256(ab0, cd0, 0x31);
    const auto v3 = _mm256_permute2x128_si256(ab1, cd1, 0x31);
    const auto packed =
        _mm256_or_si256(_mm256_or_si256(v0, _mm256_sll_epi64(v1, shift1)),
                        _mm256_or_si256(_mm256_sll_epi64(v2, shift2),
                                        _mm256_sll_epi64(v3, shift3)));
    std::array<uint64_t, 4> groups{};
    std::memcpy(groups.data(), &packed, sizeof(packed));
    for (const uint64_t group : groups) {
      write_packed_group(data, group, position, 4 * width);
    }
  }
  return index;
}
#endif

} // namespace detail

struct bit_vector {
  struct builder {
    explicit builder(uint64_t num_bits)
        : m_num_bits(num_bits), m_data(essentials::words_for(num_bits), 0) {}

    void set(uint64_t pos) {
      assert(pos < num_bits());
      const uint64_t word = pos / essentials::word_bits;
      const uint64_t pos_in_word = pos % essentials::word_bits;
      m_data.at(word) |= uint64_t{1} << pos_in_word;
    }

    [[nodiscard]] auto get(uint64_t pos) const -> uint64_t {
      assert(pos < num_bits());
      const uint64_t word = pos / essentials::word_bits;
      const uint64_t pos_in_word = pos % essentials::word_bits;
      return m_data.at(word) >> pos_in_word & uint64_t{1};
    }

    [[nodiscard]] auto num_bits() const -> uint64_t { return m_num_bits; }

  private:
    uint64_t m_num_bits = 0;
    std::vector<uint64_t> m_data;
  };
};

/* SPRING2: compact_vector slimmed to pilot encode/access. */

struct compact_vector {
private:
  struct builder {
    struct geometry {
      uint64_t size;
      uint64_t width;
    };

    struct entry {
      uint64_t index;
      uint64_t value;
    };

    template <typename Iterator>
    builder(Iterator begin, geometry dimensions)
        : m_size(dimensions.size), m_width(dimensions.width),
          m_mask(m_width == essentials::word_bits
                     ? std::numeric_limits<uint64_t>::max()
                     : ((uint64_t{1} << m_width) - 1)),
          m_data(essentials::words_for(m_size * m_width) + 1, 0) {
      if (m_width == 0) {
        throw std::runtime_error("width must be > 0");
      }
      if (m_width <= detail::kSimdMaximumFieldBits) {
        uint64_t index = 0;
#if defined(SPRING_BITS_RUNTIME_AVX2) || defined(SPRING_BITS_SSE2) ||          \
    defined(SPRING_BITS_NEON)
        if constexpr (std::contiguous_iterator<Iterator> &&
                      std::same_as<
                          std::remove_cv_t<std::iter_value_t<Iterator>>,
                          uint64_t>) {
#ifdef SPRING_BITS_RUNTIME_AVX2
          if (m_size >= detail::kSimdMinimumInputValues &&
              __builtin_cpu_supports("avx2")) {
            index = detail::pack_avx2(std::to_address(begin), m_size, m_data,
                                      m_width);
          }
#endif
#ifdef SPRING_BITS_SSE2
          if (m_size >= detail::kSimdMinimumInputValues
#ifdef SPRING_BITS_RUNTIME_AVX2
              && index == 0
#endif
          ) {
            index = detail::pack_sse2(std::to_address(begin), m_size, m_data,
                                      m_width);
          }
#endif
#ifdef SPRING_BITS_NEON
          if (m_size >= detail::kSimdMinimumInputValues) {
            index = detail::pack_neon(std::to_address(begin), m_size, m_data,
                                      m_width);
          }
#endif
          begin += static_cast<std::iter_difference_t<Iterator>>(index);
        }
#endif
        uint64_t position = index * m_width;
        while (m_size - index >= 4) {
          const uint64_t first = *begin++;
          const uint64_t second = *begin++;
          const uint64_t third = *begin++;
          const uint64_t fourth = *begin++;
          const uint64_t group = first | (second << m_width) |
                                 (third << (2 * m_width)) |
                                 (fourth << (3 * m_width));
          detail::write_packed_group(m_data, group, position, 4 * m_width);
          index += 4;
        }
        for (; index != m_size; ++index, ++begin) {
          detail::write_packed_group(m_data, *begin, position, m_width);
        }
        return;
      }
      for (uint64_t index = 0; index != m_size; ++index, ++begin) {
        set({index, *begin});
      }
    }

    void build(compact_vector &cv) {
      cv.m_size = m_size;
      cv.m_width = m_width;
      cv.m_mask = m_mask;
      cv.m_data = std::move(m_data);
    }

  private:
    void set(entry item) {
      assert(m_width != 0);
      assert(item.index < m_size);

      const uint64_t pos = item.index * m_width;
      const uint64_t block = pos / essentials::word_bits;
      const uint64_t shift = pos % essentials::word_bits;

      m_data.at(block) &= ~(m_mask << shift);
      m_data.at(block) |= item.value << shift;

      // Only spill into the next word when the field crosses a 64-bit boundary.
      // When shift==0, res_shift would be 64 and >> 64 is undefined.
      if (shift != 0) {
        const uint64_t res_shift = essentials::word_bits - shift;
        if (res_shift < m_width) {
          m_data.at(block + 1) &= ~(m_mask >> res_shift);
          m_data.at(block + 1) |= item.value >> res_shift;
        }
      }
    }

    uint64_t m_size = 0;
    uint64_t m_width = 0;
    uint64_t m_mask = 0;
    std::vector<uint64_t> m_data;
  };

public:
  template <typename Iterator> void build(Iterator begin, uint64_t size) {
    assert(size > 0);
    const uint64_t max = *std::max_element(begin, begin + size);
    const uint64_t width = std::max<uint64_t>(1, std::bit_width(max));
    compact_vector::builder builder(begin, {size, width});
    builder.build(*this);
  }

  [[nodiscard]] auto access(uint64_t index) const -> uint64_t {
    assert(index < m_size);
    const uint64_t pos = index * m_width;
    const uint64_t block = pos / essentials::word_bits;
    const uint64_t shift = pos % essentials::word_bits;
    uint64_t value = m_data.at(block) >> shift;
    if (shift != 0 && m_width > essentials::word_bits - shift) {
      value |= m_data.at(block + 1) << (essentials::word_bits - shift);
    }
    return value & m_mask;
  }

  // Pulls the word holding element `index` toward the cache; no effect on
  // results. A straddling element's second word sits on the next line only
  // occasionally, so the first word is enough.
  void prefetch(uint64_t index) const {
    const uint64_t block = (index * m_width) / essentials::word_bits;
    if (block < m_data.size()) {
#if defined(__GNUC__) || defined(__clang__)
      __builtin_prefetch(m_data.data() + block, 0, 1);
#endif
    }
  }

private:
  uint64_t m_size = 0;
  uint64_t m_width = 0;
  uint64_t m_mask = 0;
  std::vector<uint64_t> m_data;
};

} // namespace bits

#undef SPRING_BITS_RUNTIME_AVX2
#undef SPRING_BITS_SSE2
#undef SPRING_BITS_NEON

#endif
