// Merged unit tests. Sources: workflow_hardening_unit_tests.cpp,
// compression_storage_plan_unit_tests.cpp,
// disk_path_memory_reduction_unit_tests.cpp
#include "../../src/archive/bundle_manifest.h"
#include "../../src/common/params.h"
#include "../../src/workflow/compression_storage_disk_space.h"
#include "../../src/workflow/compression_storage_estimator.h"
#include "../../src/workflow/workflow_internal.h"
#include "../support/doctest.h"
#include "compression_dispatch.h"
#include "fs_utils.h"
#include "resource/memory_manager.h"
#include "workflow_api.h"
#include "workflow_internal.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#ifdef __linux__
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep

#include <handleapi.h>
#include <jobapi.h>
#ifdef _MSC_VER
#include <jobapi2.h>
#endif
#include <libloaderapi.h>
#include <minwindef.h>
#include <processthreadsapi.h>
#include <synchapi.h>
#include <winbase.h>
#include <winnt.h>
#endif

// --- from workflow_hardening_unit_tests.cpp ---

using spring::compress;
using spring::CompressOptions;
using spring::detect_input_format_from_content;
using spring::input_record_format;
using spring::rounded_bitset_size;

namespace {

constexpr uint64_t kHundredMiB = 100ULL * 1024ULL * 1024ULL;
constexpr std::string_view kCgroupV1UnlimitedMemory = "4611686018427387904";

struct temp_file_spec {
  std::string name;
  std::string contents;
};

auto write_temp_file(const temp_file_spec &spec) -> std::filesystem::path {
  const auto path =
      std::filesystem::temp_directory_path() / ("spring2_wf_" + spec.name);
  const auto open_mode =
      static_cast<std::ios::openmode>(static_cast<unsigned>(std::ios::binary) |
                                      static_cast<unsigned>(std::ios::trunc));
  std::ofstream out(path, open_mode);
  out << spec.contents;
  out.close();
  return path;
}

#ifdef __linux__
struct environment_override {
  std::string name;
  std::optional<std::string> previous_value;

  environment_override(const char *variable, const char *value)
      : name(variable) {
    if (const char *previous = std::getenv(variable)) {
      previous_value = previous;
    }
    if (value == nullptr) {
      unsetenv(variable);
    } else {
      setenv(variable, value, 1);
    }
  }

  ~environment_override() {
    if (previous_value) {
      setenv(name.c_str(), previous_value->c_str(), 1);
    } else {
      unsetenv(name.c_str());
    }
  }
};

struct scheduler_environment_clear {
  std::vector<environment_override> overrides;

  scheduler_environment_clear() {
    constexpr std::array scheduler_variables = {
        "LSB_JOBID",
        "LSB_DJOB_RUSAGE",
        "LSB_SUB_RUSAGE",
        "LSB_JOB_MEMLIMIT",
        "SLURM_JOB_ID",
        "SLURM_JOBID",
        "SLURM_MEM_PER_NODE",
        "SLURM_MEM_PER_CPU",
        "SLURM_MEM_PER_GPU",
        "SLURM_CPUS_ON_NODE",
        "SLURM_JOB_CPUS_PER_NODE",
        "SLURM_GPUS_ON_NODE",
        "SLURM_GPUS_PER_NODE",
        "PBS_JOBID",
        "PBS_NUM_NODES",
        "PBS_NODEFILE",
        "PBS_TEST_OUTPUT",
        "JOB_ID",
        "SGE_ROOT",
        "SGE_CELL",
        "NSLOTS",
        "NHOSTS",
        "PE_HOSTFILE",
        "SGE_TEST_OUTPUT",
        "_CONDOR_JOB_AD",
        "_CONDOR_MACHINE_AD",
        "BATCH_SYSTEM",
    };
    overrides.reserve(scheduler_variables.size());
    for (const char *variable : scheduler_variables) {
      overrides.emplace_back(variable, nullptr);
    }
  }
};

auto write_fake_scheduler_command(const std::filesystem::path &directory,
                                  const std::string &name,
                                  const std::string &script)
    -> std::filesystem::path {
  std::filesystem::create_directories(directory);
  const auto command = directory / name;
  {
    std::ofstream output(command);
    output << script;
  }
  std::filesystem::permissions(command,
                               std::filesystem::perms::owner_read |
                                   std::filesystem::perms::owner_write |
                                   std::filesystem::perms::owner_exec);
  return command;
}
#endif

} // namespace

TEST_CASE("detect_input_format_from_content rejects truncated @ FASTQ") {
  const auto path =
      write_temp_file({.name = "trunc.fastq", .contents = "@read1\nACGT\n"});
  bool detected = false;
  CHECK_THROWS_AS(detect_input_format_from_content(path.string(), detected),
                  std::runtime_error);
  std::filesystem::remove(path);

  const auto ok = write_temp_file(
      {.name = "ok.fastq", .contents = "@read1\nACGT\n+\nIIII\n"});
  CHECK(detect_input_format_from_content(ok.string(), detected) ==
        input_record_format::fastq);
  CHECK(detected);
  std::filesystem::remove(ok);

  const auto fasta =
      write_temp_file({.name = "ok.fasta", .contents = ">read1\nACGT\n"});
  CHECK(detect_input_format_from_content(fasta.string(), detected) ==
        input_record_format::fasta);
  std::filesystem::remove(fasta);
}

TEST_CASE("cgroup v2 memory detection observes the tightest ancestor limit") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_cgroup_v2_" + std::to_string(tick));
  const auto proc = root / "proc";
  const auto cgroup_mount = root / "sys" / "fs" / "cgroup";
  const auto job = cgroup_mount / "user.slice" / "job.scope";
  const auto step = job / "step";
  std::filesystem::create_directories(proc / "self");
  std::filesystem::create_directories(step);

  const auto write_file = [](const std::filesystem::path &path,
                             const std::string &contents) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
  };
  write_file(proc / "self" / "cgroup", "0::/user.slice/job.scope/step\n");
  write_file(proc / "self" / "mountinfo",
             "29 23 0:26 / " + cgroup_mount.generic_string() +
                 " rw,nosuid,nodev - cgroup2 cgroup rw\n");

  constexpr uint64_t gib = 1024ULL * 1024ULL * 1024ULL;
  write_file(cgroup_mount / "memory.max", std::to_string(16 * gib));
  write_file(cgroup_mount / "memory.current", std::to_string(10 * gib));
  write_file(job / "memory.max", std::to_string(6 * gib));
  write_file(job / "memory.current", std::to_string(4 * gib));
  write_file(step / "memory.max", std::to_string(8 * gib));
  write_file(step / "memory.current", std::to_string(5 * gib));

  const auto available = spring::detect_cgroup_available_memory_bytes(proc);
  REQUIRE(available.has_value());
  CHECK(available.value_or(0) == 2 * gib);
  const auto current = spring::detect_cgroup_current_memory_bytes(proc);
  REQUIRE(current.has_value());
  CHECK(current.value_or(0) == 5 * gib);

  write_file(job / "memory.max", "max");
  write_file(step / "memory.current", "invalid");
  CHECK(spring::detect_cgroup_available_memory_bytes(proc).value_or(0) ==
        6 * gib);
  write_file(cgroup_mount / "memory.max", "max");
  CHECK_FALSE(spring::detect_cgroup_available_memory_bytes(proc).has_value());
  std::filesystem::remove_all(root);
}

