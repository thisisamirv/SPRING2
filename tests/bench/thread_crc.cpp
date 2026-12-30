// Probes thread-count sensitivity by comparing CRC output across runs.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "benchmark_inputs.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <regex>
#include <set>
#include <string>
#include <string_view>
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
  const std::regex pattern(std::string(name) + R"(=(\d+))");
  std::smatch match;
  return std::regex_search(output, match, pattern) ? match.str(1) : "N/A";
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

void print_crc_summary(const std::vector<Result> &results) {
  print_line("\n=== CRC COMPARISON ===");
  bool all_same = true;
  for (std::size_t field = 0; field < kCrcNames.size(); ++field) {
    std::set<std::string> values;
    for (const Result &result : results) {
      if (result.crcs.at(field) != "N/A") {
        values.insert(result.crcs.at(field));
      }
    }
    if (values.empty()) {
      continue;
    }
    std::string joined;
    for (const std::string &value : values) {
      joined += (joined.empty() ? "" : ", ") + value;
    }
    all_same = all_same && values.size() == 1;
    print_line(std::string(kCrcNames.at(field)) +
               (values.size() > 1 ? " varies: " : ": ") + joined);
  }
  if (results.empty()) {
    print_line("\nNo compression runs completed; CRCs are unavailable.");
  } else if (all_same) {
    print_line("\nCRC values are CONSISTENT across all thread counts.");
    print_line("The issue is in decompression, not compression.");
  } else {
    print_line("\nCRC values VARY across thread counts!");
    print_line("This indicates a race condition during compression.");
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
      ++passed;
      append(passing, threads);
    } else {
      print_line("  Decompression FAILED");
      ++failed;
      append(failing, threads);
      for (const std::string_view marker : kMismatchMarkers) {
        if (decompression.output.find(std::string(marker) +
                                      " digest mismatch") !=
            std::string::npos) {
          print_line("    - " + std::string(marker) + " mismatch");
        }
      }
    }
    result.archive_megabytes =
        fs::exists(archive)
            ? static_cast<double>(fs::file_size(archive)) / kBytesPerMebibyte
            : 0.0;
    results.push_back(result);
    if (clean) {
      fs::remove(archive);
      remove_outputs(directory, restored.filename().string());
    }
  }

  print_line("\n\n=== RESULTS SUMMARY ===");
  for (const Result &result : results) {
    print_line("threads=" + std::to_string(result.threads) +
               " status=" + (result.passed ? "PASS" : "FAIL") +
               " compress_s=" + format_fixed(result.compress_seconds, 1) +
               " decompress_s=" + format_fixed(result.decompress_seconds, 1) +
               " archive_mb=" + format_fixed(result.archive_megabytes, 2));
  }
  print_crc_summary(results);
  const std::string total = std::to_string(passed + failed);
  print_line("\n=== PASS/FAIL PATTERN ===");
  print_line("Passed: " + std::to_string(passed) + " / " + total);
  print_line("Failed: " + std::to_string(failed) + " / " + total);
  if (failed == 0) {
    print_line("\nAll tests PASSED! Issue may be intermittent.");
  } else if (passed == 0) {
    print_line("\nAll tests FAILED! Issue is systematic.");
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
