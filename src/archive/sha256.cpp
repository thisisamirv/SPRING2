// SHA-256 implementation (public-domain style
// compact reference).

#include "sha256.h"

#include "bounded_access.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <ios>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

// SHA-NI is picked at run time, so portable builds still run everywhere.
#if (defined(__x86_64__) || defined(__i386__)) &&                              \
    (defined(__GNUC__) || defined(__clang__))
#define SPRING_SHA256_SHANI
#include <cpuid.h>
#include <immintrin.h>
#endif

namespace spring {
namespace {

constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kWordBytes = 4U;
constexpr std::uint32_t kWordBits = kWordBytes * kBitsPerByte;
constexpr std::uint32_t kFirstByteShift = 3U * kBitsPerByte;
constexpr std::uint32_t kSecondByteShift = 2U * kBitsPerByte;
constexpr std::uint32_t kScheduleWords = 64U;
constexpr std::uint32_t kInitialScheduleWords = 16U;
constexpr std::uint32_t kScheduleWordOffset = 7U;
constexpr std::size_t kLengthFieldBytes = 8U;
constexpr std::size_t kPadBoundary = 56U;
constexpr std::size_t kFileChunkBytes = 1U << 16U;
constexpr std::uint32_t kNibbleMask = 0x0fU;
constexpr std::uint32_t kByteMask = 0xffU;
constexpr int kHexLetterOffset = 10;
constexpr std::uint8_t kPaddingStart = 0x80U;
constexpr std::size_t kStateFIndex = 5;
constexpr std::size_t kStateGIndex = 6;
constexpr std::size_t kStateHIndex = 7;
constexpr std::array<char, 16> kHexDigits = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
};

// FIPS 180-4 initial hash values (first 32 bits of fractional parts of sqrt of
// primes).
constexpr std::array<std::uint32_t, kSha256StateWords> kSha256InitialState = {
    0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
    0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
};

// FIPS 180-4 round constants (first 32 bits of fractional parts of cube roots
// of primes).
constexpr std::array<std::uint32_t, kScheduleWords> kSha256RoundConstants = {
    {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
        0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
        0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
        0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
        0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
        0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
        0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
        0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
        0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
        0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
    },
};

constexpr auto rotate_right(std::uint32_t value, std::uint32_t bits)
    -> std::uint32_t {
  return (value >> bits) | (value << (kWordBits - bits));
}

constexpr auto load_be_word(std::span<const std::uint8_t, kWordBytes> bytes)
    -> std::uint32_t {
  return (static_cast<std::uint32_t>(spring::at(bytes, 0)) << kFirstByteShift) |
         (static_cast<std::uint32_t>(spring::at(bytes, 1))
          << kSecondByteShift) |
         (static_cast<std::uint32_t>(spring::at(bytes, 2)) << kBitsPerByte) |
         static_cast<std::uint32_t>(spring::at(bytes, 3));
}

auto hex_nibble(char character) -> int {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  if (character >= 'a' && character <= 'f') {
    return character - 'a' + kHexLetterOffset;
  }
  if (character >= 'A' && character <= 'F') {
    return character - 'A' + kHexLetterOffset;
  }
  return -1;
}

} // namespace

#ifdef SPRING_SHA256_SHANI