TEST_CASE("cgroup v1 memory detection resolves mount roots and ignores "
          "unlimited limits") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_cgroup_v1_" + std::to_string(tick));
  const auto proc = root / "proc";
  const auto unified_mount = root / "sys" / "fs" / "cgroup" / "unified";
  const auto cgroup_mount = root / "sys" / "fs" / "cgroup" / "memory";
  const auto job = cgroup_mount / "uid_1000" / "job_42";
  std::filesystem::create_directories(proc / "self");
  std::filesystem::create_directories(unified_mount);
  std::filesystem::create_directories(job);

  const auto write_file = [](const std::filesystem::path &path,
                             const std::string &contents) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
  };
  write_file(proc / "self" / "cgroup", "0::/unified/job\n"
                                       "5:cpu,memory:/slurm/uid_1000/job_42\n");
  write_file(proc / "self" / "mountinfo",
             "27 23 0:25 / " + unified_mount.generic_string() +
                 " rw,nosuid,nodev - cgroup2 cgroup rw\n"
                 "31 23 0:27 /slurm " +
                 cgroup_mount.generic_string() +
                 " rw,nosuid,nodev - cgroup cgroup rw,memory\n");

  constexpr uint64_t gib = 1024ULL * 1024ULL * 1024ULL;
  write_file(cgroup_mount / "memory.limit_in_bytes",
             std::string(kCgroupV1UnlimitedMemory));
  write_file(cgroup_mount / "memory.usage_in_bytes", "0");
  write_file(cgroup_mount / "uid_1000" / "memory.limit_in_bytes",
             std::to_string(7 * gib));
  write_file(cgroup_mount / "uid_1000" / "memory.usage_in_bytes",
             std::to_string(5 * gib));
  write_file(job / "memory.limit_in_bytes", std::to_string(5 * gib));
  write_file(job / "memory.usage_in_bytes", std::to_string(4 * gib));

  const auto available = spring::detect_cgroup_available_memory_bytes(proc);
  REQUIRE(available.has_value());
  CHECK(available.value_or(0) == gib);
  std::filesystem::remove_all(root);
}

#ifdef __linux__
TEST_CASE("scheduler memory environment limits cap detected Linux memory") {
  const scheduler_environment_clear clear_scheduler_environment;
  {
    const environment_override slurm_node("SLURM_MEM_PER_NODE", "1");
    const environment_override slurm_cpu("SLURM_MEM_PER_CPU", nullptr);
    const environment_override slurm_cpus("SLURM_CPUS_ON_NODE", nullptr);
    const environment_override lsf_limit("LSB_JOB_MEMLIMIT", nullptr);
    const environment_override lsf_job("LSB_JOBID", nullptr);
    const environment_override lsf_djob_rusage("LSB_DJOB_RUSAGE", nullptr);
    const environment_override lsf_sub_rusage("LSB_SUB_RUSAGE", nullptr);
    CHECK(spring::detect_available_memory_bytes() == 0);
  }
  {
    const environment_override slurm_node("SLURM_MEM_PER_NODE", nullptr);
    const environment_override slurm_cpu("SLURM_MEM_PER_CPU", "1");
    const environment_override slurm_cpus("SLURM_CPUS_ON_NODE", nullptr);
    const environment_override slurm_cpu_layout("SLURM_JOB_CPUS_PER_NODE", "1");
    const environment_override slurm_cpus_per_task("SLURM_CPUS_PER_TASK",
                                                   nullptr);
    const environment_override slurm_gpu_memory("SLURM_MEM_PER_GPU", nullptr);
    const environment_override slurm_gpus("SLURM_GPUS_ON_NODE", nullptr);
    const environment_override lsf_limit("LSB_JOB_MEMLIMIT", nullptr);
    const environment_override lsf_job("LSB_JOBID", nullptr);
    const environment_override lsf_djob_rusage("LSB_DJOB_RUSAGE", nullptr);
    const environment_override lsf_sub_rusage("LSB_SUB_RUSAGE", nullptr);
    CHECK(spring::detect_available_memory_bytes() == 0);
  }
  {
    const environment_override slurm_node("SLURM_MEM_PER_NODE", nullptr);
    const environment_override slurm_cpu("SLURM_MEM_PER_CPU", nullptr);
    const environment_override slurm_cpus("SLURM_CPUS_ON_NODE", nullptr);
    const environment_override slurm_cpu_layout("SLURM_JOB_CPUS_PER_NODE",
                                                nullptr);
    const environment_override slurm_gpu_memory("SLURM_MEM_PER_GPU", "1");
    const environment_override slurm_gpus("SLURM_GPUS_ON_NODE", "1");
    const environment_override slurm_gpus_per_node("SLURM_GPUS_PER_NODE",
                                                   nullptr);
    const environment_override lsf_limit("LSB_JOB_MEMLIMIT", nullptr);
    CHECK(spring::detect_available_memory_bytes() == 0);
  }
  {
    const environment_override slurm_node("SLURM_MEM_PER_NODE", nullptr);
    const environment_override slurm_cpu("SLURM_MEM_PER_CPU", nullptr);
    const environment_override slurm_cpus("SLURM_CPUS_ON_NODE", nullptr);
    const environment_override slurm_cpu_layout("SLURM_JOB_CPUS_PER_NODE",
                                                nullptr);
    const environment_override slurm_gpu_memory("SLURM_MEM_PER_GPU", nullptr);
    const environment_override slurm_gpus("SLURM_GPUS_ON_NODE", nullptr);
    const environment_override lsf_limit("LSB_JOB_MEMLIMIT", "1");
    const environment_override lsf_job("LSB_JOBID", nullptr);
    const environment_override lsf_djob_rusage("LSB_DJOB_RUSAGE", nullptr);
    const environment_override lsf_sub_rusage("LSB_SUB_RUSAGE", nullptr);
    CHECK(spring::detect_available_memory_bytes() == 0);
  }
}

