#include "command_runner.h"
#include "compile_database.h"
#include "executable.h"
#include "lint_cache.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace tidy = spring::dev::tidy;
const fs::path kRoot = fs::path(SPRING_DEV_ROOT_DIR);
constexpr std::string_view kChecks =
    "*,-fuchsia-*,-zircon-*,-llvmlibc-*,-altera-*,-abseil-*"
    ",-llvm-prefer-static-over-anonymous-namespace"
    ",-llvm-header-guard,-clang-analyzer-optin.core.EnumCastOutOfRange";

const std::map<std::string, std::vector<std::string>> kExclusions = {
    {"vendor/libdeflate.c",
     {"clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling"}},
    {"vendor/libsais.c",
     {"clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling"}},
    {"vendor/zlib.c",
     {"bugprone-easily-swappable-parameters", "bugprone-reserved-identifier",
      "cert-dcl37-c", "cert-dcl51-cpp"}},
    {"vendor/libbsc.cpp", {"bugprone-easily-swappable-parameters"}},
    {"vendor/xxhash.h", {"bugprone-easily-swappable-parameters"}},
    {"src/resource/memory_budget_operators.cpp",
     {"readability-inconsistent-declaration-parameter-name"}},
    {"tests/support/doctest/doctest.h",
     {"bugprone-empty-catch",
      "bugprone-invalid-enum-default-initialization",
      "bugprone-macro-parentheses",
      "bugprone-signed-bitwise",
      "cppcoreguidelines-avoid-c-arrays",
      "cppcoreguidelines-avoid-non-const-global-variables",
      "cppcoreguidelines-explicit-constructor",
      "cppcoreguidelines-macro-usage",
      "cppcoreguidelines-missing-std-forward",
      "cppcoreguidelines-non-private-member-variables-in-classes",
      "cppcoreguidelines-owning-memory",
      "cppcoreguidelines-pro-type-const-cast",
      "cppcoreguidelines-pro-type-reinterpret-cast",
      "cppcoreguidelines-pro-type-union-access",
      "cppcoreguidelines-rvalue-reference-param-not-moved",
      "cppcoreguidelines-use-enum-class",
      "google-build-using-namespace",
      "google-explicit-constructor",
      "google-readability-namespace-comments",
      "google-runtime-float",
      "google-runtime-int",
      "llvm-namespace-comment",
      "misc-explicit-constructor",
      "misc-non-private-member-variables-in-classes",
      "misc-static-initialization-cycle",
      "modernize-avoid-c-arrays",
      "modernize-type-traits",
      "modernize-use-constraints",
      "modernize-use-trailing-return-type",
      "performance-enum-size",
      "readability-identifier-length",
      "readability-named-parameter",
      "readability-redundant-typename"}}};

const std::vector<std::string> kIncludes = {
    "src",
    "src/app",
    "src/assays",
    "src/archive",
    "src/archive/inspection",
    "src/common",
    "src/compression",
    "src/compression/workflow",
    "src/compression/workflow/storage",
    "src/compression/workflow/grouped_lanes",
    "src/concurrency",
    "src/decompression",
    "src/decompression/workflow",
    "src/encode",
    "src/preprocess",
    "src/reorder",
    "src/resource",
    "include",
    "vendor"};

struct Options {
  fs::path build_dir = kRoot / "out" / "build";
  std::optional<std::string> header_language;
  bool no_cache = false;
  bool include_headers = false;
  std::vector<fs::path> targets;
};

auto lower(std::string text) -> std::string {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return text;
}

auto trim(std::string text) -> std::string {
  const auto nonspace = [](unsigned char ch) { return std::isspace(ch) == 0; };
  const auto begin = std::find_if(text.begin(), text.end(), nonspace);
  const auto end = std::find_if(text.rbegin(), text.rend(), nonspace).base();
  return begin < end ? std::string(begin, end) : "";
}

