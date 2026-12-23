// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Implements
// filesystem and tar-archive helpers used for archive assembly, extraction, and
// in-memory member loading.

#include "fs_utils.h"
#include "bounded_access.h"
#include "io_utils.h"
#include "progress.h"
#include "tar_utils.h"
#include "test_failure_injection.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// windows.h supplies types required by the leaf Win32 header.
#include <windows.h> // IWYU pragma: keep

#include <sysinfoapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h> // IWYU pragma: keep
#elif defined(__linux__)
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#else
#include <unistd.h>
#endif

namespace spring {

namespace {

constexpr uint64_t kCgroupV1UnlimitedThreshold = 1ULL << 60U;
#ifdef __linux__
constexpr uint64_t kBytesPerKibibyte = 1024;
constexpr uint64_t kBytesPerMebibyte = 1024 * kBytesPerKibibyte;
#endif

struct cgroup_membership {
  std::filesystem::path path;
  bool unified = false;
};

struct cgroup_mount {
  std::filesystem::path root;
  std::filesystem::path mount_point;
  bool unified = false;
};

auto parse_uint64(const std::string_view text) -> std::optional<uint64_t> {
  uint64_t value = 0;
  const auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) {
    return std::nullopt;
  }
  return value;
}

auto read_first_token(const std::filesystem::path &path)
    -> std::optional<std::string> {
  std::ifstream input(path);
  std::string token;
  if (!(input >> token)) {
    return std::nullopt;
  }
  return token;
}

auto contains_csv_value(const std::string_view values,
                        const std::string_view wanted) -> bool {
  std::istringstream stream{std::string(values)};
  std::string value;
  while (std::getline(stream, value, ',')) {
    if (value == wanted) {
      return true;
    }
  }
  return false;
}

auto decode_mountinfo_path(std::string value) -> std::string {
  constexpr std::array<std::pair<std::string_view, char>, 4> escapes{{
      {"\\040", ' '},
      {"\\011", '\t'},
      {"\\012", '\n'},
      {"\\134", '\\'},
  }};
  for (size_t index = 0; index < value.size();) {
    bool replaced = false;
    for (const auto &[escape, decoded] : escapes) {
      if (value.compare(index, escape.size(), escape) == 0) {
        value.replace(index, escape.size(), 1, decoded);
        ++index;
        replaced = true;
        break;
      }
    }
    if (!replaced) {
      ++index;
    }
  }
  return value;
}

auto read_cgroup_memberships(const std::filesystem::path &proc_root)
    -> std::vector<cgroup_membership> {
  std::ifstream input(proc_root / "self" / "cgroup");
  std::string line;
  std::vector<cgroup_membership> memberships;
  while (std::getline(input, line)) {
    const size_t first_colon = line.find(':');
    const size_t second_colon = first_colon == std::string::npos
                                    ? std::string::npos
                                    : line.find(':', first_colon + 1);
    if (first_colon == std::string::npos || second_colon == std::string::npos) {
      continue;
    }
    const std::string_view hierarchy(line.data(), first_colon);
    const std::string_view controllers(line.data() + first_colon + 1,
                                       second_colon - first_colon - 1);
    const std::string_view path(line.data() + second_colon + 1,
                                line.size() - second_colon - 1);
    if (hierarchy == "0" && controllers.empty()) {
      memberships.push_back(cgroup_membership{
          .path = std::filesystem::path(path),
          .unified = true,
      });
    }
    if (contains_csv_value(controllers, "memory")) {
      memberships.push_back(
          cgroup_membership{.path = std::filesystem::path(path)});
    }
  }
  return memberships;
}

auto is_path_within(const std::filesystem::path &path,
                    const std::filesystem::path &root) -> bool;

auto read_cgroup_mount(const std::filesystem::path &proc_root,
                       const bool unified,
                       const std::filesystem::path &membership_path)
    -> std::optional<cgroup_mount> {
  std::ifstream input(proc_root / "self" / "mountinfo");
  std::string line;
  while (std::getline(input, line)) {
    const size_t separator = line.find(" - ");
    if (separator == std::string::npos) {
      continue;
    }

    std::istringstream mount_fields(line.substr(0, separator));
    std::string mount_id;
    std::string parent_id;
    std::string device;
    std::string root;
    std::string mount_point;
    std::string mount_options;
    if (!(mount_fields >> mount_id >> parent_id >> device >> root >>
          mount_point >> mount_options)) {
      continue;
    }

    std::istringstream filesystem_fields(line.substr(separator + 3));
    std::string filesystem_type;
    std::string source;
    std::string super_options;
    if (!(filesystem_fields >> filesystem_type >> source >> super_options)) {
      continue;
    }

    const auto decoded_root =
        std::filesystem::path(decode_mountinfo_path(std::move(root)))
            .lexically_normal();
    const auto decoded_mount_point =
        std::filesystem::path(decode_mountinfo_path(std::move(mount_point)))
            .lexically_normal();
    if (!is_path_within(membership_path.lexically_normal(), decoded_root)) {
      continue;
    }

    if (unified && filesystem_type == "cgroup2") {
      return cgroup_mount{
          .root = decoded_root,
          .mount_point = decoded_mount_point,
          .unified = true,
      };
    }
    if (!unified && filesystem_type == "cgroup" &&
        (contains_csv_value(mount_options, "memory") ||
         contains_csv_value(super_options, "memory"))) {
      return cgroup_mount{
          .root = decoded_root,
          .mount_point = decoded_mount_point,
      };
    }
  }
  return std::nullopt;
}

auto is_path_within(const std::filesystem::path &path,
                    const std::filesystem::path &root) -> bool {
  auto path_part = path.begin();
  for (auto root_part = root.begin(); root_part != root.end();
       ++root_part, ++path_part) {
    if (path_part == path.end() || *path_part != *root_part) {
      return false;
    }
  }
  return true;
}

auto resolve_cgroup_directory(const cgroup_membership &membership,
                              const cgroup_mount &mount)
    -> std::optional<std::filesystem::path> {
  const auto member_path = membership.path.lexically_normal();
  const auto mount_root = mount.root.lexically_normal();
  if (!is_path_within(member_path, mount_root)) {
    return std::nullopt;
  }
  const auto relative = member_path.lexically_relative(mount_root);
  for (const auto &part : relative) {
    if (part == "..") {
      return std::nullopt;
    }
  }
  return (mount.mount_point / relative).lexically_normal();
}

auto read_cgroup_available_memory_bytes(
    const std::filesystem::path &proc_root,
    std::optional<uint64_t> *minimum_limit = nullptr)
    -> std::optional<uint64_t> {
  std::optional<uint64_t> minimum_available;
  for (const auto &membership : read_cgroup_memberships(proc_root)) {
    const auto mount =
        read_cgroup_mount(proc_root, membership.unified, membership.path);
    if (!mount) {
      continue;
    }
    const auto current_directory = resolve_cgroup_directory(membership, *mount);
    if (!current_directory ||
        !is_path_within(*current_directory, mount->mount_point)) {
      continue;
    }

    auto directory = *current_directory;
    while (is_path_within(directory, mount->mount_point)) {
      const auto limit_token = read_first_token(
          directory /
          (mount->unified ? "memory.max" : "memory.limit_in_bytes"));
      if (limit_token && *limit_token != "max") {
        const auto limit = parse_uint64(*limit_token);
        const auto usage = parse_uint64(
            read_first_token(directory / (mount->unified
                                              ? "memory.current"
                                              : "memory.usage_in_bytes"))
                .value_or(""));
        if (limit && usage &&
            (mount->unified || *limit < kCgroupV1UnlimitedThreshold)) {
          if (minimum_limit != nullptr) {
            *minimum_limit =
                *minimum_limit ? std::min(**minimum_limit, *limit) : limit;
          }
          const uint64_t available = *usage >= *limit ? 0 : *limit - *usage;
          minimum_available = minimum_available
                                  ? std::min(*minimum_available, available)
                                  : available;
        }
      }
      if (directory == mount->mount_point) {
        break;
      }
      const auto parent = directory.parent_path();
      if (parent == directory) {
        break;
      }
      directory = parent;
    }
  }
  return minimum_available;
}

auto read_cgroup_current_memory_bytes(const std::filesystem::path &proc_root)
    -> std::optional<uint64_t> {
  std::optional<uint64_t> maximum_usage;
  for (const auto &membership : read_cgroup_memberships(proc_root)) {
    const auto mount =
        read_cgroup_mount(proc_root, membership.unified, membership.path);
    if (!mount) {
      continue;
    }
    const auto directory = resolve_cgroup_directory(membership, *mount);
    if (!directory || *directory == mount->mount_point) {
      continue;
    }
    const auto token = read_first_token(
        *directory /
        (mount->unified ? "memory.current" : "memory.usage_in_bytes"));
    const auto usage = token ? parse_uint64(*token) : std::nullopt;
    if (usage) {
      maximum_usage = maximum_usage ? std::max(*maximum_usage, *usage) : usage;
    }
  }
  return maximum_usage;
}

#ifdef __linux__
auto saturating_multiply(const uint64_t left, const uint64_t right)
    -> uint64_t {
  if (right != 0 && left > std::numeric_limits<uint64_t>::max() / right) {
    return std::numeric_limits<uint64_t>::max();
  }
  return left * right;
}

auto saturating_add(const uint64_t left, const uint64_t right) -> uint64_t {
  if (left > std::numeric_limits<uint64_t>::max() - right) {
    return std::numeric_limits<uint64_t>::max();
  }
  return left + right;
}

auto parse_memory_amount_bytes(const std::string_view text,
                               const char default_unit)
    -> std::optional<uint64_t> {
  const std::string value(text);
  char *suffix_start = nullptr;
  errno = 0;
  const long double amount = std::strtold(value.c_str(), &suffix_start);
  if (suffix_start == value.c_str() || errno == ERANGE ||
      !std::isfinite(amount) || amount < 0) {
    return std::nullopt;
  }

  std::string unit(suffix_start);
  std::transform(unit.begin(), unit.end(), unit.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  if (unit.empty()) {
    unit = default_unit;
  }

  uint64_t multiplier = 1;
  if (unit == "K" || unit == "KB" || unit == "KIB") {
    multiplier = 1ULL << 10U;
  } else if (unit == "M" || unit == "MB" || unit == "MIB") {
    multiplier = 1ULL << 20U;
  } else if (unit == "G" || unit == "GB" || unit == "GIB") {
    multiplier = 1ULL << 30U;
  } else if (unit == "T" || unit == "TB" || unit == "TIB") {
    multiplier = 1ULL << 40U;
  } else if (unit != "B") {
    return std::nullopt;
  }

  const long double bytes = amount * static_cast<long double>(multiplier);
  if (bytes >= static_cast<long double>(std::numeric_limits<uint64_t>::max())) {
    return std::numeric_limits<uint64_t>::max();
  }
  return static_cast<uint64_t>(bytes);
}

auto environment_value(const char *name) -> std::string {
  const char *value = std::getenv(name);
  return value == nullptr ? std::string{} : std::string(value);
}

auto positive_integer(const std::string_view text) -> std::optional<uint64_t> {
  const auto value = parse_uint64(text);
  if (!value || *value == 0) {
    return std::nullopt;
  }
  return value;
}

enum class scheduler_type { unknown, slurm, lsf, pbs, grid_engine, htcondor };

auto active_scheduler() -> scheduler_type {
  if (!environment_value("LSB_JOBID").empty()) {
    return scheduler_type::lsf;
  }
  if (!environment_value("SLURM_JOB_ID").empty() ||
      !environment_value("SLURM_JOBID").empty()) {
    return scheduler_type::slurm;
  }
  if (!environment_value("LSB_DJOB_RUSAGE").empty() ||
      !environment_value("LSB_SUB_RUSAGE").empty() ||
      !environment_value("LSB_JOB_MEMLIMIT").empty()) {
    return scheduler_type::lsf;
  }
  if (!environment_value("SLURM_MEM_PER_NODE").empty() ||
      !environment_value("SLURM_MEM_PER_CPU").empty() ||
      !environment_value("SLURM_MEM_PER_GPU").empty() ||
      !environment_value("SLURM_CPUS_ON_NODE").empty() ||
      !environment_value("SLURM_JOB_CPUS_PER_NODE").empty() ||
      !environment_value("SLURM_GPUS_ON_NODE").empty()) {
    return scheduler_type::slurm;
  }
  if (!environment_value("PBS_JOBID").empty()) {
    return scheduler_type::pbs;
  }
  if (!environment_value("JOB_ID").empty() &&
      (!environment_value("SGE_ROOT").empty() ||
       !environment_value("SGE_CELL").empty() ||
       !environment_value("NSLOTS").empty() ||
       !environment_value("PE_HOSTFILE").empty())) {
    return scheduler_type::grid_engine;
  }
  if (!environment_value("_CONDOR_JOB_AD").empty() ||
      !environment_value("_CONDOR_MACHINE_AD").empty() ||
      environment_value("BATCH_SYSTEM") == "HTCondor") {
    return scheduler_type::htcondor;
  }
  return scheduler_type::unknown;
}

auto run_scheduler_command(const std::vector<std::string> &arguments)
    -> std::optional<std::string> {
  if (arguments.empty()) {
    return std::nullopt;
  }

  int pipe_fds[2]{};
  if (pipe(pipe_fds) != 0) {
    return std::nullopt;
  }

  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) != 0) {
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    return std::nullopt;
  }
  int action_error =
      posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], STDOUT_FILENO);
  if (action_error == 0) {
    action_error = posix_spawn_file_actions_addclose(&actions, pipe_fds[0]);
  }
  if (action_error == 0) {
    action_error = posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
  }
  if (action_error == 0) {
    action_error = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO,
                                                    "/dev/null", O_WRONLY, 0);
  }
  if (action_error != 0) {
    posix_spawn_file_actions_destroy(&actions);
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    return std::nullopt;
  }

  std::vector<char *> argv;
  argv.reserve(arguments.size() + 1);
  for (const std::string &argument : arguments) {
    argv.push_back(const_cast<char *>(argument.c_str()));
  }
  argv.push_back(nullptr);

  pid_t child = 0;
  const int spawn_error = posix_spawnp(&child, argv.front(), &actions, nullptr,
                                       argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  close(pipe_fds[1]);
  if (spawn_error != 0) {
    close(pipe_fds[0]);
    return std::nullopt;
  }

  constexpr auto timeout = std::chrono::seconds(10);
  constexpr size_t maximum_output_bytes = 1024 * 1024;
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  std::string output;
  bool pipe_open = true;
  bool child_reaped = false;
  int child_status = 0;

  while (pipe_open || !child_reaped) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      if (!child_reaped) {
        kill(child, SIGKILL);
        while (waitpid(child, &child_status, 0) < 0 && errno == EINTR) {
        }
      }
      close(pipe_fds[0]);
      return std::nullopt;
    }

    if (pipe_open) {
      pollfd descriptor{
          .fd = pipe_fds[0], .events = POLLIN | POLLHUP, .revents = 0};
      const auto remaining =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
              .count();
      const int poll_result = poll(
          &descriptor, 1, static_cast<int>(std::min<int64_t>(remaining, 100)));
      if (poll_result < 0 && errno != EINTR) {
        if (!child_reaped) {
          kill(child, SIGKILL);
          while (waitpid(child, &child_status, 0) < 0 && errno == EINTR) {
          }
        }
        close(pipe_fds[0]);
        return std::nullopt;
      }
      if (poll_result > 0 &&
          (descriptor.revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
        std::array<char, 8192> buffer{};
        const ssize_t count = read(pipe_fds[0], buffer.data(), buffer.size());
        if (count == 0) {
          pipe_open = false;
        } else if (count > 0) {
          const size_t captured =
              std::min(static_cast<size_t>(count),
                       maximum_output_bytes -
                           std::min(output.size(), maximum_output_bytes));
          output.append(buffer.data(), captured);
        } else if (errno != EINTR && errno != EAGAIN) {
          if (!child_reaped) {
            kill(child, SIGKILL);
            while (waitpid(child, &child_status, 0) < 0 && errno == EINTR) {
            }
          }
          close(pipe_fds[0]);
          return std::nullopt;
        }
      }
    } else {
      poll(nullptr, 0, 100);
    }

    if (!child_reaped) {
      const pid_t waited = waitpid(child, &child_status, WNOHANG);
      if (waited == child) {
        child_reaped = true;
      } else if (waited < 0 && errno != EINTR) {
        close(pipe_fds[0]);
        return std::nullopt;
      }
    }
  }

  close(pipe_fds[0]);
  if (!WIFEXITED(child_status) || WEXITSTATUS(child_status) != 0) {
    return std::nullopt;
  }
  return output;
}

