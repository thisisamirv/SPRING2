#include "compression/update/update_verification.h"

#include "bounded_access.h"
#include "interrupt.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kRunMemoryLimit = std::size_t{8} * 1024U * 1024U;
constexpr std::size_t kMergeFanIn = 16;
constexpr std::uint64_t kInterruptCheckMask = 4095;
constexpr std::size_t kReaderInterruptCheckMask = 255;
constexpr std::size_t kIoBufferSize = 1U << 20U;
constexpr std::size_t kUint64Bytes = sizeof(std::uint64_t);
constexpr unsigned kBitsPerByte = std::numeric_limits<std::uint8_t>::digits;
constexpr unsigned kUint64Bits = std::numeric_limits<std::uint64_t>::digits;
constexpr unsigned kByteMask = std::numeric_limits<std::uint8_t>::max();

struct text_line {
  std::string text;
  bool carriage_return = false;
  bool terminated = false;
};

struct record {
  std::string header;
  std::string sequence;
  std::string quality;
  std::string plus;
  std::string format;
};

[[noreturn]] void malformed(const std::string &path,
                            const std::string_view reason) {
  throw std::runtime_error("Malformed upgrade verification input '" + path +
                           "': " + std::string(reason));
}

void check_stream_error(const std::istream &input, const std::string &path) {
  if (input.bad() || (input.fail() && !input.eof())) {
    throw std::runtime_error("Failed reading upgrade verification input '" +
                             path + "'.");
  }
}

void append_byte(std::string &out, const std::uint8_t value) {
  out.push_back(static_cast<char>(value));
}

void append_u64(std::string &out, const std::uint64_t value) {
  for (unsigned shift = 0; shift < kUint64Bits; shift += kBitsPerByte) {
    append_byte(out, static_cast<std::uint8_t>((value >> shift) & kByteMask));
  }
}

void append_line_ending(std::string &format, const text_line &line) {
  append_byte(format, line.carriage_return ? 1 : 0);
  append_byte(format, line.terminated ? 1 : 0);
}

class record_reader {
public:
  record_reader(const std::string &path, const bool fasta,
                const quality_byte_mapping *quality_mapping)
      : path_(path), fasta_(fasta), input_(path, std::ios::binary),
        quality_mapping_(quality_mapping) {
    if (!input_) {
      throw std::runtime_error("Failed to open upgrade verification input '" +
                               path + "'.");
    }
  }

  auto next(record &out) -> bool {
    out = {};
    text_line header;
    if (pending_.has_value()) {
      header = std::move(*pending_);
      pending_.reset();
    } else if (!read_line(header)) {
      return false;
    }

    if (!fasta_ && header.text.empty() && at_end()) {
      trailing_blank_ = true;
      append_line_ending(trailing_blank_format_, header);
      return false;
    }
    if (fasta_ && (header.text.empty() || (header.text.front() != '>' &&
                                           header.text.front() != '@'))) {
      malformed(path_, "expected a FASTA header");
    }

    out.header = std::move(header.text);
    out.format.push_back('H');
    append_byte(
        out.format,
        out.header.empty() ? 0 : static_cast<std::uint8_t>(out.header.front()));
    append_line_ending(out.format, header);

    if (fasta_) {
      read_fasta_sequence(out);
    } else {
      read_fastq_fields(out);
    }
    return true;
  }

  [[nodiscard]] auto trailing_blank_line() const -> bool {
    return trailing_blank_;
  }
  [[nodiscard]] auto trailing_blank_format() const -> const std::string & {
    return trailing_blank_format_;
  }

private:
  auto read_line(text_line &line) -> bool {
    line = {};
    if (!std::getline(input_, line.text)) {
      check_stream_error(input_, path_);
      return false;
    }
    check_stream_error(input_, path_);
    line.terminated = !input_.eof();
    line.carriage_return = !line.text.empty() && line.text.back() == '\r';
    if (line.carriage_return) {
      line.text.pop_back();
    }
    return true;
  }

