// Merged unit tests. Sources: reorder_performance_unit_tests.cpp,
// reorder_quality_id_unit_tests.cpp, bucket_offset_scan_unit_tests.cpp
#include "../../src/compression/bitset_dictionary.h"
#include "../../src/reorder/reorder_chunk_config.h"
#include "../../src/reorder/reorder_secondary_index.h"
#include "../../src/reorder/reorder_shift_config.h"
#include "../../vendor/pthash.hpp"
#include "../support/doctest/doctest.h"
#include "bitset_dictionary.h"
#include "dna_utils.h"
#include "params.h"
#include "quality_id_reordering.h"
#include "raii.h"
#include "read_reordering.h"
#include "read_reordering_impl.h"
#include "resource/disk_manager.h"
#include "test_environment.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <ios>
#include <latch>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// --- from reorder_performance_unit_tests.cpp ---

namespace {

constexpr std::size_t kReadBitsetBits = 64;
constexpr int kDefaultCompressionLevel = 6;
constexpr int kHighestLowCompressionLevel = 5;
constexpr int kTypicalIlluminaReadLength = 151;
constexpr int kHalfTypicalReadLength = 75;
constexpr int kExpectedCoarseMaxShift = 50;
constexpr uint64_t kExpectedBitsetBytesPerRead = 40;
constexpr std::chrono::seconds kExpectedProgressInterval{60};

auto deterministic_test_values(uint64_t seed) {
  return [seed, index = uint64_t{0}]() mutable {
    return pthash::xxhash_64::hash(index++, seed);
  };
}

auto settings(int max_readlen, int compression_level = kDefaultCompressionLevel,
              const char *max_shift_env = nullptr,
              const char *shift_step_env = nullptr)
    -> spring::ReorderShiftSettings {
  return spring::compute_reorder_shift_settings(max_readlen, compression_level,
                                                max_shift_env, shift_step_env);
}

auto check_unique_slots(const spring::boophf_t &index,
                        const std::vector<uint64_t> &keys) -> void {
  std::vector<uint8_t> used(index.table_size());
  for (const auto key : keys) {
    const uint64_t slot = index(key);
    REQUIRE(slot < used.size());
    CHECK(used.at(static_cast<std::size_t>(slot)) == 0);
    used.at(static_cast<std::size_t>(slot)) = 1;
  }
}

auto expected_secondary_matches(
    const std::vector<std::bitset<kReadBitsetBits>> &reads,
    const std::vector<bool> &active, uint64_t reference, uint64_t mask,
    uint32_t first, uint32_t last) -> std::vector<uint32_t> {
  std::vector<uint32_t> expected;
  for (uint32_t id = last;; --id) {
    if (active.at(id) && std::popcount((reference ^ reads.at(id).to_ullong()) &
                                       mask) <= spring::THRESH_REORDER) {
      expected.push_back(id);
    }
    if (id == first) {
      break;
    }
  }
  return expected;
}

} // namespace

TEST_CASE("PTHash file mappings preserve bytes and support reopening") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-pthash-map-" + std::to_string(tick));
  const std::string expected = "mapped pthash data";
  {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(expected.data(),
                 static_cast<std::streamsize>(expected.size()));
    REQUIRE(output.good());
  }
  for (const int advice : {mm::advice::normal, mm::advice::sequential}) {
    mm::file_source<char> input(path.string(), advice);
    CHECK(input.bytes() == expected.size());
    CHECK(std::string(input.data(), input.size()) == expected);
    input.close();
  }
  CHECK(std::filesystem::remove(path));
}

TEST_CASE("Secondary index preserves ordered masked Hamming matches") {
  constexpr std::size_t kReadCount = 257;
  constexpr uint64_t kSeed = 741;
  constexpr int kTrials = 200;
  constexpr std::size_t kDeletedRead = 200;
  constexpr std::size_t kDeletedRangeBegin = 64;
  constexpr std::size_t kDeletedRangeEnd = 128;
  auto next_value = deterministic_test_values(kSeed);
  std::vector<std::bitset<kReadBitsetBits>> reads(kReadCount);
  std::vector<uint32_t> ids(kReadCount);
  std::vector<bool> active(kReadCount, true);
  for (std::size_t i = 0; i < kReadCount; ++i) {
    ids.at(i) = static_cast<uint32_t>(i);
    reads.at(i) = std::bitset<kReadBitsetBits>(next_value());
  }
  spring::detail::ReorderSecondaryBucket bucket(ids, reads);
  for (std::size_t i = kDeletedRangeBegin; i < kDeletedRangeEnd; ++i) {
    bucket.erase(static_cast<uint32_t>(i));
    active.at(i) = false;
  }
  bucket.erase(kDeletedRead);
  active.at(kDeletedRead) = false;

  int trials_with_matches = 0;
  for (int trial = 0; trial < kTrials; ++trial) {
    const uint64_t reference = next_value();
    const uint64_t random_mask = next_value();
    const uint64_t mask =
        trial % 2 == 0 ? random_mask & next_value() : random_mask;
    const auto first = static_cast<uint32_t>(next_value() % kReadCount);
    const auto last =
        first + static_cast<uint32_t>(next_value() % (kReadCount - first));
    std::vector<uint32_t> actual;
    CHECK_FALSE(
        bucket.find(reference, mask, first, last, [&](uint32_t read_id) {
          actual.push_back(read_id);
          return false;
        }));
    const auto expected =
        expected_secondary_matches(reads, active, reference, mask, first, last);
    CHECK(actual == expected);
    if (!expected.empty()) {
      ++trials_with_matches;
      uint32_t found = 0;
      CHECK(bucket.find(reference, mask, first, last, [&](uint32_t read_id) {
        found = read_id;
        return true;
      }));
      CHECK(found == expected.front());
    }
  }
  CHECK(trials_with_matches > 0);
  CHECK(trials_with_matches < kTrials);
}

TEST_CASE("Secondary index preserves the candidate snapshot limit") {
  constexpr uint32_t kReadCount = spring::MAX_SEARCH_REORDER + 128;
  std::vector<std::bitset<kReadBitsetBits>> reads(kReadCount);
  std::vector<uint32_t> ids(kReadCount);
  for (uint32_t id = 0; id < kReadCount; ++id) {
    ids.at(id) = id;
  }
  const spring::detail::ReorderSecondaryBucket bucket(ids, reads);
  constexpr uint32_t kFirst = kReadCount - spring::MAX_SEARCH_REORDER;
  uint32_t expected = kReadCount - 1;
  uint32_t match_count = 0;
  CHECK_FALSE(bucket.find(0, 0, kFirst, kReadCount - 1, [&](uint32_t read_id) {
    CHECK(read_id == expected);
    --expected;
    ++match_count;
    return false;
  }));
  CHECK(match_count == spring::MAX_SEARCH_REORDER);
}

TEST_CASE("Secondary index filters exactly with sparse indexed bits") {
  constexpr std::size_t kReadCount = 129;
  constexpr uint64_t kIndexedBits = 0x00ff00ff00ff00ffULL;
  constexpr uint64_t kSeed = 1234;
  constexpr int kTrials = 100;
  constexpr uint32_t kDeletedRead = 64;
  auto next_value = deterministic_test_values(kSeed);
  std::vector<std::bitset<kReadBitsetBits>> reads(kReadCount);
  std::vector<uint32_t> ids(kReadCount);
  std::vector<bool> active(kReadCount, true);
  for (std::size_t i = 0; i < kReadCount; ++i) {
    ids.at(i) = static_cast<uint32_t>(i);
    reads.at(i) = std::bitset<kReadBitsetBits>(next_value());
  }
  spring::detail::ReorderSecondaryBucket bucket(ids, reads, kIndexedBits);
  bucket.erase(kDeletedRead);
  active.at(kDeletedRead) = false;
  int trials_with_matches = 0;
  for (int trial = 0; trial < kTrials; ++trial) {
    const uint64_t reference = next_value();
    const uint64_t mask = next_value() & kIndexedBits;
    std::vector<uint32_t> actual;
    CHECK_FALSE(
        bucket.find(reference, mask, 0, kReadCount - 1, [&](uint32_t read_id) {
          actual.push_back(read_id);
          return false;
        }));
    const auto expected = expected_secondary_matches(reads, active, reference,
                                                     mask, 0, kReadCount - 1);
    CHECK(actual == expected);
    if (!expected.empty()) {
      ++trials_with_matches;
    }
  }
  CHECK(trials_with_matches > 0);
  CHECK(trials_with_matches < kTrials);
}