auto parse_scheduler_job_fields(const std::string_view output)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> fields;
  std::istringstream stream{std::string(output)};
  std::string token;
  while (stream >> token) {
    const size_t equals = token.find('=');
    if (equals != std::string::npos && equals > 0 &&
        equals + 1 < token.size()) {
      fields.insert_or_assign(token.substr(0, equals),
                              token.substr(equals + 1));
    }
  }
  return fields;
}

auto parse_rusage_memory(const std::string_view text)
    -> std::optional<uint64_t> {
  std::string upper(text);
  std::transform(upper.begin(), upper.end(), upper.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  const size_t start_token = upper.find("MEM=");
  if (start_token == std::string::npos) {
    return std::nullopt;
  }
  const size_t start = start_token + 4;
  const size_t end = upper.find_first_of(",):] \t\r\n", start);
  return parse_memory_amount_bytes(
      std::string_view(text).substr(
          start, (end == std::string::npos ? text.size() : end) - start),
      'M');
}

auto parse_lsf_memory_limit(const std::string_view output)
    -> std::optional<uint64_t> {
  std::istringstream stream{std::string(output)};
  std::string value;
  if (!(stream >> value) || value == "-" || value == "unlimited" ||
      value == "UNLIMITED") {
    return std::nullopt;
  }
  const bool has_unit =
      value.find_first_of("KkMmGgTtPpBb") != std::string::npos;
  if (!has_unit) {
    value += 'K';
  }
  const auto bytes = parse_memory_amount_bytes(value, 'K');
  return bytes && *bytes > 0 ? bytes : std::nullopt;
}

auto trim_ascii(const std::string_view value) -> std::string_view {
  const size_t first = value.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }
  const size_t last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

auto ascii_lower(std::string value) -> std::string {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return value;
}

auto parse_scheduler_resource_value(const std::string_view output,
                                    const std::string_view resource_name)
    -> std::optional<std::string> {
  std::istringstream lines{std::string(output)};
  std::string line;
  const std::string expected = ascii_lower(std::string(resource_name));
  while (std::getline(lines, line)) {
    const size_t equals = line.find('=');
    if (equals == std::string::npos ||
        ascii_lower(std::string(trim_ascii(
            std::string_view(line).substr(0, equals)))) != expected) {
      continue;
    }
    const std::string_view value =
        trim_ascii(std::string_view(line).substr(equals + 1));
    const size_t end = value.find_first_of(", \t\r\n");
    const std::string token(value.substr(0, end));
    if (!token.empty()) {
      return token;
    }
  }
  return std::nullopt;
}

auto parse_grid_engine_resource(const std::string_view output,
                                const std::string_view resource_name)
    -> std::optional<uint64_t> {
  std::string upper(output);
  std::transform(upper.begin(), upper.end(), upper.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  const size_t hard_resources = upper.find("HARD RESOURCE_LIST:");
  if (hard_resources == std::string::npos) {
    return std::nullopt;
  }
  const size_t resources_start =
      hard_resources + std::string_view("HARD RESOURCE_LIST:").size();
  const size_t soft_resources =
      upper.find("SOFT RESOURCE_LIST:", resources_start);
  const size_t resources_end =
      soft_resources == std::string::npos ? upper.size() : soft_resources;
  const std::string_view hard_resource_text = std::string_view(output).substr(
      resources_start, resources_end - resources_start);
  const std::string_view upper_hard_resource_text =
      std::string_view(upper).substr(resources_start,
                                     resources_end - resources_start);
  std::string key(resource_name);
  std::transform(key.begin(), key.end(), key.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  key += '=';
  size_t key_start = upper_hard_resource_text.find(key);
  while (key_start != std::string::npos && key_start > 0) {
    const unsigned char previous =
        static_cast<unsigned char>(upper_hard_resource_text[key_start - 1]);
    if (std::isalnum(previous) == 0 && previous != '_') {
      break;
    }
    key_start = upper_hard_resource_text.find(key, key_start + 1);
  }
  if (key_start == std::string::npos) {
    return std::nullopt;
  }
  const size_t start = key_start + key.size();
  const size_t end =
      upper_hard_resource_text.find_first_of(",; \t\r\n]", start);
  const auto bytes = parse_memory_amount_bytes(
      hard_resource_text.substr(
          start,
          (end == std::string::npos ? hard_resource_text.size() : end) - start),
      'B');
  return bytes && *bytes > 0 ? bytes : std::nullopt;
}

auto classad_memory_attribute(const std::string &path,
                              const std::string_view attribute)
    -> std::optional<uint64_t> {
  if (path.empty()) {
    return std::nullopt;
  }
  std::ifstream input(path);
  std::string line;
  const std::string expected = ascii_lower(std::string(attribute));
  while (std::getline(input, line)) {
    const size_t equals = line.find('=');
    if (equals == std::string::npos ||
        ascii_lower(std::string(trim_ascii(
            std::string_view(line).substr(0, equals)))) != expected) {
      continue;
    }
    std::string_view value =
        trim_ascii(std::string_view(line).substr(equals + 1));
    const size_t comment = value.find('#');
    if (comment != std::string_view::npos) {
      value = trim_ascii(value.substr(0, comment));
    }
    const auto bytes = parse_memory_amount_bytes(value, 'M');
    return bytes && *bytes > 0 ? bytes : std::nullopt;
  }
  return std::nullopt;
}

auto slurm_node_cpu_count() -> std::optional<uint64_t>;
auto slurm_node_gpu_count() -> std::optional<uint64_t>;

auto scheduler_environment_memory_limit(scheduler_type scheduler)
    -> std::optional<uint64_t> {
  std::optional<uint64_t> limit;
  if (scheduler == scheduler_type::slurm) {
    if (const auto per_node = parse_memory_amount_bytes(
            environment_value("SLURM_MEM_PER_NODE"), 'M');
        per_node && *per_node > 0) {
      return per_node;
    }
    if (const auto per_cpu = parse_memory_amount_bytes(
            environment_value("SLURM_MEM_PER_CPU"), 'M');
        per_cpu && *per_cpu > 0) {
      if (const auto cpus = slurm_node_cpu_count()) {
        return saturating_multiply(*per_cpu, *cpus);
      }
    }
    if (const auto per_gpu = parse_memory_amount_bytes(
            environment_value("SLURM_MEM_PER_GPU"), 'M');
        per_gpu && *per_gpu > 0) {
      if (const auto gpus = slurm_node_gpu_count()) {
        return saturating_multiply(*per_gpu, *gpus);
      }
    }
  } else if (scheduler == scheduler_type::lsf) {
    if (const auto job_limit = parse_memory_amount_bytes(
            environment_value("LSB_JOB_MEMLIMIT"), 'K');
        job_limit && *job_limit > 0) {
      limit = job_limit;
    }
    for (const char *variable : {"LSB_DJOB_RUSAGE", "LSB_SUB_RUSAGE"}) {
      if (const auto rusage =
              parse_rusage_memory(environment_value(variable))) {
        limit = limit ? std::min(*limit, *rusage) : rusage;
      }
    }
  }
  return limit;
}

auto slurm_job_id() -> std::string {
  const std::string job_id = environment_value("SLURM_JOB_ID");
  return job_id.empty() ? environment_value("SLURM_JOBID") : job_id;
}

auto slurm_node_cpu_count() -> std::optional<uint64_t> {
  if (const auto cpus =
          positive_integer(environment_value("SLURM_CPUS_ON_NODE"))) {
    return cpus;
  }

  const std::string layout = environment_value("SLURM_JOB_CPUS_PER_NODE");
  if (layout.empty()) {
    return std::nullopt;
  }

  struct cpu_group {
    uint64_t count;
    uint64_t repeats;
  };
  std::vector<cpu_group> groups;
  std::istringstream group_stream(layout);
  std::string group_text;
  while (std::getline(group_stream, group_text, ',')) {
    const size_t repeat_start = group_text.find("(x");
    const size_t close = group_text.find(')', repeat_start);
    const auto count =
        positive_integer(std::string_view(group_text).substr(0, repeat_start));
    if (!count) {
      return std::nullopt;
    }
    uint64_t repeats = 1;
    if (repeat_start != std::string::npos) {
      if (close == std::string::npos || close + 1 != group_text.size()) {
        return std::nullopt;
      }
      const auto parsed_repeats = positive_integer(
          std::string_view(group_text)
              .substr(repeat_start + 2, close - repeat_start - 2));
      if (!parsed_repeats) {
        return std::nullopt;
      }
      repeats = *parsed_repeats;
    } else if (group_text.find(')') != std::string::npos) {
      return std::nullopt;
    }
    groups.push_back({.count = *count, .repeats = repeats});
  }
  if (groups.empty()) {
    return std::nullopt;
  }
  if (std::all_of(groups.begin(), groups.end(), [&](const cpu_group &group) {
        return group.count == groups.front().count;
      })) {
    return groups.front().count;
  }

  const auto node_id_text = environment_value("SLURM_NODEID");
  const auto node_id = parse_uint64(node_id_text);
  if (!node_id) {
    return std::nullopt;
  }
  uint64_t remaining_node_id = *node_id;
  for (const cpu_group &group : groups) {
    if (remaining_node_id < group.repeats) {
      return group.count;
    }
    remaining_node_id -= group.repeats;
  }
  return std::nullopt;
}

auto slurm_node_gpu_count() -> std::optional<uint64_t> {
  if (const auto gpus =
          positive_integer(environment_value("SLURM_GPUS_ON_NODE"))) {
    return gpus;
  }
  return positive_integer(environment_value("SLURM_GPUS_PER_NODE"));
}

auto slurm_is_single_node() -> bool {
  for (const char *variable :
       {"SLURM_JOB_NUM_NODES", "SLURM_NNODES", "SLURM_STEP_NUM_NODES"}) {
    if (const auto nodes = positive_integer(environment_value(variable));
        nodes && *nodes > 1) {
      return false;
    }
  }
  const std::string layout = environment_value("SLURM_JOB_CPUS_PER_NODE");
  if (layout.find(',') != std::string::npos ||
      layout.find("(x") != std::string::npos) {
    return false;
  }
  return true;
}

auto slurm_memory_limit_bytes() -> std::optional<uint64_t> {
  if (const auto environment_limit =
          scheduler_environment_memory_limit(scheduler_type::slurm)) {
    return environment_limit;
  }

  const std::string job_id = slurm_job_id();
  if (job_id.empty()) {
    return std::nullopt;
  }
  const auto output =
      run_scheduler_command({"scontrol", "show", "job", job_id});
  if (!output) {
    return std::nullopt;
  }
  const auto fields = parse_scheduler_job_fields(*output);
  if (const auto node_memory = fields.find("MinMemoryNode");
      node_memory != fields.end()) {
    if (const auto bytes = parse_memory_amount_bytes(node_memory->second, 'M');
        bytes && *bytes > 0) {
      return bytes;
    }
  }
  const auto cpu_memory = fields.find("MinMemoryCPU");
  if (cpu_memory == fields.end()) {
    return std::nullopt;
  }
  const auto bytes_per_cpu = parse_memory_amount_bytes(cpu_memory->second, 'M');
  if (!bytes_per_cpu || *bytes_per_cpu == 0) {
    return std::nullopt;
  }
  uint64_t cpus = slurm_node_cpu_count().value_or(0);
  if (cpus == 0 && slurm_is_single_node()) {
    cpus = positive_integer(fields.contains("NumCPUs") ? fields.at("NumCPUs")
                                                       : std::string{})
               .value_or(0);
  }
  return cpus > 0 ? std::optional<uint64_t>(
                        saturating_multiply(*bytes_per_cpu, cpus))
                  : std::nullopt;
}

auto lsf_memory_limit_bytes() -> std::optional<uint64_t> {
  std::optional<uint64_t> limit =
      scheduler_environment_memory_limit(scheduler_type::lsf);
  if (limit) {
    return limit;
  }
  const std::string job_id = environment_value("LSB_JOBID");
  if (job_id.empty()) {
    return std::nullopt;
  }
  const auto output =
      run_scheduler_command({"bjobs", "-noheader", "-o", "memlimit:K", job_id});
  return output ? parse_lsf_memory_limit(*output) : std::nullopt;
}

auto pbs_nodefile_has_multiple_hosts() -> bool {
  const std::string nodefile_path = environment_value("PBS_NODEFILE");
  if (!nodefile_path.empty()) {
    std::ifstream nodefile(nodefile_path);
    if (!nodefile.is_open()) {
      return false;
    }
    std::unordered_set<std::string> hosts;
    std::string host;
    while (nodefile >> host) {
      hosts.insert(host);
      if (hosts.size() > 1) {
        return true;
      }
    }
  }
  return false;
}

auto pbs_single_node_job(const std::string_view output) -> bool {
  if (pbs_nodefile_has_multiple_hosts()) {
    return false;
  }
  const auto exec_host = parse_scheduler_resource_value(output, "exec_host");
  if (exec_host) {
    std::istringstream entries(*exec_host);
    std::string entry;
    std::string first_host;
    while (std::getline(entries, entry, '+')) {
      const size_t slash = entry.find('/');
      if (slash == std::string::npos || slash == 0) {
        return false;
      }
      const std::string host = entry.substr(0, slash);
      if (first_host.empty()) {
        first_host = host;
      } else if (host != first_host) {
        return false;
      }
    }
    return !first_host.empty();
  }
  const auto nodes = positive_integer(environment_value("PBS_NUM_NODES"));
  return nodes && *nodes == 1;
}

auto parse_pbs_select_memory(const std::string_view selection)
    -> std::optional<uint64_t> {
  uint64_t total_memory = 0;
  size_t chunk_start = 0;
  while (chunk_start < selection.size()) {
    const size_t chunk_end = selection.find('+', chunk_start);
    const std::string_view chunk = selection.substr(
        chunk_start,
        (chunk_end == std::string_view::npos ? selection.size() : chunk_end) -
            chunk_start);
    const size_t first_colon = chunk.find(':');
    uint64_t chunk_count = 1;
    size_t resources_start = 0;
    if (first_colon != std::string_view::npos) {
      if (const auto count = positive_integer(chunk.substr(0, first_colon))) {
        chunk_count = *count;
        resources_start = first_colon + 1;
      }
    }

    std::optional<uint64_t> chunk_memory;
    size_t resource_start = resources_start;
    while (resource_start < chunk.size()) {
      const size_t resource_end = chunk.find(':', resource_start);
      const std::string_view resource =
          chunk.substr(resource_start,
                       (resource_end == std::string_view::npos ? chunk.size()
                                                               : resource_end) -
                           resource_start);
      const size_t equals = resource.find('=');
      if (equals != std::string_view::npos &&
          ascii_lower(std::string(resource.substr(0, equals))) == "mem") {
        chunk_memory =
            parse_memory_amount_bytes(resource.substr(equals + 1), 'B');
        break;
      }
      if (resource_end == std::string_view::npos) {
        break;
      }
      resource_start = resource_end + 1;
    }
    if (!chunk_memory || *chunk_memory == 0) {
      return std::nullopt;
    }
    total_memory = saturating_add(
        total_memory, saturating_multiply(*chunk_memory, chunk_count));
    if (chunk_end == std::string_view::npos) {
      break;
    }
    chunk_start = chunk_end + 1;
  }
  return total_memory > 0 ? std::optional<uint64_t>(total_memory)
                          : std::nullopt;
}

auto parse_pbs_exec_vnode_memory(const std::string_view exec_vnode)
    -> std::optional<uint64_t> {
  std::string upper(exec_vnode);
  std::transform(upper.begin(), upper.end(), upper.begin(),
                 [](const unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  uint64_t total_memory = 0;
  size_t search_start = 0;
  bool found_memory = false;
  while (true) {
    const size_t memory_key = upper.find(":MEM=", search_start);
    if (memory_key == std::string::npos) {
      break;
    }
    const size_t value_start = memory_key + 5;
    const size_t value_end = upper.find_first_of(":)+, \t\r\n", value_start);
    const auto memory = parse_memory_amount_bytes(
        exec_vnode.substr(
            value_start,
            (value_end == std::string::npos ? exec_vnode.size() : value_end) -
                value_start),
        'B');
    if (!memory || *memory == 0) {
      return std::nullopt;
    }
    total_memory = saturating_add(total_memory, *memory);
    found_memory = true;
    search_start = value_start;
  }
  return found_memory ? std::optional<uint64_t>(total_memory) : std::nullopt;
}

auto pbs_memory_limit_bytes() -> std::optional<uint64_t> {
  const std::string job_id = environment_value("PBS_JOBID");
  const auto output = run_scheduler_command({"qstat", "-f", "-w", job_id});
  if (!output || !pbs_single_node_job(*output)) {
    return std::nullopt;
  }
  if (const auto exec_vnode =
          parse_scheduler_resource_value(*output, "exec_vnode")) {
    if (const auto memory = parse_pbs_exec_vnode_memory(*exec_vnode)) {
      return memory;
    }
  }
  if (const auto selection =
          parse_scheduler_resource_value(*output, "Resource_List.select")) {
    if (const auto memory = parse_pbs_select_memory(*selection)) {
      return memory;
    }
  }
  const auto memory =
      parse_scheduler_resource_value(*output, "Resource_List.mem");
  return memory ? parse_memory_amount_bytes(*memory, 'B') : std::nullopt;
}

auto grid_engine_slots_on_node() -> uint64_t {
  const std::string hostfile_path = environment_value("PE_HOSTFILE");
  if (!hostfile_path.empty()) {
    std::array<char, 256> hostname{};
    if (gethostname(hostname.data(), hostname.size()) != 0) {
      return 1;
    }
    std::string local_host(hostname.data());
    const size_t local_dot = local_host.find('.');
    if (local_dot != std::string::npos) {
      local_host.resize(local_dot);
    }

    std::ifstream hostfile(hostfile_path);
    std::string line;
    uint64_t host_slots = 0;
    while (std::getline(hostfile, line)) {
      std::istringstream entry(line);
      std::string host;
      std::string queue;
      std::string processors;
      uint64_t slots = 0;
      if (!(entry >> host >> slots >> queue >> processors)) {
        return 1;
      }
      const size_t host_dot = host.find('.');
      if (host_dot != std::string::npos) {
        host.resize(host_dot);
      }
      if (host == local_host) {
        host_slots = saturating_add(host_slots, slots);
      }
    }
    return host_slots > 0 ? host_slots : 1;
  }

  if (const auto nodes = positive_integer(environment_value("NHOSTS"));
      nodes && *nodes == 1) {
    return positive_integer(environment_value("NSLOTS")).value_or(1);
  }
  return 1;
}

auto grid_engine_memory_limit_bytes() -> std::optional<uint64_t> {
  const std::string job_id = environment_value("JOB_ID");
  if (job_id.empty()) {
    return std::nullopt;
  }
  const auto output = run_scheduler_command({"qstat", "-r", "-j", job_id});
  if (!output) {
    return std::nullopt;
  }

  if (const auto per_process = parse_grid_engine_resource(*output, "h_rss")) {
    return per_process;
  }
  const auto per_slot = parse_grid_engine_resource(*output, "h_vmem");
  return per_slot ? std::optional<uint64_t>(saturating_multiply(
                        *per_slot, grid_engine_slots_on_node()))
                  : std::nullopt;
}

auto htcondor_memory_limit_bytes() -> std::optional<uint64_t> {
  const std::string job_ad = environment_value("_CONDOR_JOB_AD");
  auto job_memory = classad_memory_attribute(job_ad, "ActivationRequestMemory");
  if (!job_memory) {
    job_memory = classad_memory_attribute(job_ad, "RequestMemory");
  }
  const auto slot_memory = classad_memory_attribute(
      environment_value("_CONDOR_MACHINE_AD"), "Memory");
  if (job_memory && slot_memory) {
    return std::min(*job_memory, *slot_memory);
  }
  return job_memory ? job_memory : slot_memory;
}

auto scheduler_memory_limit_bytes() -> std::optional<uint64_t> {
  switch (active_scheduler()) {
  case scheduler_type::lsf:
    return lsf_memory_limit_bytes();
  case scheduler_type::slurm:
    return slurm_memory_limit_bytes();
  case scheduler_type::pbs:
    return pbs_memory_limit_bytes();
  case scheduler_type::grid_engine:
    return grid_engine_memory_limit_bytes();
  case scheduler_type::htcondor:
    return htcondor_memory_limit_bytes();
  case scheduler_type::unknown:
    return std::nullopt;
  }
  return std::nullopt;
}

auto process_parent_pid(const uint64_t pid) -> std::optional<uint64_t> {
  std::ifstream input("/proc/" + std::to_string(pid) + "/stat");
  std::string line;
  if (!std::getline(input, line)) {
    return std::nullopt;
  }
  const size_t command_end = line.rfind(')');
  if (command_end == std::string::npos) {
    return std::nullopt;
  }
  std::istringstream fields(line.substr(command_end + 1));
  char state = '\0';
  uint64_t parent_pid = 0;
  if (!(fields >> state >> parent_pid)) {
    return std::nullopt;
  }
  return parent_pid;
}

auto process_resident_memory_bytes(const uint64_t pid, const uint64_t page_size)
    -> std::optional<uint64_t> {
  std::ifstream input("/proc/" + std::to_string(pid) + "/statm");
  uint64_t total_pages = 0;
  uint64_t resident_pages = 0;
  if (page_size == 0 || !(input >> total_pages >> resident_pages)) {
    return std::nullopt;
  }
  return saturating_multiply(resident_pages, page_size);
}

auto process_tree_resident_memory_bytes() -> std::optional<uint64_t> {
  std::unordered_map<uint64_t, std::vector<uint64_t>> children_by_parent;
  std::error_code iteration_error;
  for (std::filesystem::directory_iterator iterator("/proc", iteration_error),
       end;
       !iteration_error && iterator != end;
       iterator.increment(iteration_error)) {
    const auto pid = parse_uint64(iterator->path().filename().string());
    if (!pid) {
      continue;
    }
    if (const auto parent = process_parent_pid(*pid)) {
      children_by_parent[*parent].push_back(*pid);
    }
  }
  if (iteration_error) {
    return std::nullopt;
  }

  const long page_size = sysconf(_SC_PAGESIZE);
  if (page_size <= 0) {
    return std::nullopt;
  }
  const uint64_t own_pid = static_cast<uint64_t>(getpid());
  std::vector<uint64_t> pending{own_pid};
  std::unordered_set<uint64_t> visited;
  uint64_t total_rss = 0;
  while (!pending.empty()) {
    const uint64_t pid = pending.back();
    pending.pop_back();
    if (!visited.insert(pid).second) {
      continue;
    }
    const auto resident =
        process_resident_memory_bytes(pid, static_cast<uint64_t>(page_size));
    if (!resident) {
      return std::nullopt;
    }
    total_rss = saturating_add(total_rss, *resident);
    if (const auto children = children_by_parent.find(pid);
        children != children_by_parent.end()) {
      pending.insert(pending.end(), children->second.begin(),
                     children->second.end());
    }
  }
  return total_rss;
}
#endif

void validate_archive_entry_name(const std::string &entry_name) {
  if (entry_name.empty()) {
    throw std::runtime_error("Archive contains an entry with an empty path.");
  }

  const std::filesystem::path entry_path(entry_name);
  if (entry_path.is_absolute() || entry_path.has_root_name() ||
      entry_path.has_root_directory()) {
    throw std::runtime_error("Archive entry path must be relative: " +
                             entry_path.generic_string());
  }

  for (const auto &part : entry_path) {
    if (part == "..") {
      throw std::runtime_error("Archive entry path escapes root: " +
                               entry_path.generic_string());
    }
  }
}

auto create_tar_archive_from_sources_impl(
    const std::vector<tar_archive_source> &sources, const bool to_memory,
    const std::string *archive_path) -> std::string {
  uint64_t archived_file_count = 0;
  uint64_t archived_total_bytes = 0;
  std::string archive_bytes;

  auto const write_all = [&](tar::Writer &writer) -> void {
    for (const tar_archive_source &source : sources) {
      validate_archive_entry_name(source.archive_path);
      if (source.from_memory) {
        writer.add_file_bytes(source.archive_path, source.contents);
        archived_file_count++;
        archived_total_bytes += static_cast<uint64_t>(source.contents.size());
        continue;
      }
      writer.add_file_path(source.archive_path, source.disk_path);
      archived_file_count++;
      std::error_code file_ec;
      const uint64_t file_size =
          std::filesystem::file_size(source.disk_path, file_ec);
      if (file_ec) {
        throw std::runtime_error("Failed to stat archive input '" +
                                 source.disk_path + "': " + file_ec.message());
      }
      archived_total_bytes += file_size;
    }
    writer.finish();
  };

  if (to_memory) {
    for (const tar_archive_source &source : sources) {
      if (source.from_memory) {
        archived_total_bytes += static_cast<uint64_t>(source.contents.size());
        continue;
      }
      std::error_code file_ec;
      const uint64_t file_size =
          std::filesystem::file_size(source.disk_path, file_ec);
      if (file_ec) {
        throw std::runtime_error("Failed to stat archive input '" +
                                 source.disk_path + "': " + file_ec.message());
      }
      archived_total_bytes += file_size;
    }
    archive_bytes.reserve(static_cast<size_t>(archived_total_bytes));
    archived_total_bytes = 0;
    tar::Writer writer(&archive_bytes);
    write_all(writer);
  } else {
    // Write beside the target and rename on success, so a failure part way
    // through never truncates an existing archive or leaves a partial one at
    // the final path.
    const std::string partial_path = *archive_path + ".spring2-partial";
    try {
      {
        tar::Writer writer{tar::FromFile{partial_path}};
        write_all(writer);
      }
      std::error_code rename_error;
      std::filesystem::rename(partial_path, *archive_path, rename_error);
      if (rename_error) {
        throw std::runtime_error(
            "Failed to move finished archive into place '" + *archive_path +
            "': " + rename_error.message());
      }
    } catch (...) {
      std::error_code ignored;
      std::filesystem::remove(partial_path, ignored);
      throw;
    }
  }

  SPRING_LOG_DEBUG(
      std::string(to_memory ? "create_tar_archive_from_sources_bytes"
                            : "create_tar_archive_from_sources") +
      " complete: files=" + std::to_string(archived_file_count) +
      ", total_input_bytes=" + std::to_string(archived_total_bytes));

  if (!to_memory) {
    return {};
  }
  return archive_bytes;
}

auto path_is_within_directory(const std::filesystem::path &root,
                              const std::filesystem::path &candidate) -> bool {
  auto root_it = root.begin();
  auto candidate_it = candidate.begin();
  while (root_it != root.end() && candidate_it != candidate.end()) {
    if (*root_it != *candidate_it) {
      return false;
    }
    ++root_it;
    ++candidate_it;
  }
  return root_it == root.end();
}

auto validated_archive_entry_destination(
    const std::filesystem::path &target_root, const char *entry_name)
    -> std::filesystem::path {
  if (entry_name == nullptr || std::string_view(entry_name).empty()) {
    throw std::runtime_error("Archive contains an entry with an empty path.");
  }

  const std::filesystem::path entry_path(entry_name);
  if (entry_path.is_absolute() || entry_path.has_root_name() ||
      entry_path.has_root_directory()) {
    throw std::runtime_error("Archive contains an absolute extraction path: " +
                             entry_path.generic_string());
  }

  const std::filesystem::path destination =
      (target_root / entry_path).lexically_normal();
  if (!path_is_within_directory(target_root, destination)) {
    throw std::runtime_error(
        "Archive entry escapes the extraction directory: " +
        entry_path.generic_string());
  }

  return destination;
}

auto normalize_archive_entry_name(std::string entry_name) -> std::string {
  while (entry_name.starts_with("./")) {
    entry_name.erase(0, 2);
  }
  return entry_name;
}

constexpr unsigned char kGzipId2 = 0x8B;
constexpr unsigned char kZstdMagic1 = 0xB5;
constexpr unsigned char kZstdMagic2 = 0x2F;
constexpr unsigned char kZstdMagic3 = 0xFD;
constexpr unsigned char kXzMagic0 = 0xFD;
constexpr unsigned char kXzMagic1 = 0x37;
constexpr unsigned char kXzMagic2 = 0x7A;
constexpr unsigned char kXzMagic3 = 0x58;
constexpr unsigned char kXzMagic4 = 0x5A;
constexpr std::size_t kGzipMagicBytes = 2;
constexpr std::size_t kZstdMagicBytes = 4;
constexpr std::size_t kXzMagicBytes = 6;

void reject_compressed_outer_tar(std::string_view probe) {
  if (probe.size() >= kGzipMagicBytes &&
      static_cast<unsigned char>(spring::at(probe, 0)) == 0x1F &&
      static_cast<unsigned char>(spring::at(probe, 1)) == kGzipId2) {
    throw std::runtime_error(
        "Gzip-wrapped tar archives are not supported; expected plain ustar.");
  }
  if (probe.size() >= kZstdMagicBytes &&
      static_cast<unsigned char>(spring::at(probe, 0)) == 0x28 &&
      static_cast<unsigned char>(spring::at(probe, 1)) == kZstdMagic1 &&
      static_cast<unsigned char>(spring::at(probe, 2)) == kZstdMagic2 &&
      static_cast<unsigned char>(spring::at(probe, 3)) == kZstdMagic3) {
    throw std::runtime_error(
        "Zstd-wrapped tar archives are not supported; expected plain ustar.");
  }
  // xz: FD 37 7A 58 5A 00
  if (probe.size() >= kXzMagicBytes &&
      static_cast<unsigned char>(spring::at(probe, 0)) == kXzMagic0 &&
      static_cast<unsigned char>(spring::at(probe, 1)) == kXzMagic1 &&
      static_cast<unsigned char>(spring::at(probe, 2)) == kXzMagic2 &&
      static_cast<unsigned char>(spring::at(probe, 3)) == kXzMagic3 &&
      static_cast<unsigned char>(spring::at(probe, 4)) == kXzMagic4 &&
      static_cast<unsigned char>(spring::at(probe, 5)) == 0x00) {
    throw std::runtime_error(
        "XZ-wrapped tar archives are not supported; expected plain ustar.");
  }
}

auto read_files_from_tar_reader(
    tar::Reader &reader, const std::vector<std::string> *target_filenames)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> results;
  std::unordered_set<std::string> targets;
  const bool read_all = target_filenames == nullptr;

  if (!read_all) {
    targets.insert(target_filenames->begin(), target_filenames->end());
    results.reserve(targets.size());
  }

  tar::Entry entry;
  while (reader.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    if (entry_name.empty() || entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }
    validate_archive_entry_name(entry_name);
    if (!read_all && !targets.contains(entry_name)) {
      reader.skip_payload();
      continue;
    }
    results.emplace(entry_name, reader.read_payload());
    if (!read_all && results.size() == targets.size()) {
      break;
    }
  }
  return results;
}

} // namespace

auto detect_cgroup_available_memory_bytes(
    const std::filesystem::path &proc_root) noexcept
    -> std::optional<uint64_t> {
  return read_cgroup_available_memory_bytes(proc_root);
}

auto detect_cgroup_current_memory_bytes(
    const std::filesystem::path &proc_root) noexcept
    -> std::optional<uint64_t> {
  return read_cgroup_current_memory_bytes(proc_root);
}

auto detect_memory_report() noexcept -> memory_detection_report {
  memory_detection_report report;
  uint64_t available_memory_bytes = 0;
#ifdef _WIN32
  MEMORYSTATUSEX memory_status{};
  memory_status.dwLength = sizeof(memory_status);
  if (GlobalMemoryStatusEx(&memory_status) != 0) {
    available_memory_bytes = static_cast<uint64_t>(memory_status.ullAvailPhys);
  }
#elif defined(__linux__)
  std::ifstream meminfo("/proc/meminfo");
  if (meminfo.is_open()) {
    std::string label;
    uint64_t value_kib = 0;
    std::string unit;
    while (meminfo >> label >> value_kib >> unit) {
      if (label == "MemAvailable:") {
        available_memory_bytes = value_kib * kBytesPerKibibyte;
        break;
      }
    }
  }

  if (available_memory_bytes == 0) {
    // Glibc exposes this structure through the public sys/sysinfo.h header.
    // NOLINTNEXTLINE(misc-include-cleaner)
    struct sysinfo info{};
    if (sysinfo(&info) == 0) {
      available_memory_bytes = static_cast<uint64_t>(info.freeram) *
                               static_cast<uint64_t>(info.mem_unit);
    }
  }
#elif defined(__APPLE__)
  // These Mach types and functions are exported by the public umbrella header.
  // NOLINTBEGIN(misc-include-cleaner)
  const mach_port_t host_port = mach_host_self();
  vm_size_t page_size = 0;
  if (host_page_size(host_port, &page_size) != KERN_SUCCESS) {
    available_memory_bytes = 0;
  } else {
    vm_statistics64_data_t vm_stats{};
    mach_msg_type_number_t host_size = HOST_VM_INFO64_COUNT;
    // The Mach API receives this structure through its integer-array ABI.
    // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
    if (host_statistics64(host_port, HOST_VM_INFO64,
                          reinterpret_cast<host_info64_t>(&vm_stats),
                          &host_size) == KERN_SUCCESS) {
      const uint64_t available_pages =
          static_cast<uint64_t>(vm_stats.free_count) +
          static_cast<uint64_t>(vm_stats.inactive_count);
      available_memory_bytes =
          available_pages * static_cast<uint64_t>(page_size);
    }
    // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  }
  // NOLINTEND(misc-include-cleaner)
#else
  const long available_pages = sysconf(_SC_AVPHYS_PAGES);
  const long page_size = sysconf(_SC_PAGESIZE);
  if (available_pages > 0 && page_size > 0) {
    available_memory_bytes = static_cast<uint64_t>(available_pages) *
                             static_cast<uint64_t>(page_size);
  }
#endif

  report.sources.push_back({.name = "host available memory",
                            .scope = "host",
                            .confidence = "estimate",
                            .available_bytes = available_memory_bytes,
                            .limit_bytes = std::nullopt});
  if (available_memory_bytes == 0) {
    report.warnings.emplace_back("Host available memory is unknown or zero.");
  }
#ifdef _WIN32
  BOOL in_job = FALSE;
  if (IsProcessInJob(GetCurrentProcess(), nullptr, &in_job) == 0) {
    report.warnings.emplace_back(
        "Unable to determine Windows Job Object membership.");
  } else if (in_job != FALSE) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    if (QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation,
                                  &limits, sizeof(limits), nullptr) == 0) {
      report.warnings.emplace_back(
          "Unable to query Windows Job Object memory limits.");
    } else {
      const auto add_job_limit = [&](const char *name, const char *scope,
                                     const uint64_t limit,
                                     const uint64_t peak) {
        const uint64_t remaining = peak < limit ? limit - peak : 0;
        report.sources.push_back(
            {.name = name,
             .scope = scope,
             .confidence = "conservative peak-based estimate",
             .available_bytes = remaining,
             .limit_bytes = limit,
             .enforced = true});
        available_memory_bytes = std::min(available_memory_bytes, remaining);
      };
      const DWORD flags = limits.BasicLimitInformation.LimitFlags;
      if ((flags & JOB_OBJECT_LIMIT_PROCESS_MEMORY) != 0) {
        add_job_limit("Windows Job Object process commit limit", "process",
                      limits.ProcessMemoryLimit, limits.PeakProcessMemoryUsed);
      }
      if ((flags & JOB_OBJECT_LIMIT_JOB_MEMORY) != 0) {
        add_job_limit("Windows Job Object commit limit", "immediate job",
                      limits.JobMemoryLimit, limits.PeakJobMemoryUsed);
      }
      report.warnings.emplace_back(
          "Windows Job Object accounting uses peak usage and cannot inspect "
          "limits of inaccessible ancestor jobs.");
    }
  }
#endif
#ifdef __linux__
  std::optional<uint64_t> cgroup_limit;
  const auto cgroup_available =
      read_cgroup_available_memory_bytes("/proc", &cgroup_limit);
  if (cgroup_available) {
    report.sources.push_back({.name = "cgroup memory limit",
                              .scope = "cgroup hierarchy",
                              .confidence = "enforced limit",
                              .available_bytes = *cgroup_available,
                              .limit_bytes = cgroup_limit,
                              .enforced = true});
    available_memory_bytes =
        std::min(available_memory_bytes, *cgroup_available);
  }
  struct rlimit address_limit{};
  if (getrlimit(RLIMIT_AS, &address_limit) == 0 &&
      address_limit.rlim_cur != RLIM_INFINITY) {
    std::ifstream statm("/proc/self/statm");
    uint64_t pages = 0;
    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size > 0 && (statm >> pages)) {
      const uint64_t used = saturating_multiply(pages, page_size);
      const uint64_t limit = static_cast<uint64_t>(address_limit.rlim_cur);
      const uint64_t remaining = used < limit ? limit - used : 0;
      report.sources.push_back({.name = "RLIMIT_AS",
                                .scope = "process virtual address space",
                                .confidence = "enforced limit",
                                .available_bytes = remaining,
                                .limit_bytes = limit,
                                .enforced = true});
      available_memory_bytes = std::min(available_memory_bytes, remaining);
    } else {
      report.warnings.emplace_back(
          "Unable to assess current virtual address space against RLIMIT_AS.");
    }
  }
  if (const auto scheduler_limit = scheduler_memory_limit_bytes()) {
    constexpr uint64_t scheduler_reserve_divisor = 10;
    const uint64_t scheduler_budget =
        *scheduler_limit - *scheduler_limit / scheduler_reserve_divisor;
    const auto process_tree_rss = process_tree_resident_memory_bytes();
    const auto cgroup_usage = read_cgroup_current_memory_bytes("/proc");
    const uint64_t observed_usage =
        std::max(process_tree_rss.value_or(0), cgroup_usage.value_or(0));
    const uint64_t scheduler_available =
        (process_tree_rss || cgroup_usage) && scheduler_budget > observed_usage
            ? scheduler_budget - observed_usage
            : 0;
    if (!process_tree_rss && !cgroup_usage) {
      report.warnings.emplace_back(
          "Unable to assess scheduler process-tree "
          "RSS or cgroup usage; using zero scheduler headroom.");
    }
    const scheduler_type scheduler = active_scheduler();
    const char *scope = "job";
    switch (scheduler) {
    case scheduler_type::slurm:
      scope = "Slurm node";
      break;
    case scheduler_type::lsf:
      scope = "LSF job or process";
      break;
    case scheduler_type::pbs:
      scope = "PBS single-node job";
      break;
    case scheduler_type::grid_engine:
      scope = "Grid Engine process or local slots";
      break;
    case scheduler_type::htcondor:
      scope = "HTCondor job or slot";
      break;
    case scheduler_type::unknown:
      break;
    }
    report.sources.push_back({.name = "scheduler allocation",
                              .scope = scope,
                              .confidence = "estimate",
                              .available_bytes = scheduler_available,
                              .limit_bytes = *scheduler_limit});
    report.warnings.emplace_back(
        "Scheduler memory uses the larger of process-tree RSS and local "
        "cgroup usage when available; other job processes may be missed and "
        "unrelated or shared memory may be counted.");
    available_memory_bytes =
        std::min(available_memory_bytes, scheduler_available);
  } else if (active_scheduler() != scheduler_type::unknown) {
    report.warnings.emplace_back("Scheduler memory allocation could not be "
                                 "detected; detected memory may "
                                 "exceed the job's allocation.");
  }
#endif
  report.available_bytes = available_memory_bytes;
  return report;
}

auto detect_available_memory_bytes() noexcept -> uint64_t {
  return detect_memory_report().available_bytes;
}

auto path_has_gzip_suffix(const std::string &path) -> bool {
  if (path.size() < 3) {
    return false;
  }
  const auto dot = static_cast<unsigned char>(path.at(path.size() - 3));
  const auto gzip_g = static_cast<unsigned char>(path.at(path.size() - 2));
  const auto gzip_z = static_cast<unsigned char>(path.at(path.size() - 1));
  return dot == '.' && std::tolower(gzip_g) == 'g' &&
         std::tolower(gzip_z) == 'z';
}

auto estimate_input_file_size_bytes(const std::string &input_path) -> uint64_t {
  std::error_code file_ec;
  const uint64_t disk_size = std::filesystem::file_size(input_path, file_ec);
  if (file_ec) {
    throw std::runtime_error("Failed to stat input file '" + input_path +
                             "': " + file_ec.message());
  }

  if (!path_has_gzip_suffix(input_path)) {
    return disk_size;
  }

  bool is_gzipped = false;
  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  bool is_bgzf = false;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;
  extract_gzip_detailed_info(input_path, is_gzipped, flg, mtime, xfl, os, name,
                             is_bgzf, bgzf_block_size, uncompressed_size,
                             compressed_size, member_count);

  if (is_gzipped) {
    return uncompressed_size;
  }

  return disk_size;
}

auto estimate_total_input_size_bytes(
    const std::vector<std::string> &input_paths) -> uint64_t {
  // Gzip inputs may need a full inflate pass each; run them side by side.
  std::vector<uint64_t> sizes(input_paths.size(), 0);
  parallel_for(
      0, static_cast<int64_t>(input_paths.size()),
      ScopedParallelThreadBudget::current(),
      [&](int64_t index) {
        const auto slot = static_cast<size_t>(index);
        sizes.at(slot) = estimate_input_file_size_bytes(input_paths.at(slot));
      },
      1);
  uint64_t total_size = 0;
  for (const uint64_t size : sizes) {
    if (size > std::numeric_limits<uint64_t>::max() - total_size) {
      return std::numeric_limits<uint64_t>::max();
    }
    total_size += size;
  }
  return total_size;
}

auto resolve_archive_entry_disk_path(const std::filesystem::path &root_dir,
                                     const std::string &entry_name)
    -> std::string {
  std::error_code create_ec;
  std::filesystem::create_directories(root_dir, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive work directory '" +
                             root_dir.generic_string() +
                             "': " + create_ec.message());
  }

  const std::filesystem::path canonical_root =
      std::filesystem::weakly_canonical(root_dir);
  return validated_archive_entry_destination(canonical_root, entry_name.c_str())
      .string();
}

