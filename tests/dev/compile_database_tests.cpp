#include "command_runner.h"
#include "compile_database.h"
#include "platform.h"

#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace tidy = spring::dev::tidy;
using test_support::Json;

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

void write(const fs::path &path, const std::string &text) {
  std::ofstream output(path, std::ios::binary);
  output << text;
  output.close();
  require(static_cast<bool>(output), "Cannot write compile database.");
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Cannot read process output.");
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto strings(const Json &array) -> std::vector<std::string> {
  std::vector<std::string> result;
  for (const auto &value : array.items()) {
    result.push_back(value.string());
  }
  return result;
}

void test_arguments() {
  const std::vector<std::string> original{"clang++",
                                          "-fmodules-ts",
                                          "-fmodule-mapper=foo",
                                          "-fdeps-format=p1689r5",
                                          "-fno-keep-inline-dllexport",
                                          "-include",
                                          "cmake_pch.hxx",
                                          "-Xclang",
                                          "-include-pch",
                                          "-Xclang",
                                          "CMake_PCH.h.pch",
                                          "-DKEEP=1",
                                          "-include",
                                          "important.h",
                                          "-Ipath with spaces",
                                          "source.cpp"};
  const std::vector<std::string> expected{
      "clang++",     "-DKEEP=1",           "-include",
      "important.h", "-Ipath with spaces", "source.cpp"};
  require(tidy::sanitize_arguments(original) == expected,
          "Compile arguments were not sanitized correctly.");
#ifdef _WIN32
  const auto tokens =
      tidy::split_command("\"C:\\Program Files\\LLVM\\clang-cl.exe\" "
                          "\"/DNAME=two words\" \"source file.cpp\"");
  require(tokens ==
              std::vector<std::string>{"C:\\Program Files\\LLVM\\clang-cl.exe",
                                       "/DNAME=two words", "source file.cpp"},
          "Windows compile command quoting was not preserved.");
#else
  const auto tokens =
      tidy::split_command("clang++ '-DNAME=two words' "
                          "-Ipath\\ with\\ spaces \"source file.cpp\"");
  require(tokens == std::vector<std::string>{"clang++", "-DNAME=two words",
                                             "-Ipath with spaces",
                                             "source file.cpp"},
          "POSIX compile command quoting was not preserved.");
  bool invalid = false;
  try {
    static_cast<void>(tidy::split_command("clang++ \"unterminated"));
  } catch (const std::runtime_error &) {
    invalid = true;
  }
  require(invalid, "Unterminated shell quote was accepted.");
#endif
}

void test_database(const std::string &self) {
  const auto root = fs::temp_directory_path() /
                    ("spring-compile-db-test-" +
                     std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Test directory already exists.");
  const auto source = root / "compile_commands.json";
  const auto output = root / "sanitized.json";
  const auto stdout_path = root / "stdout.txt";
  const auto stderr_path = root / "stderr.txt";
  const auto process = spring::platform::run_process(
      {self, "--process-helper"}, {.stdout_path = &stdout_path,
                                   .stderr_path = &stderr_path,
                                   .null_stdin = true});
#ifdef _WIN32
  const std::string newline = "\r\n";
#else
  const std::string newline = "\n";
#endif
  require(process.launch_error.empty() && process.status == 0 &&
              read(stdout_path) == "stdout:empty" + newline &&
              read(stderr_path) == "stderr" + newline,
          "Separate output capture or empty stdin did not work.");
  tidy::CommandRunner runner;
  const auto captured = runner.run({self, "--process-helper"}, true);
  require(captured.status == 0 &&
              captured.stdout_text == "stdout:empty" + newline &&
              captured.stderr_text == "stderr" + newline,
          "Command runner did not preserve separate streams.");
  std::vector<std::future<tidy::CommandOutput>> concurrent;
  for (int index = 0; index < 12; ++index) {
    concurrent.push_back(std::async(std::launch::async, [&runner, &self] {
      return runner.run({self, "--process-helper"}, true);
    }));
  }
  for (auto &future : concurrent) {
    const auto result = future.get();
    require(result.status == 0 &&
                result.stdout_text == "stdout:empty" + newline &&
                result.stderr_text == "stderr" + newline,
            "Concurrent command output was mixed or lost.");
  }
  runner.close();
  Json first = Json::object();
  first.set("directory", root.string());
  first.set("file", "source.cpp");
  first.set("output", "source.o");
  first.set("arguments", Json::Array{"clang-cl.exe", "-fmodules-ts", "-include",
                                     "cmake_pch.hxx", "-DOK=1", "source.cpp"});
  Json second = Json::object();
  second.set("directory", root.string());
  second.set("file", "source.cpp");
  second.set("command",
             "clang++ \"-DVALUE=two words\" -fmodules-ts source.cpp");
  Json other = Json::object();
  other.set("directory", root.string());
  other.set("file", "other.cpp");
  other.set("arguments", Json::Array{"clang++", "other.cpp"});
  Json(Json::Array{first, second, other}).save(source);

  auto input = tidy::read_compile_database(source);
  require(tidy::compile_database_uses_clang_cl(input),
          "clang-cl compilation database was not detected.");
  auto sanitized = tidy::sanitize_compile_database(std::move(input));
  const auto &entries = sanitized.entries.items();
  require(entries.size() == 3 && entries[0].at("output").string() == "source.o",
          "Compile database entries or custom fields were lost.");
  require(strings(entries[0].at("arguments")) ==
              std::vector<std::string>{"clang-cl.exe", "-DOK=1", "source.cpp"},
          "PCH and unsupported options were not removed.");
  require(entries[1].find("command") == nullptr &&
              strings(entries[1].at("arguments")) ==
                  std::vector<std::string>{"clang++", "-DVALUE=two words",
                                           "source.cpp"},
          "Quoted command was not converted to arguments.");
  require(sanitized.fingerprints.size() == 2 &&
              sanitized.fingerprints.count(
                  tidy::normalize_path(root / "source.cpp")) == 1,
          "Relative paths or duplicate translation units were not indexed.");
  const auto original_fingerprint =
      sanitized.fingerprints.at(tidy::normalize_path(root / "source.cpp"));
  sanitized.entries.save(output);
  const auto reread =
      tidy::sanitize_compile_database(tidy::read_compile_database(output));
  require(reread.fingerprints.at(tidy::normalize_path(root / "source.cpp")) ==
              original_fingerprint,
          "Compile command fingerprints changed after JSON round-trip.");
  auto modified = tidy::read_compile_database(output);
  modified.items()[0].set("output", "different.o");
  require(tidy::sanitize_compile_database(std::move(modified))
                  .fingerprints.at(tidy::normalize_path(root / "source.cpp")) !=
              original_fingerprint,
          "Compile command changes did not invalidate its fingerprint.");
  write(source, "{\"not\":\"an array\"}");
  bool invalid = false;
  try {
    static_cast<void>(tidy::read_compile_database(source));
  } catch (const std::runtime_error &) {
    invalid = true;
  }
  require(invalid, "Invalid compilation database was accepted.");
  fs::remove(source);
  fs::remove(output);
  fs::remove(stdout_path);
  fs::remove(stderr_path);
  require(fs::remove(root), "Cannot remove test directory.");
}
} // namespace

auto main(int argc, char **argv) -> int {
  if (argc == 2 && std::string(argv[1]) == "--process-helper") {
    std::cout << "stdout:" << (std::cin.peek() == EOF ? "empty" : "not-empty")
              << '\n';
    std::cerr << "stderr\n";
    return 0;
  }
  try {
    test_arguments();
    test_database(fs::absolute(argv[0]).string());
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
