#include "benchmark.hpp"
#include "libbsc.h"

#include <array>
#include <limits>
#include <string>
#include <vector>

namespace {

struct Setting {
  int hash_size;
  int min_length;
  const char *name;
};

constexpr std::array<Setting, 2> settings{
    {{0, 0, "lzp_0_0"}, {16, 128, "lzp_16_128"}}};
constexpr std::array<const char *, 3> patterns{{"dna", "qualities", "random"}};

struct Dataset {
  std::string pattern;
  std::vector<unsigned char> input;
  std::array<std::vector<unsigned char>, settings.size()> compressed;
};

void check_block_size(int block_size, std::size_t capacity) {
  benchmark::require(block_size >= LIBBSC_HEADER_SIZE &&
                         static_cast<std::size_t>(block_size) <= capacity,
                     "libbsc compression failed or returned an invalid size");
}

Dataset prepare_dataset(const benchmark::Options &options,
                        const char *pattern) {
  Dataset dataset{pattern, benchmark::make_bytes(options.size, pattern), {}};
  const int input_size = static_cast<int>(dataset.input.size());
  std::vector<unsigned char> restored(options.size);
  for (std::size_t i = 0; i < settings.size(); ++i) {
    auto &block = dataset.compressed[i];
    block.resize(options.size + LIBBSC_HEADER_SIZE);
    const int block_size =
        bsc_compress(dataset.input.data(), block.data(), input_size,
                     settings[i].hash_size, settings[i].min_length);
    check_block_size(block_size, block.size());
    block.resize(static_cast<std::size_t>(block_size));
    int header_block_size = 0;
    int header_data_size = 0;
    benchmark::require(
        bsc_block_info(block.data(), block_size, &header_block_size,
                       &header_data_size) == LIBBSC_NO_ERROR &&
            header_block_size == block_size && header_data_size == input_size,
        "libbsc block information mismatch");
    const auto original_block = block;
    benchmark::require(bsc_decompress(block.data(), block_size, restored.data(),
                                      input_size) == LIBBSC_NO_ERROR,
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

void run_benchmarks(const benchmark::Options &options) {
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

  const int input_size = static_cast<int>(options.size);
  const double mib = static_cast<double>(options.size) / 1048576.0;
  std::vector<unsigned char> output(options.size + LIBBSC_HEADER_SIZE);
  for (const auto &dataset : datasets) {
    for (std::size_t i = 0; i < settings.size(); ++i) {
      const auto &setting = settings[i];
      const auto &block = dataset.compressed[i];
      const std::string suffix = dataset.pattern + "_" + setting.name;

      // Out-of-place calls reuse caller buffers; libbsc's internal allocation,
      // copying and any automatic stored-block fallback remain in the timing.
      benchmark::run(
          "libbsc", "compress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int size =
                bsc_compress(dataset.input.data(), output.data(), input_size,
                             setting.hash_size, setting.min_length);
            check_block_size(size, output.size());
            benchmark::consume(static_cast<std::uint64_t>(size) +
                               output[static_cast<std::size_t>(size) - 1]);
          });
      benchmark::run(
          "libbsc", "decompress_out_of_place_reused_" + suffix, "MiB/s", mib,
          options, [&] {
            const int result =
                bsc_decompress(block.data(), static_cast<int>(block.size()),
                               output.data(), input_size);
            benchmark::require(result == LIBBSC_NO_ERROR,
                               "libbsc decompression failed");
            benchmark::consume(output.front() + output[options.size - 1]);
          });
    }
  }
}

} // namespace

int main(int argc, char **argv) {
  return benchmark::run_main(
      argc, argv, "libbsc",
      [](const benchmark::Options &options) { run_benchmarks(options); });
}
