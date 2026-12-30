// Probes thread-count sensitivity by comparing CRC output across runs.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "benchmark_inputs.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace spring::bench {
namespace {

constexpr std::array<std::string_view, 6> kCrcNames{
    "sequence_crc_1", "quality_crc_1", "id_crc_1",
    "sequence_crc_2", "quality_crc_2", "id_crc_2",
};
constexpr std::array<std::string_view, 6> kMismatchMarkers{
    "Stream 1 sequence", "Stream 1 quality", "Stream 1 ID",
    "Stream 2 sequence", "Stream 2 quality", "Stream 2 ID",
};
constexpr double kBytesPerMebibyte = 1024.0 * 1024.0;

struct Result {
  int threads = 0;
  bool passed = false;
  double compress_seconds = 0.0;
  double decompress_seconds = 0.0;
  double archive_megabytes = 0.0;
  std::array<std::string, kCrcNames.size()> crcs;
};

auto extract_crc(const std::string &output, std::string_view name)
    -> std::string {
  const std::regex pattern("(^|[ \t,])" + std::string(name) +
                           R"(=(\d+)(?=,|\r|\n|$))");
  std::smatch match;
  if (!std::regex_search(output, match, pattern)) {
    return "N/A";
  }
  const std::string text = match.str(2);
  std::uint32_t value = 0;
  const auto *const end =
      std::next(text.data(), static_cast<std::ptrdiff_t>(text.size()));
  const auto parsed = std::from_chars(text.data(), end, value);
  return parsed.ec == std::errc{} && parsed.ptr == end ? std::to_string(value)
                                                       : "N/A";
}

void remove_outputs(const fs::path &directory, const std::string &prefix) {
  std::vector<fs::path> stale;
  for (const auto &entry : fs::directory_iterator(directory)) {
    if (entry.path().filename().string().starts_with(prefix)) {
      stale.push_back(entry.path());
    }
  }
  for (const fs::path &path : stale) {
    fs::remove(path);
  }
}

void print_crc_summary(std::vector<Result> &results) {
  print_line("\n=== CRC COMPARISON ===");
  bool all_valid = !results.empty();
  for (std::size_t field = 0; field < kCrcNames.size(); ++field) {
    std::set<std::string> values;
    std::string details;
    for (Result &result : results) {
      const std::string &crc = result.crcs.at(field);
      details += (details.empty() ? "" : ", ") +
                 std::to_string(result.threads) + " thread(s)=" + crc;
      if (crc == "N/A") {
        result.passed = false;
        all_valid = false;
      } else {
        values.insert(crc);
      }
    }
    if (values.size() > 1) {
      all_valid = false;
      for (Result &result : results) {
        result.passed = false;
      }
    }
    if (!results.empty()) {
      print_line(std::string(kCrcNames.at(field)) +
                 (values.size() > 1 ? " varies: " : ": ") + details);
    }
  }
  if (results.empty()) {
    print_line("\nNo compression runs completed; CRCs are unavailable.");
  } else if (all_valid) {
    print_line("\nCRC values are consistent across completed compression "
               "runs.");
  } else {
    print_line("\nCRC validation FAILED: values are missing, invalid, or "
               "inconsistent.");
  }
}

} // namespace

