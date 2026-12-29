#include "json.h"
#include "platform.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {
namespace fs = std::filesystem;

void require(bool condition, const std::string &message) {
  if (!condition)
    throw std::runtime_error(message);
}

void write(const fs::path &path, const std::string &text) {
  std::ofstream output(path, std::ios::binary);
  output << text;
  output.close();
  require(static_cast<bool>(output), "Cannot write " + path.string());
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Cannot read " + path.string());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto escape(const std::string &path) -> std::string {
  std::string result;
  for (const auto ch : path) {
    if (ch == ' ')
      result += '\\';
    if (ch == '$')
      result += '$';
    result += ch;
  }
  return result;
}

auto fake_tidy(int argc, char **argv) -> int {
  const std::vector<std::string> args(argv + 1, argv + argc);
  if (std::find(args.begin(), args.end(), "--version") != args.end()) {
    std::cout << "fake clang-tidy 1\n";
    return 0;
  }
  if (std::find(args.begin(), args.end(), "--list-checks") != args.end()) {
    std::cout << "Enabled checks:\n";
    return 0;
  }
  const auto *log = std::getenv("SPRING_FAKE_TIDY_LOG");
  const auto *dependency = std::getenv("SPRING_FAKE_TIDY_DEPENDENCY");
  if (log == nullptr || dependency == nullptr)
    return 98;
  std::ofstream output(log, std::ios::app | std::ios::binary);
  output << "RUN\n";
  for (const auto &arg : args)
    output << arg << '\n';
  output.close();
  if (!output)
    return 99;
  const auto flag =
      std::find(args.begin(), args.end(), "--extra-arg=-dependency-file");
  if (flag != args.end() && std::getenv("SPRING_FAKE_TIDY_REJECT") != nullptr) {
    std::cerr << "unknown argument: -dependency-file\n";
    return 2;
  }
  const auto flag_index =
      static_cast<std::size_t>(std::distance(args.begin(), flag));
  if (flag_index + 2 < args.size()) {
    const auto &value = args[flag_index + 2];
    constexpr std::string_view prefix = "--extra-arg=";
    if (!value.starts_with(prefix))
      return 97;
    write(value.substr(prefix.size()),
          "spring-tidy: " + escape(dependency) + "\n");
  }
  if (std::getenv("SPRING_FAKE_TIDY_FAIL") != nullptr) {
    std::cerr << "fake warning\n3 warnings generated.\n";
    return 3;
  }
  return 0;
}

auto occurrences(const std::string &text, const std::string &needle)
    -> std::size_t {
  std::size_t count = 0;
  for (std::size_t pos = 0; (pos = text.find(needle, pos)) != std::string::npos;
       pos += needle.size())
    ++count;
  return count;
}

