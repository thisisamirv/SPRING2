#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "params.h"
#include "tar_utils.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

constexpr std::size_t kMaxArchiveEntries = 256;
constexpr uint32_t kMaxFuzzReads = 1024;
constexpr uint32_t kMaxFuzzReadLength = 1024;
constexpr int kMaxFuzzThreads = 4;
constexpr int kMaxShortBlockReads = 256000;
constexpr int kMaxLongBlockReads = 10000;
constexpr uint64_t kMaxFuzzSequenceBytes = 65536;
constexpr unsigned kTempPathAttempts = 16;

auto process_id() -> uint64_t {
#ifdef _WIN32
  return static_cast<uint64_t>(::_getpid());
#else
  return static_cast<uint64_t>(::getpid());
#endif
}

class TemporaryArchive {
public:
  TemporaryArchive() {
    static std::atomic<uint64_t> next_id{0};
    for (unsigned attempt = 0; attempt < kTempPathAttempts; ++attempt) {
      const auto candidate =
          std::filesystem::temp_directory_path() /
          ("spring-fuzz-archive-" + std::to_string(process_id()) + "-" +
           std::to_string(next_id.fetch_add(1)));
      std::error_code error;
      if (std::filesystem::create_directory(candidate, error)) {
        directory_ = candidate;
        file_path_ = directory_ / "archive.sp";
        path_ = file_path_.string();
        return;
      }
      if (error && error != std::errc::file_exists) {
        break;
      }
    }
    std::abort();
  }

  TemporaryArchive(const TemporaryArchive &) = delete;
  auto operator=(const TemporaryArchive &) -> TemporaryArchive & = delete;
  TemporaryArchive(TemporaryArchive &&) = delete;
  auto operator=(TemporaryArchive &&) -> TemporaryArchive & = delete;

  ~TemporaryArchive() {
    std::error_code error;
    if (!std::filesystem::remove(file_path_, error) || error ||
        !std::filesystem::remove(directory_, error) || error) {
      std::abort();
    }
  }

  [[nodiscard]] auto path() const -> const std::string & { return path_; }

private:
  std::filesystem::path directory_;
  std::filesystem::path file_path_;
  std::string path_;
};

auto strip_integrity_without_nested(std::string_view bytes) -> std::string {
  spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
  std::string output;
  spring::tar::Writer writer(&output);
  spring::tar::Entry entry;
  std::size_t count = 0;
  while (reader.next(entry)) {
    ++count;
    if (count > kMaxArchiveEntries || entry.size > bytes.size()) {
      throw std::runtime_error("Archive exceeds fuzz limits.");
    }
    if (entry.type != spring::tar::EntryType::Regular) {
      reader.skip_payload();
      continue;
    }
    const std::string payload = reader.read_payload();
    if (entry.path == spring::kIntegrityManifestName) {
      continue;
    }
    writer.add_file_bytes(entry.path, payload);
  }
  writer.finish();
  return output;
}

auto strip_integrity_one_level(std::string_view bytes) -> std::string {
  spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
  std::string output;
  spring::tar::Writer writer(&output);
  spring::tar::Entry entry;
  std::size_t count = 0;
  while (reader.next(entry)) {
    ++count;
    if (count > kMaxArchiveEntries || entry.size > bytes.size()) {
      throw std::runtime_error("Archive exceeds fuzz limits.");
    }
    if (entry.type != spring::tar::EntryType::Regular) {
      reader.skip_payload();
      continue;
    }
    std::string payload = reader.read_payload();
    if (entry.path == spring::kIntegrityManifestName) {
      continue;
    }
    if (entry.path.ends_with(".sp")) {
      payload = strip_integrity_without_nested(payload);
    }
    writer.add_file_bytes(entry.path, payload);
  }
  writer.finish();
  return output;
}

auto cp_bytes_from_archive(const std::string &archive)
    -> std::optional<std::string> {
  spring::tar::Reader reader{spring::tar::FromMemory{archive}};
  spring::tar::Entry entry;
  while (reader.next(entry)) {
    if (entry.path == "cp.bin") {
      return reader.read_payload();
    }
    reader.skip_payload();
  }
  return std::nullopt;
}

auto nested_archive_from_archive(const std::string &archive)
    -> std::optional<std::string> {
  spring::tar::Reader reader{spring::tar::FromMemory{archive}};
  spring::tar::Entry entry;
  while (reader.next(entry)) {
    if (entry.path.ends_with(".sp") &&
        entry.type == spring::tar::EntryType::Regular) {
      return reader.read_payload();
    }
    reader.skip_payload();
  }
  return std::nullopt;
}

auto metadata_is_bounded(const std::string &cp_bytes) -> bool {
  std::istringstream input(cp_bytes, std::ios::binary);
  spring::compression_params cp{};
  spring::read_compression_params(input, cp);
  if (cp.read_info.num_reads > kMaxFuzzReads ||
      cp.read_info.max_readlen > kMaxFuzzReadLength ||
      cp.encoding.num_thr < 1 || cp.encoding.num_thr > kMaxFuzzThreads ||
      cp.encoding.num_reads_per_block < 1 ||
      cp.encoding.num_reads_per_block > kMaxShortBlockReads ||
      cp.encoding.num_reads_per_block_long < 1 ||
      cp.encoding.num_reads_per_block_long > kMaxLongBlockReads) {
    return false;
  }
  return std::ranges::all_of(
      cp.read_info.file_len_seq_thr,
      [](uint64_t length) { return length <= kMaxFuzzSequenceBytes; });
}

auto bounded_metadata(const std::string &archive) -> bool {
  std::optional<std::string> cp_bytes = cp_bytes_from_archive(archive);
  if (!cp_bytes) {
    const std::optional<std::string> nested =
        nested_archive_from_archive(archive);
    if (!nested) {
      return false;
    }
    cp_bytes = cp_bytes_from_archive(*nested);
  }
  return cp_bytes && metadata_is_bounded(*cp_bytes);
}

} // namespace

extern "C" auto LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
    -> int {
  std::string input_bytes(size, '\0');
  if (size > 0) {
    std::memcpy(input_bytes.data(), data, size);
  }

  std::string archive;
  try {
    archive = strip_integrity_one_level(input_bytes);
    if (!bounded_metadata(archive)) {
      return 0;
    }
  } catch (const std::runtime_error &error) {
    static_cast<void>(error);
    return 0;
  } catch (const std::invalid_argument &error) {
    static_cast<void>(error);
    return 0;
  } catch (const std::out_of_range &error) {
    static_cast<void>(error);
    return 0;
  }

  static const TemporaryArchive temporary;
  // Standard open modes are a bitmask even on signed-enum implementations.
  std::ofstream output(temporary.path(),
                       // NOLINTNEXTLINE(bugprone-signed-bitwise)
                       std::ios::binary | std::ios::trunc);
  output.write(archive.data(), static_cast<std::streamsize>(archive.size()));
  output.close();
  if (!output) {
    std::abort();
  }

  try {
    spring::SpringReader reader(temporary.path(), 1);
    spring::ReadRecord first;
    spring::ReadRecord second;
    while (reader.params().encoding.paired_end ? reader.next(first, second)
                                               : reader.next(first)) {
    }
  } catch (const std::runtime_error &error) {
    // Archive mutations commonly invalidate headers or payloads.
    static_cast<void>(error);
  }
  return 0;
}
