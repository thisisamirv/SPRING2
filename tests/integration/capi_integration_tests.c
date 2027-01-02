/*
 * Integration tests for the SPRING2 C API. Written in plain C on purpose: it
 * proves that include/spring2.h is valid C and that nothing needs a C++
 * runtime on the caller's side.
 *
 * Usage: capi-tests <fixtures> <mint> <scratch> <range archive> <grouped>
 */

#include "spring2.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#ifdef _MSC_VER
#include <corecrt_io.h>
#else
#include <io.h>
#endif
#include <sys/stat.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#endif

enum { DECIMAL_BASE = 10 };

static int write_unsigned(unsigned int value) {
  unsigned int divisor = 1;
  while (value / divisor >= DECIMAL_BASE) {
    divisor *= DECIMAL_BASE;
  }
  do {
    if (fputc((int)('0' + ((value / divisor) % DECIMAL_BASE)), stderr) == EOF) {
      return EOF;
    }
    divisor /= DECIMAL_BASE;
  } while (divisor != 0);
  return 0;
}

static int write_int(int value) {
  if (value < 0) {
    if (fputc('-', stderr) == EOF) {
      return EOF;
    }
    return write_unsigned(0U - (unsigned int)value);
  }
  return write_unsigned((unsigned int)value);
}

static void check_result(int *failures, int passed, const char *description,
                         const char *file, int line) {
  if (!passed) {
    if (fputs(file, stderr) == EOF || fputc(':', stderr) == EOF ||
        write_int(line) == EOF || fputs(": CHECK failed: ", stderr) == EOF ||
        fputs(description, stderr) == EOF || fputc('\n', stderr) == EOF) {
      ++*failures;
    }
    ++*failures;
  }
}

static void check_status(int *failures, int expected, int actual,
                         const char *file, int line) {
  if (actual != expected) {
    if (fputs(file, stderr) == EOF || fputc(':', stderr) == EOF ||
        write_int(line) == EOF || fputs(": expected ", stderr) == EOF ||
        fputs(spring2_status_string(expected), stderr) == EOF ||
        fputs(", got ", stderr) == EOF ||
        fputs(spring2_status_string(actual), stderr) == EOF ||
        fputs(" (", stderr) == EOF ||
        fputs(spring2_last_error(), stderr) == EOF ||
        fputs(")\n", stderr) == EOF) {
      ++*failures;
    }
    ++*failures;
  }
}

#define CHECK(condition)                                                       \
  do {                                                                         \
    check_result(failures, !!(condition), #condition, __FILE__, __LINE__);     \
  } while (0)

#define FAIL(message)                                                          \
  do {                                                                         \
    check_result(failures, 0, message, __FILE__, __LINE__);                    \
  } while (0)

#define CHECK_STATUS(expected, actual)                                         \
  do {                                                                         \
    check_status(failures, (expected), (actual), __FILE__, __LINE__);          \
  } while (0)

/* ------------------------------------------------------------------------ */
/* Helpers                                                                  */
/* ------------------------------------------------------------------------ */

static FILE *open_binary_input_cloexec(const char *path) {
#ifdef _WIN32
  const int descriptor = _open(path, _O_RDONLY | _O_BINARY | _O_NOINHERIT);
  if (descriptor == -1) {
    return NULL;
  }
  FILE *stream = _fdopen(descriptor, "rb");
  if (stream == NULL) {
    _close(descriptor);
  }
  return stream;
#else
  int descriptor = -1;
  do {
    descriptor =
        open(path, O_RDONLY | O_CLOEXEC); /* NOLINT(misc-include-cleaner) */
    /* POSIX provides EINTR through <errno.h>, not a Linux-internal header. */
    /* NOLINTNEXTLINE(misc-include-cleaner) */
  } while (descriptor == -1 && errno == EINTR);
  if (descriptor == -1) {
    return NULL;
  }
  FILE *stream = fdopen(descriptor, "rb"); /* NOLINT(misc-include-cleaner) */
  if (stream == NULL) {
    close(descriptor);
  }
  return stream;
#endif
}

static FILE *open_binary_output_cloexec(const char *path) {
#ifdef _WIN32
  const int descriptor =
      _open(path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY | _O_NOINHERIT,
            _S_IREAD | _S_IWRITE);
  if (descriptor == -1) {
    return NULL;
  }
  FILE *stream = _fdopen(descriptor, "wb");
  if (stream == NULL) {
    _close(descriptor);
  }
  return stream;
#else
  int descriptor = -1;
  do {
    const int permissions = 0666;
    descriptor =
        /* NOLINTNEXTLINE(misc-include-cleaner) */
        open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, permissions);
  } while (descriptor == -1 && errno == EINTR);
  if (descriptor == -1) {
    return NULL;
  }
  FILE *stream = fdopen(descriptor, "wb");
  if (stream == NULL) {
    close(descriptor);
  }
  return stream;
#endif
}

