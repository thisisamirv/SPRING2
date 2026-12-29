#include "../../vendor/libsais.h"
#include "../support/doctest/doctest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

namespace {

constexpr int32_t kStaleWorkspace = 0x6DB6DB6D;
constexpr uint32_t kRandomMultiplier = 1664525U;
constexpr uint32_t kRandomIncrement = 1013904223U;
constexpr uint32_t kRandomSeed = 0x12345678U;
constexpr std::size_t kLargeBoundary = 65536;
constexpr unsigned kRandomHighByteShift =
    std::numeric_limits<uint32_t>::digits -
    std::numeric_limits<uint8_t>::digits;
constexpr int32_t kSampleRate = 8;

void fill_repetitive(std::vector<uint8_t> &bytes) {
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes.at(i) = static_cast<uint8_t>(i & 1U);
  }
}

void fill_random(std::vector<uint8_t> &bytes, uint32_t seed) {
  for (auto &byte : bytes) {
    seed = (seed * kRandomMultiplier) + kRandomIncrement;
    byte = static_cast<uint8_t>(seed >> kRandomHighByteShift);
  }
}

auto unsampled_round_trip(const std::vector<uint8_t> &original, bool in_place)
    -> bool {
  if (original.empty()) {
    std::array<uint8_t, 1> empty_text = {};
    std::array<uint8_t, 1> empty_output = {};
    std::array<int32_t, 2> empty_workspace = {};
    return libsais_bwt(empty_text.data(), empty_output.data(),
                       empty_workspace.data(), 0) == 0 &&
           libsais_unbwt(empty_text.data(), empty_output.data(),
                         empty_workspace.data(), 0, 0) == 0;
  }
  std::vector<uint8_t> bwt(original);
  std::vector<int32_t> workspace(original.size() + 1);

  const int32_t primary =
      libsais_bwt(in_place ? bwt.data() : original.data(), bwt.data(),
                  workspace.data(), static_cast<int32_t>(bwt.size()));
  if (primary < 0) {
    return false;
  }

  std::ranges::fill(workspace, kStaleWorkspace);
  if (in_place) {
    if (libsais_unbwt(bwt.data(), bwt.data(), workspace.data(),
                      static_cast<int32_t>(bwt.size()), primary) != 0) {
      return false;
    }
  } else {
    std::vector<uint8_t> restored(original.size());
    if (libsais_unbwt(bwt.data(), restored.data(), workspace.data(),
                      static_cast<int32_t>(bwt.size()), primary) != 0) {
      return false;
    }
    bwt.swap(restored);
  }
  return std::memcmp(original.data(), bwt.data(), bwt.size()) == 0;
}

} // namespace

TEST_CASE("libsais inverse ignores stale workspace primary row") {
  constexpr int32_t kLength = 4;
  std::vector<uint8_t> text(kLength, 0);
  std::vector<uint8_t> restored(kLength);
  std::vector<int32_t> workspace(kLength + 1);
  std::ranges::fill(workspace, kStaleWorkspace);

  CHECK(libsais_unbwt(text.data(), restored.data(), workspace.data(), kLength,
                      1) == 0);
  CHECK(std::memcmp(text.data(), restored.data(), text.size()) == 0);
}

TEST_CASE("libsais unsampled inverse round trips focused boundaries") {
  const std::array<size_t, 7> lengths = {
      0, 1, 2, 3, 255, kLargeBoundary - 1, kLargeBoundary,
  };
  for (size_t length : lengths) {
    INFO("unsampled length ", length);
    std::vector<uint8_t> input(length);
    fill_repetitive(input);
    CHECK(unsampled_round_trip(input, false));
    if (length <= kLargeBoundary) {
      CHECK(unsampled_round_trip(input, true));
    }
  }

  std::vector<uint8_t> random(kLargeBoundary + 1);
  fill_random(random, kRandomSeed);
  CHECK(unsampled_round_trip(random, false));
  CHECK(unsampled_round_trip(random, true));
}