auto run_thread_crc() -> int {
  const fs::path binary = spring_binary();
  const fs::path directory =
      root_dir() / "out" / "tests" / "bench" / "thread_test";
  fs::create_directories(directory);
  ensure_spring_binary(binary);
  print_line("=== CRC Threading Test ===");
  print_line("Testing different thread counts with HG001 NovaSeq WES IDT 50x "
             "dataset");

  std::vector<Result> results;
  std::string passing;
  std::string failing;
  int passed = 0;
  int failed = 0;
  const auto append = [](std::string &list, int threads) {
    list += (list.empty() ? "" : ", ") + std::to_string(threads);
  };
  const bool clean = env_or("SPRING_BENCH_CLEAN_OUTPUTS", "") == "1";
  RunOptions options;
  options.echo = false;
  options.check = false;
  for (const int threads : {1, 2, 4, 8}) {
    print_line("\n--- Testing with " + std::to_string(threads) +
               " thread(s) ---");
    const std::string suffix = std::to_string(threads);
    const fs::path archive = directory / ("test_t" + suffix + ".sp");
    const fs::path restored = directory / ("out_t" + suffix + ".fastq");
    remove_outputs(directory, restored.filename().string());
    fs::remove(archive);

    const CommandMetrics compression = run_process(
        {
            binary.string(),
            "-v",
            "debug",
            "-c",
            "--R1",
            big_input_path(1).string(),
            "--R2",
            big_input_path(2).string(),
            "-o",
            archive.string(),
            "-t",
            suffix,
        },
        options);
    if (compression.return_code != 0) {
      print_line("  Compression FAILED (exit code " +
                 std::to_string(compression.return_code) + ")\n" +
                 compression.output);
      ++failed;
      append(failing, threads);
      if (clean) {
        fs::remove(archive);
      }
      continue;
    }
    if (!fs::is_regular_file(archive) || fs::file_size(archive) == 0) {
      print_line("  Compression FAILED: archive is missing or empty.");
      ++failed;
      append(failing, threads);
      if (clean) {
        fs::remove(archive);
      }
      continue;
    }
    Result result;
    result.threads = threads;
    result.compress_seconds = compression.elapsed_seconds;
    for (std::size_t field = 0; field < kCrcNames.size(); ++field) {
      result.crcs.at(field) =
          extract_crc(compression.output, kCrcNames.at(field));
    }
    print_line("  Compression OK (" + format_fixed(result.compress_seconds, 1) +
               "s)");
    print_line("  Compression CRCs:");
    for (std::size_t stream = 0; stream < 2; ++stream) {
      const std::size_t base = stream * 3;
      print_line("    Stream " + std::to_string(stream + 1) + ": seq=" +
                 result.crcs.at(base) + " qual=" + result.crcs.at(base + 1) +
                 " id=" + result.crcs.at(base + 2));
    }

    const CommandMetrics decompression = run_process(
        {
            binary.string(),
            "-v",
            "debug",
            "-d",
            "-i",
            archive.string(),
            "-o",
            restored.string(),
        },
        options);
    result.decompress_seconds = decompression.elapsed_seconds;
    result.passed =
        decompression.return_code == 0 &&
        decompression.output.find("digest mismatch") == std::string::npos;
    if (result.passed) {
      print_line("  Decompression OK (" +
                 format_fixed(result.decompress_seconds, 1) + "s)");
    } else {
      print_line("  Decompression FAILED (exit code " +
                 std::to_string(decompression.return_code) + ")");
      for (const std::string_view marker : kMismatchMarkers) {
        if (decompression.output.find(std::string(marker) +
                                      " digest mismatch") !=
            std::string::npos) {
          print_line("    - " + std::string(marker) + " mismatch");
        }
      }
      if (!decompression.output.empty()) {
        print_line(decompression.output);
      }
    }
    result.archive_megabytes =
        static_cast<double>(fs::file_size(archive)) / kBytesPerMebibyte;
    results.push_back(result);
    if (clean) {
      fs::remove(archive);
      remove_outputs(directory, restored.filename().string());
    }
  }

  print_crc_summary(results);
  print_line("\n\n=== RESULTS SUMMARY ===");
  for (const Result &result : results) {
    if (result.passed) {
      ++passed;
      append(passing, result.threads);
    } else {
      ++failed;
      append(failing, result.threads);
    }
    print_line("threads=" + std::to_string(result.threads) +
               " status=" + (result.passed ? "PASS" : "FAIL") +
               " compress_s=" + format_fixed(result.compress_seconds, 1) +
               " decompress_s=" + format_fixed(result.decompress_seconds, 1) +
               " archive_mb=" + format_fixed(result.archive_megabytes, 2));
  }
  const std::string total = std::to_string(passed + failed);
  print_line("\n=== PASS/FAIL PATTERN ===");
  print_line("Passed: " + std::to_string(passed) + " / " + total);
  print_line("Failed: " + std::to_string(failed) + " / " + total);
  if (failed == 0) {
    print_line("\nAll tests PASSED!");
  } else if (passed == 0) {
    print_line("\nAll tests FAILED!");
  } else {
    print_line("\nMixed results. Check if failures correlate with thread "
               "count.");
    print_line("Passing thread counts: " + passing);
    print_line("Failing thread counts: " + failing);
  }
  print_line("\n=== TEST COMPLETE ===");
  return failed > 0 ? 1 : 0;
}

} // namespace spring::bench