void write_archive_member_file(const std::filesystem::path &root_dir,
                               const std::string &entry_name,
                               std::string_view contents) {
  const std::filesystem::path output_path =
      resolve_archive_entry_disk_path(root_dir, entry_name);
  std::error_code create_ec;
  std::filesystem::create_directories(output_path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive member directory for '" +
                             output_path.string() +
                             "': " + create_ec.message());
  }

  const auto binary_trunc = static_cast<std::ios_base::openmode>(
      static_cast<unsigned>(std::ios_base::binary) |
      static_cast<unsigned>(std::ios_base::trunc));
  std::ofstream output(output_path, binary_trunc);
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open archive work file '" +
                             output_path.string() + "'.");
  }

  if (!contents.empty()) {
    if (spring::test_hooks::failure_requested("compression-stage-write")) {
      const auto partial_size = contents.size() / 2;
      if (partial_size > 0) {
        const std::string partial_contents(contents.substr(0, partial_size));
        output.write(partial_contents.data(),
                     static_cast<std::streamsize>(partial_contents.size()));
        output.flush();
      }
      throw std::runtime_error("Injected compression workspace write failure.");
    }
    output.write(contents.data(),
                 static_cast<std::streamsize>(contents.size()));
    if (!output) {
      throw std::runtime_error("Failed to write archive work file '" +
                               output_path.string() + "'.");
    }
  }
}