TEST_CASE("Secondary index applies the exact mismatch threshold") {
  const std::array<uint32_t, 3> ids = {0, 1, 2};
  const std::array<std::bitset<kReadBitsetBits>, 3> reads = {
      std::bitset<kReadBitsetBits>{0xf},
      std::bitset<kReadBitsetBits>{0x1f},
      std::bitset<kReadBitsetBits>{0xffff000f},
  };
  constexpr uint64_t kMask = 0xff;
  const spring::detail::ReorderSecondaryBucket bucket(ids, reads, kMask);
  std::vector<uint32_t> matches;
  CHECK_FALSE(bucket.find(0, kMask, 0, 2, [&](uint32_t read_id) {
    matches.push_back(read_id);
    return false;
  }));
  const std::vector<uint32_t> expected = {2, 0};
  CHECK(matches == expected);
}

TEST_CASE("Secondary index handles empty blocks and concurrent deletions") {
  constexpr std::size_t kReadCount = 4200;
  std::vector<std::bitset<kReadBitsetBits>> reads(kReadCount);
  std::vector<uint32_t> ids(kReadCount);
  for (std::size_t i = 0; i < kReadCount; ++i) {
    ids.at(i) = static_cast<uint32_t>(i);
  }
  spring::detail::ReorderSecondaryBucket bucket(ids, reads);
  std::atomic<bool> done{false};
  std::latch reader_started(1);
  auto reader = std::async(std::launch::async, [&] {
    reader_started.count_down();
    while (true) {
      uint32_t previous = kReadCount;
      bool ordered = true;
      bucket.find(0, ~uint64_t{0}, 0, kReadCount - 1, [&](uint32_t read_id) {
        ordered = ordered && read_id < previous;
        previous = read_id;
        return false;
      });
      if (!ordered) {
        return false;
      }
      if (done.load(std::memory_order_relaxed)) {
        break;
      }
    }
    return true;
  });
  reader_started.wait();
  std::vector<std::future<void>> workers;
  workers.reserve(4);
  for (uint32_t lane = 0; lane < 4; ++lane) {
    workers.push_back(std::async(std::launch::async, [&, lane] {
      for (uint32_t id = lane; id < kReadCount - 1; id += 4) {
        bucket.erase(id);
      }
    }));
  }
  for (auto &worker : workers) {
    worker.get();
  }
  done.store(true, std::memory_order_relaxed);
  CHECK(reader.get());
  uint32_t found = 0;
  CHECK(bucket.find(0, ~uint64_t{0}, 0, kReadCount - 1, [&](uint32_t read_id) {
    found = read_id;
    return true;
  }));
  CHECK(found == kReadCount - 1);
  bucket.erase(kReadCount - 1);
  CHECK_FALSE(bucket.find(0, ~uint64_t{0}, 0, kReadCount - 1,
                          [](uint32_t) { return true; }));
}

namespace {

constexpr uint64_t kSecondaryMetadataBytes =
    2 * sizeof(std::unique_ptr<spring::detail::ReorderSecondaryBucket>);
constexpr uint64_t kSecondaryCandidatesBytes =
    2 * sizeof(std::pair<uint32_t, uint32_t>);
constexpr uint32_t kSecondaryReadsPerBucket = 64;
constexpr uint32_t kSecondaryTestReadCount = 2 * kSecondaryReadsPerBucket;
constexpr uint64_t kSecondaryBucketBytes =
    sizeof(spring::detail::ReorderSecondaryBucket) +
    (kSecondaryReadsPerBucket * sizeof(uint32_t)) +
    (kReadBitsetBits * sizeof(uint64_t)) + (2 * sizeof(uint64_t));

void check_secondary_small_budget(
    const spring::bbhashdict &dictionary,
    const std::vector<std::bitset<kReadBitsetBits>> &reads) {
  constexpr uint64_t kSmallBudgetBytes = 32;
  spring::detail::ReorderSecondaryIndex small;
  uint64_t small_budget = kSmallBudgetBytes;
  small.build(dictionary, reads, small_budget);
  CHECK(small.bucket_count() == 0);
}

void check_secondary_tight_budget(
    const spring::bbhashdict &dictionary,
    const std::vector<std::bitset<kReadBitsetBits>> &reads) {
  uint64_t tight_budget = kSecondaryMetadataBytes + kSecondaryCandidatesBytes +
                          kSecondaryBucketBytes;
  spring::detail::ReorderSecondaryIndex tight;
  tight.build(dictionary, reads, tight_budget);
  CHECK(tight.bucket_count() == 1);
  CHECK(tight_budget == kSecondaryCandidatesBytes);
}

void check_secondary_sparse_budget(
    const spring::bbhashdict &dictionary,
    const std::vector<std::bitset<kReadBitsetBits>> &reads) {
  constexpr uint64_t kSparseBits = 0x0000ffffULL;
  constexpr uint64_t kSparseBucketBytes =
      sizeof(spring::detail::ReorderSecondaryBucket) +
      (kSecondaryReadsPerBucket * sizeof(uint32_t)) +
      (static_cast<uint64_t>(std::popcount(kSparseBits)) * sizeof(uint64_t)) +
      (2 * sizeof(uint64_t));
  uint64_t sparse_budget = kSecondaryMetadataBytes + kSecondaryCandidatesBytes +
                           (2 * kSparseBucketBytes);
  spring::detail::ReorderSecondaryIndex sparse;
  sparse.build(dictionary, reads, sparse_budget, kSparseBits);
  CHECK(sparse.bucket_count() == 2);
  CHECK(sparse_budget == kSecondaryCandidatesBytes);
}

void check_secondary_full_budget(
    const spring::bbhashdict &dictionary,
    const std::vector<std::bitset<kReadBitsetBits>> &reads) {
  spring::detail::ReorderSecondaryIndex index;
  constexpr uint64_t kBudget = 100000;
  uint64_t budget = kBudget;
  index.build(dictionary, reads, budget);
  CHECK(index.bucket_count() == 2);
  CHECK(budget ==
        kBudget - kSecondaryMetadataBytes - (2 * kSecondaryBucketBytes));
  REQUIRE(index.bucket(1) != nullptr);
  index.erase(1, kSecondaryTestReadCount - 1);
  uint32_t found = 0;
  CHECK(index.bucket(1)->find(0, ~uint64_t{0}, kSecondaryReadsPerBucket,
                              kSecondaryTestReadCount - 1,
                              [&](uint32_t read_id) {
                                found = read_id;
                                return true;
                              }));
  CHECK(found == kSecondaryTestReadCount - 2);
}

} // namespace

TEST_CASE("Secondary index respects its budget and crowded-bucket threshold") {
  spring::bbhashdict dictionary;
  dictionary.numkeys = 2;
  dictionary.dict_numreads = kSecondaryTestReadCount;
  dictionary.startpos = {0, kSecondaryReadsPerBucket, kSecondaryTestReadCount};
  dictionary.empty_bin.assign(2, 0);
  const std::vector<std::bitset<kReadBitsetBits>> reads(
      kSecondaryTestReadCount);
  for (uint32_t i = 0; i < kSecondaryTestReadCount; ++i) {
    dictionary.read_id.push_back(i);
  }
  check_secondary_small_budget(dictionary, reads);
  check_secondary_tight_budget(dictionary, reads);
  check_secondary_sparse_budget(dictionary, reads);
  check_secondary_full_budget(dictionary, reads);
}

TEST_CASE("pthash internal and external builds produce unique slots") {
  constexpr std::size_t kKeyCount = 4096;
  std::vector<uint64_t> keys(kKeyCount);
  for (uint64_t i = 0; i < keys.size(); ++i) {
    keys.at(static_cast<std::size_t>(i)) = i;
  }

  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() /
                   ("spring2-pthash-" + std::to_string(tick));
  REQUIRE(std::filesystem::create_directory(dir));

  pthash::build_configuration config;
  config.tmp_dir = dir.string();

  spring::boophf_t internal;
  internal.build_in_internal_memory(keys.data(), keys.size());
  check_unique_slots(internal, keys);

  constexpr uint64_t kSmallRamBytes = 16384;
  constexpr uint64_t kLargeRamBytes = 65536;
  for (const uint64_t ram : {kSmallRamBytes, kLargeRamBytes}) {
    CAPTURE(ram);
    config.ram = ram;
    spring::boophf_t external;
    external.build_in_external_memory(keys.data(), keys.size(), config);
    REQUIRE(internal.table_size() == external.table_size());
    check_unique_slots(external, keys);

    keys.back() = keys.front();
    CHECK_THROWS_AS(
        external.build_in_external_memory(keys.data(), keys.size(), config),
        pthash::seed_runtime_error);
    keys.back() = keys.size() - 1;
  }
  CHECK(std::filesystem::is_empty(dir));
  CHECK(std::filesystem::remove(dir));
}

