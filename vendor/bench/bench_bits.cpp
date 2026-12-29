#include "benchmark.hpp"
#include "bits.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <ranges>
#include <string>
#include <vector>

namespace {

constexpr double kPerMillion = 1'000'000.0;
constexpr std::size_t kMaxRandomQueries = 1U << 20U;
constexpr std::array<std::uint64_t, 8> kWidths = {4, 8, 11, 12, 13, 16, 24, 32};
constexpr std::array<std::uint64_t, 4> kBoundaryPositions = {
    0,
    1,
    essentials::word_bits - 2,
    essentials::word_bits - 1,
};
constexpr std::uint64_t kBitCountBeyondWord = essentials::word_bits + 1;
constexpr std::uint64_t kBitsPerByte =
    std::numeric_limits<std::uint8_t>::digits;

struct ValueOptions {
  std::size_t count;
  std::uint64_t width;
};

struct IndexOptions {
  std::size_t count;
  std::size_t dataset_size;
  std::uint64_t seed;
};

auto make_values(ValueOptions options) -> std::vector<std::uint64_t> {
  const std::uint64_t mask =
      (static_cast<std::uint64_t>(1) << options.width) - 1;
  std::vector<std::uint64_t> values(options.count);
  std::uint64_t state = UINT64_C(0x4249545342454e43);
  for (auto &value : values) {
    value = benchmark::random_u64(state) & mask;
  }
  // Ensure compact_vector::build infers the requested fixed width.
  values.back() = mask;
  return values;
}

auto make_random_indices(IndexOptions options) -> std::vector<std::size_t> {
  std::vector<std::size_t> indices(options.count);
  for (auto &index : indices) {
    index = static_cast<std::size_t>(benchmark::random_u64(options.seed) %
                                     options.dataset_size);
  }
  return indices;
}

auto validate_bit_boundaries(std::uint64_t bit_count) -> void {
  std::vector<std::uint64_t> positions(kBoundaryPositions.begin(),
                                       kBoundaryPositions.end());
  positions.push_back(essentials::word_bits);
  positions.push_back(kBitCountBeyondWord);
  positions.push_back(bit_count - 2);
  positions.push_back(bit_count - 1);
  std::ranges::sort(positions);
  const auto unique_tail = std::ranges::unique(positions);
  positions.erase(unique_tail.begin(), unique_tail.end());

  bits::bit_vector::builder builder(bit_count);
  for (const auto position : positions) {
    benchmark::require(builder.get(position) == 0,
                       "bit builder was not zero-initialized");
  }
  for (const auto position : positions) {
    builder.set(position);
  }
  for (const auto position : positions) {
    benchmark::require(builder.get(position) == 1,
                       "bit builder boundary set/get failed");
  }
}

auto run_bits(const benchmark::Options &options) -> void {
  // --size is bytes: the bit-vector dataset has size * 8 addressable bits.
  const auto bit_count =
      static_cast<std::uint64_t>(options.size) * kBitsPerByte;
  validate_bit_boundaries(bit_count);

  benchmark::run("bits", "builder.zero_initialize", "Mbits/s",
                 static_cast<double>(bit_count) / kPerMillion, options,
                 [bit_count] {
                   const bits::bit_vector::builder builder(bit_count);
                   benchmark::consume(builder.get(bit_count - 1));
                 });

  const auto set_count = (bit_count + 3) / 4;
  benchmark::run(
      "bits", "builder.set_every_fourth", "Mvalues/s",
      static_cast<double>(set_count) / kPerMillion, options, [bit_count] {
        bits::bit_vector::builder builder(bit_count);
        for (std::uint64_t position = 0; position < bit_count; position += 4) {
          builder.set(position);
        }
        benchmark::consume(builder.get(bit_count - 4));
      });

  bits::bit_vector::builder bit_data(bit_count);
  for (std::uint64_t position = 0; position < bit_count; position += 4) {
    bit_data.set(position);
  }
  const auto bit_query_count = std::min<std::size_t>(
      static_cast<std::size_t>(bit_count), kMaxRandomQueries);
  const auto random_bit_indices = make_random_indices({
      .count = bit_query_count,
      .dataset_size = static_cast<std::size_t>(bit_count),
      .seed = UINT64_C(0x4249545341434345),
  });
  benchmark::run("bits", "builder.get_contiguous", "Mvalues/s",
                 static_cast<double>(bit_count) / kPerMillion, options,
                 [&bit_data, bit_count] {
                   std::uint64_t checksum = 0;
                   for (std::uint64_t position = 0; position < bit_count;
                        ++position) {
                     checksum += bit_data.get(position);
                   }
                   benchmark::consume(checksum);
                 });
  benchmark::run("bits", "builder.get_pseudorandom_bounded", "Mvalues/s",
                 static_cast<double>(bit_query_count) / kPerMillion, options,
                 [&bit_data, &random_bit_indices] {
                   std::uint64_t checksum = 0;
                   for (const auto index : random_bit_indices) {
                     checksum += bit_data.get(index);
                   }
                   benchmark::consume(checksum);
                 });

  // A raw uint64_t input dataset uses approximately --size bytes. The
  // compact payload is smaller and varies with the encoded width.
  const auto value_count = options.size / sizeof(std::uint64_t);
  const auto compact_query_count =
      std::min<std::size_t>(value_count, kMaxRandomQueries);
  for (const auto width : kWidths) {
    const auto values = make_values({.count = value_count, .width = width});
    bits::compact_vector packed;
    packed.build(values.begin(), values.size());
    for (std::size_t index = 0; index < value_count; ++index) {
      benchmark::require(packed.access(index) == values.at(index),
                         "compact_vector packed value mismatch");
    }

    const auto width_label = std::to_string(width);
    const auto build_name = "compact.build.width_" + width_label;
    benchmark::run("bits", build_name, "Mvalues/s",
                   static_cast<double>(value_count) / kPerMillion, options,
                   [&values] {
                     bits::compact_vector result;
                     result.build(values.begin(), values.size());
                     benchmark::consume(result.access(values.size() - 1));
                   });

    const auto contiguous_name =
        "compact.access_contiguous.width_" + width_label;
    benchmark::run("bits", contiguous_name, "Mvalues/s",
                   static_cast<double>(value_count) / kPerMillion, options,
                   [&packed, value_count] {
                     std::uint64_t checksum = 0;
                     for (std::size_t index = 0; index < value_count; ++index) {
                       checksum += packed.access(index);
                     }
                     benchmark::consume(checksum);
                   });

    const auto random_indices = make_random_indices({
        .count = compact_query_count,
        .dataset_size = value_count,
        .seed = UINT64_C(0x5041434b45440000) + width,
    });
    const auto random_name =
        "compact.access_pseudorandom_bounded.width_" + width_label;
    benchmark::run("bits", random_name, "Mvalues/s",
                   static_cast<double>(compact_query_count) / kPerMillion,
                   options, [&packed, &random_indices] {
                     std::uint64_t checksum = 0;
                     for (const auto index : random_indices) {
                       checksum += packed.access(index);
                     }
                     benchmark::consume(checksum);
                   });
  }
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "bits", run_bits);
}
