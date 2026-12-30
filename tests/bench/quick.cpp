// Small lossless round-trip benchmark.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "sequence_files.h"

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace spring::bench {

using test_support::fastq_match;

auto run_quick(const std::vector<std::string> &args) -> int {
  if (args.size() > 1) {
    throw std::runtime_error("Usage: spring-bench quick [input_fastq]");
  }
  const fs::path input =
      args.empty() ? root_dir() / "data" / "fixtures" / "fixture_1.fastq"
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
  const CommandMetrics compression = run_process(
      {
          binary.string(),
          "-c",
          "--R1",
          input.string(),
          "-o",
          archive.string(),
          "-t",
          threads,
          "-q",
          "lossless",
      },
      options);
  options.log_path = base / "logs" / (stem + ".decompress.log");
  const CommandMetrics decompression = run_process(
      {
          binary.string(),
          "-d",
          "--unzip",
          "-i",
          archive.string(),
          "-o",
          restored.string(),
      },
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

} // namespace spring::bench
