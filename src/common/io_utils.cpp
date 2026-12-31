// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Implements
// binary, gzip, BGZF, and libbsc I/O helpers shared across the compression and
// decompression pipeline.

#include "io_utils.h"

#include "bgzf.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "integrity_utils.h"
#include "interrupt.h"
#include "libbsc.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "thread_pool.h"
#include "zlib.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iosfwd>
#include <istream>
#include <iterator>
#include <libdeflate.h>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

// I/O utilities: helpers for reading FASTQ/FASTA inputs, BGZF handling, and
// integration with compression libraries used by the preprocessing stage.

namespace spring {

auto detail::checked_sequence_length(std::size_t length,
                                     std::string_view format) -> uint32_t {
  if (length > std::numeric_limits<uint32_t>::max()) {
    throw std::runtime_error(std::string(format) +
                             " sequence exceeds supported length.");
  }
  return static_cast<uint32_t>(length);
}

namespace {

const char *const kInvalidFastqError =
    "Invalid FASTQ(A) file. Number of lines not multiple of 4(2)";

constexpr std::streamsize kGzipChunkSize =
    static_cast<std::streamsize>(1U << 15U);
constexpr std::size_t kDeflateInputBytes = 1U << 16U;
constexpr std::size_t kDeflateOutputBytes = 1U << 16U;
constexpr unsigned kGzipReadBufferBytes = 1U << 17U;
constexpr unsigned kLowByteMask = 0xffU;
constexpr unsigned kBitsPerOctet = 8U;
constexpr uint32_t kReadInterruptCheckMask = 0xffU;
constexpr std::size_t kGzipHeaderBytes = 10;
constexpr unsigned char kGzipMagic1 = 0x1f;
constexpr unsigned char kGzipMagic2 = 0x8b;
constexpr unsigned kGzipExtraFlag = 0x04U;
constexpr unsigned kGzipNameFlag = 0x08U;
constexpr unsigned kGzipCommentFlag = 0x10U;
constexpr unsigned kGzipHeaderCrcFlag = 0x02U;
constexpr std::size_t kGzipMtimeOffset = 4;
constexpr std::size_t kGzipExtraFlagsOffset = 8;
constexpr std::size_t kGzipOsOffset = 9;
constexpr std::size_t kGzipTrailerBytes = 8;
constexpr std::size_t kGzipCrcBytes = 4;

struct read_range {
  uint64_t start;
  uint64_t end;
};

template <typename Element>
auto nth(Element *base, std::size_t count, std::size_t index) -> Element & {
  return spring::at(std::span<Element>(base, count), index);
}

template <typename Element>
auto advanced(Element *base, std::size_t count, std::size_t offset)
    -> Element * {
  return std::span<Element>(base, count).subspan(offset).data();
}

auto compute_read_ranges(uint32_t num_reads, int num_thr)
    -> std::vector<read_range> {
  if (num_thr <= 0) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:ranges, compute_read_ranges invalid "
              "threads: path=compute_read_ranges" +
              std::string(", expected_bytes=1, actual_bytes=") +
              std::to_string(num_thr) + ", index=" + std::to_string(num_reads));
    });
    throw std::runtime_error("Number of threads must be positive.");
  }

  std::vector<read_range> ranges(static_cast<size_t>(num_thr));
  const uint64_t num_reads_per_thread = 1 + ((num_reads - 1) / num_thr);
  uint64_t next_start = 0;
  for (int thread_index = 0; thread_index < num_thr; ++thread_index) {
    read_range &range = ranges.at(static_cast<size_t>(thread_index));
    range.start = std::min<uint64_t>(next_start, num_reads);
    range.end =
        std::min<uint64_t>(range.start + num_reads_per_thread, num_reads);
    next_start = range.end;
  }
  return ranges;
}

auto gzip_runtime_error(gzFile file_handle, const std::string &prefix)
    -> std::runtime_error {
  int error_code = Z_OK;
  const char *message = gzerror(file_handle, &error_code);
  if (message == nullptr || error_code == Z_OK) {
    return std::runtime_error(prefix);
  }
  return std::runtime_error(prefix + ": " + message);
}

auto count_gzip_uncompressed_bytes(const std::string &path) -> uint64_t {
  gzFile file_handle = gzopen(path.c_str(), "rb");
  if (file_handle == nullptr) {
    throw std::runtime_error("Failed to open gzip file for size probe: " +
                             path);
  }

  std::vector<char> buffer(static_cast<size_t>(kGzipChunkSize));
  uint64_t total_uncompressed_bytes = 0;

  while (true) {
    const int bytes_read = gzread(file_handle, buffer.data(),
                                  static_cast<unsigned int>(buffer.size()));
    if (bytes_read > 0) {
      total_uncompressed_bytes += static_cast<uint64_t>(bytes_read);
      continue;
    }
    int error_code = Z_OK;
    gzerror(file_handle, &error_code);
    if (bytes_read == 0 && error_code == Z_OK) {
      break;
    }

    const std::string message =
        gzip_runtime_error(file_handle,
                           "Failed reading gzip size probe for " + path)
            .what();
    gzclose(file_handle);
    throw std::runtime_error(message);
  }

  if (gzclose(file_handle) != Z_OK) {
    throw std::runtime_error("Failed closing gzip size probe for " + path);
  }
  return total_uncompressed_bytes;
}

// After the gzip header/optional fields are consumed, skip the deflate body and
// 8-byte CRC/ISIZE trailer so the next concatenated member can be scanned.
// BGZF members expose BSIZE (total member size - 1) and can seek directly;
// their ISIZE trailer gives the uncompressed length without inflating. Other
// members are inflated once and the produced byte count is added to
// uncompressed_bytes.
struct gzip_member_body_info {
  std::streampos member_start;
  uint16_t bgzf_bsiz = 0;
};

auto skip_gzip_member_body(std::ifstream &fin,
                           const gzip_member_body_info &member,
                           uint64_t &uncompressed_bytes) -> bool {
  const std::streampos member_start = member.member_start;
  const uint16_t bgzf_bsiz = member.bgzf_bsiz;
  if (bgzf_bsiz != 0) {
    constexpr std::streamoff kIsizeBytes = 4;
    const std::streamoff member_size =
        static_cast<std::streamoff>(bgzf_bsiz) + 1;
    if (member_size < kIsizeBytes) {
      return false;
    }
    fin.clear();
    fin.seekg(member_start + member_size - kIsizeBytes);
    std::array<unsigned char, 4> isize{};
    if (!fin.read(byte_ptr(isize.data()), kIsizeBytes)) {
      return false;
    }
    uncompressed_bytes +=
        static_cast<uint64_t>(isize.at(0)) |
        (static_cast<uint64_t>(isize.at(1)) << kBitsPerOctet) |
        (static_cast<uint64_t>(isize.at(2)) << (2U * kBitsPerOctet)) |
        (static_cast<uint64_t>(isize.at(3)) << (3U * kBitsPerOctet));
    return true;
  }

  z_stream stream{};
  stream.zalloc = Z_NULL;
  stream.zfree = Z_NULL;
  stream.opaque = Z_NULL;
  stream.avail_in = 0;
  stream.next_in = Z_NULL;
  // Raw deflate: gzip header already consumed by the caller.
  if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
    return false;
  }

  std::vector<unsigned char> input(kDeflateInputBytes);
  std::vector<unsigned char> output(kDeflateOutputBytes);
  uint64_t member_bytes = 0;
  int inflate_status = Z_OK;
  while (inflate_status != Z_STREAM_END) {
    if (stream.avail_in == 0) {
      fin.read(byte_ptr(input.data()),
               static_cast<std::streamsize>(input.size()));
      const std::streamsize got = fin.gcount();
      if (got <= 0) {
        inflateEnd(&stream);
        return false;
      }
      stream.avail_in = static_cast<uInt>(got);
      stream.next_in = input.data();
    }
    stream.avail_out = static_cast<uInt>(output.size());
    stream.next_out = output.data();
    inflate_status = inflate(&stream, Z_NO_FLUSH);
    // total_out is 32-bit on LLP64 targets, so count produced bytes directly.
    member_bytes += output.size() - stream.avail_out;
    if (inflate_status == Z_STREAM_END) {
      break;
    }
    if (inflate_status == Z_OK) {
      continue;
    }
    if (inflate_status == Z_BUF_ERROR && stream.avail_in == 0) {
      continue;
    }
    inflateEnd(&stream);
    return false;
  }

  const auto unused = static_cast<std::streamoff>(stream.avail_in);
  uncompressed_bytes += member_bytes;
  inflateEnd(&stream);
  // A short final read may set eofbit; clear before relative seeks.
  fin.clear();
  if (unused > 0) {
    fin.seekg(-unused, std::ios::cur);
    if (!fin) {
      return false;
    }
  }
  // The CRC32 + ISIZE trailer must be present and consistent with the output
  // length; anything else falls back to the strict gzread probe.
  std::array<unsigned char, kGzipTrailerBytes> trailer{};
  if (!fin.read(byte_ptr(trailer.data()),
                static_cast<std::streamsize>(trailer.size()))) {
    return false;
  }
  const uint32_t trailer_isize =
      static_cast<uint32_t>(trailer.at(kGzipCrcBytes)) |
      (static_cast<uint32_t>(trailer.at(kGzipCrcBytes + 1)) << kBitsPerOctet) |
      (static_cast<uint32_t>(trailer.at(kGzipCrcBytes + 2))
       << (2U * kBitsPerOctet)) |
      (static_cast<uint32_t>(trailer.at(kGzipCrcBytes + 3))
       << (3U * kBitsPerOctet));
  return trailer_isize == static_cast<uint32_t>(member_bytes);
}

void append_fastq_record(std::string &out, const std::string &read_id,
                         const std::string &read,
                         const std::string *quality_or_null,
                         const bool use_crlf, const bool fasta_mode,
                         const bool quality_header_has_id,
                         const std::vector<uint32_t> *fasta_segments) {
  const char *eol = use_crlf ? "\r\n" : "\n";
  out += read_id;
  out += eol;
  if (fasta_mode && fasta_segments != nullptr &&
      !fasta_line_segments_are_trivial(*fasta_segments, read.size())) {
    const uint64_t dna_total = std::accumulate(
        fasta_segments->begin(), fasta_segments->end(), uint64_t{0});
    if (dna_total != read.size()) {
      // Layout no longer matches (e.g. assay strip); fall back to one line.
      out += read;
      out += eol;
    } else {
      size_t cursor = 0;
      for (const unsigned int len : *fasta_segments) {
        if (len > 0) {
          out.append(read, cursor, len);
          cursor += len;
        }
        out += eol;
      }
    }
  } else {
    out += read;
    out += eol;
  }
  if (!fasta_mode) {
    if (quality_header_has_id) {
      // Restore the ID on the quality header line
      out += '+';
      // Extract the ID part without the leading '@'
      if (!read_id.empty() && read_id.at(0) == '@') {
        out.append(read_id, 1, std::string::npos);
      }
    } else {
      out += '+';
    }
    out += eol;
    if (quality_or_null != nullptr) {
      out += *quality_or_null;
      out += eol;
    } else {
      out.append(read.size(), 'I');
      out += eol;
    }
  }
}

void append_fastq_records_range(
    std::string &output_buffer, std::string const *id_array,
    std::string const *read_array, const std::string *quality_or_null,
    const read_range range, const bool use_crlf, const bool fasta_mode,
    const bool quality_header_has_id = false,
    const FastaLineSegments *fasta_line_segments = nullptr) {
  const auto record_count = static_cast<std::size_t>(range.end);
  for (uint64_t read_index = range.start; read_index < range.end;
       read_index++) {
    const auto record_index = static_cast<std::size_t>(read_index);
    const std::vector<uint32_t> *segs = nullptr;
    if (fasta_line_segments != nullptr &&
        read_index < fasta_line_segments->size()) {
      segs = &fasta_line_segments->at(record_index);
    }
    const std::string *quality = nullptr;
    if (quality_or_null != nullptr) {
      quality = &nth(quality_or_null, record_count, record_index);
    }
    append_fastq_record(output_buffer,
                        nth(id_array, record_count, record_index),
                        nth(read_array, record_count, record_index), quality,
                        use_crlf, fasta_mode, quality_header_has_id, segs);
  }
}

#pragma pack(push, 1)
struct bsc_archive_block_header {
  std::int64_t block_offset;
  signed char record_size;
  signed char sorting_contexts;
};

