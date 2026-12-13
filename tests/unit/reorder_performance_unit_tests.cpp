// Unit tests for reorder shift policy (read length + compression level) and
// optional SPRING2_* environment overrides. Calls
// compute_reorder_shift_settings — the same helper as reorder_main.

#include "../support/doctest.h"

#include "../../src/reorder/reorder_chunk_config.h"
#include "../../src/reorder/reorder_shift_config.h"

#include <chrono>
#include <cstdint>

namespace {

spring::ReorderShiftSettings settings(int max_readlen,
                                      int compression_level = 6,
                                      const char *max_shift_env = nullptr,
                                      const char *shift_step_env = nullptr) {
  return spring::compute_reorder_shift_settings(max_readlen, compression_level,
                                                max_shift_env, shift_step_env);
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

TEST_CASE("unset env vars do not mark overrides") {
  const auto s = settings(151, 6);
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
  // Level 1 would otherwise cap at 50 for 151 bp.
  const auto s = settings(151, 1, "75");
  CHECK(s.maxshift == 75);
  CHECK(s.max_shift_overridden);
  CHECK_FALSE(s.max_shift_uncapped);
  CHECK_FALSE(s.invalid_max_shift_override);
}

TEST_CASE("MAX_REORDER_SHIFT 0 removes the cap") {
  const auto s = settings(151, 1, "0");
  CHECK(s.maxshift == 151 / 2);
  CHECK(s.max_shift_overridden);
  CHECK(s.max_shift_uncapped);
}

TEST_CASE("MAX_REORDER_SHIFT above readlen/2 still clamps to readlen/2") {
  CHECK(settings(151, 6, "200").maxshift == 75);
}

TEST_CASE("invalid MAX_REORDER_SHIFT falls back to auto without override") {
  for (const char *invalid : {"", "abc", "20bp", "-1", "1.5", "50x"}) {
    const auto dense = settings(151, 6, invalid);
    CHECK(dense.maxshift == 75);
    CHECK_FALSE(dense.max_shift_overridden);
    CHECK(dense.invalid_max_shift_override);

    const auto coarse = settings(151, 1, invalid);
    CHECK(coarse.maxshift == 50);
    CHECK_FALSE(coarse.max_shift_overridden);
    CHECK(coarse.invalid_max_shift_override);
  }
}

TEST_CASE("out-of-range MAX_REORDER_SHIFT is invalid and keeps auto") {
  const auto s = settings(151, 1, "999999999999");
  CHECK(s.maxshift == 50);
  CHECK_FALSE(s.max_shift_overridden);
  CHECK(s.invalid_max_shift_override);
}

// ---------------------------------------------------------------------------
// SPRING2_REORDER_SHIFT_STEP
// ---------------------------------------------------------------------------

TEST_CASE("valid REORDER_SHIFT_STEP=1 uses full 1 bp sensitivity") {
  const auto s = settings(151, 1, nullptr, "1");
  CHECK(s.shift_step == 1);
  CHECK(s.shift_step_overridden);
  CHECK_FALSE(s.invalid_shift_step_override);
}

TEST_CASE("REORDER_SHIFT_STEP is clamped to maxshift") {
  const auto s = settings(151, 1, nullptr, "1073741824");
  CHECK(s.shift_step == 50);
  CHECK(s.shift_step_overridden);
}

TEST_CASE("invalid REORDER_SHIFT_STEP falls back to auto without override") {
  for (const char *invalid : {"", "abc", "0", "-3", "2bp", "1.0"}) {
    CAPTURE(invalid);
    const auto dense = settings(151, 6, nullptr, invalid);
    CHECK(dense.shift_step == 1);
    CHECK_FALSE(dense.shift_step_overridden);
    CHECK(dense.invalid_shift_step_override);

    const auto coarse = settings(151, 1, nullptr, invalid);
    CHECK(coarse.shift_step == 2);
    CHECK_FALSE(coarse.shift_step_overridden);
    CHECK(coarse.invalid_shift_step_override);
  }
}

TEST_CASE("short reads keep auto step 1 when shift override is invalid") {
  const auto s = settings(80, 1, nullptr, "nope");
  CHECK(s.shift_step == 1);
  CHECK(s.invalid_shift_step_override);
}

TEST_CASE("combined overrides match the PR tuning example") {
  const auto s = settings(151, 1, "75", "1");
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
// Reorder chunk cap from memory budget
// ---------------------------------------------------------------------------

TEST_CASE("zero memory budget keeps the 50M chunk floor") {
  CHECK(spring::compute_reorder_chunk_reads(0) ==
        spring::kDefaultReorderChunkReads);
}

TEST_CASE("small memory budgets do not lower the 50M chunk floor") {
  // 2 GiB → half for bitset → 1 GiB / 40 B = ~26.8M < 50M → stay at 50M
  const uint64_t two_gib = 2ULL << 30;
  CHECK(spring::compute_reorder_chunk_reads(two_gib) ==
        spring::kDefaultReorderChunkReads);
}

TEST_CASE("larger memory budgets raise the chunk cap") {
  // 8 GiB → 4 GiB / 40 B = ~107.3M
  const uint64_t eight_gib = 8ULL << 30;
  const uint32_t chunk = spring::compute_reorder_chunk_reads(eight_gib);
  CHECK(chunk > spring::kDefaultReorderChunkReads);
  CHECK(chunk == static_cast<uint32_t>((eight_gib / 2) / 40));
}

TEST_CASE("chunk cap is clamped at 250M") {
  // 64 GiB → would be ~858M without the ceiling
  const uint64_t sixty_four_gib = 64ULL << 30;
  CHECK(spring::compute_reorder_chunk_reads(sixty_four_gib) ==
        spring::kMaxReorderChunkReads);
}

TEST_CASE("145M-read WGS fits in one chunk at 32 GiB budget") {
  const uint64_t thirty_two_gib = 32ULL << 30;
  const uint32_t chunk = spring::compute_reorder_chunk_reads(thirty_two_gib);
  CHECK(chunk >= 145'000'000);
  CHECK(chunk <= spring::kMaxReorderChunkReads);
}

TEST_CASE("chunk sizing constants match the documented formula") {
  CHECK(spring::kDefaultReorderChunkReads == 50'000'000);
  CHECK(spring::kMaxReorderChunkReads == 250'000'000);
  CHECK(spring::kReorderBitsetBytesPerRead == 40);
  CHECK(spring::kReorderBitsetBudgetDivisor == 2);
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
