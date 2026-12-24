// Declares live temporary-disk reservations used by Spring-owned writes.

#ifndef SPRING_DISK_BUDGET_H_
#define SPRING_DISK_BUDGET_H_

#include <cstdint>
#include <filesystem>
#include <string>

namespace spring {

class DiskWriteReservation {
public:
  DiskWriteReservation(const DiskWriteReservation &) = delete;
  auto operator=(const DiskWriteReservation &)
      -> DiskWriteReservation & = delete;
  ~DiskWriteReservation();

private:
  friend auto reserve_disk_write(const std::filesystem::path &, uint64_t)
      -> DiskWriteReservation;

  DiskWriteReservation(std::string key, uint64_t bytes);

  std::string key_;
  uint64_t bytes_;
};

[[nodiscard]] auto
disk_space_safety_reserve_bytes(uint64_t filesystem_capacity_bytes) -> uint64_t;
[[nodiscard]] auto reserve_disk_write(const std::filesystem::path &path,
                                      uint64_t requested_bytes)
    -> DiskWriteReservation;

} // namespace spring

#endif // SPRING_DISK_BUDGET_H_