struct bsc_str_array_block_header {
  signed char record_size;
  signed char sorting_contexts;
};
#pragma pack(pop)

constexpr size_t kBscArchiveBlockSize =
    static_cast<size_t>(25U) * 1024U * 1024U;
constexpr int kPhredAsciiOffset = 33;
constexpr std::array<std::pair<int, int>, 6> kIlluminaQualityBins = {
    {
        {9, 6},
        {19, 15},
        {24, 22},
        {29, 27},
        {34, 33},
        {39, 37},
    },
};
constexpr int kIlluminaHighestQualityBin = 40;
constexpr std::size_t kQualityTableSize = 256;

// Callers already running on a pool worker are inside an outer parallel loop;
// keep their block compression serial instead of oversubscribing the cores.
auto bsc_block_worker_count(const size_t block_count) -> int {
  if (block_count < 2 || ThreadPool::on_worker_thread()) {
    return 1;
  }
  return std::max(1, ScopedParallelThreadBudget::current());
}

// Runs libbsc's independent QLFC sub-blocks on the shared pool. A single large
// block compressed from the main thread (e.g. the packed sequence stream) is
// otherwise one serial job while the other cores idle; inside an outer
// parallel loop the sub-blocks stay serial.
void bsc_parallel_runner(const int count, const bsc_task_fn task,
                         void *context) {
  parallel_for(
      0, count, bsc_block_worker_count(static_cast<size_t>(count)),
      [&](int64_t index) -> void { task(context, static_cast<int>(index)); },
      1);
}

void ensure_libbsc_ready() {
  static std::once_flag init_once;
  std::call_once(init_once, [] {
    const int init_result = bsc_init();
    if (init_result != LIBBSC_NO_ERROR) {
      throw std::runtime_error("Failed to initialize libbsc.");
    }
    bsc_set_parallel_for(&bsc_parallel_runner);
  });
}

template <typename T>
void append_binary(std::vector<char> &buffer, const T &value) {
  const size_t old_size = buffer.size();
  buffer.resize(old_size + sizeof(T));
  std::memcpy(std::span<char>(buffer).subspan(old_size).data(), &value,
              sizeof(T));
}

template <typename T>
auto read_binary_or_throw(std::string_view bytes, size_t &cursor,
                          const std::string &label,
                          const std::string &input_label) -> T {
  if (cursor + sizeof(T) > bytes.size()) {
    throw std::runtime_error("Corrupt BSC byte stream for " + input_label +
                             ": truncated " + label + ".");
  }
  T value{};
  std::memcpy(&value,
              std::span<const char>(bytes).subspan(cursor, sizeof(T)).data(),
              sizeof(T));
  cursor += sizeof(T);
  return value;
}

void write_string_array_bytes_or_throw(const unsigned char *buffer,
                                       int data_size, std::string *string_array,
                                       uint32_t size_str_array,
                                       uint32_t const *string_lengths,
                                       uint32_t &pos_in_str_array,
                                       uint32_t &pos_in_current_str) {
  const std::size_t string_count = size_str_array;
  const auto block_bytes = static_cast<std::size_t>(data_size);
  int bytes_read = 0;
  while (bytes_read < data_size) {
    if (pos_in_str_array >= size_str_array) {
      throw std::runtime_error(
          "BSC decompression error - string array not large enough.");
    }
    const std::size_t string_index = pos_in_str_array;
    const uint32_t expected_length =
        nth(string_lengths, string_count, string_index);
    std::string &current = nth(string_array, string_count, string_index);

    if (pos_in_current_str == expected_length) {
      std::tie(pos_in_str_array, pos_in_current_str) =
          std::make_tuple(pos_in_str_array + 1U, uint32_t{0});
      continue;
    }

    if (current.size() != expected_length) {
      current.resize(expected_length);
    }

    const uint32_t bytes_remaining_in_string =
        expected_length - pos_in_current_str;
    const auto bytes_remaining_in_block =
        static_cast<uint32_t>(data_size - bytes_read);
    const uint32_t copy_size =
        (std::min)(bytes_remaining_in_string, bytes_remaining_in_block);
    std::memcpy(
        std::span<char>(current).subspan(pos_in_current_str, copy_size).data(),
        advanced(buffer, block_bytes, static_cast<std::size_t>(bytes_read)),
        copy_size);
    pos_in_current_str += copy_size;
    bytes_read += static_cast<int>(copy_size);
  }
}

struct fastq_columns {
  std::string *ids = nullptr;
  std::string *reads = nullptr;
  std::string *qualities = nullptr;
};

struct fastq_digests {
  uint32_t *sequence = nullptr;
  uint32_t *quality = nullptr;
  uint32_t *id = nullptr;
  fastq_format_notes *notes = nullptr;
};

auto note_crlf(bool *saw_crlf, const std::string &line) -> void {
  if (saw_crlf != nullptr && !line.empty() && line.back() == '\r') {
    *saw_crlf = true;
  }
}

// Records the line ending a line used, and whether the final line was
// unterminated. Must be called right after the getline that read `line`.
auto note_line_ending(const fastq_digests &digests, const std::istream &input,
                      const std::string &line) -> void {
  fastq_format_notes *notes = digests.notes;
  if (notes == nullptr) {
    return;
  }
  if (notes->record_format) {
    notes->recorder.note_line(line, !input.eof());
  }
  if (input.eof()) {
    notes->missing_final_newline = true;
  } else if (!line.empty() && line.back() == '\r') {
    notes->saw_crlf_line = true;
  } else {
    notes->saw_lf_line = true;
  }
}

auto sequence_contains_n(const std::string &sequence) -> uint8_t {
  return static_cast<uint8_t>(sequence.find_first_of("Nn") !=
                              std::string::npos);
}

auto read_fasta_sequence(std::istream &input, std::string &sequence,
                         bool *saw_crlf, FastaLineSegments *fasta_line_segments,
                         uint32_t record_index, uint32_t num_reads,
                         uint32_t *read_lengths, uint8_t *read_contains_n,
                         fastq_digests digests) -> void {
  sequence.clear();
  while (true) {
    const int next = input.peek();
    if (next == std::char_traits<char>::eof()) {
      break;
    }
    const auto next_ch = static_cast<unsigned char>(next);
    if (next_ch == static_cast<unsigned char>('>') ||
        next_ch == static_cast<unsigned char>('@')) {
      break;
    }
    std::string line;
    if (!std::getline(input, line)) {
      if (input.bad() || (!input.eof() && input.fail())) {
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("block_id=io-utils:fastq-read, read_fastq_block I/O failure: "
                  "path=fasta-sequence, index=" +
                  std::to_string(record_index));
        });
        throw std::runtime_error(
            "Failed reading FASTA sequence line (I/O error, not EOF).");
      }
      break;
    }
    note_line_ending(digests, input, line);
    note_crlf(saw_crlf, line);
    remove_CR_from_end(line);
    if (fasta_line_segments != nullptr) {
      if (line.size() > std::numeric_limits<uint32_t>::max()) {
        throw std::runtime_error(
            "FASTA sequence line exceeds supported length.");
      }
      fasta_line_segments->at(record_index)
          .push_back(static_cast<uint32_t>(line.size()));
    }
    if (line.empty()) {
      continue;
    }
    sequence.append(line);
  }
  if (digests.sequence != nullptr) {
    update_record_crc(*digests.sequence, sequence);
  }
  if (read_lengths != nullptr) {
    nth(read_lengths, num_reads, record_index) =
        detail::checked_sequence_length(sequence.size(), "FASTA");
  }
  if (read_contains_n != nullptr) {
    nth(read_contains_n, num_reads, record_index) =
        sequence_contains_n(sequence);
  }
}

auto read_fastq_record(std::istream &input, const std::string &read_id,
                       std::string &sequence, std::string &quality,
                       bool *saw_crlf, uint32_t record_index,
                       uint32_t num_reads, uint32_t *read_lengths,
                       uint8_t *read_contains_n, bool validate_quality_length,
                       fastq_digests digests) -> void {
  if (!std::getline(input, sequence)) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:fastq-read, read_fastq_block parse failure: "
              "path=sequence, expected_bytes=1, actual_bytes=0, index=" +
              std::to_string(record_index));
    });
    throw std::runtime_error(kInvalidFastqError);
  }
  note_line_ending(digests, input, sequence);
  note_crlf(saw_crlf, sequence);
  remove_CR_from_end(sequence);
  const uint32_t sequence_length =
      detail::checked_sequence_length(sequence.size(), "FASTQ");
  if (digests.sequence != nullptr) {
    update_record_crc(*digests.sequence, sequence);
  }
  if (read_lengths != nullptr) {
    nth(read_lengths, num_reads, record_index) = sequence_length;
  }
  if (read_contains_n != nullptr) {
    nth(read_contains_n, num_reads, record_index) =
        sequence_contains_n(sequence);
  }

  std::string plus_line;
  if (!std::getline(input, plus_line)) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:fastq-read, read_fastq_block parse failure: "
              "path=plus, expected_bytes=43, actual_bytes=0, index=" +
              std::to_string(record_index));
    });
    throw std::runtime_error(kInvalidFastqError);
  }
  note_line_ending(digests, input, plus_line);
  note_crlf(saw_crlf, plus_line);
  if (plus_line.empty() || plus_line.at(0) != '+') {
    const int actual_plus_char =
        plus_line.empty() ? 0 : static_cast<unsigned char>(plus_line.at(0));
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:fastq-read, read_fastq_block parse "
              "failure: path=plus, expected_bytes=43, actual_bytes=" +
              std::to_string(actual_plus_char) +
              ", index=" + std::to_string(record_index));
    });
    throw std::runtime_error(kInvalidFastqError);
  }
  if (digests.notes != nullptr) {
    std::string_view plus(plus_line);
    if (plus.back() == '\r') {
      plus.remove_suffix(1);
    }
    const bool matches_stored_form =
        digests.notes->plus_repeats_id
            ? (plus.size() == read_id.size() && !read_id.empty() &&
               plus.substr(1) == std::string_view(read_id).substr(1))
            : plus.size() == 1;
    if (!matches_stored_form) {
      digests.notes->nonstandard_plus = true;
    }
    if (digests.notes->record_format) {
      digests.notes->recorder.note_plus_line(plus, read_id);
    }
  }
  if (!std::getline(input, quality)) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:fastq-read, read_fastq_block parse failure: "
              "path=quality, expected_bytes=1, actual_bytes=0, index=" +
              std::to_string(record_index));
    });
    throw std::runtime_error(kInvalidFastqError);
  }
  note_line_ending(digests, input, quality);
  note_crlf(saw_crlf, quality);
  remove_CR_from_end(quality);
  if (validate_quality_length && quality.size() != sequence.size()) {
    throw std::runtime_error("Read length does not match quality length.");
  }
  if (digests.quality != nullptr) {
    update_record_crc(*digests.quality, quality);
  }
}

} // namespace

auto fasta_line_segments_are_trivial(const std::vector<uint32_t> &segments,
                                     const std::size_t sequence_length)
    -> bool {
  if (segments.empty()) {
    // No lines were recorded. For a non-empty sequence that means "no layout
    // information" (single line). An empty record with zero lines must not be
    // written back as a blank line, so it needs an explicit layout entry.
    return sequence_length != 0;
  }
  return segments.size() == 1 &&
         static_cast<std::size_t>(segments.at(0)) == sequence_length;
}

auto build_fasta_layout_block_bytes(const FastaLineSegments &segments,
                                    const uint32_t start_index,
                                    const uint32_t num_reads)
    -> std::vector<char> {
  if (start_index > segments.size() ||
      static_cast<uint64_t>(start_index) + num_reads > segments.size()) {
    throw std::runtime_error("FASTA layout block out of range.");
  }
  std::vector<char> bytes;
  constexpr size_t kLayoutReserveBytesPerRead = 8;
  bytes.reserve(static_cast<size_t>(num_reads) * kLayoutReserveBytesPerRead);
  auto const append_u16 = [&](uint16_t value) -> void {
    const auto bits = static_cast<unsigned>(value);
    bytes.push_back(static_cast<char>(bits & kLowByteMask));
    bytes.push_back(static_cast<char>((bits >> kBitsPerOctet) & kLowByteMask));
  };
  auto const append_u32 = [&](uint32_t value) -> void {
    bytes.push_back(static_cast<char>(value & kLowByteMask));
    bytes.push_back(static_cast<char>((value >> kBitsPerOctet) & kLowByteMask));
    bytes.push_back(
        static_cast<char>((value >> (2U * kBitsPerOctet)) & kLowByteMask));
    bytes.push_back(
        static_cast<char>((value >> (3U * kBitsPerOctet)) & kLowByteMask));
  };
  for (uint32_t index = 0; index < num_reads; ++index) {
    const auto &segs =
        segments.at(static_cast<std::size_t>(start_index) + index);
    if (segs.size() > std::numeric_limits<uint16_t>::max()) {
      throw std::runtime_error("FASTA layout has too many line segments.");
    }
    append_u16(static_cast<uint16_t>(segs.size()));
    for (uint32_t const len : segs) {
      append_u32(len);
    }
  }
  return bytes;
}