TEST_CASE("concurrent external pthash builds use independent temporary files") {
  constexpr uint64_t kRamBytes = 65536;
  constexpr std::size_t kKeyCount = 2048;
  std::vector<uint64_t> keys(kKeyCount);
  for (uint64_t i = 0; i < keys.size(); ++i) {
    keys.at(static_cast<std::size_t>(i)) = i;
  }
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() /
                   ("spring2-pthash-concurrent-" + std::to_string(tick));
  REQUIRE(std::filesystem::create_directory(dir));
  const auto build = [&] {
    pthash::build_configuration config;
    config.tmp_dir = dir.string();
    config.ram = kRamBytes;
    spring::boophf_t index;
    index.build_in_external_memory(keys.data(), keys.size(), config);
    std::vector<uint8_t> slots(index.table_size());
    for (const auto key : keys) {
      const auto slot = index(key);
      if (slot >= slots.size() ||
          slots.at(static_cast<std::size_t>(slot)) != 0) {
        return false;
      }
      slots.at(static_cast<std::size_t>(slot)) = 1;
    }
    return true;
  };
  auto first = std::async(std::launch::async, build);
  auto second = std::async(std::launch::async, build);
  CHECK(first.get());
  CHECK(second.get());
  CHECK(std::filesystem::is_empty(dir));
  CHECK(std::filesystem::remove(dir));
}

TEST_CASE("external pthash memory budget is divided across dictionaries") {
  constexpr uint64_t kGiB = 1ULL << 30U;
  using spring::detail::external_mphf_ram_limit;
  CHECK(external_mphf_ram_limit({.default_limit = 8 * kGiB,
                                 .available_memory = 4 * kGiB,
                                 .num_dictionaries = 2}) == kGiB);
  CHECK(external_mphf_ram_limit({.default_limit = kGiB / 4,
                                 .available_memory = 4 * kGiB,
                                 .num_dictionaries = 2}) == kGiB / 4);
  CHECK(external_mphf_ram_limit({.default_limit = 8 * kGiB,
                                 .available_memory = 0,
                                 .num_dictionaries = 2}) == (64ULL << 20U));
}

TEST_CASE("dictionary without eligible reads rejects lookups") {
  constexpr uint32_t kReadCount = 2;
  constexpr uint16_t kDictionaryEnd = 15;
  constexpr uint16_t kShortReadLength = 8;
  std::array<std::bitset<kReadBitsetBits>, kReadCount> reads{};
  std::array<uint16_t, kReadCount> lengths{kShortReadLength, kDictionaryEnd};
  spring::bbhashdict dictionary;
  dictionary.start = 0;
  dictionary.end = kDictionaryEnd;
  spring::constructdictionary(reads.data(), &dictionary, lengths.data(),
                              {
                                  .numdict = 1,
                                  .numreads = kReadCount,
                                  .bpb = 2,
                                  .mphf_tmp_dir = {},
                              });
  CHECK(dictionary.numkeys == 0);
  CHECK(dictionary.dict_numreads == 0);
  CHECK(dictionary.lookup(42) == 0);
  CHECK(dictionary.read_id.empty());
  REQUIRE_FALSE(dictionary.startpos.empty());
  CHECK(dictionary.startpos.front() == 0);
}

TEST_CASE(
    "dictionary fingerprints retain eligible keys and reject absent probes") {
  const spring::ScopedParallelThreadBudget budget(2);
  constexpr uint32_t kReadCount = 4096;
  constexpr uint16_t kDictionaryEnd = 15;
  constexpr uint16_t kEligibleReadLength = 32;
  constexpr uint16_t kShortReadLength = 8;
  constexpr uint32_t kShortReadPeriod = 7;
  constexpr uint64_t kDictionaryKeyMask = UINT64_C(0xffffffff);
  constexpr uint64_t kFirstAbsentKey = kDictionaryKeyMask + 1;
  std::vector<std::bitset<kReadBitsetBits>> reads(kReadCount);
  std::vector<uint16_t> lengths(kReadCount, kEligibleReadLength);
  for (uint32_t index = 0; index < kReadCount; ++index) {
    reads.at(index) = std::bitset<kReadBitsetBits>(
        (static_cast<uint64_t>(index / 2) * UINT64_C(0x9e3779b97f4a7c15)));
    if (index % kShortReadPeriod == 0) {
      lengths.at(index) = kShortReadLength;
    }
  }
  spring::bbhashdict dictionary;
  dictionary.start = 0;
  dictionary.end = kDictionaryEnd;
  spring::constructdictionary(reads.data(), &dictionary, lengths.data(),
                              {
                                  .numdict = 1,
                                  .numreads = kReadCount,
                                  .bpb = 2,
                                  .mphf_tmp_dir = {},
                              });
  for (uint32_t index = 0; index < kReadCount; ++index) {
    if (std::cmp_less_equal(lengths.at(index), dictionary.end)) {
      continue;
    }
    const uint64_t key = reads.at(index).to_ullong() & kDictionaryKeyMask;
    const auto slot = (*dictionary.bphf)(key);
    CHECK(dictionary.lookup(key) == slot);
    dictionary.mark_empty_bin(slot);
    CHECK(dictionary.lookup(key) == slot);
  }
  size_t rejected = 0;
  for (uint64_t key = kFirstAbsentKey; key < kFirstAbsentKey + kReadCount;
       ++key) {
    const auto slot = dictionary.lookup(key);
    if (slot == dictionary.numkeys) {
      ++rejected;
    } else {
      // Fingerprint collisions still require the caller's exact-key check.
      CHECK(slot == (*dictionary.bphf)(key));
    }
  }
  CHECK(rejected > 0);
}

// ---------------------------------------------------------------------------
// Default level (6): Illumina-scale dense, ultra-long coarse
// ---------------------------------------------------------------------------

TEST_CASE("default level uses dense search for Illumina-scale reads") {
  for (int readlen : {50, 100, kTypicalIlluminaReadLength, 250, 300}) {
    CAPTURE(readlen);
    const auto shift = settings(readlen, kDefaultCompressionLevel);
    CHECK(shift.dense);
    CHECK(shift.shift_step == 1);
    CHECK(shift.maxshift == readlen / 2);
  }
}

TEST_CASE("default level keeps coarse search for ultra-long reads") {
  const auto shift = settings(1000, kDefaultCompressionLevel);
  CHECK_FALSE(shift.dense);
  CHECK(shift.shift_step == 2);
  CHECK(shift.maxshift == spring::kCoarseMaxReorderShift);
}

// ---------------------------------------------------------------------------
// High level (9): always dense
// ---------------------------------------------------------------------------

TEST_CASE("level 9 always uses dense search") {
  for (int readlen : {80, kTypicalIlluminaReadLength, 300, 1000, 10000}) {
    CAPTURE(readlen);
    const auto shift = settings(readlen, 9);
    CHECK(shift.dense);
    CHECK(shift.shift_step == 1);
    CHECK(shift.maxshift == readlen / 2);
  }
}

// ---------------------------------------------------------------------------
// Low levels (1-5): speed path for reads >100 bp
// ---------------------------------------------------------------------------

TEST_CASE("low levels keep dense search for classic short reads") {
  constexpr int kClassicReadLength = 100;
  for (int level : {1, 3, kHighestLowCompressionLevel}) {
    CAPTURE(level);
    const auto shift = settings(kClassicReadLength, level);
    CHECK(shift.dense);
    CHECK(shift.shift_step == 1);
    CHECK(shift.maxshift == kClassicReadLength / 2);
  }
}