static char *join_path(const char *directory, const char *name) {
  const size_t directory_length = strlen(directory);
  const size_t name_length = strlen(name);
  if (name_length > SIZE_MAX - 2 ||
      directory_length > SIZE_MAX - name_length - 2) {
    return NULL;
  }
  const size_t length = directory_length + name_length + 2;
  char *path = (char *)malloc(length);
  if (path != NULL) {
    for (size_t i = 0; i < directory_length; ++i) {
      path[i] = directory[i];
    }
    path[directory_length] = '/';
    for (size_t i = 0; i <= name_length; ++i) {
      path[directory_length + 1 + i] = name[i];
    }
  }
  return path;
}

static char *read_file(const char *path, size_t *size_out) {
  FILE *file = open_binary_input_cloexec(path);
  char *buffer = NULL;
  if (file == NULL) {
    return NULL;
  }
  if (fseek(file, 0, SEEK_END) == 0) {
    const long size = ftell(file);
    if (size >= 0 && (uintmax_t)size < SIZE_MAX &&
        fseek(file, 0, SEEK_SET) == 0) {
      const size_t bytes = (size_t)size;
      buffer = (char *)calloc(bytes + 1, 1);
      if (buffer != NULL && fread(buffer, 1, bytes, file) == bytes) {
        *size_out = bytes;
      } else {
        free(buffer);
        buffer = NULL;
      }
    }
  }
  if (fclose(file) != 0) {
    free(buffer);
    return NULL;
  }
  return buffer;
}

/* Minimal FASTQ cursor over an in-memory file: yields the four lines of the
 * next record as (pointer, length) pairs without terminators. */
typedef struct fastq_cursor {
  const char *position;
  const char *end;
} fastq_cursor;

typedef struct line_view {
  const char *text;
  size_t length;
} line_view;

static int next_line(fastq_cursor *cursor, line_view *line) {
  const char *newline = NULL;
  if (cursor->position >= cursor->end) {
    return 0;
  }
  newline = (const char *)memchr(cursor->position, '\n',
                                 (size_t)(cursor->end - cursor->position));
  line->text = cursor->position;
  line->length = newline != NULL ? (size_t)(newline - cursor->position)
                                 : (size_t)(cursor->end - cursor->position);
  cursor->position = newline != NULL ? newline + 1 : cursor->end;
  return 1;
}

static int next_fastq_record(fastq_cursor *cursor, line_view lines[4]) {
  int index = 0;
  for (index = 0; index < 4; ++index) {
    if (!next_line(cursor, &lines[index])) {
      return 0;
    }
  }
  return 1;
}

static int record_matches(const spring2_record *record,
                          const line_view lines[4]) {
  return record->id_length == lines[0].length &&
         memcmp(record->id, lines[0].text, lines[0].length) == 0 &&
         record->sequence_length == lines[1].length &&
         memcmp(record->sequence, lines[1].text, lines[1].length) == 0 &&
         record->quality_length == lines[3].length &&
         memcmp(record->quality, lines[3].text, lines[3].length) == 0;
}

static int contains(const char *haystack, const char *needle) {
  return haystack != NULL && strstr(haystack, needle) != NULL;
}

/* ------------------------------------------------------------------------ */
/* Tests                                                                    */
/* ------------------------------------------------------------------------ */