auto lines(const std::string &text) -> std::vector<std::string> {
  std::vector<std::string> result;
  std::istringstream input(text);
  for (std::string line; std::getline(input, line);) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    result.push_back(std::move(line));
  }
  return result;
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  std::string text{std::istreambuf_iterator<char>(input),
                   std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  return text;
}

auto parse_args(int argc, char **argv) -> Options {
  Options options;
  bool positional = false;
  for (int index = 1; index < argc; ++index) {
    const std::string arg(argv[index]);
    if (!positional && (arg == "--help" || arg == "-h")) {
      std::cout
          << "Usage: spring-clang-tidy [--build-dir DIR] "
             "[--header-language c|c++] [--include-headers] [--no-cache] "
             "[TARGET ...]\n"
             "  -b, --build-dir DIR       Build directory containing "
             "compile_commands.json\n"
             "  --header-language c|c++   Override standalone header language\n"
             "  --include-headers          Include headers in directory scans\n"
             "  --no-cache                 Check every file without cache "
             "reuse\n"
             "  TARGET                    Files or directories (default: src "
             "and vendor)\n"
             "Set SPRING_LINT_JOBS to the desired worker count.\n";
      std::exit(0);
    }
    if (!positional && arg == "--") {
      positional = true;
      continue;
    }
    if (!positional && arg == "--no-cache") {
      options.no_cache = true;
      continue;
    }
    if (!positional && arg == "--include-headers") {
      options.include_headers = true;
      continue;
    }
    const auto equals = arg.find('=');
    const auto name = arg.substr(0, equals);
    if (!positional && (name == "--build-dir" || name == "-b" ||
                        name == "--header-language")) {
      std::string value;
      if (equals != std::string::npos) {
        value = arg.substr(equals + 1);
      } else if (index + 1 < argc) {
        value = argv[++index];
      } else {
        throw std::runtime_error("Missing value for " + name);
      }
      if (name == "--header-language") {
        if (value != "c" && value != "c++") {
          throw std::runtime_error("--header-language must be c or c++");
        }
        options.header_language = value;
      } else {
        options.build_dir = value;
      }
    } else if (!positional && arg.starts_with('-')) {
      throw std::runtime_error("Invalid argument: " + arg);
    } else {
      options.targets.emplace_back(arg);
    }
  }
  options.build_dir = fs::weakly_canonical(fs::absolute(options.build_dir));
  if (options.targets.empty()) {
    options.targets = {kRoot / "src", kRoot / "vendor"};
  }
  return options;
}

auto required_command(const std::vector<std::string> &names,
                      const std::string &description) -> fs::path {
  for (const auto &name : names) {
    if (const auto command = spring::dev::find_executable(name)) {
      return *command;
    }
  }
  throw std::runtime_error("Missing required command: " + description);
}

auto jobs_count() -> unsigned int {
  if (const char *requested = std::getenv("SPRING_LINT_JOBS");
      requested != nullptr && *requested != '\0') {
    const std::string value(requested);
    unsigned int count = 0;
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), count);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
        count == 0) {
      throw std::runtime_error("SPRING_LINT_JOBS must be a positive integer");
    }
    return count;
  }
  const auto cpu = std::thread::hardware_concurrency();
  return cpu > 1 ? cpu - 1 : 1;
}

auto source_kind(const fs::path &path) -> int {
  const auto extension = lower(path.extension().string());
  if (extension == ".py")
    return 2;
  if (extension == ".c" || extension == ".cc" || extension == ".cpp" ||
      extension == ".cxx" || extension == ".h" || extension == ".hh" ||
      extension == ".hpp" || extension == ".hxx")
    return 1;
  return 0;
}

struct Sources {
  std::vector<fs::path> cpp;
  std::vector<fs::path> python;
};