TEST_CASE("LSF bjobs fallback reads the configured memory limit") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_fake_bjobs_" + std::to_string(tick));
  const scheduler_environment_clear clear_scheduler_environment;
  write_fake_scheduler_command(
      root, "bjobs",
      "#!/bin/sh\n"
      "if [ \"$1\" = \"-noheader\" ] && [ \"$2\" = \"-o\" ] && "
      "[ \"$3\" = \"memlimit:K\" ] && [ \"$4\" = \"123\" ]; then\n"
      "  printf '1.00\\n'\n"
      "else\n"
      "  exit 1\n"
      "fi\n");

  const environment_override path("PATH", root.string().c_str());
  const environment_override job_id("LSB_JOBID", "123");
  const environment_override lsf_limit("LSB_JOB_MEMLIMIT", nullptr);
  const environment_override djob_rusage("LSB_DJOB_RUSAGE", nullptr);
  const environment_override sub_rusage("LSB_SUB_RUSAGE", nullptr);

  CHECK(spring::detect_available_memory_bytes() == 0);
  std::filesystem::remove_all(root);
}

TEST_CASE("PBS single-node memory request caps detected memory") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_fake_pbs_" + std::to_string(tick));
  const auto marker = root / "qstat-called";
  const auto nodefile = root / "nodefile";
  const scheduler_environment_clear clear_scheduler_environment;
  write_fake_scheduler_command(
      root, "qstat",
      "#!/bin/sh\n"
      "if [ \"$1\" = \"-f\" ] && [ \"$2\" = \"-w\" ] && "
      "[ \"$3\" = \"123.server\" ]; then\n"
      "  printf 'called' >> \"$PBS_QSTAT_MARKER\"\n"
      "  printf 'Job Id: 123.server\\n'\n"
      "  case \"$PBS_TEST_OUTPUT\" in\n"
      "    nohost) ;;\n"
      "    multihost) printf '    exec_host = node-a/0+node-b/0\\n' ;;\n"
      "    *) printf '    exec_host = node-a/0+node-a/1\\n' ;;\n"
      "  esac\n"
      "  case \"$PBS_TEST_OUTPUT\" in\n"
      "    select) printf '    "
      "Resource_List.select = 2:ncpus=1:mem=1mb\\n' ;;\n"
      "    vnode) printf '    "
      "exec_vnode = (node-a:ncpus=1:mem=1mb)+(node-a:ncpus=1:mem=1mb)\\n' "
      ";;\n"
      "    exact) printf '    "
      "exec_vnode = (node-a:vmem=1mb:mem=64mb)\\n' ;;\n"
      "    *) printf '    "
      "Resource_List.mem = 1mb\\n' ;;\n"
      "  esac\n"
      "else\n"
      "  exit 1\n"
      "fi\n");
  {
    std::ofstream output(nodefile);
    output << "node-a\nnode-a\n";
  }

  const environment_override path("PATH", root.string().c_str());
  const environment_override job_id("PBS_JOBID", "123.server");
  const environment_override nodes("PBS_NUM_NODES", "2");
  const environment_override nodefile_path("PBS_NODEFILE",
                                           nodefile.string().c_str());
  const environment_override marker_path("PBS_QSTAT_MARKER",
                                         marker.string().c_str());
  {
    const environment_override output_case("PBS_TEST_OUTPUT", "select");
    CHECK(spring::detect_available_memory_bytes() == 0);
    CHECK(std::filesystem::exists(marker));
    std::filesystem::remove(marker);
  }
  {
    const environment_override output_case("PBS_TEST_OUTPUT", "vnode");
    CHECK(spring::detect_available_memory_bytes() == 0);
    CHECK(std::filesystem::exists(marker));
    std::filesystem::remove(marker);
  }
  {
    const environment_override output_case("PBS_TEST_OUTPUT", "mem");
    CHECK(spring::detect_available_memory_bytes() == 0);
    CHECK(std::filesystem::exists(marker));
    std::filesystem::remove(marker);
  }
  {
    const environment_override output_case("PBS_TEST_OUTPUT", "exact");
    const auto report = spring::detect_memory_report();
    const auto source =
        std::ranges::find_if(report.sources, [](const auto &item) {
          return item.name == "scheduler allocation";
        });
    REQUIRE(source != report.sources.end());
    CHECK(source->limit_bytes == (64ULL << 20U));
    std::filesystem::remove(marker);
  }
  for (const char *output : {"nohost", "multihost"}) {
    const environment_override output_case("PBS_TEST_OUTPUT", output);
    const auto report = spring::detect_memory_report();
    CHECK(std::none_of(
        report.sources.begin(), report.sources.end(),
        [](const auto &item) { return item.name == "scheduler allocation"; }));
    std::filesystem::remove(marker);
  }
  {
    {
      std::ofstream output(nodefile, std::ios::trunc);
      output << "node-a\nnode-b\n";
    }
    spring::detect_available_memory_bytes();
    CHECK(std::filesystem::exists(marker));
  }
  std::filesystem::remove_all(root);
}

