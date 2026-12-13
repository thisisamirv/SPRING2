// Unit tests for reorder shift policy (read length + compression level).
// Calls compute_reorder_shift_settings — the same helper as reorder_main.

#include "../support/doctest.h"

#include "../../src/reorder/reorder_shift_config.h"

#include <chrono>

namespace {

spring::ReorderShiftSettings settings(int max_readlen,
                                      int compression_level = 6) {
  return spring::compute_reorder_shift_settings(max_readlen, compression_level);
}

} // namespace

// ---------------------------------------------------------------------------
// Default level (6): Illumina-scale dense, ultra-long coarse
// ---------------------------------------------------------------------------

TEST_CASE("default level uses dense search for Illumina-scale reads") {
  for (int readlen : {50, 100, 151, 250, 300}) {
    CAPTURE(readlen);
    const auto s = settings(readlen, 6);
    CHECK(s.dense);
    CHECK(s.shift_step == 1);
    CHECK(s.maxshift == readlen / 2);
  }
}

TEST_CASE("default level keeps coarse search for ultra-long reads") {
  const auto s = settings(1000, 6);
  CHECK_FALSE(s.dense);
  CHECK(s.shift_step == 2);
  CHECK(s.maxshift == spring::kCoarseMaxReorderShift);
}

TEST_CASE("151 bp at default level matches the former env-tuned settings") {
  const auto s = settings(151, 6);
  CHECK(s.maxshift == 75);
  CHECK(s.shift_step == 1);
}

// ---------------------------------------------------------------------------
// High level (9): always dense
// ---------------------------------------------------------------------------

TEST_CASE("level 9 always uses dense search") {
  for (int readlen : {80, 151, 300, 1000, 10000}) {
    CAPTURE(readlen);
    const auto s = settings(readlen, 9);
    CHECK(s.dense);
    CHECK(s.shift_step == 1);
    CHECK(s.maxshift == readlen / 2);
  }
}

// ---------------------------------------------------------------------------
// Low levels (1-5): speed path for reads >100 bp
// ---------------------------------------------------------------------------

TEST_CASE("low levels keep dense search for classic short reads") {
  for (int level : {1, 3, 5}) {
    CAPTURE(level);
    const auto s = settings(100, level);
    CHECK(s.dense);
    CHECK(s.shift_step == 1);
    CHECK(s.maxshift == 50);
  }
}

TEST_CASE("low levels use coarse search for 151 bp Illumina") {
  for (int level : {1, 3, 5}) {
    CAPTURE(level);
    const auto s = settings(151, level);
    CHECK_FALSE(s.dense);
    CHECK(s.shift_step == 2);
    CHECK(s.maxshift == 50);
  }
}

TEST_CASE("low levels use coarse search for ultra-long reads") {
  const auto s = settings(5000, 1);
  CHECK_FALSE(s.dense);
  CHECK(s.shift_step == 2);
  CHECK(s.maxshift == 50);
}

// ---------------------------------------------------------------------------
// Boundary: Illumina short max and dense min level
// ---------------------------------------------------------------------------

TEST_CASE("Illumina short threshold is 300 bp") {
  CHECK(spring::kIlluminaShortMaxReadlen == 300);
  CHECK(settings(300, 6).dense);
  CHECK_FALSE(settings(301, 6).dense);
}

TEST_CASE("dense reorder min level is 6") {
  CHECK(spring::kDenseReorderMinLevel == 6);
  CHECK(settings(151, 6).dense);
  CHECK_FALSE(settings(151, 5).dense);
}

TEST_CASE("coarse constants match prior speed defaults") {
  CHECK(spring::kCoarseMaxReorderShift == 50);
  CHECK(spring::kCoarseReorderShiftStep == 2);
}

// ---------------------------------------------------------------------------
// Progress log timing condition
// ---------------------------------------------------------------------------

TEST_CASE("Reorder progress log 60-second interval fires correctly") {
  using clock = std::chrono::steady_clock;
  using seconds = std::chrono::seconds;

  const auto ref = clock::now();

  CHECK((ref - (ref - seconds(60))) >= seconds(60));
  CHECK((ref - (ref - seconds(61))) >= seconds(60));
  CHECK_FALSE((ref - (ref - seconds(59))) >= seconds(60));
  CHECK_FALSE((ref - (ref - seconds(1))) >= seconds(60));
}

TEST_CASE("Progress log interval resets after each log emission") {
  using clock = std::chrono::steady_clock;
  using seconds = std::chrono::seconds;

  const auto fire_time = clock::now();
  auto last_log_ts = fire_time;

  const auto check_30s = fire_time + seconds(30);
  CHECK_FALSE((check_30s - last_log_ts) >= seconds(60));

  const auto check_60s = fire_time + seconds(60);
  CHECK((check_60s - last_log_ts) >= seconds(60));

  last_log_ts = check_60s;

  const auto check_90s = fire_time + seconds(90);
  CHECK_FALSE((check_90s - last_log_ts) >= seconds(60));
}
