#include "platform.h"
#include "environment.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// Win32 leaf headers depend on declarations from the umbrella header.
#include <windows.h> // IWYU pragma: keep

#if __has_include(<consoleapi.h>)
#include <consoleapi.h>
#endif
#if __has_include(<consoleapi2.h>)
#include <consoleapi2.h>
#endif
#include <basetsd.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#include <corecrt_share.h>
// The MSVC CRT declares _fileno in stdio.h.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <stdio.h>
#else
#include <io.h>
#include <share.h>
#endif
#include <errhandlingapi.h>
#include <fcntl.h>
#include <fileapi.h>
#include <handleapi.h>
#include <minwinbase.h>
#include <minwindef.h>
#include <processenv.h>
#include <processthreadsapi.h>
#include <stringapiset.h>
#include <synchapi.h>
#include <winbase.h>
#include <winerror.h>
#include <winnls.h>
#include <winnt.h>
#else
#include <cerrno>
#include <cstdlib>
#include <iterator>
#ifdef __APPLE__
#include <crt_externs.h>
#endif
#include <fcntl.h>
#include <spawn.h>
// POSIX environment functions are declared by <stdlib.h>.
// NOLINTNEXTLINE(hicpp-deprecated-headers,modernize-deprecated-headers)
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h> // IWYU pragma: keep
#include <sys/wait.h>
#include <unistd.h>

#endif

namespace spring::platform {
namespace {

#ifdef _WIN32
auto utf8_to_wide(const std::string &value) -> std::wstring {
  if (value.empty()) {
    return {};
  }
  const int needed =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                          static_cast<int>(value.size()), nullptr, 0);
  if (needed <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(needed), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                          static_cast<int>(value.size()), wide.data(),
                          needed) <= 0) {
    return {};
  }
  return wide;
}

auto quote_windows_command_arg_wide(const std::wstring &value) -> std::wstring {
  if (!value.empty() && value.find_first_of(L" \t\"") == std::wstring::npos) {
    return value;
  }

  std::wstring quoted = L"\"";
  std::size_t backslash_count = 0;
  for (const wchar_t ch : value) {
    if (ch == L'\\') {
      ++backslash_count;
      continue;
    }

    if (ch == L'"') {
      quoted.append((backslash_count * 2) + 1, L'\\');
      quoted.push_back(L'"');
      backslash_count = 0;
      continue;
    }

    quoted.append(backslash_count, L'\\');
    backslash_count = 0;
    quoted.push_back(ch);
  }

  quoted.append(backslash_count * 2, L'\\');
  quoted.push_back(L'"');
  return quoted;
}

struct WindowsProcessLaunch {
  std::wstring application;
  std::wstring command_line;
};

struct WindowsRedirects {
  HANDLE capture = INVALID_HANDLE_VALUE;
  HANDLE stderr_handle = INVALID_HANDLE_VALUE;
  HANDLE stdin_handle = INVALID_HANDLE_VALUE;
  std::vector<HANDLE> duplicated;

  void close() const {
    if (capture != INVALID_HANDLE_VALUE) {
      CloseHandle(capture);
    }
    if (stderr_handle != INVALID_HANDLE_VALUE) {
      CloseHandle(stderr_handle);
    }
    if (stdin_handle != INVALID_HANDLE_VALUE) {
      CloseHandle(stdin_handle);
    }
    for (auto *const handle : duplicated) {
      CloseHandle(handle);
    }
  }

  auto duplicate_standard_handle(DWORD identifier) -> HANDLE {
    auto *const original = GetStdHandle(identifier);
    if (original == nullptr || original == INVALID_HANDLE_VALUE) {
      return nullptr;
    }
    HANDLE copy = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), original, GetCurrentProcess(),
                        &copy, 0, TRUE, DUPLICATE_SAME_ACCESS) == 0) {
      throw std::system_error(static_cast<int>(GetLastError()),
                              std::system_category(),
                              "Unable to duplicate standard handle");
    }
    duplicated.push_back(copy);
    return copy;
  }
};

