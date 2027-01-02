// Measurement and baseline comparison for the vendored-library benchmarks.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "json.h"
#include "measured_process.h"
#include "sha256.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ios>
#include <iostream>
#ifndef _WIN32
#include <iterator>
#endif
#include <limits>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <sys/utsname.h>
#endif

namespace {

namespace fs = std::filesystem;
using spring::bench::CommandError;
using spring::bench::run_process;
using spring::bench::RunOptions;
using test_support::Json;
using Clock = std::chrono::steady_clock;

constexpr std::array<std::string_view, 7> kLibraries{
    "libbsc", "libsais", "libdeflate", "zlib", "pthash", "bits", "xxhash",
};
constexpr double kTolerance = 1e-12;
constexpr std::int64_t kKibibyte = 1024;
constexpr std::int64_t kMebibyte = kKibibyte * kKibibyte;
constexpr std::int64_t kMaxInputBytes = 16 * kMebibyte;
constexpr int kMaxSamples = 31;
constexpr double kMinSeconds = 0.001;
constexpr double kMaxSeconds = 10;
constexpr int kMaxTempAttempts = 128;

struct Options {
  std::vector<std::string> libraries;
  fs::path baseline;
  fs::path output;
  double seconds = 0.2;
  int samples = 5;
  std::int64_t size = kMebibyte;
  double budget = 300;
  bool update_baseline = false;
};

auto root() -> fs::path { return fs::absolute(spring::bench::root_dir()); }
auto directory() -> fs::path { return root() / "tests" / "bench"; }
auto default_baseline() -> fs::path {
  return directory() / "results" / "baseline.json";
}

void require(bool condition, const std::string &message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

auto real_number(const std::string &text, const std::string &name) -> double {
  std::size_t used = 0;
  const double value = std::stod(text, &used);
  require(used == text.size() && std::isfinite(value), "Invalid " + name);
  return value;
}

auto integer_number(const std::string &text, const std::string &name)
    -> std::int64_t {
  std::size_t used = 0;
  const auto value = std::stoll(text, &used);
  require(used == text.size(), "Invalid " + name);
  return static_cast<std::int64_t>(value);
}

void usage(std::ostream &out) {
  out << "Usage: spring-bench vendor [LIBRARY ...] [options]\n"
         "Libraries: libbsc libsais libdeflate zlib pthash bits xxhash\n"
         "Options: --baseline PATH --output PATH --seconds N --samples N\n"
         "         --size BYTES --budget SECONDS --update-baseline\n";
}

auto same_file(const fs::path &left, const fs::path &right) -> bool {
  if (fs::weakly_canonical(left) == fs::weakly_canonical(right)) {
    return true;
  }
  return fs::exists(left) && fs::exists(right) && fs::equivalent(left, right);
}

auto parse_options(const std::vector<std::string> &args) -> Options {
  Options options;
  options.baseline = default_baseline();
  for (std::size_t index = 0; index < args.size(); ++index) {
    const std::string &arg = args.at(index);
    if (arg == "--update-baseline") {
      options.update_baseline = true;
      continue;
    }
    if (!arg.starts_with("--")) {
      require(std::ranges::find(kLibraries, arg) != kLibraries.end(),
              "Unknown library: " + arg);
      require(std::ranges::find(options.libraries, arg) ==
                  options.libraries.end(),
              "Libraries must not be repeated: " + arg);
      options.libraries.push_back(arg);
      continue;
    }
    require(index + 1 < args.size(), "Missing value for " + arg);
    const std::string &value = args.at(++index);
    if (arg == "--baseline") {
      options.baseline = value;
    } else if (arg == "--output") {
      options.output = value;
    } else if (arg == "--seconds") {
      options.seconds = real_number(value, arg);
    } else if (arg == "--budget") {
      options.budget = real_number(value, arg);
    } else if (arg == "--size") {
      options.size = integer_number(value, arg);
    } else if (arg == "--samples") {
      const auto count = integer_number(value, arg);
      require(count >= 1 && count <= kMaxSamples,
              "--samples must be between 1 and 31");
      options.samples = static_cast<int>(count);
    } else {
      throw std::runtime_error("Unknown option: " + arg);
    }
  }
  require(options.seconds >= kMinSeconds && options.seconds <= kMaxSeconds,
          "--seconds must be between 0.001 and 10");
  require(options.size >= kKibibyte && options.size <= kMaxInputBytes,
          "--size must be between 1024 and 16777216 bytes");
  require(options.budget > 0, "--budget must be finite and positive");
  if (options.libraries.empty()) {
    for (const auto library : kLibraries) {
      options.libraries.emplace_back(library);
    }
  }
  require(!options.update_baseline ||
              options.libraries.size() == kLibraries.size(),
          "--update-baseline requires all libraries");
  options.baseline = fs::absolute(options.baseline);
  if (!options.output.empty()) {
    options.output = fs::absolute(options.output);
    require(!same_file(options.output, options.baseline) &&
                !same_file(options.output, default_baseline()),
            "--output cannot overwrite a baseline; use --update-baseline");
  }
  return options;
}

auto read_file(const fs::path &path) -> std::string {
  const std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  std::ostringstream content;
  content << input.rdbuf();
  if (input.bad()) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  return content.str();
}

auto utc_now() -> std::string {
  const std::time_t now = std::time(nullptr);
  std::tm parts{};
#ifdef _WIN32
  if (gmtime_s(&parts, &now) != 0) {
    throw std::runtime_error("Cannot obtain UTC time.");
  }
#else
  if (gmtime_r(&now, &parts) == nullptr) {
    throw std::runtime_error("Cannot obtain UTC time.");
  }
#endif
  std::array<char, sizeof("YYYY-MM-DDTHH:MM:SS+00:00")> text{};
  require(std::strftime(text.data(), text.size(), "%Y-%m-%dT%H:%M:%S+00:00",
                        &parts) != 0,
          "Cannot format UTC time.");
  return text.data();
}

auto host_info() -> std::array<std::string, 3> {
#ifdef _WIN32
  return {
      "Windows",
      spring::bench::env_or("PROCESSOR_ARCHITECTURE", ""),
      spring::bench::env_or("PROCESSOR_IDENTIFIER", ""),
  };
#else
  utsname info{};
  if (uname(&info) != 0) {
    throw std::runtime_error("Cannot read operating system information.");
  }
  const std::string machine(std::data(info.machine));
  return {
      std::string(std::data(info.sysname)) + " " + std::data(info.release),
      machine,
      machine,
  };
#endif
}

auto cache_values(const fs::path &build_dir)
    -> std::map<std::string, std::string> {
  std::map<std::string, std::string> cache;
  std::istringstream input(read_file(build_dir / "CMakeCache.txt"));
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const auto colon = line.find(':');
    const auto equals = line.find('=');
    if (!line.empty() && line.front() != '#' && !line.starts_with("//") &&
        colon != std::string::npos && equals != std::string::npos &&
        colon < equals) {
      cache[line.substr(0, colon)] = line.substr(equals + 1);
    }
  }
  require(cache["CMAKE_BUILD_TYPE"] == "Release" ||
              !cache["CMAKE_CONFIGURATION_TYPES"].empty(),
          "Benchmarks require a Release build.");
  return cache;
}

auto compiler_info(const fs::path &build_dir) -> Json {
  Json compiler = Json::object();
  bool found = false;
  for (const auto &entry : fs::directory_iterator(build_dir / "CMakeFiles")) {
    const fs::path path = entry.path() / "CMakeCXXCompiler.cmake";
    if (!entry.is_directory() || !fs::is_regular_file(path)) {
      continue;
    }
    std::istringstream input(read_file(path));
    std::string line;
    while (std::getline(input, line)) {
      for (const std::string name :
           {"CMAKE_CXX_COMPILER_ID", "CMAKE_CXX_COMPILER_VERSION"}) {
        const std::string prefix = "set(" + name + " \"";
        if (line.starts_with(prefix)) {
          const auto end = line.find('"', prefix.size());
          require(end != std::string::npos, "Malformed " + path.string());
          compiler.set(name, line.substr(prefix.size(), end - prefix.size()));
          found = true;
        }
      }
    }
  }
  require(found, "Could not identify the configured C++ compiler.");
  return compiler;
}

void collect_files(std::set<fs::path> &files, const fs::path &path,
                   std::string_view extension = {}) {
  if (!fs::exists(path)) {
    return;
  }
  for (const auto &entry : fs::directory_iterator(path)) {
    if (entry.is_regular_file() &&
        (extension.empty() || entry.path().extension() == extension)) {
      files.insert(entry.path());
    }
  }
}

auto fingerprints() -> Json {
  std::set<fs::path> files;
  for (const std::string_view extension : {".c", ".cpp", ".h", ".hpp"}) {
    collect_files(files, root() / "vendor", extension);
  }
  collect_files(files, root() / "vendor" / "tables", ".inc");
  collect_files(files, directory(), ".cpp");
  for (const fs::path &path : {
           root() / "tests" / "support" / "measurement.hpp",
           root() / "cmake" / "Benchmarks.cmake",
           root() / "cmake" / "Compiler.cmake",
           root() / "cmake" / "Vendors.cmake",
           root() / "src" / "common" / "pthash_windefs.h",
           root() / "tests" / "bench" / "benchmark_commands.h",
           root() / "tests" / "support" / "benchmark_context.h",
           root() / "tests" / "support" / "benchmark_context.cpp",
           root() / "tests" / "support" / "benchmark_inputs.h",
           root() / "tests" / "support" / "benchmark_inputs.cpp",
           root() / "tests" / "support" / "json.h",
           root() / "tests" / "support" / "json.cpp",
           root() / "tests" / "support" / "log_timings.h",
           root() / "tests" / "support" / "log_timings.cpp",
           root() / "tests" / "support" / "measured_process.h",
           root() / "tests" / "support" / "measured_process.cpp",
           root() / "tests" / "support" / "sequence_files.h",
           root() / "tests" / "support" / "sequence_files.cpp",
           root() / "tests" / "support" / "display_format.h",
           root() / "src" / "common" / "json_writer.h",
           root() / "src" / "archive" / "sha256.cpp",
           root() / "src" / "archive" / "sha256.h",
       }) {
    require(fs::is_regular_file(path),
            "Missing benchmark source: " + path.string());
    files.insert(path);
  }
  Json result = Json::object();
  for (const fs::path &path : files) {
    result.set(fs::relative(path, root()).generic_string(),
               spring::sha256_to_hex(spring::sha256_file(path.string())));
  }
  return result;
}

void replace_all(std::string &text, const std::string &from,
                 const std::string &to) {
  if (from.empty()) {
    return;
  }
  std::size_t position = 0;
  while ((position = text.find(from, position)) != std::string::npos) {
    text.replace(position, from.size(), to);
    position += to.size();
  }
}

auto compile_commands(const fs::path &build_dir) -> Json {
  const fs::path path = build_dir / "compile_commands.json";
  Json::Array commands;
  if (!fs::exists(path)) {
    return Json(std::move(commands));
  }
  const Json document = Json::parse(read_file(path));
  for (const Json &entry : document.items()) {
    std::string command = entry.at("command").string();
    for (const auto &[original, replacement] :
         std::array<std::pair<fs::path, std::string>, 3>{
             std::pair{build_dir, "<BUILD>"},
             std::pair{root(), "<REPO>"},
             std::pair{fs::path(spring::bench::env_or(
#ifdef _WIN32
                           "USERPROFILE",
#else
                           "HOME",
#endif
                           "")),
                       "<HOME>"},
         }) {
      replace_all(command, original.string(), replacement);
      replace_all(command, original.generic_string(), replacement);
    }
    Json item = Json::object();
    item.set("source",
             fs::relative(fs::absolute(entry.at("file").string()), root())
                 .generic_string())
        .set("command", command);
    commands.push_back(std::move(item));
  }
  return Json(std::move(commands));
}

auto metadata(const fs::path &build_dir) -> Json {
  const auto cache = cache_values(build_dir);
  const auto host = host_info();
  Json cmake = Json::object();
  for (const std::string key : {
           "CMAKE_BUILD_TYPE",
           "CMAKE_GENERATOR",
           "CMAKE_C_FLAGS",
           "CMAKE_CXX_FLAGS",
           "CMAKE_C_FLAGS_RELEASE",
           "CMAKE_CXX_FLAGS_RELEASE",
           "spring_optimize_for_native",
           "spring_optimize_for_portability",
           "SPRING_ENABLE_IPO",
           "SPRING_STATIC_RUNTIMES",
       }) {
    if (const auto found = cache.find(key); found != cache.end()) {
      cmake.set(key, found->second);
    }
  }
  Json result = Json::object();
  result.set("utc", utc_now())
      .set("os", host.at(0))
      .set("machine", host.at(1))
      .set("processor", host.at(2))
      .set("runner", "C++")
      .set("compiler", compiler_info(build_dir))
      .set("cmake", std::move(cmake))
      .set("compile_commands", compile_commands(build_dir))
      .set("sha256", fingerprints());
  return result;
}

auto close_enough(double actual, double expected) -> bool {
  return std::isfinite(actual) && std::isfinite(expected) &&
         std::abs(actual - expected) <=
             kTolerance * std::max(std::abs(actual), std::abs(expected));
}

void validate_case(const Json &row, const std::string &library,
                   const Options &options) {
  require(row.at("library").string() == library &&
              !row.at("case").string().empty(),
          library + ": invalid case identity");
  require(!row.at("unit").string().empty(),
          library + ": missing throughput unit");
  const auto &samples = row.at("samples").items();
  require(samples.size() == static_cast<std::size_t>(options.samples),
          library + ": incorrect sample count");
  const double work = row.at("work_per_iteration").number();
  require(std::isfinite(work) && work > 0, library + ": invalid work count");
  std::vector<double> rates;
  for (const Json &sample : samples) {
    const double seconds = sample.at("seconds").number();
    const auto iterations = sample.at("iterations").integer();
    const double rate = sample.at("rate").number();
    require(iterations >= 1 && std::isfinite(seconds) &&
                seconds >= options.seconds && seconds > 0 &&
                std::isfinite(rate) && rate > 0,
            library + ": invalid measurement");
    require(
        close_enough(rate, work * static_cast<double>(iterations) / seconds),
        library + ": inconsistent throughput");
    rates.push_back(rate);
  }
  std::ranges::sort(rates);
  const std::size_t middle = rates.size() / 2;
  const double median = rates.size() % 2 == 0
                            ? (rates.at(middle - 1) + rates.at(middle)) / 2
                            : rates.at(middle);
  require(close_enough(row.at("min_rate").number(), rates.front()) &&
              close_enough(row.at("max_rate").number(), rates.back()) &&
              close_enough(row.at("median_rate").number(), median),
          library + ": inconsistent summary rates");
}

struct BaselineCase {
  BaselineCase(std::string case_unit, double case_rate)
      : unit(std::move(case_unit)), rate(case_rate) {}