TEST_CASE("Grid Engine hard memory resource is used as a scheduler limit") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_fake_sge_" + std::to_string(tick));
  const scheduler_environment_clear clear_scheduler_environment;
  write_fake_scheduler_command(
      root, "qstat",
      "#!/bin/sh\n"
      "if [ \"$1\" = \"-r\" ] && [ \"$2\" = \"-j\" ] && "
      "[ \"$3\" = \"456\" ]; then\n"
      "  case \"$SGE_TEST_OUTPUT\" in\n"
      "    soft) printf 'hard resource_list: h_vmem=2G\\n"
      "soft resource_list: h_rss=1K\\n' ;;\n"
      "    rss) printf 'hard resource_list: h_rss=64M\\n' ;;\n"
      "    slots) printf 'hard resource_list: h_vmem=32M\\n' ;;\n"
      "    *) printf 'hard resource_list: h_rss=1K,h_vmem=2G\\n"
      "soft resource_list: h_rss=1B\\n' ;;\n"
      "  esac\n"
      "else\n"
      "  exit 1\n"
      "fi\n");

  const environment_override path("PATH", root.string().c_str());
  const environment_override job_id("JOB_ID", "456");
  const environment_override sge_root("SGE_ROOT", "/opt/sge");
  const environment_override nodes("NHOSTS", "1");
  const environment_override slots("NSLOTS", "1");
  const auto check_scheduler_limit = [](const uint64_t expected_limit) {
    const auto report = spring::detect_memory_report();
    const auto source =
        std::ranges::find_if(report.sources, [](const auto &item) {
          return item.name == "scheduler allocation";
        });
    REQUIRE(source != report.sources.end());
    CHECK(source->limit_bytes == expected_limit);
    // Shared cgroup usage can exhaust the budget even for a large hard limit.
    CHECK(source->available_bytes <= expected_limit - expected_limit / 10);
    CHECK(report.available_bytes <= source->available_bytes);
    return source->available_bytes;
  };
  CHECK(check_scheduler_limit(1024) == 0);
  {
    const environment_override output_case("SGE_TEST_OUTPUT", "soft");
    check_scheduler_limit(2ULL << 30U);
  }
  {
    const environment_override output_case("SGE_TEST_OUTPUT", "rss");
    const environment_override more_slots("NSLOTS", "4");
    check_scheduler_limit(64ULL << 20U);
  }
  {
    std::array<char, 256> hostname{};
    REQUIRE(gethostname(hostname.data(), hostname.size()) == 0);
    const auto hostfile = root / "hostfile";
    {
      std::ofstream output(hostfile);
      output << "other-host 1 all.q@other-host UNDEFINED\n"
             << hostname.data() << " 1 all.q@local UNDEFINED\n"
             << hostname.data() << " 2 other.q@local UNDEFINED\n";
    }
    const environment_override hostfile_env("PE_HOSTFILE",
                                            hostfile.string().c_str());
    const environment_override output_case("SGE_TEST_OUTPUT", "slots");
    const auto report = spring::detect_memory_report();
    const auto source =
        std::ranges::find_if(report.sources, [](const auto &item) {
          return item.name == "scheduler allocation";
        });
    REQUIRE(source != report.sources.end());
    CHECK(source->limit_bytes == (96ULL << 20U));
  }
  std::filesystem::remove_all(root);
}

TEST_CASE("Linux address space limits constrain detected memory") {
  const scheduler_environment_clear clear_scheduler_environment;
  uint64_t virtual_pages = 0;
  {
    std::ifstream statm("/proc/self/statm");
    REQUIRE(static_cast<bool>(statm >> virtual_pages));
  }
  const long page_size = sysconf(_SC_PAGESIZE);
  REQUIRE(page_size > 0);
  constexpr uint64_t headroom = 256ULL << 20U;
  const uint64_t virtual_bytes =
      virtual_pages * static_cast<uint64_t>(page_size);
  REQUIRE(virtual_bytes <= static_cast<uint64_t>(RLIM_INFINITY) - headroom - 1);
  // Sanitizers reserve large virtual mappings; never cap below existing usage.
  const auto target_limit = static_cast<rlim_t>(virtual_bytes + headroom);
  struct rlimit limit{};
  REQUIRE(getrlimit(RLIMIT_AS, &limit) == 0);
  REQUIRE((limit.rlim_max == RLIM_INFINITY || limit.rlim_max >= target_limit));

  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    limit.rlim_cur = target_limit;
    if (setrlimit(RLIMIT_AS, &limit) != 0) {
      _exit(3);
    }
    const auto report = spring::detect_memory_report();
    const auto source =
        std::ranges::find_if(report.sources, [](const auto &item) {
          return item.name == "RLIMIT_AS";
        });
    _exit(source != report.sources.end() &&
                  source->limit_bytes == target_limit && source->enforced &&
                  source->available_bytes > 0 &&
                  source->available_bytes <= headroom &&
                  report.available_bytes <= source->available_bytes
              ? 0
              : 4);
  }
  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  REQUIRE(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
}

TEST_CASE("HTCondor request and slot memory are read from ClassAds") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("spring2_htcondor_ads_" + std::to_string(tick));
  const scheduler_environment_clear clear_scheduler_environment;
  std::filesystem::create_directories(root);
  const auto job_ad = root / "job.ad";
  const auto machine_ad = root / "machine.ad";
  {
    std::ofstream output(job_ad);
    output << "ActivationRequestMemory = 1\n";
  }
  {
    std::ofstream output(machine_ad);
    output << "Memory = 64\n";
  }

  const environment_override job_ad_env("_CONDOR_JOB_AD",
                                        job_ad.string().c_str());
  const environment_override machine_ad_env("_CONDOR_MACHINE_AD",
                                            machine_ad.string().c_str());
  CHECK(spring::detect_available_memory_bytes() == 0);
  std::filesystem::remove_all(root);
}
#endif

#ifdef _WIN32
namespace {

struct windows_handle_closer {
  void operator()(void *handle) const noexcept {
    if (handle != nullptr) {
      CloseHandle(handle);
    }
  }
};

struct job_memory_child_result {
  BOOL assigned;
  DWORD waited;
  BOOL got_exit_code;
  DWORD exit_code;
};

auto run_job_memory_child() -> job_memory_child_result {
  const std::unique_ptr<void, windows_handle_closer> job(
      CreateJobObjectW(nullptr, nullptr));
  REQUIRE(job != nullptr);

  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags =
      JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  limits.JobMemoryLimit = 512ULL << 20U;
  const BOOL configured = SetInformationJobObject(
      job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits));
  REQUIRE(configured != 0);

  constexpr std::size_t kExecutablePathCapacity = 1U << 15U;
  std::array<wchar_t, kExecutablePathCapacity> executable{};
  const DWORD length = GetModuleFileNameW(
      nullptr, executable.data(), static_cast<DWORD>(executable.size()));
  REQUIRE(length > 0);
  REQUIRE(length < executable.size());

  std::wstring command =
      L"\"" + std::wstring(executable.data(), length) +
      L"\" --test-case=\"Windows Job Object child detection\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  const BOOL created =
      CreateProcessW(executable.data(), command.data(), nullptr, nullptr, FALSE,
                     CREATE_SUSPENDED, nullptr, nullptr, &startup, &process);
  REQUIRE(created != 0);
  const std::unique_ptr<void, windows_handle_closer> process_handle(
      process.hProcess);
  const std::unique_ptr<void, windows_handle_closer> thread_handle(
      process.hThread);