namespace {

auto cpu_supports_sha_extensions() -> bool {
  unsigned eax = 0;
  unsigned ebx = 0;
  unsigned ecx = 0;
  unsigned edx = 0;
  if (__get_cpuid(1, &eax, &ebx, &ecx, &edx) == 0) {
    return false;
  }
  constexpr unsigned kSsse3Bit = 1U << 9U;
  constexpr unsigned kSse41Bit = 1U << 19U;
  if ((ecx & kSsse3Bit) == 0 || (ecx & kSse41Bit) == 0) {
    return false;
  }
  constexpr unsigned kShaCpuidLeaf = 7U;
  if (__get_cpuid_max(0, nullptr) < kShaCpuidLeaf) {
    return false;
  }
  __cpuid_count(kShaCpuidLeaf, 0, eax, ebx, ecx, edx);
  constexpr unsigned kShaBit = 1U << 29U;
  return (ebx & kShaBit) != 0;
}

auto load_vector(const void *address) -> __m128i {
  __m128i value;
  std::memcpy(&value, address, sizeof(value));
  return value;
}

void store_vector(void *address, const __m128i value) {
  std::memcpy(address, &value, sizeof(value));
}

// The SHA-256 instructions have no std::simd counterpart; the plain vector adds
// that sit between them are kept as intrinsics for the same reason.
// NOLINTBEGIN(portability-simd-intrinsics)
struct sha_state_pair {
  __m128i abef;
  __m128i cdgh;
};

// Four big-endian message words of a block.
__attribute__((target("sha,sse4.1,ssse3"))) inline auto
shani_load_words(const std::span<const std::uint8_t> block,
                 const std::size_t word_offset, const __m128i byte_swap)
    -> __m128i {
  return _mm_shuffle_epi8(load_vector(block.subspan(word_offset).data()),
                          byte_swap);
}

// Four rounds for message words of rounds 4*group..4*group+3.
__attribute__((target("sha,sse4.1,ssse3"))) inline auto
shani_four_rounds(const sha_state_pair &state, const __m128i words,
                  const std::uint32_t group) -> sha_state_pair {
  __m128i message = _mm_add_epi32(
      words, load_vector(spring::offset_data(
                 kSha256RoundConstants, static_cast<std::size_t>(group) * 4U)));
  const __m128i cdgh = _mm_sha256rnds2_epu32(state.cdgh, state.abef, message);
  message = _mm_shuffle_epi32(message, 0x0E);
  const __m128i abef = _mm_sha256rnds2_epu32(state.abef, cdgh, message);
  return {.abef = abef, .cdgh = cdgh};
}

// W[g] = msg2(msg1(W[g-4], W[g-3]) + (W[g-1]:W[g-2] >> 4 bytes), W[g-1]).
__attribute__((target("sha,sse4.1,ssse3"))) inline auto
shani_expand(const __m128i word4, const __m128i word3, const __m128i word2,
             const __m128i word1) -> __m128i {
  const __m128i partial = _mm_add_epi32(_mm_sha256msg1_epu32(word4, word3),
                                        _mm_alignr_epi8(word1, word2, 4));
  return _mm_sha256msg2_epu32(partial, word1);
}

// SHA-NI compression of whole 64-byte blocks.
__attribute__((target("sha,sse4.1,ssse3"))) void
transform_blocks_shani(std::array<std::uint32_t, kSha256StateWords> &state,
                       std::span<const std::uint8_t> blocks) {
  constexpr std::size_t kVectorBytes = 16;
  const __m128i byte_swap =
      _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
  __m128i tmp = load_vector(state.data());
  __m128i state1 = load_vector(spring::offset_data(state, 4));
  tmp = _mm_shuffle_epi32(tmp, 0xB1);
  state1 = _mm_shuffle_epi32(state1, 0x1B);
  sha_state_pair working{
      .abef = _mm_alignr_epi8(tmp, state1, 8),
      .cdgh = _mm_blend_epi16(state1, tmp, 0xF0),
  };

  for (std::size_t block_offset = 0;
       block_offset + kSha256BlockBytes <= blocks.size();
       block_offset += kSha256BlockBytes) {
    const sha_state_pair saved = working;
    const std::span<const std::uint8_t> block =
        blocks.subspan(block_offset, kSha256BlockBytes);
    __m128i words0 = shani_load_words(block, 0, byte_swap);
    __m128i words1 = shani_load_words(block, kVectorBytes, byte_swap);
    __m128i words2 = shani_load_words(block, 2 * kVectorBytes, byte_swap);
    __m128i words3 = shani_load_words(block, 3 * kVectorBytes, byte_swap);
    working = shani_four_rounds(working, words0, 0);
    working = shani_four_rounds(working, words1, 1);
    working = shani_four_rounds(working, words2, 2);
    working = shani_four_rounds(working, words3, 3);
    for (std::uint32_t group = 4; group < kInitialScheduleWords; group += 4U) {
      words0 = shani_expand(words0, words1, words2, words3);
      working = shani_four_rounds(working, words0, group);
      words1 = shani_expand(words1, words2, words3, words0);
      working = shani_four_rounds(working, words1, group + 1U);
      words2 = shani_expand(words2, words3, words0, words1);
      working = shani_four_rounds(working, words2, group + 2U);
      words3 = shani_expand(words3, words0, words1, words2);
      working = shani_four_rounds(working, words3, group + 3U);
    }
    working.abef = _mm_add_epi32(working.abef, saved.abef);
    working.cdgh = _mm_add_epi32(working.cdgh, saved.cdgh);
  }

  tmp = _mm_shuffle_epi32(working.abef, 0x1B);
  state1 = _mm_shuffle_epi32(working.cdgh, 0xB1);
  store_vector(state.data(), _mm_blend_epi16(tmp, state1, 0xF0));
  store_vector(spring::offset_data(state, 4), _mm_alignr_epi8(state1, tmp, 8));
}
// NOLINTEND(portability-simd-intrinsics)

} // namespace

#endif // SPRING_SHA256_SHANI

