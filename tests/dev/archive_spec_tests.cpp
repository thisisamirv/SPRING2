#include "archive_spec.h"
#include "json.h"
#include "json_writer.h"
#include "platform.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

auto tar(const std::vector<std::pair<std::string, std::string>> &members)
    -> std::string {
  std::string archive;
  for (const auto &[name, payload] : members) {
    std::array<char, 512> header{};
    require(name.size() <= 100, "Test tar member name is too long.");
    require(payload.size() <= std::numeric_limits<unsigned int>::max(),
            "Test tar payload is too large.");
    std::copy(name.begin(), name.end(), header.begin());
    std::snprintf(header.data() + 124, 12, "%011o",
                  static_cast<unsigned int>(payload.size()));
    header[156] = '0';
    std::fill(header.begin() + 148, header.begin() + 156, ' ');
    unsigned int checksum = 0;
    for (const char byte : header) {
      checksum += static_cast<unsigned char>(byte);
    }
    std::snprintf(header.data() + 148, 8, "%06o", checksum);
    archive.append(header.data(), header.size());
    archive += payload;
    archive.append((512 - payload.size() % 512) % 512, '\0');
  }
  archive.append(1024, '\0');
  return archive;
}

void u32(std::string &output, std::uint32_t value) {
  for (int index = 0; index < 4; ++index) {
    output += static_cast<char>((value >> (index * 8U)) & 0xffU);
  }
}

void text(std::string &output, const std::string &value) {
  u32(output, static_cast<std::uint32_t>(value.size()));
  output += value;
}

auto modern_cp() -> std::string {
  std::string core = "CSP2";
  u32(core, 2);
  core.append(8 + 50 + 4 + 8 * 1024 * 2 + 1, '\0');
  text(core, "");
  text(core, "");
  text(core, "\xe2\x98\x83\xf0\x9f\x98\x80");
  core.append(1 + 2 + 2 + 8 + 2 + 2, '\0');
  text(core, "");
  text(core, "");
  core.append(2 + 4 + 16 + 16 + 8, '\0');
  std::string trailer(1, '\0');
  text(trailer, "sc_rna");
  text(trailer, "high");
  text(trailer, "2.0.0");
  trailer.append(1 + 4 + 1 + 1 + 1 + 1 + 4 + 1 + 1 + 1 + 2 + 2 + 1, '\0');
  u32(core, static_cast<std::uint32_t>(trailer.size()));
  core += trailer;
  return core;
}

