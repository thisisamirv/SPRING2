#include "decompression/workflow/grouped_lane_recovery.h"
#include "app/command_internal.h"

#include "bgzf.h"
#include "fs_utils.h"
#include "io_utils.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <istream>
#include <limits>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;
constexpr std::uintmax_t kPartitionLimit = std::uintmax_t{32} * 1024U * 1024U;
constexpr std::size_t kFanout = 16;
constexpr unsigned kMaxDepth = 16;
constexpr std::size_t kOutputBufferSize = std::size_t{1024} * 1024U;
constexpr std::size_t kRecoveryIoBufferSize = 1U << 16U;

template <typename T>
void write_binary(BufferedDiskWriter &out, const T &value) {
  const auto bytes = std::bit_cast<std::array<char, sizeof(T)>>(value);
  out.write({bytes.data(), bytes.size()});
}

template <typename T> void read_binary(std::istream &input, T &value) {
  std::array<char, sizeof(T)> bytes{};
  input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (input) {
    value = std::bit_cast<T>(bytes);
  }
}

struct index_entry {
  std::string key;
  std::array<uint64_t, 4> value{};
};

struct location {
  std::array<uint64_t, 4> value{};
};

void write_entry(BufferedDiskWriter &out, const index_entry &entry) {
  const uint64_t length = entry.key.size();
  write_binary(out, length);
  out.write(entry.key);
  write_binary(out, entry.value);
}

