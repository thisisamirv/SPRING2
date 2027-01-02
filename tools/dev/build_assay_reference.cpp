#include "assay_reference.h"
#include "recount3_http.h"
#include "recount3_snapshot.h"
#include "sha256.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#ifdef _MSC_VER
#include <corecrt_wstdio.h>
#endif

namespace {
namespace fs = std::filesystem;
constexpr std::string_view kGenomeSha256 =
    "c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4";
constexpr std::string_view kAnnotationSha256 =
    "d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4";
constexpr std::string_view kRecurrentJunctionsSha256 =
    "5c0d46d369f9aacc5ea4eb4225a595bad3bf1b4ffb1a346dfd71b7e82eebc4b8";
constexpr std::string_view kRecurrentSamplesSha256 =
    "2382b10460b858093eae55e119b8c7fdcc335ffdd1d4d5d53168bbc17af0003c";
constexpr std::string_view kReferenceSha256 =
    "870d35a5cff4796ae1c737504f797ad565e158fbf1eddf2d1ca7442678f547a9";

struct Options {
  fs::path genome;
  fs::path annotation;
  fs::path recurrent_junctions;
  fs::path recurrent_samples;
  fs::path output;
  bool help = false;
  bool update_recount3 = false;
  bool force = false;
  bool threads_set = false;
  unsigned int threads =
      std::max(1U, std::thread::hardware_concurrency() > 1
                       ? std::thread::hardware_concurrency() - 1
                       : 1U);
};

auto parse_args(std::span<char *const> arguments) -> Options {
  Options options;
  auto current = arguments.begin();
  if (current != arguments.end()) {
    ++current;
  }
  while (current != arguments.end()) {
    const std::string arg(*current++);
    if (arg == "--help" || arg == "-h") {
      std::cout << "Usage: spring-build-assay-reference --genome hg38.fa.gz "
                   "--annotation gencode.v49.annotation.gtf.gz --output PATH "
                   "--recurrent-junctions recount3_srav3h_junctions.tsv "
                   "--recurrent-samples recount3_srav3h_samples.tsv "
                   "[--threads N]\n"
                   "       spring-build-assay-reference --update-recount3 "
                   "--annotation gencode.v49.annotation.gtf.gz "
                   "--recurrent-samples recount3_srav3h_samples.tsv "
                   "--output PATH [--force]\n";
      options.help = true;
      return options;
    }
    if (arg == "--update-recount3") {
      options.update_recount3 = true;
      continue;
    }
    if (arg == "--force") {
      options.force = true;
      continue;
    }
    const auto equals = arg.find('=');
    const auto name = arg.substr(0, equals);
    if (name != "--genome" && name != "--annotation" && name != "--output" &&
        name != "--recurrent-junctions" && name != "--recurrent-samples" &&
        name != "--threads") {
      throw std::runtime_error("Invalid argument: " + arg);
    }
    std::string value;
    if (equals != std::string::npos) {
      value = arg.substr(equals + 1);
    } else if (current != arguments.end()) {
      value = *current++;
    } else {
      throw std::runtime_error("Missing value for " + name);
    }
    if (name == "--genome") {
      options.genome = value;
    } else if (name == "--annotation") {
      options.annotation = value;
    } else if (name == "--recurrent-junctions") {
      options.recurrent_junctions = value;
    } else if (name == "--recurrent-samples") {
      options.recurrent_samples = value;
    } else if (name == "--output") {
      options.output = value;
    } else {
      options.threads_set = true;
      const auto *const begin = value.data();
      const auto *const end =
          std::next(begin, static_cast<std::ptrdiff_t>(value.size()));
      const auto result = std::from_chars(begin, end, options.threads);
      if (result.ec != std::errc{} || result.ptr != end ||
          options.threads == 0) {
        throw std::runtime_error("--threads must be at least 1");
      }
    }
  }
  if (options.update_recount3) {
    if (options.annotation.empty() || options.recurrent_samples.empty() ||
        options.output.empty()) {
      throw std::runtime_error("--update-recount3 requires --annotation, "
                               "--recurrent-samples, and --output");
    }
    if (!options.genome.empty() || !options.recurrent_junctions.empty() ||
        options.threads_set) {
      throw std::runtime_error(
          "--genome, --recurrent-junctions, and --threads are not valid "
          "with --update-recount3");
    }
  } else if (options.force) {
    throw std::runtime_error("--force is only valid with --update-recount3");
  } else if (options.genome.empty() || options.annotation.empty() ||
             options.recurrent_junctions.empty() ||
             options.recurrent_samples.empty() || options.output.empty()) {
    throw std::runtime_error("--genome, --annotation, --recurrent-junctions, "
                             "--recurrent-samples, and --output are required");
  }
  return options;
}

void verify(const fs::path &path, std::string_view expected) {
  const auto digest = spring::sha256_to_hex(spring::sha256_file(path.string()));
  if (digest != expected) {
    throw std::runtime_error("SHA-256 mismatch for " + path.string() + ": " +
                             digest);
  }
}

using output_file = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;

auto open_output(const fs::path &path, bool force) -> output_file {
#ifdef _MSC_VER
  std::FILE *output = nullptr;
  // _wfopen_s sets output to null on failure.
  static_cast<void>(_wfopen_s(&output, path.c_str(), force ? L"wb" : L"wbx"));
  return {output, &std::fclose};
#elif defined(_WIN32)
  return {_wfopen(path.c_str(), force ? L"wb" : L"wbx"), &std::fclose};
#else
  return {std::fopen(path.c_str(), force ? "wb" : "wbx"), &std::fclose};
#endif
}

void write_output(const fs::path &path, const std::string &contents,
                  bool force = false) {
  auto output = open_output(path, force);
  if (output == nullptr) {
    throw std::runtime_error("Cannot create output: " + path.string());
  }
  const bool written = std::fwrite(contents.data(), 1, contents.size(),
                                   output.get()) == contents.size();
  const bool closed = std::fclose(output.release()) == 0;
  if (!written || !closed) {
    throw std::runtime_error("Cannot write output: " + path.string());
  }
}

void update_snapshot(const Options &options) {
  constexpr int kHttpOk = 200;
  verify(options.annotation, kAnnotationSha256);
  verify(options.recurrent_samples, kRecurrentSamplesSha256);
  const auto regions = recount3_snapshot::read_regions(
      options.annotation, assay_reference::default_config().transcripts);
  std::ifstream input(options.recurrent_samples, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot open sample cohort: " +
                             options.recurrent_samples.string());
  }
  const auto samples = recount3_snapshot::read_samples(input);
  const auto response =
      recount3_http::get(recount3_snapshot::request_path(regions, samples));
  if (response.status != kHttpOk) {
    throw std::runtime_error("Snaptron returned HTTP " +
                             std::to_string(response.status));
  }
  std::istringstream body(response.body);
  const auto snapshot = recount3_snapshot::annotate(body, regions);
  if (!options.output.parent_path().empty()) {
    fs::create_directories(options.output.parent_path());
  }
  write_output(options.output, snapshot.text, options.force);
  std::cout << "Wrote " << snapshot.rows
            << " owner-mapped junction rows; skipped " << snapshot.skipped
            << " ambiguous rows\n";
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    const auto options =
        parse_args(std::span(argv, static_cast<std::size_t>(argc)));
    if (options.help) {
      return 0;
    }
    if (fs::exists(options.output) && !options.force) {
      throw std::runtime_error("Output already exists: " +
                               options.output.string());
    }
    if (options.update_recount3) {
      update_snapshot(options);
      return 0;
    }
    std::cerr << "Verifying input checksums...\n";
    verify(options.genome, kGenomeSha256);
    verify(options.annotation, kAnnotationSha256);
    verify(options.recurrent_junctions, kRecurrentJunctionsSha256);
    verify(options.recurrent_samples, kRecurrentSamplesSha256);
    const auto result = assay_reference::build(
        {
            .genome = options.genome,
            .annotation = options.annotation,
            .recurrent_junctions = options.recurrent_junctions,
            .recurrent_samples = options.recurrent_samples,
        },
        assay_reference::default_config(), options.threads);
    const auto digest = spring::sha256_to_hex(spring::sha256_bytes(result));
    if (digest != kReferenceSha256) {
      throw std::runtime_error("Generated reference SHA-256 mismatch: " +
                               digest);
    }
    write_output(options.output, result);
    std::cout << "Created " << options.output.string() << " (SHA-256 " << digest
              << ")\n";
    return 0;
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs("Error: ", stderr));
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  }
}