void write(const fs::path &path, const std::string &contents) {
  std::ofstream output(path, std::ios::binary);
  output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  output.close();
  require(static_cast<bool>(output), "Cannot write test archive.");
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Cannot read test output.");
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

void expect_failure(const fs::path &path, const std::string &contents,
                    const std::string &expected) {
  write(path, contents);
  try {
    static_cast<void>(archive_spec::check_archive(path));
  } catch (const std::runtime_error &error) {
    require(std::string(error.what()).find(expected) != std::string::npos,
            "Archive was rejected for an unexpected reason.");
    return;
  }
  throw std::runtime_error("Malformed archive was accepted.");
}

auto fixture_paths() -> std::vector<fs::path> {
  std::vector<fs::path> paths;
  for (const auto &entry :
       fs::recursive_directory_iterator(SPRING_SPEC_FIXTURES)) {
    if (entry.is_regular_file() && (entry.path().extension() == ".sp" ||
                                    entry.path().extension() == ".spring")) {
      paths.push_back(entry.path());
    }
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}

void synthetic(const std::string &self) {
  const auto root =
      fs::temp_directory_path() /
      ("spring-spec-test-" + std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Test directory already exists.");
  const auto path = root / "input.sp";
  const std::string cp(64, '\0');
  const std::string integrity =
      "version=SPRING2_INTEGRITY_V1\n"
      "root=a15fb00807677f8ec9ae29eec3edab537a654b81495c1a14cce129d6b7c2dae1\n"
      "member=cp.bin\t"
      "f5a5fd42d16a20302798ef6ed309979b43003d2320d9f0e8ea9831a92759fb4b\n";
  write(path, tar({{"cp.bin", cp}, {"integrity.meta", integrity}}));
  const auto valid = archive_spec::check_archive(path);
  require(valid.size() == 1 && !valid.front().params,
          "Valid legacy archive was not recognized.");
  write(path, tar({{std::string(100, 'a'), "extra"}, {"cp.bin", cp}}));
  require(archive_spec::check_archive(path).size() == 1,
          "A full-length tar header name was not accepted.");
  auto pax = tar({{"pax", "15 path=cp.bin\n"}, {"placeholder", cp}});
  pax[156] = 'x';
  std::fill(pax.begin() + 148, pax.begin() + 156, ' ');
  unsigned int checksum = 0;
  for (std::size_t index = 0; index < 512; ++index) {
    checksum += static_cast<unsigned char>(pax[index]);
  }
  std::snprintf(pax.data() + 148, 8, "%06o", checksum);
  write(path, pax);
  require(archive_spec::check_archive(path).size() == 1,
          "PAX path override was not applied.");
  const auto bundle =
      "version=SPRING2_BUNDLE_V1\nread_archive=reads.sp\nr1_name=reads.fq\n";
  write(path,
        tar({{"bundle.meta", bundle}, {"reads.sp", tar({{"cp.bin", cp}})}}));
  const auto nested = archive_spec::check_archive(path);
  require(nested.size() == 1 && nested[0].label == "input.sp/reads.sp",
          "Grouped archive was not read recursively.");
  expect_failure(path, tar({{"bundle.meta", bundle}}),
                 "references missing member");
  expect_failure(path, tar({{"cp.bin", cp + "x"}}), "cp.bin is truncated");
  expect_failure(path, tar({{"cp.bin", cp}, {"cp.bin", cp}}), "duplicate");
  expect_failure(
      path,
      tar({{"cp.bin", std::string(64, 'x')}, {"integrity.meta", integrity}}),
      "SHA-256 mismatch");
  auto bad_tar = tar({{"cp.bin", cp}});
  bad_tar[0] = 'X';
  expect_failure(path, bad_tar, "tar header checksum mismatch");
  const auto json = test_support::Json::parse(
      R"({"note":"\u2603\ud83d\ude00\b\f","flag":true,"empty":null})");
  require(json.at("note").string() == "\xe2\x98\x83\xf0\x9f\x98\x80\b\f" &&
              json.at("flag").boolean() && json.at("empty").is_null(),
          "JSON escapes or primitive values were parsed incorrectly.");
  const auto capture = root / "report.json";
  const fs::path fixture =
      fs::path(SPRING_SPEC_FIXTURES) / "1.0.0" / "dna_se_fastq.sp";
  const std::vector<std::string> command = {
      SPRING_SPEC_TOOL, "--json", "--spring2", self, fixture.string()};
  auto process = spring::platform::run_process(command, &capture);
  require(process.launch_error.empty() && process.status == 0 &&
              test_support::Json::parse(read(capture))
                      .items()
                      .at(0)
                      .at("status")
                      .string() == "ok",
          "Preview with diagnostic stderr was not cross-checked.");
  require(spring::platform::set_environment("SPRING_SPEC_FAKE_MISMATCH", "1"),
          "Cannot set preview test environment.");
  process = spring::platform::run_process(command, &capture);
  require(
      spring::platform::set_environment("SPRING_SPEC_FAKE_MISMATCH", nullptr),
      "Cannot clear preview test environment.");
  const auto mismatch = test_support::Json::parse(read(capture)).items().at(0);
  require(process.launch_error.empty() && process.status != 0 &&
              mismatch.at("status").string() == "mismatch" &&
              !mismatch.at("differences").items().empty(),
          "Preview parameter mismatch was not reported.");
  const std::vector<std::string> missing_command = {
      SPRING_SPEC_TOOL, "--json", "--spring2", (root / "missing").string(),
      fixture.string()};
  process = spring::platform::run_process(missing_command, &capture);
  const auto missing = test_support::Json::parse(read(capture)).items().at(0);
  require(process.launch_error.empty() && process.status != 0 &&
              missing.at("status").string() == "violation" &&
              missing.at("cp").items().size() == 1,
          "Preview launch failure lost the parsed archive result.");
#ifdef _WIN32
  const auto unicode_archive = root / L"\u2603.sp";
  require(fs::copy_file(fixture, unicode_archive),
          "Cannot copy Unicode fixture.");
  process = spring::platform::run_process(
      {SPRING_SPEC_TOOL, "--json", "--spring2", self, unicode_archive.string()},
      &capture);
  require(process.launch_error.empty() && process.status == 0,
          "Cannot check and preview a Unicode Windows archive path.");
  fs::remove(unicode_archive);
#endif
  write(path, tar({{"cp.bin", modern_cp()}}));
  const std::vector<std::string> modern_command = {
      SPRING_SPEC_TOOL, "--json", "--spring2", self, path.string()};
  process = spring::platform::run_process(modern_command, &capture);
  require(process.launch_error.empty() && process.status == 0,
          "Unicode preview note was not cross-checked.");
  require(
      spring::platform::set_environment("SPRING_SPEC_FAKE_UNSUPPORTED", "1"),
      "Cannot set preview rejection environment.");
  process = spring::platform::run_process(modern_command, &capture);
  require(spring::platform::set_environment("SPRING_SPEC_FAKE_UNSUPPORTED",
                                            nullptr),
          "Cannot clear preview rejection environment.");
  require(process.launch_error.empty() && process.status == 0 &&
              test_support::Json::parse(read(capture))
                      .items()
                      .at(0)
                      .at("status")
                      .string() == "ok",
          "Explicit unsupported-assay rejection was not accepted.");
  fs::remove(capture);
  fs::remove(path);
  require(fs::remove(root), "Cannot remove test directory.");
}

auto fake_preview(const fs::path &path) -> int {
  const auto results = archive_spec::check_archive(path);
  require(results.size() == 1 && results[0].params.has_value(),
          "Fake preview requires one current archive.");
  const auto &params = *results[0].params;
  if (std::getenv("SPRING_SPEC_FAKE_UNSUPPORTED") != nullptr) {
    std::cout
        << R"({"status":"error","error":"Unsupported assay-specific archive"})"
        << '\n';
    return 1;
  }
  const bool mismatch = std::getenv("SPRING_SPEC_FAKE_MISMATCH") != nullptr;
  std::cerr << "preview diagnostics must not be mixed into JSON\n";
  spring::json_writer json(std::cout);
  json.begin_object();
  json.key("format");
  json.begin_object();
  json.field("archive_format_version", params.format_version);
  json.field("digests_present", params.digests_present);
  json.field("digest_length_framed", params.digest_length_framed);
  json.field("compressor_version", params.compressor_version);
  json.end_object();
  json.key("mode");
  json.begin_object();
  json.field("paired_end", mismatch ? !params.paired_end : params.paired_end);
  json.field("fasta", params.fasta_mode);
  json.field("encoder", params.long_flag ? "long" : "short");
  json.field("grouped", false);
  json.end_object();
  json.key("preserve");
  json.begin_object();
  json.field("order", params.preserve_order);
  json.field("ids", params.preserve_id);
  json.field("quality", params.preserve_quality);
  json.end_object();
  json.field("compression_level", params.compression_level);
  json.key("note");
  if (params.note.empty()) {
    json.null_value();
  } else {
    json.value(params.note);
  }
  json.end_object();
  json.finish();
  return 0;
}

void report_fixtures() {
  spring::json_writer json(std::cout);
  json.begin_array();
  for (const auto &path : fixture_paths()) {
    const auto results = archive_spec::check_archive(path);
    json.begin_object();
    json.field("archive", path.string());
    json.key("cp");
    json.begin_array();
    for (const auto &result : results) {
      if (result.params) {
        json.begin_object();
        json.field("label", result.label);
        json.field("format_version", result.params->format_version);
        json.field("paired_end", result.params->paired_end);
        json.field("preserve_order", result.params->preserve_order);
        json.field("preserve_quality", result.params->preserve_quality);
        json.field("preserve_id", result.params->preserve_id);
        json.field("long_flag", result.params->long_flag);
        json.field("fasta_mode", result.params->fasta_mode);
        json.field("digests_present", result.params->digests_present);
        json.field("digest_length_framed", result.params->digest_length_framed);
        json.field("compression_level", result.params->compression_level);
        json.field("note", result.params->note);
        json.field("assay", result.params->assay);
        json.field("compressor_version", result.params->compressor_version);
        json.end_object();
      }
    }
    json.end_array();
    json.field("status", "ok");
    json.end_object();
  }
  json.end_array();
  json.finish();
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    if (argc == 4 && std::string(argv[1]) == "-p" &&
        std::string(argv[2]) == "--json") {
      return fake_preview(argv[3]);
    } else if (argc == 2 && std::string(argv[1]) == "--report") {
      report_fixtures();
    } else {
      synthetic(argv[0]);
      const auto paths = fixture_paths();
      require(!paths.empty(), "No compatibility fixtures found.");
      for (const auto &path : paths) {
        require(!archive_spec::check_archive(path).empty(),
                "Fixture produced no archive results.");
      }
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