auto build_fasta_layout_block_bytes_v3(const FastaLineSegments &segments,
                                       const uint32_t start_index,
                                       const uint32_t num_reads)
    -> std::vector<char> {
  if (start_index > segments.size() ||
      static_cast<uint64_t>(start_index) + num_reads > segments.size()) {
    throw std::runtime_error("FASTA layout block out of range.");
  }
  std::vector<char> bytes;
  auto const append_u32 = [&](uint32_t value) -> void {
    bytes.push_back(static_cast<char>(value & kLowByteMask));
    bytes.push_back(static_cast<char>((value >> kBitsPerOctet) & kLowByteMask));
    bytes.push_back(
        static_cast<char>((value >> (2U * kBitsPerOctet)) & kLowByteMask));
    bytes.push_back(
        static_cast<char>((value >> (3U * kBitsPerOctet)) & kLowByteMask));
  };
  for (uint32_t index = 0; index < num_reads; ++index) {
    const auto &segs =
        segments.at(static_cast<std::size_t>(start_index) + index);
    if (segs.size() > std::numeric_limits<uint32_t>::max()) {
      throw std::runtime_error("FASTA layout has too many line segments.");
    }
    append_u32(static_cast<uint32_t>(segs.size()));
    for (uint32_t const len : segs) {
      append_u32(len);
    }
  }
  return bytes;
}

void decode_fasta_layout_block_bytes(const std::string_view bytes,
                                     const uint32_t num_reads,
                                     FastaLineSegments &segments_out,
                                     const uint32_t archive_format_version) {
  segments_out.assign(num_reads, {});
  size_t cursor = 0;
  const bool use_u32_segment_counts =
      archive_format_version >= ARCHIVE_FORMAT_VERSION_V3;
  // Convert through uint8_t so bytes >= 0x80 are not sign-extended.
  auto const byte_at = [&](size_t index) -> uint32_t {
    return static_cast<uint8_t>(spring::at(bytes, index));
  };
  auto const read_u16 = [&]() -> uint16_t {
    if (cursor + 2 > bytes.size()) {
      throw std::runtime_error(
          "Corrupt FASTA layout: truncated segment count.");
    }
    const auto value = static_cast<uint16_t>(
        byte_at(cursor) | (byte_at(cursor + 1) << kBitsPerOctet));
    cursor += 2;
    return value;
  };
  auto const read_u32 = [&]() -> uint32_t {
    if (cursor + 4 > bytes.size()) {
      throw std::runtime_error(
          "Corrupt FASTA layout: truncated segment length.");
    }
    const auto value = byte_at(cursor) |
                       (byte_at(cursor + 1) << kBitsPerOctet) |
                       (byte_at(cursor + 2) << (2U * kBitsPerOctet)) |
                       (byte_at(cursor + 3) << (3U * kBitsPerOctet));
    cursor += 4;
    return value;
  };
  for (uint32_t index = 0; index < num_reads; ++index) {
    const uint32_t nseg =
        use_u32_segment_counts ? read_u32() : static_cast<uint32_t>(read_u16());
    if (nseg > (bytes.size() - cursor) / sizeof(uint32_t)) {
      throw std::runtime_error(
          "Corrupt FASTA layout: truncated segment lengths.");
    }
    std::vector<uint32_t> &record = segments_out.at(index);
    record.resize(nseg);
    for (uint32_t segment_index = 0; segment_index < nseg; ++segment_index) {
      record.at(segment_index) = read_u32();
    }
  }
  if (cursor != bytes.size()) {
    throw std::runtime_error("Corrupt FASTA layout: trailing bytes remain.");
  }
}

gzip_istreambuf::gzip_istreambuf() : file_(nullptr) {}

gzip_istreambuf::gzip_istreambuf(const std::string &path) : file_(nullptr) {
  open(path);
}

gzip_istreambuf::~gzip_istreambuf() { close(); }

auto gzip_istreambuf::open(const std::string &path) -> bool {
  close();
  file_ = gzopen(path.c_str(), "rb");
  if (file_ != nullptr) {
    // zlib's default 8 KiB buffer makes the inflate loop syscall-heavy.
    gzbuffer(file_, kGzipReadBufferBytes);
  }
  return file_ != nullptr;
}

void gzip_istreambuf::close() {
  if (file_ != nullptr) {
    gzclose(file_);
    file_ = nullptr;
  }
}

auto gzip_istreambuf::is_open() const -> bool { return file_ != nullptr; }

auto gzip_istreambuf::compressed_offset() const -> uint64_t {
  if (!is_open()) {
    return 0;
  }

  const z_off_t current_offset = gzoffset(file_);
  return current_offset >= 0 ? static_cast<uint64_t>(current_offset) : 0;
}

auto gzip_istreambuf::underflow() -> gzip_istreambuf::int_type {
  if (!is_open()) {
    return traits_type::eof();
  }

  const std::span<char, kBufferSize> window(buffer_);
  const int bytes_read =
      gzread(file_, window.data(), static_cast<unsigned int>(kBufferSize));
  if (bytes_read > 0) {
    char *begin = window.data();
    setg(begin, begin,
         window.subspan(static_cast<std::size_t>(bytes_read)).data());
    return traits_type::to_int_type(*gptr());
  }

  // gzread returns -1 on error and 0 (or a short read already consumed) at
  // EOF. Treat only true EOF as end-of-stream; mid-stream zlib/disk errors
  // must not look like a clean truncated FASTQ.
  if (bytes_read < 0) {
    throw gzip_runtime_error(file_, "Failed to read gzip input");
  }
  int error_code = Z_OK;
  gzerror(file_, &error_code);
  if (error_code != Z_OK && error_code != Z_STREAM_END) {
    throw gzip_runtime_error(file_, "Failed to read gzip input");
  }
  return traits_type::eof();
}

gzip_istream::gzip_istream() : std::istream(&buffer_) {}

gzip_istream::gzip_istream(const std::string &path)
    : std::istream(&buffer_), buffer_(path) {}

auto gzip_istream::open(const std::string &path) -> bool {
  return buffer_.open(path);
}

void gzip_istream::close() { buffer_.close(); }

auto gzip_istream::is_open() const -> bool { return buffer_.is_open(); }

auto gzip_istream::compressed_offset() const -> uint64_t {
  return buffer_.compressed_offset();
}

auto gzip_compress_string(const std::string &input, int level) -> std::string {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:gzip-compress, gzip_compress_string "
            "start: input_bytes=" +
            std::to_string(input.size()) + ", level=" + std::to_string(level));
  });
  std::optional<CompressorLease> lease;
  try {
    lease.emplace(level);
  } catch (const std::runtime_error &) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:gzip-compress, gzip_compress_string "
              "alloc failure: input_bytes=" +
              std::to_string(input.size()) +
              ", level=" + std::to_string(level));
    });
    throw std::runtime_error("Failed allocating libdeflate gzip compressor.");
  }
  libdeflate_compressor *compressor = lease->get();

  std::string output;
  output.resize(libdeflate_gzip_compress_bound(input.size()));
  const size_t compressed_size = libdeflate_gzip_compress(
      compressor, input.data(), input.size(), output.data(), output.size());

  if (compressed_size == 0) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:gzip-compress, gzip_compress_string "
              "compression failure: input_bytes=" +
              std::to_string(input.size()) +
              ", output_capacity=" + std::to_string(output.size()));
    });
    throw std::runtime_error("Failed compressing gzip payload.");
  }

  output.resize(compressed_size);
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:gzip-compress, gzip_compress_string "
            "done: output_bytes=" +
            std::to_string(output.size()));
  });
  return output;
}

// True when the stream has no more input (peeks only, never consumes).
auto input_exhausted(std::istream &stream) -> bool {
  return stream.peek() == std::char_traits<char>::eof();
}

auto read_fastq_block(std::istream *input_stream, std::string *id_array,
                      std::string *read_array, std::string *quality_array,
                      const uint32_t &num_reads, const bool &fasta_flag,
                      uint32_t *read_lengths, uint8_t *read_contains_n,
                      uint32_t *sequence_crc, uint32_t *quality_crc,
                      uint32_t *id_crc, const bool validate_quality_length,
                      bool *saw_crlf, FastaLineSegments *fasta_line_segments,
                      fastq_format_notes *format_notes) -> uint32_t {
  const fastq_columns columns{
      .ids = id_array,
      .reads = read_array,
      .qualities = quality_array,
  };
  const fastq_digests digests{
      .sequence = sequence_crc,
      .quality = quality_crc,
      .id = id_crc,
      .notes = format_notes,
  };
  if (!fasta_flag && columns.qualities == nullptr) {
    throw std::runtime_error(
        "Quality output buffer is required when reading FASTQ blocks.");
  }

  if (saw_crlf != nullptr) {
    *saw_crlf = false;
  }
  if (fasta_line_segments != nullptr) {
    fasta_line_segments->assign(num_reads, {});
  }

  uint32_t reads_processed = 0;
  for (; reads_processed < num_reads; reads_processed++) {
    if ((reads_processed & kReadInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    std::string &id = nth(columns.ids, num_reads, reads_processed);
    if (!std::getline(*input_stream, id)) {
      if (input_stream->bad() ||
          (!input_stream->eof() && input_stream->fail())) {
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("block_id=io-utils:fastq-read, read_fastq_block I/O failure: "
                  "path=id, index=" +
                  std::to_string(reads_processed));
        });
        throw std::runtime_error(
            "Failed reading FASTQ(A) ID line (I/O error, not EOF).");
      }
      break;
    }
    note_line_ending(digests, *input_stream, id);
    note_crlf(saw_crlf, id);
    remove_CR_from_end(id);
    if (!fasta_flag && id.empty() && input_exhausted(*input_stream)) {
      // A single empty line where a record header belongs, with nothing after
      // it, is just a trailing blank line at the end of the file.
      if (format_notes != nullptr) {
        format_notes->trailing_blank_line = true;
        if (format_notes->record_format) {
          format_notes->recorder.note_trailing_blank_line();
        }
      }
      break;
    }
    if (digests.id != nullptr) {
      update_record_crc(*digests.id, id);
    }

    if (fasta_flag) {
      // Accept classic '>' FASTA and SPRING quality-less '@' headers. Consume
      // wrapped sequence lines until the next record header or EOF so pre-scan
      // max-length detection and ingest agree.
      read_fasta_sequence(*input_stream,
                          nth(columns.reads, num_reads, reads_processed),
                          saw_crlf, fasta_line_segments, reads_processed,
                          num_reads, read_lengths, read_contains_n, digests);
      continue;
    }

    read_fastq_record(*input_stream, id,
                      nth(columns.reads, num_reads, reads_processed),
                      nth(columns.qualities, num_reads, reads_processed),
                      saw_crlf, reads_processed, num_reads, read_lengths,
                      read_contains_n, validate_quality_length, digests);
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:fastq-read, read_fastq_block summary: "
            "requested_reads=" +
            std::to_string(num_reads) +
            ", processed_reads=" + std::to_string(reads_processed) +
            ", fasta_mode=" + std::string(fasta_flag ? "true" : "false"));
  });
  return reads_processed;
}

