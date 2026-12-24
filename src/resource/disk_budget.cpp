// Reserves live filesystem capacity for concurrent Spring-owned writes.

#include "resource/disk_budget.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace spring {

namespace {

struct disk_write_state {
  std::filesystem::space_info space{};
  uint64_t active_bytes = 0;
  uint64_t unchecked_bytes = 0;
  bool initialized = false;
};

std::mutex disk_write_reservations_mutex;
std::unordered_map<std::string, disk_write_state> disk_write_states;

auto disk_space_reservation_key(const std::filesystem::path &path)
    -> std::string {
#ifdef _WIN32
  std::error_code canonical_ec;
  const auto canonical_parent = std::filesystem::weakly_canonical(
      path.has_parent_path() ? path.parent_path() : std::filesystem::path("."),
      canonical_ec);
  const std::filesystem::path identity_path =
      canonical_ec ? path.lexically_normal() : canonical_parent;
  return identity_path.root_name().string();
#else
  struct stat filesystem_status{};
  const std::filesystem::path parent =
      path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
  if (::stat(parent.c_str(), &filesystem_status) == 0) {
    return std::to_string(static_cast<uint64_t>(filesystem_status.st_dev));
  }
  return path.root_path().string();
#endif
}

} // namespace

auto disk_space_safety_reserve_bytes(const uint64_t capacity_bytes)
    -> uint64_t {
  constexpr uint64_t kMinimumReserveBytes = 16ULL * 1024ULL * 1024ULL;
  constexpr uint64_t kMaximumReserveBytes = 1024ULL * 1024ULL * 1024ULL;
  const uint64_t one_percent = capacity_bytes / 100;
  return std::max(kMinimumReserveBytes,
                  std::min(one_percent, kMaximumReserveBytes));
}

DiskWriteReservation::DiskWriteReservation(std::string key,
                                           const uint64_t bytes)
    : key_(std::move(key)), bytes_(bytes) {}

DiskWriteReservation::~DiskWriteReservation() {
  std::lock_guard lock(disk_write_reservations_mutex);
  const auto found = disk_write_states.find(key_);
  if (found == disk_write_states.end()) {
    return;
  }
  auto &state = found->second;
  state.active_bytes =
      state.active_bytes <= bytes_ ? 0 : state.active_bytes - bytes_;
  state.unchecked_bytes =
      bytes_ > std::numeric_limits<uint64_t>::max() - state.unchecked_bytes
          ? std::numeric_limits<uint64_t>::max()
          : state.unchecked_bytes + bytes_;
}

auto reserve_disk_write(const std::filesystem::path &path,
                        const uint64_t requested_bytes)
    -> DiskWriteReservation {
  const std::string key = disk_space_reservation_key(path);
  std::lock_guard lock(disk_write_reservations_mutex);
  auto &state = disk_write_states[key];
  const std::filesystem::path parent =
      path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
  constexpr uint64_t kSpaceRecheckIntervalBytes = 8ULL * 1024ULL * 1024ULL;
  if (!state.initialized ||
      state.unchecked_bytes >= kSpaceRecheckIntervalBytes ||
      requested_bytes >= kSpaceRecheckIntervalBytes) {
    std::error_code space_ec;
    state.space = std::filesystem::space(parent, space_ec);
    if (space_ec) {
      throw std::runtime_error("Unable to verify free space before writing '" +
                               path.string() + "': " + space_ec.message());
    }
    state.unchecked_bytes = 0;
    state.initialized = true;
  }
  const uint64_t pending_bytes =
      state.active_bytes >
              std::numeric_limits<uint64_t>::max() - state.unchecked_bytes
          ? std::numeric_limits<uint64_t>::max()
          : state.active_bytes + state.unchecked_bytes;
  const uint64_t reserve =
      disk_space_safety_reserve_bytes(state.space.capacity);
  const uint64_t available_after_reservations =
      state.space.available > pending_bytes
          ? state.space.available - pending_bytes
          : 0;
  const uint64_t writable_bytes = available_after_reservations > reserve
                                      ? available_after_reservations - reserve
                                      : 0;
  if (requested_bytes > writable_bytes) {
    throw std::runtime_error(
        "Stopping disk write to preserve filesystem safety reserve: " +
        std::to_string(state.space.available) +
        " bytes were free at the "
        "last check, " +
        std::to_string(pending_bytes) +
        " bytes are written or reserved since that check, " +
        std::to_string(reserve) + " bytes are held as safety reserve, and " +
        std::to_string(requested_bytes) + " bytes were requested for '" +
        path.string() + "'.");
  }
  if (requested_bytes >
      std::numeric_limits<uint64_t>::max() - state.active_bytes) {
    throw std::runtime_error("Temporary-disk reservation overflow for '" +
                             path.string() + "'.");
  }
  state.active_bytes += requested_bytes;
  return DiskWriteReservation(key, requested_bytes);
}

} // namespace spring
