#include "benchmark.hpp"
#include "bits.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr double kPerMillion = 1'000'000.0;
constexpr std::size_t kMaxRandomQueries = 1U << 20;
constexpr std::array<std::uint64_t, 6> kWidths = {4, 8, 12, 16, 24, 32};

std::vector<std::uint64_t> make_values(std::size_t count, std::uint64_t width) {
  const std::uint64_t mask = (std::uint64_t(1) << width) - 1;
  std::vector<std::uint64_t> values(count);
  std::uint64_t state = UINT64_C(0x4249545342454e43);
  for (auto &value : values) {
    value = benchmark::random_u64(state) & mask;
  }
  // Ensure compact_vector::build infers the requested fixed width.
  values.back() = mask;
  return values;
}

std::vector<std::size_t> make_random_indices(std::size_t count,
                                             std::size_t dataset_size,
                                             std::uint64_t seed) {
  std::vector<std::size_t> indices(count);
  for (auto &index : indices) {
    index =
        static_cast<std::size_t>(benchmark::random_u64(seed) % dataset_size);
  }
  return indices;
}

void validate_bit_boundaries(std::uint64_t bit_count) {
  std::vector<std::uint64_t> positions = {
      0, 1, 62, 63, 64, 65, bit_count - 2, bit_count - 1};
  std::sort(positions.begin(), positions.end());
  positions.erase(std::unique(positions.begin(), positions.end()),
                  positions.end());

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

void run_bits(const benchmark::Options &options) {
  // --size is bytes: the bit-vector dataset has size * 8 addressable bits.
  const auto bit_count = static_cast<std::uint64_t>(options.size) * 8;
  validate_bit_boundaries(bit_count);

  benchmark::run("bits", "builder.zero_initialize", "Mbits/s",
                 static_cast<double>(bit_count) / kPerMillion, options,
                 [bit_count] {
                   bits::bit_vector::builder builder(bit_count);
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
  const auto random_bit_indices =
      make_random_indices(bit_query_count, static_cast<std::size_t>(bit_count),
                          UINT64_C(0x4249545341434345));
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
    const auto values = make_values(value_count, width);
    bits::compact_vector packed;
    packed.build(values.begin(), values.size());
    for (std::size_t index = 0; index < value_count; ++index) {
      benchmark::require(packed.access(index) == values[index],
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

    const auto random_indices = make_random_indices(
        compact_query_count, value_count, UINT64_C(0x5041434b45440000) + width);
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

int main(int argc, char **argv) {
  return benchmark::run_main(argc, argv, "bits", run_bits);
}