namespace {

struct fastq_format_flags {
  bool use_crlf;
  bool fasta_mode;
  bool quality_header_has_id;
};

struct plain_fastq_block {
  std::string *id_array;
  std::string *read_array;
  const std::string *quality_array;
  uint32_t num_reads;
  int num_thr;
  fastq_format_flags format;
  const FastaLineSegments *fasta_line_segments;
};

// Formats records [window_start, window_end) with one slice per thread.
void format_plain_fastq_window(const plain_fastq_block &block,
                               const read_range window,
                               std::vector<std::string> &formatted) {
  constexpr uint64_t kEstimatedRecordBytes = 320;
  const auto slice_count = static_cast<uint64_t>(formatted.size());
  const uint64_t window_size = window.end - window.start;
  std::string parallel_error;
  std::mutex error_mutex;
  parallel_for(
      0, static_cast<int64_t>(slice_count), static_cast<int>(slice_count),
      [&](int64_t tid) -> void {
        try {
          const auto slot = static_cast<uint64_t>(tid);
          const read_range range{
              .start = window.start + (window_size * slot / slice_count),
              .end = window.start + (window_size * (slot + 1) / slice_count),
          };
          std::string &local_buf = formatted.at(static_cast<size_t>(slot));
          local_buf.reserve((range.end - range.start) * kEstimatedRecordBytes);
          append_fastq_records_range(
              local_buf, block.id_array, block.read_array, block.quality_array,
              range, block.format.use_crlf, block.format.fasta_mode,
              block.format.quality_header_has_id, block.fasta_line_segments);
        } catch (const std::exception &ex) {
          std::scoped_lock const lock(error_mutex);
          if (parallel_error.empty()) {
            parallel_error = ex.what();
          }
        } catch (...) {
          std::scoped_lock const lock(error_mutex);
          if (parallel_error.empty()) {
            parallel_error = "Unknown plain FASTQ formatting failure.";
          }
        }
      },
      1);
  if (!parallel_error.empty()) {
    throw std::runtime_error(parallel_error);
  }
}

// Formats windows of records on all threads, then writes them in order. The
// window bounds the extra memory held next to the already-decoded block.
void write_plain_fastq_block(std::ofstream &output_stream,
                             const plain_fastq_block &block) {
  constexpr uint64_t kReadsPerThreadWindow = 16384;
  const auto thread_count = static_cast<uint64_t>(std::max(1, block.num_thr));
  const uint64_t window_reads = kReadsPerThreadWindow * thread_count;
  uint64_t total_plain_bytes = 0;
  std::vector<std::string> formatted(thread_count);
  for (uint64_t window_start = 0; window_start < block.num_reads;
       window_start += window_reads) {
    const uint64_t window_end =
        std::min<uint64_t>(window_start + window_reads, block.num_reads);
    for (std::string &chunk : formatted) {
      chunk.clear();
    }
    format_plain_fastq_window(
        block, read_range{.start = window_start, .end = window_end}, formatted);
    for (const std::string &chunk : formatted) {
      total_plain_bytes += chunk.size();
      output_stream.write(chunk.data(),
                          static_cast<std::streamsize>(chunk.size()));
    }
  }
  if (!output_stream || output_stream.bad()) {
    throw std::runtime_error("Failed to write plain FASTQ block");
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:fastq-write, write_fastq_block plain "
            "summary: total_plain_bytes=" +
            std::to_string(total_plain_bytes));
  });
}

} // namespace

void append_fastq_records(std::string &output_buffer,
                          const std::string *id_array,
                          const std::string *read_array,
                          const std::string *quality_array,
                          const uint32_t start, const uint32_t end,
                          const bool use_crlf, const bool fasta_mode,
                          const bool quality_header_has_id,
                          const FastaLineSegments *fasta_line_segments) {
  append_fastq_records_range(output_buffer, id_array, read_array, quality_array,
                             read_range{.start = start, .end = end}, use_crlf,
                             fasta_mode, quality_header_has_id,
                             fasta_line_segments);
}

void write_bgzf_eof(std::ofstream &output_stream) {
  const std::string eof_block = bgzf_eof_block();
  output_stream.write(eof_block.data(),
                      static_cast<std::streamsize>(eof_block.size()));
}

void write_text_block(std::ofstream &output_stream, const std::string &text,
                      const int num_thr, const bool gzip_flag,
                      const bool bgzf_flag, const int compression_level) {
  if (text.empty()) {
    return;
  }
  if (!gzip_flag && !bgzf_flag) {
    output_stream.write(text.data(), static_cast<std::streamsize>(text.size()));
  } else {
    const auto slices = static_cast<std::size_t>(std::max(1, num_thr));
    std::vector<std::vector<std::string>> compressed(slices);
    std::string parallel_error;
    std::mutex error_mutex;
    parallel_for(
        0, static_cast<int64_t>(slices), static_cast<int>(slices),
        [&](int64_t tid) -> void {
          try {
            const auto slot = static_cast<std::size_t>(tid);
            const std::size_t begin = text.size() * slot / slices;
            const std::size_t end = text.size() * (slot + 1) / slices;
            if (begin == end) {
              return;
            }
            const std::string slice = text.substr(begin, end - begin);
            if (bgzf_flag) {
              compressed.at(slot) =
                  bgzf_compress_buffer(slice, compression_level);
            } else {
              compressed.at(slot) = {
                  gzip_compress_string(slice, compression_level),
              };
            }
          } catch (const std::exception &ex) {
            std::scoped_lock const lock(error_mutex);
            parallel_error = ex.what();
          } catch (...) {
            std::scoped_lock const lock(error_mutex);
            parallel_error = "Unknown FASTQ compression failure.";
          }
        },
        1);
    if (!parallel_error.empty()) {
      throw std::runtime_error(parallel_error);
    }
    for (const auto &blocks : compressed) {
      for (const std::string &block : blocks) {
        output_stream.write(block.data(),
                            static_cast<std::streamsize>(block.size()));
      }
    }
  }
  if (!output_stream || output_stream.bad()) {
    throw std::runtime_error("Failed to write FASTQ block");
  }
}

void write_fastq_block(std::ofstream &output_stream, std::string *id_array,
                       std::string *read_array,
                       const std::string *quality_array,
                       const uint32_t &num_reads, const int &num_thr,
                       const bool &gzip_flag, const bool &bgzf_flag,
                       const int &compression_level, const bool use_crlf,
                       const bool fasta_mode, const bool quality_header_has_id,
                       const FastaLineSegments *fasta_line_segments) {
  if (num_reads == 0) {
    return;
  }

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:fastq-write, write_fastq_block start: reads=" +
            std::to_string(num_reads) + ", threads=" + std::to_string(num_thr) +
            ", gzip=" + std::string(gzip_flag ? "true" : "false") +
            ", bgzf=" + std::string(bgzf_flag ? "true" : "false") +
            ", fasta_mode=" + std::string(fasta_mode ? "true" : "false") +
            ", compression_level=" + std::to_string(compression_level));
  });

  if (bgzf_flag) {
    write_bgzf_fastq_block(output_stream, id_array, read_array, quality_array,
                           num_reads, num_thr, compression_level, use_crlf,
                           fasta_mode, quality_header_has_id,
                           fasta_line_segments);
  } else if (gzip_flag) {
    std::vector<std::string> compressed(static_cast<size_t>(num_thr));
    const std::vector<read_range> thread_ranges =
        compute_read_ranges(num_reads, num_thr);
    std::string parallel_error;
    std::mutex error_mutex;
    parallel_for(0, num_thr, num_thr, [&](int64_t tid) -> void {
      try {
        std::string local_buf;
        const read_range &range = thread_ranges.at(static_cast<size_t>(tid));
        append_fastq_records_range(local_buf, id_array, read_array,
                                   quality_array, range, use_crlf, fasta_mode,
                                   quality_header_has_id, fasta_line_segments);
        compressed.at(static_cast<size_t>(tid)) =
            gzip_compress_string(local_buf, compression_level);
      } catch (const std::exception &ex) {
        std::scoped_lock const lock(error_mutex);
        if (parallel_error.empty()) {
          parallel_error = ex.what();
        }

      } catch (...) {
        std::scoped_lock const lock(error_mutex);
        if (parallel_error.empty()) {
          parallel_error = "Unknown gzip FASTQ compression failure.";
        }
      }
    });
    if (!parallel_error.empty()) {
      throw std::runtime_error(parallel_error);
    }
    uint64_t total_compressed_bytes = 0;
    for (int i = 0; i < num_thr; i++) {
      total_compressed_bytes +=
          compressed.at(static_cast<std::size_t>(i)).size();
    }
    for (int i = 0; i < num_thr; i++) {
      const std::string &chunk = compressed.at(static_cast<std::size_t>(i));
      output_stream.write(chunk.data(),
                          static_cast<std::streamsize>(chunk.size()));
    }
    if (!output_stream || output_stream.bad()) {
      throw std::runtime_error("Failed to write gzip FASTQ block");
    }
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:fastq-write, write_fastq_block gzip "
              "summary: chunks=" +
              std::to_string(num_thr) + ", total_compressed_bytes=" +
              std::to_string(total_compressed_bytes));
    });
  } else {
    write_plain_fastq_block(
        output_stream,
        plain_fastq_block{
            .id_array = id_array,
            .read_array = read_array,
            .quality_array = quality_array,
            .num_reads = num_reads,
            .num_thr = num_thr,
            .format =
                {
                    .use_crlf = use_crlf,
                    .fasta_mode = fasta_mode,
                    .quality_header_has_id = quality_header_has_id,
                },
            .fasta_line_segments = fasta_line_segments,
        });
  }
}

void write_bgzf_fastq_block(std::ofstream &output_stream,
                            const std::string *id_array,
                            const std::string *read_array,
                            const std::string *quality_array,
                            const uint32_t &num_reads, const int &num_thr,
                            const int &compression_level, const bool use_crlf,
                            const bool fasta_mode,
                            const bool quality_header_has_id,
                            const FastaLineSegments *fasta_line_segments) {
  if (num_reads == 0) {
    return;
  }

  const std::pair<int, int> thread_and_level{num_thr, compression_level};
  const std::vector<read_range> thread_ranges =
      compute_read_ranges(num_reads, num_thr);
  std::vector<std::vector<std::string>> bgzf_blocks(num_thr);
  std::string parallel_error;
  std::mutex error_mutex;
  parallel_for(0, num_thr, num_thr, [&](int64_t tid) -> void {
    try {
      std::string local_buf;
      const read_range &range = thread_ranges.at(static_cast<size_t>(tid));
      append_fastq_records_range(local_buf, id_array, read_array, quality_array,
                                 range, use_crlf, fasta_mode,
                                 quality_header_has_id, fasta_line_segments);
      bgzf_blocks.at(static_cast<size_t>(tid)) =
          bgzf_compress_buffer(local_buf, thread_and_level.second);
    } catch (const std::exception &ex) {
      std::scoped_lock const lock(error_mutex);
      if (parallel_error.empty()) {
        parallel_error = ex.what();
      }

    } catch (...) {
      std::scoped_lock const lock(error_mutex);
      if (parallel_error.empty()) {
        parallel_error = "Unknown BGZF FASTQ compression failure.";
      }
    }
  });
  if (!parallel_error.empty()) {
    throw std::runtime_error(parallel_error);
  }

  for (int i = 0; i < num_thr; i++) {
    uint64_t thread_bytes = 0;
    for (const auto &block : bgzf_blocks.at(static_cast<std::size_t>(i))) {
      thread_bytes += block.size();
      output_stream.write(block.data(),
                          static_cast<std::streamsize>(block.size()));
    }
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return (
          "block_id=io-utils:bgzf-write:thread-" + std::to_string(i) +
          ", write_bgzf_fastq_block thread summary: index=" +
          std::to_string(i) + ", blocks=" +
          std::to_string(bgzf_blocks.at(static_cast<std::size_t>(i)).size()) +
          ", bytes=" + std::to_string(thread_bytes));
    });
  }
  // One EOF marker for the concatenated stream (not per-thread chunk).
  const std::string eof_block = bgzf_eof_block();
  output_stream.write(eof_block.data(),
                      static_cast<std::streamsize>(eof_block.size()));
  if (!output_stream || output_stream.bad()) {
    throw std::runtime_error("Failed to write BGZF FASTQ block");
  }
}

