#include "../../src/resource/disk_budget.h"
#include "../../src/resource/disk_manager.h"
#include "../../src/resource/memory_budget.h"
#include "../../src/resource/memory_manager.h"
#include "../support/doctest/doctest.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <libdeflate.h>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <zlib.h>

#include "libbsc.h"

#ifdef __linux__
// POSIX environment functions are declared by this header.
// NOLINTNEXTLINE(hicpp-deprecated-headers,modernize-deprecated-headers)
#include <stdlib.h> // IWYU pragma: keep
#include <sys/resource.h>
#include <sys/types.h>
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

namespace {
auto is_aligned(void *block, std::size_t alignment) -> bool {
  void *candidate = block;
  std::size_t space = 1;
  return std::align(alignment, 1, candidate, space) == block;
}
} // namespace

TEST_CASE("temporary disk reserve scales conservatively with filesystem size") {
  constexpr uint64_t mebibyte = 1024ULL * 1024ULL;
  CHECK(spring::disk_space_safety_reserve_bytes(100 * mebibyte) ==
        16 * mebibyte);
  CHECK(spring::disk_space_safety_reserve_bytes(10ULL * 1024ULL * mebibyte) ==
        (10ULL * 1024ULL * mebibyte) / 100);
  CHECK(spring::disk_space_safety_reserve_bytes(
            200ULL * 1024ULL * 1024ULL * mebibyte) == 1024ULL * mebibyte);
}

TEST_CASE("disk write guard permits writes that preserve filesystem reserve") {
  std::ostringstream output;
  const auto path =
      std::filesystem::temp_directory_path() / "spring-disk-guard-test";
  spring::write_disk_bytes(output, path, "guarded data");
  CHECK(output.str() == "guarded data");
}

TEST_CASE("disk budget rejects writes that would consume the safety reserve") {
  const auto path =
      std::filesystem::temp_directory_path() / "spring-disk-budget-test";
  CHECK_THROWS_AS(static_cast<void>(spring::reserve_disk_write(
                      path, std::numeric_limits<uint64_t>::max())),
                  std::runtime_error);
}

TEST_CASE("strict memory budget accounts C heap allocations") {
  constexpr uint64_t kBudgetHeadroom = 512;
  constexpr std::size_t kAllocationBytes = 8;
  constexpr std::size_t kResizedBytes = 32;
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  REQUIRE(baseline < std::numeric_limits<uint64_t>::max() - kBudgetHeadroom);
  {
    const spring::ScopedMemoryBudget budget(baseline + kBudgetHeadroom, 0);
    auto *allocation = static_cast<unsigned char *>(
        spring_memory_budget_calloc(kAllocationBytes, 1));
    REQUIRE(allocation != nullptr);
    const std::span<unsigned char> allocated_bytes(allocation,
                                                   kAllocationBytes);
    CHECK(std::ranges::all_of(
        allocated_bytes, [](const unsigned char byte) { return byte == 0; }));
    constexpr unsigned char kPatternByte = 0x5a;
    std::memcpy(allocation, &kPatternByte, sizeof(kPatternByte));

    auto *resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, kResizedBytes));
    REQUIRE(resized != nullptr);
    unsigned char resized_byte = 0;
    std::memcpy(&resized_byte, resized, sizeof(resized_byte));
    CHECK(resized_byte == kPatternByte);
    spring_memory_budget_free(resized);
  }
  CHECK(spring::memory_budget_used_bytes() +
            spring::memory_budget_thread_stack_bytes() ==
        baseline);
}

TEST_CASE("tracked operator new honors the default new alignment") {
  constexpr std::size_t kBlockCount = 16;
  constexpr std::size_t kAllocationStep = 8;
  std::array<void *, kBlockCount> blocks{};
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    blocks.at(i) = ::operator new((i * kAllocationStep) + 1);
  }
  const bool all_aligned = std::ranges::all_of(blocks, [](void *const block) {
    return is_aligned(block, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
  });
  for (void *const block : blocks) {
    ::operator delete(block);
  }
  CHECK(all_aligned);
}

