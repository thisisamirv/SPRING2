// Records how an input text stream departs from its default form (line endings,
// FASTQ '+' lines, final terminator) and re-applies those departures to the
// canonical text SPRING2 writes during decompression.

#ifndef SPRING_TEXT_FORMAT_H_
#define SPRING_TEXT_FORMAT_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

// Line forms counted over the startup sample to choose each stream's defaults.
struct line_form_counts {
  uint64_t crlf = 0;
  uint64_t lf = 0;
  uint64_t bare_plus = 0;
  uint64_t repeated_plus = 0;

  [[nodiscard]] auto prefers_crlf() const -> bool { return crlf > lf; }
  [[nodiscard]] auto prefers_repeated_plus() const -> bool {
    return repeated_plus > bare_plus;
  }
};

// True when `plus` (without terminator) is '+' followed by the ID of `header`.
auto plus_repeats_header(std::string_view plus, std::string_view header)
    -> bool;

// Drop the original-text checksum when a retained field is deliberately
// changed.
auto text_format_without_checksum(std::string bytes) -> std::string;

class text_format_recorder {
public:
  // `keep_plus_text` must be false when IDs are stripped, so that free-form '+'
  // line text cannot carry them into the archive.
  void configure(bool default_crlf, bool default_plus_repeats_id,
                 bool keep_plus_text);

  // `line` is exactly what getline returned, so it keeps any trailing '\r'.
  // `terminated` is false for a final line without '\n'.
  void note_line(std::string_view line, bool terminated);

  // Describes the line passed to the latest note_line call, without its '\r'.
  void note_plus_line(std::string_view plus, std::string_view header);

  // The latest line is an empty line after the last FASTQ record.
  void note_trailing_blank_line() { trailing_blank_line_ = true; }

  // False when the default form alone reproduces the stream.
  [[nodiscard]] auto has_exceptions() const -> bool;

  // `include_checksum` stores a CRC-32 of the original bytes; only meaningful
  // when decompression is expected to reproduce them.
  [[nodiscard]] auto serialize(bool include_checksum) const
      -> std::vector<char>;

private:
  bool default_crlf_ = false;
  bool default_plus_repeats_id_ = false;
  bool keep_plus_text_ = true;
  bool trailing_blank_line_ = false;
  uint8_t final_terminator_ = 0;
  uint32_t checksum_ = 0;
  uint64_t line_count_ = 0;
  // Line-ending exceptions as (gap, length) runs; the last run is still open.
  std::string runs_;
  uint64_t run_count_ = 0;
  uint64_t run_start_ = 0;
  uint64_t run_length_ = 0;
  uint64_t previous_run_end_ = 0;
  std::string plus_entries_;
  uint64_t plus_count_ = 0;
  uint64_t previous_plus_line_ = 0;
};

class text_format_restorer {
public:
  text_format_restorer(std::string bytes, bool default_crlf,
                       bool default_plus_repeats_id);

  // Rewrites the next whole records of canonical output into the original form.
  [[nodiscard]] auto restore(std::string_view canonical) -> std::string;

  // True when every recorded line was produced and any stored checksum agrees.
  [[nodiscard]] auto matches_original() const -> bool;

private:
  [[nodiscard]] auto read_byte(std::size_t &cursor) const -> uint8_t;
  [[nodiscard]] auto read_varint(std::size_t &cursor) const -> uint64_t;
  [[nodiscard]] auto read_fixed(std::size_t &cursor, unsigned width) const
      -> uint64_t;
  void load_run();
  void load_plus_entry();
  void append_line(std::string &out, std::string_view content);

  std::string bytes_;
  bool default_crlf_ = false;
  bool default_plus_repeats_id_ = false;
  bool has_checksum_ = false;
  bool trailing_blank_line_ = false;
  uint8_t final_terminator_ = 0;
  uint32_t expected_checksum_ = 0;
  uint32_t checksum_ = 0;
  uint64_t expected_lines_ = 0;
  uint64_t line_ = 0;

  std::size_t run_cursor_ = 0;
  uint64_t runs_left_ = 0;
  uint64_t run_start_ = 0;
  uint64_t run_end_ = 0;

  std::size_t plus_cursor_ = 0;
  uint64_t plus_left_ = 0;
  uint64_t plus_line_ = 0;
  bool plus_pending_ = false;
  bool plus_has_text_ = false;
  std::size_t plus_text_start_ = 0;
  std::size_t plus_text_size_ = 0;
};

} // namespace spring

#endif // SPRING_TEXT_FORMAT_H_