TEST_CASE("low levels use coarse search for 151 bp Illumina") {
  for (int level : {1, 3, kHighestLowCompressionLevel}) {
    CAPTURE(level);
    const auto shift = settings(kTypicalIlluminaReadLength, level);
    CHECK_FALSE(shift.dense);
    CHECK(shift.shift_step == 2);
    CHECK(shift.maxshift == kExpectedCoarseMaxShift);
  }
}

TEST_CASE("low levels use coarse search for ultra-long reads") {
  const auto shift = settings(5000, 1);
  CHECK_FALSE(shift.dense);
  CHECK(shift.shift_step == 2);
  CHECK(shift.maxshift == kExpectedCoarseMaxShift);
}

// ---------------------------------------------------------------------------
// Boundary: Illumina short max and dense min level
// ---------------------------------------------------------------------------

TEST_CASE("Illumina short threshold is 300 bp") {
  CHECK(settings(300, kDefaultCompressionLevel).dense);
  CHECK_FALSE(settings(301, kDefaultCompressionLevel).dense);
}

TEST_CASE("dense reorder min level is 6") {
  CHECK(settings(kTypicalIlluminaReadLength, kDefaultCompressionLevel).dense);
  CHECK_FALSE(
      settings(kTypicalIlluminaReadLength, kHighestLowCompressionLevel).dense);
}

TEST_CASE("unset env vars do not mark overrides") {
  const auto shift =
      settings(kTypicalIlluminaReadLength, kDefaultCompressionLevel);
  CHECK_FALSE(shift.max_shift_overridden);
  CHECK_FALSE(shift.shift_step_overridden);
  CHECK_FALSE(shift.invalid_max_shift_override);
  CHECK_FALSE(shift.invalid_shift_step_override);
  CHECK_FALSE(shift.max_shift_uncapped);
}

// ---------------------------------------------------------------------------
// SPRING2_MAX_REORDER_SHIFT
// ---------------------------------------------------------------------------

TEST_CASE("valid MAX_REORDER_SHIFT raises the cap up to readlen/2") {
  // Level 1 would otherwise cap at 50 for 151 bp.
  const auto shift = settings(kTypicalIlluminaReadLength, 1, "75");
  CHECK(shift.maxshift == kHalfTypicalReadLength);
  CHECK(shift.max_shift_overridden);
  CHECK_FALSE(shift.max_shift_uncapped);
  CHECK_FALSE(shift.invalid_max_shift_override);
}

TEST_CASE("MAX_REORDER_SHIFT 0 removes the cap") {
  const auto shift = settings(kTypicalIlluminaReadLength, 1, "0");
  CHECK(shift.maxshift == kTypicalIlluminaReadLength / 2);
  CHECK(shift.max_shift_overridden);
  CHECK(shift.max_shift_uncapped);
}

TEST_CASE("MAX_REORDER_SHIFT above readlen/2 still clamps to readlen/2") {
  CHECK(settings(kTypicalIlluminaReadLength, kDefaultCompressionLevel, "200")
            .maxshift == kHalfTypicalReadLength);
}

TEST_CASE("invalid MAX_REORDER_SHIFT falls back to auto without override") {
  for (const char *invalid : {"", "abc", "20bp", "-1", "1.5", "50x"}) {
    const auto dense =
        settings(kTypicalIlluminaReadLength, kDefaultCompressionLevel, invalid);
    CHECK(dense.maxshift == kHalfTypicalReadLength);
    CHECK_FALSE(dense.max_shift_overridden);
    CHECK(dense.invalid_max_shift_override);

    const auto coarse = settings(kTypicalIlluminaReadLength, 1, invalid);
    CHECK(coarse.maxshift == kExpectedCoarseMaxShift);
    CHECK_FALSE(coarse.max_shift_overridden);
    CHECK(coarse.invalid_max_shift_override);
  }
}

TEST_CASE("out-of-range MAX_REORDER_SHIFT is invalid and keeps auto") {
  const auto shift = settings(kTypicalIlluminaReadLength, 1, "999999999999");
  CHECK(shift.maxshift == kExpectedCoarseMaxShift);
  CHECK_FALSE(shift.max_shift_overridden);
  CHECK(shift.invalid_max_shift_override);
}

// ---------------------------------------------------------------------------
// SPRING2_REORDER_SHIFT_STEP
// ---------------------------------------------------------------------------

TEST_CASE("valid REORDER_SHIFT_STEP=1 uses full 1 bp sensitivity") {
  const auto shift = settings(kTypicalIlluminaReadLength, 1, nullptr, "1");
  CHECK(shift.shift_step == 1);
  CHECK(shift.shift_step_overridden);
  CHECK_FALSE(shift.invalid_shift_step_override);
}

TEST_CASE("REORDER_SHIFT_STEP is clamped to maxshift") {
  const auto shift =
      settings(kTypicalIlluminaReadLength, 1, nullptr, "1073741824");
  CHECK(shift.shift_step == kExpectedCoarseMaxShift);
  CHECK(shift.shift_step_overridden);
}

TEST_CASE("invalid REORDER_SHIFT_STEP falls back to auto without override") {
  for (const char *invalid : {"", "abc", "0", "-3", "2bp", "1.0"}) {
    CAPTURE(invalid);
    const auto dense = settings(kTypicalIlluminaReadLength,
                                kDefaultCompressionLevel, nullptr, invalid);
    CHECK(dense.shift_step == 1);
    CHECK_FALSE(dense.shift_step_overridden);
    CHECK(dense.invalid_shift_step_override);

    const auto coarse =
        settings(kTypicalIlluminaReadLength, 1, nullptr, invalid);
    CHECK(coarse.shift_step == 2);
    CHECK_FALSE(coarse.shift_step_overridden);
    CHECK(coarse.invalid_shift_step_override);
  }
}

TEST_CASE("short reads keep auto step 1 when shift override is invalid") {
  const auto shift = settings(80, 1, nullptr, "nope");
  CHECK(shift.shift_step == 1);
  CHECK(shift.invalid_shift_step_override);
}

TEST_CASE("combined overrides match the PR tuning example") {
  const auto shift = settings(kTypicalIlluminaReadLength, 1, "75", "1");
  CHECK(shift.maxshift == kHalfTypicalReadLength);
  CHECK(shift.shift_step == 1);
  CHECK(shift.max_shift_overridden);
  CHECK(shift.shift_step_overridden);
}

TEST_CASE("parse_complete_int rejects partial and empty values") {
  CHECK_FALSE(spring::parse_complete_int(nullptr).has_value());
  CHECK_FALSE(spring::parse_complete_int("").has_value());
  CHECK_FALSE(spring::parse_complete_int("20bp").has_value());
  const auto parsed_shift = spring::parse_complete_int("75");
  const auto parsed_zero = spring::parse_complete_int("0");
  const auto parsed_negative = spring::parse_complete_int("-1");
  REQUIRE(parsed_shift.has_value());
  REQUIRE(parsed_zero.has_value());
  REQUIRE(parsed_negative.has_value());
  CHECK(parsed_shift == std::optional<int>{75});
  CHECK(parsed_zero == std::optional<int>{0});
  CHECK(parsed_negative == std::optional<int>{-1});
}

// ---------------------------------------------------------------------------
// Reorder chunk cap from memory budget
// ---------------------------------------------------------------------------

TEST_CASE("zero memory budget keeps the 50M chunk floor") {
  CHECK(spring::compute_reorder_chunk_reads(0) ==
        spring::kDefaultReorderChunkReads);
}

TEST_CASE("small memory budgets do not lower the 50M chunk floor") {
  // 2 GiB → half for bitset → 1 GiB / 40 B = ~26.8M < 50M → stay at 50M
  const uint64_t two_gib = 2ULL << 30U;
  CHECK(spring::compute_reorder_chunk_reads(two_gib) ==
        spring::kDefaultReorderChunkReads);
}

TEST_CASE("larger memory budgets raise the chunk cap") {
  // 8 GiB → 4 GiB / 40 B = ~107.3M
  const uint64_t eight_gib = 8ULL << 30U;
  const uint32_t chunk = spring::compute_reorder_chunk_reads(eight_gib);
  CHECK(chunk > spring::kDefaultReorderChunkReads);
  CHECK(chunk ==
        static_cast<uint32_t>((eight_gib / 2) / kExpectedBitsetBytesPerRead));
}