auto launch_windows_process(const WindowsProcessLaunch &launch,
                            const ProcessOptions &options) -> ProcessResult {
  static std::mutex handle_inheritance_mutex;
  std::unique_lock handle_lock(handle_inheritance_mutex);
  std::vector<wchar_t> mutable_command(launch.command_line.begin(),
                                       launch.command_line.end());
  mutable_command.push_back(L'\0');

  SECURITY_ATTRIBUTES security_attributes{
      .nLength = sizeof(SECURITY_ATTRIBUTES),
      .lpSecurityDescriptor = nullptr,
      .bInheritHandle = TRUE,
  };

  WindowsRedirects redirects;
  HANDLE &capture_handle = redirects.capture;
  HANDLE &stderr_handle = redirects.stderr_handle;
  HANDLE &stdin_handle = redirects.stdin_handle;
  if (options.stdout_path != nullptr) {
    capture_handle =
        CreateFileW(options.stdout_path->c_str(), GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, &security_attributes,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (capture_handle == INVALID_HANDLE_VALUE) {
      return {
          .status = -1,
          .launch_error =
              "Unable to open process capture file: " +
              std::system_category().message(static_cast<int>(GetLastError())),
      };
    }
  }
  if (options.stderr_path != nullptr ||
      (options.stdout_path != nullptr && !options.capture_stderr &&
       !options.inherit_stderr)) {
    const wchar_t *path =
        options.stderr_path != nullptr ? options.stderr_path->c_str() : L"NUL";
    stderr_handle = CreateFileW(
        path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security_attributes,
        options.stderr_path != nullptr ? CREATE_ALWAYS : OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stderr_handle == INVALID_HANDLE_VALUE) {
      const DWORD error = GetLastError();
      redirects.close();
      return {
          .status = -1,
          .launch_error =
              "Unable to redirect process stderr: " +
              std::system_category().message(static_cast<int>(error)),
      };
    }
  }
  if (options.null_stdin) {
    stdin_handle = CreateFileW(
        L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security_attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stdin_handle == INVALID_HANDLE_VALUE) {
      const DWORD error = GetLastError();
      redirects.close();
      return {
          .status = -1,
          .launch_error =
              "Unable to redirect process stdin: " +
              std::system_category().message(static_cast<int>(error)),
      };
    }
  }

  STARTUPINFOEXW startup_info{};
  startup_info.StartupInfo.cb = sizeof(STARTUPINFOW);
  const bool redirected = capture_handle != INVALID_HANDLE_VALUE ||
                          stderr_handle != INVALID_HANDLE_VALUE ||
                          stdin_handle != INVALID_HANDLE_VALUE;
  const auto release_attribute_storage = [](void *storage) noexcept {
    ::operator delete(storage);
  };
  std::unique_ptr<void, decltype(release_attribute_storage)> attribute_storage(
      nullptr, release_attribute_storage);
  std::vector<HANDLE> inherited_handles;
  if (redirected) {
    try {
      auto &info = startup_info.StartupInfo;
      info.cb = sizeof(startup_info);
      info.dwFlags |= STARTF_USESTDHANDLES;
      info.hStdInput =
          options.null_stdin
              ? stdin_handle
              : redirects.duplicate_standard_handle(STD_INPUT_HANDLE);
      info.hStdOutput =
          capture_handle != INVALID_HANDLE_VALUE
              ? capture_handle
              : redirects.duplicate_standard_handle(STD_OUTPUT_HANDLE);
      if (stderr_handle != INVALID_HANDLE_VALUE) {
        info.hStdError = stderr_handle;
      } else if (capture_handle != INVALID_HANDLE_VALUE &&
                 options.capture_stderr && !options.inherit_stderr) {
        info.hStdError = capture_handle;
      } else {
        info.hStdError = redirects.duplicate_standard_handle(STD_ERROR_HANDLE);
      }
      for (auto *const handle :
           {info.hStdInput, info.hStdOutput, info.hStdError}) {
        if (handle != nullptr && handle != INVALID_HANDLE_VALUE &&
            std::ranges::find(inherited_handles, handle) ==
                inherited_handles.end()) {
          inherited_handles.push_back(handle);
        }
      }
      SIZE_T bytes = 0;
      InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
      if (bytes != 0) {
        attribute_storage.reset(::operator new(bytes));
      }
      startup_info.lpAttributeList =
          static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.get());
      if (InitializeProcThreadAttributeList(startup_info.lpAttributeList, 1, 0,
                                            &bytes) == 0) {
        throw std::system_error(static_cast<int>(GetLastError()),
                                std::system_category(),
                                "Unable to initialize process attributes");
      }
      if (UpdateProcThreadAttribute(
              startup_info.lpAttributeList, 0,
              PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
              static_cast<void *>(inherited_handles.data()),
              inherited_handles.size() * sizeof(HANDLE), nullptr,
              nullptr) == 0) {
        const auto error = GetLastError();
        DeleteProcThreadAttributeList(startup_info.lpAttributeList);
        startup_info.lpAttributeList = nullptr;
        throw std::system_error(static_cast<int>(error), std::system_category(),
                                "Unable to restrict inherited handles");
      }
    } catch (const std::system_error &error) {
      redirects.close();
      return {.status = -1, .launch_error = error.what()};
    }
  }

  PROCESS_INFORMATION process_info{};
  const BOOL created =
      CreateProcessW(launch.application.c_str(), mutable_command.data(),
                     nullptr, nullptr, static_cast<BOOL>(redirected),
                     redirected ? EXTENDED_STARTUPINFO_PRESENT : 0, nullptr,
                     nullptr, &startup_info.StartupInfo, &process_info);
  const DWORD create_error = created == 0 ? GetLastError() : 0;
  if (startup_info.lpAttributeList != nullptr) {
    DeleteProcThreadAttributeList(startup_info.lpAttributeList);
  }

  if (created == 0) {
    redirects.close();
    return {
        .status = static_cast<int>(create_error),
        .launch_error =
            "Unable to start process: " +
            std::system_category().message(static_cast<int>(create_error)),
    };
  }
  redirects.close();
  handle_lock.unlock();

  const DWORD wait_result =
      WaitForSingleObject(process_info.hProcess, INFINITE);
  const DWORD wait_error = wait_result == WAIT_FAILED ? GetLastError() : 0;
  DWORD exit_code = 1;
  const BOOL got_exit_code =
      GetExitCodeProcess(process_info.hProcess, &exit_code);
  const DWORD exit_error = got_exit_code == 0 ? GetLastError() : 0;
  CloseHandle(process_info.hThread);
  CloseHandle(process_info.hProcess);
  if (wait_result != WAIT_OBJECT_0) {
    return {
        .status = -1,
        .launch_error =
            "Unable to wait for process: " +
            std::system_category().message(static_cast<int>(wait_error)),
    };
  }
  if (got_exit_code == 0) {
    return {
        .status = -1,
        .launch_error =
            "Unable to read process exit code: " +
            std::system_category().message(static_cast<int>(exit_error)),
    };
  }
  return {.status = static_cast<int>(exit_code), .launch_error = {}};
}

