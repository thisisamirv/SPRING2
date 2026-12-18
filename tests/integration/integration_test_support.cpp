#include "integration_test_support.h"
#include "common/bounded_access.h"
#include "common/io_utils.h"
#include "common/tar_utils.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include <zlib.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// windows.h supplies architecture definitions required by SDK leaf headers.
// NOLINTNEXTLINE(misc-include-cleaner)
#include <windows.h>

#include <processenv.h>
// _putenv / _putenv_s are Microsoft CRT extensions declared by stdlib.h.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <stdlib.h>
#else
#include <sys/wait.h>
#endif

namespace integration_test_support {

namespace fs = std::filesystem;

namespace {

constexpr std::array<char, 4> kBaseCycle{'A', 'C', 'G', 'T'};
constexpr uint32_t kLcgMultiplier = 1664525U;
constexpr uint32_t kLcgIncrement = 1013904223U;
constexpr unsigned kLcgBaseShift = 30U;
constexpr uint32_t kAtacLcgSeed = 0x9E3779B9U;
constexpr uint32_t kAtacLcgMix = 2654435761U;
constexpr uint32_t kSparseAtacLcgSeed = 0x7F4A7C15U;
constexpr uint32_t kSparseAtacLcgMix = 2246822519U;
constexpr std::size_t kInflateChunk = static_cast<std::size_t>(1U << 15U);
constexpr int kGzipWindowBits = 16 + MAX_WBITS;

auto binary_trunc_mode() -> std::ios::openmode {
  return static_cast<std::ios::openmode>(
      static_cast<unsigned>(std::ios::binary) |
      static_cast<unsigned>(std::ios::trunc));
}

auto cycle_base(int left, int right) -> char {
  const auto index = static_cast<std::size_t>(
      (left + right) % static_cast<int>(kBaseCycle.size()));
  return kBaseCycle.at(index);
}

auto next_lcg(uint32_t state) -> uint32_t {
  return (state * kLcgMultiplier) + kLcgIncrement;
}

auto lcg_base(uint32_t state) -> char {
  const auto index = static_cast<std::size_t>((state >> kLcgBaseShift) & 3U);
  return kBaseCycle.at(index);
}

} // namespace

auto read_file_binary(const std::string &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  INFO("Unable to read file: " << path);
  REQUIRE(input.is_open());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto read_gzip_file_binary(const std::string &path) -> std::string {
  const std::string compressed = read_file_binary(path);
  std::vector<Bytef> input(compressed.begin(), compressed.end());

  z_stream stream{};
  stream.next_in = input.data();
  stream.avail_in = static_cast<uInt>(input.size());

  if (inflateInit2(&stream, kGzipWindowBits) != Z_OK) {
    throw std::runtime_error("Failed to initialize gzip inflater.");
  }

  std::string output;
  std::array<Bytef, kInflateChunk> buffer{};
  while (true) {
    stream.next_out = buffer.data();
    stream.avail_out = static_cast<uInt>(buffer.size());

    const int status = inflate(&stream, Z_NO_FLUSH);
    const std::size_t produced = buffer.size() - stream.avail_out;
    if (produced != 0) {
      std::array<char, kInflateChunk> chunk{};
      std::memcpy(chunk.data(), buffer.data(), produced);
      output.append(chunk.data(), produced);
    }

    if (status == Z_STREAM_END) {
      std::size_t offset =
          input.size() - static_cast<std::size_t>(stream.avail_in);
      inflateEnd(&stream);

      while (offset < input.size() && spring::at(input, offset) == 0) {
        ++offset;
      }

      if (offset == input.size()) {
        break;
      }

      stream = {};
      stream.next_in = spring::offset_data(input, offset);
      stream.avail_in = static_cast<uInt>(input.size() - offset);
      if (inflateInit2(&stream, kGzipWindowBits) != Z_OK) {
        throw std::runtime_error("Failed to initialize gzip inflater.");
      }
      continue;
    }

    if (status != Z_OK) {
      inflateEnd(&stream);
      throw std::runtime_error("Failed to inflate gzip data.");
    }
  }

  return output;
}

void write_fastq_record(std::ofstream &output, const std::string &id,
                        const std::string &sequence, const std::string &quality,
                        bool quality_header_has_id, bool use_crlf) {
  const char *eol = use_crlf ? "\r\n" : "\n";
  output << id << eol;
  output << sequence << eol;
  output << '+';
  if (quality_header_has_id && !id.empty() && id.front() == '@') {
    output << id.substr(1);
  }
  output << eol;
  output << quality << eol;
}

void create_custom_fastq(const std::string &path, int num_records,
                         bool quality_header_has_id, bool use_crlf,
                         int read_len) {
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < num_records; ++record) {
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }

    write_fastq_record(output, std::string("@custom_") + std::to_string(record),
                       sequence,
                       std::string(static_cast<std::size_t>(read_len), 'I'),
                       quality_header_has_id, use_crlf);
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_late_long_fastq(const std::string &path, int short_records,
                            int total_records, int short_len, int long_len) {
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < total_records; ++record) {
    const int read_len = record < short_records ? short_len : long_len;
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }
    write_fastq_record(
        output, std::string("@late_long_") + std::to_string(record), sequence,
        std::string(static_cast<std::size_t>(read_len), 'I'), false, false);
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_delayed_crlf_fastq(const std::string &path, int total_records,
                               int lf_records, int read_len) {
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < total_records; ++record) {
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }
    write_fastq_record(
        output, std::string("@delayed_crlf_") + std::to_string(record),
        sequence, std::string(static_cast<std::size_t>(read_len), 'I'), false,
        record >= lf_records);
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_custom_paired_fastqs(const std::string &r1_path,
                                 const std::string &r2_path, int num_records,
                                 bool r1_quality_header_has_id,
                                 bool r2_quality_header_has_id,
                                 bool r1_use_crlf, bool r2_use_crlf) {
  std::ofstream r1(r1_path, std::ios::binary);
  std::ofstream r2(r2_path, std::ios::binary);
  constexpr int read_len = 90;

  for (int record = 0; record < num_records; ++record) {
    std::string seq1;
    std::string seq2;
    seq1.reserve(read_len);
    seq2.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      seq1.push_back(cycle_base(record, base));
      seq2.push_back(cycle_base(record, base + 1));
    }

    write_fastq_record(
        r1, std::string("@pair_") + std::to_string(record) + "/1", seq1,
        std::string(read_len, 'I'), r1_quality_header_has_id, r1_use_crlf);
    write_fastq_record(
        r2, std::string("@pair_") + std::to_string(record) + "/2", seq2,
        std::string(read_len, 'J'), r2_quality_header_has_id, r2_use_crlf);
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_gzip_copy(const std::string &input_path,
                      const std::string &output_path, int level) {
  std::ifstream input(input_path, std::ios::binary);
  REQUIRE(input.is_open());

  std::ofstream output(output_path, binary_trunc_mode());
  REQUIRE(output.is_open());

  const std::string contents((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
  const std::string compressed = spring::gzip_compress_string(contents, level);
  output.write(compressed.data(),
               static_cast<std::streamsize>(compressed.size()));
}

void create_dummy_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  constexpr int read_len = 80;
  for (int record = 0; record < num_records; ++record) {
    std::string read;
    read.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      read.push_back(cycle_base(record, base));
    }

    ofs << "@read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(read_len, 'I') << "\n";
  }
}

void create_atac_like_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  static constexpr std::string_view kAdapter = "CTGTCTCTTATACACATCT";
  constexpr int read_len = 80;
  constexpr int overlap = static_cast<int>(kAdapter.size());

  for (int record = 0; record < num_records; ++record) {
    const int insert_len = read_len - overlap;
    std::string read;
    read.reserve(read_len);
    uint32_t state =
        kAtacLcgSeed ^ (static_cast<uint32_t>(record) * kAtacLcgMix);
    for (int base = 0; base < insert_len; ++base) {
      state = next_lcg(state);
      read.push_back(lcg_base(state));
    }
    if (record % 7 == 0) {
      read.at(static_cast<std::size_t>((record / 7) % insert_len)) = 'N';
    }
    read.append(kAdapter);

    ofs << "@atac_read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
  }
}

void create_sparse_atac_like_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  static constexpr std::string_view kAdapter = "CTGTCTCTTATACACATCT";
  constexpr int read_len = 80;
  constexpr int overlap = 14;

  for (int record = 0; record < num_records; ++record) {
    std::string read;
    read.reserve(read_len);
    uint32_t state = kSparseAtacLcgSeed ^
                     (static_cast<uint32_t>(record) * kSparseAtacLcgMix);
    for (int base = 0; base < read_len; ++base) {
      state = next_lcg(state);
      read.push_back(lcg_base(state));
    }
    if (record % 64 == 0) {
      read.replace(static_cast<std::size_t>(read_len - overlap), overlap,
                   std::string(kAdapter.substr(0, overlap)));
    }

    ofs << "@sparse_atac_read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_grouped_sc_rna_like_fastqs(const std::string &r1_path,
                                       const std::string &r2_path,
                                       const std::string &i1_path,
                                       const std::string &i2_path,
                                       int num_records) {
  std::ofstream r1(r1_path, std::ios::binary);
  std::ofstream r2(r2_path, std::ios::binary);
  std::ofstream i1(i1_path, std::ios::binary);
  std::ofstream i2(i2_path, std::ios::binary);
  constexpr int read_len = 151;
  constexpr int barcode_len = 10;
  constexpr int poly_t_tail = 30;
  constexpr int poly_a_tail = 28;

  for (int record = 0; record < num_records; ++record) {
    std::string cb1(barcode_len, 'A');
    std::string cb2(barcode_len, 'C');
    for (int base = 0; base < barcode_len; ++base) {
      cb1.at(static_cast<std::size_t>(base)) = cycle_base(record, base);
      cb2.at(static_cast<std::size_t>(base)) = cycle_base(record / 4, base + 1);
    }

    std::string seq1;
    std::string seq2;
    seq1.reserve(read_len);
    seq2.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      seq1.push_back(cycle_base(record, base * 3));
      seq2.push_back(cycle_base(record, (base * 5) + 1));
    }
    seq1.replace(static_cast<std::size_t>(read_len - poly_t_tail), poly_t_tail,
                 std::string(poly_t_tail, 'T'));
    seq2.replace(static_cast<std::size_t>(read_len - poly_a_tail), poly_a_tail,
                 std::string(poly_a_tail, 'A'));

    std::string suffix = cb1;
    suffix.push_back('+');
    suffix += cb2;
    const std::string id1 =
        std::string("@scrna_") + std::to_string(record) + " 1:N:0:" + suffix;
    const std::string id2 =
        std::string("@scrna_") + std::to_string(record) + " 2:N:0:" + suffix;

    r1 << id1 << "\n"
       << seq1 << "\n+\n"
       << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
    r2 << id2 << "\n"
       << seq2 << "\n+\n"
       << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
    i1 << id1 << "\n"
       << cb1 << "\n+\n"
       << std::string(barcode_len, 'I') << "\n";
    i2 << id2 << "\n"
       << cb2 << "\n+\n"
       << std::string(barcode_len, 'I') << "\n";
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
auto read_manifest_value(const std::string &manifest_path,
                         const std::string &key) -> std::string {
  std::ifstream input(manifest_path, std::ios::binary);
  if (!input.is_open()) {
    return "";
  }

  std::string line;
  const std::string prefix = key + "=";
  while (std::getline(input, line)) {
    if (line.starts_with(prefix)) {
      return line.substr(prefix.size());
    }
  }
  return "";
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void create_tar_with_entry(const std::string &archive_path,
                           const std::string &entry_path,
                           const std::string &contents) {
  // Intentionally bypasses fs_utils path validation so security tests can
  // craft absolute/escaping member names.
  spring::tar::Writer writer{spring::tar::FromFile{archive_path}};
  writer.add_file_bytes(entry_path, contents);
  writer.finish();
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void replace_exact_in_file(const std::string &path, const std::string &from,
                           const std::string &to) {
  std::string contents = read_file_binary(path);
  REQUIRE(!contents.empty());
  const std::size_t pos = contents.find(from);
  REQUIRE(pos != std::string::npos);
  REQUIRE(contents.find(from, pos + 1) == std::string::npos);
  contents.replace(pos, from.size(), to);

  std::ofstream output(path, binary_trunc_mode());
  REQUIRE(output.is_open());
  output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

ScopedCurrentPath::ScopedCurrentPath(const std::string &path)
    : original(fs::current_path()) {
  fs::current_path(path);
}

ScopedCurrentPath::~ScopedCurrentPath() noexcept {
  std::error_code error;
  fs::current_path(original, error);
}

auto shell_quote(const std::string &value) -> std::string {
#ifdef _WIN32
  if (value.find_first_of(" \t\"&|<>^%") == std::string::npos) {
    return value;
  }
  std::string quoted = "\"";
  std::size_t backslash_count = 0;
  for (const char ch : value) {
    if (ch == '\\') {
      ++backslash_count;
      continue;
    }
    if (ch == '"') {
      quoted.append((backslash_count * 2) + 1, '\\');
      quoted.push_back('"');
      backslash_count = 0;
      continue;
    }
    quoted.append(backslash_count, '\\');
    backslash_count = 0;
    quoted.push_back(ch);
  }
  quoted.append(backslash_count * 2, '\\');
  quoted.push_back('"');
  return quoted;
#else
  std::string quoted = "'";
  for (const char ch : value) {
    if (ch == '\'') {
      quoted += "'\\''";
      continue;
    }
    quoted.push_back(ch);
  }
  quoted.push_back('\'');
  return quoted;
#endif
}

auto spring_exe() -> std::string { return shell_quote(SPRING2_EXECUTABLE); }

auto spring_command(const std::vector<std::string> &args) -> std::string {
  std::ostringstream command;
  command << spring_exe();
  for (const std::string &arg : args) {
    command << ' ' << shell_quote(arg);
  }
  return command.str();
}

auto system_status(const std::string &cmd) -> int {
  // Integration tests intentionally invoke the platform command processor.
  // NOLINTNEXTLINE(bugprone-command-processor,cert-env33-c,concurrency-mt-unsafe)
  const int status = std::system(cmd.c_str());
#ifdef _WIN32
  return status;
#else
  if (status == -1) {
    return -1;
  }
  if (WIFEXITED(status)) {
    return WEXITSTATUS(status);
  }
  return status == 0 ? 0 : status;
#endif
}

#ifdef _WIN32
namespace {
void set_env_var(const char *name, const char *value) {
  if (value == nullptr) {
    // NAME= removes the variable so getenv returns nullptr.
    const std::string cleared = std::string(name) + "=";
    _putenv(cleared.c_str());
    SetEnvironmentVariableA(name, nullptr);
    return;
  }
  _putenv_s(name, value);
  SetEnvironmentVariableA(name, value);
}
} // namespace
#endif

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
ScopedEnvVar::ScopedEnvVar(const char *name_in, const char *value)
    : name(name_in), had_prior(false) {
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char *existing = std::getenv(name);
  if (existing != nullptr) {
    had_prior = true;
    prior = existing;
  }
#ifdef _WIN32
  set_env_var(name, value);
#else
  if (value == nullptr) {
    unsetenv(name);
  } else {
    setenv(name, value, 1);
  }
#endif
}

ScopedEnvVar::~ScopedEnvVar() noexcept {
  try {
#ifdef _WIN32
    if (had_prior) {
      set_env_var(name, prior.c_str());
    } else {
      set_env_var(name, nullptr);
    }
#else
    if (had_prior) {
      setenv(name, prior.c_str(), 1);
    } else {
      unsetenv(name);
    }
#endif
  } catch (...) {
    had_prior = false;
  }
}

void run_spring(const std::string &cmd) {
  static std::atomic<unsigned> counter{0};
  const fs::path tmp_log =
      fs::temp_directory_path() /
      ("spring2_int_" + std::to_string(counter.fetch_add(1)) + ".log");

  const std::string redirect_cmd =
      cmd + " > " + shell_quote(tmp_log.string()) + " 2>&1";
  const int status = system_status(redirect_cmd);

  std::string captured;
  {
    std::ifstream log_input(tmp_log, std::ios::binary);
    if (log_input.is_open()) {
      captured.assign(std::istreambuf_iterator<char>(log_input),
                      std::istreambuf_iterator<char>());
    }
  }
  std::error_code error;
  fs::remove(tmp_log, error);

  INFO("spring2 output:\n" << captured);
  REQUIRE(status == 0);
}

} // namespace integration_test_support
