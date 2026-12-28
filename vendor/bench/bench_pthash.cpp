#include "benchmark.hpp"
#include "pthash.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

class TemporaryDirectory {
public:
  TemporaryDirectory() {
    const auto parent = std::filesystem::temp_directory_path();
    std::random_device random;
    constexpr unsigned kDirectoryAttempts = 128;
    for (unsigned attempt = 0; attempt != kDirectoryAttempts; ++attempt) {
      const auto name =
          std::string("spring-pthash-bench-") +
          std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()) +
          "-" + std::to_string(random()) + "-" + std::to_string(attempt);
      auto candidate = parent / name;
      std::error_code error;
      if (std::filesystem::create_directory(candidate, error)) {
        path_ = std::move(candidate);
        return;
      }
      if (error) {
        throw std::filesystem::filesystem_error(
            "cannot create pthash benchmark directory", candidate, error);
      }
    }
    throw std::runtime_error(
        "cannot choose a unique pthash benchmark directory");
  }

  TemporaryDirectory(const TemporaryDirectory &) = delete;
  auto operator=(const TemporaryDirectory &) -> TemporaryDirectory & = delete;
  TemporaryDirectory(TemporaryDirectory &&) = delete;
  auto operator=(TemporaryDirectory &&) -> TemporaryDirectory & = delete;

  ~TemporaryDirectory() noexcept {
    try {
      if (!path_.empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
      }
    } catch (...) {
      // Best-effort diagnostic from noexcept cleanup.
      static_cast<void>(
          std::fputs("could not remove temporary pthash directory\n", stderr));
    }
  }

  [[nodiscard]] auto path() const -> const std::filesystem::path & {
    return path_;
  }

private:
  std::filesystem::path path_;
};

// The retained internal builder reports seed retries to stdout.
class RedirectBuilderOutput {
public:
  RedirectBuilderOutput() : previous_(std::cout.rdbuf(std::cerr.rdbuf())) {}
  RedirectBuilderOutput(const RedirectBuilderOutput &) = delete;
  auto operator=(const RedirectBuilderOutput &)
      -> RedirectBuilderOutput & = delete;
  RedirectBuilderOutput(RedirectBuilderOutput &&) = delete;
  auto operator=(RedirectBuilderOutput &&) -> RedirectBuilderOutput & = delete;

  ~RedirectBuilderOutput() noexcept {
    try {
      std::cout.rdbuf(previous_);
    } catch (...) {
      static_cast<void>(
          std::fputs("could not restore pthash builder output\n", stderr));
    }
  }

private:
  std::streambuf *previous_;
};

auto validate(const pthash::single_phf &phf,
              const std::vector<std::uint64_t> &keys) -> void {
  benchmark::require(phf.table_size() >= keys.size(),
                     "invalid pthash table size");
  std::vector<bool> occupied(phf.table_size(), false);
  for (const auto key : keys) {
    const auto slot = phf(key);
    benchmark::require(slot < phf.table_size(), "pthash lookup out of range");
    benchmark::require(!occupied.at(slot), "pthash lookup collision");
    benchmark::require(phf(key) == slot, "inconsistent pthash lookup");
    occupied.at(slot) = true;
  }
}

auto run_benchmarks(const benchmark::Options &options) -> void {
  constexpr std::size_t kMinKeyCount = 1024;
  constexpr std::uint64_t kBitmapWordBits =
      std::numeric_limits<std::uint64_t>::digits;
  constexpr std::uint64_t kMinScratchBytes = 4096;
  constexpr std::uint64_t kMinMappingRamBytes = std::uint64_t{256} * 1024U;
  const std::size_t count =
      std::max<std::size_t>(kMinKeyCount, options.size / sizeof(std::uint64_t));
  std::vector<std::uint64_t> keys(count);
  std::uint64_t state = UINT64_C(0x535052494e473200);
  for (auto &key : keys) {
    key = benchmark::random_u64(state);
  }
  auto sorted_keys = keys;
  std::ranges::sort(sorted_keys);
  benchmark::require(std::ranges::adjacent_find(sorted_keys) ==
                         sorted_keys.end(),
                     "benchmark keys are not unique");
  sorted_keys.clear();
  sorted_keys.shrink_to_fit();

  const auto table_size = static_cast<std::uint64_t>(
      static_cast<double>(count) / pthash::constants::load_factor);
  const auto bitmap_bytes =
      sizeof(std::uint64_t) *
      ((table_size + kBitmapWordBits - 1) / kBitmapWordBits);
  const auto minimum_ram = bitmap_bytes +
                           (pthash::search_cache_size * sizeof(std::uint64_t)) +
                           kMinScratchBytes;
  pthash::build_configuration config;
  // Four mapping runs at the default size, while keeping small inputs
  // practical.
  config.ram = std::max<std::uint64_t>({
      kMinMappingRamBytes,
      count * sizeof(pthash::bucket_payload_pair) / 4U,
      minimum_ram,
  });
  const TemporaryDirectory directory;
  config.tmp_dir = directory.path().string();

  pthash::single_phf internal;
  pthash::single_phf external;
  const auto build_internal = [&] {
    pthash::single_phf next;
    {
      const RedirectBuilderOutput redirect;
      next.build_in_internal_memory(keys.begin(), keys.size());
    }
    internal = std::move(next);
    benchmark::consume(internal.table_size());
  };
  const auto build_external = [&] {
    pthash::single_phf next;
    next.build_in_external_memory(keys.begin(), keys.size(), config);
    external = std::move(next);
    benchmark::consume(external.table_size());
  };

  // The key sequence is deterministic; each construction chooses its own seed.
  build_internal();
  build_external();
  validate(internal, keys);
  validate(external, keys);

  const auto work = static_cast<double>(count);
  benchmark::run("pthash", "build_internal", "keys/s", work, options,
                 build_internal);
  validate(internal, keys);
  benchmark::run("pthash", "build_external", "keys/s", work, options,
                 build_external);
  validate(external, keys);

  auto lookup = [&](const pthash::single_phf &phf) {
    std::uint64_t checksum = 0;
    for (const auto key : keys) {
      checksum += phf(key);
    }
    benchmark::consume(checksum);
  };
  benchmark::run("pthash", "lookup_internal", "keys/s", work, options,
                 [&] { lookup(internal); });
  benchmark::run("pthash", "lookup_external", "keys/s", work, options,
                 [&] { lookup(external); });
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(argc, argv, "pthash", run_benchmarks);
}