auto run_process_impl(const std::vector<std::string> &command_args,
                      const ProcessOptions &options) -> ProcessResult {
  if (command_args.empty()) {
    return {.status = -1, .launch_error = "Cannot launch an empty command."};
  }

  // spring2 embeds a UTF-8 activeCodePage manifest; launch with wide APIs so
  // non-ASCII build/asset/temp paths survive into the child argv.
  const std::wstring exe_wide = utf8_to_wide(command_args.front());
  if (exe_wide.empty()) {
    return {.status = -1, .launch_error = "Invalid process executable path."};
  }

  std::wstring command_line = quote_windows_command_arg_wide(exe_wide);
  for (std::size_t index = 1; index < command_args.size(); ++index) {
    const auto &arg = command_args.at(index);
    const std::wstring arg_wide = utf8_to_wide(arg);
    if (arg_wide.empty() && !arg.empty()) {
      return {.status = -1, .launch_error = "Invalid UTF-8 process argument."};
    }
    command_line.push_back(L' ');
    command_line += quote_windows_command_arg_wide(arg_wide);
  }

  return launch_windows_process(
      {.application = exe_wide, .command_line = std::move(command_line)},
      options);
}
#else
constexpr int kPosixCommandCannotExecuteStatus = 126;
constexpr int kPosixCommandNotFoundStatus = 127;
constexpr mode_t kCapturedOutputFileMode = 0666; // NOLINT(misc-include-cleaner)