auto collect_sources(const std::vector<fs::path> &targets, bool include_headers)
    -> Sources {
  std::set<fs::path> cpp;
  std::set<fs::path> python;
  for (const auto &target : targets) {
    const auto path =
        fs::weakly_canonical(target.is_absolute() ? target : kRoot / target);
    if (fs::is_directory(path)) {
      for (fs::recursive_directory_iterator it(path), end; it != end; ++it) {
        if (!it->is_regular_file())
          continue;
        const auto file = it->path();
        const auto kind = source_kind(file);
        const auto ext = lower(file.extension().string());
        const auto generated =
            std::any_of(file.begin(), file.end(),
                        [](const auto &part) { return part == "CMakeFiles"; });
        if (kind == 1 && !generated &&
            (include_headers || ext == ".c" || ext == ".cc" || ext == ".cpp" ||
             ext == ".cxx")) {
          cpp.insert(fs::weakly_canonical(it->path()));
        } else if (kind == 2) {
          python.insert(fs::weakly_canonical(it->path()));
        }
      }
    } else if (fs::is_regular_file(path)) {
      if (source_kind(path) == 1)
        cpp.insert(path);
      if (source_kind(path) == 2)
        python.insert(path);
    }
  }
  return {{cpp.begin(), cpp.end()}, {python.begin(), python.end()}};
}

auto discover_system_includes(tidy::CommandRunner &runner)
    -> std::vector<std::string> {
  for (const auto *name : {"clang++", "g++", "c++"}) {
    const auto compiler = spring::dev::find_executable(name);
    if (!compiler)
      continue;
    const auto process =
        runner.run({compiler->string(), "-E", "-x", "c++", "-", "-v"}, true);
    std::vector<std::string> includes;
    bool capture = false;
    for (const auto &line : lines(process.stderr_text)) {
      if (line.find("#include <...> search starts here:") !=
          std::string::npos) {
        capture = true;
        continue;
      }
      if (line.find("End of search list.") != std::string::npos)
        break;
      if (!capture)
        continue;
      const auto directory = trim(line);
      auto normalized = lower(directory);
      std::replace(normalized.begin(), normalized.end(), '\\', '/');
      if (directory.empty() || directory.front() == '(' ||
          !fs::is_directory(directory) ||
          (normalized.find("/lib/clang/") != std::string::npos &&
           normalized.ends_with("/include")) ||
          std::regex_search(normalized, std::regex("/lib/gcc/.*/include$"))) {
        continue;
      }
      includes.push_back(directory);
    }
    if (!includes.empty())
      return includes;
  }
  std::vector<std::string> includes;
  if (const char *value = std::getenv("INCLUDE")) {
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::istringstream input(value);
    for (std::string part; std::getline(input, part, separator);) {
      part = trim(part);
      if (!part.empty() && fs::is_directory(part))
        includes.push_back(part);
    }
  }
  return includes;
}

auto host_arch() -> std::string {
  std::string arch;
  if (const char *value = std::getenv("PROCESSOR_ARCHITECTURE"))
    arch = lower(value);
  if (arch.empty()) {
#if defined(__aarch64__) || defined(_M_ARM64)
    arch = "aarch64";
#elif defined(__i386__) || defined(_M_IX86)
    arch = "i686";
#else
    arch = "x86_64";
#endif
  }
  if (arch == "arm64" || arch == "aarch64")
    return "aarch64";
  if (arch == "x86" || arch == "i386" || arch == "i686")
    return "i686";
  return "x86_64";
}