TEST_CASE("chunk cap is clamped at 250M") {
  // 64 GiB → would be ~858M without the ceiling
  const uint64_t sixty_four_gib = 64ULL << 30U;
  CHECK(spring::compute_reorder_chunk_reads(sixty_four_gib) ==
        spring::kMaxReorderChunkReads);
}

TEST_CASE("disk-backed reorder caps chunks below the large memory-path floor") {
  using spring::compute_disk_reorder_chunk_reads;
  using spring::reorder_chunk_sizing;
  constexpr uint64_t kGiB = 1ULL << 30U;

  CHECK(compute_disk_reorder_chunk_reads(reorder_chunk_sizing{
            .available_memory_bytes = 0,
            .bytes_per_read = kExpectedBitsetBytesPerRead}) ==
        spring::kMaxDiskReorderChunkReads);
  CHECK(compute_disk_reorder_chunk_reads(reorder_chunk_sizing{
            .available_memory_bytes = 16 * kGiB,
            .bytes_per_read = kExpectedBitsetBytesPerRead}) ==
        spring::kMaxDiskReorderChunkReads);
  CHECK(compute_disk_reorder_chunk_reads(reorder_chunk_sizing{
            .available_memory_bytes = 2 * kGiB,
            .bytes_per_read = kExpectedBitsetBytesPerRead}) ==
        (2 * kGiB / spring::kDiskReorderBitsetBudgetDivisor /
         kExpectedBitsetBytesPerRead));
}

TEST_CASE("disk reorder chunk sizing accounts for partition read IDs") {
  const test_support::ScopedEnvVar chunk_size(
      {.name = "SPRING2_REORDER_CHUNK_SIZE", .value = "0"});
  constexpr uint64_t kBudget = 2ULL << 30U;
  constexpr size_t kBitsetSize = 320;
  constexpr uint32_t kReads = 8'000'000;
  spring::reorder_global<kBitsetSize> state(1);
  state.numreads = kReads;
  spring::compression_params params;
  params.encoding.reorder_spill_dir = "spill";
  params.encoding.available_memory_bytes = kBudget;

  const auto plan = spring::detail::plan_reorder_chunks(state, params);
  CHECK(plan.use_spill);
  CHECK(static_cast<uint64_t>(plan.chunk_reads) *
            ((kBitsetSize / 8U) + sizeof(uint32_t)) <=
        kBudget / spring::kDiskReorderBitsetBudgetDivisor);
  CHECK(plan.chunk_reads < (kBudget / spring::kDiskReorderBitsetBudgetDivisor /
                            (kBitsetSize / 8U)));
}

TEST_CASE("reorder rejects clean-read counts beyond the ID range") {
  spring::compression_params params;
  params.read_info.max_readlen = 1;
  params.read_info.num_reads_clean.at(0) = std::numeric_limits<uint32_t>::max();
  params.read_info.num_reads_clean.at(1) = 1;
  CHECK_THROWS_WITH_AS(spring::reorder_main<kReadBitsetBits>(
                           spring::reorder_input_artifact{}, params),
                       "Clean read count exceeds reorder ID range.",
                       std::runtime_error);
}

TEST_CASE("145M-read WGS fits in one chunk at 32 GiB budget") {
  const uint64_t thirty_two_gib = 32ULL << 30U;
  const uint32_t chunk = spring::compute_reorder_chunk_reads(thirty_two_gib);
  CHECK(chunk >= 145'000'000);
  CHECK(chunk <= spring::kMaxReorderChunkReads);
}

// ---------------------------------------------------------------------------
// Progress log timing condition
// ---------------------------------------------------------------------------

TEST_CASE("Reorder progress log 60-second interval fires correctly") {
  using std::chrono::seconds;
  using std::chrono::steady_clock;

  const auto ref = steady_clock::now();

  CHECK((ref - (ref - kExpectedProgressInterval)) >= kExpectedProgressInterval);
  CHECK((ref - (ref - seconds(61))) >= kExpectedProgressInterval);
  CHECK_FALSE((ref - (ref - seconds(59))) >= kExpectedProgressInterval);
  CHECK_FALSE((ref - (ref - seconds(1))) >= kExpectedProgressInterval);
}

TEST_CASE("Progress log interval resets after each log emission") {
  using std::chrono::seconds;
  using std::chrono::steady_clock;

  const auto fire_time = steady_clock::now();
  auto last_log_ts = fire_time;

  const auto check_30s = fire_time + seconds(30);
  CHECK_FALSE((check_30s - last_log_ts) >= kExpectedProgressInterval);

  const auto check_60s = fire_time + kExpectedProgressInterval;
  CHECK((check_60s - last_log_ts) >= kExpectedProgressInterval);

  last_log_ts = check_60s;

  const auto check_90s = fire_time + seconds(90);
  CHECK_FALSE((check_90s - last_log_ts) >= kExpectedProgressInterval);
}

// --- from reorder_quality_id_unit_tests.cpp ---

using spring::bbhashdict;
using spring::chartobitset;
using spring::initialize_reorder_dict_ranges;
using spring::NUM_DICT_REORDER;
using spring::reorder_global;
using spring::setglobalarrays;
using spring::quality_id_detail::compute_batch_size;
using spring::quality_id_detail::generate_order_pe;
using spring::quality_id_detail::generate_order_se;
using spring::quality_id_detail::load_partitioned_batch_from_bytes;

namespace {

constexpr std::size_t kReferenceCapacity = 8;

struct reference_update_case {
  std::string initial;
  std::string read;
  std::string expected;
  std::array<int, kReferenceCapacity> expected_counts{};
  int shift = 0;
  bool reverse = false;
};

void check_reference_update(const reference_update_case &test) {
  reorder_global<kReadBitsetBits> state(static_cast<int>(kReferenceCapacity));
  setglobalarrays(state);
  std::array<std::array<int, kReferenceCapacity>, 4> count_storage{};
  std::array<std::span<int>, 4> counts{
      count_storage.at(0),
      count_storage.at(1),
      count_storage.at(2),
      count_storage.at(3),
  };
  std::bitset<kReadBitsetBits> read;
  std::bitset<kReadBitsetBits> reference;
  std::bitset<kReadBitsetBits> reverse_reference;
  int reference_length = 0;
  const auto initial_length = static_cast<uint16_t>(test.initial.size());
  chartobitset(test.initial.c_str(), initial_length, read,
               state.basemask_ptrs.data());
  spring::updaterefcount(
      read, {.forward = reference, .reverse = reverse_reference}, counts, true,
      false, 0, initial_length, reference_length, state);

  const auto read_length = static_cast<uint16_t>(test.read.size());
  chartobitset(test.read.c_str(), read_length, read,
               state.basemask_ptrs.data());
  spring::updaterefcount(
      read, {.forward = reference, .reverse = reverse_reference}, counts, false,
      test.reverse, test.shift, read_length, reference_length, state);
  const auto expected_length = test.expected.size();
  REQUIRE(reference_length == static_cast<int>(expected_length));
  std::array<char, kReferenceCapacity + 1> actual{};
  spring::bitsettostring(reference, actual.data(),
                         static_cast<uint16_t>(reference_length), state);
  CHECK(std::string(actual.data()) == test.expected);
  std::array<char, kReferenceCapacity + 1> expected_reverse{};
  spring::reverse_complement(test.expected.c_str(), expected_reverse.data(),
                             reference_length);
  spring::bitsettostring(reverse_reference, actual.data(),
                         static_cast<uint16_t>(reference_length), state);
  CHECK(std::string(actual.data()) == expected_reverse.data());
  constexpr std::array<char, 4> bases{'A', 'C', 'T', 'G'};
  for (size_t position = 0; position < expected_length; ++position) {
    for (size_t base = 0; base < bases.size(); ++base) {
      CHECK(count_storage.at(base).at(position) ==
            (bases.at(base) == test.expected.at(position)
                 ? test.expected_counts.at(position)
                 : 0));
    }
  }
}

} // namespace