namespace {

auto is_alnum_byte(unsigned char byte) -> int { return std::isalnum(byte); }

auto append_id_token(std::string &column, const std::string &read_id,
                     std::size_t pos, std::size_t end) -> void {
  column.append(std::string_view(read_id).substr(pos, end - pos));
  column.push_back('\0');
}

struct id_token_columns {
  std::vector<std::string> non_alpha;
  std::vector<std::string> alpha;
  std::vector<uint8_t> counts;
};

auto split_ids_into_columns(std::string *id_array, uint32_t num_ids)
    -> id_token_columns {
  id_token_columns columns;
  columns.counts.reserve(num_ids);
  for (uint32_t index = 0; index < num_ids; ++index) {
    const std::string &id = nth(id_array, num_ids, index);
    uint8_t num_pairs = 0;
    std::size_t pos = 0;
    while (pos < id.size()) {
      if (num_pairs >= columns.non_alpha.size()) {
        columns.non_alpha.resize(static_cast<std::size_t>(num_pairs) + 1U);
      }
      if (num_pairs >= columns.alpha.size()) {
        columns.alpha.resize(static_cast<std::size_t>(num_pairs) + 1U);
      }
      std::size_t end = pos;
      while (end < id.size() &&
             (is_alnum_byte(static_cast<unsigned char>(id.at(end))) == 0)) {
        ++end;
      }
      append_id_token(columns.non_alpha.at(num_pairs), id, pos, end);
      pos = end;
      if (pos < id.size()) {
        while (end < id.size() &&
               (is_alnum_byte(static_cast<unsigned char>(id.at(end))) != 0)) {
          ++end;
        }
        append_id_token(columns.alpha.at(num_pairs), id, pos, end);
        pos = end;
      } else {
        columns.alpha.at(num_pairs).push_back('\0');
      }
      if (num_pairs == std::numeric_limits<uint8_t>::max()) {
        throw std::runtime_error(
            "Read ID has too many alternating token pairs (max 255).");
      }
      ++num_pairs;
    }
    columns.counts.push_back(num_pairs);
  }
  return columns;
}

auto token_length(const std::string &column, std::size_t offset)
    -> std::size_t {
  std::size_t length = 0;
  while (offset + length < column.size() &&
         column.at(offset + length) != '\0') {
    ++length;
  }
  return length;
}

auto column_is_numeric(const std::string &column) -> bool {
  constexpr std::size_t kMaxNumericIdDigits = 9;
  std::size_t scan = 0;
  while (scan < column.size()) {
    const std::size_t length = token_length(column, scan);
    if (scan + length >= column.size()) {
      return false;
    }
    if (length > 1 && column.at(scan) == '0') {
      return false;
    }
    if (length > kMaxNumericIdDigits) {
      return false;
    }
    for (std::size_t index = 0; index < length; ++index) {
      if (std::isdigit(static_cast<unsigned char>(column.at(scan + index))) ==
          0) {
        return false;
      }
    }
    scan += length + 1U;
  }
  return true;
}

auto pack_numeric_deltas(const std::string &column) -> std::string {
  constexpr uint32_t kDecimalRadix = 10;
  std::vector<int32_t> deltas;
  uint32_t last_val = 0;
  std::size_t scan = 0;
  while (scan < column.size()) {
    const std::size_t length = token_length(column, scan);
    if (scan + length >= column.size()) {
      break;
    }
    int32_t delta = INT32_MIN;
    if (length > 0) {
      uint32_t value = 0;
      for (std::size_t index = 0; index < length; ++index) {
        value = (value * kDecimalRadix) +
                static_cast<uint32_t>(column.at(scan + index) - '0');
      }
      delta = static_cast<int32_t>(value - last_val);
      last_val = value;
    }
    deltas.push_back(delta);
    scan += length + 1U;
  }

  std::string packed;
  packed.resize(deltas.size() * sizeof(int32_t));
  const std::size_t count = deltas.size();
  for (std::size_t index = 0; index < count; ++index) {
    uint32_t udelta = 0;
    std::memcpy(&udelta, &deltas.at(index), sizeof(int32_t));
    packed.at(index) = static_cast<char>(udelta & kLowByteMask);
    packed.at(count + index) =
        static_cast<char>((udelta >> kBitsPerOctet) & kLowByteMask);
    packed.at((2U * count) + index) =
        static_cast<char>((udelta >> (2U * kBitsPerOctet)) & kLowByteMask);
    packed.at((3U * count) + index) =
        static_cast<char>((udelta >> (3U * kBitsPerOctet)) & kLowByteMask);
  }
  return packed;
}

auto append_u32(std::vector<char> &buffer, uint32_t value) -> void {
  std::array<char, 4> bytes{};
  std::memcpy(bytes.data(), &value, bytes.size());
  buffer.insert(buffer.end(), bytes.begin(), bytes.end());
}

struct text_column {
  std::span<const char> bytes;
  std::size_t cursor = 0;
};

struct delta_column {
  std::span<const unsigned char> raw;
  uint32_t token_count = 0;
  uint32_t next_index = 0;
  uint32_t last_value = 0;
};

struct alpha_source {
  uint8_t format = 0;
  text_column text;
  delta_column deltas;
};

struct labeled_bytes {
  std::string_view bytes;
  std::string_view label;
};

auto take_id_bytes(std::span<const char> bytes, std::size_t &offset,
                   std::size_t count, const std::string &path,
                   const std::string &detail, uint32_t index, const char *error)
    -> std::span<const char> {
  const std::size_t remaining = bytes.size() - offset;
  if (count > remaining) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:id-decompress, decompress_id_block " + detail +
              ": path=" + path + ", expected_bytes=" + std::to_string(count) +
              ", actual_bytes=" + std::to_string(remaining) +
              ", index=" + std::to_string(index));
    });
    throw std::runtime_error(error);
  }
  const auto slice = bytes.subspan(offset, count);
  offset += count;
  return slice;
}

auto read_id_u32(std::span<const char> bytes, std::size_t &offset,
                 const std::string &path) -> uint32_t {
  const auto slice =
      take_id_bytes(bytes, offset, 4, path, "metadata truncation", 0,
                    "Truncated ID block metadata");
  uint32_t value = 0;
  std::memcpy(&value, slice.data(), slice.size());
  return value;
}

auto append_next_token(std::string &read_id, text_column &column,
                       const char *missing_message) -> void {
  while (column.cursor < column.bytes.size() &&
         spring::at(column.bytes, column.cursor) != '\0') {
    read_id.push_back(spring::at(column.bytes, column.cursor));
    ++column.cursor;
  }
  if (column.cursor >= column.bytes.size()) {
    throw std::runtime_error(missing_message);
  }
  ++column.cursor;
}

auto append_next_delta(std::string &read_id, delta_column &column) -> void {
  const uint32_t idx = column.next_index;
  ++column.next_index;
  const std::size_t index = idx;
  const std::size_t stride = column.token_count;
  if (index >= stride || (3U * stride) + index >= column.raw.size()) {
    throw std::runtime_error(
        "Corrupt ID block: alpha delta index out of range");
  }
  const uint8_t byte0 = spring::at(column.raw, index);
  const uint8_t byte1 = spring::at(column.raw, stride + index);
  const uint8_t byte2 = spring::at(column.raw, (2U * stride) + index);
  const uint8_t byte3 = spring::at(column.raw, (3U * stride) + index);
  const uint32_t udelta =
      static_cast<uint32_t>(byte0) |
      (static_cast<uint32_t>(byte1) << kBitsPerOctet) |
      (static_cast<uint32_t>(byte2) << (2U * kBitsPerOctet)) |
      (static_cast<uint32_t>(byte3) << (3U * kBitsPerOctet));
  int32_t delta = 0;
  std::memcpy(&delta, &udelta, sizeof(int32_t));
  if (delta != INT32_MIN) {
    const uint32_t value = column.last_value + static_cast<uint32_t>(delta);
    column.last_value = value;
    read_id.append(std::to_string(value));
  }
}

auto decode_packed_ids(std::span<const char> decoded, std::string *id_array,
                       uint32_t num_ids, std::string_view input_label) -> void {
  std::size_t line_start = 0;
  for (uint32_t index = 0; index < num_ids; ++index) {
    if (line_start > decoded.size()) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("block_id=io-utils:id-decompress, "
                "decompress_id_block_bytes pack-only decode "
                "failure: path=" +
                std::string(input_label) +
                ", expected_bytes=" + std::to_string(num_ids) +
                ", actual_bytes=" + std::to_string(index) +
                ", index=" + std::to_string(index));
      });
      throw std::runtime_error("Failed to decode raw ID block.");
    }
    const std::span<const char> tail = decoded.subspan(line_start);
    const auto newline = std::ranges::find(tail, '\n');
    if (newline == tail.end()) {
      if (index + 1U != num_ids) {
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("block_id=io-utils:id-decompress, "
                  "decompress_id_block_bytes pack-only decode "
                  "failure: path=" +
                  std::string(input_label) +
                  ", expected_bytes=" + std::to_string(num_ids) +
                  ", actual_bytes=" + std::to_string(index) +
                  ", index=" + std::to_string(index));
        });
        throw std::runtime_error("Failed to decode raw ID block.");
      }
      nth(id_array, num_ids, index).assign(tail.begin(), tail.end());
      break;
    }
    nth(id_array, num_ids, index).assign(tail.begin(), newline);
    line_start +=
        static_cast<std::size_t>(std::distance(tail.begin(), newline)) + 1U;
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:id-decompress, "
            "decompress_id_block_bytes pack-only done: input=" +
            std::string(input_label));
  });
}

auto restore_id_block(labeled_bytes input, std::string *id_array,
                      uint32_t num_ids, bool pack_only) -> void {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:id-decompress, decompress_id_block_bytes start: "
            "input=" +
            std::string(input.label) + ", num_ids=" + std::to_string(num_ids) +
            ", pack_only=" + std::string(pack_only ? "true" : "false"));
  });

  std::vector<char> decoded_bytes;
  if (pack_only) {
    decoded_bytes.assign(input.bytes.begin(), input.bytes.end());
  } else {
    decoded_bytes = bsc_decompress_bytes(
        std::vector<char>(input.bytes.begin(), input.bytes.end()));
  }

  if (pack_only) {
    decode_packed_ids(decoded_bytes, id_array, num_ids, input.label);
    return;
  }

  const std::span<const char> bytes(decoded_bytes);
  std::size_t offset = 0;
  const std::string block_path(input.label);
  const uint32_t num_nalpha = read_id_u32(bytes, offset, block_path);
  const uint32_t num_alpha = read_id_u32(bytes, offset, block_path);
  const uint32_t count_sz = read_id_u32(bytes, offset, block_path);
  if (count_sz != num_ids) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=io-utils:id-decompress, decompress_id_block count "
              "mismatch: "
              "path=" +
              block_path + ", expected_bytes=" + std::to_string(num_ids) +
              ", actual_bytes=" + std::to_string(count_sz) + ", index=0");
    });
    throw std::runtime_error("ID block mismatch in count");
  }

  const auto count_bytes =
      take_id_bytes(bytes, offset, count_sz, block_path, "counts truncation", 0,
                    "Truncated ID counts");
  const std::span<const unsigned char> counts(
      unsigned_byte_ptr(count_bytes.data()), count_bytes.size());

  std::vector<text_column> non_alpha(num_nalpha);
  for (uint32_t index = 0; index < num_nalpha; ++index) {
    const uint32_t length = read_id_u32(bytes, offset, block_path);
    non_alpha.at(index).bytes =
        take_id_bytes(bytes, offset, length, block_path, "non-alpha truncation",
                      index, "Truncated ID non-alpha column");
  }

  std::vector<alpha_source> alpha(num_alpha);
  for (uint32_t index = 0; index < num_alpha; ++index) {
    const auto format_bytes =
        take_id_bytes(bytes, offset, 1, block_path, "alpha fmt truncation",
                      index, "Truncated ID alpha column fmt");
    alpha.at(index).format =
        static_cast<uint8_t>(spring::at(format_bytes, std::size_t{0}));
    const uint32_t length = read_id_u32(bytes, offset, block_path);
    const auto payload =
        take_id_bytes(bytes, offset, length, block_path, "alpha truncation",
                      index, "Truncated ID alpha column");
    alpha.at(index).text.bytes = payload;
    alpha.at(index).deltas.raw = std::span<const unsigned char>(
        unsigned_byte_ptr(payload.data()), payload.size());
    alpha.at(index).deltas.token_count =
        static_cast<uint32_t>(payload.size() / 4U);
  }

  for (uint32_t index = 0; index < num_ids; ++index) {
    std::string &id = nth(id_array, num_ids, index);
    id.clear();
    const uint8_t count = spring::at(counts, index);
    if (static_cast<uint32_t>(count) > num_nalpha ||
        static_cast<uint32_t>(count) > num_alpha) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("block_id=io-utils:id-decompress, decompress_id_block column "
                "count OOB: path=" +
                block_path + ", count=" + std::to_string(count) +
                ", num_nalpha=" + std::to_string(num_nalpha) + ", num_alpha=" +
                std::to_string(num_alpha) + ", index=" + std::to_string(index));
      });
      throw std::runtime_error("Corrupt ID block: column count out of range");
    }
    for (uint8_t pair = 0; pair < count; ++pair) {
      append_next_token(id, non_alpha.at(pair),
                        "Corrupt ID block: non-alpha column missing NUL");
      alpha_source &source = alpha.at(pair);
      if (source.format == 0) {
        append_next_token(id, source.text,
                          "Corrupt ID block: alpha column missing NUL");
      } else {
        append_next_delta(id, source.deltas);
      }
    }
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:id-decompress, decompress_id_block done: "
            "decoded_ids=" +
            std::to_string(num_ids));
  });
}

} // namespace

