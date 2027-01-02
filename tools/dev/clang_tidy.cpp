#include "command_runner.h"
#include "compile_database.h"
#include "environment.h"
#include "executable.h"
#include "lint_cache.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace tidy = spring::dev::tidy;
auto root() -> const fs::path & {
  static const fs::path path(SPRING_DEV_ROOT_DIR);
  return path;
}
constexpr std::string_view kChecks =
    "*,-fuchsia-*,-zircon-*,-llvmlibc-*,-altera-*,-abseil-*"
    ",-llvm-prefer-static-over-anonymous-namespace"
    ",-llvm-header-guard,-clang-analyzer-optin.core.EnumCastOutOfRange"
    ",-boost-use-ranges,-llvm-use-ranges";

auto exclusions() -> const std::map<std::string, std::vector<std::string>> & {
  static const std::map<std::string, std::vector<std::string>> values = {
      {
          "vendor/libdeflate.c",
          {
              "clang-analyzer-security.insecureAPI."
              "DeprecatedOrUnsafeBufferHandling",
          },
      },
      {
          "vendor/libsais.c",
          {
              "clang-analyzer-security.insecureAPI."
              "DeprecatedOrUnsafeBufferHandling",
          },
      },
      {
          "vendor/zlib.c",
          {
              "bugprone-easily-swappable-parameters",
              "bugprone-reserved-identifier",
              "cert-dcl37-c",
              "cert-dcl51-cpp",
          },
      },
      {"vendor/libbsc.cpp", {"bugprone-easily-swappable-parameters"}},
      {"vendor/xxhash.h", {"bugprone-easily-swappable-parameters"}},
      {
          "src/resource/memory_budget_operators.cpp",
          {"readability-inconsistent-declaration-parameter-name"},
      },
      {"tests/support/json.cpp", {"misc-no-recursion"}},
      {
          "tests/support/doctest/doctest.h",
          {
              "bugprone-empty-catch",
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
              "readability-redundant-typename",
          },
      },
  };
  return values;
}

auto project_includes() -> const std::vector<std::string> & {
  static const std::vector<std::string> values = {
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
      "vendor",
  };
  return values;
}

struct Options {
  fs::path build_dir = root() / "out" / "build";
  std::optional<std::string> header_language;
  bool no_cache = false;
  bool include_headers = false;
  bool help = false;
  std::vector<fs::path> targets;
};