TEST_CASE("reference counts preserve forward and reverse sliding updates") {
  SUBCASE("forward shift") {
    check_reference_update({
        .initial = "ACGT",
        .read = "GTAA",
        .expected = "GTAA",
        .expected_counts = {2, 2, 1, 1},
        .shift = 2,
        .reverse = false,
    });
  }
  SUBCASE("reverse read extends left") {
    check_reference_update({
        .initial = "CGTA",
        .read = "TTACGT",
        .expected = "ACGTAA",
        .expected_counts = {1, 2, 2, 2, 2, 1},
        .shift = 1,
        .reverse = true,
    });
  }
  SUBCASE("reverse shift fits") {
    check_reference_update({
        .initial = "AACGTA",
        .read = "TTAC",
        .expected = "AACGTAA",
        .expected_counts = {1, 1, 1, 2, 2, 2, 1},
        .shift = 1,
        .reverse = true,
    });
  }
  SUBCASE("reverse shift reaches capacity") {
    check_reference_update({
        .initial = "AACCGGTT",
        .read = "TTAA",
        .expected = "CCGGTTAA",
        .expected_counts = {1, 1, 1, 1, 2, 2, 1, 1},
        .shift = 2,
        .reverse = true,
    });
  }
}

TEST_CASE("candidate scans preserve probe, claim and ownership semantics") {
  const std::bitset<kReadBitsetBits> reference;
  const std::vector<std::vector<std::bitset<kReadBitsetBits>>> length_masks(
      4, std::vector<std::bitset<kReadBitsetBits>>(
             4, std::bitset<kReadBitsetBits>().set()));
  std::array<uint16_t, 3> lengths{4, 4, 4};
  std::array<uint8_t, 3> remaining{0, 1, 1};
  std::array<std::bitset<kReadBitsetBits>, 3> reads{};
  std::array<spring::SpringMutex, 3> locks;
  uint32_t matched = 0;
  spring::detail::reorder_candidate_search<kReadBitsetBits> search{
      .ref = reference,
      .length_masks = length_masks,
      .read_lengths = lengths,
      .remaining_reads = remaining,
      .reads = reads,
      .read_locks = locks,
      .matched_read_id = matched,
      .worker = {.id = 0, .count = 1},
      .max_readlen = 4,
      .ref_len = 4,
      .shift = 0,
      .use_reverse_match = false,
      .mutate_dict = true,
      .claim = false,
  };
  const std::array<uint32_t, 3> candidates{0, 1, 2};

  SUBCASE("probe leaves the first live candidate available") {
    REQUIRE(spring::detail::scan_reorder_candidates<kReadBitsetBits>(candidates,
                                                                     search));
    CHECK(matched == 1);
    CHECK(remaining.at(1) == 1);
    search.claim = true;
    REQUIRE(spring::detail::scan_reorder_candidates<kReadBitsetBits>(candidates,
                                                                     search));
    CHECK(matched == 1);
    CHECK(remaining.at(1) == 0);
    REQUIRE(spring::detail::scan_reorder_candidates<kReadBitsetBits>(candidates,
                                                                     search));
    CHECK(matched == 2);
    CHECK(remaining.at(2) == 0);
    CHECK_FALSE(spring::detail::scan_reorder_candidates<kReadBitsetBits>(
        candidates, search));
  }
  SUBCASE("immutable dictionary claims only owned reads") {
    search.worker = {.id = 0, .count = 2};
    search.mutate_dict = false;
    search.claim = true;
    REQUIRE(spring::detail::scan_reorder_candidates<kReadBitsetBits>(candidates,
                                                                     search));
    CHECK(matched == 2);
    CHECK(remaining.at(1) == 1);
    CHECK(remaining.at(2) == 0);
  }
}

TEST_CASE("seed scans claim available reads in traversal order") {
  constexpr std::size_t kReadCount = 5;
  std::array<spring::SpringMutex, kReadCount> remaining_locks;
  std::array<spring::SpringMutex, kReadCount> read_locks;
  for (const bool mutate : {false, true}) {
    std::array<uint8_t, kReadCount> remaining{1, 0, 1, 0, 1};
    CHECK(spring::detail::find_reorder_seed(remaining, remaining_locks,
                                            read_locks, {0, 2}, mutate) == 0);
    CHECK(spring::detail::find_reorder_seed(remaining, remaining_locks,
                                            read_locks, {4, -2}, mutate) == 4);
    CHECK(spring::detail::find_reorder_seed(remaining, remaining_locks,
                                            read_locks, {0, 2}, mutate) == 2);
    CHECK(spring::detail::find_reorder_seed(remaining, remaining_locks,
                                            read_locks, {4, -2}, mutate) == -1);
  }
}

TEST_CASE("concurrent seed claims have a single winner") {
  std::array<uint8_t, 1> remaining{1};
  std::array<spring::SpringMutex, 1> remaining_locks;
  std::array<spring::SpringMutex, 1> read_locks;
  std::latch start(1);
  const auto claim = [&] {
    start.wait();
    return spring::detail::claim_reorder_seed(remaining, remaining_locks,
                                              read_locks, 0, true);
  };
  auto first = std::async(std::launch::async, claim);
  auto second = std::async(std::launch::async, claim);
  start.count_down();
  CHECK(first.get() != second.get());
  CHECK(remaining.at(0) == 0);
}

namespace {

void check_merged_chunk(const spring::reorder_encoder_artifact &result) {
  std::string expected_aligned;
  for (const uint32_t id : {3U, 4U, 14U}) {
    spring::detail::append_binary(expected_aligned, id);
  }
  std::string expected_singletons;
  for (const uint32_t id : {4U, 14U}) {
    spring::detail::append_binary(expected_singletons, id);
  }
  CHECK(result.aligned_shards.at(0).order_bytes == expected_aligned);
  CHECK(result.aligned_shards.at(0).read_bytes == "aligned");
  CHECK(result.singleton_order_bytes == expected_singletons);
  CHECK(result.singleton_read_bytes == "singletons");
  CHECK(result.singleton_count == 2);
}

auto read_merge_test_file(const std::filesystem::path &path) -> std::string {
  const std::ifstream input(path, std::ios::binary);
  REQUIRE(input.is_open());
  std::ostringstream bytes;
  bytes << input.rdbuf();
  REQUIRE_FALSE(input.bad());
  return bytes.str();
}

} // namespace

TEST_CASE("chunk merging maps mate offsets and rejects partial order records") {
  const spring::detail::reorder_spill_files spill{.directory = {}};
  const spring::detail::reorder_chunk_merge merge{
      .chunk0 = 2,
      .done0 = 3,
      .done1 = 4,
      .total0 = 10,
      .chunk_index = 0,
      .num_threads = 1,
      .use_spill = false,
      .singleton_writer = nullptr,
      .spill_files = spill,
      .read_ids = {},
  };
  spring::reorder_encoder_artifact result;
  spring::reorder_encoder_artifact chunk;
  result.aligned_shards.resize(1);
  chunk.aligned_shards.resize(1);
  chunk.aligned_shards.at(0).read_bytes = "aligned";
  chunk.singleton_count = 2;
  chunk.singleton_read_bytes = "singletons";
  for (const uint32_t id : {0U, 1U, 2U}) {
    spring::detail::append_binary(chunk.aligned_shards.at(0).order_bytes, id);
  }
  for (const uint32_t id : {1U, 2U}) {
    spring::detail::append_binary(chunk.singleton_order_bytes, id);
  }

  SUBCASE("maps both mates while retaining the other streams") {
    spring::detail::merge_reorder_chunk(result, chunk, merge);
    check_merged_chunk(result);
  }
  SUBCASE("rejects partial aligned order") {
    chunk.aligned_shards.at(0).order_bytes.push_back('\0');
    CHECK_THROWS_WITH_AS(
        spring::detail::merge_reorder_chunk(result, chunk, merge),
        "Reorder chunk order has a partial record.", std::runtime_error);
  }
  SUBCASE("rejects partial singleton order") {
    chunk.singleton_order_bytes.push_back('\0');
    CHECK_THROWS_WITH_AS(
        spring::detail::merge_reorder_chunk(result, chunk, merge),
        "Reorder chunk singleton order has a partial record.",
        std::runtime_error);
  }
}

