#include "../scripts/xxhash.h"
#include "benchmark.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

constexpr std::uint64_t seed = UINT64_C(0x123456789abcdef0);

std::uint64_t rotate_left(std::uint64_t value, unsigned int amount) {
  return (value << amount) | (value >> (64 - amount));
}

// Scalar XXH64 for an eight-byte buffer, interpreting bytes in little-endian
// order as specified by XXH64, independently of the host's byte order.
std::uint64_t reference_hash(const unsigned char (&bytes)[8],
                             std::uint64_t hash_seed) {
  constexpr std::uint64_t p1 = UINT64_C(0x9e3779b185ebca87);
  constexpr std::uint64_t p2 = UINT64_C(0xc2b2ae3d27d4eb4f);
  constexpr std::uint64_t p3 = UINT64_C(0x165667b19e3779f9);
  constexpr std::uint64_t p4 = UINT64_C(0x85ebca77c2b2ae63);
  constexpr std::uint64_t p5 = UINT64_C(0x27d4eb2f165667c5);

  std::uint64_t lane = 0;
  for (unsigned int i = 0; i < 8; ++i) {
    lane |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
  }
  lane = rotate_left(lane * p2, 31) * p1;
  std::uint64_t hash = (hash_seed + p5 + 8) ^ lane;
  hash = rotate_left(hash, 27) * p1 + p4;
  hash ^= hash >> 33;
  hash *= p2;
  hash ^= hash >> 29;
  hash *= p3;
  return hash ^ (hash >> 32);
}

void validate() {
  const std::uint64_t values[] = {0,
                                  1,
                                  UINT64_MAX,
                                  UINT64_C(0x8000000000000000),
                                  UINT64_C(0x0123456789abcdef),
                                  UINT64_C(0xfedcba9876543210)};
  const std::uint64_t seeds[] = {0, 1, seed, UINT64_MAX};
  auto check = [](std::uint64_t value, std::uint64_t hash_seed) {
    unsigned char bytes[8];
    std::memcpy(bytes, &value, sizeof(bytes));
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
  for (unsigned int i = 0; i < 256; ++i) {
    const auto value = benchmark::random_u64(state);
    const auto hash_seed = benchmark::random_u64(state);
    check(value, hash_seed);
  }
}

void run_benchmarks(const benchmark::Options &options) {
  validate();
  // --size is an input byte budget; a partial uint64_t is not a key.
  const std::size_t key_count = options.size / sizeof(std::uint64_t);
  const double million_keys = static_cast<double>(key_count) / 1e6;
  std::vector<std::uint64_t> sequential(key_count);
  std::vector<std::uint64_t> random(key_count);
  std::uint64_t random_state = seed;
  for (std::size_t i = 0; i < key_count; ++i) {
    sequential[i] = static_cast<std::uint64_t>(i);
    random[i] = benchmark::random_u64(random_state);
  }

  auto run_keys = [&](const char *name,
                      const std::vector<std::uint64_t> &keys) {
    benchmark::run("xxhash", name, "Mkeys/s", million_keys, options, [&] {
      std::uint64_t sum0 = 0, sum1 = 0, sum2 = 0, sum3 = 0;
      std::size_t i = 0;
      for (; i + 4 <= keys.size(); i += 4) {
        sum0 += XXH64_uint64(keys[i], seed);
        sum1 += XXH64_uint64(keys[i + 1], seed);
        sum2 += XXH64_uint64(keys[i + 2], seed);
        sum3 += XXH64_uint64(keys[i + 3], seed);
      }
      for (; i < keys.size(); ++i) {
        sum0 += XXH64_uint64(keys[i], seed);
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

int main(int argc, char **argv) {
  return benchmark::run_main(argc, argv, "xxhash", run_benchmarks);
}
