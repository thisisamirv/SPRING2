// Chooses read-reordering shift_step / maxshift from read length and
// compression level, with optional SPRING2_* environment overrides.

#ifndef SPRING_REORDER_SHIFT_CONFIG_H_
#define SPRING_REORDER_SHIFT_CONFIG_H_

#include <algorithm>
#include <optional>
#include <sstream>

namespace spring {

// Illumina-scale short PE (including 151 bp) stays in the dense search regime
// at default compression levels. Above this, reorder prefers the faster
// coarse search unless --level is 9.
inline constexpr int kIlluminaShortMaxReadlen = 300;

// Cap used by the coarse (speed) search path.
inline constexpr int kCoarseMaxReorderShift = 50;

// Coarse long-read step (halves shift iterations vs 1 bp).
inline constexpr int kCoarseReorderShiftStep = 2;

// Levels >= this use dense search for Illumina-scale reads (DEFAULT is 6).
inline constexpr int kDenseReorderMinLevel = 6;

// Level 9 always uses dense search, including ultra-long reads.
inline constexpr int kMaxCompressReorderLevel = 9;
inline constexpr int kLowLevelDenseMaxReadlen = 100;

struct ReorderShiftSettings {
  int maxshift = 0;
  int shift_step = 1;
  bool dense = true;
  bool max_shift_overridden = false;
  bool shift_step_overridden = false;
  bool max_shift_uncapped = false;
  bool invalid_max_shift_override = false;
  bool invalid_shift_step_override = false;
};

// Accepts a complete decimal integer with no trailing junk. Empty, null,
// overflow, and partial parses return nullopt.
inline auto parse_complete_int(const char *env) -> std::optional<int> {
  if (env == nullptr || *env == '\0') {
    return std::nullopt;
  }
  std::istringstream value(env);
  int parsed = 0;
  if ((value >> parsed) && value.eof()) {
    return parsed;
  }
  return std::nullopt;
}

// Dense: step=1, maxshift=readlen/2 (SPRING1-like sensitivity).
// Coarse: step=2 when readlen>100, maxshift=min(readlen/2, 50).
// Optional env overrides (SPRING2_MAX_REORDER_SHIFT /
// SPRING2_REORDER_SHIFT_STEP) replace the auto values when valid.
inline auto compute_reorder_shift_settings(int max_readlen,
                                           int compression_level,
                                           const char *max_shift_env = nullptr,
                                           const char *shift_step_env = nullptr)
    -> ReorderShiftSettings {
  const bool illumina_short = max_readlen <= kIlluminaShortMaxReadlen;
  const bool dense =
      compression_level >= kMaxCompressReorderLevel ||
      (compression_level >= kDenseReorderMinLevel && illumina_short) ||
      (compression_level < kDenseReorderMinLevel &&
       max_readlen <= kLowLevelDenseMaxReadlen);

  ReorderShiftSettings settings;
  settings.dense = dense;
  if (dense) {
    settings.maxshift = max_readlen / 2;
    settings.shift_step = 1;
  } else {
    settings.maxshift = std::min(max_readlen / 2, kCoarseMaxReorderShift);
    settings.shift_step =
        (max_readlen > kLowLevelDenseMaxReadlen) ? kCoarseReorderShiftStep : 1;
  }

  if (max_shift_env != nullptr) {
    const std::optional<int> parsed = parse_complete_int(max_shift_env);
    if (parsed.has_value() && *parsed >= 0) {
      const int max_shift_cap = *parsed;
      settings.max_shift_overridden = true;
      settings.max_shift_uncapped = (max_shift_cap == 0);
      settings.maxshift = max_shift_cap > 0
                              ? std::min(max_readlen / 2, max_shift_cap)
                              : max_readlen / 2;
    } else {
      settings.invalid_max_shift_override = true;
    }
  }

  if (shift_step_env != nullptr) {
    const std::optional<int> parsed = parse_complete_int(shift_step_env);
    if (parsed.has_value() && *parsed >= 1) {
      settings.shift_step = std::min(*parsed, std::max(1, settings.maxshift));
      settings.shift_step_overridden = true;
    } else {
      settings.invalid_shift_step_override = true;
    }
  }

  return settings;
}

} // namespace spring

#endif // SPRING_REORDER_SHIFT_CONFIG_H_