TEST_CASE("chunk spill appends shard data and mapped order across chunks") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() /
                   ("spring2-reorder-merge-" + std::to_string(tick));
  REQUIRE(std::filesystem::create_directory(dir));
  const auto singleton_path = dir / "singleton.bin";
  std::ofstream singleton_file(singleton_path, std::ios::binary);
  REQUIRE(singleton_file.is_open());
  spring::BufferedDiskWriter singleton_writer(singleton_file, singleton_path);
  const spring::detail::reorder_spill_files spill{.directory = dir};
  constexpr uint32_t kFirstMateReadCount = 10;
  spring::detail::reorder_chunk_merge merge{
      .chunk0 = 1,
      .done0 = 3,
      .done1 = 4,
      .total0 = kFirstMateReadCount,
      .chunk_index = 0,
      .num_threads = 1,
      .use_spill = true,
      .singleton_writer = &singleton_writer,
      .spill_files = spill,
      .read_ids = {},
  };
  spring::reorder_encoder_artifact result;
  result.aligned_shards.resize(1);
  for (int iteration = 0; iteration < 2; ++iteration) {
    spring::reorder_encoder_artifact chunk;
    chunk.aligned_shards.resize(1);
    chunk.aligned_shards.at(0).read_bytes = "read";
    spring::detail::append_binary(chunk.aligned_shards.at(0).order_bytes, 0U);
    spring::detail::append_binary(chunk.aligned_shards.at(0).order_bytes, 1U);
    chunk.singleton_count = 1;
    chunk.singleton_read_bytes = "single";
    spring::detail::append_binary(chunk.singleton_order_bytes, 1U);
    spring::detail::merge_reorder_chunk(result, chunk, merge);
    ++merge.chunk_index;
    ++merge.done0;
    ++merge.done1;
  }
  singleton_writer.flush();
  singleton_file.close();
  std::string expected_order;
  for (const uint32_t id : {3U, 14U, 4U, 15U}) {
    spring::detail::append_binary(expected_order, id);
  }
  std::string expected_singleton_order;
  for (const uint32_t id : {14U, 15U}) {
    spring::detail::append_binary(expected_singleton_order, id);
  }
  CHECK(read_merge_test_file(dir / "aligned_shards" / "0" /
                             "order_bytes.bin") == expected_order);
  CHECK(read_merge_test_file(dir / "aligned_shards" / "0" / "read_bytes.bin") ==
        "readread");
  CHECK(read_merge_test_file(singleton_path) == "singlesingle");
  CHECK(result.singleton_order_bytes == expected_singleton_order);
  CHECK(result.singleton_count == 2);
  std::filesystem::remove_all(dir);
}

TEST_CASE("packed clean reads reject lengths exceeding bitset capacity") {
  constexpr size_t kBitsetCapacity = 64;
  constexpr uint16_t kMaxBases = kBitsetCapacity / 2;
  const uint16_t invalid_length = kMaxBases + 1;
  reorder_global<kBitsetCapacity> state(kMaxBases);
  state.numreads = 1;
  state.numreads_array.at(0) = 1;
  spring::reorder_input_artifact input;
  auto &bytes = input.clean_read_streams.at(0);
  bytes.resize(sizeof(invalid_length));
  std::memcpy(bytes.data(), &invalid_length, sizeof(invalid_length));
  std::array<std::bitset<kBitsetCapacity>, 1> reads{};
  std::array<uint16_t, 1> lengths{};

  SUBCASE("whole stream") {
    CHECK_THROWS_WITH_AS(
        spring::readDnaFile(reads.data(), lengths.data(), input, state),
        "Clean read length exceeds bitset capacity.", std::runtime_error);
  }
  SUBCASE("chunk stream") {
    size_t first_cursor = 0;
    size_t second_cursor = 0;
    CHECK_THROWS_WITH_AS(
        spring::readDnaFileChunk(reads.data(), lengths.data(), input,
                                 first_cursor, second_cursor, state),
        "Clean read length exceeds bitset capacity.", std::runtime_error);
  }
}

TEST_CASE("reorder writer rejects partial singleton order records") {
  constexpr uint16_t kReadLength = 4;
  reorder_global<kReadBitsetBits> state(kReadLength);
  state.numreads = 1;
  state.num_thr = 1;
  setglobalarrays(state);
  std::array<std::bitset<kReadBitsetBits>, 1> reads{};
  std::array<uint16_t, 1> lengths{kReadLength};
  spring::reorder_encoder_artifact artifact;
  artifact.aligned_shards.resize(1);
  artifact.singleton_order_bytes.assign(sizeof(uint32_t) - 1, '\0');
  CHECK_THROWS_WITH_AS(
      spring::writetofile(reads.data(), lengths.data(), state, artifact),
      "Reorder singleton order has a partial record.", std::runtime_error);
}

TEST_CASE("compute_batch_size handles empty inputs") {
  CHECK(compute_batch_size(0, 100) == 0);
  CHECK(compute_batch_size(10, 0) == 0);
  CHECK(compute_batch_size(1, 100) == 100);
  CHECK(compute_batch_size(101, 100) == 200);
}

TEST_CASE("generate_order_se rejects incomplete and duplicate permutations") {
  const std::vector<uint32_t> order = {0, 1, 2};
  std::vector<uint32_t> positions(3);
  generate_order_se(order, positions, 3);
  CHECK(positions.at(0) == 0);
  CHECK(positions.at(1) == 1);
  CHECK(positions.at(2) == 2);

  const std::vector<uint32_t> incomplete = {0, 1}; // missing spot 2
  CHECK_THROWS_AS(generate_order_se(incomplete, positions, 3),
                  std::runtime_error);

  const std::vector<uint32_t> dup = {0, 0, 1};
  CHECK_THROWS_AS(generate_order_se(dup, positions, 3), std::runtime_error);
}

TEST_CASE("generate_order_pe rejects incomplete R1 spot maps") {
  // num_reads=4 → 2 spots; entries are absolute orders, R1 spots are < 2.
  const std::vector<uint32_t> order = {0, 2, 1, 3};
  std::vector<uint32_t> positions(2);
  generate_order_pe(order, positions, 4);
  CHECK(positions.at(0) == 0);
  CHECK(positions.at(1) == 1);

  const std::vector<uint32_t> only_mates = {2, 3, 2, 3}; // no R1 spots
  CHECK_THROWS_AS(generate_order_pe(only_mates, positions, 4),
                  std::runtime_error);
}

TEST_CASE("load_partitioned_batch_from_bytes bounds-checks payloads") {
  std::vector<std::string> strings(2);
  // relative_position=5, string_length=1 — out of range
  std::string corrupt;
  const uint32_t rel = 5;
  const uint32_t len = 1;
  const auto append_object = [](std::string &buffer, const auto &value) {
    std::array<char, sizeof(value)> bytes{};
    std::memcpy(bytes.data(), &value, sizeof(value));
    buffer.append(bytes.data(), bytes.size());
  };
  append_object(corrupt, rel);
  append_object(corrupt, len);
  corrupt.push_back('A');
  CHECK_THROWS_AS(load_partitioned_batch_from_bytes(corrupt, 2, strings),
                  std::runtime_error);

  // Truncated header
  CHECK_THROWS_AS(
      load_partitioned_batch_from_bytes(std::string(3, '\0'), 2, strings),
      std::runtime_error);
}

TEST_CASE("initialize_reorder_dict_ranges clamps ultra-short reads") {
  std::array<bbhashdict, NUM_DICT_REORDER> dict{};
  initialize_reorder_dict_ranges(dict, 0);
  CHECK(dict.at(0).start == 0);
  CHECK(dict.at(0).end == 0);
  CHECK(dict.at(1).start <= dict.at(1).end);

  initialize_reorder_dict_ranges(dict, 1);
  CHECK(dict.at(0).start <= dict.at(0).end);
  CHECK(dict.at(1).start <= dict.at(1).end);

  initialize_reorder_dict_ranges(dict, 2);
  CHECK(dict.at(0).start <= dict.at(0).end);
  CHECK(dict.at(1).start <= dict.at(1).end);

  constexpr int kIlluminaReadLength = 151;
  initialize_reorder_dict_ranges(dict, kIlluminaReadLength);
  CHECK(dict.at(0).start <= dict.at(0).end);
  CHECK(dict.at(1).start <= dict.at(1).end);
}