auto common_args(tidy::CommandRunner &runner, bool clang_cl)
    -> std::vector<std::string> {
  std::vector<std::string> args{"-quiet", "-checks=" + std::string(kChecks),
                                "-warnings-as-errors=*", "-header-filter=^$",
                                "--system-headers=false"};
  if (fs::is_regular_file(kRoot / ".clang-tidy")) {
    args.push_back("--config-file=" + (kRoot / ".clang-tidy").string());
  }
  const auto arch = host_arch();
#ifdef _WIN32
  const auto includes = discover_system_includes(runner);
  const bool msvc =
      clang_cl ||
      std::any_of(includes.begin(), includes.end(), [](const auto &directory) {
        return lower(directory).find("msvc") != std::string::npos;
      });
  args.push_back("--extra-arg-before=--target=" + arch +
                 (msvc ? "-pc-windows-msvc" : "-w64-windows-gnu"));
  args.push_back("--extra-arg=-w");
  args.push_back("--extra-arg=-fconstexpr-steps=4194304");
  if (msvc) {
    const auto defines =
        arch == "aarch64"
            ? std::vector<std::string>{"_WIN64", "_ARM64_", "WIN32"}
            : std::vector<std::string>{"_WIN64", "_M_X64", "_AMD64_", "WIN32"};
    for (const auto &value : defines)
      args.push_back("--extra-arg=-D" + value);
  }
  for (const auto &directory : includes) {
    if (msvc) {
      args.insert(args.end(),
                  {"--extra-arg=-Xclang", "--extra-arg=-internal-isystem",
                   "--extra-arg=-Xclang", "--extra-arg=" + directory});
    } else {
      args.insert(args.end(),
                  {"--extra-arg=-isystem", "--extra-arg=" + directory});
    }
  }
  auto clangxx = spring::dev::find_executable("clang++");
  if (!clangxx)
    clangxx = spring::dev::find_executable("clang");
  if (clangxx &&
      lower(clangxx->generic_string()).find("clang64") != std::string::npos) {
    const auto libcxx =
        clangxx->parent_path().parent_path() / "include" / "c++" / "v1";
    if (fs::is_directory(libcxx)) {
      args.insert(args.end(), {"--extra-arg-before=-isystem",
                               "--extra-arg-before=" + libcxx.string()});
    }
  }
#elif defined(__APPLE__)
  static_cast<void>(clang_cl);
  std::string sdk;
  if (const char *value = std::getenv("SDKROOT"))
    sdk = value;
  const auto xcrun = spring::dev::find_executable("xcrun");
  if (xcrun && sdk.empty()) {
    sdk =
        trim(runner.run({xcrun->string(), "--sdk", "macosx", "--show-sdk-path"})
                 .stdout_text);
  }
  args.insert(args.end(),
              {"--extra-arg=-w", "--extra-arg=-fconstexpr-steps=4194304"});
  if (!sdk.empty()) {
    args.insert(args.end(),
                {"--extra-arg-before=-isysroot", "--extra-arg-before=" + sdk,
                 "--extra-arg-before=-stdlib=libc++"});
  }
  if (xcrun) {
    const auto compiler = trim(
        runner.run({xcrun->string(), "--sdk", "macosx", "--find", "clang++"})
            .stdout_text);
    const auto dir = fs::path(compiler).parent_path().parent_path() /
                     "include" / "c++" / "v1";
    if (!compiler.empty() && fs::is_directory(dir)) {
      args.insert(args.end(), {"--extra-arg-before=-isystem",
                               "--extra-arg-before=" + dir.string()});
    }
  }
#else
  static_cast<void>(clang_cl);
  std::string gcc_toolchain;
  if (const auto gcc = spring::dev::find_executable("g++")) {
    const auto libgcc = trim(
        runner.run({gcc->string(), "-print-libgcc-file-name"}).stdout_text);
    if (!libgcc.empty()) {
      gcc_toolchain =
          fs::weakly_canonical(libgcc).parent_path().parent_path().string();
    }
  }
  std::string resource;
  for (const auto *name :
       {"clang++", "clang++-18", "clang++-17", "clang++-16"}) {
    if (const auto clang = spring::dev::find_executable(name)) {
      const auto dir = trim(
          runner.run({clang->string(), "-print-resource-dir"}).stdout_text);
      if (!dir.empty())
        resource = (fs::path(dir) / "include").string();
      break;
    }
  }
  if (!gcc_toolchain.empty()) {
    args.insert(args.begin() + 1,
                "--extra-arg-before=--gcc-toolchain=" + gcc_toolchain);
  }
  args.insert(args.end(),
              {"--extra-arg-before=--target=" + arch + "-linux-gnu",
               "--extra-arg=-isystem",
               "--extra-arg=" + (kRoot / "tests/support").string(),
               "--extra-arg=-w", "--extra-arg=-fconstexpr-steps=4194304",
               "--extra-arg=-D__malloc__(...)=__malloc__"});
  if (!resource.empty()) {
    args.insert(args.end(), {"--extra-arg-before=-isystem",
                             "--extra-arg-before=" + resource});
  }
  for (const auto &directory : discover_system_includes(runner)) {
    args.insert(args.end(),
                {"--extra-arg=-isystem", "--extra-arg=" + directory});
  }
#endif
  return args;
}

