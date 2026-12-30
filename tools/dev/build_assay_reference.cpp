#include "assay_reference.h"
#include "sha256.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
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
constexpr std::string_view kReferenceSha256 =
    "ce308bc51384fe00b4ab2055e9a1a7a84cff6e087df2936765fbf8a7c1ba89da";

struct Options {
  fs::path genome;
  fs::path annotation;
  fs::path output;
  bool help = false;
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
                   "[--threads N]\n";
      options.help = true;
      return options;
    }
    const auto equals = arg.find('=');
    const auto name = arg.substr(0, equals);
    if (name != "--genome" && name != "--annotation" && name != "--output" &&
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
    } else if (name == "--output") {
      options.output = value;
    } else {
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
  if (options.genome.empty() || options.annotation.empty() ||
      options.output.empty()) {
    throw std::runtime_error(
        "--genome, --annotation, and --output are required");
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

void write_new(const fs::path &path, const std::string &contents) {
  using output_file = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;
#ifdef _MSC_VER
  std::FILE *opened = nullptr;
  const auto open_error = _wfopen_s(&opened, path.c_str(), L"wbx");
  output_file output(opened, &std::fclose);
  if (open_error != 0) {
    if (output != nullptr && std::fclose(output.release()) != 0) {
      throw std::runtime_error("Cannot close output: " + path.string());
    }
    throw std::runtime_error("Cannot create output: " + path.string());
  }
#elif defined(_WIN32)
  output_file output(_wfopen(path.c_str(), L"wbx"), &std::fclose);
#else
  output_file output(std::fopen(path.c_str(), "wbx"), &std::fclose);
#endif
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
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    const auto options =
        parse_args(std::span(argv, static_cast<std::size_t>(argc)));
    if (options.help) {
      return 0;
    }
    if (fs::exists(options.output)) {
      throw std::runtime_error("Output already exists: " +
                               options.output.string());
    }
    std::cerr << "Verifying input checksums...\n";
    verify(options.genome, kGenomeSha256);
    verify(options.annotation, kAnnotationSha256);
    const auto result = assay_reference::build(
        {.genome = options.genome, .annotation = options.annotation},
        assay_reference::default_config(), options.threads);
    const auto digest = spring::sha256_to_hex(spring::sha256_bytes(result));
    if (digest != kReferenceSha256) {
      throw std::runtime_error("Generated reference SHA-256 mismatch: " +
                               digest);
    }
    write_new(options.output, result);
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