auto read_entry(std::istream &input, index_entry &entry) -> bool {
  if (input.peek() == std::char_traits<char>::eof()) {
    if (input.bad()) {
      throw std::runtime_error("Failed to read grouped recovery index.");
    }
    return false;
  }
  uint64_t length = 0;
  read_binary(input, length);
  if (!input || length > kPartitionLimit) {
    throw std::runtime_error("Invalid grouped recovery index entry.");
  }
  entry.key.resize(static_cast<std::size_t>(length));
  input.read(entry.key.data(), static_cast<std::streamsize>(length));
  read_binary(input, entry.value);
  if (!input) {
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
  const std::size_t space = key.find_first_of(" \t");
  if (space != std::string::npos) {
    const std::size_t mate = key.find_first_not_of(" \t", space);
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
      : out_(path, std::ios::binary), path_(path), gzip_(gzip), bgzf_(bgzf),
        level_(level) {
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
  void write(const std::string &bytes) { write_disk_bytes(out_, path_, bytes); }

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
  fs::path path_;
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
  scratch_space(const scratch_space &) = delete;
  auto operator=(const scratch_space &) -> scratch_space & = delete;
  scratch_space(scratch_space &&) = delete;
  auto operator=(scratch_space &&) -> scratch_space & = delete;
  ~scratch_space() noexcept {
    try {
      std::error_code ec;
      fs::remove_all(path_, ec);
      if (ec) {
        Logger::log_error(
            "WARNING: Failed to remove grouped recovery workspace: " +
            ec.message());
      }
    } catch (...) {
      static_cast<void>(std::fputs(
          "WARNING: Failed to remove grouped recovery workspace.\n", stderr));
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
  std::array<std::unique_ptr<BufferedDiskWriter>, kFanout> buffered_outputs;
  for (std::size_t i = 0; i < kFanout; ++i) {
    paths.at(i) = scratch.next();
    outputs.at(i) = open_output(paths.at(i));
    buffered_outputs.at(i) =
        std::make_unique<BufferedDiskWriter>(outputs.at(i), paths.at(i));
  }
  auto input = open_input(source);
  index_entry entry;
  while (read_entry(input, entry)) {
    const uint64_t hash =
        static_cast<uint64_t>(std::hash<std::string>{}(entry.key));
    const auto bucket =
        static_cast<std::size_t>((hash >> (depth * 4U)) & (kFanout - 1U));
    write_entry(*buffered_outputs.at(bucket), entry);
  }
  for (std::size_t i = 0; i < kFanout; ++i) {
    buffered_outputs.at(i)->flush();
    auto &output = outputs.at(i);
    output.close();
    if (!output) {
      throw std::runtime_error("Failed to close grouped recovery partition.");
    }
  }
  return paths;
}

auto match_partition(const fs::path &reference, const fs::path &lane,
                     unsigned depth, std::fstream &locations,
                     scratch_space &scratch) -> std::string_view {
  struct match_state {
    uint64_t position;
    bool seen;
  };
  struct partition_work {
    fs::path reference_path;
    fs::path lane_path;
    unsigned depth{};
    bool temporary{};
  };
  std::vector<partition_work> pending{
      {
          .reference_path = reference,
          .lane_path = lane,
          .depth = depth,
          .temporary = false,
      },
  };
  while (!pending.empty()) {
    const auto work = std::move(pending.back());
    pending.pop_back();
    if (fs::file_size(work.reference_path) > kPartitionLimit) {
      if (work.depth == kMaxDepth) {
        return "read IDs could not be partitioned within the memory limit";
      }
      const auto ref_parts =
          split_file(work.reference_path, work.depth, scratch);
      const auto lane_parts = split_file(work.lane_path, work.depth, scratch);
      if (work.temporary) {
        fs::remove(work.reference_path);
        fs::remove(work.lane_path);
      }
      for (std::size_t index = 0; index < kFanout; ++index) {
        pending.push_back({
            .reference_path = ref_parts.at(index),
            .lane_path = lane_parts.at(index),
            .depth = work.depth + 1U,
            .temporary = true,
        });
      }
      continue;
    }

    std::unordered_map<std::string, match_state> matches;
    auto ref_input = open_input(work.reference_path);
    index_entry entry;
    while (read_entry(ref_input, entry)) {
      if (!matches
               .emplace(entry.key,
                        match_state{
                            .position = entry.value.at(0),
                            .seen = false,
                        })
               .second) {
        return "duplicate read IDs in the primary lane";
      }
    }
    auto lane_input = open_input(work.lane_path);
    std::size_t found = 0;
    while (read_entry(lane_input, entry)) {
      const auto it = matches.find(entry.key);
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
      const auto bytes = std::bit_cast<std::array<char, sizeof(location)>>(loc);
      locations.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      if (!locations) {
        throw std::runtime_error("Failed to write grouped recovery positions.");
      }
    }
    if (found != matches.size()) {
      return "read IDs are missing from a grouped lane";
    }
    if (work.temporary) {
      ref_input.clear();
      ref_input.close();
      if (ref_input.fail()) {
        throw std::runtime_error(
            "Failed to close grouped recovery reference partition.");
      }
      lane_input.clear();
      lane_input.close();
      if (lane_input.fail()) {
        throw std::runtime_error(
            "Failed to close grouped recovery lane partition.");
      }
      fs::remove(work.reference_path);
      fs::remove(work.lane_path);
    }
  }
  return {};
}

auto spool_record(BufferedDiskWriter &out, uint64_t &offset,
                  const std::string &record) -> std::array<uint64_t, 2> {
  const auto record_size = static_cast<uint64_t>(record.size());
  const auto max_spool_position =
      static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max());
  if (offset > max_spool_position ||
      record_size > max_spool_position - offset) {
    throw std::runtime_error("Grouped recovery spool is too large.");
  }
  const uint64_t start = offset;
  out.write(record);
  offset += record_size;
  return {
      start,
      record_size,
  };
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

struct reference_index {
  fs::path path;
  uint64_t count{};
  std::string failure;
};

auto create_reference_index(const grouped_recovery_lane &reads,
                            scratch_space &scratch, bool unzip)
    -> reference_index {
  const auto path = scratch.next();
  auto output = open_output(path);
  BufferedDiskWriter buffered_output(output, path);
  raw_reader reader(reads.paths.at(0),
                    !unzip && path_has_gzip_suffix(reads.paths.at(0)),
                    reads.params.encoding.fasta_mode);
  std::unique_ptr<raw_reader> mate;
  if (reads.paired) {
    mate = std::make_unique<raw_reader>(reads.paths.at(1),
                                        path_has_gzip_suffix(reads.paths.at(1)),
                                        reads.params.encoding.fasta_mode);
  }
  std::string header;
  std::string record;
  std::string mate_header;
  std::string mate_record;
  uint64_t count = 0;
  while (reader.next(header, record)) {
    index_entry entry;
    entry.key = read_key(header);
    if (entry.key.empty() || entry.key.size() > kPartitionLimit) {
      return {
          .path = path,
          .count = count,
          .failure = "a primary read ID is empty or too large to match",
      };
    }
    if (mate) {
      if (!mate->next(mate_header, mate_record)) {
        return {
            .path = path,
            .count = count,
            .failure = "primary mates have different read counts",
        };
      }
      if (read_key(mate_header) != entry.key) {
        return {
            .path = path,
            .count = count,
            .failure = "read IDs differ between primary mates",
        };
      }
    }
    entry.value.at(0) = count++;
    write_entry(buffered_output, entry);
  }
  if (mate && mate->next(mate_header, mate_record)) {
    return {
        .path = path,
        .count = count,
        .failure = "primary mates have different read counts",
    };
  }
  buffered_output.flush();
  output.close();
  if (!output) {
    throw std::runtime_error("Failed to close grouped recovery index.");
  }
  return {.path = path, .count = count, .failure = {}};
}

struct staged_lane {
  fs::path index_path;
  fs::path positions_path;
  std::array<fs::path, 2> spool_paths;
  std::size_t stream_count{};
  std::string failure;
};

auto stage_lane(const grouped_recovery_lane &lane, scratch_space &scratch,
                uint64_t expected_count, bool unzip) -> staged_lane {
  const auto index_path = scratch.next();
  const auto positions_path = scratch.next();
  std::array<fs::path, 2> spool_paths{scratch.next(), scratch.next()};
  auto index_out = open_output(index_path);
  BufferedDiskWriter buffered_index(index_out, index_path);
  std::array<std::ofstream, 2> spools;
  std::array<std::unique_ptr<BufferedDiskWriter>, 2> buffered_spools;
  std::array<uint64_t, 2> spool_offsets{};
  std::array<std::unique_ptr<raw_reader>, 2> readers;
  const std::size_t stream_count = lane.paired ? 2U : 1U;
  for (std::size_t stream_index = 0; stream_index < stream_count;
       ++stream_index) {
    spools.at(stream_index) = open_output(spool_paths.at(stream_index));
    buffered_spools.at(stream_index) = std::make_unique<BufferedDiskWriter>(
        spools.at(stream_index), spool_paths.at(stream_index));
    readers.at(stream_index) = std::make_unique<raw_reader>(
        lane.paths.at(stream_index),
        !unzip && path_has_gzip_suffix(lane.paths.at(stream_index)),
        lane.params.encoding.fasta_mode);
  }
  uint64_t lane_count = 0;
  std::string header;
  std::string record;
  std::string mate_header;
  std::string mate_record;
  while (readers.at(0)->next(header, record)) {
    index_entry entry;
    entry.key = read_key(header);
    if (entry.key.empty() || entry.key.size() > kPartitionLimit) {
      return {
          .index_path = index_path,
          .positions_path = positions_path,
          .spool_paths = spool_paths,
          .stream_count = stream_count,
          .failure = "a grouped lane read ID is empty or too large to match",
      };
    }
    if (record.back() != '\n') {
      return {
          .index_path = index_path,
          .positions_path = positions_path,
          .spool_paths = spool_paths,
          .stream_count = stream_count,
          .failure = "a grouped lane record has no terminating newline",
      };
    }
    const auto first =
        spool_record(*buffered_spools.at(0), spool_offsets.at(0), record);
    entry.value.at(0) = first.at(0);
    entry.value.at(1) = first.at(1);
    if (lane.paired) {
      if (!readers.at(1)->next(mate_header, mate_record)) {
        return {
            .index_path = index_path,
            .positions_path = positions_path,
            .spool_paths = spool_paths,
            .stream_count = stream_count,
            .failure = "paired index lanes have different read counts",
        };
      }
      if (read_key(mate_header) != entry.key) {
        return {
            .index_path = index_path,
            .positions_path = positions_path,
            .spool_paths = spool_paths,
            .stream_count = stream_count,
            .failure = "read IDs differ between paired grouped lanes",
        };
      }
      if (mate_record.back() != '\n') {
        return {
            .index_path = index_path,
            .positions_path = positions_path,
            .spool_paths = spool_paths,
            .stream_count = stream_count,
            .failure = "a grouped lane record has no terminating newline",
        };
      }
      const auto second = spool_record(*buffered_spools.at(1),
                                       spool_offsets.at(1), mate_record);
      entry.value.at(2) = second.at(0);
      entry.value.at(3) = second.at(1);
    }
    write_entry(buffered_index, entry);
    ++lane_count;
  }
  if (lane.paired && readers.at(1)->next(mate_header, mate_record)) {
    return {
        .index_path = index_path,
        .positions_path = positions_path,
        .spool_paths = spool_paths,
        .stream_count = stream_count,
        .failure = "paired index lanes have different read counts",
    };
  }
  if (lane_count != expected_count) {
    return {
        .index_path = index_path,
        .positions_path = positions_path,
        .spool_paths = spool_paths,
        .stream_count = stream_count,
        .failure = "grouped lanes have different read counts",
    };
  }
  buffered_index.flush();
  index_out.close();
  if (!index_out) {
    throw std::runtime_error("Failed to close grouped recovery index.");
  }
  for (std::size_t stream_index = 0; stream_index < stream_count;
       ++stream_index) {
    buffered_spools.at(stream_index)->flush();
    spools.at(stream_index).close();
    if (!spools.at(stream_index)) {
      throw std::runtime_error("Failed to close grouped recovery spool.");
    }
  }
  return {
      .index_path = index_path,
      .positions_path = positions_path,
      .spool_paths = spool_paths,
      .stream_count = stream_count,
      .failure = {},
  };
}

auto reorder_lane(const grouped_recovery_lane &lane, const staged_lane &staged,
                  const fs::path &reference, uint64_t count, bool unzip,
                  scratch_space &scratch,
                  std::vector<std::pair<fs::path, fs::path>> &replacements)
    -> std::string_view {
  const auto open_mode = static_cast<std::ios::openmode>(
      static_cast<unsigned int>(std::ios::in) |
      static_cast<unsigned int>(std::ios::out) |
      static_cast<unsigned int>(std::ios::binary) |
      static_cast<unsigned int>(std::ios::trunc));
  std::fstream positions(staged.positions_path, open_mode);
  if (!positions) {
    throw std::runtime_error("Failed to create grouped recovery positions.");
  }
  const auto max_positions_size =
      static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max());
  if (count > max_positions_size / sizeof(location)) {
    throw std::runtime_error("Grouped recovery index is too large.");
  }
  uint64_t bytes_remaining = count * sizeof(location);
  std::array<char, kRecoveryIoBufferSize> zeroes{};
  BufferedDiskWriter buffered_positions(positions, staged.positions_path);
  while (bytes_remaining > 0) {
    const std::size_t chunk_size =
        bytes_remaining < zeroes.size()
            ? static_cast<std::size_t>(bytes_remaining)
            : zeroes.size();
    buffered_positions.write({zeroes.data(), chunk_size});
    bytes_remaining -= chunk_size;
  }
  buffered_positions.flush();
  positions.seekp(0);
  const std::string_view failure =
      match_partition(reference, staged.index_path, 0, positions, scratch);
  if (!failure.empty()) {
    return failure;
  }
  positions.flush();
  positions.seekg(0);
  std::array<std::ifstream, 2> inputs;
  std::array<std::unique_ptr<raw_writer>, 2> outputs;
  for (std::size_t stream_index = 0; stream_index < staged.stream_count;
       ++stream_index) {
    inputs.at(stream_index) = open_input(staged.spool_paths.at(stream_index));
    const auto candidate = scratch.next();
    const bool gzip =
        !unzip && path_has_gzip_suffix(lane.paths.at(stream_index));
    const auto &gzip_stream = stream_index == 0U
                                  ? lane.params.gzip.streams.at(0)
                                  : lane.params.gzip.streams.at(1);
    outputs.at(stream_index) = std::make_unique<raw_writer>(
        candidate, gzip, gzip_stream.is_bgzf,
        gzip_output_compression_level(gzip_stream,
                                      lane.params.encoding.compression_level));
    replacements.emplace_back(candidate, fs::path(lane.paths.at(stream_index)));
  }
  for (uint64_t index = 0; index < count; ++index) {
    location loc;
    read_binary(positions, loc);
    if (!positions) {
      throw std::runtime_error("Truncated grouped recovery positions.");
    }
    for (std::size_t stream_index = 0; stream_index < staged.stream_count;
         ++stream_index) {
      const std::size_t offset_index = stream_index * 2U;
      outputs.at(stream_index)
          ->append(read_spooled(inputs.at(stream_index),
                                loc.value.at(offset_index),
                                loc.value.at(offset_index + 1U)));
    }
  }
  for (std::size_t stream_index = 0; stream_index < staged.stream_count;
       ++stream_index) {
    outputs.at(stream_index)->close();
  }
  return {};
}

} // namespace

auto recover_grouped_lane_order(
    const grouped_recovery_lane &reads,
    const std::vector<grouped_recovery_lane> &other_lanes,
    const fs::path &scratch_dir, bool unzip) -> std::string {
  if (!reads.params.encoding.preserve_id) {
    return "read IDs were stripped";
  }
  if (std::ranges::any_of(other_lanes, [](const auto &lane) {
        return !lane.params.encoding.preserve_id;
      })) {
    return "read IDs were stripped from a grouped lane";
  }
  scratch_space scratch(scratch_dir);
  const auto reference = create_reference_index(reads, scratch, unzip);
  if (!reference.failure.empty()) {
    return reference.failure;
  }
  std::vector<std::pair<fs::path, fs::path>> replacements;
  for (const auto &lane : other_lanes) {
    const auto staged = stage_lane(lane, scratch, reference.count, unzip);
    if (!staged.failure.empty()) {
      return staged.failure;
    }
    const std::string_view failure =
        reorder_lane(lane, staged, reference.path, reference.count, unzip,
                     scratch, replacements);
    if (!failure.empty()) {
      return std::string(failure);
    }
  }
  for (const auto &[candidate, output] : replacements) {
    std::ifstream input(candidate, std::ios::binary);
    if (!input) {
      throw std::runtime_error("Failed to open grouped recovery replacement.");
    }
    std::ofstream output_stream(output, std::ios::binary);
    if (!output_stream) {
      throw std::runtime_error("Failed to create grouped recovery output.");
    }
    std::array<char, kRecoveryIoBufferSize> buffer{};
    while (input) {
      input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize count = input.gcount();
      if (count > 0) {
        write_disk_bytes(output_stream, output,
                         {buffer.data(), static_cast<std::size_t>(count)});
      }
    }
    if (input.bad()) {
      throw std::runtime_error("Failed to read grouped recovery replacement.");
    }
  }
  return {};
}

} // namespace spring