void test_driver(const fs::path &self) {
  const fs::path root(SPRING_TIDY_TEST_ROOT);
  fs::create_directories(root);
  const auto dir =
      root / ("case-" + std::to_string(spring::platform::process_id()));
  require(fs::create_directory(dir), "Test directory already exists.");
  const auto build = dir / "build";
  fs::create_directory(build);
  const auto source = dir / "source.cpp";
  const auto header = dir / "header.h";
  const auto python = dir / "broken.py";
  const auto log = dir / "fake.log";
  const auto capture = dir / "capture.txt";
  write(source, "int main() { return 0; }\n");
  write(header, "initial\n");
  write(python, "def broken(:\n");
  test_support::Json entry = test_support::Json::object();
  entry.set("directory", dir.string());
  entry.set("file", source.string());
  entry.set("arguments", test_support::Json::Array{"clang++", "-fmodules-ts",
                                                   source.string()});
  test_support::Json(test_support::Json::Array{entry})
      .save(build / "compile_commands.json");
#ifdef _WIN32
  const auto fake = dir / "clang-tidy.exe";
  constexpr auto separator = ";";
#else
  const auto fake = dir / "clang-tidy";
  constexpr auto separator = ":";
#endif
  fs::copy_file(self, fake);
  const char *path = std::getenv("PATH");
  require(path != nullptr, "Missing PATH.");
  const auto search_path = dir.string() + separator + path;
  require(spring::platform::set_environment("PATH", search_path.c_str()) &&
              spring::platform::set_environment("SPRING_FAKE_TIDY_LOG",
                                                log.string().c_str()) &&
              spring::platform::set_environment("SPRING_FAKE_TIDY_DEPENDENCY",
                                                header.string().c_str()) &&
              spring::platform::set_environment("SPRING_LINT_JOBS", "3"),
          "Cannot set test environment.");
  const auto run = [&](const std::vector<std::string> &args) {
    std::vector<std::string> command{SPRING_TIDY_TEST_TOOL, "--build-dir",
                                     build.string()};
    command.insert(command.end(), args.begin(), args.end());
    const auto result = spring::platform::run_process(command, &capture);
    require(result.launch_error.empty(), result.launch_error);
    return std::pair{result.status, read(capture)};
  };
  auto [status, output] = run({source.string()});
  require(status == 0 && output.find("0/1 files") != std::string::npos,
          "First lint run failed: " + output);
  require(
      read(build / "tidy_db" / "compile_commands.json").find("-fmodules-ts") ==
          std::string::npos,
      "Compilation database was not sanitized.");
  require(occurrences(read(log), "RUN\n") == 1, "First lint was not executed.");
  std::tie(status, output) = run({source.string()});
  require(status == 0 && output.find("1/1 files") != std::string::npos &&
              occurrences(read(log), "RUN\n") == 1,
          "Clean lint result was not reused: " + output);
  write(header, "changed dependency contents\n");
  std::tie(status, output) = run({source.string()});
  require(status == 0 && occurrences(read(log), "RUN\n") == 2,
          "Changed dependency did not invalidate cache: " + output);
  require(spring::platform::set_environment("SPRING_FAKE_TIDY_REJECT", "1"),
          "Cannot enable dependency-flag rejection.");
  write(header, "another dependency change\n");
  std::tie(status, output) = run({source.string()});
  require(status == 0 && occurrences(read(log), "RUN\n") == 4 &&
              output.find("rerunning without cache") != std::string::npos,
          "Rejected dependency flags did not trigger a retry: " + output);
  require(spring::platform::set_environment("SPRING_FAKE_TIDY_REJECT", nullptr),
          "Cannot disable dependency-flag rejection.");
  require(spring::platform::set_environment("SPRING_FAKE_TIDY_FAIL", "1"),
          "Cannot set failure mode.");
  std::tie(status, output) =
      run({"--no-cache", "--header-language", "c", header.string()});
  require(status != 0 && output.find("fake warning") != std::string::npos &&
              output.find("3 warnings generated.") == std::string::npos &&
              read(log).find("--driver-mode=gcc") != std::string::npos,
          "Standalone header diagnostics or language selection failed: " +
              output);
  require(spring::platform::set_environment("SPRING_FAKE_TIDY_FAIL", nullptr),
          "Cannot clear failure mode.");
  std::tie(status, output) = run({"--no-cache", python.string()});
  require(status != 0 && output.find("SyntaxError") != std::string::npos,
          "Python syntax failure was not reported: " + output);
  const auto second = dir / "second.cpp";
  write(second, "int second() { return 0; }\n");
  std::tie(status, output) =
      run({"--no-cache", source.string(), header.string(), second.string()});
  require(status == 0 &&
              output.find("3/3 files checked 100% done") != std::string::npos,
          "Parallel lint jobs did not all complete: " + output);
  const auto generated = dir / "CMakeFiles";
  fs::create_directory(generated);
  write(generated / "generated.cpp", "int generated;\n");
  write(generated / "generated.py", "def broken(:\n");
  std::tie(status, output) = run({"--no-cache", dir.string()});
  require(status != 0 && output.find("generated.py") != std::string::npos &&
              read(log).find("generated.cpp") == std::string::npos,
          "Directory scan did not preserve generated-file filtering: " +
              output);
  require(spring::platform::set_environment("SPRING_LINT_JOBS", "1"),
          "Cannot set serial header test.");
  const auto headers = dir / "headers";
  fs::create_directories(headers / "nested");
  fs::create_directories(headers / "CMakeFiles");
  write(headers / "api.h", "int api(void);\n");
  write(headers / "nested" / "api.hpp", "int api();\n");
  write(headers / "CMakeFiles" / "generated.h", "int generated;\n");
  std::tie(status, output) = run({"--no-cache", headers.string()});
  require(status == 0 && output.find("No C/C++ or Python source files") !=
                             std::string::npos,
          "Directory scans included headers without the option: " + output);
  const auto before_headers = read(log).size();
  std::tie(status, output) =
      run({"--no-cache", "--include-headers", headers.string()});
  const auto header_log = read(log).substr(before_headers);
  require(status == 0 &&
              output.find("2/2 files checked") != std::string::npos &&
              header_log.find("api.h") != std::string::npos &&
              header_log.find("api.hpp") != std::string::npos &&
              header_log.find("generated.h") == std::string::npos,
          "Recursive header selection failed: " + output);
  const auto public_headers = root / "include";
  require(fs::create_directory(public_headers),
          "Public-header test directory already exists.");
  const auto public_header = public_headers / "spring2.h";
  write(public_header, "int spring2_api_version(void);\n");
  const auto before_public = read(log).size();
  std::tie(status, output) =
      run({"--no-cache", "--include-headers", public_headers.string()});
  const auto public_log = read(log).substr(before_public);
  fs::remove(public_header);
  fs::remove(public_headers);
  require(status == 0 &&
              public_log.find("--driver-mode=gcc") != std::string::npos,
          "Public C header was not checked as C: " + output);
  fs::remove_all(dir);
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    if (std::getenv("SPRING_FAKE_TIDY_LOG") != nullptr)
      return fake_tidy(argc, argv);
    test_driver(fs::absolute(argv[0]));
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
