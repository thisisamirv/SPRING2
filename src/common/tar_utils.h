// Purpose-built ustar / pax-restricted tar reader and writer for SPRING2
// .sp archives. Regular files and directories only; no compression filters.

#ifndef SPRING_TAR_UTILS_H_
#define SPRING_TAR_UTILS_H_

#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spring::tar {

enum class EntryType { Regular, Directory, Other };

struct Entry {
  std::string path;
  EntryType type = EntryType::Other;
  uint64_t size = 0;
  uint32_t mode = 0644;
};

// Byte source for streaming nested-tar payloads without buffering the outer
// entry. read() returns bytes copied (0 = EOF).
using ByteSource = std::function<size_t(char *dst, size_t n)>;

// Construction tags avoid overload ambiguity between memory buffers and paths
// (both can bind from std::string).
struct FromMemory {
  std::string_view bytes;
  explicit FromMemory(std::string_view v) : bytes(v) {}
};
struct FromFile {
  std::string path;
  explicit FromFile(std::string p) : path(std::move(p)) {}
};

class Writer {
public:
  explicit Writer(std::string *memory_out);
  explicit Writer(const FromFile &disk_path);
  Writer(const Writer &) = delete;
  Writer &operator=(const Writer &) = delete;
  ~Writer();

  void add_file_bytes(std::string_view archive_path, std::string_view contents);
  void add_file_path(std::string_view archive_path,
                     const std::string &disk_path);
  void finish();

private:
  void write_raw(const void *data, size_t byte_count);
  void write_padding(uint64_t payload_size);
  void write_file_entry(std::string_view archive_path, uint64_t size,
                        const std::function<void()> &write_payload);

  std::string *memory_out_ = nullptr;
  std::string disk_path_;
  std::fstream file_;
  bool finished_ = false;
};

class Reader {
public:
  explicit Reader(const FromMemory &memory);
  explicit Reader(const FromFile &disk_path);
  explicit Reader(ByteSource source);
  Reader(const Reader &) = delete;
  Reader &operator=(const Reader &) = delete;
  ~Reader();

  // Returns false at end of archive.
  bool next(Entry &entry);
  // Read remaining payload of the current entry (regular files only).
  std::string read_payload();
  // Read up to `n` payload bytes (0 = payload exhausted). Padding is consumed
  // automatically when the payload is fully drained.
  size_t read_payload_chunk(char *dst, size_t byte_count);
  // Consume tar block padding after payload has been fully drained via
  // read_payload_chunk. No-op if already finished.
  void finish_payload();
  // Discard remaining payload + tar block padding.
  void skip_payload();

private:
  size_t read_raw(char *dst, size_t byte_count);
  void read_exact(char *dst, size_t byte_count);
  void consume_padding(uint64_t payload_size);
  bool parse_header(Entry &entry, uint64_t &payload_size);

  std::string_view memory_;
  size_t memory_pos_ = 0;
  std::fstream file_;
  ByteSource source_;
  uint64_t remaining_payload_ = 0;
  uint64_t entry_payload_size_ = 0;
  bool at_end_ = false;
  bool have_entry_ = false;
  bool payload_finished_ = false;
};

} // namespace spring::tar

#endif // SPRING_TAR_UTILS_H_