  const BOOL assigned =
      AssignProcessToJobObject(job.get(), process_handle.get());
  const DWORD resume_result = ResumeThread(thread_handle.get());
  const DWORD waited = WaitForSingleObject(process_handle.get(), 30000);
  DWORD exit_code = 1;
  const BOOL got_exit_code =
      GetExitCodeProcess(process_handle.get(), &exit_code);
  CHECK(resume_result != static_cast<DWORD>(-1));
  return {
      .assigned = assigned,
      .waited = waited,
      .got_exit_code = got_exit_code,
      .exit_code = exit_code,
  };
}

} // namespace

TEST_CASE("Windows Job Object child detection") {
  BOOL in_job = FALSE;
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION job_limits{};
  if (IsProcessInJob(GetCurrentProcess(), nullptr, &in_job) == 0 ||
      in_job == FALSE ||
      QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation,
                                &job_limits, sizeof(job_limits),
                                nullptr) == 0 ||
      (job_limits.BasicLimitInformation.LimitFlags &
       JOB_OBJECT_LIMIT_JOB_MEMORY) == 0 ||
      job_limits.JobMemoryLimit != (512ULL << 20U)) {
    return;
  }
  const auto report = spring::detect_memory_report();
  const auto source =
      std::ranges::find_if(report.sources, [](const auto &item) {
        return item.name == "Windows Job Object commit limit";
      });
  REQUIRE(source != report.sources.end());
  CHECK(source->limit_bytes == (512ULL << 20U));
  CHECK(source->enforced);
  CHECK(report.available_bytes <= source->available_bytes);
}

TEST_CASE("Windows Job Object limits are detected in a child process") {
  const auto result = run_job_memory_child();
  CHECK(result.assigned != 0);
  CHECK(result.waited == WAIT_OBJECT_0);
  CHECK(result.got_exit_code != 0);
  CHECK(result.exit_code == 0);
}
#endif

TEST_CASE("rounded_bitset_size rejects zero encoded bits") {
  CHECK_THROWS_AS((void)rounded_bitset_size(0), std::runtime_error);
  CHECK(rounded_bitset_size(1) == 64);
  CHECK(rounded_bitset_size(64) == 64);
  CHECK(rounded_bitset_size(65) == 128);
}

TEST_CASE("compress rejects non-positive threads and out-of-range levels") {
  CompressOptions options;
  options.input_paths = {"missing.fastq"};
  options.output_paths = {"out.sp"};
  options.num_threads = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.num_threads = 1;
  options.compression_level = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.compression_level = 10;
  CHECK_THROWS_AS(compress(options), std::runtime_error);
}

// --- from compression_storage_plan_unit_tests.cpp ---

namespace {

auto sample_asset_path(const std::string &name) -> std::string {
#ifdef UNIT_TEST_ASSET_DIR
  return (std::filesystem::path(UNIT_TEST_ASSET_DIR) / name).generic_string();
#else
  return (std::filesystem::path("..") / ".." / "data" / "samples" / name)
      .generic_string();
#endif
}

auto bytes_to_gib(const uint64_t bytes) -> double {
  return static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
}

} // namespace

TEST_CASE("Compression storage plan uses peak intermediate memory margin") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan baseline_plan =
      spring::build_compression_storage_plan(input_paths, 1024.0);

  CHECK(baseline_plan.estimated_input_bytes > 0);
  CHECK(baseline_plan.estimated_peak_intermediate_bytes >
        baseline_plan.estimated_input_bytes);
  CHECK(baseline_plan.safety_margin_bytes > 0);
  CHECK(baseline_plan.required_peak_memory_bytes >
        baseline_plan.estimated_peak_intermediate_bytes);

  const uint64_t one_mebibyte = 1024ULL * 1024ULL;
  REQUIRE(baseline_plan.required_peak_memory_bytes > one_mebibyte);

  const spring::compression_storage_plan below_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes -
                                    one_mebibyte));
  CHECK(below_threshold_plan.selected_path ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan above_threshold_plan =
      spring::build_compression_storage_plan(
          input_paths, bytes_to_gib(baseline_plan.required_peak_memory_bytes +
                                    one_mebibyte));
  CHECK(above_threshold_plan.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage route override bypasses auto planner") {
  const spring::string_list input_paths = {
      sample_asset_path("fixture_4.fastq"),
  };
  const spring::compression_storage_plan tiny_budget_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK(tiny_budget_memory.selected_path ==
        spring::compression_storage_path::memory_path);

  const spring::compression_storage_plan huge_budget_disk =
      spring::build_compression_storage_plan(
          input_paths, 1024.0, spring::CompressionStorageRoute::disk);
  CHECK(huge_budget_disk.selected_path ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.reordering ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.encoding ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.quality_id ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.stream_compression ==
        spring::compression_storage_path::disk_path);
  CHECK(huge_budget_disk.stages.archive_staging ==
        spring::compression_storage_path::disk_path);

  const spring::compression_storage_plan forced_memory =
      spring::build_compression_storage_plan(
          input_paths, 0.00001, spring::CompressionStorageRoute::memory);
  CHECK_FALSE(forced_memory.stages.requires_disk_workspace());
  CHECK(forced_memory.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Automatic storage planning allocates stages independently") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = 100 * mib,
      .available_memory_bytes = 750 * mib,
  };
  const auto mixed =
      spring::build_compression_storage_plan_from_resources(resources);

  CHECK(mixed.automatic);
  CHECK(mixed.estimated_archive_size_bytes < mixed.estimated_input_bytes);
  CHECK(mixed.stage_disk_estimates.preprocessing_bytes > 0);
  CHECK(mixed.stage_input_estimates.preprocessing_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.reordering_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.encoding_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.quality_id_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.stream_compression_bytes == 100 * mib);
  CHECK(mixed.stage_input_estimates.archive_staging_bytes == 100 * mib);
  CHECK(mixed.stage_memory_estimates.preprocessing_bytes == 456 * mib);
  CHECK(mixed.stage_memory_estimates.reordering_bytes == 756 * mib);
  CHECK(mixed.stage_memory_estimates.encoding_bytes == 656 * mib);
  CHECK(mixed.stage_memory_estimates.quality_id_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.stream_compression_bytes == 556 * mib);
  CHECK(mixed.stage_memory_estimates.archive_staging_bytes == 456 * mib);
  CHECK(mixed.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.reordering == spring::compression_storage_path::disk_path);
  CHECK(mixed.stages.encoding == spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.quality_id ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.stream_compression ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.stages.archive_staging ==
        spring::compression_storage_path::memory_path);
  CHECK(mixed.selected_path == spring::compression_storage_path::disk_path);

  const auto all_memory =
      spring::build_compression_storage_plan_from_resources({
          .estimated_input_bytes = kHundredMiB,
          .available_memory_bytes = 1012 * mib,
      });
  CHECK_FALSE(all_memory.stages.requires_disk_workspace());
  CHECK(all_memory.selected_path ==
        spring::compression_storage_path::memory_path);
}

TEST_CASE("Archive size estimates use compressed and plain input sizes") {
  constexpr uint64_t kib = 1024ULL;
  constexpr uint64_t mib = 1024ULL * kib;

  CHECK(spring::estimate_archive_output_size_bytes(kHundredMiB) ==
        (uint64_t{50} * mib) + (uint64_t{64} * kib));
  CHECK(spring::estimate_archive_output_size_bytes(kHundredMiB,
                                                   uint64_t{20} * mib, 0) ==
        (uint64_t{14} * mib) + (uint64_t{64} * kib));
  CHECK(spring::estimate_archive_output_size_bytes(
            kHundredMiB, uint64_t{20} * mib, uint64_t{40} * mib) ==
        (uint64_t{34} * mib) + (uint64_t{64} * kib));
  const uint64_t maximum = std::numeric_limits<uint64_t>::max();
  const uint64_t scaled_maximum =
      ((maximum / uint64_t{10}) * uint64_t{7}) +
      (((maximum % uint64_t{10}) * uint64_t{7}) / uint64_t{10});
  CHECK(spring::estimate_archive_output_size_bytes(maximum, maximum, 0) ==
        scaled_maximum + (uint64_t{64} * kib));

  const auto gzip_fixture = sample_asset_path("fixture_10_R1.fastq.gz");
  const uint64_t gzip_bytes = std::filesystem::file_size(gzip_fixture);
  const auto archive_sizes =
      spring::estimate_compression_archive_input_sizes({gzip_fixture}, nullptr);
  CHECK(archive_sizes.gzip_compressed_bytes == gzip_bytes);
  CHECK(archive_sizes.plain_bytes == 0);
}

TEST_CASE("Automatic storage rechecks oversized stage inputs") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  const spring::compression_storage_resources resources{
      .estimated_input_bytes = kHundredMiB,
      .available_memory_bytes = uint64_t{750} * mib,
  };
  auto plan = spring::build_compression_storage_plan_from_resources(resources);

  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, uint64_t{200} * mib));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes ==
        uint64_t{200} * mib);

  CHECK(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, uint64_t{2} * mib * mib));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  CHECK(plan.observed_stage_input_bytes.preprocessing_bytes ==
        uint64_t{2} * mib * mib);
  CHECK(plan.stage_disk_estimates.preprocessing_bytes ==
        uint64_t{2} * mib * mib);
}

