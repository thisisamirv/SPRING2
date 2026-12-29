#include "json.h"
#include "platform.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;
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
  require(static_cast<bool>(output), "Cannot write test file.");
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Cannot read test file.");
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

void test_sbom() {
  const fs::path root =
      fs::temp_directory_path() /
      ("spring-sbom-test-" + std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Test directory already exists.");
  const fs::path artifacts = root / "artifacts";
  const fs::path empty = root / "empty";
  fs::create_directory(artifacts);
  fs::create_directory(empty);
  const fs::path artifact = artifacts / "spring2-example.bin";
  const fs::path ignored = artifacts / "other.bin";
  const fs::path capture = root / "output.txt";
  const fs::path sentinel = root / "sentinel.json";
  write(artifact, "abc");
  write(ignored, "ignored");
  write(sentinel, "keep");
  require(spring::platform::set_environment("SOURCE_DATE_EPOCH", "123"),
          "Cannot set reproducible timestamp.");

  const auto success = spring::platform::run_process(
      {SPRING_SBOM_TEST_TOOL, "--output", artifact.string(), "--version",
       "2.0.0", "--tag", "v2.0.0", "--commit", "abc123", "--artifacts",
       artifacts.string()},
      &capture);
  require(success.launch_error.empty() && success.status == 0,
          "SBOM generation failed.");
  const Json document = Json::parse(read(artifact));
  require(document.at("serialNumber").string() ==
              "urn:uuid:8b4e40f3-62cc-5475-becf-38a36ffaf060",
          "Unexpected deterministic SBOM identifier.");
  require(document.at("metadata").at("timestamp").string() ==
              "1970-01-01T00:02:03Z",
          "SOURCE_DATE_EPOCH was not applied.");
  const auto &components = document.at("components").items();
  require(components.size() == 8, "Unexpected SBOM component count.");
  const auto &file = components.back();
  require(file.at("name").string() == "spring2-example.bin",
          "Artifact is missing from SBOM.");
  require(
      file.at("hashes").items().front().at("content").string() ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
      "Artifact was not hashed before output was written.");
  const auto failed = spring::platform::run_process(
      {SPRING_SBOM_TEST_TOOL, "--output", sentinel.string(), "--artifacts",
       empty.string()},
      &capture);
  require(failed.launch_error.empty() && failed.status != 0,
          "Empty artifact directory was accepted.");
  require(read(sentinel) == "keep", "Failed generation changed output.");
  fs::remove(artifact);
  fs::remove(ignored);
  fs::remove(artifacts);
  fs::remove(empty);
  fs::remove(capture);
  fs::remove(sentinel);
  require(fs::remove(root), "Cannot remove test directory.");
}
} // namespace

auto main() -> int {
  try {
    test_sbom();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
