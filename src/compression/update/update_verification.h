#ifndef SPRING_UPDATE_VERIFICATION_H_
#define SPRING_UPDATE_VERIFICATION_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace spring {

inline constexpr std::size_t kQualityByteValues =
    static_cast<std::size_t>(std::numeric_limits<std::uint8_t>::max()) + 1;
using quality_byte_mapping = std::array<char, kQualityByteValues>;

struct UpgradeVerificationLane {
  std::string source_path;
  std::string candidate_path;
  bool fasta = false;
  bool preserve_id = false;
  bool preserve_quality = false;
  std::optional<quality_byte_mapping> source_quality_mapping = std::nullopt;
};

void verify_upgrade_records(const std::vector<UpgradeVerificationLane> &lanes,
                            bool preserve_order,
                            const std::filesystem::path &scratch_dir);

} // namespace spring

#endif // SPRING_UPDATE_VERIFICATION_H_
