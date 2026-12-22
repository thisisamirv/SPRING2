#include "grouped_lane_recovery.h"

#include "bgzf.h"
#include "fs_utils.h"
#include "io_utils.h"
#include "progress.h"
#include "workflow_internal.h"
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;
constexpr std::uintmax_t kPartitionLimit = 32U * 1024U * 1024U;
constexpr size_t kFanout = 16;
constexpr unsigned kMaxDepth = 16;
constexpr size_t kOutputBufferSize = 1024U * 1024U;

struct index_entry {
  std::string key;
  std::array<uint64_t, 4> value{};
};

struct location {
  std::array<uint64_t, 4> value{};
};

void write_entry(std::ostream &out, const index_entry &entry) {
  const uint64_t length = entry.key.size();
  out.write(reinterpret_cast<const char *>(&length), sizeof(length));
  out.write(entry.key.data(), static_cast<std::streamsize>(length));
  out.write(reinterpret_cast<const char *>(entry.value.data()),
            static_cast<std::streamsize>(sizeof(entry.value)));
  if (!out) {
    throw std::runtime_error("Failed to write grouped recovery index.");
  }
}

auto read_entry(std::istream &in, index_entry &entry) -> bool {
  if (in.peek() == std::char_traits<char>::eof()) {
    if (in.bad()) {
      throw std::runtime_error("Failed to read grouped recovery index.");
    }
    return false;
  }
  uint64_t length = 0;
  in.read(reinterpret_cast<char *>(&length), sizeof(length));
  if (!in || length > kPartitionLimit) {
    throw std::runtime_error("Invalid grouped recovery index entry.");
  }
  entry.key.resize(static_cast<size_t>(length));
  in.read(entry.key.data(), static_cast<std::streamsize>(length));
  in.read(reinterpret_cast<char *>(entry.value.data()),
          static_cast<std::streamsize>(sizeof(entry.value)));
  if (!in) {
    throw std::runtime_error("Truncated grouped recovery index.");
  }
  return true;
}

auto read_key(const std::string &header) -> std::string {
  if (header.empty() || (header.front() != '@' && header.front() != '>')) {
    return {};
  }
  std::string key = header.substr(1);
  while (!key.empty() && (key.back() == '\n' || key.back() == '\r')) {
    key.pop_back();
  }
  const size_t space = key.find_first_of(" \t");
  if (space != std::string::npos) {
    const size_t mate = key.find_first_not_of(" \t", space);
    if (mate != std::string::npos && key.at(mate) >= '1' &&
        key.at(mate) <= '4' &&
        (mate + 1 == key.size() || key.at(mate + 1) == ':')) {
      key.resize(space);
    }
  }
  if (key.size() >= 2 && key.at(key.size() - 2) == '/' && key.back() >= '1' &&
      key.back() <= '4') {
    key.resize(key.size() - 2);
  }
  return key;
}

class raw_reader {
public:
  raw_reader(const std::string &path, bool gzip, bool fasta) : fasta_(fasta) {
    if (gzip) {
      compressed_ = std::make_unique<gzip_istream>();
      if (!compressed_->open(path)) {
        throw std::runtime_error("Failed to open grouped recovery input: " +
                                 path);
      }
      input_ = compressed_.get();
    } else {
      plain_.open(path, std::ios::binary);
      if (!plain_) {
        throw std::runtime_error("Failed to open grouped recovery input: " +
                                 path);
      }
      input_ = &plain_;
    }
    input_->exceptions(std::ios::badbit);
  }

  auto next(std::string &header, std::string &record) -> bool {
    if (!pending_.empty()) {
      header = std::move(pending_);
      pending_.clear();
    } else if (!line(header)) {
      return false;
    }
    if (header.empty() || header.front() != (fasta_ ? '>' : '@')) {
      throw std::runtime_error("Invalid reconstructed grouped read header.");
    }
    record = header;
    std::string next_line;
    if (!fasta_) {
      for (int i = 0; i < 3; ++i) {
        if (!line(next_line)) {
          throw std::runtime_error("Truncated reconstructed grouped FASTQ.");
        }
        if (i == 1 && (next_line.empty() || next_line.front() != '+')) {
          throw std::runtime_error("Invalid reconstructed grouped FASTQ.");
        }
        record += next_line;
      }
    } else {
      while (line(next_line)) {
        if (!next_line.empty() && next_line.front() == '>') {
          pending_ = std::move(next_line);
          break;
        }
        record += next_line;
      }
    }
    return true;
  }

private:
  auto line(std::string &value) -> bool {
    if (!std::getline(*input_, value)) {
      return false;
    }
    if (!input_->eof()) {
      value.push_back('\n');
    }
    return true;
  }