static void test_versions_and_statuses(int *failures) {
  CHECK(spring2_api_version() == SPRING2_API_VERSION_NUMBER);
  CHECK(spring2_version() != NULL && spring2_version()[0] != '\0');
  CHECK(strcmp(spring2_status_string(SPRING2_OK), "SPRING2_OK") == 0);
  CHECK(strcmp(spring2_status_string(SPRING2_ERROR_FORMAT),
               "SPRING2_ERROR_FORMAT") == 0);
  CHECK(strcmp(spring2_status_string(12345), "SPRING2_STATUS_UNKNOWN") == 0);
  spring2_string_free(NULL);
  spring2_reader_close(NULL);
  CHECK(spring2_reader_is_paired(NULL) == 0);
}

static void test_argument_and_file_errors(int *failures, const char *data_dir,
                                          const char *mint_dir) {
  enum { INVALID_LANE = 99 };
  /* Sentinels: failures must reset the out parameters to NULL. */
  int sentinel = 0;
  spring2_reader *reader = (spring2_reader *)&sentinel;
  spring2_record record;
  char *json = (char *)&sentinel;
  char *missing = join_path(mint_dir, "does_not_exist.sp");
  char *not_an_archive = join_path(data_dir, "fixture_4.fastq");
  char *archive = join_path(mint_dir, "1.4.0/dna_se_fastq.sp");
  spring2_reader_options options = {
      .lane = SPRING2_LANE_READS,
      .num_threads = 0,
  };

  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open(NULL, &options, &reader));
  CHECK(reader == NULL);
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open(archive, &options, NULL));
  reader = (spring2_reader *)&sentinel;
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open(archive, NULL, &reader));
  CHECK(reader == NULL);
  options.lane = INVALID_LANE;
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open(archive, &options, &reader));
  options.lane = SPRING2_LANE_READS;
  options.num_threads = -1;
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open(archive, &options, &reader));
  options.num_threads = 0;
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_next(NULL, &record, NULL));
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT, spring2_reader_verify(NULL));
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_archive_info_json(archive, NULL));

  CHECK_STATUS(SPRING2_ERROR_IO,
               spring2_reader_open(missing, &options, &reader));
  CHECK(reader == NULL);
  CHECK(spring2_last_error()[0] != '\0');
  CHECK_STATUS(SPRING2_ERROR_IO, spring2_archive_info_json(missing, &json));
  CHECK(json == NULL);
  CHECK_STATUS(SPRING2_ERROR_IO, spring2_archive_verify_json(missing, &json));

  /* A readable file that is not an archive. */
  CHECK_STATUS(SPRING2_ERROR_FORMAT,
               spring2_reader_open(not_an_archive, &options, &reader));
  CHECK(reader == NULL);
  CHECK(spring2_last_error()[0] != '\0');

  /* A standard archive has no R3 or index lane. */
  options.lane = SPRING2_LANE_READ3;
  options.num_threads = 1;
  CHECK_STATUS(SPRING2_ERROR_UNSUPPORTED,
               spring2_reader_open(archive, &options, &reader));
  options.lane = SPRING2_LANE_INDEX;
  CHECK_STATUS(SPRING2_ERROR_UNSUPPORTED,
               spring2_reader_open(archive, &options, &reader));

  free(missing);
  free(not_an_archive);
  free(archive);
}