  std::string unit;
  double rate;
};
using Baseline = std::map<std::string, std::map<std::string, BaselineCase>>;

auto load_baseline(const Options &options) -> Baseline {
  if (!fs::exists(options.baseline)) {
    require(options.update_baseline,
            "Baseline does not exist: " + options.baseline.string());
    std::cout << "No baseline exists yet; a complete run will create it.\n";
    return {};
  }
  const Json document = Json::parse(read_file(options.baseline));
  require(document.at("status").string() == "complete",
          "Baseline must have complete status.");
  if (document.at("parameters").at("size_bytes").integer() != options.size) {
    std::cerr << "Warning: input size differs from the baseline; comparisons "
                 "may not be meaningful.\n";
  }
  Baseline baseline;
  for (const Json &library : document.at("libraries").items()) {
    const std::string &name = library.at("library").string();
    auto [entry, inserted] = baseline.emplace(name, Baseline::mapped_type{});
    require(inserted && !name.empty(),
            "Invalid or duplicate baseline library.");
    for (const Json &row : library.at("cases").items()) {
      const std::string &case_name = row.at("case").string();
      const std::string &unit = row.at("unit").string();
      const double rate = row.at("median_rate").number();
      require(row.at("library").string() == name && !case_name.empty() &&
                  !unit.empty() && std::isfinite(rate) && rate > 0,
              "Invalid baseline case in " + name);
      require(entry->second.emplace(case_name, BaselineCase{unit, rate}).second,
              "Duplicate baseline case in " + name);
    }
  }
  return baseline;
}

void print_comparison(const Json &row, const std::string &library,
                      const Baseline &baseline) {
  const std::string &name = row.at("case").string();
  const std::string &unit = row.at("unit").string();
  const double rate = row.at("median_rate").number();
  std::cout << "  " << name << ": " << std::fixed << std::setprecision(3)
            << rate << ' ' << unit;
  const auto group = baseline.find(library);
  if (group == baseline.end()) {
    std::cout << " (no baseline)\n";
    return;
  }
  const auto previous = group->second.find(name);
  if (previous == group->second.end()) {
    std::cout << " (no baseline)\n";
    return;
  }
  if (previous->second.unit != unit) {
    std::cout << " (baseline unit differs: " << previous->second.unit << ")\n";
    return;
  }
  const double difference = ((rate / previous->second.rate) - 1.0) * 100.0;
  std::cout << " (baseline " << previous->second.rate << ' ' << unit << ", "
            << std::showpos << std::setprecision(2) << difference << "%)"
            << std::noshowpos << '\n';
}

class TemporaryStderr {
public:
  explicit TemporaryStderr(const fs::path &parent = fs::temp_directory_path()) {
    std::random_device random;
    for (int attempt = 0; attempt < kMaxTempAttempts; ++attempt) {
      path_ = parent / ("spring-vendor-bench-" + std::to_string(random()) +
                        "-" + std::to_string(attempt));
      std::error_code error;
      if (fs::create_directory(path_, error)) {
        return;
      }
      if (error) {
        throw fs::filesystem_error("Cannot create benchmark temp directory",
                                   path_, error);
      }
    }
    throw std::runtime_error("Cannot select a benchmark temp directory.");
  }
  TemporaryStderr(const TemporaryStderr &) = delete;
  auto operator=(const TemporaryStderr &) -> TemporaryStderr & = delete;
  TemporaryStderr(TemporaryStderr &&) = delete;
  auto operator=(TemporaryStderr &&) -> TemporaryStderr & = delete;
  ~TemporaryStderr() {
    try {
      std::error_code error;
      fs::remove(file(), error);
      if (error) {
        std::cerr << "Cannot remove " << file() << ": " << error.message()
                  << '\n';
      }
      fs::remove(path_, error);
      if (error) {
        std::cerr << "Cannot remove " << path_ << ": " << error.message()
                  << '\n';
      }
    } catch (...) {
      static_cast<void>(
          std::fputs("Cannot remove benchmark temporary files.\n", stderr));
    }
  }
  [[nodiscard]] auto file() const -> fs::path { return path_ / "stderr.txt"; }

private:
  fs::path path_;
};

void print_stderr(const fs::path &path) {
  if (fs::exists(path)) {
    std::cerr << read_file(path) << std::flush;
  }
}

auto elapsed(Clock::time_point start) -> double {
  return std::chrono::duration<double>(Clock::now() - start).count();
}

auto precise_number(double value) -> std::string {
  std::ostringstream text;
  text << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
  return text.str();
}

void measure(const Options &options) {
  const Baseline baseline = load_baseline(options);
  Json::Array names;
  for (const auto &name : options.libraries) {
    names.emplace_back(name);
  }
  Json parameters = Json::object();
  parameters.set("libraries", std::move(names))
      .set("seconds", options.seconds)
      .set("samples", options.samples)
      .set("size_bytes", options.size)
      .set("budget_seconds", options.budget)
      .set("timed_workers", 1);
  Json::Array libraries;
  Json results = Json::object();
  results.set("schema_version", 1)
      .set("status", "running")
      .set("metadata", metadata(SPRING_VENDOR_BENCH_BUILD_DIR))
      .set("parameters", std::move(parameters))
      .set("libraries", libraries);
  constexpr int kPrecision = std::numeric_limits<double>::max_digits10;
  if (!options.output.empty()) {
    results.save(options.output, kPrecision);
  }
  const auto start = Clock::now();
  try {
    const TemporaryStderr stderr_file;
    for (const auto &library : options.libraries) {
      const double remaining = options.budget - elapsed(start);
      require(remaining > 0, "Total benchmark run budget exhausted.");
      const fs::path binary = SPRING_VENDOR_BENCH_EXECUTABLE;
      std::cout << "Measuring " << library << " ...\n" << std::flush;
      RunOptions run_options;
      run_options.echo = false;
      run_options.timeout_seconds = remaining;
      run_options.stderr_path = stderr_file.file();
      spring::bench::CommandMetrics completed;
      try {
        completed = run_process(
            {
                binary.string(),
                library,
                "--seconds",
                precise_number(options.seconds),
                "--samples",
                std::to_string(options.samples),
                "--size",
                std::to_string(options.size),
            },
            run_options);
      } catch (const CommandError &error) {
        std::cerr << error.output();
        print_stderr(stderr_file.file());
        throw;
      }
      print_stderr(stderr_file.file());
      std::istringstream output(completed.output);
      std::string line;
      Json::Array cases;
      std::set<std::string> case_names;
      while (std::getline(output, line)) {
        if (line.empty()) {
          continue;
        }
        Json row = Json::parse(line);
        validate_case(row, library, options);
        require(case_names.insert(row.at("case").string()).second,
                library + ": duplicate case names");
        cases.push_back(std::move(row));
      }
      require(!cases.empty(), library + ": no measurements produced");
      for (const Json &row : cases) {
        print_comparison(row, library, baseline);
      }
      Json result = Json::object();
      result.set("library", library)
          .set("wall_seconds", completed.elapsed_seconds)
          .set("cases", std::move(cases));
      libraries.push_back(std::move(result));
      results.set("libraries", libraries);
      if (!options.output.empty()) {
        results.save(options.output, kPrecision);
      }
    }
  } catch (const std::exception &error) {
    results.set("status", "failed").set("error", error.what());
    if (!options.output.empty()) {
      try {
        results.save(options.output, kPrecision);
      } catch (const std::exception &save_error) {
        throw std::runtime_error(
            std::string(error.what()) +
            "; cannot save failure report: " + save_error.what());
      }
    }
    throw;
  }
  results.set("status", "complete").set("run_seconds", elapsed(start));
  if (!options.output.empty()) {
    results.save(options.output, kPrecision);
    std::cout << "Saved " << options.output.string() << '\n';
  }
  if (options.update_baseline) {
    fs::create_directories(options.baseline.parent_path());
    const TemporaryStderr temporary(options.baseline.parent_path());
    results.save(temporary.file(), kPrecision);
    fs::rename(temporary.file(), options.baseline);
    std::cout << "Updated baseline " << options.baseline.string() << '\n';
  }
}

} // namespace

auto spring::bench::run_vendor(const std::vector<std::string> &args) -> int {
  if (args.size() == 1 && args.front() == "--help") {
    usage(std::cout);
    return 0;
  }
  measure(parse_options(args));
  return 0;
}