  bool fasta_;
  std::ifstream plain_;
  std::unique_ptr<gzip_istream> compressed_;
  std::istream *input_ = nullptr;
  std::string pending_;
};

class raw_writer {
public:
  raw_writer(const fs::path &path, bool gzip, bool bgzf, int level)
      : out_(path, std::ios::binary), gzip_(gzip), bgzf_(bgzf), level_(level) {
    if (!out_) {
      throw std::runtime_error("Failed to create grouped recovery output.");
    }
  }

  void append(const std::string &record) {
    buffer_ += record;
    if (buffer_.size() >= kOutputBufferSize) {
      flush();
    }
  }

  void close() {
    if (!buffer_.empty()) {
      flush();
    } else if (gzip_ && !bgzf_ && !wrote_) {
      write(gzip_compress_string("", level_));
    }
    if (gzip_ && bgzf_) {
      write(bgzf_eof_block());
    }
    out_.close();
    if (!out_) {
      throw std::runtime_error("Failed to close grouped recovery output.");
    }
  }

private:
  void write(const std::string &bytes) {
    out_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!out_) {
      throw std::runtime_error("Failed to write grouped recovery output.");
    }
  }

  void flush() {
    if (gzip_ && bgzf_) {
      for (const auto &block : bgzf_compress_buffer(buffer_, level_)) {
        write(block);
      }
    } else if (gzip_) {
      write(gzip_compress_string(buffer_, level_));
    } else {
      write(buffer_);
    }
    buffer_.clear();
    wrote_ = true;
  }

  std::ofstream out_;
  bool gzip_;
  bool bgzf_;
  int level_;
  bool wrote_ = false;
  std::string buffer_;
};

class scratch_space {
public:
  explicit scratch_space(fs::path path) : path_(std::move(path)) {
    if (!fs::create_directory(path_)) {
      throw std::runtime_error("Failed to create grouped recovery workspace.");
    }
  }
  ~scratch_space() {
    std::error_code ec;
    fs::remove_all(path_, ec);
    if (ec) {
      Logger::log_error(
          "WARNING: Failed to remove grouped recovery workspace: " +
          ec.message());
    }
  }
  auto next() -> fs::path { return path_ / std::to_string(next_++); }

private:
  fs::path path_;
  uint64_t next_ = 0;
};

auto open_input(const fs::path &path) -> std::ifstream {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Failed to open grouped recovery workspace file.");
  }
  return input;
}

auto open_output(const fs::path &path) -> std::ofstream {
  std::ofstream output(path, std::ios::binary);
  if (!output) {
    throw std::runtime_error(
        "Failed to create grouped recovery workspace file.");
  }
  return output;
}

auto split_file(const fs::path &source, unsigned depth, scratch_space &scratch)
    -> std::array<fs::path, kFanout> {
  std::array<fs::path, kFanout> paths;
  std::array<std::ofstream, kFanout> outputs;
  for (size_t i = 0; i < kFanout; ++i) {
    paths.at(i) = scratch.next();
    outputs.at(i) = open_output(paths.at(i));
  }
  auto input = open_input(source);
  index_entry entry;
  while (read_entry(input, entry)) {
    const uint64_t hash =
        static_cast<uint64_t>(std::hash<std::string>{}(entry.key));
    const size_t bucket = static_cast<size_t>((hash >> (depth * 4U)) & 15U);
    write_entry(outputs.at(bucket), entry);
  }
  for (auto &output : outputs) {
    output.close();
    if (!output) {
      throw std::runtime_error("Failed to close grouped recovery partition.");
    }
  }
  return paths;
}

