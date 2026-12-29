#include "../scripts/xxhash.h"
#include "benchmark.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

constexpr std::uint64_t seed = UINT64_C(0x123456789abcdef0);
constexpr unsigned int kWordBitCount = 64U;
constexpr std::size_t kBytesPerWord = 8;
constexpr std::size_t kBitsPerByte = 8;

auto rotate_left(std::uint64_t value, unsigned int amount) -> std::uint64_t {
  return (value << amount) | (value >> (kWordBitCount - amount));
}

// Scalar XXH64 for an eight-byte buffer, interpreting bytes in little-endian
// order as specified by XXH64, independently of the host's byte order.
auto reference_hash(const std::array<unsigned char, kBytesPerWord> &bytes,
                    std::uint64_t hash_seed) -> std::uint64_t {
  constexpr unsigned int kLaneRotation = 31;
  constexpr unsigned int kHashRotation = 27;
  constexpr unsigned int kFirstAvalancheShift = 33;
  constexpr unsigned int kSecondAvalancheShift = 29;
  constexpr unsigned int kFinalAvalancheShift = 32;
  constexpr std::uint64_t p1 = UINT64_C(0x9e3779b185ebca87);
  constexpr std::uint64_t p2 = UINT64_C(0xc2b2ae3d27d4eb4f);
  constexpr std::uint64_t p3 = UINT64_C(0x165667b19e3779f9);
  constexpr std::uint64_t p4 = UINT64_C(0x85ebca77c2b2ae63);
  constexpr std::uint64_t p5 = UINT64_C(0x27d4eb2f165667c5);

  std::uint64_t lane = 0;
  for (std::size_t byte_index = 0; byte_index < bytes.size(); ++byte_index) {
    lane |= static_cast<std::uint64_t>(bytes.at(byte_index))
            << (kBitsPerByte * byte_index);
  }
  lane = rotate_left(lane * p2, kLaneRotation) * p1;
  std::uint64_t hash = (hash_seed + p5 + kBytesPerWord) ^ lane;
  hash = (rotate_left(hash, kHashRotation) * p1) + p4;
  hash ^= hash >> kFirstAvalancheShift;
  hash *= p2;
  hash ^= hash >> kSecondAvalancheShift;
  hash *= p3;
  return hash ^ (hash >> kFinalAvalancheShift);
}

auto validate() -> void {
  constexpr unsigned int kRandomTestCases = 256;
  constexpr std::array<std::uint64_t, 6> values{
      0,
      1,
      UINT64_MAX,
      UINT64_C(0x8000000000000000),
      UINT64_C(0x0123456789abcdef),
      UINT64_C(0xfedcba9876543210),
  };
  constexpr std::array<std::uint64_t, 4> seeds{0, 1, seed, UINT64_MAX};
  const auto check = [](std::uint64_t value, std::uint64_t hash_seed) {
    const auto bytes =
        std::bit_cast<std::array<unsigned char, kBytesPerWord>>(value);
    benchmark::require(
        XXH64_uint64(value, hash_seed) == reference_hash(bytes, hash_seed),
        "XXH64_uint64 differs from scalar byte-buffer reference");
  };
  for (const auto value : values) {
    for (const auto hash_seed : seeds) {
      check(value, hash_seed);
    }
  }
  std::uint64_t state = seed;
  for (unsigned int i = 0; i < kRandomTestCases; ++i) {
    const auto value = benchmark::random_u64(state);
    const auto hash_seed = benchmark::random_u64(state);
    check(value, hash_seed);
  }
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  validate();
  // --size is an input byte budget; a partial uint64_t is not a key.
  const std::size_t key_count = options.size / sizeof(std::uint64_t);
  const double million_keys = static_cast<double>(key_count) / 1e6;
  std::vector<std::uint64_t> sequential(key_count);
  std::vector<std::uint64_t> random(key_count);
  std::uint64_t random_state = seed;
  for (std::size_t i = 0; i < key_count; ++i) {
    sequential.at(i) = static_cast<std::uint64_t>(i);
    random.at(i) = benchmark::random_u64(random_state);
  }

  const auto run_keys = [&](const char *name,
                            const std::vector<std::uint64_t> &keys) {
    benchmark::run("xxhash", name, "Mkeys/s", million_keys, options, [&] {
      std::uint64_t sum0 = 0;
      std::uint64_t sum1 = 0;
      std::uint64_t sum2 = 0;
      std::uint64_t sum3 = 0;
      std::size_t key_index = 0;
      for (; key_index + 4 <= keys.size(); key_index += 4) {
        sum0 += XXH64_uint64(keys.at(key_index), seed);
        sum1 += XXH64_uint64(keys.at(key_index + 1), seed);
        sum2 += XXH64_uint64(keys.at(key_index + 2), seed);
        sum3 += XXH64_uint64(keys.at(key_index + 3), seed);
      }
      for (; key_index < keys.size(); ++key_index) {
        sum0 += XXH64_uint64(keys.at(key_index), seed);
      }
      benchmark::consume(sum0 + sum1 + sum2 + sum3);
    });
  };

  run_keys("sequential_fixed_seed", sequential);
  run_keys("random_fixed_seed", random);

  // This is serial dependency throughput, not raw CPU cycles or ns/hash.
  // Carrying state between batches also prevents precomputing the chain.
  std::uint64_t chain = seed;
  benchmark::run("xxhash", "dependency_chain", "Mhashes/s", million_keys,
                 options, [&] {
                   auto value = chain;
                   for (std::size_t i = 0; i < key_count; ++i) {
                     value = XXH64_uint64(value, seed);
                   }
                   chain = value;
                   benchmark::consume(value);
                 });
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "xxhash", run_benchmarks);
}