void create_tar_archive_from_sources(
    const std::string &archive_path,
    const std::vector<tar_archive_source> &sources) {
  create_tar_archive_from_sources_impl(sources, false, &archive_path);
}

auto create_tar_archive_from_sources_bytes(
    const std::vector<tar_archive_source> &sources) -> std::string {
  return create_tar_archive_from_sources_impl(sources, true, nullptr);
}

void extract_tar_archive(const std::string &archive_path,
                         const std::string &target_dir) {
  SPRING_LOG_DEBUG("extract_tar_archive start: archive_path=" + archive_path +
                   ", target_dir=" + target_dir);

  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    std::array<char, 6> magic{};
    probe_in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    reject_compressed_outer_tar(std::string_view(
        magic.data(),
        static_cast<size_t>(std::max<std::streamsize>(0, probe_in.gcount()))));
  }

  std::filesystem::create_directories(target_dir);
  const std::filesystem::path target_root =
      std::filesystem::weakly_canonical(std::filesystem::path(target_dir));

  tar::Reader reader{tar::FromFile{archive_path}};
  tar::Entry entry;
  uint64_t extracted_entry_count = 0;
  uint64_t extracted_data_bytes = 0;

  while (reader.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    const std::filesystem::path dest_path =
        validated_archive_entry_destination(target_root, entry_name.c_str());

    if (entry.type == tar::EntryType::Directory) {
      std::filesystem::create_directories(dest_path);
      reader.skip_payload();
      extracted_entry_count++;
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }

    std::filesystem::create_directories(dest_path.parent_path());
    const std::string payload = reader.read_payload();
    const auto binary_trunc = static_cast<std::ios_base::openmode>(
        static_cast<unsigned>(std::ios_base::binary) |
        static_cast<unsigned>(std::ios_base::trunc));
    std::ofstream out(dest_path, binary_trunc);
    if (!out.is_open()) {
      throw std::runtime_error("Failed to open extraction target '" +
                               dest_path.string() + "'.");
    }
    if (!payload.empty()) {
      out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
      if (!out) {
        throw std::runtime_error("Failed writing extraction target '" +
                                 dest_path.string() + "'.");
      }
    }
    extracted_entry_count++;
    extracted_data_bytes += static_cast<uint64_t>(payload.size());
  }

  SPRING_LOG_DEBUG("extract_tar_archive complete: entries=" +
                   std::to_string(extracted_entry_count) +
                   ", extracted_bytes=" + std::to_string(extracted_data_bytes));
}