static void test_single_end_stream(int *failures, const char *data_dir,
                                   const char *mint_dir) {
  char *archive = join_path(mint_dir, "1.4.0/dna_se_fastq.sp");
  char *source_path = join_path(data_dir, "fixture_4.fastq");
  size_t source_size = 0;
  char *source = read_file(source_path, &source_size);
  spring2_reader *reader = NULL;
  spring2_record record;
  spring2_record unused;
  fastq_cursor cursor;
  line_view lines[4];
  int count = 0;
  int status = SPRING2_OK;
  const spring2_reader_options options = {
      .lane = SPRING2_LANE_READS,
      .num_threads = 1,
  };

  CHECK(source != NULL);
  if (source == NULL) {
    goto cleanup;
  }
  cursor.position = source;
  cursor.end = source + source_size;

  CHECK_STATUS(SPRING2_OK, spring2_reader_open(archive, &options, &reader));
  CHECK(reader != NULL);
  if (reader == NULL) {
    goto cleanup;
  }
  CHECK(spring2_reader_is_paired(reader) == 0);

  /* verify before the end of the stream is a state error, not a crash. */
  CHECK_STATUS(SPRING2_ERROR_STATE, spring2_reader_verify(reader));
  /* single-read lanes reject a second record argument. */
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_next(reader, &record, &unused));

  while ((status = spring2_reader_next(reader, &record, NULL)) == SPRING2_OK) {
    if (!next_fastq_record(&cursor, lines)) {
      FAIL("archive has more records than the source FASTQ");
      break;
    }
    CHECK(record_matches(&record, lines));
    ++count;
  }
  CHECK_STATUS(SPRING2_END, status);
  CHECK(count > 0);
  CHECK(!next_fastq_record(&cursor, lines)); /* same number of records */
  CHECK_STATUS(SPRING2_END, spring2_reader_next(reader, &record, NULL));
  CHECK_STATUS(SPRING2_OK, spring2_reader_verify(reader));

cleanup:
  spring2_reader_close(reader);
  free(source);
  free(source_path);
  free(archive);
}

static void test_paired_stream(int *failures, const char *data_dir,
                               const char *mint_dir) {
  char *archive = join_path(mint_dir, "1.4.0/dna_pe_fastq.sp");
  char *path1 = join_path(data_dir, "fixture_4.fastq");
  char *path2 = join_path(data_dir, "fixture_8.fastq");
  size_t size1 = 0;
  size_t size2 = 0;
  char *source1 = read_file(path1, &size1);
  char *source2 = read_file(path2, &size2);
  spring2_reader *reader = NULL;
  spring2_record mate1;
  spring2_record mate2;
  fastq_cursor cursor1;
  fastq_cursor cursor2;
  line_view lines1[4];
  line_view lines2[4];
  int count = 0;
  int status = SPRING2_OK;
  const spring2_reader_options options = {
      .lane = SPRING2_LANE_READS,
      .num_threads = 2,
  };

  CHECK(source1 != NULL && source2 != NULL);
  if (source1 == NULL || source2 == NULL) {
    goto cleanup;
  }
  cursor1.position = source1;
  cursor1.end = source1 + size1;
  cursor2.position = source2;
  cursor2.end = source2 + size2;

  CHECK_STATUS(SPRING2_OK, spring2_reader_open(archive, &options, &reader));
  if (reader == NULL) {
    goto cleanup;
  }
  CHECK(spring2_reader_is_paired(reader) == 1);
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_next(reader, &mate1, NULL));

  while ((status = spring2_reader_next(reader, &mate1, &mate2)) == SPRING2_OK) {
    if (!next_fastq_record(&cursor1, lines1) ||
        !next_fastq_record(&cursor2, lines2)) {
      FAIL("archive has more pairs than the source FASTQ files");
      break;
    }
    CHECK(record_matches(&mate1, lines1));
    CHECK(record_matches(&mate2, lines2));
    ++count;
  }
  CHECK_STATUS(SPRING2_END, status);
  CHECK(count > 0);
  CHECK_STATUS(SPRING2_OK, spring2_reader_verify(reader));

cleanup:
  spring2_reader_close(reader);
  free(source1);
  free(source2);
  free(path1);
  free(path2);
  free(archive);
}

typedef struct lane_expectation {
  int lane;
  int paired;
} lane_expectation;