auto match_partition(const fs::path &reference, const fs::path &lane,
                     unsigned depth, std::fstream &locations,
                     scratch_space &scratch) -> std::string {
  if (fs::file_size(reference) > kPartitionLimit) {
    if (depth == kMaxDepth) {
      return "read IDs could not be partitioned within the memory limit";
    }
    const auto ref_parts = split_file(reference, depth, scratch);
    const auto lane_parts = split_file(lane, depth, scratch);
    for (size_t i = 0; i < kFanout; ++i) {
      const std::string failure = match_partition(
          ref_parts.at(i), lane_parts.at(i), depth + 1, locations, scratch);
      if (!failure.empty()) {
        return failure;
      }
      fs::remove(ref_parts.at(i));
      fs::remove(lane_parts.at(i));
    }
    return {};
  }
  struct match_state {
    uint64_t position;
    bool seen;
  };
  std::unordered_map<std::string, match_state> matches;
  auto ref_input = open_input(reference);
  index_entry entry;
  while (read_entry(ref_input, entry)) {
    if (!matches.emplace(entry.key, match_state{entry.value.at(0), false})
             .second) {
      return "duplicate read IDs in the primary lane";
    }
  }
  auto lane_input = open_input(lane);
  size_t found = 0;
  while (read_entry(lane_input, entry)) {
    auto it = matches.find(entry.key);
    if (it == matches.end()) {
      return "read IDs differ between grouped lanes";
    }
    if (it->second.seen) {
      return "duplicate read IDs in a grouped lane";
    }
    it->second.seen = true;
    ++found;
    const uint64_t position = it->second.position;
    if (position >
        static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) /
            sizeof(location)) {
      throw std::runtime_error("Grouped recovery index is too large.");
    }
    locations.seekp(static_cast<std::streamoff>(position * sizeof(location)));
    const location loc{entry.value};
    locations.write(reinterpret_cast<const char *>(&loc), sizeof(loc));
    if (!locations) {
      throw std::runtime_error("Failed to write grouped recovery positions.");
    }
  }
  return found == matches.size() ? std::string()
                                 : "read IDs are missing from a grouped lane";
}

auto spool_record(std::ofstream &out, const std::string &record)
    -> std::array<uint64_t, 2> {
  const auto pos = out.tellp();
  if (pos < 0) {
    throw std::runtime_error("Failed to locate grouped recovery record.");
  }
  out.write(record.data(), static_cast<std::streamsize>(record.size()));
  if (!out) {
    throw std::runtime_error("Failed to write grouped recovery record.");
  }
  return {static_cast<uint64_t>(pos), static_cast<uint64_t>(record.size())};
}

auto read_spooled(std::ifstream &input, uint64_t offset, uint64_t length)
    -> std::string {
  if (offset >
          static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
      length >
          static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
    throw std::runtime_error("Invalid grouped recovery record location.");
  }
  input.seekg(static_cast<std::streamoff>(offset));
  std::string record(static_cast<size_t>(length), '\0');
  input.read(record.data(), static_cast<std::streamsize>(length));
  if (!input) {
    throw std::runtime_error("Failed to read grouped recovery record.");
  }
  return record;
}

} // namespace