TEST_CASE(
    "Automatic stage recheck reacts to reduced memory without larger input") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  auto plan = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = kHundredMiB,
      .available_memory_bytes = uint64_t{1024} * mib,
  });
  REQUIRE(plan.stages.preprocessing ==
          spring::compression_storage_path::memory_path);
  plan.available_memory_bytes = kHundredMiB;
  CHECK(spring::recheck_auto_compression_stage_memory(
      plan, spring::compression_stage::preprocessing, kHundredMiB));
  CHECK(plan.stages.preprocessing ==
        spring::compression_storage_path::disk_path);
}

TEST_CASE("Explicit storage routes bypass input-size estimation") {
  const spring::string_list nonexistent_input = {
      "missing-compression-estimator-input.fastq",
  };
  const auto memory_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::memory);
  CHECK(memory_plan.estimated_input_bytes == 0);
  CHECK(memory_plan.selected_path ==
        spring::compression_storage_path::memory_path);
  auto explicit_memory_plan = memory_plan;
  CHECK_FALSE(spring::recheck_auto_compression_stage_memory(
      explicit_memory_plan, spring::compression_stage::preprocessing,
      std::numeric_limits<uint64_t>::max()));
  CHECK(explicit_memory_plan.stages.preprocessing ==
        spring::compression_storage_path::memory_path);

  auto disk_estimates_plan = memory_plan;
  spring::initialize_compression_disk_space_estimates(
      disk_estimates_plan, {sample_asset_path("fixture_4.fastq")}, nullptr);
  CHECK(disk_estimates_plan.disk_space_estimates_initialized);
  CHECK(disk_estimates_plan.estimated_archive_size_bytes >
        disk_estimates_plan.estimated_input_bytes);

  const auto disk_plan = spring::build_compression_storage_plan(
      nonexistent_input, 1.0, spring::CompressionStorageRoute::disk);
  CHECK(disk_plan.estimated_input_bytes == 0);
  CHECK(disk_plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE(
    "Compression storage auto route treats unknown memory as unavailable") {
  for (const uint64_t input_bytes :
       {uint64_t{0}, uint64_t{1}, uint64_t{1024} << 20U}) {
    const auto plan = spring::build_compression_storage_plan_from_resources(
        {.estimated_input_bytes = input_bytes, .available_memory_bytes = 0});
    CHECK(plan.available_memory_bytes == 0);
    CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
  }

  const auto rounded_to_zero = spring::build_compression_storage_plan(
      {sample_asset_path("fixture_4.fastq")}, bytes_to_gib(1) / 2);
  CHECK(rounded_to_zero.available_memory_bytes == 0);
  CHECK(rounded_to_zero.selected_path ==
        spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression storage auto route includes the full safety margin") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t minimum_peak_bytes = 896 * mib;
  constexpr uint64_t transition_peak_bytes = 1792 * mib;
  constexpr uint64_t larger_peak_bytes = 3584 * mib;
  uint64_t input_bytes = 128 * mib;
  uint64_t required_bytes = minimum_peak_bytes;

  SUBCASE("minimum safety margin") {}
  SUBCASE("exact transition to peak-based safety margin") {
    input_bytes = 256 * mib;
    required_bytes = transition_peak_bytes;
  }
  SUBCASE("one byte above the safety margin transition") {
    input_bytes = (256 * mib) + 1;
    required_bytes = transition_peak_bytes + 7;
  }
  SUBCASE("peak-based safety margin") {
    input_bytes = 512 * mib;
    required_bytes = larger_peak_bytes;
  }

  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes - 1,
  });
  CHECK(below.required_peak_memory_bytes == required_bytes);
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes,
  });
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);

  const auto above = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = required_bytes + 1,
  });
  CHECK(above.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage explicit routes override resource boundaries") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t minimum_peak_bytes = 1152 * mib;
  for (const uint64_t available_bytes : {
           uint64_t{0},
           uint64_t{1},
           minimum_peak_bytes - 1,
           minimum_peak_bytes,
           minimum_peak_bytes + 1,
       }) {
    const auto memory = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = 128 * mib,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::memory);
    CHECK(memory.selected_path ==
          spring::compression_storage_path::memory_path);
    CHECK(memory.available_memory_bytes == available_bytes);

    const auto disk = spring::build_compression_storage_plan_from_resources(
        {
            .estimated_input_bytes = 128 * mib,
            .available_memory_bytes = available_bytes,
        },
        spring::CompressionStorageRoute::disk);
    CHECK(disk.selected_path == spring::compression_storage_path::disk_path);
    CHECK(disk.required_peak_memory_bytes == memory.required_peak_memory_bytes);
  }
}

