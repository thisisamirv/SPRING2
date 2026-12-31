/*
 * SPRING2 C API (read side).
 *
 * A narrow facade over the SPRING2 archive reader for downstream tools and
 * language bindings (Python ctypes/cffi, R, Rust, ...). It lets a program
 * inspect, verify and stream records out of `.sp` archives without shelling
 * out to the `spring2` executable. Compression is not part of this API.
 *
 * API STATUS: experimental (version 0.x). Until the API reaches 1.0 the
 * functions and structures below may still change between minor versions. The
 * shared library's SOVERSION is the API major version, so every 0.x release is
 * binary-compatible only with itself. Check spring2_api_version() at run time
 * when loading the library dynamically.
 *
 * CONVENTIONS
 *   - Every function returns a spring2_status (>= 0 on success, < 0 on
 *     failure). No C++ exception ever crosses this boundary.
 *   - On failure spring2_last_error() returns a human-readable message for the
 *     calling thread, valid until the next spring2_* call on that thread.
 *   - Paths are passed unchanged to the platform's narrow-character file API:
 *     UTF-8 on Linux and macOS, and on Windows the process's active code page
 *     (UTF-8 when the application manifest opts in, as spring2.exe does).
 *   - Strings returned through `char **` parameters are heap-allocated by the
 *     library; release them with spring2_string_free().
 *   - A spring2_reader is not thread-safe: use one reader from one thread at a
 *     time. Distinct readers and the stateless functions may be used from
 *     different threads concurrently.
 *   - The library never writes to stdout/stderr.
 */

#ifndef SPRING2_SPRING2_H
#define SPRING2_SPRING2_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Export macro
 * ------------------------------------------------------------------------ */

#ifdef SPRING2_STATIC_DEFINE
#define SPRING2_API
#elif defined(_WIN32) || defined(__CYGWIN__)
#ifdef SPRING2_BUILDING_LIBRARY
#define SPRING2_API __declspec(dllexport)
#else
#define SPRING2_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define SPRING2_API __attribute__((visibility("default")))
#else
#define SPRING2_API
#endif

/* ---------------------------------------------------------------------------
 * Versions
 * ------------------------------------------------------------------------ */

/* Version of this C API (not of the SPRING2 release). */
#define SPRING2_API_VERSION_MAJOR 0
#define SPRING2_API_VERSION_MINOR 1
#define SPRING2_API_VERSION_PATCH 0
#define SPRING2_API_VERSION_NUMBER                                             \
  ((SPRING2_API_VERSION_MAJOR * 10000) + (SPRING2_API_VERSION_MINOR * 100) +   \
   SPRING2_API_VERSION_PATCH)

/* API version of the loaded library, encoded like SPRING2_API_VERSION_NUMBER.
 * Compare against the header you compiled with to detect a mismatch. */
SPRING2_API int spring2_api_version(void);

/* SPRING2 release version of the loaded library, e.g. "2.0.0". The string is
 * static; do not free it. */
SPRING2_API const char *spring2_version(void);

/* ---------------------------------------------------------------------------
 * Status codes and errors
 * ------------------------------------------------------------------------ */

typedef enum spring2_status {
  SPRING2_OK = 0,
  /* spring2_reader_next(): the stream is exhausted (not an error). */
  SPRING2_END = 1,
  /* spring2_reader_verify() / spring2_archive_verify_json(): nothing could be
   * verified by design (for example read order was stripped); not an error. */
  SPRING2_SKIPPED = 2,

  SPRING2_ERROR_INVALID_ARGUMENT = -1, /* NULL pointer, bad lane/thread count */
  SPRING2_ERROR_IO = -2,               /* file missing or unreadable */
  SPRING2_ERROR_FORMAT = -3,      /* not a valid or intact SPRING2 archive */
  SPRING2_ERROR_UNSUPPORTED = -4, /* valid, but written by an unsupported
                                     creator version, or the requested lane is
                                     absent */
  SPRING2_ERROR_INTEGRITY = -5,   /* a stored digest did not match */
  SPRING2_ERROR_STATE = -6,       /* call not valid in the current state */
  SPRING2_ERROR_NO_MEMORY = -7,
  SPRING2_ERROR_INTERNAL = -8,
} spring2_status;

/* Short, static name of a status code, e.g. "SPRING2_ERROR_FORMAT". */
SPRING2_API const char *spring2_status_string(int status);

/* Message describing the most recent failure on the calling thread, or an
 * empty string if none. Valid until the next spring2_* call on this thread. */
SPRING2_API const char *spring2_last_error(void);

/* Frees a string returned through a `char **` out parameter. NULL is allowed.
 */
SPRING2_API void spring2_string_free(char *text);

/* ---------------------------------------------------------------------------
 * Whole-archive inspection and verification
 * ------------------------------------------------------------------------ */