  auto at_end() -> bool {
    const int value = input_.peek();
    check_stream_error(input_, path_);
    return value == std::char_traits<char>::eof();
  }

  void read_fasta_sequence(record &out) {
    for (;;) {
      text_line line;
      if (pending_.has_value()) {
        line = std::move(*pending_);
        pending_.reset();
      } else if (!read_line(line)) {
        break;
      }

      if (!line.text.empty() &&
          (line.text.front() == '>' || line.text.front() == '@')) {
        pending_ = std::move(line);
        break;
      }
      out.format.push_back('S');
      append_u64(out.format, static_cast<std::uint64_t>(line.text.size()));
      append_line_ending(out.format, line);
      out.sequence.append(line.text);
    }
    out.format.push_back('E');
  }

  void read_fastq_fields(record &out) {
    text_line sequence;
    if (!read_line(sequence)) {
      malformed(path_, "missing FASTQ sequence line");
    }
    out.sequence = std::move(sequence.text);
    out.format.push_back('S');
    append_u64(out.format, static_cast<std::uint64_t>(out.sequence.size()));
    append_line_ending(out.format, sequence);

    text_line plus;
    if (!read_line(plus)) {
      malformed(path_, "missing FASTQ '+' line");
    }
    if (plus.text.empty() || plus.text.front() != '+') {
      malformed(path_, "expected FASTQ '+' line");
    }
    out.plus = std::move(plus.text);
    out.format.push_back('P');
    append_line_ending(out.format, plus);

    text_line quality;
    if (!read_line(quality)) {
      malformed(path_, "missing FASTQ quality line");
    }
    out.quality = std::move(quality.text);
    if (out.sequence.size() != out.quality.size()) {
      malformed(path_, "sequence and quality lengths differ");
    }
    if (quality_mapping_ != nullptr) {
      for (char &value : out.quality) {
        value = quality_mapping_->at(static_cast<unsigned char>(value));
      }
    }
    out.format.push_back('Q');
    append_line_ending(out.format, quality);
  }

  std::string path_;
  bool fasta_;
  std::ifstream input_;
  const quality_byte_mapping *quality_mapping_;
  std::optional<text_line> pending_;
  bool trailing_blank_ = false;
  std::string trailing_blank_format_;
};

auto record_fields(const record &value, const UpgradeVerificationLane &lane,
                   const bool include_format) -> std::vector<std::string_view> {
  std::vector<std::string_view> fields;
  fields.reserve(4);
  if (lane.preserve_id) {
    fields.emplace_back(value.header);
  }
  fields.emplace_back(value.sequence);
  if (!lane.fasta && lane.preserve_quality) {
    fields.emplace_back(value.quality);
  }
  if (include_format && !lane.fasta) {
    if (!lane.preserve_id && !value.header.empty() &&
        value.header.front() == '@' && value.plus.size() > 1 &&
        std::string_view(value.plus).substr(1) ==
            std::string_view(value.header).substr(1)) {
      fields.emplace_back("generated");
    } else {
      fields.emplace_back("literal");
      fields.emplace_back(value.plus);
    }
  }
  if (include_format) {
    if (lane.fasta && !lane.preserve_id) {
      // Stripped FASTA identifiers are regenerated with an '@' header.
      fields.emplace_back(std::string_view(value.format).substr(2));
    } else {
      fields.emplace_back(value.format);
    }
  }
  return fields;
}

void append_field(std::string &out, const std::string_view field) {
  append_u64(out, static_cast<std::uint64_t>(field.size()));
  out.append(field);
}

auto encode_tuple(const std::vector<record> &records,
                  const std::vector<UpgradeVerificationLane> &lanes,
                  const bool include_format) -> std::string {
  std::string encoded;
  append_u64(encoded, static_cast<std::uint64_t>(records.size()));
  for (std::size_t index = 0; index < records.size(); ++index) {
    const auto fields =
        record_fields(records.at(index), lanes.at(index), include_format);
    append_u64(encoded, static_cast<std::uint64_t>(fields.size()));
    for (const std::string_view field : fields) {
      append_field(encoded, field);
    }
  }
  return encoded;
}