/* Reads one lane to its end and returns the number of records (or -1). */
static int drain_lane(int *failures, const char *archive,
                      lane_expectation expected) {
  spring2_reader *reader = NULL;
  spring2_record mate1;
  spring2_record mate2;
  int count = 0;
  int status = SPRING2_OK;
  const spring2_reader_options options = {
      .lane = expected.lane,
      .num_threads = 1,
  };

  if (spring2_reader_open(archive, &options, &reader) != SPRING2_OK) {
    if (fputs("open lane ", stderr) == EOF || write_int(expected.lane) == EOF ||
        fputs(" failed: ", stderr) == EOF ||
        fputs(spring2_last_error(), stderr) == EOF ||
        fputc('\n', stderr) == EOF) {
      ++*failures;
    }
    return -1;
  }
  CHECK(spring2_reader_is_paired(reader) == expected.paired);
  while ((status = spring2_reader_next(
              reader, &mate1, expected.paired ? &mate2 : NULL)) == SPRING2_OK) {
    CHECK(mate1.id_length > 0 && mate1.sequence_length > 0);
    ++count;
  }
  CHECK_STATUS(SPRING2_END, status);
  status = spring2_reader_verify(reader);
  CHECK(status == SPRING2_OK || status == SPRING2_SKIPPED);
  spring2_reader_close(reader);
  return count;
}

static void test_grouped_lanes(int *failures, const char *mint_dir) {
  /* fixture_11: R1/R2 plus R3 and I1 (sc-atac). */
  char *archive = join_path(mint_dir, "1.4.0/sc_atac.sp");
  const lane_expectation reads_lane = {SPRING2_LANE_READS, 1};
  const lane_expectation read3_lane = {SPRING2_LANE_READ3, 0};
  const lane_expectation index_lane = {SPRING2_LANE_INDEX, 0};
  const int reads = drain_lane(failures, archive, reads_lane);
  const int read3 = drain_lane(failures, archive, read3_lane);
  const int index = drain_lane(failures, archive, index_lane);

  CHECK(reads > 0);
  CHECK(read3 == reads);
  CHECK(index == reads);
  free(archive);
}

static int equal_records(const spring2_record *left,
                         const spring2_record *right) {
  return left->id_length == right->id_length &&
         left->sequence_length == right->sequence_length &&
         left->quality_length == right->quality_length &&
         memcmp(left->id, right->id, left->id_length) == 0 &&
         memcmp(left->sequence, right->sequence, left->sequence_length) == 0 &&
         memcmp(left->quality, right->quality, left->quality_length) == 0;
}

static void test_range_reader(const char *archive, int *failures,
                              const char *mint_dir) {
  enum { RANGE_END = 5 };
  spring2_reader *full = NULL;
  spring2_reader *range = NULL;
  spring2_record expected;
  spring2_record actual;
  spring2_reader_options options = {
      .lane = SPRING2_LANE_READS,
      .num_threads = 1,
  };
  char *old_archive = join_path(mint_dir, "1.4.0/dna_se_fastq.sp");
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open_range(archive, &options, 0, 1, NULL));
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open_range(archive, NULL, 0, 1, &range));
  CHECK(range == NULL);
  options.num_threads = -1;
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open_range(archive, &options, 0, 1, &range));
  CHECK(range == NULL);
  options.num_threads = 1;
  options.lane = SPRING2_LANE_READ3;
  CHECK_STATUS(SPRING2_ERROR_UNSUPPORTED,
               spring2_reader_open_range(archive, &options, 0, 1, &range));
  CHECK(range == NULL);
  options.lane = SPRING2_LANE_INDEX;
  CHECK_STATUS(SPRING2_ERROR_UNSUPPORTED,
               spring2_reader_open_range(archive, &options, 0, 1, &range));
  CHECK(range == NULL);
  options.lane = SPRING2_LANE_READS;
  CHECK_STATUS(SPRING2_ERROR_UNSUPPORTED,
               spring2_reader_open_range(old_archive, &options, 0, 1, &range));
  CHECK(range == NULL);
  CHECK_STATUS(SPRING2_ERROR_INVALID_ARGUMENT,
               spring2_reader_open_range(archive, &options, 3, 2, &range));
  CHECK(range == NULL);
  CHECK_STATUS(
      SPRING2_ERROR_INVALID_ARGUMENT,
      spring2_reader_open_range(archive, &options, 0, UINT64_MAX, &range));
  CHECK(range == NULL);
  CHECK_STATUS(SPRING2_OK, spring2_reader_open(archive, &options, &full));
  CHECK_STATUS(SPRING2_OK, spring2_reader_open_range(archive, &options, 2,
                                                     RANGE_END, &range));
  if (full == NULL || range == NULL) {
    goto cleanup;
  }
  CHECK_STATUS(SPRING2_ERROR_STATE, spring2_reader_verify(range));
  for (int i = 0; i < RANGE_END; ++i) {
    CHECK_STATUS(SPRING2_OK, spring2_reader_next(full, &expected, NULL));
    if (i >= 2) {
      CHECK_STATUS(SPRING2_OK, spring2_reader_next(range, &actual, NULL));
      CHECK(equal_records(&expected, &actual));
    }
  }
  CHECK_STATUS(SPRING2_END, spring2_reader_next(range, &actual, NULL));
  CHECK_STATUS(SPRING2_SKIPPED, spring2_reader_verify(range));
  spring2_reader_close(range);
  range = NULL;
  CHECK_STATUS(SPRING2_OK,
               spring2_reader_open_range(archive, &options, 0, 0, &range));
  if (range != NULL) {
    CHECK_STATUS(SPRING2_END, spring2_reader_next(range, &actual, NULL));
    CHECK_STATUS(SPRING2_SKIPPED, spring2_reader_verify(range));
  }