auto file_args(const std::vector<std::string> &common, const fs::path &path)
    -> std::vector<std::string> {
  auto relative = fs::relative(path, kRoot).generic_string();
  if (relative == ".." || relative.starts_with("../")) {
    throw std::runtime_error("Lint target is outside the repository: " +
                             path.string());
  }
  std::string checks(kChecks);
  if (const auto found = kExclusions.find(relative);
      found != kExclusions.end()) {
    for (const auto &item : found->second)
      checks += ",-" + item;
  }
  if (lower(path.extension().string()) == ".c") {
    checks += ",-bugprone-casting-through-void";
  }
  auto result = common;
  for (auto &arg : result) {
    if (arg.starts_with("-checks="))
      arg = "-checks=" + checks;
  }
  return result;
}

auto standalone_args(const fs::path &path,
                     const std::optional<std::string> &override)
    -> std::vector<std::string> {
  const auto suffix = lower(path.extension().string());
  std::string language = suffix == ".c" ? "c" : "c++";
  if (suffix == ".h" || suffix == ".hh" || suffix == ".hpp" ||
      suffix == ".hxx") {
    if (override) {
      language = *override;
    } else if (path == kRoot / "include/spring2.h" ||
               path == kRoot / "include/spring2/spring2.h" ||
               path == kRoot / "vendor/libbsc.h" ||
               path == kRoot / "vendor/xxhash.h" ||
               (suffix == ".h" &&
                fs::is_regular_file(fs::path(path).replace_extension(".c")))) {
      language = "c";
    }
  }
  return language == "c" ? std::vector<std::string>{"--driver-mode=gcc",
                                                    "-std=gnu11", "-x", "c"}
                         : std::vector<std::string>{"--driver-mode=g++",
                                                    "-std=c++20", "-x", "c++"};
}

