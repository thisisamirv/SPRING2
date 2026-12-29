// Provides macro fallbacks to support the PTHash dependency under Windows MSVC
// or MinGW compilers by defining missing POSIX or built-in functions.

#ifndef PTHASH_WINDEFS_H
#define PTHASH_WINDEFS_H

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// Keep the Windows umbrella ahead of leaf SDK headers so CONST and other SDK
// prerequisites are declared consistently for standalone consumers.
#include <windows.h> // IWYU pragma: keep

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#ifdef _MSC_VER
#include <corecrt_io.h>
#else
#include <io.h>
#endif
#include <direct.h>
#include <errhandlingapi.h>
#include <handleapi.h>
#include <limits>
#include <memoryapi.h>
#include <minwindef.h>
#include <processthreadsapi.h>
#include <psapi.h>
#include <sysinfoapi.h>
#include <winbase.h>
#include <winerror.h>
#include <winnt.h>

// Resource usage
// POSIX-compatible identifiers consumed by PTHash.
inline constexpr int RUSAGE_SELF = 0;
struct rusage {
  LONG ru_maxrss;
};

inline auto getrusage([[maybe_unused]] int who, struct rusage *usage) -> int {
  PROCESS_MEMORY_COUNTERS pmc;
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) != 0) {
    usage->ru_maxrss = static_cast<LONG>(pmc.WorkingSetSize / 1024);
    return 0;
  }
  return -1;
}

// Memory mapping
inline constexpr int PROT_READ = 1;
inline constexpr int PROT_WRITE = 2;

namespace pthash_win {

struct mapped_file_request {
  int descriptor = -1;
  std::size_t length = 0;
  int protection = 0;
};

inline auto map_file(const mapped_file_request &request) -> void * {
  // _get_osfhandle returns an intptr_t by contract; converting it to HANDLE
  // is the required Windows CRT bridge.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
  auto *hFile = reinterpret_cast<HANDLE>(_get_osfhandle(request.descriptor));
  if (hFile == INVALID_HANDLE_VALUE) {
    errno = EBADF;
    return nullptr;
  }

  DWORD flProtect = PAGE_READONLY;
  DWORD dwAccess = FILE_MAP_READ;

  if ((static_cast<unsigned int>(request.protection) &
       static_cast<unsigned int>(PROT_WRITE)) != 0U) {
    flProtect = PAGE_READWRITE;
    dwAccess = FILE_MAP_WRITE;
  }

  HANDLE hMap = CreateFileMapping(hFile, nullptr, flProtect, 0, 0, nullptr);
  if (hMap == nullptr) {
    DWORD const err = GetLastError();
    if (err == ERROR_DISK_FULL) {
      errno = ENOSPC;
    } else {
      errno = ENOMEM;
    }
    return nullptr;
  }

  void *ptr = MapViewOfFile(hMap, dwAccess, 0, 0, request.length);
  CloseHandle(hMap);

  if (ptr == nullptr) {
    DWORD const err = GetLastError();
    if (err == ERROR_INVALID_PARAMETER) {
      errno = EINVAL;
    } else {
      errno = ENOMEM;
    }
    return nullptr;
  }
  return ptr;
}

} // namespace pthash_win

inline auto munmap(const void *address, [[maybe_unused]] std::size_t length)
    -> int {
  return (UnmapViewOfFile(address) != 0) ? 0 : -1;
}

inline auto ftruncate(int descriptor, std::int64_t length) -> int {
  return _chsize_s(descriptor, length);
}

namespace pthash_win {

inline constexpr int page_size = 0;
inline constexpr int physical_pages = 1;

inline auto sysconf(int name) -> LONG {
  if (name == page_size) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return static_cast<LONG>(si.dwPageSize);
  }
  if (name == physical_pages) {
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms) != 0) {
      SYSTEM_INFO si;
      GetSystemInfo(&si);
      const std::uint64_t page_count = ms.ullTotalPhys / si.dwPageSize;
      return static_cast<LONG>(std::min<std::uint64_t>(
          page_count, std::numeric_limits<LONG>::max()));
    }
  }
  return -1;
}

} // namespace pthash_win

// PTHash's Windows mapping does not use access-pattern advice.
inline constexpr int POSIX_MADV_NORMAL = 0;
inline constexpr int POSIX_MADV_RANDOM = 0;
inline constexpr int POSIX_MADV_SEQUENTIAL = 0;

// Use namespaced mkdir to avoid macro clashes with STL .mkdir()
namespace pthash_win {
inline auto mkdir(const char *path, [[maybe_unused]] int mode) -> int {
  return _mkdir(path);
}
} // namespace pthash_win

#endif // _WIN32

#endif // PTHASH_WINDEFS_H