auto read_tuple(const std::vector<std::unique_ptr<record_reader>> &readers,
                std::vector<record> &records) -> bool {
  records.clear();
  records.resize(readers.size());
  std::size_t read_count = 0;
  for (std::size_t index = 0; index < readers.size(); ++index) {
    if ((index & kReaderInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    if (readers.at(index)->next(records.at(index))) {
      ++read_count;
    }
  }
  if (read_count == 0) {
    return false;
  }
  if (read_count != readers.size()) {
    throw std::runtime_error(
        "Upgrade verification lanes contain different record counts.");
  }
  return true;
}

auto make_readers(const std::vector<UpgradeVerificationLane> &lanes,
                  const bool source)
    -> std::vector<std::unique_ptr<record_reader>> {
  std::vector<std::unique_ptr<record_reader>> readers;
  readers.reserve(lanes.size());
  std::ranges::transform(
      lanes, std::back_inserter(readers), [source](const auto &lane) {
        return std::make_unique<record_reader>(
            source ? lane.source_path : lane.candidate_path, lane.fasta,
            source && lane.source_quality_mapping
                ? &*lane.source_quality_mapping
                : nullptr);
      });
  return readers;
}

class owned_workspace {
public:
  explicit owned_workspace(const fs::path &parent) {
    std::error_code error;
    if (!fs::is_directory(parent, error) || error) {
      throw std::runtime_error("Upgrade verification scratch directory is not "
                               "an accessible directory: " +
                               parent.string());
    }
    static std::atomic<std::uint64_t> next_id{0};
    const auto clock = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    constexpr unsigned kMaxWorkspaceAttempts = 1024;
    for (unsigned attempt = 0; attempt < kMaxWorkspaceAttempts; ++attempt) {
      const auto id = next_id.fetch_add(1, std::memory_order_relaxed);
      path_ = parent / ("upgrade-verification-" + std::to_string(clock) + "-" +
                        std::to_string(id));
      error.clear();
      if (fs::create_directory(path_, error)) {
        created_ = true;
        return;
      }
      if (error && error != std::errc::file_exists) {
        throw std::runtime_error("Failed to create upgrade verification "
                                 "workspace: " +
                                 error.message());
      }
    }
    throw std::runtime_error(
        "Could not allocate a unique upgrade verification workspace.");
  }

  owned_workspace(const owned_workspace &) = delete;
  auto operator=(const owned_workspace &) -> owned_workspace & = delete;
  owned_workspace(owned_workspace &&) = delete;
  auto operator=(owned_workspace &&) -> owned_workspace & = delete;

  ~owned_workspace() noexcept {
    try {
      if (created_) {
        std::error_code error;
        fs::remove_all(path_, error);
        if (error) {
          std::cerr << "Warning: cannot remove upgrade verification workspace '"
                    << path_.string() << "': " << error.message() << '\n';
        }
      }
    } catch (...) {
      // Path conversion and stream errors must not escape a destructor.
      static_cast<void>(std::fputs(
          "Warning: cannot remove upgrade verification workspace.\n", stderr));
    }
  }

  [[nodiscard]] auto path() const -> const fs::path & { return path_; }

  void cleanup() {
    if (!created_) {
      return;
    }
    std::error_code error;
    fs::remove_all(path_, error);
    if (error) {
      throw std::runtime_error(
          "Failed to clean up upgrade verification workspace: " +
          error.message());
    }
    created_ = false;
  }

private:
  fs::path path_;
  bool created_ = false;
};

void write_u64(std::ostream &output, const std::uint64_t value,
               const fs::path &path) {
  std::array<char, kUint64Bytes> bytes{};
  for (unsigned index = 0; index < bytes.size(); ++index) {
    bytes.at(index) =
        static_cast<char>((value >> (index * kBitsPerByte)) & kByteMask);
  }
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!output) {
    throw std::runtime_error("Failed writing upgrade verification file '" +
                             path.string() + "'.");
  }
}

auto read_u64(std::istream &input, const fs::path &path, bool &eof)
    -> std::uint64_t {
  std::array<char, kUint64Bytes> bytes{};
  input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  const std::streamsize count = input.gcount();
  if (input.bad()) {
    throw std::runtime_error("Failed reading upgrade verification file '" +
                             path.string() + "'.");
  }
  if (count == 0 && input.eof()) {
    eof = true;
    return 0;
  }
  if (std::cmp_not_equal(count, bytes.size())) {
    throw std::runtime_error("Truncated upgrade verification file '" +
                             path.string() + "'.");
  }
  eof = false;
  std::uint64_t value = 0;
  for (unsigned index = 0; index < bytes.size(); ++index) {
    value |=
        static_cast<std::uint64_t>(static_cast<unsigned char>(bytes.at(index)))
        << (index * kBitsPerByte);
  }
  return value;
}

void write_payload(std::ostream &output, const std::string_view payload,
                   const fs::path &path) {
  std::size_t offset = 0;
  while (offset < payload.size()) {
    const auto count = std::min(kIoBufferSize, payload.size() - offset);
    output.write(spring::offset_data(payload, offset),
                 static_cast<std::streamsize>(count));
    if (!output) {
      throw std::runtime_error("Failed writing upgrade verification file '" +
                               path.string() + "'.");
    }
    offset += count;
  }
}

void write_run_record(std::ostream &output, const std::string_view encoded,
                      const fs::path &path) {
  write_u64(output, static_cast<std::uint64_t>(encoded.size()), path);
  write_payload(output, encoded, path);
}

class run_reader {
public:
  explicit run_reader(const fs::path &path)
      : path_(path), input_(path, std::ios::binary) {
    if (!input_) {
      throw std::runtime_error("Failed to open upgrade verification run '" +
                               path.string() + "'.");
    }
    std::error_code error;
    remaining_bytes_ = fs::file_size(path, error);
    if (error) {
      throw std::runtime_error("Failed to inspect upgrade verification run '" +
                               path.string() + "': " + error.message());
    }
  }

  auto next(std::string &value) -> bool {
    bool eof = false;
    const std::uint64_t length = read_u64(input_, path_, eof);
    if (eof) {
      if (remaining_bytes_ != 0) {
        throw std::runtime_error("Truncated upgrade verification run '" +
                                 path_.string() + "'.");
      }
      value.clear();
      return false;
    }
    if (remaining_bytes_ < kUint64Bytes ||
        length > remaining_bytes_ - kUint64Bytes || length > value.max_size()) {
      throw std::runtime_error("Oversized record in upgrade verification run.");
    }
    remaining_bytes_ -= kUint64Bytes + length;
    value.resize(static_cast<std::size_t>(length));
    std::size_t offset = 0;
    while (offset < value.size()) {
      const auto count = std::min(kIoBufferSize, value.size() - offset);
      input_.read(spring::offset_data(value, offset),
                  static_cast<std::streamsize>(count));
      if (input_.gcount() != static_cast<std::streamsize>(count)) {
        throw std::runtime_error("Truncated upgrade verification file '" +
                                 path_.string() + "'.");
      }
      offset += count;
    }
    return true;
  }

private:
  fs::path path_;
  std::ifstream input_;
  std::uintmax_t remaining_bytes_ = 0;
};

class run_builder {
public:
  run_builder(fs::path workspace, const char prefix)
      : workspace_(std::move(workspace)), prefix_(prefix) {}

  void add(std::string value) {
    if (value.size() > std::numeric_limits<std::size_t>::max() - memory_used_) {
      memory_used_ = std::numeric_limits<std::size_t>::max();
    } else {
      memory_used_ += value.size();
    }
    values_.push_back(std::move(value));
    if (memory_used_ >= kRunMemoryLimit) {
      flush();
    }
  }

  void flush() {
    if (values_.empty()) {
      return;
    }
    throw_if_interrupted();
    std::ranges::sort(values_);
    const fs::path path = run_path(0, count_);
    std::ofstream output(path, std::ios::binary);
    if (!output) {
      throw std::runtime_error("Failed to create upgrade verification run '" +
                               path.string() + "'.");
    }
    for (const auto &value : values_) {
      write_run_record(output, value, path);
    }
    output.close();
    if (!output) {
      throw std::runtime_error("Failed to close upgrade verification run '" +
                               path.string() + "'.");
    }
    ++count_;
    values_.clear();
    memory_used_ = 0;
  }

  [[nodiscard]] auto count() const -> std::size_t { return count_; }

private:
  [[nodiscard]] auto run_path(const std::size_t generation,
                              const std::size_t index) const -> fs::path {
    return workspace_ /
           (std::string(1, prefix_) + "-g" + std::to_string(generation) + "-r" +
            std::to_string(index));
  }

  fs::path workspace_;
  char prefix_;
  std::vector<std::string> values_;
  std::size_t memory_used_ = 0;
  std::size_t count_ = 0;
};

auto run_path(const fs::path &workspace, const char prefix,
              const std::size_t generation, const std::size_t index)
    -> fs::path {
  return workspace /
         (std::string(1, prefix) + "-g" + std::to_string(generation) + "-r" +
          std::to_string(index));
}

struct merge_run_range {
  std::size_t generation;
  std::size_t first;
  std::size_t count;
  std::size_t output_index;
};

void merge_run_group(const fs::path &workspace, const char prefix,
                     const merge_run_range &range) {
  const auto [generation, first, count, output_index] = range;
  const fs::path output_path =
      run_path(workspace, prefix, generation + 1, output_index);
  std::vector<std::unique_ptr<run_reader>> readers;
  std::vector<std::string> current;
  readers.reserve(count);
  current.resize(count);
  for (std::size_t index = 0; index < count; ++index) {
    readers.push_back(std::make_unique<run_reader>(
        run_path(workspace, prefix, generation, first + index)));
  }

  std::ofstream output(output_path, std::ios::binary);
  if (!output) {
    throw std::runtime_error("Failed to create upgrade verification run '" +
                             output_path.string() + "'.");
  }
  std::vector<bool> active(count, false);
  for (std::size_t index = 0; index < count; ++index) {
    active.at(index) = readers.at(index)->next(current.at(index));
  }
  std::uint64_t emitted = 0;
  for (;;) {
    if ((emitted & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    std::size_t best = count;
    for (std::size_t index = 0; index < count; ++index) {
      if (active.at(index) &&
          (best == count || current.at(index) < current.at(best))) {
        best = index;
      }
    }
    if (best == count) {
      break;
    }
    write_run_record(output, current.at(best), output_path);
    ++emitted;
    active.at(best) = readers.at(best)->next(current.at(best));
  }
  output.close();
  if (!output) {
    throw std::runtime_error("Failed to close upgrade verification run '" +
                             output_path.string() + "'.");
  }
  readers.clear();
  for (std::size_t index = 0; index < count; ++index) {
    std::error_code error;
    fs::remove(run_path(workspace, prefix, generation, first + index), error);
    if (error) {
      throw std::runtime_error("Failed to remove consumed upgrade verification "
                               "run: " +
                               error.message());
    }
  }
}

auto collapse_runs(const fs::path &workspace, const char prefix,
                   std::size_t run_count) -> std::size_t {
  std::size_t generation = 0;
  while (run_count > 1) {
    std::size_t output_count = 0;
    for (std::size_t first = 0; first < run_count;
         first += kMergeFanIn, ++output_count) {
      throw_if_interrupted();
      const std::size_t group_count = std::min(kMergeFanIn, run_count - first);
      merge_run_group(workspace, prefix,
                      {
                          .generation = generation,
                          .first = first,
                          .count = group_count,
                          .output_index = output_count,
                      });
    }
    run_count = output_count;
    ++generation;
  }
  return generation;
}

void verify_ordered(const std::vector<UpgradeVerificationLane> &lanes) {
  const auto sources = make_readers(lanes, true);
  const auto candidates = make_readers(lanes, false);
  std::vector<record> source_records;
  std::vector<record> candidate_records;
  std::uint64_t tuple_index = 0;
  for (;;) {
    if ((tuple_index & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    const bool has_source = read_tuple(sources, source_records);
    const bool has_candidate = read_tuple(candidates, candidate_records);
    if (has_source != has_candidate) {
      throw std::runtime_error(
          "Source and candidate lanes contain different record counts.");
    }
    if (!has_source) {
      break;
    }
    if (encode_tuple(source_records, lanes, true) !=
        encode_tuple(candidate_records, lanes, true)) {
      throw std::runtime_error(
          "Upgrade verification found different ordered record tuples.");
    }
    ++tuple_index;
  }
  for (std::size_t index = 0; index < lanes.size(); ++index) {
    if (!lanes.at(index).fasta &&
        (sources.at(index)->trailing_blank_line() !=
             candidates.at(index)->trailing_blank_line() ||
         sources.at(index)->trailing_blank_format() !=
             candidates.at(index)->trailing_blank_format())) {
      throw std::runtime_error("Upgrade verification found different trailing "
                               "blank-line formatting.");
    }
  }
}

void verify_unordered(const std::vector<UpgradeVerificationLane> &lanes,
                      const fs::path &workspace) {
  run_builder source_runs(workspace, 's');
  run_builder candidate_runs(workspace, 'c');
  const auto sources = make_readers(lanes, true);
  const auto candidates = make_readers(lanes, false);
  std::vector<record> source_records;
  std::vector<record> candidate_records;
  std::uint64_t tuple_index = 0;
  for (;;) {
    if ((tuple_index & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    const bool has_source = read_tuple(sources, source_records);
    const bool has_candidate = read_tuple(candidates, candidate_records);
    if (has_source != has_candidate) {
      throw std::runtime_error(
          "Source and candidate lanes contain different record counts.");
    }
    if (!has_source) {
      break;
    }
    source_runs.add(encode_tuple(source_records, lanes, false));
    candidate_runs.add(encode_tuple(candidate_records, lanes, false));
    ++tuple_index;
  }
  source_runs.flush();
  candidate_runs.flush();

  const std::size_t source_count = source_runs.count();
  const std::size_t candidate_count = candidate_runs.count();
  const std::size_t source_generation =
      collapse_runs(workspace, 's', source_count);
  const std::size_t candidate_generation =
      collapse_runs(workspace, 'c', candidate_count);
  if (source_count == 0) {
    if (candidate_count != 0) {
      throw std::runtime_error(
          "Upgrade verification found different unordered record tuples.");
    }
    return;
  }
  if (candidate_count == 0) {
    throw std::runtime_error(
        "Upgrade verification found different unordered record tuples.");
  }
  run_reader source(run_path(workspace, 's', source_generation, 0));
  run_reader candidate(run_path(workspace, 'c', candidate_generation, 0));
  std::string source_value;
  std::string candidate_value;
  std::uint64_t index = 0;
  for (;;) {
    if ((index & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    const bool has_source = source.next(source_value);
    const bool has_candidate = candidate.next(candidate_value);
    if (has_source != has_candidate ||
        (has_source && source_value != candidate_value)) {
      throw std::runtime_error(
          "Upgrade verification found different unordered record tuples.");
    }
    if (!has_source) {
      break;
    }
    ++index;
  }
}

} // namespace

void verify_upgrade_records(const std::vector<UpgradeVerificationLane> &lanes,
                            const bool preserve_order,
                            const std::filesystem::path &scratch_dir) {
  throw_if_interrupted();
  if (lanes.empty()) {
    return;
  }
  if (preserve_order) {
    verify_ordered(lanes);
    return;
  }

  owned_workspace workspace(scratch_dir);
  verify_unordered(lanes, workspace.path());
  workspace.cleanup();
}

} // namespace spring