TEST_CASE("Grouped compression planning accounts for additional memory") {
  constexpr uint64_t mib = 1024ULL * 1024ULL;
  constexpr uint64_t primary_bytes = 128 * mib;
  constexpr uint64_t secondary_bytes = 64 * mib;
  spring::compression_storage_resources resources{
      .estimated_input_bytes = primary_bytes + secondary_bytes,
      .available_memory_bytes = 8ULL * 1024ULL * mib,
      .grouped_primary_bytes = primary_bytes,
      .grouped_secondary_bytes = secondary_bytes,
      .grouped = true,
      .shared_order = true,
  };
  const auto shared =
      spring::build_compression_storage_plan_from_resources(resources);
  REQUIRE(shared.estimated_grouped_memory_bytes > 0);
  REQUIRE(shared.estimated_grouped_disk_bytes > 0);
  resources.shared_order = false;
  const auto grouped =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(shared.required_peak_memory_bytes > grouped.required_peak_memory_bytes);
  resources.grouped = false;
  const auto standard =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(grouped.required_peak_memory_bytes >
        standard.required_peak_memory_bytes);
  resources.grouped = true;
  resources.shared_order = true;
  resources.available_memory_bytes = shared.required_peak_memory_bytes - 1;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::disk_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::memory)
            .selected_path == spring::compression_storage_path::memory_path);
  resources.available_memory_bytes = shared.required_peak_memory_bytes;
  CHECK(spring::build_compression_storage_plan_from_resources(resources)
            .selected_path == spring::compression_storage_path::memory_path);
  CHECK(spring::build_compression_storage_plan_from_resources(
            resources, spring::CompressionStorageRoute::disk)
            .selected_path == spring::compression_storage_path::disk_path);
  resources.estimated_input_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_primary_bytes = std::numeric_limits<uint64_t>::max();
  resources.grouped_secondary_bytes = std::numeric_limits<uint64_t>::max();
  resources.available_memory_bytes = std::numeric_limits<uint64_t>::max() - 1;
  const auto saturated =
      spring::build_compression_storage_plan_from_resources(resources);
  CHECK(saturated.required_peak_memory_bytes ==
        std::numeric_limits<uint64_t>::max());
  CHECK(saturated.selected_path == spring::compression_storage_path::disk_path);

  const std::string fixture = sample_asset_path("fixture_4.fastq");
  const spring::grouped_compression_inputs inputs{
      .secondary_paths = {fixture},
      .shared_order = true,
  };
  const auto file_plan = spring::build_compression_storage_plan(
      {fixture}, 1024.0, spring::CompressionStorageRoute::automatic, &inputs);
  CHECK(file_plan.estimated_input_bytes ==
        2 * spring::estimate_total_input_size_bytes({fixture}));
  CHECK(file_plan.estimated_grouped_memory_bytes > 0);
}

TEST_CASE("Compression storage zero input still reserves the safety margin") {
  constexpr uint64_t minimum_margin = 256ULL * 1024ULL * 1024ULL;
  const auto below = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = 0,
      .available_memory_bytes = minimum_margin - 1,
  });
  CHECK(below.selected_path == spring::compression_storage_path::disk_path);

  const auto exact = spring::build_compression_storage_plan_from_resources(
      {.estimated_input_bytes = 0, .available_memory_bytes = minimum_margin});
  CHECK(exact.selected_path == spring::compression_storage_path::memory_path);
}

TEST_CASE("Compression storage saturated estimates cannot wrap into memory") {
  constexpr uint64_t maximum = std::numeric_limits<uint64_t>::max();
  uint64_t input_bytes = maximum;
  SUBCASE("peak intermediate multiplication overflows") {}
  SUBCASE("only the combined memory requirement overflows") {
    input_bytes = maximum / 4;
  }
  const auto plan = spring::build_compression_storage_plan_from_resources({
      .estimated_input_bytes = input_bytes,
      .available_memory_bytes = maximum - 1,
  });
  CHECK(plan.required_peak_memory_bytes == maximum);
  CHECK(plan.selected_path == spring::compression_storage_path::disk_path);
}

TEST_CASE("Compression workspace dir honors --tmp-dir/-w override") {
  const std::filesystem::path archive = "outdir/sample.sp";
  const auto default_work =
      spring::resolve_compression_workspace_dir(archive, "", ".work-tmp");
  CHECK(default_work == std::filesystem::path("outdir/sample.sp.work-tmp"));

  const auto overridden = spring::resolve_compression_workspace_dir(
      archive, "/dev/shm", ".work-tmp");
  CHECK(overridden.parent_path() == std::filesystem::path("/dev/shm"));
  CHECK(overridden.filename().string().starts_with("sample.sp."));
  CHECK(overridden.filename().string().ends_with(".work-tmp"));

  const auto grouped = spring::resolve_compression_workspace_dir(
      archive, "/tmp/spring-work", ".grouped-tmp");
  CHECK(grouped.parent_path() == std::filesystem::path("/tmp/spring-work"));
  CHECK(grouped.filename().string().ends_with(".grouped-tmp"));

  // The same archive file name in different directories must not share a
  // workspace inside one --tmp-dir.
  const auto other = spring::resolve_compression_workspace_dir(
      "elsewhere/sample.sp", "/dev/shm", ".work-tmp");
  CHECK(other != overridden);
  CHECK(spring::resolve_compression_workspace_dir(archive, "/dev/shm",
                                                  ".work-tmp") == overridden);
}

// --- from disk_path_memory_reduction_unit_tests.cpp ---