auto lower(std::string text) -> std::string {
  std::ranges::transform(text, text.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return text;
}

auto trim(std::string text) -> std::string {
  const auto nonspace = [](unsigned char ch) { return std::isspace(ch) == 0; };
  const auto begin = std::ranges::find_if(text, nonspace);
  const auto end =
      std::ranges::find_if(text | std::views::reverse, nonspace).base();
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

auto parse_args(std::span<char *> arguments) -> Options {
  Options options;
  bool positional = false;
  auto current = arguments.begin();
  if (current != arguments.end()) {
    ++current;
  }
  while (current != arguments.end()) {
    const std::string arg(*current++);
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
      options.help = true;
      return options;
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
      } else if (current != arguments.end()) {
        value = *current++;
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
    options.targets = {root() / "src", root() / "vendor"};
  }
  return options;
}

auto required_command(const std::vector<std::string> &names,
                      const std::string &description) -> fs::path {
  std::optional<fs::path> command;
  if (std::ranges::any_of(names,
                          [&](const auto &name) {
                            command = spring::dev::find_executable(name);
                            return command.has_value();
                          }) &&
      command) {
    return *command;
  }
  throw std::runtime_error("Missing required command: " + description);
}

auto jobs_count() -> unsigned int {
  if (const auto requested =
          spring::read_environment_variable("SPRING_LINT_JOBS");
      requested && !requested->empty()) {
    const std::string &value = *requested;
    unsigned int count = 0;
    const auto *const end =
        std::next(value.data(), static_cast<std::ptrdiff_t>(value.size()));
    const auto result = std::from_chars(value.data(), end, count);
    if (result.ec != std::errc{} || result.ptr != end || count == 0) {
      throw std::runtime_error("SPRING_LINT_JOBS must be a positive integer");
    }
    return count;
  }
  const auto cpu = std::thread::hardware_concurrency();
  return cpu > 1 ? cpu - 1 : 1;
}

auto is_cpp_source(const fs::path &path) -> bool {
  const auto extension = lower(path.extension().string());
#ifdef __APPLE__
  if (extension == ".mm") {
    return true;
  }
#endif
  return extension == ".c" || extension == ".cc" || extension == ".cpp" ||
         extension == ".cxx" || extension == ".h" || extension == ".hh" ||
         extension == ".hpp" || extension == ".hxx";
}

auto collect_sources(const std::vector<fs::path> &targets, bool include_headers)
    -> std::vector<fs::path> {
  std::set<fs::path> cpp;
  for (const auto &target : targets) {
    const auto path =
        fs::weakly_canonical(target.is_absolute() ? target : root() / target);
    if (fs::is_directory(path)) {
      for (fs::recursive_directory_iterator it(path), end; it != end; ++it) {
        if (!it->is_regular_file()) {
          continue;
        }
        const auto file = it->path();
        const auto ext = lower(file.extension().string());
        const auto generated = std::ranges::any_of(
            file, [](const auto &part) { return part == "CMakeFiles"; });
        const bool source = ext == ".c" || ext == ".cc" || ext == ".cpp" ||
                            ext == ".cxx"
#ifdef __APPLE__
                            || ext == ".mm"
#endif
            ;
        if (is_cpp_source(file) && !generated && (include_headers || source)) {
          cpp.insert(fs::weakly_canonical(it->path()));
        }
      }
    } else if (fs::is_regular_file(path) && is_cpp_source(path)) {
      cpp.insert(path);
    }
  }
  return {cpp.begin(), cpp.end()};
}

#ifndef __APPLE__
auto discover_system_includes(const tidy::CommandRunner &runner)
    -> std::vector<std::string> {
  for (const auto *name : {"clang++", "g++", "c++"}) {
    const auto compiler = spring::dev::find_executable(name);
    if (!compiler) {
      continue;
    }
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
      if (line.find("End of search list.") != std::string::npos) {
        break;
      }
      if (!capture) {
        continue;
      }
      const auto directory = trim(line);
      auto normalized = lower(directory);
      std::ranges::replace(normalized, '\\', '/');
      if (directory.empty() || directory.front() == '(' ||
          !fs::is_directory(directory) ||
          (normalized.find("/lib/clang/") != std::string::npos &&
           normalized.ends_with("/include")) ||
          std::regex_search(normalized, std::regex("/lib/gcc/.*/include$"))) {
        continue;
      }
      includes.push_back(directory);
    }
    if (!includes.empty()) {
      return includes;
    }
  }
  std::vector<std::string> includes;
  if (const auto value = spring::read_environment_variable("INCLUDE")) {
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::istringstream input(*value);
    for (std::string part; std::getline(input, part, separator);) {
      part = trim(part);
      if (!part.empty() && fs::is_directory(part)) {
        includes.push_back(part);
      }
    }
  }
  return includes;
}
#endif

#ifndef __APPLE__
auto host_arch() -> std::string_view {
  std::string arch;
  if (const auto value =
          spring::read_environment_variable("PROCESSOR_ARCHITECTURE")) {
    arch = lower(*value);
  }
  if (arch.empty()) {
#if defined(__aarch64__) || defined(_M_ARM64)
    arch = "aarch64";
#elif defined(__i386__) || defined(_M_IX86)
    arch = "i686";
#else
    arch = "x86_64";
#endif
  }
  if (arch == "arm64" || arch == "aarch64") {
    return "aarch64";
  }
  if (arch == "x86" || arch == "i386" || arch == "i686") {
    return "i686";
  }
  return "x86_64";
}
#endif

auto common_args(const tidy::CommandRunner &runner, bool msvc_driver)
    -> std::vector<std::string> {
  std::vector<std::string> args{
      "-quiet",
      "-checks=" + std::string(kChecks),
      "-warnings-as-errors=*",
      "-header-filter=^$",
      "--system-headers=false",
  };
  if (fs::is_regular_file(root() / ".clang-tidy")) {
    args.push_back("--config-file=" + (root() / ".clang-tidy").string());
  }
#ifdef _WIN32
  const std::string arch(host_arch());
  const auto includes = discover_system_includes(runner);
  const bool msvc =
      msvc_driver || std::ranges::any_of(includes, [](const auto &directory) {
        return lower(directory).find("msvc") != std::string::npos;
      });
  args.push_back("--extra-arg-before=--target=" + arch +
                 (msvc ? "-pc-windows-msvc" : "-w64-windows-gnu"));
  args.emplace_back("--extra-arg=-w");
  args.emplace_back("--extra-arg=-fconstexpr-steps=4194304");
  if (msvc) {
    const auto defines =
        arch == "aarch64"
            ? std::vector<std::string>{"_WIN64", "_ARM64_", "WIN32"}
            : std::vector<std::string>{"_WIN64", "_M_X64", "_AMD64_", "WIN32"};
    std::ranges::transform(
        defines, std::back_inserter(args),
        [](const auto &value) { return "--extra-arg=-D" + value; });
  }
  for (const auto &directory : includes) {
    if (msvc) {
      args.insert(args.end(), {
                                  "--extra-arg=-Xclang",
                                  "--extra-arg=-internal-isystem",
                                  "--extra-arg=-Xclang",
                                  "--extra-arg=" + directory,
                              });
    } else {
      args.insert(args.end(),
                  {"--extra-arg=-isystem", "--extra-arg=" + directory});
    }
  }
  auto clangxx = spring::dev::find_executable("clang++");
  if (!clangxx) {
    clangxx = spring::dev::find_executable("clang");
  }
  if (clangxx &&
      lower(clangxx->generic_string()).find("clang64") != std::string::npos) {
    const auto libcxx =
        clangxx->parent_path().parent_path() / "include" / "c++" / "v1";
    if (fs::is_directory(libcxx)) {
      args.insert(args.end(), {
                                  "--extra-arg-before=-isystem",
                                  "--extra-arg-before=" + libcxx.string(),
                              });
    }
  }
#elif defined(__APPLE__)
  static_cast<void>(msvc_driver);
  std::string sdk;
  if (const auto value = spring::read_environment_variable("SDKROOT")) {
    sdk = *value;
  }
  const auto xcrun = spring::dev::find_executable("xcrun");
  if (xcrun && sdk.empty()) {
    sdk =
        trim(runner.run({xcrun->string(), "--sdk", "macosx", "--show-sdk-path"})
                 .stdout_text);
  }
  args.insert(args.end(),
              {"--extra-arg=-w", "--extra-arg=-fconstexpr-steps=4194304"});
  if (!sdk.empty()) {
    args.insert(args.end(), {
                                "--extra-arg-before=-isysroot",
                                "--extra-arg-before=" + sdk,
                                "--extra-arg-before=-stdlib=libc++",
                            });
  }
  if (xcrun) {
    const auto compiler = trim(
        runner.run({xcrun->string(), "--sdk", "macosx", "--find", "clang++"})
            .stdout_text);
    const auto dir = fs::path(compiler).parent_path().parent_path() /
                     "include" / "c++" / "v1";
    if (!compiler.empty() && fs::is_directory(dir)) {
      args.insert(args.end(), {
                                  "--extra-arg-before=-isystem",
                                  "--extra-arg-before=" + dir.string(),
                              });
    }
  }
#else
  static_cast<void>(msvc_driver);
  const std::string arch(host_arch());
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
      if (!dir.empty()) {
        resource = (fs::path(dir) / "include").string();
      }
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
               "--extra-arg=" + (root() / "tests/support").string(),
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
  const auto relative = fs::relative(path, root()).generic_string();
  if (relative == ".." || relative.starts_with("../")) {
    throw std::runtime_error("Lint target is outside the repository: " +
                             path.string());
  }
  std::string checks(kChecks);
  if (const auto found = exclusions().find(relative);
      found != exclusions().end()) {
    for (const auto &item : found->second) {
      checks += ",-" + item;
    }
  }
  if (lower(path.extension().string()) == ".c") {
    checks += ",-bugprone-casting-through-void";
  }
  auto result = common;
  for (auto &arg : result) {
    if (arg.starts_with("-checks=")) {
      arg = "-checks=" + checks;
    }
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
    } else if (path == root() / "include/spring2.h" ||
               path == root() / "include/spring2/spring2.h" ||
               path == root() / "vendor/libbsc.h" ||
               path == root() / "vendor/xxhash.h" ||
               (suffix == ".h" &&
                fs::is_regular_file(fs::path(path).replace_extension(".c")))) {
      language = "c";
    }
  }
  return language == "c" ? std::vector<std::string>{"--driver-mode=gcc",
                                                    "-std=gnu11", "-x", "c",}
                         : std::vector<std::string>{"--driver-mode=g++",
                                                    "-std=c++20", "-x", "c++",};
}