auto run_process_impl(const std::vector<std::string> &command_args,
                      const ProcessOptions &options) -> ProcessResult {
  if (command_args.empty()) {
    return {.status = -1, .launch_error = "Cannot launch an empty command."};
  }

  std::vector<std::string> arguments = command_args;
  std::vector<char *> argv;
  argv.reserve(command_args.size() + 1);
  std::ranges::transform(arguments, std::back_inserter(argv),
                         // POSIX argv requires mutable character pointers.
                         // cppcheck-suppress constParameterReference
                         [](std::string &arg) { return arg.data(); });
  argv.push_back(nullptr);

  posix_spawn_file_actions_t file_actions{};
  const posix_spawn_file_actions_t *file_actions_ptr = nullptr;
  if (options.stdout_path != nullptr || options.stderr_path != nullptr ||
      options.null_stdin) {
    int action_error = posix_spawn_file_actions_init(&file_actions);
    if (action_error != 0) {
      return {
          .status = kPosixCommandCannotExecuteStatus,
          .launch_error =
              std::string("Unable to initialize process file actions: ") +
              std::error_code(action_error, std::generic_category()).message(),
      };
    }
    if (options.stdout_path != nullptr) {
      action_error = posix_spawn_file_actions_addopen(
          &file_actions, STDOUT_FILENO, options.stdout_path->c_str(),
          // NOLINTNEXTLINE(misc-include-cleaner)
          O_WRONLY | O_CREAT | O_TRUNC, kCapturedOutputFileMode);
    }
    if (action_error == 0 && options.stderr_path != nullptr) {
      action_error = posix_spawn_file_actions_addopen(
          &file_actions, STDERR_FILENO, options.stderr_path->c_str(),
          // NOLINTNEXTLINE(misc-include-cleaner)
          O_WRONLY | O_CREAT | O_TRUNC, kCapturedOutputFileMode);
    } else if (action_error == 0 && options.stdout_path != nullptr &&
               !options.inherit_stderr) {
      if (options.capture_stderr) {
        action_error = posix_spawn_file_actions_adddup2(
            &file_actions, STDOUT_FILENO, STDERR_FILENO);
      } else {
        action_error = posix_spawn_file_actions_addopen(
            &file_actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
      }
    }
    if (action_error == 0 && options.null_stdin) {
      action_error = posix_spawn_file_actions_addopen(
          // NOLINTNEXTLINE(misc-include-cleaner)
          &file_actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    }
    if (action_error != 0) {
      posix_spawn_file_actions_destroy(&file_actions);
      return {
          .status = kPosixCommandCannotExecuteStatus,
          .launch_error =
              std::string("Unable to configure process output: ") +
              std::error_code(action_error, std::generic_category()).message(),
      };
    }
    file_actions_ptr = &file_actions;
  }

  pid_t child = 0; // NOLINT(misc-include-cleaner)
#ifdef __APPLE__
  char *const *environment = *_NSGetEnviron();
#else
  char *const *environment = environ;
#endif
  const int spawn_error = posix_spawnp(&child, argv.front(), file_actions_ptr,
                                       nullptr, argv.data(), environment);
  if (file_actions_ptr != nullptr) {
    posix_spawn_file_actions_destroy(&file_actions);
  }
  if (spawn_error != 0) {
    return {
        .status = spawn_error == ENOENT ? kPosixCommandNotFoundStatus
                                        : kPosixCommandCannotExecuteStatus,
        .launch_error =
            std::string("Unable to start process: ") +
            std::error_code(spawn_error, std::generic_category()).message(),
    };
  }

  int status = 0;
  while (waitpid(child, &status, 0) < 0) {
    if (errno == EINTR) {
      continue;
    }
    return {
        .status = -1,
        .launch_error =
            std::string("Unable to wait for process: ") +
            std::error_code(errno, std::generic_category()).message(),
    };
  }
  return {.status = normalize_process_status(status), .launch_error = {}};
}
#endif

} // namespace

auto set_environment(const char *name, const char *value) -> bool {
  if (name == nullptr || *name == '\0') {
    return false;
  }
#ifdef _WIN32
  if (SetEnvironmentVariableA(name, value) != 0) {
    return true;
  }
  return value == nullptr && GetLastError() == ERROR_ENVVAR_NOT_FOUND;
#else
  // POSIX callers synchronize environment access as documented in platform.h.
  // NOLINTNEXTLINE(concurrency-mt-unsafe,misc-include-cleaner)
  return value == nullptr ? unsetenv(name) == 0 : setenv(name, value, 1) == 0;
#endif
}

auto process_id() -> uint64_t {
#ifdef _WIN32
  return static_cast<uint64_t>(GetCurrentProcessId());
#else
  return static_cast<uint64_t>(getpid());
#endif
}

auto configure_utf8_console() -> bool {
#ifdef _WIN32
  if (GetConsoleCP() == 0 && GetLastError() == ERROR_INVALID_HANDLE) {
    return true;
  }
  const bool input_configured = SetConsoleCP(CP_UTF8) != 0;
  const bool output_configured = SetConsoleOutputCP(CP_UTF8) != 0;
  return input_configured && output_configured;
#else
  return true;
#endif
}

// The Windows CRT requires a mutable FILE pointer.
// cppcheck-suppress constParameterPointer
auto set_binary_stream(std::FILE *stream) -> bool {
#ifdef _WIN32
  return stream != nullptr && _setmode(_fileno(stream), _O_BINARY) != -1;
#else
  return stream != nullptr;
#endif
}

auto open_binary_read(const char *path) -> std::FILE * {
#ifdef _WIN32
  return _fsopen(path, "rbN", _SH_DENYNO);
#else
  // No variadic mode argument is required without O_CREAT or O_TMPFILE.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg,misc-include-cleaner)
  const int descriptor = open(path, O_RDONLY | O_CLOEXEC);
  if (descriptor == -1) {
    return nullptr;
  }
  // NOLINTNEXTLINE(misc-include-cleaner)
  if (auto *stream = fdopen(descriptor, "rb"); stream != nullptr) {
    return stream;
  }
  const int saved_errno = errno;
  if (close(descriptor) != 0) {
    std::perror("Failed to close file descriptor");
  }
  errno = saved_errno;
  return nullptr;
#endif
}

auto is_terminal(std::FILE *stream) -> bool {
  if (stream == nullptr) {
    return false;
  }
#ifdef _WIN32
  return _isatty(_fileno(stream)) != 0;
#else
  return isatty(fileno(stream)) != 0; // NOLINT(misc-include-cleaner)
#endif
}

auto filesystem_volume_key(const std::filesystem::path &parent) -> std::string {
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

auto create_private_directory(const std::filesystem::path &path)
    -> PrivateDirectoryResult {
  PrivateDirectoryResult result;
#ifdef _WIN32
  result.created = std::filesystem::create_directory(path, result.error);
  if (result.created) {
    std::filesystem::permissions(path, std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace,
                                 result.error);
    if (result.error) {
      result.permission_failed = true;
      std::filesystem::remove(path, result.cleanup_error);
    }
  }
#else
  result.created =
      ::mkdir(path.c_str(), S_IRWXU) == 0; // NOLINT(misc-include-cleaner)
  if (!result.created) {
    result.error = std::error_code(errno, std::generic_category());
  }
#endif
  return result;
}

auto normalize_process_status(int status) -> int {
#ifdef _WIN32
  return status;
#else
  if (status == -1) {
    return -1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : status;
#endif
}

auto run_process(const std::vector<std::string> &command_args,
                 const std::filesystem::path *capture_path, bool capture_stderr)
    -> ProcessResult {
  return run_process_impl(command_args, {
                                            .stdout_path = capture_path,
                                            .capture_stderr = capture_stderr,
                                        });
}

auto run_process(const std::vector<std::string> &command_args,
                 const ProcessOptions &options) -> ProcessResult {
  return run_process_impl(command_args, options);
}

} // namespace spring::platform

namespace spring {

auto read_environment_variable(const std::string_view variable_name)
    -> std::optional<std::string> {
  const std::string owned_name(variable_name);
#ifdef _WIN32
  SetLastError(ERROR_SUCCESS);
  DWORD required_size = GetEnvironmentVariableA(owned_name.c_str(), nullptr, 0);
  if (required_size == 0) {
    const DWORD error = GetLastError();
    if (error == ERROR_ENVVAR_NOT_FOUND) {
      return std::nullopt;
    }
    if (error == ERROR_SUCCESS) {
      return std::string{};
    }
    throw std::system_error(static_cast<int>(error), std::system_category(),
                            "Failed to read environment variable.");
  }

  for (;;) {
    std::string value(required_size, '\0');
    SetLastError(ERROR_SUCCESS);
    const DWORD copied_size = GetEnvironmentVariableA(
        owned_name.c_str(), value.data(), required_size);
    if (copied_size == 0) {
      const DWORD error = GetLastError();
      if (error == ERROR_ENVVAR_NOT_FOUND) {
        return std::nullopt;
      }
      if (error == ERROR_SUCCESS) {
        return std::string{};
      }
      if (error != ERROR_INSUFFICIENT_BUFFER) {
        throw std::system_error(static_cast<int>(error), std::system_category(),
                                "Failed to read environment variable.");
      }
      SetLastError(ERROR_SUCCESS);
      required_size = GetEnvironmentVariableA(owned_name.c_str(), nullptr, 0);
      if (required_size == 0) {
        return std::nullopt;
      }
      continue;
    }
    if (copied_size < required_size) {
      value.resize(copied_size);
      return value;
    }
    required_size = copied_size + 1;
  }
#else
  // POSIX getenv storage is invalidated by concurrent environment mutation.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char *const value = std::getenv(owned_name.c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
#endif
}

} // namespace spring
