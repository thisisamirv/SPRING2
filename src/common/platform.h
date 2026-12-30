#ifndef SPRING_PLATFORM_H_
#define SPRING_PLATFORM_H_

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace spring::platform {

struct ProcessResult {
  int status = -1;
  std::string launch_error;
};

struct ProcessOptions {
  const std::filesystem::path *stdout_path = nullptr;
  const std::filesystem::path *stderr_path = nullptr;
  bool capture_stderr = true;
  bool null_stdin = false;
  bool inherit_stderr = false;
};

struct PrivateDirectoryResult {
  bool created = false;
  // If permissions fail, cleanup_error describes a failed cleanup attempt.
  bool permission_failed = false;
  std::error_code error;
  std::error_code cleanup_error;
};

// Environment changes affect the process. On Windows this does not update the
// C runtime's getenv state. POSIX callers must synchronize environment access.
[[nodiscard]] auto set_environment(const char *name, const char *value) -> bool;
[[nodiscard]] auto process_id() -> uint64_t;

// On Windows, succeeds without changing anything when no console is attached.
[[nodiscard]] auto configure_utf8_console() -> bool;
[[nodiscard]] auto set_binary_stream(std::FILE *stream) -> bool;
[[nodiscard]] auto is_terminal(std::FILE *stream) -> bool;

// Opens a binary stream for reading without inheriting it in child processes.
// Returns nullptr and sets errno on failure.
[[nodiscard]] auto open_binary_read(const char *path) -> std::FILE *;

// Returns the filesystem identity used to group disk reservations.
[[nodiscard]] auto filesystem_volume_key(const std::filesystem::path &parent)
    -> std::string;

// Creates a new directory with owner-only permissions where supported.
// Never changes an existing path.
[[nodiscard]] auto create_private_directory(const std::filesystem::path &path)
    -> PrivateDirectoryResult;

// Normalizes a wait/system status without changing non-exit statuses.
[[nodiscard]] auto normalize_process_status(int status) -> int;

// Runs directly, without a shell. If provided, capture_path receives standard
// output and, by default, standard error. When capture_stderr is false and
// capture_path is provided, standard error is discarded.
// The status is the normalized child exit status.
[[nodiscard]] auto run_process(const std::vector<std::string> &command_args,
                               const std::filesystem::path *capture_path,
                               bool capture_stderr = true) -> ProcessResult;

// Separately captures stderr when stderr_path is provided. null_stdin supplies
// an empty input stream to the child. inherit_stderr keeps the parent's stderr
// when stdout is captured and stderr_path is not provided.
[[nodiscard]] auto run_process(const std::vector<std::string> &command_args,
                               const ProcessOptions &options) -> ProcessResult;

} // namespace spring::platform

#endif // SPRING_PLATFORM_H_