auto read_files_from_tar_bytes(const std::string &archive_contents,
                               const std::vector<std::string> &target_filenames)
    -> std::unordered_map<std::string, std::string> {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, &target_filenames);
}

auto read_files_from_tar_memory(
    const std::string &archive_path,
    const std::vector<std::string> &target_filenames)
    -> std::unordered_map<std::string, std::string> {
  std::ifstream const archive_input(archive_path, std::ios::binary);
  if (!archive_input.is_open()) {
    throw std::runtime_error("Failed to open archive: " + archive_path);
  }

  std::ostringstream contents;
  contents << archive_input.rdbuf();
  if (!archive_input.good() && !archive_input.eof()) {
    throw std::runtime_error("Failed to read archive: " + archive_path);
  }

  return read_files_from_tar_bytes(contents.str(), target_filenames);
}

auto read_all_files_from_tar_bytes(const std::string &archive_contents)
    -> std::unordered_map<std::string, std::string> {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, nullptr);
}

auto read_all_files_from_tar_memory(const std::string &archive_path)
    -> std::unordered_map<std::string, std::string> {
  std::ifstream const archive_input(archive_path, std::ios::binary);
  if (!archive_input.is_open()) {
    throw std::runtime_error("Failed to open archive: " + archive_path);
  }

  std::ostringstream contents;
  contents << archive_input.rdbuf();
  if (!archive_input.good() && !archive_input.eof()) {
    throw std::runtime_error("Failed to read archive: " + archive_path);
  }

  return read_all_files_from_tar_bytes(contents.str());
}

