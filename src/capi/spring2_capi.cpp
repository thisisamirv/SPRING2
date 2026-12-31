// Implements the C API declared in include/spring2.h on top of the
// C++ reader, preview and audit entry points. Every exported function is
// exception-safe: failures become status codes plus a thread-local message.

// Select dllexport in the public header even when this file is compiled
// outside the library target (for example by editor tooling).
#ifndef SPRING2_BUILDING_LIBRARY
#define SPRING2_BUILDING_LIBRARY
#endif

#include "spring2.h"

#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "integrity_utils.h"
#include "progress.h"
#include "version.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <memory>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

// Per-thread message of the latest failure (function-local so there is no
// mutable namespace-scope global).
[[nodiscard]] auto last_error() noexcept -> std::string & {
  thread_local std::string message;
  return message;
}

void set_last_error(std::string_view message) noexcept {
  try {
    last_error().assign(message);
  } catch (...) {
    last_error().clear();
  }
}

// The archive path of the call in progress. It is removed from a failure
// message before the message is classified, so a file name such as
// "integrity.sp" cannot change the status code.
[[nodiscard]] auto current_path() noexcept -> std::string & {
  thread_local std::string path;
  return path;
}

// The library never writes to stdout or stderr (see spring2.h).
void silence_library_output() noexcept {
  static const bool silenced = []() noexcept -> bool {
    spring::Logger::set_error_output_enabled(false);
    return true;
  }();
  static_cast<void>(silenced);
}

[[nodiscard]] auto lowercase(std::string_view text) -> std::string {
  std::string lowered(text);
  std::ranges::transform(lowered, lowered.begin(), [](const char character) {
    return static_cast<char>(
        std::tolower(static_cast<unsigned char>(character)));
  });
  return lowered;
}

[[nodiscard]] auto contains_any(const std::string &haystack,
                                std::initializer_list<std::string_view> needles)
    -> bool {
  return std::ranges::any_of(needles, [&](const std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
  });
}

// Coarse classification of the reader's std::runtime_error messages. The
// message itself stays available through spring2_last_error().
[[nodiscard]] auto classify_runtime_error(std::string_view message) -> int {
  std::string lowered = lowercase(message);
  const std::string path = lowercase(current_path());
  if (!path.empty()) {
    for (std::size_t position = lowered.find(path);
         position != std::string::npos; position = lowered.find(path)) {
      lowered.erase(position, path.size());
    }
  }
  if (contains_any(lowered,
                   {"unsupported", "does not contain", "require a grouped"})) {
    return SPRING2_ERROR_UNSUPPORTED;
  }
  if (contains_any(lowered,
                   {"integrity", "mismatch", "sha-256", "digest", "crc"})) {
    return SPRING2_ERROR_INTEGRITY;
  }
  return SPRING2_ERROR_FORMAT;
}

[[nodiscard]] auto status_from_current_exception() noexcept -> int {
  try {
    throw;
  } catch (const std::bad_alloc &) {
    set_last_error("out of memory");
    return SPRING2_ERROR_NO_MEMORY;
  } catch (const std::filesystem::filesystem_error &error) {
    set_last_error(error.what());
    return SPRING2_ERROR_IO;
  } catch (const std::invalid_argument &error) {
    set_last_error(error.what());
    return SPRING2_ERROR_INVALID_ARGUMENT;
  } catch (const std::runtime_error &error) {
    set_last_error(error.what());
    return classify_runtime_error(error.what());
  } catch (const std::exception &error) {
    set_last_error(error.what());
    return SPRING2_ERROR_INTERNAL;
  } catch (...) {
    set_last_error("unknown internal error");
    return SPRING2_ERROR_INTERNAL;
  }
}

// Runs `body` (returning a status) and converts any exception to a status.
template <typename Body>
[[nodiscard]] auto guarded(Body &&body) noexcept -> int {
  last_error().clear();
  current_path().clear();
  silence_library_output();
  try {
    return std::forward<Body>(body)();
  } catch (...) {
    return status_from_current_exception();
  }
}

[[nodiscard]] auto fail(int status, std::string_view message) noexcept -> int {
  set_last_error(message);
  return status;
}

// Checked before opening so a missing file is reported as an I/O error rather
// than as a malformed archive.
[[nodiscard]] auto check_readable_file(const char *path) -> int {
  if (path == nullptr || *path == '\0') {
    return fail(SPRING2_ERROR_INVALID_ARGUMENT, "archive path is empty");
  }
  current_path().assign(path);
  // Probe with the same narrow-path API the reader uses to open the archive, so
  // both agree on how the (code page) path bytes are interpreted.
  // std::filesystem may decode them differently on some Windows toolchains.
  const std::ifstream probe(path, std::ios::binary);
  std::error_code error;
  if (!probe.is_open() || (std::filesystem::exists(path, error) && !error &&
                           std::filesystem::is_directory(path, error))) {
    return fail(SPRING2_ERROR_IO,
                std::string("cannot read archive file: ") + path);
  }
  return SPRING2_OK;
}