cleanup:
  spring2_reader_close(full);
  spring2_reader_close(range);
  free(old_archive);
}

static void test_grouped_range_reader(int *failures, const char *archive) {
  enum { RANGE_END = 5 };
  const lane_expectation lanes[] = {
      {SPRING2_LANE_READS, 1},
      {SPRING2_LANE_READ3, 0},
      {SPRING2_LANE_INDEX, 0},
  };
  for (size_t lane = 0; lane < sizeof(lanes) / sizeof(lanes[0]); ++lane) {
    spring2_reader *full = NULL;
    spring2_reader *range = NULL;
    spring2_record expected;
    spring2_record expected_mate;
    spring2_record actual;
    spring2_record actual_mate;
    const spring2_reader_options options = {
        .lane = lanes[lane].lane,
        .num_threads = 1,
    };
    CHECK_STATUS(SPRING2_OK, spring2_reader_open(archive, &options, &full));
    CHECK_STATUS(SPRING2_OK, spring2_reader_open_range(archive, &options, 2,
                                                       RANGE_END, &range));
    if (full != NULL && range != NULL) {
      CHECK(spring2_reader_is_paired(range) == lanes[lane].paired);
      for (int i = 0; i < RANGE_END; ++i) {
        CHECK_STATUS(
            SPRING2_OK,
            spring2_reader_next(full, &expected,
                                lanes[lane].paired ? &expected_mate : NULL));
        if (i >= 2) {
          CHECK_STATUS(
              SPRING2_OK,
              spring2_reader_next(range, &actual,
                                  lanes[lane].paired ? &actual_mate : NULL));
          CHECK(equal_records(&expected, &actual));
          if (lanes[lane].paired) {
            CHECK(equal_records(&expected_mate, &actual_mate));
          }
        }
      }
      CHECK_STATUS(SPRING2_END, spring2_reader_next(
                                    range, &actual,
                                    lanes[lane].paired ? &actual_mate : NULL));
      CHECK_STATUS(SPRING2_SKIPPED, spring2_reader_verify(range));
    }
    spring2_reader_close(full);
    spring2_reader_close(range);
  }
}

static void test_json_documents(int *failures, const char *mint_dir) {
  char *archive = join_path(mint_dir, "1.4.0/dna_se_fastq.sp");
  char *grouped = join_path(mint_dir, "1.4.0/sc_atac.sp");
  char *json = NULL;
  char *grouped_json = NULL;

  CHECK_STATUS(SPRING2_OK, spring2_archive_info_json(archive, &json));
  CHECK(contains(json, "\"command\": \"preview\""));
  CHECK(contains(json, "\"layout\": \"standard\""));
  CHECK_STATUS(SPRING2_OK, spring2_archive_info_json(grouped, &grouped_json));
  CHECK(contains(grouped_json, "\"layout\": \"grouped\""));
  CHECK(contains(json, "\"layout\": \"standard\""));
  spring2_string_free(grouped_json);
  CHECK(contains(json, "\"command\": \"preview\""));
  spring2_string_free(json);
  json = NULL;

  CHECK_STATUS(SPRING2_OK, spring2_archive_verify_json(archive, &json));
  CHECK(contains(json, "\"command\": \"audit\""));
  CHECK(contains(json, "\"status\": \"verified\""));
  spring2_string_free(json);

  /* The report is optional. */
  CHECK_STATUS(SPRING2_OK, spring2_archive_verify_json(archive, NULL));

  free(archive);
  free(grouped);
}