auto compile_database_path(const fs::path &build, tidy::CommandRunner &runner)
    -> fs::path {
  if (!fs::exists(build)) {
    throw std::runtime_error("Expected build directory at " + build.string() +
                             "\nConfigure SPRING2 first.");
  }
  const auto local = build / "compile_commands.json";
  const auto workspace = kRoot / "out/clangd/compile_commands.json";
  if (!fs::exists(local) && !fs::exists(workspace)) {
    if (!fs::exists(build / "CMakeCache.txt")) {
      throw std::runtime_error("compile_commands.json not found and build dir "
                               "has no CMakeCache.txt.");
    }
    std::cerr << "compile_commands.json not found; re-running CMake configure "
                 "in-place "
                 "with export enabled (preserving the existing generator)...\n";
    const auto cmake = required_command({"cmake"}, "cmake");
    const auto result =
        runner.run({cmake.string(), "-S", kRoot.string(), "-B", build.string(),
                    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"});
    std::cout << result.stdout_text;
    std::cerr << result.stderr_text;
    if (result.status != 0)
      throw std::runtime_error("CMake configuration failed.");
  }
  if (fs::exists(local))
    return local;
  if (fs::exists(workspace))
    return workspace;
  throw std::runtime_error("Expected compilation database at " +
                           workspace.string());
}

struct JobResult {
  std::string label;
  int status = 0;
  std::vector<std::string> output;
  bool cached = false;
};

auto run_command(tidy::CommandRunner &runner, const tidy::LintJob &job,
                 const std::vector<std::string> &command) -> JobResult {
  const auto result = runner.run(command);
  JobResult output{job.label, result.status, {}, false};
  const std::regex summary(
      R"(^[0-9]+ warnings? generated\.$|^[0-9]+ warnings? and [0-9]+ errors? generated\.$)");
  const std::regex processing(
      R"(^\[[0-9]+/[0-9]+\] \([0-9]+/[0-9]+\) Processing file .+\.)");
  for (const auto &text : {result.stdout_text, result.stderr_text}) {
    for (auto line : lines(text)) {
      if (!line.empty() && !std::regex_match(line, summary) &&
          !std::regex_search(line, processing))
        output.output.push_back(std::move(line));
    }
  }
  return output;
}

auto run_job(tidy::CommandRunner &runner, const tidy::LintJob &job,
             const std::optional<tidy::LintCache> &cache) -> JobResult {
  if (!cache || !job.cacheable)
    return run_command(runner, job, job.command);
  const auto key = cache->key_for(job);
  if (cache->is_fresh(key))
    return {job.label, 0, {}, true};
  const auto path = cache->dependency_path(key);
  fs::remove(path);
  auto command = job.command;
  const auto flags = tidy::dependency_tracking_args(path, job.clang_cl);
  command.insert(command.begin() + 1, flags.begin(), flags.end());
  auto result = run_command(runner, job, command);
  const std::regex unsupported(
      R"(dependency-file|-MT\b|-MD\b|-sys-header-deps|unknown argument)");
  if (result.status != 0 &&
      std::any_of(result.output.begin(), result.output.end(),
                  [&](const auto &line) {
                    return std::regex_search(line, unsupported);
                  })) {
    std::cerr << "Warning: dependency tracking flags were rejected; rerunning "
                 "without cache.\n";
    result = run_command(runner, job, job.command);
  } else if (result.status == 0 && result.output.empty()) {
    cache->record(key);
  }
  fs::remove(path);
  return result;
}

auto run_jobs(tidy::CommandRunner &runner,
              const std::vector<tidy::LintJob> &jobs, unsigned int workers,
              const std::optional<tidy::LintCache> &cache) -> int {
  if (jobs.empty())
    return 0;
  std::atomic<std::size_t> next{0};
  std::mutex mutex;
  std::exception_ptr failure;
  std::size_t processed = 0;
  std::size_t reused = 0;
  int status = 0;
  const auto work = [&] {
    for (;;) {
      const auto index = next.fetch_add(1);
      if (index >= jobs.size())
        return;
      try {
        const auto result = run_job(runner, jobs[index], cache);
        std::lock_guard lock(mutex);
        ++processed;
        reused += result.cached ? 1 : 0;
        std::cout << processed << '/' << jobs.size() << " files checked "
                  << (processed * 100 / jobs.size()) << "% done\n";
        if (!result.output.empty()) {
          std::cout << "Diagnostics for " << result.label << ":\n";
          for (const auto &line : result.output)
            std::cout << line << '\n';
        }
        if (result.status != 0)
          status = 1;
      } catch (...) {
        std::lock_guard lock(mutex);
        if (!failure)
          failure = std::current_exception();
        return;
      }
    }
  };
  std::vector<std::thread> threads;
  const auto count = std::min<std::size_t>(workers, jobs.size());
  for (std::size_t index = 0; index < count; ++index)
    threads.emplace_back(work);
  for (auto &thread : threads)
    thread.join();
  if (failure)
    std::rethrow_exception(failure);
  if (cache) {
    std::cout << "Reused unchanged clean results for " << reused << '/'
              << jobs.size() << " files.\n";
  }
  return status;
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    const auto options = parse_args(argc, argv);
    fs::current_path(kRoot);
    const auto clang = required_command(
        {"clang-tidy", "clang-tidy-18", "clang-tidy-17", "clang-tidy-16"},
        "clang-tidy");
    const auto count = jobs_count();
    const auto sources =
        collect_sources(options.targets, options.include_headers);
    if (sources.cpp.empty() && sources.python.empty()) {
      std::cout << "No C/C++ or Python source files found to lint.\n";
      return 0;
    }
    tidy::CommandRunner runner;
    bool clang_cl = false;
    const auto build_db = options.build_dir / "compile_commands.json";
    if (fs::exists(build_db)) {
      clang_cl = tidy::compile_database_uses_clang_cl(
          tidy::read_compile_database(build_db));
    }
    const auto common = common_args(runner, clang_cl);
    const auto checks =
        runner.run({clang.string(), "--list-checks", "-checks=*"});
    if (checks.status != 0) {
      throw std::runtime_error("Failed to query checks from " + clang.string() +
                               ": " + trim(checks.stderr_text));
    }
    std::vector<fs::path> matched;
    std::vector<fs::path> standalone;
    std::map<std::string, std::string> fingerprints;
    const auto db_dir = options.build_dir / "tidy_db";
    if (!sources.cpp.empty()) {
      const auto source = compile_database_path(options.build_dir, runner);
      if (fs::exists(build_db)) {
        clang_cl = tidy::compile_database_uses_clang_cl(
            tidy::read_compile_database(build_db));
      }
      auto database =
          tidy::sanitize_compile_database(tidy::read_compile_database(source));
      fs::create_directories(db_dir);
      database.entries.save(db_dir / "compile_commands.json");
      fingerprints = std::move(database.fingerprints);
      for (const auto &path : sources.cpp) {
        (fingerprints.count(tidy::normalize_path(path)) != 0 ? matched
                                                             : standalone)
            .push_back(path);
      }
      if (matched.empty() && !standalone.empty()) {
        std::cerr << "No files matched compile_commands.json; using standalone "
                     "clang-tidy driver flags for unmatched sources.\n";
      }
    }
    std::vector<tidy::LintJob> jobs;
    for (const auto &path : matched) {
      auto command = std::vector<std::string>{clang.string()};
      const auto args = file_args(common, path);
      command.insert(command.end(), args.begin(), args.end());
      for (const auto &include : kIncludes) {
        command.push_back("--extra-arg=-I" + (kRoot / include).string());
      }
      command.insert(command.end(), {"-p", db_dir.string(), path.string()});
      jobs.push_back(
          {"Running clang-tidy on compile-db file " + path.string() + ".",
           std::move(command), true,
           fingerprints.at(tidy::normalize_path(path)), clang_cl});
    }
    for (const auto &path : standalone) {
      auto command = std::vector<std::string>{clang.string()};
      const auto args = file_args(common, path);
      command.insert(command.end(), args.begin(), args.end());
      command.insert(command.end(), {path.string(), "--"});
      const auto driver = standalone_args(path, options.header_language);
      command.insert(command.end(), driver.begin(), driver.end());
      for (const auto &include : kIncludes)
        command.push_back("-I" + (kRoot / include).string());
      command.push_back("-I" + path.parent_path().string());
      jobs.push_back(
          {"Running clang-tidy on standalone file " + path.string() + ".",
           std::move(command), true, "", false});
    }
    if (!sources.python.empty()) {
      std::vector<std::string> python;
#ifdef _WIN32
      if (const auto launcher = spring::dev::find_executable("py")) {
        python = {launcher->string(), "-3"};
      } else {
        python = {required_command({"python", "python3"}, "python").string()};
      }
#else
      python = {required_command({"python3", "python"}, "python").string()};
#endif
      for (const auto &path : sources.python) {
        auto command = python;
        command.insert(command.end(), {"-m", "py_compile", path.string()});
        jobs.push_back({"Checking Python syntax in " + path.string() + ".",
                        std::move(command), false, "", false});
      }
    }
    std::optional<tidy::LintCache> cache;
    if (!options.no_cache) {
      const auto version =
          runner.run({clang.string(), "--version"}).stdout_text;
      const auto config = fs::is_regular_file(kRoot / ".clang-tidy")
                              ? read(kRoot / ".clang-tidy")
                              : "";
      cache.emplace(options.build_dir / "tidy_cache",
                    version + std::string("\0", 1) + config);
    }
    const int status = run_jobs(runner, jobs, count, cache);
    runner.close();
    return status;
  } catch (const std::exception &error) {
    std::cerr << "Error: " << error.what() << '\n';
    return 1;
  }
}