auto read_files_from_nested_tars(
    const std::string &archive_path,
    const std::vector<std::string> &outer_direct_targets,
    const std::unordered_map<std::string, std::vector<std::string>>
        &nested_targets) -> std::unordered_map<std::string, std::string> {
  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    std::array<char, 6> magic{};
    probe_in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    reject_compressed_outer_tar(std::string_view(
        magic.data(),
        static_cast<size_t>(std::max<std::streamsize>(0, probe_in.gcount()))));
  }

  std::unordered_map<std::string, std::string> results;
  const std::unordered_set<std::string> direct_set(outer_direct_targets.begin(),
                                                   outer_direct_targets.end());
  const size_t total_needed = direct_set.size() + nested_targets.size();

  tar::Reader outer{tar::FromFile{archive_path}};
  tar::Entry entry;
  size_t found = 0;

  while (outer.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    if (entry_name.empty() || entry.type == tar::EntryType::Directory) {
      outer.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }
    validate_archive_entry_name(entry_name);

    if (direct_set.contains(entry_name)) {
      results.emplace(entry_name, outer.read_payload());
      if (++found == total_needed) {
        break;
      }
      continue;
    }

    auto const nested_it = nested_targets.find(entry_name);
    if (nested_it == nested_targets.end()) {
      outer.skip_payload();
      continue;
    }

    // Stream the outer entry into an inner tar reader without buffering the
    // whole member. Outer padding is consumed by finish_payload inside chunks.
    tar::Reader nested_reader([&](char *dst, size_t byte_count) -> size_t {
      return outer.read_payload_chunk(dst, byte_count);
    });
    auto inner_results =
        read_files_from_tar_reader(nested_reader, &nested_it->second);
    for (auto &[inner_name, inner_content] : inner_results) {
      std::string result_key = entry_name;
      result_key.push_back('/');
      result_key.append(inner_name);
      results.emplace(std::move(result_key), std::move(inner_content));
    }
    // Inner reader may stop before outer entry EOF; drain remainder + padding.
    outer.skip_payload();

    if (++found == total_needed) {
      break;
    }
  }

  return results;
}

} // namespace spring
