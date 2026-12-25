// Reserves live filesystem capacity for concurrent Spring-owned writes.

#include "resource/disk_budget.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h> // IWYU pragma: keep

#include <errhandlingapi.h>
#include <fileapi.h>
#include <minwindef.h>
#include <winbase.h>
#else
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

struct disk_write_path_state {
  std::string volume_key;
  std::chrono::steady_clock::time_point last_resolved;
  bool initialized = false;
};

struct disk_write_registry {
  std::mutex mutex;
  std::unordered_map<std::string, disk_write_state> states;
  std::unordered_map<std::string, disk_write_path_state> paths;
};

auto disk_write_registry_instance() -> disk_write_registry & {
  static disk_write_registry registry;
  return registry;
}

auto disk_space_reservation_key(const std::filesystem::path &parent)
    -> std::string {
#ifdef _WIN32
  constexpr std::size_t kWindowsVolumePathCapacity = 32768;
  std::array<wchar_t, kWindowsVolumePathCapacity> volume_path{};
  if (GetVolumePathNameW(parent.c_str(), volume_path.data(),
                         static_cast<DWORD>(volume_path.size())) == 0) {
    const DWORD error = GetLastError();
    throw std::system_error(
        static_cast<int>(error), std::system_category(),
        "Unable to identify the filesystem for disk reservation '" +
            parent.string() + "'.");
  }

  std::array<wchar_t, kWindowsVolumePathCapacity> volume_name{};
  if (GetVolumeNameForVolumeMountPointW(
          volume_path.data(), volume_name.data(),
          static_cast<DWORD>(volume_name.size())) != 0) {
    return std::filesystem::path(volume_name.data()).string();
  }

  const DWORD volume_name_error = GetLastError();
  if (GetDriveTypeW(volume_path.data()) == DRIVE_REMOTE) {
    std::wstring network_root(volume_path.data());
    std::ranges::transform(
        network_root, network_root.begin(), [](const wchar_t character) {
          if (character >= L'a' && character <= L'z') {
            return static_cast<wchar_t>(character - (L'a' - L'A'));
          }
          return character;
        });
    return std::filesystem::path(network_root).string();
  }

  throw std::system_error(
      static_cast<int>(volume_name_error), std::system_category(),
      "Unable to identify the volume for disk reservation '" + parent.string() +
          "'.");
#else
  struct stat filesystem_status{};
  if (::stat(parent.c_str(), &filesystem_status) == 0) {
    return std::to_string(static_cast<uint64_t>(filesystem_status.st_dev));
  }
  return parent.root_path().string();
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
  try {
    auto &registry = disk_write_registry_instance();
    std::scoped_lock const lock(registry.mutex);
    const auto found = registry.states.find(key_);
    if (found == registry.states.end()) {
      return;
    }
    auto &state = found->second;
    state.active_bytes =
        state.active_bytes <= bytes_ ? 0 : state.active_bytes - bytes_;
    state.unchecked_bytes =
        bytes_ > std::numeric_limits<uint64_t>::max() - state.unchecked_bytes
            ? std::numeric_limits<uint64_t>::max()
            : state.unchecked_bytes + bytes_;
  } catch (...) {
    std::terminate();
  }
}

auto reserve_disk_write(const std::filesystem::path &path,
                        const uint64_t requested_bytes)
    -> DiskWriteReservation {
  auto &registry = disk_write_registry_instance();
  const std::filesystem::path parent =
      path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
  const std::filesystem::path absolute_parent =
      std::filesystem::absolute(parent).lexically_normal();
  const std::string parent_key = absolute_parent.string();
  std::scoped_lock const lock(registry.mutex);
  constexpr std::size_t kMaximumCachedParentPaths = 64;
  auto path_iterator = registry.paths.find(parent_key);
  if (path_iterator == registry.paths.end()) {
    if (registry.paths.size() >= kMaximumCachedParentPaths) {
      const auto oldest_path =
          std::ranges::min_element(registry.paths, {}, [](const auto &entry) {
            return entry.second.last_resolved;
          });
      registry.paths.erase(oldest_path);
    }
    path_iterator =
        registry.paths.emplace(parent_key, disk_write_path_state{}).first;
  }
  auto &path_state = path_iterator->second;
  const auto now = std::chrono::steady_clock::now();
  constexpr auto kVolumeKeyCacheDuration = std::chrono::seconds(1);
  if (!path_state.initialized ||
      now - path_state.last_resolved >= kVolumeKeyCacheDuration) {
    path_state.volume_key = disk_space_reservation_key(absolute_parent);
    path_state.last_resolved = now;
    path_state.initialized = true;
  }
  const std::string &key = path_state.volume_key;
  auto &state = registry.states[key];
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
  return {key, requested_bytes};
}

} // namespace spring
