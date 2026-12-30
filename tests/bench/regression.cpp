// Stable CI performance checks and representative measurements.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "json.h"

#include "sha256.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <sys/utsname.h>
#endif

namespace spring::bench {
using test_support::Json;

namespace {

constexpr int kRunCount = 3;
constexpr double kMaxMedianSeconds = 60.0;
constexpr double kRunTimeoutSeconds = 120.0;

auto fixture_path() -> fs::path {
  return root_dir() / "data" / "fixtures" / "fixture_1.fastq";
}

auto file_sha256(const fs::path &path) -> std::string {
  return sha256_to_hex(sha256_file(path.string()));
}

auto file_bytes(const fs::path &path) -> std::int64_t {
  return static_cast<std::int64_t>(fs::file_size(path));
}

auto utc_timestamp(std::time_t time) -> std::string {
  std::tm parts{};
#ifdef _WIN32
  if (gmtime_s(&parts, &time) != 0) {
    throw std::runtime_error("Cannot obtain UTC time.");
  }
#else
  if (gmtime_r(&time, &parts) == nullptr) {
    throw std::runtime_error("Cannot obtain UTC time.");
  }
#endif
  std::array<char, sizeof("YYYY-MM-DDTHH:MM:SS+00:00")> text{};
  if (std::strftime(text.data(), text.size(), "%Y-%m-%dT%H:%M:%S+00:00",
                    &parts) == 0) {
    throw std::runtime_error("Cannot format UTC time.");
  }
  return text.data();
}

auto modified_time(const fs::path &path) -> std::time_t {
  // clock_cast is not yet available in every supported standard library.
  const auto age = fs::file_time_type::clock::now() - fs::last_write_time(path);
  return std::chrono::system_clock::to_time_t(
      std::chrono::system_clock::now() -
      std::chrono::duration_cast<std::chrono::system_clock::duration>(age));
}

// First output line of a successful command, or nothing.
auto first_line(const std::vector<std::string> &command)
    -> std::optional<std::string> {
  constexpr double kProbeTimeoutSeconds = 10.0;
  RunOptions options;
  options.echo = false;
  options.check = false;
  options.timeout_seconds = kProbeTimeoutSeconds;
  try {
    const CommandMetrics result = run_process(command, options);
    if (result.return_code != 0 || result.output.empty()) {
      return std::nullopt;
    }
    const std::string line = result.output.substr(0, result.output.find('\n'));
    return line.empty() ? std::nullopt : std::optional<std::string>(line);
  } catch (const std::runtime_error &) {
    return std::nullopt;
  }
}

auto env_or_probe(const char *name, const std::vector<std::string> &command)
    -> std::optional<std::string> {
  const auto value = env_value(name);
  return value ? value : first_line(command);
}

auto runner_context() -> Json {
  std::optional<std::string> system;
  std::optional<std::string> machine;
#ifdef _WIN32
  const std::optional<std::string> release;
#else
  std::optional<std::string> release;
#endif
#ifdef _WIN32
  std::optional<std::string> processor;
  system = "Windows";
  machine = env_value("PROCESSOR_ARCHITECTURE");
  processor = env_value("PROCESSOR_IDENTIFIER");
#else
  const std::optional<std::string> processor;
  utsname names{};
  if (uname(&names) == 0) {
    system = names.sysname;
    machine = names.machine;
    release = names.release;
  }
#endif
  const auto env_or_value = [](const char *name,
                               const std::optional<std::string> &fallback) {
    const auto value = env_value(name);
    return value ? value : fallback;
  };
  Json runner = Json::object();
  runner.set("os", env_or_value("RUNNER_OS", system))
      .set("arch", env_or_value("RUNNER_ARCH", machine))
      .set("name", env_value("RUNNER_NAME"))
      .set("image_os", env_value("ImageOS"))
      .set("image_version", env_value("ImageVersion"))
      .set("platform_release", release)
      .set("processor", processor)
      .set("cpu_count", static_cast<int>(std::thread::hardware_concurrency()))
      .set("github_workflow", env_value("GITHUB_WORKFLOW"))
      .set("github_run_id", env_value("GITHUB_RUN_ID"))
      .set("github_run_attempt", env_value("GITHUB_RUN_ATTEMPT"));
  return runner;
}

auto capture_context(const fs::path &binary) -> Json {
  Json binary_info = Json::object();
  binary_info.set("path", fs::weakly_canonical(binary).string());
  if (fs::is_regular_file(binary)) {
    binary_info.set("size_bytes", file_bytes(binary))
        .set("modified_utc", utc_timestamp(modified_time(binary)))
        .set("sha256", file_sha256(binary))
        .set("version", first_line({binary.string(), "--version"}));
  }
  auto cc = env_value("SPRING_PERF_CC");
  cc = cc ? cc : env_value("CC");
  auto cxx = env_value("SPRING_PERF_CXX");
  cxx = cxx ? cxx : env_value("CXX");
  auto type = env_value("SPRING_PERF_BUILD_TYPE");
  type = type ? type : env_value("CMAKE_BUILD_TYPE");

  Json source = Json::object();
  source.set("commit", env_or_probe("GITHUB_SHA", {"git", "rev-parse", "HEAD"}))
      .set("ref", env_or_probe("GITHUB_REF_NAME",
                               {"git", "branch", "--show-current"}));
  Json build = Json::object();
  build.set("type", type)
      .set("cc", cc)
      .set("cc_version",
           cc ? first_line({*cc, "--version"}) : std::optional<std::string>())
      .set("cxx", cxx)
      .set("cxx_version",
           cxx ? first_line({*cxx, "--version"}) : std::optional<std::string>())
      .set("cmake", first_line({"cmake", "--version"}));

  Json context = Json::object();
  context
      .set("captured_utc", utc_timestamp(std::chrono::system_clock::to_time_t(
                               std::chrono::system_clock::now())))
      .set("source", source)
      .set("build", build)
      .set("runner", runner_context())
      .set("binary", binary_info);
  return context;
}

auto rounded(double value) -> double {
  constexpr double kScale = 1e4;
  return std::round(value * kScale) / kScale;
}

void add_metrics(Json &record, const CommandMetrics &metrics) {
  const auto optional_rounded = [](const std::optional<double> &value) {
    return value ? std::optional<double>(rounded(*value)) : std::nullopt;
  };
  record.set("wall_seconds", rounded(metrics.elapsed_seconds))
      .set("user_cpu_seconds", optional_rounded(metrics.user_seconds))
      .set("system_cpu_seconds", optional_rounded(metrics.system_seconds))
      .set("cpu_percent", metrics.cpu_percent())
      .set("max_observed_rss_kb", metrics.max_rss_kb);
}

auto measure(const std::vector<std::string> &command, const std::string &label)
    -> CommandMetrics {
  RunOptions options;
  options.echo = false;
  options.timeout_seconds = kRunTimeoutSeconds;
  try {
    return run_process(command, options);
  } catch (const CommandError &error) {
    throw std::runtime_error(label + ": " + error.what() + "\n" +
                             error.output());
  }
}

struct Session {
  fs::path binary;
  fs::path directory;