auto compile_database_path(const fs::path &build,
                           const tidy::CommandRunner &runner) -> fs::path {
  if (!fs::exists(build)) {
    throw std::runtime_error("Expected build directory at " + build.string() +
                             "\nConfigure SPRING2 first.");
  }
  auto local = build / "compile_commands.json";
  auto workspace = root() / "out/clangd/compile_commands.json";
  if (!fs::exists(local) && !fs::exists(workspace)) {
    if (!fs::exists(build / "CMakeCache.txt")) {
      throw std::runtime_error("compile_commands.json not found and build dir "
                               "has no CMakeCache.txt.");
    }
    std::cerr << "compile_commands.json not found; re-running CMake configure "
                 "in-place "
                 "with export enabled (preserving the existing generator)...\n";
    const auto cmake = required_command({"cmake"}, "cmake");
    const auto result = runner.run({
        cmake.string(),
        "-S",
        root().string(),
        "-B",
        build.string(),
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
    });
    std::cout << result.stdout_text;
    std::cerr << result.stderr_text;
    if (result.status != 0) {
      throw std::runtime_error("CMake configuration failed.");
    }
  }
  if (fs::exists(local)) {
    return local;
  }
  if (fs::exists(workspace)) {
    return workspace;
  }
  throw std::runtime_error("Expected compilation database at " +
                           workspace.string());
}

