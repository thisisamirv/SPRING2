// Minimal streaming JSON writer for machine-readable CLI output.
//
// Produces deterministic, pretty-printed, always-valid JSON: strings are
// escaped, invalid UTF-8 bytes become U+FFFD, non-finite numbers become null,
// and structural misuse (value without key, unbalanced containers) throws.

#ifndef SPRING_JSON_WRITER_H_
#define SPRING_JSON_WRITER_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <ios>
#include <locale>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace spring {

class json_writer {
public:
  explicit json_writer(std::ostream &out, int precision = 12)
      : out_(out.rdbuf()), precision_(precision) {}

  void begin_object() {
    begin_value();
    out_ << '{';
    frames_.push_back({.is_object = true, .count = 0});
  }

  void end_object() { end_container('}', /*expect_object=*/true); }

  void begin_array() {
    begin_value();
    out_ << '[';
    frames_.push_back({.is_object = false, .count = 0});
  }

  void end_array() { end_container(']', /*expect_object=*/false); }

  // Names the next value; only valid directly inside an object.
  void key(std::string_view name) {
    if (frames_.empty() || !frames_.back().is_object || pending_key_) {
      throw std::logic_error("JSON key outside an object or after a key.");
    }
    separator(frames_.back());
    write_string(name);
    out_ << ": ";
    pending_key_ = true;
  }

  template <typename T> void value(const T &item) {
    if constexpr (std::is_same_v<T, bool>) {
      begin_value();
      out_ << (item ? "true" : "false");
    } else if constexpr (std::is_integral_v<T>) {
      begin_value();
      out_ << std::to_string(item);
    } else if constexpr (std::is_floating_point_v<T>) {
      write_double(static_cast<double>(item));
    } else {
      begin_value();
      write_string(std::string_view(item));
    }
  }

  void null_value() {
    begin_value();
    out_ << "null";
  }

  template <typename T> void field(std::string_view name, const T &item) {
    key(name);
    value(item);
  }

  void field_null(std::string_view name) {
    key(name);
    null_value();
  }

  // Ends the document with a newline; throws if containers are unbalanced.
  void finish() {
    if (!frames_.empty() || pending_key_ || !root_written_) {
      throw std::logic_error("JSON document is incomplete.");
    }
    out_ << '\n';
    out_.flush();
  }

private:
  struct frame {
    bool is_object;
    std::size_t count;
  };

  static constexpr std::size_t kIndentWidth = 2;
  static constexpr uint32_t kMaxCodePoint = 0x10FFFFU;
  static constexpr uint32_t kSurrogateFirst = 0xD800U;
  static constexpr uint32_t kSurrogateLast = 0xDFFFU;

  void newline() {
    out_ << '\n' << std::string(kIndentWidth * frames_.size(), ' ');
  }

  void separator(frame &top) {
    if (top.count > 0) {
      out_ << ',';
    }
    ++top.count;
    newline();
  }

  void begin_value() {
    if (frames_.empty()) {
      if (root_written_) {
        throw std::logic_error("JSON document already has a root value.");
      }
      root_written_ = true;
      return;
    }
    frame &top = frames_.back();
    if (top.is_object) {
      if (!pending_key_) {
        throw std::logic_error("JSON object value needs a key.");
      }
      pending_key_ = false;
      return;
    }
    separator(top);
  }

  void end_container(char closing, bool expect_object) {
    if (frames_.empty() || frames_.back().is_object != expect_object ||
        pending_key_) {
      throw std::logic_error("Unbalanced JSON container.");
    }
    const bool had_members = frames_.back().count > 0;
    frames_.pop_back();
    if (had_members) {
      newline();
    }
    out_ << closing;
  }

  void write_double(double number) {
    begin_value();
    if (!std::isfinite(number)) {
      out_ << "null";
      return;
    }
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(precision_) << number;
    out_ << text.str();
  }

  struct utf8_form {
    uint32_t lead_mask;
    uint32_t lead_bits;
    uint32_t payload_mask;
    std::size_t length;
    uint32_t minimum;
  };

