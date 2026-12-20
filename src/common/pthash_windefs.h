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
// NOLINTBEGIN(llvm-include-order)
#include <windows.h> // NOLINT(misc-include-cleaner)

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#ifdef _MSC_VER
#include <corecrt_io.h>
#else
#include <io.h> // NOLINT(misc-include-cleaner)
#endif
#include <direct.h>
#include <errhandlingapi.h>
#include <fcntl.h>
#include <handleapi.h>
#include <limits>
#include <memoryapi.h>
#include <minwindef.h>
#include <processthreadsapi.h>
#include <psapi.h>
#include <sys/stat.h>  // NOLINT(misc-include-cleaner)
#include <sys/types.h> // NOLINT(misc-include-cleaner)
#include <sysinfoapi.h>
#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
// NOLINTEND(llvm-include-order)

#ifndef PSAPI_VERSION
// Required as a macro before including psapi.h for the SDK declarations.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define PSAPI_VERSION 1
#endif

#if !defined(_MODE_T_DECLARED) && !defined(_MODE_T_)
using mode_t = int;
// Match the CRT's declaration guard.
// NOLINTNEXTLINE(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#define _MODE_T_DECLARED
#endif

// Resource usage
// POSIX-compatible identifiers are macros consumed by PTHash.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define RUSAGE_SELF 0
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
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define PROT_READ 1
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define PROT_WRITE 2
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define MAP_SHARED 1
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define MAP_PRIVATE 2
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define MAP_ANON 0x20
#define MAP_ANONYMOUS MAP_ANON
// NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
#define MAP_FAILED ((void *)-1)

/* Provide a noop fallback for O_CLOEXEC on Windows so POSIX flags compile. */
#ifndef O_CLOEXEC
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define O_CLOEXEC 0
#endif
// This signature is the POSIX mmap API expected by PTHash.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
inline auto mmap([[maybe_unused]] const void *address, std::size_t length,
                 int prot, [[maybe_unused]] int flags, int fd,
                 std::int64_t offset) -> void * {
  // _get_osfhandle returns an intptr_t by contract; converting it to HANDLE
  // is the required Windows CRT bridge.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
  auto *hFile = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
  if (hFile == INVALID_HANDLE_VALUE) {
    errno = EBADF;
    return MAP_FAILED;
  }

  DWORD flProtect = PAGE_READONLY;
  DWORD dwAccess = FILE_MAP_READ;

  if ((static_cast<unsigned int>(prot) &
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
    return MAP_FAILED;
  }

  const auto offset_bits = static_cast<std::uint64_t>(offset);
  auto const offsetLow = static_cast<DWORD>(offset_bits & 0xFFFFFFFFULL);
  auto const offsetHigh =
      static_cast<DWORD>((offset_bits >> 32U) & 0xFFFFFFFFULL);

  void *ptr = MapViewOfFile(hMap, dwAccess, offsetHigh, offsetLow, length);
  CloseHandle(hMap);

  if (ptr == nullptr) {
    DWORD const err = GetLastError();
    if (err == ERROR_INVALID_PARAMETER) {
      errno = EINVAL;
    } else {
      errno = ENOMEM;
    }
    return MAP_FAILED;
  }
  return ptr;
}

inline auto munmap(const void *address, [[maybe_unused]] std::size_t length)
    -> int {
  return (UnmapViewOfFile(address) != 0) ? 0 : -1;
}

inline auto ftruncate(int fd, std::int64_t length) -> int {
  return _chsize_s(fd, length);
}

#ifndef O_BINARY
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define O_BINARY 0x8000
#endif

// System configuration
// Retain the POSIX sysconf constants expected by PTHash.
// NOLINTNEXTLINE(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp,cppcoreguidelines-macro-usage)
#define _SC_PAGESIZE 0
// NOLINTNEXTLINE(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp,cppcoreguidelines-macro-usage)
#define _SC_PHYS_PAGES 1

inline auto sysconf(int name) -> LONG {
  if (name == _SC_PAGESIZE) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return static_cast<LONG>(si.dwPageSize);
  }
  if (name == _SC_PHYS_PAGES) {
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

// madvise (no-op)
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define POSIX_MADV_NORMAL 0
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define POSIX_MADV_RANDOM 0
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define POSIX_MADV_SEQUENTIAL 0
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
// Retain the POSIX interface and ignore its pointer for the Windows no-op.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline auto posix_madvise([[maybe_unused]] const void *address,
                          [[maybe_unused]] std::size_t length,
                          [[maybe_unused]] int advice) -> int {
  return 0;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// Use namespaced mkdir to avoid macro clashes with STL .mkdir()
namespace pthash_win {
inline auto mkdir(const char *path, [[maybe_unused]] int mode) -> int {
  return _mkdir(path);
}
} // namespace pthash_win

#endif // _WIN32

#endif // PTHASH_WINDEFS_H