namespace {

auto hardware_enabled(const bool prefer_hardware) -> bool {
#ifdef SPRING_SHA256_SHANI
  static const bool kHardwareAvailable = cpu_supports_sha_extensions();
  return prefer_hardware && kHardwareAvailable;
#else
  static_cast<void>(prefer_hardware);
  return false;
#endif
}

} // namespace

Sha256::Sha256(const bool prefer_hardware)
    : state_(kSha256InitialState),
      use_hardware_(hardware_enabled(prefer_hardware)) {}

void Sha256::transform_blocks(std::span<const std::uint8_t> blocks) {
#ifdef SPRING_SHA256_SHANI
  if (use_hardware_) {
    transform_blocks_shani(state_, blocks);
    return;
  }
#endif
  for (std::size_t offset = 0; offset + kSha256BlockBytes <= blocks.size();
       offset += kSha256BlockBytes) {
    transform(std::span<const std::uint8_t, kSha256BlockBytes>(
        blocks.subspan(offset, kSha256BlockBytes)));
  }
}

void Sha256::transform(std::span<const std::uint8_t, kSha256BlockBytes> block) {
  std::array<std::uint32_t, kScheduleWords> schedule{};
  for (std::uint32_t word_index = 0; word_index < kInitialScheduleWords;
       ++word_index) {
    const std::size_t byte_offset =
        static_cast<std::size_t>(word_index) * kWordBytes;
    const std::array<std::uint8_t, kWordBytes> word_bytes = {
        spring::at(block, byte_offset),
        spring::at(block, byte_offset + 1U),
        spring::at(block, byte_offset + 2U),
        spring::at(block, byte_offset + 3U),
    };
    schedule.at(word_index) =
        load_be_word(std::span<const std::uint8_t, kWordBytes>(word_bytes));
  }
  for (std::uint32_t word_index = kInitialScheduleWords;
       word_index < kScheduleWords; ++word_index) {
    const std::uint32_t word_m15 = schedule.at(word_index - 15U);
    const std::uint32_t word_m2 = schedule.at(word_index - 2U);
    const std::uint32_t sigma0 = rotate_right(word_m15, 7U) ^
                                 rotate_right(word_m15, 18U) ^ (word_m15 >> 3U);
    const std::uint32_t sigma1 = rotate_right(word_m2, 17U) ^
                                 rotate_right(word_m2, 19U) ^ (word_m2 >> 10U);
    schedule.at(word_index) =
        schedule.at(word_index - kInitialScheduleWords) + sigma0 +
        schedule.at(word_index - kScheduleWordOffset) + sigma1;
  }

  std::uint32_t working_a = state_.at(0);
  std::uint32_t working_b = state_.at(1);
  std::uint32_t working_c = state_.at(2);
  std::uint32_t working_d = state_.at(3);
  std::uint32_t working_e = state_.at(4);
  std::uint32_t working_f = state_.at(kStateFIndex);
  std::uint32_t working_g = state_.at(kStateGIndex);
  std::uint32_t working_h = state_.at(kStateHIndex);

  for (std::uint32_t round = 0; round < kScheduleWords; ++round) {
    const std::uint32_t sum1 = rotate_right(working_e, 6U) ^
                               rotate_right(working_e, 11U) ^
                               rotate_right(working_e, 25U);
    const std::uint32_t choice =
        (working_e & working_f) ^ ((~working_e) & working_g);
    const std::uint32_t temp1 = working_h + sum1 + choice +
                                kSha256RoundConstants.at(round) +
                                schedule.at(round);
    const std::uint32_t sum0 = rotate_right(working_a, 2U) ^
                               rotate_right(working_a, 13U) ^
                               rotate_right(working_a, 22U);
    const std::uint32_t majority = (working_a & working_b) ^
                                   (working_a & working_c) ^
                                   (working_b & working_c);
    const std::uint32_t temp2 = sum0 + majority;
    working_h = working_g;
    working_g = working_f;
    working_f = working_e;
    working_e = working_d + temp1;
    working_d = working_c;
    working_c = working_b;
    working_b = working_a;
    working_a = temp1 + temp2;
  }

  state_.at(0) += working_a;
  state_.at(1) += working_b;
  state_.at(2) += working_c;
  state_.at(3) += working_d;
  state_.at(4) += working_e;
  state_.at(kStateFIndex) += working_f;
  state_.at(kStateGIndex) += working_g;
  state_.at(kStateHIndex) += working_h;
}