TEST_CASE("tracked aligned allocations preserve alignment and accounting") {
  const uint64_t baseline = spring::memory_budget_used_bytes();
  constexpr std::size_t kOddAllocationBytes = 37;
  constexpr std::array<std::size_t, 3> alignments{16, 64, 4096};
  for (const std::size_t alignment : alignments) {
    void *const allocation =
        spring_memory_budget_aligned_malloc(kOddAllocationBytes, alignment);
    REQUIRE(allocation != nullptr);
    CHECK(is_aligned(allocation, alignment));
    CHECK(spring::memory_budget_used_bytes() > baseline);
    spring_memory_budget_free(allocation);
    CHECK(spring::memory_budget_used_bytes() == baseline);
  }
  CHECK(spring_memory_budget_aligned_malloc(kOddAllocationBytes, 24) ==
        nullptr);
  CHECK(spring::memory_budget_used_bytes() == baseline);
}

TEST_CASE("tracked C++ allocations balance after string reallocation") {
  constexpr int kIterations = 100;
  const uint64_t baseline = spring::memory_budget_used_bytes();
  for (int i = 0; i < kIterations; ++i) {
    const std::string value =
        std::string("Effective encoding options: paired_end=") +
        (i % 2 == 0 ? "true" : "false") +
        ", preserve_order=" + (i % 3 == 0 ? "true" : "false") +
        ", preserve_id=" + (i % 4 == 0 ? "true" : "false") +
        ", preserve_quality=" + (i % 5 == 0 ? "true" : "false");
    CHECK(value.starts_with("Effective encoding options: paired_end="));
  }
  const uint64_t after = spring::memory_budget_used_bytes();
  CHECK(after == baseline);
}

TEST_CASE("strict memory budget rejects over-budget heap allocations") {
  constexpr uint64_t kBudgetHeadroom = 512;
  constexpr std::size_t kOverBudgetBytes = 1024;
  constexpr std::size_t kBwtInputBytes = 256;
  constexpr std::size_t kBwtOutputBytes = 512;
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  REQUIRE(baseline < std::numeric_limits<uint64_t>::max() - kBudgetHeadroom);
  {
    const spring::ScopedMemoryBudget budget(baseline + kBudgetHeadroom, 0);
    CHECK(spring_memory_budget_malloc(kOverBudgetBytes) == nullptr);
    const auto allocate_large = [] {
      void *const large = ::operator new(kOverBudgetBytes);
      ::operator delete(large);
    };
    CHECK_THROWS_AS(allocate_large(), std::bad_alloc);

    CHECK(libdeflate_alloc_compressor(6) == nullptr);
    z_stream stream{};
    CHECK(inflateInit2_(&stream, MAX_WBITS, ZLIB_VERSION,
                        static_cast<int>(sizeof(z_stream))) == Z_MEM_ERROR);
    std::array<unsigned char, kBwtInputBytes> bwt_data{};
    std::array<unsigned char, kBwtOutputBytes> bwt_output{};
    CHECK(bsc_compress(bwt_data.data(), bwt_output.data(),
                       static_cast<int>(bwt_data.size()), 0,
                       0) == LIBBSC_NOT_ENOUGH_MEMORY);
  }
  CHECK(spring::memory_budget_used_bytes() +
            spring::memory_budget_thread_stack_bytes() ==
        baseline);
  CHECK(spring::estimate_thread_stack_reservation_bytes(1) > 0);
}

TEST_CASE("shrinking a tracked allocation needs no additional budget") {
  constexpr unsigned char kPatternByte = 0x5a;
  constexpr std::size_t kInitialBytes = 256;
  constexpr std::size_t kShrunkBytes = 16;
  constexpr std::size_t kRegrownBytes = 128;
  auto *allocation =
      static_cast<unsigned char *>(spring_memory_budget_malloc(kInitialBytes));
  REQUIRE(allocation != nullptr);
  std::memcpy(allocation, &kPatternByte, sizeof(kPatternByte));
  const uint64_t limit = spring::memory_budget_used_bytes() +
                         spring::memory_budget_thread_stack_bytes();
  unsigned char *resized = nullptr;
  unsigned char *regrown = nullptr;
  uint64_t used_after = 0;
  {
    const spring::ScopedMemoryBudget budget(limit, 0);
    resized = static_cast<unsigned char *>(
        spring_memory_budget_realloc(allocation, kShrunkBytes));
    if (resized == nullptr) {
      CHECK(resized != nullptr);
      spring_memory_budget_free(allocation);
      return;
    }
    regrown = static_cast<unsigned char *>(
        spring_memory_budget_realloc(resized, kRegrownBytes));
    used_after = spring::memory_budget_used_bytes();
  }
  CHECK(regrown != nullptr);
  if (regrown == nullptr) {
    spring_memory_budget_free(resized);
    return;
  }
  const bool shrink_kept_address = resized == allocation;
  const bool regrow_kept_address = regrown == allocation;
  unsigned char regrown_byte = 0;
  std::memcpy(&regrown_byte, regrown, sizeof(regrown_byte));
  spring_memory_budget_free(regrown);
  CHECK(shrink_kept_address);
  CHECK(regrow_kept_address);
  CHECK(regrown_byte == kPatternByte);
  CHECK(used_after + spring::memory_budget_thread_stack_bytes() == limit);
}

