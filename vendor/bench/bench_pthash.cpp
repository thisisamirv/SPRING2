#include "benchmark.hpp"
#include "pthash.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace {

class TemporaryDirectory {
public:
  TemporaryDirectory() {
    const auto parent = std::filesystem::temp_directory_path();
    std::random_device random;
    for (unsigned attempt = 0; attempt != 128; ++attempt) {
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
  TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;

  ~TemporaryDirectory() {
    if (!path_.empty()) {
      std::error_code ignored;
      std::filesystem::remove_all(path_, ignored);
    }
  }

  const std::filesystem::path &path() const { return path_; }

private:
  std::filesystem::path path_;
};

// The retained internal builder reports seed retries to stdout.
class RedirectBuilderOutput {
public:
  RedirectBuilderOutput() : previous_(std::cout.rdbuf(std::cerr.rdbuf())) {}
  ~RedirectBuilderOutput() { std::cout.rdbuf(previous_); }

private:
  std::streambuf *previous_;
};

void validate(const pthash::single_phf &phf,
              const std::vector<std::uint64_t> &keys) {
  benchmark::require(phf.table_size() >= keys.size(),
                     "invalid pthash table size");
  std::vector<bool> occupied(phf.table_size(), false);
  for (const auto key : keys) {
    const auto slot = phf(key);
    benchmark::require(slot < phf.table_size(), "pthash lookup out of range");
    benchmark::require(!occupied[slot], "pthash lookup collision");
    benchmark::require(phf(key) == slot, "inconsistent pthash lookup");
    occupied[slot] = true;
  }
}

void run_benchmarks(const benchmark::Options &options) {
  const std::size_t count =
      std::max<std::size_t>(1024, options.size / sizeof(std::uint64_t));
  std::vector<std::uint64_t> keys(count);
  std::uint64_t state = UINT64_C(0x535052494e473200);
  for (auto &key : keys) {
    key = benchmark::random_u64(state);
  }
  auto sorted_keys = keys;
  std::sort(sorted_keys.begin(), sorted_keys.end());
  benchmark::require(std::adjacent_find(sorted_keys.begin(),
                                        sorted_keys.end()) == sorted_keys.end(),
                     "benchmark keys are not unique");
  sorted_keys.clear();
  sorted_keys.shrink_to_fit();

  const auto table_size = static_cast<std::uint64_t>(
      static_cast<double>(count) / pthash::constants::load_factor);
  const auto bitmap_bytes = 8 * ((table_size + 63) / 64);
  const auto minimum_ram =
      bitmap_bytes + pthash::search_cache_size * sizeof(std::uint64_t) + 4096;
  pthash::build_configuration config;
  // Four mapping runs at the default size, while keeping small inputs
  // practical.
  config.ram = std::max<std::uint64_t>(
      {256 * 1024, count * sizeof(pthash::bucket_payload_pair) / 4,
       minimum_ram});
  TemporaryDirectory directory;
  config.tmp_dir = directory.path().string();

  pthash::single_phf internal;
  pthash::single_phf external;
  auto build_internal = [&] {
    pthash::single_phf next;
    {
      RedirectBuilderOutput redirect;
      next.build_in_internal_memory(keys.begin(), keys.size());
    }
    internal = std::move(next);
    benchmark::consume(internal.table_size());
  };
  auto build_external = [&] {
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

  const double work = static_cast<double>(count);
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

int main(int argc, char **argv) {
  return benchmark::run_main(argc, argv, "pthash", run_benchmarks);
}
