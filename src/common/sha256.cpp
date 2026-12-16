// SHA-256 implementation (public-domain style
// compact reference).

#include "sha256.h"

#include "bounded_access.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {
namespace {

constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kWordBytes = 4U;
constexpr std::uint32_t kScheduleWords = 64U;
constexpr std::size_t kLengthFieldBytes = 8U;
constexpr std::size_t kPadBoundary = 56U;
constexpr std::size_t kFileChunkBytes = 1U << 16U;
constexpr std::uint32_t kNibbleMask = 0x0fU;
constexpr std::uint32_t kByteMask = 0xffU;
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
  return (value >> bits) | (value << (32U - bits));
}

constexpr auto load_be_word(std::span<const std::uint8_t, kWordBytes> bytes)
    -> std::uint32_t {
  return (static_cast<std::uint32_t>(spring::at(bytes, 0)) << 24U) |
         (static_cast<std::uint32_t>(spring::at(bytes, 1)) << 16U) |
         (static_cast<std::uint32_t>(spring::at(bytes, 2)) << 8U) |
         static_cast<std::uint32_t>(spring::at(bytes, 3));
}

auto hex_nibble(char character) -> int {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  if (character >= 'a' && character <= 'f') {
    return character - 'a' + 10;
  }
  if (character >= 'A' && character <= 'F') {
    return character - 'A' + 10;
  }
  return -1;
}

} // namespace

Sha256::Sha256() : state_(kSha256InitialState) {}

void Sha256::transform(std::span<const std::uint8_t, kSha256BlockBytes> block) {
  std::array<std::uint32_t, kScheduleWords> schedule{};
  for (std::uint32_t word_index = 0; word_index < 16U; ++word_index) {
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
  for (std::uint32_t word_index = 16U; word_index < kScheduleWords;
       ++word_index) {
    const std::uint32_t word_m15 = schedule.at(word_index - 15U);
    const std::uint32_t word_m2 = schedule.at(word_index - 2U);
    const std::uint32_t sigma0 = rotate_right(word_m15, 7U) ^
                                 rotate_right(word_m15, 18U) ^ (word_m15 >> 3U);
    const std::uint32_t sigma1 = rotate_right(word_m2, 17U) ^
                                 rotate_right(word_m2, 19U) ^ (word_m2 >> 10U);
    schedule.at(word_index) = schedule.at(word_index - 16U) + sigma0 +
                              schedule.at(word_index - 7U) + sigma1;
  }

  std::uint32_t working_a = state_.at(0);
  std::uint32_t working_b = state_.at(1);
  std::uint32_t working_c = state_.at(2);
  std::uint32_t working_d = state_.at(3);
  std::uint32_t working_e = state_.at(4);
  std::uint32_t working_f = state_.at(5);
  std::uint32_t working_g = state_.at(6);
  std::uint32_t working_h = state_.at(7);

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
  state_.at(5) += working_f;
  state_.at(6) += working_g;
  state_.at(7) += working_h;
}

void Sha256::update(const void *data, std::size_t length) {
  const auto *bytes = static_cast<const std::uint8_t *>(data);
  const std::span<const std::uint8_t> input(bytes, length);
  bit_length_ += static_cast<std::uint64_t>(length) * kBitsPerByte;
  std::size_t offset = 0;
  while (offset < input.size()) {
    const std::size_t space = kSha256BlockBytes - buffer_len_;
    const std::size_t remaining = input.size() - offset;
    const std::size_t take = remaining < space ? remaining : space;
    for (std::size_t index = 0; index < take; ++index) {
      buffer_.at(buffer_len_ + index) = spring::at(input, offset + index);
    }
    buffer_len_ += take;
    offset += take;
    if (buffer_len_ == kSha256BlockBytes) {
      transform(std::span<const std::uint8_t, kSha256BlockBytes>(buffer_));
      buffer_len_ = 0;
    }
  }
}

void Sha256::update(std::string_view data) { update(data.data(), data.size()); }

auto Sha256::final() -> sha256_digest {
  const std::uint64_t message_bits = bit_length_;
  buffer_.at(buffer_len_++) = 0x80U;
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
    digest.at(base) = static_cast<std::uint8_t>((word >> 24U) & kByteMask);
    digest.at(base + 1U) = static_cast<std::uint8_t>((word >> 16U) & kByteMask);
    digest.at(base + 2U) = static_cast<std::uint8_t>((word >> 8U) & kByteMask);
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
