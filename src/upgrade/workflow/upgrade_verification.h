#ifndef SPRING_UPGRADE_VERIFICATION_H_
#define SPRING_UPGRADE_VERIFICATION_H_

#include <filesystem>
#include <string>
#include <vector>

namespace spring {

struct UpgradeVerificationLane {
  std::string source_path;
  std::string candidate_path;
  bool fasta;
  bool preserve_id;
  bool preserve_quality;
};

void verify_upgrade_records(const std::vector<UpgradeVerificationLane> &lanes,
                            bool preserve_order,
                            const std::filesystem::path &scratch_dir);

} // namespace spring

#endif // SPRING_UPGRADE_VERIFICATION_H_