typedef struct test_paths {
  const char *mint_dir;
  const char *scratch;
} test_paths;

static void test_corrupt_archive(int *failures, test_paths paths) {
  enum {
    TAR_HEADER_BYTES = 512,
    CORRUPT_PAYLOAD_OFFSET = 8,
    MIN_ARCHIVE_BYTES = 2 * TAR_HEADER_BYTES,
  };
  char *archive = join_path(paths.mint_dir, "1.4.0/dna_se_fastq.sp");
  size_t size = 0;
  char *bytes = read_file(archive, &size);
  FILE *out = NULL;
  char *json = NULL;
  spring2_reader *reader = NULL;
  const spring2_reader_options options = {
      .lane = SPRING2_LANE_READS,
      .num_threads = 1,
  };

  CHECK(bytes != NULL && size > MIN_ARCHIVE_BYTES);
  if (bytes == NULL || size <= MIN_ARCHIVE_BYTES) {
    goto cleanup;
  }
  /* Flip a byte inside the first member payload (cp.bin). */
  bytes[TAR_HEADER_BYTES + CORRUPT_PAYLOAD_OFFSET] =
      (char)(bytes[TAR_HEADER_BYTES + CORRUPT_PAYLOAD_OFFSET] == 'X' ? 'Y'
                                                                     : 'X');
  out = open_binary_output_cloexec(paths.scratch);
  CHECK(out != NULL);
  if (out == NULL) {
    goto cleanup;
  }
  CHECK(fwrite(bytes, 1, size, out) == size);
  CHECK(fclose(out) == 0);

  CHECK_STATUS(SPRING2_ERROR_INTEGRITY,
               spring2_archive_verify_json(paths.scratch, &json));
  CHECK(contains(json, "\"status\": \"failed\""));
  spring2_string_free(json);

  /* Opening checks the container manifest and refuses the damaged archive. */
  CHECK(spring2_reader_open(paths.scratch, &options, &reader) < 0);
  CHECK(reader == NULL);
  CHECK(spring2_last_error()[0] != '\0');

cleanup:
  free(bytes);
  free(archive);
}

int main(int argc, char **argv) {
  enum { EXPECTED_ARGC = 6, GROUPED_ARCHIVE_ARG = 5 };
  int failures = 0;
  test_paths paths;
  if (argc != EXPECTED_ARGC) {
    if (fputs("usage: ", stderr) == EOF || fputs(argv[0], stderr) == EOF ||
        fputs(" <data dir> <mint dir> <scratch file> <range archive>"
              " <grouped range archive>\n",
              stderr) == EOF) {
      return 1;
    }
    return 2;
  }
  test_versions_and_statuses(&failures);
  test_argument_and_file_errors(&failures, argv[1], argv[2]);
  test_single_end_stream(&failures, argv[1], argv[2]);
  test_paired_stream(&failures, argv[1], argv[2]);
  test_grouped_lanes(&failures, argv[2]);
  test_range_reader(argv[4], &failures, argv[2]);
  test_grouped_range_reader(&failures, argv[GROUPED_ARCHIVE_ARG]);
  test_json_documents(&failures, argv[2]);
  paths.mint_dir = argv[2];
  paths.scratch = argv[3];
  test_corrupt_archive(&failures, paths);

  if (failures != 0) {
    if (write_int(failures) == EOF ||
        fputs(" check(s) failed\n", stderr) == EOF) {
      return 1;
    }
    return 1;
  }
  if (printf("capi-tests: all checks passed (libspring2 %s, API %d)\n",
             spring2_version(), spring2_api_version()) < 0) {
    return 1;
  }
  return 0;
}