auto recover_grouped_lane_order(
    const grouped_recovery_lane &reads,
    const std::vector<grouped_recovery_lane> &other_lanes,
    const fs::path &scratch_dir, bool unzip) -> std::string {
  if (!reads.params.encoding.preserve_id) {
    return "read IDs were stripped";
  }
  for (const auto &lane : other_lanes) {
    if (!lane.params.encoding.preserve_id) {
      return "read IDs were stripped from a grouped lane";
    }
  }
  scratch_space scratch(scratch_dir);
  const auto reference = scratch.next();
  auto reference_out = open_output(reference);
  raw_reader reference_reader(reads.paths.at(0),
                              !unzip && path_has_gzip_suffix(reads.paths.at(0)),
                              reads.params.encoding.fasta_mode);
  std::unique_ptr<raw_reader> reference_mate;
  if (reads.paired) {
    reference_mate = std::make_unique<raw_reader>(
        reads.paths.at(1), !unzip && path_has_gzip_suffix(reads.paths.at(1)),
        reads.params.encoding.fasta_mode);
  }
  std::string header;
  std::string record;
  std::string mate_header;
  std::string mate_record;
  uint64_t count = 0;
  while (reference_reader.next(header, record)) {
    index_entry entry;
    entry.key = read_key(header);
    if (entry.key.empty() || entry.key.size() > kPartitionLimit) {
      return "a primary read ID is empty or too large to match";
    }
    if (reference_mate) {
      if (!reference_mate->next(mate_header, mate_record)) {
        return "primary mates have different read counts";
      }
      if (read_key(mate_header) != entry.key) {
        return "read IDs differ between primary mates";
      }
    }
    entry.value.at(0) = count++;
    write_entry(reference_out, entry);
  }
  if (reference_mate && reference_mate->next(mate_header, mate_record)) {
    return "primary mates have different read counts";
  }
  reference_out.close();
  if (!reference_out) {
    throw std::runtime_error("Failed to close grouped recovery index.");
  }
  std::vector<std::pair<fs::path, fs::path>> replacements;
  for (const auto &lane : other_lanes) {
    const auto index_path = scratch.next();
    const auto positions_path = scratch.next();
    std::array<fs::path, 2> spool_paths{scratch.next(), scratch.next()};
    auto index_out = open_output(index_path);
    std::array<std::ofstream, 2> spools;
    std::array<std::unique_ptr<raw_reader>, 2> readers;
    const int streams = lane.paired ? 2 : 1;
    for (int i = 0; i < streams; ++i) {
      const auto n = static_cast<size_t>(i);
      spools.at(n) = open_output(spool_paths.at(n));
      readers.at(n) = std::make_unique<raw_reader>(
          lane.paths.at(n), !unzip && path_has_gzip_suffix(lane.paths.at(n)),
          lane.params.encoding.fasta_mode);
    }
    uint64_t lane_count = 0;
    while (readers.at(0)->next(header, record)) {
      index_entry entry;
      entry.key = read_key(header);
      if (entry.key.empty() || entry.key.size() > kPartitionLimit) {
        return "a grouped lane read ID is empty or too large to match";
      }
      if (record.back() != '\n') {
        return "a grouped lane record has no terminating newline";
      }
      const auto first = spool_record(spools.at(0), record);
      entry.value.at(0) = first.at(0);
      entry.value.at(1) = first.at(1);
      if (lane.paired) {
        if (!readers.at(1)->next(mate_header, mate_record)) {
          return "paired index lanes have different read counts";
        }
        if (read_key(mate_header) != entry.key) {
          return "read IDs differ between paired grouped lanes";
        }
        if (mate_record.back() != '\n') {
          return "a grouped lane record has no terminating newline";
        }
        const auto second = spool_record(spools.at(1), mate_record);
        entry.value.at(2) = second.at(0);
        entry.value.at(3) = second.at(1);
      }
      write_entry(index_out, entry);
      ++lane_count;
    }
    if (lane.paired && readers.at(1)->next(mate_header, mate_record)) {
      return "paired index lanes have different read counts";
    }
    if (lane_count != count) {
      return "grouped lanes have different read counts";
    }
    index_out.close();
    if (!index_out) {
      throw std::runtime_error("Failed to close grouped recovery index.");
    }
    for (int i = 0; i < streams; ++i) {
      spools.at(static_cast<size_t>(i)).close();
      if (!spools.at(static_cast<size_t>(i))) {
        throw std::runtime_error("Failed to close grouped recovery spool.");
      }
    }
    std::fstream positions(positions_path, std::ios::in | std::ios::out |
                                               std::ios::binary |
                                               std::ios::trunc);
    if (!positions) {
      throw std::runtime_error("Failed to create grouped recovery positions.");
    }
    const std::string failure =
        match_partition(reference, index_path, 0, positions, scratch);
    if (!failure.empty()) {
      return failure;
    }
    positions.flush();
    positions.seekg(0);
    std::array<std::ifstream, 2> inputs;
    std::array<std::unique_ptr<raw_writer>, 2> outputs;
    for (int i = 0; i < streams; ++i) {
      const auto n = static_cast<size_t>(i);
      inputs.at(n) = open_input(spool_paths.at(n));
      const auto candidate = scratch.next();
      const bool gzip = !unzip && path_has_gzip_suffix(lane.paths.at(n));
      const bool bgzf = lane.params.gzip.streams[n].is_bgzf;
      const int level = gzip_output_compression_level(
          lane.params.gzip.streams[n], lane.params.encoding.compression_level);
      outputs.at(n) =
          std::make_unique<raw_writer>(candidate, gzip, bgzf, level);
      replacements.emplace_back(candidate, fs::path(lane.paths.at(n)));
    }
    for (uint64_t i = 0; i < count; ++i) {
      location loc;
      positions.read(reinterpret_cast<char *>(&loc), sizeof(loc));
      if (!positions) {
        throw std::runtime_error("Truncated grouped recovery positions.");
      }
      for (int stream = 0; stream < streams; ++stream) {
        const auto n = static_cast<size_t>(stream);
        outputs.at(n)->append(read_spooled(inputs.at(n), loc.value.at(n * 2),
                                           loc.value.at(n * 2 + 1)));
      }
    }
    for (int i = 0; i < streams; ++i) {
      outputs.at(static_cast<size_t>(i))->close();
    }
  }
  for (const auto &[candidate, output] : replacements) {
    fs::copy_file(candidate, output, fs::copy_options::overwrite_existing);
  }
  return {};
}

} // namespace spring
