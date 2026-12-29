#include "platform.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

auto fake_cppcheck(int argc, char **argv, const char *log) -> int {
  std::ofstream output(log);
  if (!output) {
    return 99;
  }
  for (int index = 1; index < argc; ++index) {
    output << argv[index] << '\n';
  }
  if (!output) {
    return 99;
  }
  std::cout << "fake diagnostic\n";
  return 7;
}

void check_driver(const fs::path &self) {
  const fs::path root = fs::temp_directory_path() /
                        ("spring-cppcheck-test-" +
                         std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Could not create temporary directory.");
  const fs::path target = root / "target with spaces & %SPRING_TEST_UNSET%";
  const fs::path generated = target / "nested" / "CMakeFiles";
  const fs::path log = root / "arguments.txt";
  const fs::path capture = root / "output.txt";
  fs::create_directories(generated);
  require(spring::platform::set_environment("SPRING_DEV_TEST_CPPCHECK_LOG",
                                            log.string().c_str()),
          "Could not set fake cppcheck log.");
  const auto run_and_check = [&](const fs::path &program) {
    require(
        spring::platform::set_environment("CPPCHECK", program.string().c_str()),
        "Could not set CPPCHECK.");
    const auto result = spring::platform::run_process(
        {SPRING_CPPCHECK_DRIVER, target.string()}, &capture);
    require(result.launch_error.empty(), "Could not launch cppcheck driver.");
    require(result.status == 7,
            "Driver did not propagate cppcheck exit status.");

    std::ifstream input(log);
    require(input.is_open(), "Fake cppcheck did not receive arguments.");
    std::vector<std::string> arguments;
    for (std::string line; std::getline(input, line);) {
      arguments.push_back(line);
    }
    const auto contains = [&](const std::string &value) {
      return std::find(arguments.begin(), arguments.end(), value) !=
             arguments.end();
    };
    require(contains("-i" + generated.string()),
            "Missing generated exclusion.");
    require(contains(target.string()), "Missing selected target.");
    const auto support =
        fs::path(SPRING_DEV_TEST_ROOT) / "tools" / "dev" / "support";
    for (const auto &directory : {support, support / "system-stubs"}) {
      const auto entry = std::find_if(
          arguments.begin(), arguments.end(), [&](const std::string &argument) {
            return fs::path(argument).lexically_normal() ==
                   directory.lexically_normal();
          });
      require(fs::is_directory(directory) && entry != arguments.end() &&
                  entry != arguments.begin() && *(entry - 1) == "-I",
              "Missing developer-tool support include directory.");
    }
    std::ifstream captured(capture);
    const std::string text((std::istreambuf_iterator<char>(captured)),
                           std::istreambuf_iterator<char>());
    if (text.find("fake diagnostic") == std::string::npos) {
      throw std::runtime_error("Driver did not forward cppcheck output: " +
                               text);
    }
  };
  run_and_check(self);
#ifdef _WIN32
  for (const char *name :
       {"fake %SPRING_TEST_UNSET% &.cmd", "fake %SPRING_TEST_UNSET% &.bat"}) {
    const fs::path batch = root / name;
    {
      std::ofstream output(batch, std::ios::binary);
      output << "@\"" << self.string() << "\" %*\r\n";
      require(static_cast<bool>(output), "Could not write fake batch.");
    }
    run_and_check(batch);
    fs::remove(batch);
  }
  const fs::path path_batch = root / "cppcheck-wrapper.cmd";
  {
    std::ofstream output(path_batch, std::ios::binary);
    output << "@\"" << self.string() << "\" %*\r\n";
    require(static_cast<bool>(output), "Could not write PATH batch.");
  }
  const char *path = std::getenv("PATH");
  require(path != nullptr, "Missing PATH.");
  const std::string search_path = root.string() + ";" + path;
  require(spring::platform::set_environment("PATH", search_path.c_str()),
          "Could not set PATH.");
  run_and_check("cppcheck-wrapper");
  fs::remove(path_batch);
#endif
  fs::remove(log);
  fs::remove(capture);
  fs::remove(generated);
  fs::remove(generated.parent_path());
  fs::remove(target);
  require(fs::remove(root), "Could not remove temporary directory.");
}
} // namespace

auto main(int argc, char **argv) -> int {
  if (const char *log = std::getenv("SPRING_DEV_TEST_CPPCHECK_LOG")) {
    return fake_cppcheck(argc, argv, log);
  }
  try {
    check_driver(fs::absolute(argv[0]));
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