auto compress_id_block_bytes(std::string *id_array, const uint32_t &num_ids,
                             bool pack_only) -> std::vector<char> {
  if (num_ids == 0) {
    return {};
  }

  if (pack_only) {
    std::vector<char> output_bytes;
    std::size_t total_size = 0;
    for (uint32_t index = 0; index < num_ids; ++index) {
      total_size += nth(id_array, num_ids, index).size() + 1U;
    }
    output_bytes.reserve(total_size);
    for (uint32_t index = 0; index < num_ids; ++index) {
      const std::string &id = nth(id_array, num_ids, index);
      output_bytes.insert(output_bytes.end(), id.begin(), id.end());
      output_bytes.push_back('\n');
    }
    return output_bytes;
  }

  id_token_columns columns = split_ids_into_columns(id_array, num_ids);
  const auto num_nalpha = static_cast<uint32_t>(columns.non_alpha.size());
  const auto num_alpha = static_cast<uint32_t>(columns.alpha.size());
  const auto count_sz = static_cast<uint32_t>(columns.counts.size());

  std::vector<std::string> new_alpha_cols;
  std::vector<uint8_t> alpha_fmts;
  new_alpha_cols.reserve(columns.alpha.size());
  alpha_fmts.reserve(columns.alpha.size());
  for (auto &alpha_col : columns.alpha) {
    if (column_is_numeric(alpha_col)) {
      alpha_fmts.push_back(1);
      new_alpha_cols.push_back(pack_numeric_deltas(alpha_col));
    } else {
      alpha_fmts.push_back(0);
      new_alpha_cols.push_back(std::move(alpha_col));
    }
  }

  const std::size_t non_alpha_size =
      std::accumulate(columns.non_alpha.begin(), columns.non_alpha.end(),
                      (3U * sizeof(uint32_t)) + count_sz,
                      [](std::size_t total, const std::string &column) {
                        return total + sizeof(uint32_t) + column.size();
                      });
  const std::size_t est_size = std::accumulate(
      new_alpha_cols.begin(), new_alpha_cols.end(), non_alpha_size,
      [](std::size_t total, const std::string &column) {
        return total + 1U + sizeof(uint32_t) + column.size();
      });

  std::vector<char> buffer;
  buffer.reserve(est_size);
  append_u32(buffer, num_nalpha);
  append_u32(buffer, num_alpha);
  append_u32(buffer, count_sz);
  buffer.insert(buffer.end(), columns.counts.begin(), columns.counts.end());
  for (const auto &column : columns.non_alpha) {
    append_u32(buffer, static_cast<uint32_t>(column.size()));
    buffer.insert(buffer.end(), column.begin(), column.end());
  }
  for (std::size_t index = 0; index < new_alpha_cols.size(); ++index) {
    buffer.push_back(static_cast<char>(alpha_fmts.at(index)));
    append_u32(buffer, static_cast<uint32_t>(new_alpha_cols.at(index).size()));
    const std::string &encoded = new_alpha_cols.at(index);
    buffer.insert(buffer.end(), encoded.begin(), encoded.end());
  }
  return bsc_compress_bytes(buffer);
}

void decompress_id_block_bytes(std::string_view input_bytes,
                               std::string_view input_label,
                               std::string *id_array, const uint32_t &num_ids,
                               bool pack_only) {
  if (num_ids == 0) {
    return;
  }
  restore_id_block(labeled_bytes{.bytes = input_bytes, .label = input_label},
                   id_array, num_ids, pack_only);
}

void quantize_quality(std::string *quality_array, const uint32_t &num_lines,
                      const char *quantization_table) {
  const std::span<const char, kQualityTableSize> table(quantization_table,
                                                       kQualityTableSize);
  for (uint32_t i = 0; i < num_lines; i++) {
    auto &quality = nth(quality_array, num_lines, i);
    std::ranges::transform(quality, quality.begin(), [&](char base) {
      return spring::at(table, static_cast<uint8_t>(base));
    });
  }
}

auto bsc_str_array_compress_bytes(std::string *string_array,
                                  uint32_t num_strings,
                                  uint32_t const *string_lengths)
    -> std::vector<char> {
  ensure_libbsc_ready();

  const std::span<const uint32_t> lengths(string_lengths, num_strings);
  size_t total_input_size = 0;
  for (uint32_t index = 0; index < num_strings; ++index) {
    total_input_size += spring::at(lengths, index);
  }
  const int block_size =
      static_cast<int>((std::min)(total_input_size, kBscArchiveBlockSize));
  const int num_blocks =
      block_size > 0 ? static_cast<int>((total_input_size +
                                         static_cast<size_t>(block_size) - 1) /
                                        static_cast<size_t>(block_size))
                     : 0;

  std::vector<char> output_bytes;
  append_binary(output_bytes, num_blocks);
  if (block_size == 0) {
    return output_bytes;
  }

  // Blocks are independent, so locate where each one starts in the string
  // array and let workers gather + compress them concurrently.
  struct block_start {
    uint32_t string_index = 0;
    uint32_t string_offset = 0;
    int data_size = 0;
  };
  std::vector<block_start> starts(static_cast<size_t>(num_blocks));
  {
    uint32_t string_index = 0;
    uint32_t string_offset = 0;
    size_t remaining_total = total_input_size;
    for (block_start &start : starts) {
      start.string_index = string_index;
      start.string_offset = string_offset;
      start.data_size = static_cast<int>(
          (std::min)(remaining_total, static_cast<size_t>(block_size)));
      remaining_total -= static_cast<size_t>(start.data_size);
      auto to_skip = static_cast<size_t>(start.data_size);
      while (to_skip > 0) {
        const uint32_t available =
            spring::at(lengths, string_index) - string_offset;
        if (available == 0) {
          ++string_index;
          string_offset = 0;
          continue;
        }
        const auto step = static_cast<uint32_t>(
            (std::min)(static_cast<size_t>(available), to_skip));
        string_offset += step;
        to_skip -= step;
      }
    }
  }

  std::vector<std::vector<char>> block_outputs(starts.size());
  parallel_for(
      0, static_cast<int64_t>(starts.size()),
      bsc_block_worker_count(starts.size()),
      [&](int64_t block_index) {
        const auto slot = static_cast<size_t>(block_index);
        const block_start &start = starts.at(slot);
        std::vector<unsigned char> read_buffer(
            static_cast<size_t>(start.data_size));
        uint32_t pos_in_str_array = start.string_index;
        uint32_t pos_in_current_str = start.string_offset;
        int data_size = 0;
        while (data_size < start.data_size && pos_in_str_array < num_strings) {
          const uint32_t current_length = spring::at(lengths, pos_in_str_array);
          if (pos_in_current_str == current_length) {
            ++pos_in_str_array;
            pos_in_current_str = 0;
            continue;
          }
          const uint32_t remaining_in_string =
              current_length - pos_in_current_str;
          const int remaining_in_block = start.data_size - data_size;
          const uint32_t copy_size =
              (std::min)(remaining_in_string,
                         static_cast<uint32_t>(remaining_in_block));
          const std::string &current_string =
              nth(string_array, num_strings, pos_in_str_array);
          std::memcpy(&read_buffer.at(static_cast<size_t>(data_size)),
                      &current_string.at(pos_in_current_str), copy_size);
          pos_in_current_str += copy_size;
          data_size += static_cast<int>(copy_size);
        }

        std::vector<unsigned char> work_buffer(static_cast<size_t>(data_size) +
                                               LIBBSC_HEADER_SIZE);
        std::memcpy(work_buffer.data(), read_buffer.data(),
                    static_cast<size_t>(data_size));
        constexpr int kLzpHashSize = 16;
        constexpr int kLzpMinLen = 128;
        int compressed_size =
            bsc_compress(work_buffer.data(), work_buffer.data(), data_size,
                         kLzpHashSize, kLzpMinLen);
        if (compressed_size == LIBBSC_NOT_COMPRESSIBLE) {
          std::memcpy(work_buffer.data(), read_buffer.data(),
                      static_cast<size_t>(data_size));
          compressed_size =
              bsc_store(work_buffer.data(), work_buffer.data(), data_size);
        }
        if (compressed_size < LIBBSC_NO_ERROR) {
          throw std::runtime_error(
              "Failed to compress BSC string array block.");
        }

        std::vector<char> &block_output = block_outputs.at(slot);
        append_binary(block_output,
                      bsc_str_array_block_header{
                          .record_size = 1,
                          .sorting_contexts = LIBBSC_CONTEXTS_FOLLOWING,
                      });
        const size_t old_size = block_output.size();
        block_output.resize(old_size + static_cast<size_t>(compressed_size));
        std::memcpy(&block_output.at(old_size), work_buffer.data(),
                    static_cast<size_t>(compressed_size));
      },
      1);

  for (const std::vector<char> &block_output : block_outputs) {
    output_bytes.insert(output_bytes.end(), block_output.begin(),
                        block_output.end());
  }
  return output_bytes;
}

auto bsc_compress_bytes(const std::vector<char> &input_bytes)
    -> std::vector<char> {
  if (input_bytes.empty()) {
    return {};
  }

  ensure_libbsc_ready();

  if (input_bytes.size() >
      static_cast<size_t>(std::numeric_limits<int>::max()) *
          compression_params::ReadMetadata::kFileLenThrSize) {
    throw std::runtime_error("Input too large for in-memory BSC compression.");
  }

  const size_t nblocks =
      (input_bytes.size() + kBscArchiveBlockSize - 1) / kBscArchiveBlockSize;
  if (nblocks > static_cast<size_t>(std::numeric_limits<int>::max())) {
    throw std::runtime_error("Too many blocks for in-memory BSC archive.");
  }

  std::vector<char> output_bytes;
  output_bytes.reserve(sizeof(int) + input_bytes.size());
  append_binary(output_bytes, static_cast<int>(nblocks));

  // Each block is compressed independently; assembling them in order keeps the
  // output identical to a serial run.
  std::vector<std::vector<char>> block_outputs(nblocks);
  parallel_for(
      0, static_cast<int64_t>(nblocks), bsc_block_worker_count(nblocks),
      [&](int64_t block_index) {
        const auto slot = static_cast<size_t>(block_index);
        const size_t block_offset = slot * kBscArchiveBlockSize;
        const int data_size = static_cast<int>((
            std::min)(kBscArchiveBlockSize, input_bytes.size() - block_offset));
        const unsigned char *block_input = unsigned_byte_ptr(
            std::span<const char>(input_bytes).subspan(block_offset).data());
        std::vector<unsigned char> compressed(static_cast<size_t>(data_size) +
                                              LIBBSC_HEADER_SIZE);
        int block_size =
            bsc_compress(block_input, compressed.data(), data_size, 0, 0);
        if (block_size == LIBBSC_NOT_COMPRESSIBLE) {
          block_size = bsc_store(block_input, compressed.data(), data_size);
        }
        if (block_size < LIBBSC_NO_ERROR) {
          throw std::runtime_error(
              "libbsc compression failed for in-memory data.");
        }

        std::vector<char> &block_output = block_outputs.at(slot);
        block_output.reserve(sizeof(bsc_archive_block_header) +
                             static_cast<size_t>(block_size));
        append_binary(
            block_output,
            bsc_archive_block_header{
                .block_offset = static_cast<std::int64_t>(block_offset),
                .record_size = static_cast<signed char>(1),
                .sorting_contexts =
                    static_cast<signed char>(LIBBSC_CONTEXTS_FOLLOWING),
            });
        const size_t old_size = block_output.size();
        block_output.resize(old_size + static_cast<size_t>(block_size));
        std::memcpy(spring::offset_data(block_output, old_size),
                    compressed.data(), static_cast<size_t>(block_size));
      },
      1);

  for (const std::vector<char> &block_output : block_outputs) {
    output_bytes.insert(output_bytes.end(), block_output.begin(),
                        block_output.end());
  }
  return output_bytes;
}