  static constexpr uint32_t kAsciiLimit = 0x80U;
  static constexpr uint32_t kControlLimit = 0x20U;
  static constexpr uint32_t kContinuationMask = 0xC0U;
  static constexpr uint32_t kContinuationBits = 0x80U;
  static constexpr uint32_t kContinuationPayload = 0x3FU;
  static constexpr uint32_t kContinuationShift = 6U;
  static constexpr uint32_t kReplacementCharacter = 0xFFFDU;
  static constexpr uint32_t kSupplementaryPlaneStart = 0x10000U;
  static constexpr std::array<utf8_form, 3> kUtf8Forms{
      {
          {
              .lead_mask = 0xE0U,
              .lead_bits = 0xC0U,
              .payload_mask = 0x1FU,
              .length = 2,
              .minimum = 0x80U,
          },
          {
              .lead_mask = 0xF0U,
              .lead_bits = 0xE0U,
              .payload_mask = 0x0FU,
              .length = 3,
              .minimum = 0x800U,
          },
          {
              .lead_mask = 0xF8U,
              .lead_bits = 0xF0U,
              .payload_mask = 0x07U,
              .length = 4,
              .minimum = kSupplementaryPlaneStart,
          },
      },
  };

  // Length of the valid UTF-8 sequence starting at pos, or 0 when invalid
  // (bad lead byte, truncated, bad continuation, overlong, surrogate, range).
  [[nodiscard]] static auto utf8_sequence_length(std::string_view text,
                                                 std::size_t pos)
      -> std::size_t {
    const auto lead =
        static_cast<uint32_t>(static_cast<unsigned char>(text.at(pos)));
    if (lead < kAsciiLimit) {
      return 1;
    }
    const utf8_form *form = nullptr;
    for (const utf8_form &candidate : kUtf8Forms) {
      if ((lead & candidate.lead_mask) == candidate.lead_bits) {
        form = &candidate;
        break;
      }
    }
    if (form == nullptr || pos + form->length > text.size()) {
      return 0;
    }
    uint32_t code_point = lead & form->payload_mask;
    for (std::size_t offset = 1; offset < form->length; ++offset) {
      const auto next = static_cast<uint32_t>(
          static_cast<unsigned char>(text.at(pos + offset)));
      if ((next & kContinuationMask) != kContinuationBits) {
        return 0;
      }
      code_point =
          (code_point << kContinuationShift) | (next & kContinuationPayload);
    }
    if (code_point < form->minimum || code_point > kMaxCodePoint ||
        (code_point >= kSurrogateFirst && code_point <= kSurrogateLast)) {
      return 0;
    }
    return form->length;
  }

  void write_unicode_escape(uint32_t code_unit) {
    static constexpr std::string_view kHex = "0123456789abcdef";
    static constexpr std::size_t kUnicodeEscapeLength = 6;
    static constexpr std::size_t kHexPrefixLength = 2;
    static constexpr std::size_t kBitsPerHexDigit = 4;
    std::array<char, kUnicodeEscapeLength> escape{
        '\\', 'u', '0', '0', '0', '0',
    };
    for (std::size_t index = kHexPrefixLength; index < escape.size(); ++index) {
      const auto shift = (escape.size() - index - 1) * kBitsPerHexDigit;
      escape.at(index) = kHex.at((code_unit >> shift) & (kHex.size() - 1));
    }
    out_.write(escape.data(), static_cast<std::streamsize>(escape.size()));
  }

  void write_string(std::string_view text) {
    out_ << '"';
    std::size_t pos = 0;
    while (pos < text.size()) {
      const char current = text.at(pos);
      const auto byte =
          static_cast<uint32_t>(static_cast<unsigned char>(current));
      if (byte < kAsciiLimit) {
        ++pos;
        switch (current) {
        case '"':
          out_ << "\\\"";
          break;
        case '\\':
          out_ << "\\\\";
          break;
        case '\b':
          out_ << "\\b";
          break;
        case '\f':
          out_ << "\\f";
          break;
        case '\n':
          out_ << "\\n";
          break;
        case '\r':
          out_ << "\\r";
          break;
        case '\t':
          out_ << "\\t";
          break;
        default:
          if (byte < kControlLimit) {
            write_unicode_escape(byte);
          } else {
            out_ << current;
          }
        }
        continue;
      }
      const std::size_t length = utf8_sequence_length(text, pos);
      if (length == 0) {
        // Not valid UTF-8 (e.g. a legacy-encoded filename): keep JSON valid.
        write_unicode_escape(kReplacementCharacter);
        ++pos;
        continue;
      }
      out_ << text.substr(pos, length);
      pos += length;
    }
    out_ << '"';
  }

  // Shares the caller's stream buffer instead of holding a reference member.
  std::ostream out_;
  int precision_;
  std::vector<frame> frames_;
  bool pending_key_ = false;
  bool root_written_ = false;
};

} // namespace spring

#endif // SPRING_JSON_WRITER_H_