TEST_CASE("tracked allocation denials are observable") {
  constexpr std::size_t kAllocationBytes = 64;
  const uint64_t denied_before =
      spring::memory_budget_denied_allocation_count();
  const uint64_t limit = spring::memory_budget_used_bytes() +
                         spring::memory_budget_thread_stack_bytes();
  bool denied = false;
  {
    const spring::ScopedMemoryBudget budget(limit, 0);
    void *const allocation = spring_memory_budget_malloc(kAllocationBytes);
    denied = allocation == nullptr;
    if (!denied) {
      spring_memory_budget_free(allocation);
    }
  }
  CHECK(denied);
  CHECK(spring::memory_budget_denied_allocation_count() == denied_before + 1);
}

TEST_CASE("thread stack reservations persist across memory budgets") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ScopedThreadStackReservation existing;
    REQUIRE(existing.try_reserve(1));
    const uint64_t existing_stacks = spring::memory_budget_thread_stack_bytes();
    const uint64_t limit = spring::memory_budget_used_bytes() + existing_stacks;
    bool extra_admitted = true;
    uint64_t recorded_reserved = 0;
    {
      const spring::ScopedMemoryBudget budget(limit, 0);
      spring::ScopedThreadStackReservation extra;
      extra_admitted = extra.try_reserve(1);
      recorded_reserved = spring::memory_budget_reserved_bytes();
    }
    CHECK_FALSE(extra_admitted);
    CHECK(recorded_reserved == existing_stacks);
    CHECK(existing_stacks > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("thread pool reserves stacks for its lifetime") {
  const uint64_t initial_stacks = spring::memory_budget_thread_stack_bytes();
  {
    spring::ThreadPool const pool(1);
    CHECK(spring::memory_budget_thread_stack_bytes() > initial_stacks);
  }
  CHECK(spring::memory_budget_thread_stack_bytes() == initial_stacks);
}

TEST_CASE("concurrent allocations respect successive memory budgets") {
  constexpr std::size_t kLargeAllocation = 16384;
  constexpr uint64_t kLowHeadroom = 1024;
  std::atomic<bool> started{false};
  std::atomic<unsigned> low_epoch{0};
  std::atomic<unsigned> acknowledged{0};
  std::atomic<bool> exceeded{false};
  std::jthread allocator([&](const std::stop_token &stop) {
    while (!started.load(std::memory_order_acquire) && !stop.stop_requested()) {
      std::this_thread::yield();
    }
    while (!stop.stop_requested()) {
      void *const allocation = spring_memory_budget_malloc(kLargeAllocation);
      const unsigned epoch = low_epoch.load(std::memory_order_acquire);
      if (allocation != nullptr && epoch != 0) {
        exceeded.store(true, std::memory_order_relaxed);
      }
      spring_memory_budget_free(allocation);
      if (epoch != 0) {
        acknowledged.store(epoch, std::memory_order_release);
        while (low_epoch.load(std::memory_order_acquire) == epoch &&
               !stop.stop_requested()) {
          std::this_thread::yield();
        }
      }
    }
  });
  const uint64_t baseline = spring::memory_budget_used_bytes() +
                            spring::memory_budget_thread_stack_bytes();
  started.store(true, std::memory_order_release);
  unsigned completed = 0;
  constexpr unsigned kBudgetEpochCount = 1000;
  constexpr uint64_t kHighHeadroom = 65536;
  for (unsigned epoch = 1; epoch <= kBudgetEpochCount; ++epoch) {
    {
      const spring::ScopedMemoryBudget high(baseline + kHighHeadroom, 0);
    }
    try {
      const spring::ScopedMemoryBudget low(baseline + kLowHeadroom, 0);
      low_epoch.store(epoch, std::memory_order_release);
      while (acknowledged.load(std::memory_order_acquire) != epoch) {
        std::this_thread::yield();
      }
      low_epoch.store(0, std::memory_order_release);
      ++completed;
    } catch (const std::runtime_error &error) {
      CHECK_FALSE(std::string_view(error.what()).empty());
    }
  }
  allocator.request_stop();
  allocator.join();
  CHECK(completed > 0);
  CHECK_FALSE(exceeded.load(std::memory_order_relaxed));
}

// Resource memory detection under scheduler and operating-system limits.
namespace {

constexpr std::string_view kCgroupV1UnlimitedMemory = "4611686018427387904";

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
      unsetenv(variable); // NOLINT(misc-include-cleaner)
    } else {
      setenv(variable, value, 1); // NOLINT(misc-include-cleaner)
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
      // Avoid temporaries: their destructors restore the variable.
      // cppcheck-suppress useStlAlgorithm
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
  constexpr uint64_t kRootLimit = 16 * gib;
  constexpr uint64_t kRootUsage = 10 * gib;
  constexpr uint64_t kJobLimit = 6 * gib;
  constexpr uint64_t kJobUsage = 4 * gib;
  constexpr uint64_t kStepLimit = 8 * gib;
  constexpr uint64_t kStepUsage = 5 * gib;
  write_file(cgroup_mount / "memory.max", std::to_string(kRootLimit));
  write_file(cgroup_mount / "memory.current", std::to_string(kRootUsage));
  write_file(job / "memory.max", std::to_string(kJobLimit));
  write_file(job / "memory.current", std::to_string(kJobUsage));
  write_file(step / "memory.max", std::to_string(kStepLimit));
  write_file(step / "memory.current", std::to_string(kStepUsage));

  const auto available = spring::detect_cgroup_available_memory_bytes(proc);
  REQUIRE(available.has_value());
  CHECK(available.value_or(0) == 2 * gib);
  const auto current = spring::detect_cgroup_current_memory_bytes(proc);
  REQUIRE(current.has_value());
  CHECK(current.value_or(0) == kStepUsage);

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
  constexpr uint64_t kParentLimit = 7 * gib;
  constexpr uint64_t kParentUsage = 5 * gib;
  constexpr uint64_t kJobLimit = 5 * gib;
  constexpr uint64_t kJobUsage = 4 * gib;
  write_file(cgroup_mount / "memory.limit_in_bytes",
             std::string(kCgroupV1UnlimitedMemory));
  write_file(cgroup_mount / "memory.usage_in_bytes", "0");
  write_file(cgroup_mount / "uid_1000" / "memory.limit_in_bytes",
             std::to_string(kParentLimit));
  write_file(cgroup_mount / "uid_1000" / "memory.usage_in_bytes",
             std::to_string(kParentUsage));
  write_file(job / "memory.limit_in_bytes", std::to_string(kJobLimit));
  write_file(job / "memory.usage_in_bytes", std::to_string(kJobUsage));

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
    constexpr uint64_t kSchedulerReserveDivisor = 10;
    const auto report = spring::detect_memory_report();
    const auto source =
        std::ranges::find_if(report.sources, [](const auto &item) {
          return item.name == "scheduler allocation";
        });
    REQUIRE(source != report.sources.end());
    CHECK(source->limit_bytes == expected_limit);
    // Shared cgroup usage can exhaust the budget even for a large hard limit.
    CHECK(source->available_bytes <=
          expected_limit - expected_limit / kSchedulerReserveDivisor);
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

  const pid_t child = fork(); // NOLINT(misc-include-cleaner)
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
  REQUIRE(WIFEXITED(status));      // NOLINT(misc-include-cleaner)
  CHECK(WEXITSTATUS(status) == 0); // NOLINT(misc-include-cleaner)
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

constexpr uint64_t kJobMemoryLimitBytes = 512ULL << 20U;
constexpr DWORD kChildWaitTimeoutMilliseconds = 30000;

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
  limits.JobMemoryLimit = kJobMemoryLimitBytes;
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
  const DWORD waited =
      WaitForSingleObject(process_handle.get(), kChildWaitTimeoutMilliseconds);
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
      job_limits.JobMemoryLimit != kJobMemoryLimitBytes) {
    return;
  }
  const auto report = spring::detect_memory_report();
  const auto source =
      std::ranges::find_if(report.sources, [](const auto &item) {
        return item.name == "Windows Job Object commit limit";
      });
  REQUIRE(source != report.sources.end());
  CHECK(source->limit_bytes == kJobMemoryLimitBytes);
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