void Sha256::update(const void *data, std::size_t length) {
  const auto *bytes = static_cast<const std::uint8_t *>(data);
  const std::span<const std::uint8_t> input(bytes, length);
  bit_length_ += static_cast<std::uint64_t>(length) * kBitsPerByte;
  std::size_t offset = 0;
  if (buffer_len_ > 0) {
    const std::size_t take =
        std::min(kSha256BlockBytes - buffer_len_, input.size());
    std::ranges::copy(input.first(take),
                      spring::offset_data(buffer_, buffer_len_));
    buffer_len_ += take;
    offset = take;
    if (buffer_len_ < kSha256BlockBytes) {
      return;
    }
    transform_blocks(buffer_);
    buffer_len_ = 0;
  }
  const std::size_t whole_blocks =
      ((input.size() - offset) / kSha256BlockBytes) * kSha256BlockBytes;
  if (whole_blocks > 0) {
    transform_blocks(input.subspan(offset, whole_blocks));
    offset += whole_blocks;
  }
  const std::span<const std::uint8_t> tail = input.subspan(offset);
  std::ranges::copy(tail, buffer_.begin());
  buffer_len_ = tail.size();
}

void Sha256::update(std::string_view data) { update(data.data(), data.size()); }

auto Sha256::final() -> sha256_digest {
  const std::uint64_t message_bits = bit_length_;
  buffer_.at(buffer_len_++) = kPaddingStart;
  if (buffer_len_ > kPadBoundary) {
    while (buffer_len_ < kSha256BlockBytes) {
      buffer_.at(buffer_len_++) = 0;
    }
    transform(std::span<const std::uint8_t, kSha256BlockBytes>(buffer_));
    buffer_len_ = 0;
  }
  while (buffer_len_ < kPadBoundary) {
    buffer_.at(buffer_len_++) = 0;
  }
  for (std::size_t shift_index = 0; shift_index < kLengthFieldBytes;
       ++shift_index) {
    const std::size_t shift_bytes = (kLengthFieldBytes - 1U - shift_index);
    buffer_.at(buffer_len_++) = static_cast<std::uint8_t>(
        (message_bits >> (shift_bytes * kBitsPerByte)) & kByteMask);
  }
  transform(std::span<const std::uint8_t, kSha256BlockBytes>(buffer_));
  buffer_len_ = 0;

  sha256_digest digest{};
  for (std::size_t word_index = 0; word_index < kSha256StateWords;
       ++word_index) {
    const std::uint32_t word = state_.at(word_index);
    const std::size_t base = word_index * kWordBytes;
    digest.at(base) =
        static_cast<std::uint8_t>((word >> kFirstByteShift) & kByteMask);
    digest.at(base + 1U) =
        static_cast<std::uint8_t>((word >> kSecondByteShift) & kByteMask);
    digest.at(base + 2U) =
        static_cast<std::uint8_t>((word >> kBitsPerByte) & kByteMask);
    digest.at(base + 3U) = static_cast<std::uint8_t>(word & kByteMask);
  }
  return digest;
}

auto sha256_bytes(std::string_view data) -> sha256_digest {
  Sha256 hasher;
  hasher.update(data);
  return hasher.final();
}

auto sha256_file(const std::string &path) -> sha256_digest {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Failed to open file for SHA-256: " + path);
  }
  Sha256 hasher;
  std::array<char, kFileChunkBytes> chunk{};
  while (input) {
    input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    const std::streamsize got = input.gcount();
    if (got > 0) {
      hasher.update(chunk.data(), static_cast<std::size_t>(got));
    }
  }
  // Normal EOF sets failbit after the last short read; badbit means a real
  // mid-stream I/O error — do not silently hash a truncated payload.
  if (input.bad() || (input.fail() && !input.eof())) {
    throw std::runtime_error("Failed to read file for SHA-256: " + path);
  }
  return hasher.final();
}

auto sha256_to_hex(const sha256_digest &digest) -> std::string {
  std::string hex;
  hex.resize(kSha256DigestBytes * 2U);
  for (std::size_t index = 0; index < kSha256DigestBytes; ++index) {
    const std::uint8_t byte = digest.at(index);
    const std::size_t high =
        (static_cast<std::uint32_t>(byte) >> 4U) & kNibbleMask;
    const std::size_t low = static_cast<std::uint32_t>(byte) & kNibbleMask;
    hex.at(index * 2U) = kHexDigits.at(high);
    hex.at((index * 2U) + 1U) = kHexDigits.at(low);
  }
  return hex;
}

auto sha256_from_hex(std::string_view hex, sha256_digest &out) -> bool {
  if (hex.size() != kSha256DigestBytes * 2U) {
    return false;
  }
  for (std::size_t index = 0; index < kSha256DigestBytes; ++index) {
    const int high = hex_nibble(spring::at(hex, index * 2U));
    const int low = hex_nibble(spring::at(hex, (index * 2U) + 1U));
    if (high < 0 || low < 0) {
      return false;
    }
    out.at(index) = static_cast<std::uint8_t>(
        (static_cast<unsigned>(high) << 4U) | static_cast<unsigned>(low));
  }
  return true;
}

} // namespace spring