void duplicate_string(const std::string &text, char **out) {
  // Both allocation and release happen in the library.
  auto *copy = static_cast<char *>(::operator new(text.size() + 1));
  std::memcpy(copy, text.c_str(), text.size() + 1);
  *out = copy;
}

[[nodiscard]] auto to_reader_lane(int lane, spring::SpringReaderLane &out)
    -> bool {
  switch (lane) {
  case SPRING2_LANE_READS:
    out = spring::SpringReaderLane::Reads;
    return true;
  case SPRING2_LANE_READ3:
    out = spring::SpringReaderLane::Read3;
    return true;
  case SPRING2_LANE_INDEX:
    out = spring::SpringReaderLane::Index;
    return true;
  default:
    return false;
  }
}

void fill_record(const spring::ReadRecord &source, spring2_record &target) {
  target.id = source.id.data();
  target.id_length = source.id.size();
  target.sequence = source.sequence.data();
  target.sequence_length = source.sequence.size();
  target.quality = source.quality.data();
  target.quality_length = source.quality.size();
}

[[nodiscard]] auto
describe_digest_mismatch(const spring::lossless_digest_check &check)
    -> std::string {
  std::string message = "stored digests do not match the decoded records:";
  for (std::size_t stream = 0; stream < 2; ++stream) {
    const std::string label = " stream " + std::to_string(stream + 1) + " (";
    if (check.sequence_mismatch.at(stream)) {
      message += label + "sequence)";
    }
    if (check.quality_mismatch.at(stream)) {
      message += label + "quality)";
    }
    if (check.id_mismatch.at(stream)) {
      message += label + "id)";
    }
  }
  return message;
}

} // namespace

struct spring2_reader {
  spring2_reader(const std::string &path, spring::SpringReaderLane lane,
                 int num_threads)
      : reader(path, lane, num_threads), paired(reader.paired_end()) {}
  spring2_reader(const std::string &path, spring::SpringReaderLane lane,
                 int num_threads, spring::SpringReaderRange range)
      : reader(path, lane, num_threads, range), paired(reader.paired_end()),
        partial(true) {}

  spring::SpringReader reader;
  bool paired;
  bool finished = false;
  bool partial = false;
  spring::ReadRecord mate1;
  spring::ReadRecord mate2;
};

extern "C" {

auto spring2_api_version() -> int { return SPRING2_API_VERSION_NUMBER; }

auto spring2_version() -> const char * { return spring::VERSION.data(); }

auto spring2_status_string(int status) -> const char * {
  switch (status) {
  case SPRING2_OK:
    return "SPRING2_OK";
  case SPRING2_END:
    return "SPRING2_END";
  case SPRING2_SKIPPED:
    return "SPRING2_SKIPPED";
  case SPRING2_ERROR_INVALID_ARGUMENT:
    return "SPRING2_ERROR_INVALID_ARGUMENT";
  case SPRING2_ERROR_IO:
    return "SPRING2_ERROR_IO";
  case SPRING2_ERROR_FORMAT:
    return "SPRING2_ERROR_FORMAT";
  case SPRING2_ERROR_UNSUPPORTED:
    return "SPRING2_ERROR_UNSUPPORTED";
  case SPRING2_ERROR_INTEGRITY:
    return "SPRING2_ERROR_INTEGRITY";
  case SPRING2_ERROR_STATE:
    return "SPRING2_ERROR_STATE";
  case SPRING2_ERROR_NO_MEMORY:
    return "SPRING2_ERROR_NO_MEMORY";
  case SPRING2_ERROR_INTERNAL:
    return "SPRING2_ERROR_INTERNAL";
  default:
    return "SPRING2_STATUS_UNKNOWN";
  }
}

auto spring2_last_error() -> const char * { return last_error().c_str(); }

void spring2_string_free(char *text) { ::operator delete(text); }

auto spring2_archive_info_json(const char *path, char **out_json) -> int {
  return guarded([&]() -> int {
    if (out_json == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "out_json is NULL");
    }
    *out_json = nullptr;
    if (const int status = check_readable_file(path); status != SPRING2_OK) {
      return status;
    }
    std::ostringstream document;
    spring::preview_json(path, document);
    duplicate_string(document.str(), out_json);
    return SPRING2_OK;
  });
}

