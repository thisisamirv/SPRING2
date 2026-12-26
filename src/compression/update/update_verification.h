#ifndef SPRING_UPDATE_VERIFICATION_H_
#define SPRING_UPDATE_VERIFICATION_H_

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace spring {

struct UpgradeVerificationLane {
  std::string source_path;
  std::string candidate_path;
  bool fasta = false;
  bool preserve_id = false;
  bool preserve_quality = false;
  std::optional<std::array<char, 256>> source_quality_mapping = std::nullopt;
};

void verify_upgrade_records(const std::vector<UpgradeVerificationLane> &lanes,
                            bool preserve_order,
                            const std::filesystem::path &scratch_dir);

} // namespace spring

#endif // SPRING_UPDATE_VERIFICATION_H_
