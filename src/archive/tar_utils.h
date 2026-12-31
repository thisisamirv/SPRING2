// Purpose-built ustar / pax-restricted tar reader and writer for SPRING2
// .sp archives. Regular files and directories only; no compression filters.

#ifndef SPRING_TAR_UTILS_H_
#define SPRING_TAR_UTILS_H_

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace spring::tar {

enum class EntryType : std::uint8_t { Regular, Directory, Other };

inline constexpr std::uint32_t kDefaultEntryMode = 256U + 128U + 32U + 4U;

struct Entry {
  std::string path;
  EntryType type = EntryType::Other;
  uint64_t size = 0;
  uint32_t mode = kDefaultEntryMode;
  // Offset of the payload from the beginning of this tar stream.
  uint64_t payload_offset = 0;
};

// Byte source for streaming nested-tar payloads without buffering the outer
// entry. read() returns bytes copied (0 = EOF).
using ByteSource =
    std::function<std::size_t(char *dst, std::size_t byte_count)>;
// Discard exactly byte_count bytes or throw on EOF.
using ByteSkip = std::function<void(uint64_t byte_count)>;

// Construction tags avoid overload ambiguity between memory buffers and paths
// (both can bind from std::string).
class FromMemory {
public:
  explicit FromMemory(std::string_view value) : bytes_(value) {}
  [[nodiscard]] auto bytes() const noexcept -> std::string_view {
    return bytes_;
  }

private:
  std::string_view bytes_;
};
class FromFile {
public:
  explicit FromFile(std::string value) : path_(std::move(value)) {}
  [[nodiscard]] auto path() const noexcept -> const std::string & {
    return path_;
  }

private:
  std::string path_;
};

class Writer {
public:
  explicit Writer(std::string *memory_out);
  explicit Writer(const FromFile &disk_path);
  Writer(const Writer &) = delete;
  auto operator=(const Writer &) -> Writer & = delete;
  Writer(Writer &&) = delete;
  auto operator=(Writer &&) -> Writer & = delete;
  ~Writer();

  // Return the payload offset relative to the beginning of this tar stream.
  auto add_file_bytes(std::string_view archive_path, std::string_view contents)
      -> uint64_t;
  auto add_file_path(std::string_view archive_path,
                     const std::string &disk_path) -> uint64_t;
  auto add_file_source(std::string_view archive_path, uint64_t size,
                       const ByteSource &source) -> uint64_t;
  void finish();

private:
  void write_raw(const void *data, size_t byte_count);
  void write_padding(uint64_t payload_size);
  auto write_file_entry(std::string_view archive_path, uint64_t size,
                        const std::function<void()> &write_payload) -> uint64_t;

  std::string *memory_out_ = nullptr;
  std::string disk_path_;
  std::fstream file_;
  uint64_t position_ = 0;
  bool finished_ = false;
};

class Reader {
public:
  explicit Reader(const FromMemory &memory);
  explicit Reader(const FromFile &disk_path);
  explicit Reader(ByteSource source, ByteSkip skip = {});
  Reader(const Reader &) = delete;
  auto operator=(const Reader &) -> Reader & = delete;
  Reader(Reader &&) = delete;
  auto operator=(Reader &&) -> Reader & = delete;
  ~Reader();

  // Returns false at end of archive.
  auto next(Entry &entry) -> bool;
  // Read remaining payload of the current entry (regular files only).
  auto read_payload() -> std::string;
  // Read up to `n` payload bytes (0 = payload exhausted). Padding is consumed
  // automatically when the payload is fully drained.
  auto read_payload_chunk(char *dst, size_t byte_count) -> size_t;
  // Consume tar block padding after payload has been fully drained via
  // read_payload_chunk. No-op if already finished.
  void finish_payload();
  // Discard remaining payload + tar block padding.
  void skip_payload();
  // Discard exactly byte_count payload bytes, consuming padding if exhausted.
  void skip_payload_chunk(uint64_t byte_count);

private:
  auto read_raw(char *dst, size_t byte_count) -> size_t;
  void skip_raw(uint64_t byte_count);
  void read_exact(char *dst, size_t byte_count);
  void consume_padding(uint64_t payload_size);
  auto parse_header(Entry &entry, uint64_t &payload_size) -> bool;

  std::string_view memory_;
  size_t memory_pos_ = 0;
  std::fstream file_;
  ByteSource source_;
  ByteSkip skip_;
  uint64_t position_ = 0;
  uint64_t remaining_payload_ = 0;
  uint64_t entry_payload_size_ = 0;
  bool at_end_ = false;
  bool have_entry_ = false;
  bool payload_finished_ = false;
};

} // namespace spring::tar

#endif // SPRING_TAR_UTILS_H_
