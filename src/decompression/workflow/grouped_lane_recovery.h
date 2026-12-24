#ifndef SPRING_GROUPED_LANE_RECOVERY_H_
#define SPRING_GROUPED_LANE_RECOVERY_H_

#include "params.h"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace spring {

struct grouped_recovery_lane {
  std::array<std::string, 2> paths;
  compression_params params;
  bool paired = false;
};

// Returns an empty string on success or an explanation when IDs cannot be
// matched unambiguously. I/O failures throw; callers must discard staged
// output.
auto recover_grouped_lane_order(
    const grouped_recovery_lane &reads,
    const std::vector<grouped_recovery_lane> &other_lanes,
    const std::filesystem::path &scratch_dir, bool unzip) -> std::string;

} // namespace spring
#endif
