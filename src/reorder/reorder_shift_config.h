// Parses optional reorder shift environment overrides and applies the same
// default maxshift / shift_step policy used by reorder_main.

#ifndef SPRING_REORDER_SHIFT_CONFIG_H_
#define SPRING_REORDER_SHIFT_CONFIG_H_

#include <algorithm>
#include <optional>
#include <sstream>

namespace spring {

inline constexpr int kDefaultMaxReorderShift = 50;
inline constexpr int kDefaultReorderShiftStep = 2;

struct ReorderShiftSettings {
  int maxshift = 0;
  int shift_step = 1;
  bool max_shift_overridden = false;
  bool shift_step_overridden = false;
  bool max_shift_uncapped = false;
  bool invalid_max_shift_override = false;
  bool invalid_shift_step_override = false;
};

// Accepts a complete decimal integer with no trailing junk. Empty, null,
// overflow, and partial parses return nullopt.
inline std::optional<int> parse_complete_int(const char *env) {
  if (env == nullptr || env[0] == '\0')
    return std::nullopt;
  std::istringstream value(env);
  int parsed = 0;
  if ((value >> parsed) && value.eof())
    return parsed;
  return std::nullopt;
}

inline int default_shift_step(int max_readlen) {
  return (max_readlen > 100) ? kDefaultReorderShiftStep : 1;
}

inline ReorderShiftSettings
compute_reorder_shift_settings(int max_readlen, const char *max_shift_env,
                               const char *shift_step_env) {
  ReorderShiftSettings settings;
  int max_shift_cap = kDefaultMaxReorderShift;
  if (max_shift_env != nullptr) {
    const std::optional<int> parsed = parse_complete_int(max_shift_env);
    if (parsed.has_value() && *parsed >= 0) {
      max_shift_cap = *parsed;
      settings.max_shift_overridden = true;
      settings.max_shift_uncapped = (max_shift_cap == 0);
    } else {
      settings.invalid_max_shift_override = true;
    }
  }
  settings.maxshift = max_shift_cap > 0
                          ? std::min(max_readlen / 2, max_shift_cap)
                          : max_readlen / 2;

  if (shift_step_env != nullptr) {
    const std::optional<int> parsed = parse_complete_int(shift_step_env);
    if (parsed.has_value() && *parsed >= 1) {
      settings.shift_step = std::min(*parsed, std::max(1, settings.maxshift));
      settings.shift_step_overridden = true;
    } else {
      settings.invalid_shift_step_override = true;
      settings.shift_step = default_shift_step(max_readlen);
    }
  } else {
    settings.shift_step = default_shift_step(max_readlen);
  }
  return settings;
}

} // namespace spring

#endif // SPRING_REORDER_SHIFT_CONFIG_H_
