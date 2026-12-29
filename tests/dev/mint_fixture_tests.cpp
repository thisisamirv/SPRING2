#include "platform.h"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;

constexpr std::array kInputs{
    "fixture_4.fastq",        "fixture_8.fastq",
    "fixture_2.fasta",        "fixture_10_R1.fastq.gz",
    "fixture_10_R2.fastq.gz", "fixture_11_R1.fastq.gz",
    "fixture_11_R2.fastq.gz", "fixture_11_R3.fastq.gz",
    "fixture_11_I1.fastq.gz", "fixture_12_R1.fastq.gz",
    "fixture_12_R2.fastq.gz", "fixture_12_I1.fastq.gz",
    "fixture_12_I2.fastq.gz", "fixture_13_R1.fastq.gz",
    "fixture_13_R2.fastq.gz",
};
constexpr std::array kOutputs{
    "dna_se_fastq.sp",          "dna_pe_fastq.sp", "dna_se_fasta.sp",
    "bisulfite_pe_fastq.sp",    "sc_atac.sp",      "sc_rna.sp",
    "sc_bisulfite_pe_fastq.sp",
};

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

void write(const fs::path &path, const std::string &contents) {
  std::ofstream output(path, std::ios::binary);
  output << contents;
  output.close();
  require(static_cast<bool>(output), "Could not write test file.");
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Could not read test file.");
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto fake_spring(int argc, char **argv) -> int {
  int first_arg = 1;
#ifdef _WIN32
  const bool fake_wsl = std::getenv("SPRING_MINT_TEST_WSL") != nullptr;
  const auto native_path = [](const std::string &path) {
    if (path.size() < 7 || path.substr(0, 5) != "/mnt/" || path[6] != '/') {
      throw std::runtime_error("Invalid WSL path.");
    }
    return fs::path(std::string(1, path[5]) + ":" + path.substr(6));
  };
  if (fake_wsl) {
    require(argc >= 6 && std::string_view(argv[1]) == "-e" &&
                std::string_view(argv[2]) == "env" &&
                std::string_view(argv[3]) == "APPIMAGE_EXTRACT_AND_RUN=1" &&
                fs::exists(native_path(argv[4])),
            "Invalid WSL command.");
    first_arg = 5;
  }
#endif
  if (argc == first_arg + 1 && std::string_view(argv[first_arg]) == "-V") {
    std::cout << "SPRING2 1.2.3\n";
    return 0;
  }
  for (int index = first_arg; index + 1 < argc; ++index) {
#ifdef _WIN32
    const std::string_view option(argv[index]);
    if (fake_wsl && (option == "--R1" || option == "--R2" || option == "--R3" ||
                     option == "--I1" || option == "--I2")) {
      require(fs::exists(native_path(argv[index + 1])), "Missing WSL input.");
    }
#endif
    if (std::string_view(argv[index]) == "-o") {
#ifdef _WIN32
      const fs::path output =
          fake_wsl ? native_path(argv[index + 1]) : fs::path(argv[index + 1]);
#else
      const fs::path output(argv[index + 1]);
#endif
      if (std::getenv("SPRING_MINT_TEST_FAIL") != nullptr &&
          output.filename() == "dna_pe_fastq.sp") {
        std::cerr << "intentional failure\n";
        return 17;
      }
      write(output, "fake archive");
      return 0;
    }
  }
  return 18;
}

void test_mint(const fs::path &self) {
  const fs::path root(SPRING_MINT_TEST_ROOT);
  require(fs::create_directory(root), "Test root already exists.");
  const fs::path fixtures = root / "data" / "fixtures";
  const fs::path mint = root / "data" / "mint";
  fs::create_directories(fixtures);
  fs::create_directories(mint / "0.8.0");
  fs::create_directories(mint / "1.2.3");
  for (const char *name : kInputs) {
    write(fixtures / name, "fixture");
  }
  write(mint / "0.8.0" / "historic.sp", "historic");
  write(mint / "1.2.3" / "stale.sp", "stale");
  const fs::path manifest = mint / "manifest.tsv";
  write(manifest, "id\tkind\tarchive\n"
                  "historic\tspring2\t0.8.0/historic.sp\n"
                  "stale\tspring2\t1.2.3/stale.sp\n");
  const fs::path capture = root / "output.txt";
  require(spring::platform::set_environment("SPRING_MINT_TEST_FAKE", "1"),
          "Could not enable fake spring.");
  const auto success =
      spring::platform::run_process({SPRING_MINT_TEST_TOOL, "--spring2",
                                     self.string(), "--expected-version=1.2.2"},
                                    &capture);
  require(success.launch_error.empty() && success.status == 0,
          "Mint command failed.");
  require(read(mint / "0.8.0" / "historic.sp") == "historic",
          "Historical archive changed.");
  require(!fs::exists(mint / "1.2.3" / "stale.sp"), "Stale archive remains.");
  for (const char *name : kOutputs) {
    require(read(mint / "1.2.3" / name) == "fake archive",
            "Mint output is missing.");
  }
  const std::string before = read(manifest);
  require(before.find("0.8.0/historic.sp") != std::string::npos,
          "Historical manifest row missing.");
  require(before.find("1.2.3/stale.sp") == std::string::npos,
          "Stale manifest row remains.");
  require(before.find("1.2.3/dna_se_fastq.sp\t1.2.2\t") != std::string::npos,
          "Expected creator version is missing.");

  fs::create_directory(mint / "1.2.4");
  write(mint / "1.2.4" / "stale.sp", "keep");
  require(spring::platform::set_environment("SPRING_MINT_TEST_FAIL", "1"),
          "Could not enable fake failure.");
  const auto failed = spring::platform::run_process(
      {SPRING_MINT_TEST_TOOL, "--spring2", self.string(), "--version", "1.2.4"},
      &capture);
  require(failed.launch_error.empty() && failed.status != 0,
          "Mint failure was not reported.");
  require(read(mint / "1.2.4" / "stale.sp") == "keep",
          "Failed mint removed an existing archive.");
  require(read(manifest) == before, "Failed mint changed the manifest.");

#ifdef _WIN32
  require(spring::platform::set_environment("SPRING_MINT_TEST_FAIL", nullptr),
          "Could not disable fake failure.");
  require(spring::platform::set_environment("SPRING_MINT_TEST_WSL", "1"),
          "Could not enable fake WSL.");
  const fs::path wsl = root / "wsl.exe";
  fs::copy_file(self, wsl);
  const char *path = std::getenv("PATH");
  require(path != nullptr, "Missing PATH.");
  const std::string search_path = root.string() + ";" + path;
  require(spring::platform::set_environment("PATH", search_path.c_str()),
          "Could not set PATH.");
  const auto wsl_result = spring::platform::run_process(
      {SPRING_MINT_TEST_TOOL, "--spring2", self.string(), "--version", "1.2.5",
       "--wsl"},
      &capture);
  require(wsl_result.launch_error.empty() && wsl_result.status == 0,
          "WSL mint command failed.");
  require(read(manifest).find("1.2.5/dna_se_fastq.sp") != std::string::npos,
          "WSL manifest row missing.");
  for (const char *name : kOutputs) {
    require(read(mint / "1.2.5" / name) == "fake archive",
            "WSL mint output is missing.");
    fs::remove(mint / "1.2.5" / name);
  }
  fs::remove(mint / "1.2.5");
  fs::remove(wsl);
#endif

  fs::remove(mint / "1.2.4" / "stale.sp");
  fs::remove(mint / "1.2.4" / "dna_se_fastq.sp");
  fs::remove(mint / "1.2.4");
  for (const char *name : kOutputs) {
    fs::remove(mint / "1.2.3" / name);
  }
  fs::remove(mint / "1.2.3");
  fs::remove(mint / "0.8.0" / "historic.sp");
  fs::remove(mint / "0.8.0");
  fs::remove(manifest);
  fs::remove(mint);
  for (const char *name : kInputs) {
    fs::remove(fixtures / name);
  }
  fs::remove(fixtures);
  fs::remove(root / "data");
  fs::remove(capture);
  require(fs::remove(root), "Could not remove test root.");
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    if (std::getenv("SPRING_MINT_TEST_FAKE") != nullptr) {
      return fake_spring(argc, argv);
    }
    test_mint(fs::absolute(argv[0]));
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
