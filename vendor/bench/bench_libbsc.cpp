#include "benchmark.hpp"
#include "libbsc.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Setting {
  int hash_size;
  int min_length;
  const char *name;
};

constexpr std::array<Setting, 2> settings{
    Setting{.hash_size = 0, .min_length = 0, .name = "lzp_0_0"},
    Setting{.hash_size = 16, .min_length = 128, .name = "lzp_16_128"},
};
constexpr std::array<const char *, 3> patterns{"dna", "qualities", "random"};
constexpr double kBytesPerMebibyte = 1048576.0;

struct Dataset {
  std::string pattern;
  std::vector<unsigned char> input;
  std::array<std::vector<unsigned char>, settings.size()> compressed;
};

auto check_block_size(int block_size, std::size_t capacity) -> void {
  benchmark::require(block_size >= LIBBSC_HEADER_SIZE &&
                         std::cmp_less_equal(block_size, capacity),
                     "libbsc compression failed or returned an invalid size");
}

auto prepare_dataset(const benchmark::Options &options, const char *pattern)
    -> Dataset {
  Dataset dataset{
      .pattern = pattern,
      .input = benchmark::make_bytes(options.size, pattern),
      // Trailing-comma policy differs across CI LLVM versions; follow
      // clang-format.
      .compressed = {}, // NOLINT(readability-trailing-comma)
  };
  const int original_size = static_cast<int>(dataset.input.size());
  std::vector<unsigned char> restored(options.size);
  for (std::size_t i = 0; i < settings.size(); ++i) {
    auto &block = dataset.compressed.at(i);
    block.resize(options.size + LIBBSC_HEADER_SIZE);
    const int compressed_size =
        bsc_compress(dataset.input.data(), block.data(), original_size,
                     settings.at(i).hash_size, settings.at(i).min_length);
    check_block_size(compressed_size, block.size());
    block.resize(static_cast<std::size_t>(compressed_size));
    int header_block_size = 0;
    int header_data_size = 0;
    benchmark::require(bsc_block_info(block.data(), compressed_size,
                                      &header_block_size,
                                      &header_data_size) == LIBBSC_NO_ERROR &&
                           header_block_size == compressed_size &&
                           header_data_size == original_size,
                       "libbsc block information mismatch");
    const auto original_block = block;
    benchmark::require(bsc_decompress(block.data(), compressed_size,
                                      restored.data(),
                                      original_size) == LIBBSC_NO_ERROR,
                       "libbsc decompression failed");
    benchmark::require(restored == dataset.input, "libbsc round trip mismatch");
    benchmark::require(block == original_block,
                       "libbsc decompression modified its input");
    benchmark::require(dataset.input ==
                           benchmark::make_bytes(options.size, pattern),
                       "libbsc compression modified its input");
  }
  return dataset;
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  benchmark::require(options.size <= static_cast<std::size_t>(
                                         std::numeric_limits<int>::max()) -
                                         LIBBSC_HEADER_SIZE,
                     "input is too large for libbsc");
  benchmark::require(bsc_init() == LIBBSC_NO_ERROR,
                     "libbsc initialization failed");

  std::vector<Dataset> datasets;
  datasets.reserve(patterns.size());
  for (const char *pattern : patterns) {
    datasets.push_back(prepare_dataset(options, pattern));
  }

  const int original_size = static_cast<int>(options.size);
  const double mib = static_cast<double>(options.size) / kBytesPerMebibyte;
  std::vector<unsigned char> output(options.size + LIBBSC_HEADER_SIZE);
  for (const auto &dataset : datasets) {
    for (std::size_t i = 0; i < settings.size(); ++i) {
      const auto &setting = settings.at(i);
      const auto &block = dataset.compressed.at(i);
      const std::string suffix = dataset.pattern + "_" + setting.name;

      // Out-of-place calls reuse caller buffers; libbsc's internal allocation,
      // copying and any automatic stored-block fallback remain in the timing.
      benchmark::run(
          "libbsc", "compress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int size =
                bsc_compress(dataset.input.data(), output.data(), original_size,
                             setting.hash_size, setting.min_length);
            check_block_size(size, output.size());
            benchmark::consume(static_cast<std::uint64_t>(size) +
                               output.at(static_cast<std::size_t>(size) - 1));
          });
      benchmark::run(
          "libbsc", "decompress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int result =
                bsc_decompress(block.data(), static_cast<int>(block.size()),
                               output.data(), original_size);
            benchmark::require(result == LIBBSC_NO_ERROR,
                               "libbsc decompression failed");
            benchmark::consume(output.front() + output.at(options.size - 1));
          });
    }
  }
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(
      argc, argv, "libbsc",
      [](const benchmark::Options &options) { run_benchmarks(options); });
}
