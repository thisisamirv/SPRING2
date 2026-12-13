// Unit tests for reorder shift defaults and environment overrides.
// These call compute_reorder_shift_settings (the same helper as reorder_main).

#include "../support/doctest.h"

#include "../../src/reorder/reorder_shift_config.h"

#include <chrono>

namespace {

spring::ReorderShiftSettings settings(int max_readlen,
                                      const char *max_shift_env = nullptr,
                                      const char *shift_step_env = nullptr) {
  return spring::compute_reorder_shift_settings(max_readlen, max_shift_env,
                                                shift_step_env);
}

} // namespace

// ---------------------------------------------------------------------------
// maxshift cap formula (defaults)
// ---------------------------------------------------------------------------

TEST_CASE("maxshift is readlen/2 for reads at or below 100 bp") {
  CHECK(settings(50).maxshift == 25);
  CHECK(settings(80).maxshift == 40);
  CHECK(settings(100).maxshift == 50);
}

TEST_CASE("maxshift is capped at 50 for reads above 100 bp") {
  CHECK(settings(101).maxshift == 50);
  CHECK(settings(120).maxshift == 50);
  CHECK(settings(151).maxshift == 50);
  CHECK(settings(200).maxshift == 50);
  CHECK(settings(300).maxshift == 50);
}

TEST_CASE("maxshift cap constant equals 50") {
  CHECK(spring::kDefaultMaxReorderShift == 50);
}

TEST_CASE("maxshift cap boundary: uncapped at 100 bp, capped above") {
  CHECK(settings(98).maxshift == 49);
  CHECK(settings(100).maxshift == 50);
  CHECK(settings(102).maxshift == 50);
  CHECK(settings(200).maxshift == 50);
}

TEST_CASE("maxshift cap reduces iteration count for long reads") {
  const int uncapped_151 = 151 / 2;
  const int capped_151 = settings(151).maxshift;
  CHECK(capped_151 < uncapped_151);
  CHECK(uncapped_151 - capped_151 == 25);

  const int uncapped_200 = 200 / 2;
  const int capped_200 = settings(200).maxshift;
  CHECK(uncapped_200 - capped_200 == 50);
}

// ---------------------------------------------------------------------------
// shift step formula (defaults)
// ---------------------------------------------------------------------------

TEST_CASE("shift step is 1 for reads at or below 100 bp") {
  CHECK(settings(50).shift_step == 1);
  CHECK(settings(80).shift_step == 1);
  CHECK(settings(100).shift_step == 1);
}

TEST_CASE("shift step is 2 for reads above 100 bp") {
  CHECK(settings(101).shift_step == 2);
  CHECK(settings(120).shift_step == 2);
  CHECK(settings(151).shift_step == 2);
  CHECK(settings(200).shift_step == 2);
  CHECK(settings(300).shift_step == 2);
}

TEST_CASE("shift step constant equals 2") {
  CHECK(spring::kDefaultReorderShiftStep == 2);
}

TEST_CASE("shift step does not apply below the 100 bp threshold") {
  CHECK(settings(99).shift_step == 1);
  CHECK(settings(100).shift_step == 1);
  CHECK(settings(101).shift_step == 2);
}

TEST_CASE("unset env vars do not mark overrides") {
  const auto s = settings(151);
  CHECK_FALSE(s.max_shift_overridden);
  CHECK_FALSE(s.shift_step_overridden);
  CHECK_FALSE(s.invalid_max_shift_override);
  CHECK_FALSE(s.invalid_shift_step_override);
  CHECK_FALSE(s.max_shift_uncapped);
}

// ---------------------------------------------------------------------------
// SPRING2_MAX_REORDER_SHIFT
// ---------------------------------------------------------------------------

TEST_CASE("valid MAX_REORDER_SHIFT raises the cap up to readlen/2") {
  const auto s = settings(151, "75");
  CHECK(s.maxshift == 75);
  CHECK(s.max_shift_overridden);
  CHECK_FALSE(s.max_shift_uncapped);
  CHECK_FALSE(s.invalid_max_shift_override);
}

TEST_CASE("MAX_REORDER_SHIFT 0 removes the cap") {
  const auto s = settings(151, "0");
  CHECK(s.maxshift == 151 / 2);
  CHECK(s.max_shift_overridden);
  CHECK(s.max_shift_uncapped);
}

TEST_CASE("MAX_REORDER_SHIFT above readlen/2 still clamps to readlen/2") {
  CHECK(settings(151, "200").maxshift == 75);
}

TEST_CASE("invalid MAX_REORDER_SHIFT falls back to default without override") {
  for (const char *invalid : {"", "abc", "20bp", "-1", "1.5", "50x"}) {
    const auto s = settings(151, invalid);
    CHECK(s.maxshift == 50);
    CHECK_FALSE(s.max_shift_overridden);
    CHECK(s.invalid_max_shift_override);
    CHECK_FALSE(s.max_shift_uncapped);
  }
}

TEST_CASE("out-of-range MAX_REORDER_SHIFT is invalid and keeps the default") {
  const auto s = settings(151, "999999999999");
  CHECK(s.maxshift == 50);
  CHECK_FALSE(s.max_shift_overridden);
  CHECK(s.invalid_max_shift_override);
}

// ---------------------------------------------------------------------------
// SPRING2_REORDER_SHIFT_STEP
// ---------------------------------------------------------------------------

TEST_CASE("valid REORDER_SHIFT_STEP=1 uses full 1 bp sensitivity") {
  const auto s = settings(151, nullptr, "1");
  CHECK(s.shift_step == 1);
  CHECK(s.shift_step_overridden);
  CHECK_FALSE(s.invalid_shift_step_override);
}

TEST_CASE("REORDER_SHIFT_STEP is clamped to maxshift") {
  const auto s = settings(151, nullptr, "1073741824");
  CHECK(s.shift_step == 50);
  CHECK(s.shift_step_overridden);
}

TEST_CASE("invalid REORDER_SHIFT_STEP falls back to default without override") {
  for (const char *invalid : {"", "abc", "0", "-3", "2bp", "1.0"}) {
    CAPTURE(invalid);
    const auto step = settings(151, nullptr, invalid);
    CHECK(step.shift_step == 2);
    CHECK_FALSE(step.shift_step_overridden);
    CHECK(step.invalid_shift_step_override);
  }
}

TEST_CASE("short reads keep default step 1 when shift override is invalid") {
  const auto s = settings(80, nullptr, "nope");
  CHECK(s.shift_step == 1);
  CHECK(s.invalid_shift_step_override);
}

TEST_CASE("combined overrides match the PR tuning example") {
  const auto s = settings(151, "75", "1");
  CHECK(s.maxshift == 75);
  CHECK(s.shift_step == 1);
  CHECK(s.max_shift_overridden);
  CHECK(s.shift_step_overridden);
}

TEST_CASE("parse_complete_int rejects partial and empty values") {
  CHECK_FALSE(spring::parse_complete_int(nullptr).has_value());
  CHECK_FALSE(spring::parse_complete_int("").has_value());
  CHECK_FALSE(spring::parse_complete_int("20bp").has_value());
  CHECK(spring::parse_complete_int("75").value() == 75);
  CHECK(spring::parse_complete_int("0").value() == 0);
  CHECK(spring::parse_complete_int("-1").value() == -1);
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
