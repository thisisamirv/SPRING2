// spring-bench: entry point and the small round-trip benchmark.

#include "runner_common.h"
#include <iostream>

namespace spring::bench {

auto run_quick(const std::vector<std::string> &args) -> int {
  if (args.size() > 1) {
    throw std::runtime_error("Usage: spring-bench quick [input_fastq]");
  }
  const fs::path input = args.empty()
                             ? root_dir() / "data" / "fixtures" / "fixture_1.fastq"
                             : fs::absolute(args.front());
  const fs::path binary = spring_binary();
  ensure_spring_binary(binary);
  if (!fs::is_regular_file(input)) {
    throw std::runtime_error("Input FASTQ does not exist: " + input.string());
  }
  const fs::path base = root_dir() / "out" / "tests" / "bench" / "small";
  fs::create_directories(base / "runs");

  fs::path name = input.filename();
  if (name.extension() == ".gz") {
    name = name.stem();
  }
  const std::string stem = name.stem().string();
  const fs::path archive = base / "runs" / (stem + ".sp");
  const fs::path restored = base / "runs" / (stem + ".roundtrip.fastq");
  const std::string threads = std::to_string(std::stoi(env_or("THREADS", "8")));

  RunOptions options;
  options.log_path = base / "logs" / (stem + ".compress.log");
  const CommandMetrics compression =
      run_process({binary.string(), "-c", "--R1", input.string(), "-o",
                   archive.string(), "-t", threads, "-q", "lossless"},
                  options);
  options.log_path = base / "logs" / (stem + ".decompress.log");
  const CommandMetrics decompression =
      run_process({binary.string(), "-d", "--unzip", "-i", archive.string(),
                   "-o", restored.string()},
                  options);
  const bool matched = fastq_match({input}, {restored});
  print_line(
      "Compressed size: " +
      format_thousands(static_cast<std::int64_t>(fs::file_size(archive))) +
      " bytes");
  print_line("Compression time: " +
             format_fixed(compression.elapsed_seconds, 3) + "s");
  print_line("Decompression time: " +
             format_fixed(decompression.elapsed_seconds, 3) + "s");
  print_line(std::string("FASTQ match (normalized): ") +
             (matched ? "YES" : "NO"));
  return matched ? 0 : 1;
}

namespace {

constexpr std::string_view kUsage =
    "Usage: spring-bench <command>\n"
    "  quick [input_fastq]  small lossless round trip\n"
    "  regression           CI performance guard and JSON report\n"
    "  prepare-inputs       download the large paired-end inputs\n"
    "  thread-crc           compare CRCs across thread counts\n"
    "  memory|disk|legacy   comparison run that stores a JSON result\n"
    "  report               print tables from the stored results\n"
    "  vendor [options]     compare vendored-library benchmarks to baseline";

auto dispatch(const std::string &command, const std::vector<std::string> &args)
    -> int {
  if (command == "quick") {
    return run_quick(args);
  }
  if (command == "vendor") {
    return run_vendor(args);
  }
  if (!args.empty()) {
    throw std::runtime_error(command + " takes no arguments.");
  }
  if (command == "regression") {
    return run_regression();
  }
  if (command == "prepare-inputs") {
    return run_prepare_inputs();
  }
  if (command == "thread-crc") {
    return run_thread_crc();
  }
  if (command == "memory") {
    return run_comparison("current_memory");
  }
  if (command == "disk") {
    return run_comparison("current_disk");
  }
  if (command == "legacy") {
    return run_comparison("legacy");
  }
  if (command == "report") {
    return run_report();
  }
  std::cerr << kUsage << '\n';
  return 2;
}

} // namespace
} // namespace spring::bench

auto main(int argc, char **argv) -> int {
  try {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) {
      std::cerr << spring::bench::kUsage << '\n';
      return 2;
    }
    return spring::bench::dispatch(args.front(),
                                   {args.begin() + 1, args.end()});
  } catch (const std::exception &error) {
    std::cerr << "spring-bench: " << error.what() << '\n';
    return 1;
  }
}