auto bsc_decompress_bytes(const std::vector<char> &input_bytes,
                          std::size_t max_output_bytes) -> std::vector<char> {
  if (input_bytes.empty()) {
    return {};
  }

  ensure_libbsc_ready();

  if (input_bytes.size() < sizeof(int)) {
    throw std::runtime_error("Compressed BSC byte stream is too small.");
  }

  size_t cursor = 0;
  int nblocks = 0;
  std::memcpy(&nblocks, input_bytes.data(), sizeof(int));
  cursor += sizeof(int);
  if (nblocks < 0) {
    throw std::runtime_error(
        "Compressed BSC byte stream has invalid block count.");
  }

  // Block layout is validated up front so the blocks themselves can be
  // decompressed independently (and concurrently) afterwards.
  struct block_descriptor {
    bsc_archive_block_header header;
    size_t payload_offset;
    int block_size;
    int data_size;
  };
  std::vector<block_descriptor> blocks;
  size_t logical_size = 0;
  bool blocks_disjoint = true;
  while (cursor < input_bytes.size()) {
    if (cursor + sizeof(bsc_archive_block_header) > input_bytes.size()) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: truncated block header.");
    }

    bsc_archive_block_header header{};
    std::memcpy(&header,
                std::span<const char>(input_bytes).subspan(cursor).data(),
                sizeof(bsc_archive_block_header));
    cursor += sizeof(bsc_archive_block_header);

    if (header.record_size < 1) {
      throw std::runtime_error("Corrupt BSC byte stream: invalid record size.");
    }
    if (header.sorting_contexts != LIBBSC_CONTEXTS_FOLLOWING &&
        header.sorting_contexts != LIBBSC_CONTEXTS_PRECEDING) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: invalid sorting context.");
    }
    if (header.block_offset < 0) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: negative block offset.");
    }
    if (cursor + LIBBSC_HEADER_SIZE > input_bytes.size()) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: truncated libbsc block header.");
    }

    int block_size = 0;
    int data_size = 0;
    if (bsc_block_info(
            unsigned_byte_ptr(
                std::span<const char>(input_bytes).subspan(cursor).data()),
            LIBBSC_HEADER_SIZE, &block_size, &data_size) != LIBBSC_NO_ERROR) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: invalid libbsc block metadata.");
    }
    if (block_size < LIBBSC_HEADER_SIZE || data_size < 0) {
      throw std::runtime_error("Corrupt BSC byte stream: invalid block sizes.");
    }
    if (cursor + static_cast<size_t>(block_size) > input_bytes.size()) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: truncated compressed block.");
    }

    const auto output_offset = static_cast<size_t>(header.block_offset);
    // Compressor emits contiguous offsets; rejecting gaps also blocks corrupt
    // streams from requesting multi-terabyte sparse allocations.
    if (output_offset > logical_size) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: non-contiguous block offset.");
    }
    const auto block_bytes_size = static_cast<size_t>(data_size);
    if (output_offset + block_bytes_size < output_offset) {
      throw std::runtime_error(
          "Corrupt BSC byte stream: block offset/size overflow.");
    }
    if (output_offset < logical_size) {
      blocks_disjoint = false;
    }
    logical_size = (std::max)(logical_size, output_offset + block_bytes_size);
    blocks.push_back(block_descriptor{
        .header = header,
        .payload_offset = cursor,
        .block_size = block_size,
        .data_size = data_size,
    });
    cursor += static_cast<size_t>(block_size);
  }

  if (blocks.size() != static_cast<size_t>(nblocks)) {
    throw std::runtime_error(
        "Corrupt BSC byte stream: block count does not match archive header.");
  }

  if (logical_size > max_output_bytes) {
    throw std::runtime_error("BSC decoded data exceeds the allowed size.");
  }
  std::vector<char> output_bytes(logical_size);
  const auto decode_block = [&](const block_descriptor &block) {
    std::vector<unsigned char> block_bytes(
        static_cast<size_t>((std::max)(block.block_size, block.data_size)));
    std::memcpy(
        block_bytes.data(),
        std::span<const char>(input_bytes).subspan(block.payload_offset).data(),
        static_cast<size_t>(block.block_size));

    const int decompress_result =
        bsc_decompress(block_bytes.data(), block.block_size, block_bytes.data(),
                       block.data_size);
    if (decompress_result < LIBBSC_NO_ERROR) {
      throw std::runtime_error(
          "libbsc decompression failed for in-memory data.");
    }

    if (block.header.sorting_contexts == LIBBSC_CONTEXTS_PRECEDING) {
      const int reverse_result =
          bsc_reverse_block(block_bytes.data(), block.data_size);
      if (reverse_result != LIBBSC_NO_ERROR) {
        throw std::runtime_error(
            "libbsc reverse-block failed for in-memory data.");
      }
    }

    if (block.header.record_size > 1) {
      const int reorder_result = bsc_reorder_reverse(
          block_bytes.data(), block.data_size, block.header.record_size);
      if (reorder_result != LIBBSC_NO_ERROR) {
        throw std::runtime_error(
            "libbsc reorder-reverse failed for in-memory data.");
      }
    }

    std::memcpy(std::span<char>(output_bytes)
                    .subspan(static_cast<size_t>(block.header.block_offset))
                    .data(),
                block_bytes.data(), static_cast<size_t>(block.data_size));
  };

  // Overlapping blocks must apply in stream order, so only disjoint layouts
  // (everything the compressor writes) run concurrently.
  if (blocks_disjoint && blocks.size() > 1) {
    parallel_for(
        0, static_cast<int64_t>(blocks.size()),
        bsc_block_worker_count(blocks.size()),
        [&](int64_t block_index) {
          decode_block(blocks.at(static_cast<size_t>(block_index)));
        },
        1);
  } else {
    for (const block_descriptor &block : blocks) {
      decode_block(block);
    }
  }

  return output_bytes;
}

void safe_bsc_str_array_decompress_bytes(std::string_view input_bytes,
                                         std::string_view input_label,
                                         std::string *string_array,
                                         uint32_t num_strings,
                                         uint32_t *string_lengths) {
  const auto labeled_input =
      std::pair<std::string_view, std::string_view>{input_bytes, input_label};
  input_bytes = labeled_input.first;
  input_label = labeled_input.second;
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:bsc-array, safe_bsc_str_array_decompress_bytes "
            "start: input=" +
            std::string(input_label) +
            ", num_strings=" + std::to_string(num_strings));
  });

  ensure_libbsc_ready();

  size_t cursor = 0;
  const int nblocks =
      read_binary_or_throw<int>(input_bytes, cursor, "string-array block count",
                                std::string(input_label));
  if (nblocks < 0) {
    throw std::runtime_error("Corrupt BSC byte stream for " +
                             std::string(input_label) +
                             ": invalid block count.");
  }

  uint32_t pos_in_str_array = 0;
  uint32_t pos_in_current_str = 0;
  for (uint32_t string_index = 0; string_index < num_strings; ++string_index) {
    if (nth(string_lengths, num_strings, string_index) == 0) {
      nth(string_array, num_strings, string_index).clear();
    }
  }
  if (num_strings > 0) {
    nth(string_array, num_strings, 0)
        .resize(nth(string_lengths, num_strings, 0));
  }

  std::vector<unsigned char> buffer;
  int parsed_blocks = 0;
  while (cursor < input_bytes.size()) {
    auto const record_size = read_binary_or_throw<signed char>(
        input_bytes, cursor, "record size", std::string(input_label));
    if (record_size < 1) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": invalid record size.");
    }

    auto const sorting_contexts = read_binary_or_throw<signed char>(
        input_bytes, cursor, "sorting contexts", std::string(input_label));
    if (sorting_contexts != LIBBSC_CONTEXTS_FOLLOWING &&
        sorting_contexts != LIBBSC_CONTEXTS_PRECEDING) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": invalid sorting context.");
    }

    if (cursor + LIBBSC_HEADER_SIZE > input_bytes.size()) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": truncated libbsc block header.");
    }

    int block_size = 0;
    int data_size = 0;
    if (bsc_block_info(
            unsigned_byte_ptr(
                std::span<const char>(input_bytes).subspan(cursor).data()),
            LIBBSC_HEADER_SIZE, &block_size, &data_size) != LIBBSC_NO_ERROR) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": invalid libbsc block metadata.");
    }
    if (block_size < LIBBSC_HEADER_SIZE || data_size < 0) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": invalid block sizes.");
    }
    if (cursor + static_cast<size_t>(block_size) > input_bytes.size()) {
      throw std::runtime_error("Corrupt BSC byte stream for " +
                               std::string(input_label) +
                               ": truncated compressed block.");
    }

    buffer.resize(static_cast<size_t>((std::max)(block_size, data_size)));
    std::memcpy(buffer.data(),
                std::span<const char>(input_bytes).subspan(cursor).data(),
                static_cast<size_t>(block_size));
    cursor += static_cast<size_t>(block_size);

    const int decompress_result =
        bsc_decompress(buffer.data(), block_size, buffer.data(), data_size);
    if (decompress_result < LIBBSC_NO_ERROR) {
      throw std::runtime_error("libbsc string-array decompression failed for " +
                               std::string(input_label) + ".");
    }

    if (sorting_contexts == LIBBSC_CONTEXTS_PRECEDING) {
      const int reverse_result = bsc_reverse_block(buffer.data(), data_size);
      if (reverse_result != LIBBSC_NO_ERROR) {
        throw std::runtime_error(
            "libbsc reverse-block failed for string-array data: " +
            std::string(input_label));
      }
    }

    if (record_size > 1) {
      const int reorder_result =
          bsc_reorder_reverse(buffer.data(), data_size, record_size);
      if (reorder_result != LIBBSC_NO_ERROR) {
        throw std::runtime_error(
            "libbsc reorder-reverse failed for string-array data: " +
            std::string(input_label));
      }
    }

    write_string_array_bytes_or_throw(buffer.data(), data_size, string_array,
                                      num_strings, string_lengths,
                                      pos_in_str_array, pos_in_current_str);
    parsed_blocks++;
  }

  if (parsed_blocks != nblocks) {
    throw std::runtime_error("Corrupt BSC byte stream for " +
                             std::string(input_label) +
                             ": block count does not match archive header.");
  }

  // Zero-length strings emit no payload bytes.
  // write_string_array_bytes_or_throw only advances past a finished string when
  // more bytes arrive, so trailing empties (and all-empty payloads) never
  // become current — walk them here.
  while (pos_in_str_array < num_strings &&
         pos_in_current_str ==
             nth(string_lengths, num_strings, pos_in_str_array)) {
    ++pos_in_str_array;
    pos_in_current_str = 0;
  }
  if (num_strings > 0 && pos_in_str_array != num_strings) {
    throw std::runtime_error("Corrupt BSC byte stream for " +
                             std::string(input_label) +
                             ": decoded string payload length mismatch.");
  }

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("block_id=io-utils:bsc-array, safe_bsc_str_array_decompress_bytes "
            "done: input=" +
            std::string(input_label));
  });
}

auto bsc_str_array_decompress_flat_bytes(std::string_view input_bytes,
                                         std::string_view input_label,
                                         uint32_t max_output_bytes)
    -> std::string {
  ensure_libbsc_ready();
  std::size_t cursor = 0;
  const std::string label(input_label);
  const int block_count =
      read_binary_or_throw<int>(input_bytes, cursor, "block count", label);
  if (block_count < 0) {
    throw std::runtime_error("Invalid BSC string-array block count: " + label);
  }
  std::uint64_t total = 0;
  std::size_t parsed = 0;
  while (cursor < input_bytes.size()) {
    const auto record_size = read_binary_or_throw<signed char>(
        input_bytes, cursor, "record size", label);
    const auto context = read_binary_or_throw<signed char>(
        input_bytes, cursor, "sorting context", label);
    if (record_size < 1 ||
        (context != LIBBSC_CONTEXTS_FOLLOWING &&
         context != LIBBSC_CONTEXTS_PRECEDING) ||
        input_bytes.size() - cursor < LIBBSC_HEADER_SIZE) {
      throw std::runtime_error("Invalid BSC string-array block header: " +
                               label);
    }
    int block_size = 0;
    int data_size = 0;
    if (bsc_block_info(
            unsigned_byte_ptr(std::span(input_bytes).subspan(cursor).data()),
            LIBBSC_HEADER_SIZE, &block_size, &data_size) != LIBBSC_NO_ERROR ||
        block_size < LIBBSC_HEADER_SIZE || data_size < 0 ||
        static_cast<std::size_t>(block_size) > input_bytes.size() - cursor) {
      throw std::runtime_error("Invalid BSC string-array block sizes: " +
                               label);
    }
    total += static_cast<std::uint64_t>(data_size);
    if (total > max_output_bytes) {
      throw std::runtime_error(
          "BSC string-array data exceeds the allowed size.");
    }
    cursor += static_cast<std::size_t>(block_size);
    ++parsed;
  }
  if (std::cmp_not_equal(parsed, block_count)) {
    throw std::runtime_error("BSC string-array block count differs: " + label);
  }
  auto length = static_cast<uint32_t>(total);
  std::string decoded;
  safe_bsc_str_array_decompress_bytes(input_bytes, input_label, &decoded, 1,
                                      &length);
  return decoded;
}