  [[nodiscard]] auto compress(const fs::path &archive, int threads) const
      -> std::vector<std::string> {
    return {
        binary.string(),
        "-c",
        "--R1",
        fixture_path().string(),
        "-o",
        archive.string(),
        "-t",
        std::to_string(threads),
        "-q",
        "lossless",
    };
  }
};

void require_archive(const fs::path &archive, const std::string &label) {
  if (!fs::is_regular_file(archive) || fs::file_size(archive) == 0) {
    throw std::runtime_error(label + " produced no archive.");
  }
}

// Three-sample single-thread guard; the only timing that can fail the run.
auto compression_guard(const Session &session, bool &passed) -> Json {
  Json::Array samples;
  std::vector<double> elapsed;
  for (int run = 1; run <= kRunCount; ++run) {
    const std::string label = "Performance run " + std::to_string(run);
    const fs::path archive =
        session.directory / ("guard-run-" + std::to_string(run) + ".sp");
    const CommandMetrics metrics = measure(session.compress(archive, 1), label);
    require_archive(archive, label);
    Json sample = Json::object();
    add_metrics(sample, metrics);
    sample.set("run", run).set("archive_bytes", file_bytes(archive));
    samples.push_back(sample);
    elapsed.push_back(metrics.elapsed_seconds);
    print_line("Guard run " + std::to_string(run) + "/" +
               std::to_string(kRunCount) + ": " +
               format_fixed(metrics.elapsed_seconds, 2) + "s");
  }
  std::ranges::sort(elapsed);
  const double median = elapsed.at(elapsed.size() / 2);
  passed = median <= kMaxMedianSeconds;
  print_line("Median compression time: " + format_fixed(median, 2) +
             "s (limit: " + format_fixed(kMaxMedianSeconds, 0) + "s)");
  Json guard = Json::object();
  guard.set("name", "single_thread_compression_guard")
      .set("operation", "compression")
      .set("threads", 1)
      .set("runs", std::move(samples))
      .set("median_wall_seconds", rounded(median))
      .set("limit_seconds", kMaxMedianSeconds)
      .set("passed", passed);
  return guard;
}

auto compression_scenario(const Session &session, const std::string &name,
                          int threads, const std::string &memory_budget_gb,
                          bool expect_disk) -> Json {
  const fs::path archive = session.directory / (name + ".sp");
  std::vector<std::string> command = session.compress(archive, threads);
  command.insert(command.end(), {"-m", memory_budget_gb});
  const CommandMetrics metrics = measure(command, name);
  require_archive(archive, name);

  const bool disk =
      metrics.output.find(kDiskPathSelectionMessage) != std::string::npos;
  if (disk != expect_disk) {
    throw std::runtime_error(
        name + (expect_disk ? " did not select the disk-backed path."
                            : " unexpectedly selected the disk-backed path."));
  }
  Json result = Json::object();
  add_metrics(result, metrics);
  result.set("name", name)
      .set("operation", "compression")
      .set("threads", threads)
      .set("memory_budget_gb", memory_budget_gb)
      .set("selected_route", disk ? "disk" : "memory")
      .set("input_bytes", file_bytes(fixture_path()))
      .set("archive_bytes", file_bytes(archive));
  return result;
}

auto read_bytes(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto decompression_scenario(const Session &session, const fs::path &archive,
                            int threads) -> Json {
  const std::string name = std::to_string(threads) + "_thread_decompression";
  const fs::path restored = session.directory / (name + ".fastq");
  const CommandMetrics metrics = measure(
      {
          session.binary.string(),
          "-d",
          "--unzip",
          "-i",
          archive.string(),
          "-o",
          restored.string(),
          "-t",
          std::to_string(threads),
      },
      name);
  if (!fs::is_regular_file(restored) ||
      read_bytes(fixture_path()) != read_bytes(restored)) {
    throw std::runtime_error(name +
                             " did not reproduce the input FASTQ exactly.");
  }
  Json result = Json::object();
  add_metrics(result, metrics);
  result.set("name", name)
      .set("operation", "decompression")
      .set("threads", threads)
      .set("archive_bytes", file_bytes(archive))
      .set("output_bytes", file_bytes(restored))
      .set("roundtrip_verified", true);
  return result;
}

class TemporaryDirectory {
public:
  TemporaryDirectory() {
    std::random_device random;
    while (true) {
      path_ = fs::temp_directory_path() /
              ("spring2-perf-regression-" + std::to_string(random()));
      if (fs::create_directory(path_)) {
        break;
      }
    }
  }
  TemporaryDirectory(const TemporaryDirectory &) = delete;
  auto operator=(const TemporaryDirectory &) -> TemporaryDirectory & = delete;
  TemporaryDirectory(TemporaryDirectory &&) = delete;
  auto operator=(TemporaryDirectory &&) -> TemporaryDirectory & = delete;
  ~TemporaryDirectory() {
    try {
      std::error_code error;
      fs::remove_all(path_, error);
      if (error) {
        std::cerr << "Cannot remove benchmark temporary directory: "
                  << error.message() << '\n';
      }
    } catch (...) {
      static_cast<void>(
          std::fputs("Cannot remove benchmark temporary directory.\n", stderr));
    }
  }
  [[nodiscard]] auto path() const -> const fs::path & { return path_; }

private:
  fs::path path_;
};

void run_scenarios(const fs::path &binary, Json::Array &scenarios) {
  if (!fs::is_regular_file(fixture_path())) {
    throw std::runtime_error("Performance fixture is missing: " +
                             fixture_path().string());
  }
  if (!fs::is_regular_file(binary)) {
    throw std::runtime_error("SPRING2 executable is missing: " +
                             binary.string());
  }
  const TemporaryDirectory temporary;
  const Session session{.binary = binary, .directory = temporary.path()};
  bool passed = false;
  scenarios.push_back(compression_guard(session, passed));
  if (!passed) {
    throw std::runtime_error(
        "Performance regression: median compression time exceeded the limit.");
  }
  scenarios.push_back(compression_scenario(
      session, "single_thread_memory_route", 1, "1024", false));
  // Still selects the automatic disk route for the fixture while leaving
  // enough budget for the thread-stack estimate.
  scenarios.push_back(compression_scenario(session, "single_thread_disk_route",
                                           1, "0.2", true));
  scenarios.push_back(compression_scenario(session, "four_thread_memory_route",
                                           4, "1024", false));
  const fs::path archive = session.directory / "single_thread_memory_route.sp";
  for (const int threads : {1, 4}) {
    scenarios.push_back(decompression_scenario(session, archive, threads));
  }
}

} // namespace

auto run_regression() -> int {
  const fs::path binary = spring_binary();
  const fs::path destination =
      fs::absolute(env_or("SPRING_PERFORMANCE_REPORT",
                          (root_dir() / "out" / "tests" / "performance" /
                           "performance_regression.json")
                              .string()));
  const bool has_fixture = fs::is_regular_file(fixture_path());

  Json fixture = Json::object();
  fixture.set("path", "data/fixtures/fixture_1.fastq")
      .set("size_bytes",
           has_fixture ? std::optional<std::int64_t>(file_bytes(fixture_path()))
                       : std::nullopt)
      .set("sha256",
           has_fixture ? std::optional<std::string>(file_sha256(fixture_path()))
                       : std::nullopt);
  Json measurement = Json::object();
  measurement.set("rss_field", "max_observed_rss_kb")
      .set("rss_method",
           "Windows peak working set; Unix wait4 maximum resident set size")
      .set("cpu_source", "child-process user/system time");
  Json report = Json::object();
  report.set("schema_version", 1)
      .set("status", "running")
      .set("context", capture_context(binary))
      .set("fixture", fixture)
      .set("resource_measurement", measurement);

  Json::Array scenarios;
  const auto write_report = [&](const char *status) {
    report.set("status", status).set("scenarios", scenarios);
    report.save(destination);
    print_line("Performance report: " + destination.string());
  };
  try {
    run_scenarios(binary, scenarios);
  } catch (const std::exception &error) {
    report.set("failure", error.what());
    write_report("failed");
    throw;
  }
  write_report("passed");
  return 0;
}

} // namespace spring::bench
