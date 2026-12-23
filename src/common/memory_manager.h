// Declares memory availability detection and its diagnostic report.

#ifndef SPRING_MEMORY_MANAGER_H_
#define SPRING_MEMORY_MANAGER_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace spring {

struct memory_detection_source {
  std::string name;
  std::string scope;
  std::string confidence;
  uint64_t available_bytes = 0;
  std::optional<uint64_t> limit_bytes;
  bool enforced = false;
};

struct memory_detection_report {
  uint64_t available_bytes = 0;
  std::vector<memory_detection_source> sources;
  std::vector<std::string> warnings;
};

auto detect_memory_report() noexcept -> memory_detection_report;
auto detect_available_memory_bytes() noexcept -> uint64_t;
auto detect_cgroup_available_memory_bytes(
    const std::filesystem::path &proc_root) noexcept -> std::optional<uint64_t>;
auto detect_cgroup_current_memory_bytes(
    const std::filesystem::path &proc_root) noexcept -> std::optional<uint64_t>;

} // namespace spring

#endif // SPRING_MEMORY_MANAGER_H_