namespace {

void fill_illumina_binning_table(std::span<char, kQualityTableSize> table) {
  for (int quality = 0; std::cmp_less(quality, kQualityTableSize); ++quality) {
    int mapped = quality;
    if (quality > kPhredAsciiOffset + 1) {
      mapped = kPhredAsciiOffset + kIlluminaHighestQualityBin;
      for (const auto &[upper_bound, representative] : kIlluminaQualityBins) {
        if (quality <= kPhredAsciiOffset + upper_bound) {
          mapped = kPhredAsciiOffset + representative;
          break;
        }
      }
    }
    spring::at(table, static_cast<std::size_t>(quality)) =
        static_cast<char>(mapped);
  }
}

struct binary_bin_levels {
  unsigned int threshold = 0;
  unsigned int high = 0;
  unsigned int low = 0;
};

void fill_binary_binning_table(std::span<char, kQualityTableSize> table,
                               const binary_bin_levels levels) {
  unsigned int split =
      static_cast<unsigned int>(kPhredAsciiOffset) + levels.threshold;
  split = std::min<unsigned int>(split,
                                 static_cast<unsigned int>(kQualityTableSize));
  for (unsigned int index = 0; index < split; ++index) {
    spring::at(table, index) =
        static_cast<char>(kPhredAsciiOffset + levels.low);
  }
  for (unsigned int index = split;
       index < static_cast<unsigned int>(kQualityTableSize); ++index) {
    spring::at(table, index) =
        static_cast<char>(kPhredAsciiOffset + levels.high);
  }
}

} // namespace

void generate_illumina_binning_table(char *illumina_binning_table) {
  // Table is 256 entries so quantize_quality can index any uint8_t safely.
  fill_illumina_binning_table(std::span<char, kQualityTableSize>(
      illumina_binning_table, kQualityTableSize));
}

void generate_binary_binning_table(char *binary_binning_table,
                                   const unsigned int thr,
                                   const unsigned int high,
                                   const unsigned int low) {
  fill_binary_binning_table(
      std::span<char, kQualityTableSize>(binary_binning_table,
                                         kQualityTableSize),
      binary_bin_levels{.threshold = thr, .high = high, .low = low});
}

namespace {

auto consume_gzip_extra(std::istream &fin, uint32_t member_count, bool &is_bgzf,
                        uint16_t &bgzf_block_size, uint16_t &current_bsiz)
    -> bool {
  uint16_t extra_length = 0;
  if (!fin.read(byte_ptr(&extra_length), 2)) {
    return false;
  }
  const std::streampos extra_start = fin.tellg();
  if (extra_start < 0) {
    return false;
  }
  while (fin && (fin.tellg() - extra_start) <
                    static_cast<std::streamoff>(extra_length)) {
    char subfield_id1 = 0;
    char subfield_id2 = 0;
    uint16_t subfield_length = 0;
    if (!fin.read(&subfield_id1, 1) || !fin.read(&subfield_id2, 1) ||
        !fin.read(byte_ptr(&subfield_length), 2)) {
      return false;
    }
    if (subfield_id1 == 'B' && subfield_id2 == 'C' && subfield_length == 2) {
      if (!fin.read(byte_ptr(&current_bsiz), 2)) {
        return false;
      }
      if (member_count == 1) {
        bgzf_block_size = static_cast<uint16_t>(
            current_bsiz + static_cast<uint16_t>(is_bgzf = true));
      }
    } else {
      fin.seekg(subfield_length, std::ios::cur);
      if (!fin) {
        return false;
      }
    }
  }
  return static_cast<bool>(fin);
}

auto read_gzip_name(std::istream &fin, uint32_t member_count, std::string &name)
    -> bool {
  char byte = 0;
  while (fin.read(&byte, 1) && byte != '\0') {
    if (member_count == 1) {
      name += byte;
    }
  }
  return static_cast<bool>(fin);
}

auto skip_gzip_cstring(std::istream &fin) -> bool {
  char byte = 0;
  while (fin.read(&byte, 1)) {
    if (byte == '\0') {
      break;
    }
  }
  return static_cast<bool>(fin);
}

struct gzip_member_fields {
  bool *is_gzipped = nullptr;
  uint8_t *flg = nullptr;
  uint32_t *mtime = nullptr;
  uint8_t *xfl = nullptr;
  uint8_t *os = nullptr;
  std::string *name = nullptr;
  bool *is_bgzf = nullptr;
  uint16_t *bgzf_block_size = nullptr;
  uint64_t *uncompressed_size = nullptr;
  uint64_t *compressed_size = nullptr;
  uint32_t *member_count = nullptr;
};

auto read_gzip_members(const std::string &path,
                       const gzip_member_fields &fields) -> void {
  bool &is_gzipped = *fields.is_gzipped;
  uint8_t &flg = *fields.flg;
  uint32_t &mtime = *fields.mtime;
  uint8_t &xfl = *fields.xfl;
  uint8_t &os = *fields.os;
  std::string &name = *fields.name;
  bool &is_bgzf = *fields.is_bgzf;
  uint16_t &bgzf_block_size = *fields.bgzf_block_size;
  uint64_t &uncompressed_size = *fields.uncompressed_size;
  uint64_t &compressed_size = *fields.compressed_size;
  uint32_t &member_count = *fields.member_count;
  is_gzipped = false;
  is_bgzf = false;
  flg = 0;
  mtime = 0;
  xfl = 0;
  os = 0;
  name.clear();
  bgzf_block_size = 0;
  uncompressed_size = 0;
  compressed_size = 0;
  member_count = 0;

  std::ifstream fin(path, std::ios::binary);
  if (!fin) {
    return;
  }

  fin.seekg(0, std::ios::end);
  compressed_size = fin.tellg();
  fin.seekg(0, std::ios::beg);

  // The member scan tallies output bytes; a malformed member falls back to a
  // full gzread probe so corrupt inputs still fail the way they used to.
  bool scan_exact = true;
  uint64_t scanned_bytes = 0;
  while (true) {
    const std::streampos member_start = fin.tellg();
    if (member_start < 0) {
      break;
    }

    std::array<unsigned char, kGzipHeaderBytes> header{};
    if (!fin.read(byte_ptr(header.data()),
                  static_cast<std::streamsize>(header.size()))) {
      break;
    }
    if (header.at(0) != kGzipMagic1 || header.at(1) != kGzipMagic2) {
      if (member_count == 0) {
        return;
      }
      break;
    }
    is_gzipped = true;
    member_count++;
    const uint8_t current_flg = header.at(3);
    uint16_t current_bsiz = 0;

    // Gzip header: ID1 ID2 CM FLG MTIME(4 LE) XFL OS — publish first member.
    if (member_count == 1) {
      flg = current_flg;
      mtime = static_cast<uint32_t>(header.at(kGzipMtimeOffset)) |
              (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 1))
               << kBitsPerOctet) |
              (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 2))
               << (2U * kBitsPerOctet)) |
              (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 3))
               << (3U * kBitsPerOctet));
      xfl = header.at(kGzipExtraFlagsOffset);
      os = header.at(kGzipOsOffset);
    }

    if ((static_cast<unsigned>(current_flg) & kGzipExtraFlag) != 0U &&
        !consume_gzip_extra(fin, member_count, is_bgzf, bgzf_block_size,
                            current_bsiz)) {
      scan_exact = false;
      break;
    }
    if ((static_cast<unsigned>(current_flg) & kGzipNameFlag) != 0U &&
        !read_gzip_name(fin, member_count, name)) {
      scan_exact = false;
      break;
    }
    if ((static_cast<unsigned>(current_flg) & kGzipCommentFlag) != 0U &&
        !skip_gzip_cstring(fin)) {
      scan_exact = false;
      break;
    }
    if ((static_cast<unsigned>(current_flg) & kGzipHeaderCrcFlag) != 0U) {
      fin.seekg(2, std::ios::cur);
      if (!fin) {
        scan_exact = false;
        break;
      }
    }

    if (!skip_gzip_member_body(fin,
                               gzip_member_body_info{
                                   .member_start = member_start,
                                   .bgzf_bsiz = current_bsiz,
                               },
                               scanned_bytes)) {
      scan_exact = false;
      break;
    }
  }

  if (is_gzipped) {
    uncompressed_size =
        scan_exact ? scanned_bytes : count_gzip_uncompressed_bytes(path);
  }
}

// The scan is repeated for every gzip input (size estimate, then archive
// metadata), so remember the result per unchanged file.
struct gzip_scan_result {
  bool is_gzipped = false;
  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  bool is_bgzf = false;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;
};

struct gzip_scan_cache_entry {
  uintmax_t file_size = 0;
  std::filesystem::file_time_type modified;
  gzip_scan_result result;
};

void publish_gzip_scan(const gzip_scan_result &scan,
                       const gzip_member_fields &fields) {
  *fields.is_gzipped = scan.is_gzipped;
  *fields.flg = scan.flg;
  *fields.mtime = scan.mtime;
  *fields.xfl = scan.xfl;
  *fields.os = scan.os;
  *fields.name = scan.name;
  *fields.is_bgzf = scan.is_bgzf;
  *fields.bgzf_block_size = scan.bgzf_block_size;
  *fields.uncompressed_size = scan.uncompressed_size;
  *fields.compressed_size = scan.compressed_size;
  *fields.member_count = scan.member_count;
}

void scan_gzip_members_cached(const std::string &path,
                              const gzip_member_fields &fields) {
  static std::mutex cache_mutex;
  static std::map<std::string, gzip_scan_cache_entry> cache;

  std::error_code size_ec;
  std::error_code time_ec;
  const uintmax_t file_size = std::filesystem::file_size(path, size_ec);
  const auto modified = std::filesystem::last_write_time(path, time_ec);
  const bool cacheable = !size_ec && !time_ec;
  if (cacheable) {
    const std::scoped_lock lock(cache_mutex);
    const auto found = cache.find(path);
    if (found != cache.end() && found->second.file_size == file_size &&
        found->second.modified == modified) {
      publish_gzip_scan(found->second.result, fields);
      return;
    }
  }

  gzip_scan_result scan;
  read_gzip_members(path, gzip_member_fields{
                              .is_gzipped = &scan.is_gzipped,
                              .flg = &scan.flg,
                              .mtime = &scan.mtime,
                              .xfl = &scan.xfl,
                              .os = &scan.os,
                              .name = &scan.name,
                              .is_bgzf = &scan.is_bgzf,
                              .bgzf_block_size = &scan.bgzf_block_size,
                              .uncompressed_size = &scan.uncompressed_size,
                              .compressed_size = &scan.compressed_size,
                              .member_count = &scan.member_count,
                          });
  publish_gzip_scan(scan, fields);
  if (cacheable) {
    const std::scoped_lock lock(cache_mutex);
    cache[path] = gzip_scan_cache_entry{
        .file_size = file_size,
        .modified = modified,
        .result = scan,
    };
  }
}

} // namespace

void extract_gzip_detailed_info(const std::string &path, bool &is_gzipped,
                                uint8_t &flg, uint32_t &mtime, uint8_t &xfl,
                                uint8_t &gzip_os, std::string &name,
                                bool &is_bgzf, uint16_t &bgzf_block_size,
                                uint64_t &uncompressed_size,
                                uint64_t &compressed_size,
                                uint32_t &member_count) {
  scan_gzip_members_cached(path, gzip_member_fields{
                                     .is_gzipped = &is_gzipped,
                                     .flg = &flg,
                                     .mtime = &mtime,
                                     .xfl = &xfl,
                                     .os = &gzip_os,
                                     .name = &name,
                                     .is_bgzf = &is_bgzf,
                                     .bgzf_block_size = &bgzf_block_size,
                                     .uncompressed_size = &uncompressed_size,
                                     .compressed_size = &compressed_size,
                                     .member_count = &member_count,
                                 });
}

} // namespace spring