TEST_CASE("libsais inverse handles histogram threshold and input alignment") {
  constexpr std::size_t kHistogramThreshold = 1024;
  constexpr std::size_t kCacheLineSize = 64;
  for (const std::size_t length : {
           kHistogramThreshold - 1,
           kHistogramThreshold,
           kHistogramThreshold + 1,
           kHistogramThreshold + kCacheLineSize,
       }) {
    std::vector<uint8_t> input(length);
    fill_random(input, static_cast<uint32_t>(length));
    std::vector<uint8_t> transformed(length + kCacheLineSize);
    std::vector<uint8_t> restored(length);
    std::vector<int32_t> workspace(length + 1);
    for (std::size_t offset = 0; offset < kCacheLineSize; ++offset) {
      INFO("length ", length, " offset ", offset);
      auto *bwt = std::span{transformed}.subspan(offset).data();
      const auto primary = libsais_bwt(input.data(), bwt, workspace.data(),
                                       static_cast<int32_t>(length));
      REQUIRE(primary >= 0);
      REQUIRE(libsais_unbwt(bwt, restored.data(), workspace.data(),
                            static_cast<int32_t>(length), primary) == 0);
      CHECK(restored == input);
    }
  }
}

TEST_CASE("libsais sampled inverse round trips and preserves indices") {
  for (const std::size_t length : {
           std::size_t{17},
           kLargeBoundary - 1,
           kLargeBoundary,
           kLargeBoundary + 1,
       }) {
    std::vector<uint8_t> input(length);
    fill_random(input, static_cast<uint32_t>(length));
    std::vector<uint8_t> transformed(length);
    std::vector<uint8_t> restored(length);
    std::vector<int32_t> workspace(length + 1);
    std::vector<int32_t> samples((length / kSampleRate) + 2);

    const int32_t primary = libsais_bwt_aux(
        input.data(), transformed.data(), workspace.data(),
        static_cast<int32_t>(length), kSampleRate, samples.data());
    CHECK(primary >= 0);
    CHECK(libsais_unbwt_aux(transformed.data(), restored.data(),
                            workspace.data(), static_cast<int32_t>(length),
                            kSampleRate, samples.data()) == 0);
    CHECK(std::memcmp(input.data(), restored.data(), length) == 0);
  }
}

TEST_CASE("libsais inverse rejects malformed sample indices") {
  std::array<uint8_t, kSampleRate> text = {0, 1, 0, 1, 0, 1, 0, 1};
  std::array<uint8_t, kSampleRate> output = {};
  std::array<int32_t, kSampleRate + 1> workspace = {};
  std::array<int32_t, 2> bad_indices = {0, 1};

  CHECK(libsais_unbwt_aux(text.data(), output.data(), workspace.data(),
                          kSampleRate, kSampleRate, bad_indices.data()) == -1);
  bad_indices.front() = kSampleRate + 1;
  CHECK(libsais_unbwt_aux(text.data(), output.data(), workspace.data(),
                          kSampleRate, kSampleRate, bad_indices.data()) == -1);
  bad_indices.front() = 1;
  CHECK(libsais_unbwt_aux(text.data(), output.data(), workspace.data(),
                          kSampleRate, 3, bad_indices.data()) == -1);
}

TEST_CASE("libsais sampled inverse handles the last byte-valued bucket") {
  constexpr int32_t kLength = 18;
  constexpr int32_t kDenseSampleRate = 2;
  std::array<uint8_t, kLength> input{};
  input.fill(std::numeric_limits<uint8_t>::max());
  std::array<uint8_t, kLength> output{};
  std::array<int32_t, kLength + 1> workspace{};
  std::array<int32_t, kLength / kDenseSampleRate> samples{};
  samples.fill(kLength);
  CHECK(libsais_unbwt_aux(input.data(), output.data(), workspace.data(),
                          kLength, kDenseSampleRate, samples.data()) == 0);
  CHECK(output == input);
}