struct JobResult {
  std::string label;
  int status = 0;
  std::vector<std::string> output;
  bool cached = false;
};

auto run_command(const tidy::CommandRunner &runner, const tidy::LintJob &job,
                 const std::vector<std::string> &command) -> JobResult {
  const auto result = runner.run(command);
  JobResult output{
      .label = job.label,
      .status = result.status,
      .output = {},
      .cached = false,
  };
  const std::regex summary(
      R"(^[0-9]+ warnings? generated\.$|^[0-9]+ warnings? and [0-9]+ errors? generated\.$)");
  const std::regex processing(
      R"(^\[[0-9]+/[0-9]+\] \([0-9]+/[0-9]+\) Processing file .+\.)");
  for (const auto &text : {result.stdout_text, result.stderr_text}) {
    for (auto line : lines(text)) {
      if (!line.empty() && !std::regex_match(line, summary) &&
          !std::regex_search(line, processing)) {
        output.output.push_back(std::move(line));
      }
    }
  }
  return output;
}

auto run_job(const tidy::CommandRunner &runner, const tidy::LintJob &job,
             const std::optional<tidy::LintCache> &cache) -> JobResult {
  if (!cache || !job.cacheable) {
    return run_command(runner, job, job.command);
  }
  const auto key = cache->key_for(job);
  if (cache->is_fresh(key)) {
    return {.label = job.label, .status = 0, .output = {}, .cached = true};
  }
  const auto path = cache->dependency_path(key);
  fs::remove(path);
  auto command = job.command;
  const auto flags = tidy::dependency_tracking_args(path, job.msvc_driver);
  command.insert(command.begin() + 1, flags.begin(), flags.end());
  auto result = run_command(runner, job, command);
  const std::regex unsupported(
      R"(dependency-file|-MT\b|-MD\b|-sys-header-deps|unknown argument)");
  if (result.status != 0 &&
      std::ranges::any_of(result.output, [&](const auto &line) {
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

auto run_jobs(const tidy::CommandRunner &runner,
              const std::vector<tidy::LintJob> &jobs, unsigned int workers,
              const std::optional<tidy::LintCache> &cache) -> int {
  if (jobs.empty()) {
    return 0;
  }
  std::atomic<std::size_t> next{0};
  std::mutex mutex;
  std::exception_ptr failure;
  std::size_t processed = 0;
  std::size_t reused = 0;
  int status = 0;
  constexpr std::size_t kPercent = 100;
  const auto work = [&] {
    for (;;) {
      const auto index = next.fetch_add(1);
      if (index >= jobs.size()) {
        return;
      }
      try {
        const auto result = run_job(runner, jobs.at(index), cache);
        const std::scoped_lock lock(mutex);
        ++processed;
        reused += result.cached ? 1 : 0;
        std::cout << processed << '/' << jobs.size() << " files checked "
                  << (processed * kPercent / jobs.size()) << "% done\n";
        if (!result.output.empty()) {
          std::cout << "Diagnostics for " << result.label << ":\n";
          for (const auto &line : result.output) {
            std::cout << line << '\n';
          }
        }
        if (result.status != 0) {
          status = 1;
        }
      } catch (...) {
        const std::scoped_lock lock(mutex);
        if (!failure) {
          failure = std::current_exception();
        }
        return;
      }
    }
  };
  std::vector<std::thread> threads;
  const auto count = std::min<std::size_t>(workers, jobs.size());
  threads.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    threads.emplace_back(work);
  }
  for (auto &thread : threads) {
    thread.join();
  }
  if (failure) {
    std::rethrow_exception(failure);
  }
  if (cache) {
    std::cout << "Reused unchanged clean results for " << reused << '/'
              << jobs.size() << " files.\n";
  }
  return status;
}
} // namespace

auto main(int argc, char *argv[]) -> int {
  try {
    const auto options =
        parse_args(std::span(argv, static_cast<std::size_t>(argc)));
    if (options.help) {
      return 0;
    }
    fs::current_path(root());
    const auto clang = required_command(
        {"clang-tidy", "clang-tidy-18", "clang-tidy-17", "clang-tidy-16"},
        "clang-tidy");
    const auto count = jobs_count();
    const auto sources =
        collect_sources(options.targets, options.include_headers);
    if (sources.empty()) {
      std::cout << "No C/C++ source files found to lint.\n";
      return 0;
    }
    tidy::CommandRunner runner;
    const auto source = compile_database_path(options.build_dir, runner);
    auto raw_database = tidy::read_compile_database(source);
    const bool msvc_driver =
        tidy::compile_database_uses_msvc_driver(raw_database);
    const auto common = common_args(runner, msvc_driver);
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
    auto database = tidy::sanitize_compile_database(std::move(raw_database));
    fs::create_directories(db_dir);
    database.entries.save(db_dir / "compile_commands.json");
    fingerprints = std::move(database.fingerprints);
    for (const auto &path : sources) {
      (fingerprints.contains(tidy::normalize_path(path)) ? matched : standalone)
          .push_back(path);
    }
    if (matched.empty() && !standalone.empty()) {
      std::cerr << "No files matched compile_commands.json; using standalone "
                   "clang-tidy driver flags for unmatched sources.\n";
    }
    std::vector<tidy::LintJob> jobs;
    for (const auto &path : matched) {
      auto command = std::vector<std::string>{clang.string()};
      const auto args = file_args(common, path);
      command.insert(command.end(), args.begin(), args.end());
      std::ranges::transform(project_includes(), std::back_inserter(command),
                             [](const auto &include) {
                               return "--extra-arg=-I" +
                                      (root() / include).string();
                             });
      command.insert(command.end(), {"-p", db_dir.string(), path.string()});
      jobs.push_back({
          .label =
              "Running clang-tidy on compile-db file " + path.string() + ".",
          .command = std::move(command),
          .cacheable =
              database.command_counts.at(tidy::normalize_path(path)) == 1,
          .cache_salt = fingerprints.at(tidy::normalize_path(path)),
          .msvc_driver = msvc_driver,
      });
    }
    for (const auto &path : standalone) {
      auto command = std::vector<std::string>{clang.string()};
      const auto args = file_args(common, path);
      command.insert(command.end(), args.begin(), args.end());
      command.insert(command.end(), {path.string(), "--"});
      const auto driver = standalone_args(path, options.header_language);
      command.insert(command.end(), driver.begin(), driver.end());
      std::ranges::transform(project_includes(), std::back_inserter(command),
                             [](const auto &include) {
                               return "-I" + (root() / include).string();
                             });
      command.push_back("-I" + path.parent_path().string());
      jobs.push_back({
          .label =
              "Running clang-tidy on standalone file " + path.string() + ".",
          .command = std::move(command),
          .cacheable = true,
          .cache_salt = "",
          .msvc_driver = false,
      });
    }
    std::optional<tidy::LintCache> cache;
    if (!options.no_cache) {
      const auto version =
          runner.run({clang.string(), "--version"}).stdout_text;
      const auto config = fs::is_regular_file(root() / ".clang-tidy")
                              ? read(root() / ".clang-tidy")
                              : "";
      cache.emplace(options.build_dir / "tidy_cache",
                    version + std::string("\0", 1) + config);
    }
    const int status = run_jobs(runner, jobs, count, cache);
    runner.close();
    return status;
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs("Error: ", stderr));
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(
        std::fputs("Error: Unknown clang-tidy driver error\n", stderr));
    return 1;
  }
}