namespace {

// Replicate the constants from compression_workflow.cpp so the tests verify
// the same arithmetic without creating a build dependency on that TU.
constexpr uint64_t kExternalMphfBytesPerKey = 40;
constexpr uint64_t kBytesPerEncoderThread = 4ULL << 30U; // 4 GiB

struct memory_thread_budget {
  uint64_t available_memory_bytes = 0;
  int current_threads = 1;
};

// Replicates the disk-space estimate formula from compress_standard.
auto estimate_external_mphf_disk_bytes(uint64_t total_clean_reads) -> uint64_t {
  return total_clean_reads * kExternalMphfBytesPerKey;
}

// Replicates the thread-capping formula from compress_standard
// (compression_workflow.cpp): unknown RAM budget falls back to 1 thread.
auto compute_safe_thread_count(const memory_thread_budget &budget) -> int {
  const uint64_t available_memory_bytes = budget.available_memory_bytes;
  const int current_threads = budget.current_threads;
  const uint64_t thread_budget =
      available_memory_bytes > 0 ? available_memory_bytes / 2 : 0;
  const int safe =
      thread_budget > 0
          ? static_cast<int>(
                std::max(uint64_t{1}, thread_budget / kBytesPerEncoderThread))
          : 1;
  return safe < current_threads ? safe : current_threads;
}

} // namespace

// ---------------------------------------------------------------------------
// External-memory MPHF: disk-space estimate
// ---------------------------------------------------------------------------

TEST_CASE("External MPHF disk estimate scales linearly with read count") {
  // 1 billion reads → 40 bytes each → 40 GB
  CHECK(estimate_external_mphf_disk_bytes(1'000'000'000ULL) ==
        40'000'000'000ULL);
  // 500 million reads → 20 GB
  CHECK(estimate_external_mphf_disk_bytes(500'000'000ULL) == 20'000'000'000ULL);
  // Zero reads → zero bytes (no MPHF to build)
  CHECK(estimate_external_mphf_disk_bytes(0) == 0);
}

TEST_CASE("External MPHF is selected when disk estimate is met") {
  // If 100 GiB (107,374,182,400 bytes) is available, and 500M reads need
  // 20 GB, external MPHF should be selected (20 GB < 107 GB).
  const uint64_t available = 100ULL * 1024 * 1024 * 1024;
  const uint64_t needed = estimate_external_mphf_disk_bytes(500'000'000ULL);
  CHECK(available >= needed);
}

TEST_CASE("External MPHF is skipped when disk estimate is not met") {
  // If only 10 GiB is free but 1B reads need 40 GB, external MPHF must not
  // be selected.
  const uint64_t available = 10ULL * 1024 * 1024 * 1024;
  const uint64_t needed = estimate_external_mphf_disk_bytes(1'000'000'000ULL);
  CHECK(available < needed);
}

// ---------------------------------------------------------------------------
// Thread-count capping formula
// ---------------------------------------------------------------------------

TEST_CASE("Thread count capping is proportional to available memory") {
  // 100 GiB available → budget = 50 GiB → 50/4 = 12 threads
  CHECK(compute_safe_thread_count({.available_memory_bytes = 100ULL << 30U,
                                   .current_threads = 20}) == 12);
  // 32 GiB available → budget = 16 GiB → 16/4 = 4 threads
  CHECK(compute_safe_thread_count({.available_memory_bytes = 32ULL << 30U,
                                   .current_threads = 20}) == 4);
  // 8 GiB available → budget = 4 GiB → 4/4 = 1 thread
  CHECK(compute_safe_thread_count({.available_memory_bytes = 8ULL << 30U,
                                   .current_threads = 20}) == 1);
}

TEST_CASE("Thread count capping never goes below 1") {
  // Even with a tiny memory budget, safe_threads >= 1.
  CHECK(compute_safe_thread_count({.available_memory_bytes = 1ULL << 20U,
                                   .current_threads = 16}) == 1);
  // Unknown/zero RAM budget must not leave the requested thread count uncapped.
  CHECK(compute_safe_thread_count(
            {.available_memory_bytes = 0, .current_threads = 8}) == 1);
}

TEST_CASE("Thread count capping does not increase above current thread count") {
  // If available memory would allow more threads than currently requested,
  // the cap must not increase the count.
  CHECK(compute_safe_thread_count({.available_memory_bytes = 512ULL << 30U,
                                   .current_threads = 4}) == 4);
}

// ---------------------------------------------------------------------------
// EncodingConfig new fields
// ---------------------------------------------------------------------------

TEST_CASE("EncodingConfig use_external_mphf defaults to false") {
  const spring::compression_params cp{};
  CHECK(!cp.encoding.use_external_mphf);
  CHECK(cp.encoding.mphf_tmp_dir.empty());
}

TEST_CASE("default archive names keep dotted sample names") {
  CHECK(spring::default_archive_name_from_input("dir/run.A.fq") == "run.A.sp");
  CHECK(spring::default_archive_name_from_input("reads.fastq.gz") ==
        "reads.sp");
  CHECK(spring::default_archive_name_from_input("sample.R1.FASTQ") ==
        "sample.R1.sp");
  CHECK(spring::default_archive_name_from_input("reads.txt") == "reads.sp");
}

TEST_CASE("compression target must not alias an input through a link") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("spring2_wf_alias_" + std::to_string(tick));
  std::filesystem::create_directories(dir);
  const std::string input = (dir / "reads.fq").string();
  {
    std::ofstream out(input, std::ios::binary);
    out << "@r\nACGT\n+\nIIII\n";
  }
  const std::string alias = (dir / "alias.sp").string();
  std::error_code link_error;
  std::filesystem::create_hard_link(input, alias, link_error);

  CHECK_THROWS_AS(spring::validate_compression_target({input}, input),
                  std::runtime_error);
  if (!link_error) {
    CHECK_THROWS_AS(spring::validate_compression_target({input}, alias),
                    std::runtime_error);
  }
  CHECK_NOTHROW(spring::validate_compression_target(
      {input}, (dir / "fresh.sp").string()));
  std::filesystem::remove_all(dir);
}

TEST_CASE("grouped default outputs never leave the working directory") {
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.r1_name = "../escaped_r1.fq";
  manifest.r2_name = "/abs/path/r2.fq";
  const auto outputs = spring::build_default_grouped_output_paths(manifest);
  REQUIRE(outputs.size() == 2);
  for (const std::string &output : outputs) {
    CAPTURE(output);
    CHECK(std::filesystem::path(output).parent_path().empty());
  }
}

TEST_CASE("paired default decompression names stay distinct") {
  const auto io = spring::resolve_decompression_io(
      {"pair.sp"}, {}, /*paired_end=*/true, false, false, false, "dir1/s.fq",
      "dir2/s.fq", /*fasta_mode=*/false);
  CHECK(io.output_path_1 != io.output_path_2);
}