TEST_CASE("chartobitset uppercases and rejects invalid bases") {
  constexpr std::size_t kBaseCount = 4;
  constexpr unsigned char kNonAsciiByte = 0x80;
  reorder_global<kReadBitsetBits> rg(4);
  setglobalarrays(rg);
  const std::bitset<kReadBitsetBits> *const *const basemask_ptrs =
      rg.basemask_ptrs.data();

  std::array<char, kBaseCount + 1> lower{'a', 'c', 'g', 't', '\0'};
  std::bitset<kReadBitsetBits> lower_bits;
  chartobitset(lower.data(), 4, lower_bits, basemask_ptrs);

  std::array<char, kBaseCount + 1> upper{'A', 'C', 'G', 'T', '\0'};
  std::bitset<kReadBitsetBits> upper_bits;
  chartobitset(upper.data(), 4, upper_bits, basemask_ptrs);
  CHECK(lower_bits == upper_bits);

  std::array<char, kBaseCount + 1> invalid{'A', 'C', 'G', 'X', '\0'};
  std::bitset<kReadBitsetBits> invalid_bits;
  CHECK_THROWS_AS(chartobitset(invalid.data(), 4, invalid_bits, basemask_ptrs),
                  std::runtime_error);

  std::array<char, kBaseCount + 1> high_bit{
      'A', static_cast<char>(kNonAsciiByte), 'C', 'T', '\0',
  };
  CHECK_THROWS_AS(chartobitset(high_bit.data(), 4, invalid_bits, basemask_ptrs),
                  std::runtime_error);
}

// --- from bucket_offset_scan_unit_tests.cpp ---

namespace {

auto wrapping_uint32_bound(int thread_id, uint32_t scan_length,
                           int thread_count) -> uint32_t {
  return static_cast<uint32_t>(thread_id) * scan_length / thread_count;
}

} // namespace

TEST_CASE("split_thread_range uses 64-bit math on the overflowing PR example") {
  // ~96.1M MPHF keys with -t 120: thread 45 * scan_length exceeds 2^32 - 1.
  const uint32_t scan_length = 96'135'622;
  const int thread_id = 45;
  const int thread_count = 120;

  const uint64_t product = static_cast<uint64_t>(thread_id) * scan_length;
  CHECK(product > 0xFFFFFFFFULL);

  const uint64_t expected_begin = product / thread_count;
  const uint32_t wrapped =
      wrapping_uint32_bound(thread_id, scan_length, thread_count);
  CHECK(wrapped != static_cast<uint32_t>(expected_begin));
  CHECK(wrapped == 259464);

  const auto range =
      spring::detail::split_thread_range(scan_length, thread_id, thread_count);
  CHECK(range.begin == expected_begin);
  CHECK(range.end ==
        static_cast<uint64_t>(thread_id + 1) * scan_length / thread_count);
  CHECK(range.begin < range.end);
}

TEST_CASE("64-bit scan ranges partition [0, scan_length) without gaps") {
  const uint32_t scan_length = 96'135'622;
  const int thread_count = 120;
  uint64_t previous_end = 0;
  int wrapping_mismatches = 0;
  for (int thread_id = 0; thread_id < thread_count; ++thread_id) {
    const auto range = spring::detail::split_thread_range(
        scan_length, thread_id, thread_count);
    CHECK(range.begin == previous_end);
    CHECK(range.end >= range.begin);
    if (wrapping_uint32_bound(thread_id, scan_length, thread_count) !=
        static_cast<uint32_t>(range.begin)) {
      ++wrapping_mismatches;
    }
    previous_end = range.end;
  }
  CHECK(previous_end == scan_length);
  CHECK(wrapping_mismatches > 0);
}

TEST_CASE("split_thread_range last thread covers the remainder") {
  const auto range = spring::detail::split_thread_range(10, 2, 3);
  CHECK(range.begin == 6);
  CHECK(range.end == 10);
}

TEST_CASE("finalize_bucket_offsets includes the last bucket end") {
  spring::bbhashdict dictionary;
  dictionary.numkeys = 3;
  constexpr size_t kBucketSlots = 4;
  dictionary.startpos.resize(kBucketSlots);
  constexpr uint32_t kLastBucketCount = 5;
  // Raw per-bucket counts at startpos[1..3] (startpos[0] stays 0).
  dictionary.startpos.at(0) = 0;
  dictionary.startpos.at(1) = 2;
  dictionary.startpos.at(2) = 3;
  dictionary.startpos.at(3) = kLastBucketCount;

  spring::detail::finalize_bucket_offsets(dictionary);

  CHECK(dictionary.startpos.at(0) == 0);
  CHECK(dictionary.startpos.at(1) == 2);  // 2
  CHECK(dictionary.startpos.at(2) == 5);  // 2+3
  CHECK(dictionary.startpos.at(3) == 10); // 2+3+5
  CHECK(dictionary.empty_bin.size() == 3);
  CHECK_FALSE(dictionary.empty_bin.at(0));
  CHECK_FALSE(dictionary.empty_bin.at(1));
  CHECK_FALSE(dictionary.empty_bin.at(2));
}

TEST_CASE("finalize_bucket_offsets handles a single key") {
  constexpr uint32_t kBucketCount = 7;
  spring::bbhashdict dictionary;
  dictionary.numkeys = 1;
  constexpr size_t kBucketSlots = 2;
  dictionary.startpos.resize(kBucketSlots);
  dictionary.startpos.at(0) = 0;
  dictionary.startpos.at(1) = kBucketCount;

  spring::detail::finalize_bucket_offsets(dictionary);
  CHECK(dictionary.startpos.at(1) == kBucketCount);
}

TEST_CASE("bbhashdict::remove does not shrink bin on miss") {
  spring::bbhashdict dictionary;
  dictionary.numkeys = 1;
  dictionary.dict_numreads = 4;
  constexpr size_t kBucketSlots = 2;
  constexpr size_t kReadSlots = 4;
  constexpr uint32_t kMissingReadId = 999;
  constexpr std::array<uint32_t, kReadSlots> kReadIds{10, 20, 30, 40};
  dictionary.startpos.resize(kBucketSlots);
  dictionary.startpos.at(0) = 0;
  dictionary.startpos.at(1) = 4;
  dictionary.read_id.resize(kReadSlots);
  std::ranges::copy(kReadIds, dictionary.read_id.begin());
  dictionary.empty_bin.assign(1, uint8_t{0});

  const std::array<int64_t, 2> dictidx{0, 3};
  dictionary.remove(dictidx.data(), /*startposidx=*/0,
                    /*read_id_to_remove=*/kMissingReadId);

  CHECK(std::ranges::equal(dictionary.read_id, kReadIds));
  CHECK_FALSE(dictionary.empty_bin.at(0));
}

TEST_CASE("bbhashdict::remove keeps a single-entry bin on miss") {
  constexpr uint32_t kReadId = 10;
  spring::bbhashdict dictionary;
  dictionary.numkeys = 1;
  dictionary.dict_numreads = 1;
  dictionary.startpos.resize(2);
  dictionary.startpos.at(0) = 0;
  dictionary.startpos.at(1) = 1;
  dictionary.read_id.assign(1, kReadId);
  dictionary.empty_bin.assign(1, uint8_t{0});
  const std::array<int64_t, 2> dictidx{0, 1};

  constexpr uint32_t kMissingReadId = 999;
  dictionary.remove(dictidx.data(), 0, kMissingReadId);
  CHECK_FALSE(dictionary.empty_bin.at(0));

  dictionary.remove(dictidx.data(), 0, kReadId);
  CHECK(dictionary.empty_bin.at(0));
}

TEST_CASE("reorder chunk size scales with the bitset width") {
  constexpr uint64_t kGiB = 1ULL << 30U;
  constexpr uint64_t kNarrowBytes = 32;
  constexpr uint64_t kWideBytes = 128;
  using spring::compute_reorder_chunk_reads;
  using spring::reorder_chunk_sizing;
  // Narrow bitsets keep the historical 50M-read floor.
  CHECK(compute_reorder_chunk_reads(0) == spring::kDefaultReorderChunkReads);
  CHECK(compute_reorder_chunk_reads(reorder_chunk_sizing{
            .available_memory_bytes = 0, .bytes_per_read = kNarrowBytes}) ==
        spring::kDefaultReorderChunkReads);
  // A 128-byte bitset (long reads) keeps the same ~2 GB working set.
  CHECK(compute_reorder_chunk_reads(reorder_chunk_sizing{
            .available_memory_bytes = 0, .bytes_per_read = kWideBytes}) ==
        uint64_t{spring::kDefaultReorderChunkReads} *
            kExpectedBitsetBytesPerRead / kWideBytes);
  CHECK(
      compute_reorder_chunk_reads(reorder_chunk_sizing{
          .available_memory_bytes = 4 * kGiB, .bytes_per_read = kWideBytes}) <=
      compute_reorder_chunk_reads(4 * kGiB));
}