/* Archive metadata as a JSON document (the same document as
 * `spring2 --preview --json`; see docs/user/ARCHIVE_INSPECTION.md). Works on
 * standard and grouped archives without decoding any reads.
 *
 * On SPRING2_OK, *out_json receives a NUL-terminated UTF-8 string that the
 * caller frees with spring2_string_free(). */
SPRING2_API int spring2_archive_info_json(const char *path, char **out_json);

/* Verifies container integrity and every stored record digest by decoding the
 * archive in memory (the same check as `spring2 --preview --audit --json`).
 *
 * Returns SPRING2_OK when verified, SPRING2_SKIPPED when nothing was
 * verifiable, SPRING2_ERROR_INTEGRITY when verification failed (mismatch,
 * missing digests, or unreadable archive). *out_json may be NULL; when not,
 * it receives the JSON report (also on SPRING2_ERROR_INTEGRITY) and must be
 * freed with spring2_string_free(). */
SPRING2_API int spring2_archive_verify_json(const char *path, char **out_json);

/* ---------------------------------------------------------------------------
 * Streaming reader
 * ------------------------------------------------------------------------ */

typedef struct spring2_reader spring2_reader; /* opaque */

/* Which stream of the archive to read. Standard archives only have
 * SPRING2_LANE_READS. Grouped archives may also have R3 and the index reads. */
typedef enum spring2_lane {
  SPRING2_LANE_READS = 0, /* R1 (and R2 when paired) */
  SPRING2_LANE_READ3 = 1, /* R3 */
  SPRING2_LANE_INDEX = 2, /* I1 (and I2 when present) */
} spring2_lane;

typedef struct spring2_reader_options {
  int lane;        /* a spring2_lane value */
  int num_threads; /* 0 selects the number used at compression */
} spring2_reader_options;

/* One FASTQ/FASTA record. Pointers refer to storage owned by the reader and
 * are valid until the next spring2_reader_next() or spring2_reader_close() on
 * that reader. Strings are NOT NUL-terminated; use the length fields.
 *
 *   id:       the header line exactly as in the original file, including the
 *             leading '@' (FASTQ) or '>' (FASTA), without a line terminator.
 *   quality:  empty (length 0) for FASTA or when quality was discarded. */
typedef struct spring2_record {
  const char *id;
  size_t id_length;
  const char *sequence;
  size_t sequence_length;
  const char *quality;
  size_t quality_length;
} spring2_record;

/* Opens an archive for streaming.
 *
 * options must not be NULL. Its num_threads field is the number of decoder
 * threads; 0 selects the number used at compression.
 *
 * On SPRING2_OK, *out_reader receives a handle that must be released with
 * spring2_reader_close(). On failure *out_reader is set to NULL. Opening
 * verifies the container integrity manifest, if the archive has one. */
SPRING2_API int spring2_reader_open(const char *path,
                                    const spring2_reader_options *options,
                                    spring2_reader **out_reader);

/* Opens the zero-based half-open [start, end) record range in the selected
 * lane's sequential output order. Paired lanes count pairs. Empty in-bounds
 * ranges are allowed. Indexed format 3 is required; older or unindexed
 * archives return SPRING2_ERROR_UNSUPPORTED.
 *
 * Opening checks the index and selected member digests when a manifest is
 * present, but does not verify unselected payloads. After the range ends,
 * spring2_reader_verify() returns SPRING2_SKIPPED; use the archive audit for
 * whole-archive verification. */
SPRING2_API int spring2_reader_open_range(const char *path,
                                          const spring2_reader_options *options,
                                          uint64_t start, uint64_t end,
                                          spring2_reader **out_reader);

/* Releases a reader. NULL is allowed. May be called before the stream ends. */
SPRING2_API void spring2_reader_close(spring2_reader *reader);

/* 1 if the selected lane holds read pairs (spring2_reader_next() then needs
 * both `mate1` and `mate2`), 0 if single reads, 0 for a NULL reader. */
SPRING2_API int spring2_reader_is_paired(const spring2_reader *reader);

/* Fetches the next record (single reads: `mate2` MUST be NULL) or the next
 * pair (paired lanes: `mate1` and `mate2` are both required).
 *
 * Returns SPRING2_OK when the record(s) were filled in, SPRING2_END when the
 * stream is exhausted, or a negative error. After SPRING2_END or an error
 * the output records must not be used. Decoding runs in background threads,
 * so a corrupt archive may fail part-way through the stream. */
SPRING2_API int spring2_reader_next(spring2_reader *reader,
                                    spring2_record *mate1,
                                    spring2_record *mate2);

/* After spring2_reader_next() returned SPRING2_END, compares the checksums of
 * everything that was streamed with the digests stored in the archive.
 *
 * Returns SPRING2_OK when verified, SPRING2_SKIPPED for a range reader or
 * when the archive stores no verifiable digests, SPRING2_ERROR_INTEGRITY on
 * mismatch, or SPRING2_ERROR_STATE if the stream has not been read to its
 * end. */
SPRING2_API int spring2_reader_verify(spring2_reader *reader);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* SPRING2_SPRING2_H */