auto spring2_archive_verify_json(const char *path, char **out_json) -> int {
  return guarded([&]() -> int {
    if (out_json != nullptr) {
      *out_json = nullptr;
    }
    if (const int status = check_readable_file(path); status != SPRING2_OK) {
      return status;
    }
    std::ostringstream report;
    const spring::ArchiveAuditStatus audit =
        spring::report_archive_audit(path, report, /*json=*/true);
    if (out_json != nullptr) {
      duplicate_string(report.str(), out_json);
    }
    switch (audit) {
    case spring::ArchiveAuditStatus::verified:
      return SPRING2_OK;
    case spring::ArchiveAuditStatus::skipped:
      return SPRING2_SKIPPED;
    case spring::ArchiveAuditStatus::failed:
      break;
    }
    return fail(SPRING2_ERROR_INTEGRITY,
                "archive verification failed; see the JSON report");
  });
}

auto spring2_reader_open(const char *path,
                         const spring2_reader_options *options,
                         spring2_reader **out_reader) -> int {
  return guarded([&]() -> int {
    if (out_reader == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "out_reader is NULL");
    }
    *out_reader = nullptr;
    if (options == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "options is NULL");
    }
    spring::SpringReaderLane reader_lane = spring::SpringReaderLane::Reads;
    if (!to_reader_lane(options->lane, reader_lane)) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "unknown lane");
    }
    if (options->num_threads < 0) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT,
                  "num_threads must not be negative");
    }
    if (const int status = check_readable_file(path); status != SPRING2_OK) {
      return status;
    }
    auto handle = std::make_unique<spring2_reader>(path, reader_lane,
                                                   options->num_threads);
    *out_reader = handle.release();
    return SPRING2_OK;
  });
}

auto spring2_reader_open_range(const char *path,
                               const spring2_reader_options *options,
                               uint64_t start, uint64_t end,
                               spring2_reader **out_reader) -> int {
  return guarded([&]() -> int {
    if (out_reader == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "out_reader is NULL");
    }
    *out_reader = nullptr;
    if (options == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "options is NULL");
    }
    spring::SpringReaderLane reader_lane = spring::SpringReaderLane::Reads;
    if (!to_reader_lane(options->lane, reader_lane)) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "unknown lane");
    }
    if (options->num_threads < 0 || start > end) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT,
                  "invalid thread count or record range");
    }
    if (const int status = check_readable_file(path); status != SPRING2_OK) {
      return status;
    }
    auto handle = std::make_unique<spring2_reader>(
        path, reader_lane, options->num_threads,
        spring::SpringReaderRange{.start = start, .end = end});
    *out_reader = handle.release();
    return SPRING2_OK;
  });
}

void spring2_reader_close(spring2_reader *reader) {
  // The destructor joins the decoder thread; it must never throw out of C.
  try {
    const std::unique_ptr<spring2_reader> owner(reader);
  } catch (...) {
    set_last_error("error while closing reader");
  }
}

auto spring2_reader_is_paired(const spring2_reader *reader) -> int {
  return (reader != nullptr && reader->paired) ? 1 : 0;
}

auto spring2_reader_next(spring2_reader *reader, spring2_record *mate1,
                         spring2_record *mate2) -> int {
  return guarded([&]() -> int {
    if (reader == nullptr || mate1 == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "reader or mate1 is NULL");
    }
    const bool paired = reader->paired;
    if (paired && mate2 == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT,
                  "paired lane: mate2 must not be NULL");
    }
    if (!paired && mate2 != nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT,
                  "single-read lane: mate2 must be NULL");
    }
    const bool has_record =
        paired ? reader->reader.next(reader->mate1, reader->mate2)
               : reader->reader.next(reader->mate1);
    if (!has_record) {
      reader->finished = true;
      return SPRING2_END;
    }
    fill_record(reader->mate1, *mate1);
    if (paired) {
      fill_record(reader->mate2, *mate2);
    }
    return SPRING2_OK;
  });
}

auto spring2_reader_verify(spring2_reader *reader) -> int {
  return guarded([&]() -> int {
    if (reader == nullptr) {
      return fail(SPRING2_ERROR_INVALID_ARGUMENT, "reader is NULL");
    }
    if (!reader->finished) {
      return fail(SPRING2_ERROR_STATE,
                  "verify requires reading the stream to SPRING2_END first");
    }
    if (reader->partial) {
      return SPRING2_SKIPPED;
    }
    const spring::lossless_digest_check check = reader->reader.verify_digests();
    if (check.mismatch) {
      return fail(SPRING2_ERROR_INTEGRITY, describe_digest_mismatch(check));
    }
    return check.stream_count == 0 ? SPRING2_SKIPPED : SPRING2_OK;
  });
}

} // extern "C"
