// Minimal JSON document model for benchmark results and reports.

#include "json.h"

#include "json_writer.h"
#include "stream_modes.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace test_support {

namespace fs = std::filesystem;
using spring::json_writer;

struct JsonAccess {
  static void write(json_writer &writer, const Json &node) {
    std::visit([&writer](const auto &value) { emit(writer, value); },
               node.data_);
  }

  static void emit(json_writer &writer, std::nullptr_t) { writer.null_value(); }

  static void emit(json_writer &writer, const Json::Array &items) {
    writer.begin_array();
    for (const Json &item : items) {
      write(writer, item);
    }
    writer.end_array();
  }

  static void emit(json_writer &writer, const Json::Object &object) {
    std::vector<std::size_t> order(object.keys.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::sort(order, [&object](auto left, auto right) {
      return object.keys.at(left) < object.keys.at(right);
    });
    writer.begin_object();
    for (const std::size_t index : order) {
      writer.key(object.keys.at(index));
      write(writer, object.values.at(index));
    }
    writer.end_object();
  }

  template <typename T> static void emit(json_writer &writer, const T &value) {
    writer.value(value);
  }
};

namespace {

constexpr int kHexLetterOffset = 10;
constexpr std::uint32_t kUtf8AsciiLimit = 0x80U;
constexpr std::uint32_t kUtf8TwoByteLimit = 0x800U;
constexpr std::uint32_t kSupplementaryPlane = 0x10000U;
constexpr std::uint32_t kUtf8TwoBytePrefix = 0xc0U;
constexpr std::uint32_t kUtf8ThreeBytePrefix = 0xe0U;
constexpr std::uint32_t kUtf8FourBytePrefix = 0xf0U;
constexpr std::uint32_t kUtf8ContinuationPrefix = 0x80U;
constexpr std::uint32_t kUtf8ContinuationMask = 0x3fU;
constexpr unsigned int kUtf8BitsPerContinuation = 6U;
constexpr unsigned int kUtf8TwoContinuationBits = 12U;
constexpr unsigned int kUtf8ThreeContinuationBits = 18U;
constexpr std::uint32_t kHighSurrogateFirst = 0xd800U;
constexpr std::uint32_t kHighSurrogateLast = 0xdbffU;
constexpr std::uint32_t kLowSurrogateFirst = 0xdc00U;
constexpr std::uint32_t kLowSurrogateLast = 0xdfffU;
constexpr unsigned int kSurrogatePayloadBits = 10U;

class Parser {
public:
  explicit Parser(std::string_view text) : text_(text) {}

  auto document() -> Json {
    Json result = value();
    skip_space();
    if (position_ != text_.size()) {
      fail();
    }
    return result;
  }

private:
  [[noreturn]] static void fail() {
    throw std::runtime_error("Malformed JSON.");
  }

  void skip_space() {
    while (position_ < text_.size() &&
           std::isspace(static_cast<unsigned char>(text_.at(position_))) != 0) {
      ++position_;
    }
  }

  auto consume(char expected) -> bool {
    skip_space();
    if (position_ < text_.size() && text_.at(position_) == expected) {
      ++position_;
      return true;
    }
    return false;
  }

  void expect(char expected) {
    if (!consume(expected)) {
      fail();
    }
  }

  auto literal(std::string_view word) -> bool {
    if (text_.substr(position_, word.size()) != word) {
      return false;
    }
    position_ += word.size();
    return true;
  }

  auto hex_quad() -> std::uint32_t {
    std::uint32_t code_point = 0;
    for (int index = 0; index < 4; ++index) {
      if (position_ >= text_.size()) {
        fail();
      }
      const auto digit = text_.at(position_++);
      code_point <<= 4U;
      if (digit >= '0' && digit <= '9') {
        code_point |= static_cast<std::uint32_t>(digit - '0');
      } else if (digit >= 'a' && digit <= 'f') {
        code_point |=
            static_cast<std::uint32_t>(digit - 'a' + kHexLetterOffset);
      } else if (digit >= 'A' && digit <= 'F') {
        code_point |=
            static_cast<std::uint32_t>(digit - 'A' + kHexLetterOffset);
      } else {
        fail();
      }
    }
    return code_point;
  }

  static void append_utf8(std::string &result, std::uint32_t point) {
    if (point < kUtf8AsciiLimit) {
      result += static_cast<char>(point);
    } else if (point < kUtf8TwoByteLimit) {
      result += static_cast<char>(kUtf8TwoBytePrefix |
                                  (point >> kUtf8BitsPerContinuation));
      result += static_cast<char>(kUtf8ContinuationPrefix |
                                  (point & kUtf8ContinuationMask));
    } else if (point < kSupplementaryPlane) {
      result += static_cast<char>(kUtf8ThreeBytePrefix |
                                  (point >> kUtf8TwoContinuationBits));
      result += static_cast<char>(
          kUtf8ContinuationPrefix |
          ((point >> kUtf8BitsPerContinuation) & kUtf8ContinuationMask));
      result += static_cast<char>(kUtf8ContinuationPrefix |
                                  (point & kUtf8ContinuationMask));
    } else {
      result += static_cast<char>(kUtf8FourBytePrefix |
                                  (point >> kUtf8ThreeContinuationBits));
      result += static_cast<char>(
          kUtf8ContinuationPrefix |
          ((point >> kUtf8TwoContinuationBits) & kUtf8ContinuationMask));
      result += static_cast<char>(
          kUtf8ContinuationPrefix |
          ((point >> kUtf8BitsPerContinuation) & kUtf8ContinuationMask));
      result += static_cast<char>(kUtf8ContinuationPrefix |
                                  (point & kUtf8ContinuationMask));
    }
  }

  auto string() -> std::string {
    expect('"');
    std::string result;
    while (position_ < text_.size() && text_.at(position_) != '"') {
      char current = text_.at(position_++);
      if (current == '\\') {
        if (position_ >= text_.size()) {
          fail();
        }
        current = text_.at(position_++);
        if (current == 'u') {
          auto point = hex_quad();
          if (point >= kHighSurrogateFirst && point <= kHighSurrogateLast) {
            if (text_.substr(position_, 2) != "\\u") {
              fail();
            }
            position_ += 2;
            const auto low = hex_quad();
            if (low < kLowSurrogateFirst || low > kLowSurrogateLast) {
              fail();
            }
            point = kSupplementaryPlane +
                    ((point - kHighSurrogateFirst) << kSurrogatePayloadBits) +
                    low - kLowSurrogateFirst;
          } else if (point >= kLowSurrogateFirst &&
                     point <= kLowSurrogateLast) {
            fail();
          }
          append_utf8(result, point);
          continue;
        }
        if (current == 'b') {
          current = '\b';
        } else if (current == 'f') {
          current = '\f';
        } else if (current == 'n') {
          current = '\n';
        } else if (current == 't') {
          current = '\t';
        } else if (current == 'r') {
          current = '\r';
        } else if (current != '"' && current != '\\' && current != '/') {
          fail();
        }
      }
      result += current;
    }
    expect('"');
    return result;
  }

  auto number() -> Json {
    const std::size_t begin = position_;
    while (position_ < text_.size() &&
           std::string_view("+-.eE0123456789").find(text_.at(position_)) !=
               std::string_view::npos) {
      ++position_;
    }
    const std::string token(text_.substr(begin, position_ - begin));
    if (token.empty()) {
      fail();
    }
    if (token.find_first_of(".eE") == std::string::npos) {
      if (token.front() == '-') {
        return Json(static_cast<std::int64_t>(std::stoll(token)));
      }
      const auto integer = static_cast<std::uint64_t>(std::stoull(token));
      if (integer <= static_cast<std::uint64_t>(
                         std::numeric_limits<std::int64_t>::max())) {
        return Json(static_cast<std::int64_t>(integer));
      }
      return Json(integer);
    }
    return Json(std::stod(token));
  }

  auto value() -> Json {
    skip_space();
    if (position_ >= text_.size()) {
      fail();
    }
    if (text_.at(position_) == '"') {
      return Json(string());
    }
    if (consume('[')) {
      Json::Array items;
      if (!consume(']')) {
        while (true) {
          items.push_back(value());
          if (!consume(',')) {
            break;
          }
        }
        expect(']');
      }
      return Json(std::move(items));
    }
    if (consume('{')) {
      Json result = Json::object();
      if (!consume('}')) {
        while (true) {
          skip_space();
          const std::string key = string();
          expect(':');
          result.set(key, value());
          if (!consume(',')) {
            break;
          }
        }
        expect('}');
      }
      return result;
    }
    if (literal("true")) {
      return Json(true);
    }
    if (literal("false")) {
      return Json(false);
    }
    if (literal("null")) {
      return {};
    }
    return number();
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

} // namespace

auto Json::object() -> Json {
  Json result;
  result.data_ = Object{};
  return result;
}

auto Json::parse(std::string_view text) -> Json {
  return Parser(text).document();
}

auto Json::set(const std::string &key, Json value) -> Json & {
  auto &fields = std::get<Object>(data_);
  const auto found = std::ranges::find(fields.keys, key);
  if (found == fields.keys.end()) {
    fields.keys.push_back(key);
    fields.values.push_back(std::move(value));
  } else {
    fields.values.at(static_cast<std::size_t>(found - fields.keys.begin())) =
        std::move(value);
  }
  return *this;
}

auto Json::erase(const std::string &key) -> bool {
  auto &fields = std::get<Object>(data_);
  const auto found = std::ranges::find(fields.keys, key);
  if (found == fields.keys.end()) {
    return false;
  }
  const auto index = static_cast<std::size_t>(found - fields.keys.begin());
  fields.keys.erase(found);
  fields.values.erase(fields.values.begin() +
                      static_cast<std::ptrdiff_t>(index));
  return true;
}

auto Json::find(const std::string &key) const -> const Json * {
  const auto &fields = std::get<Object>(data_);
  const auto found = std::ranges::find(fields.keys, key);
  return found == fields.keys.end()
             ? nullptr
             : &fields.values.at(
                   static_cast<std::size_t>(found - fields.keys.begin()));
}

auto Json::at(const std::string &key) const -> const Json & {
  const auto *value = find(key);
  if (value == nullptr) {
    throw std::runtime_error("Missing JSON field: " + key);
  }
  return *value;
}

auto Json::items() -> Array & { return std::get<Array>(data_); }

auto Json::items() const -> const Array & { return std::get<Array>(data_); }

auto Json::number() const -> double {
  if (const auto *integral = std::get_if<std::int64_t>(&data_)) {
    return static_cast<double>(*integral);
  }
  if (const auto *integral = std::get_if<std::uint64_t>(&data_)) {
    return static_cast<double>(*integral);
  }
  return std::get<double>(data_);
}

auto Json::integer() const -> std::int64_t {
  if (const auto *integral = std::get_if<std::uint64_t>(&data_)) {
    if (*integral >
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
      throw std::out_of_range("JSON integer exceeds the signed range.");
    }
    return static_cast<std::int64_t>(*integral);
  }
  return std::get<std::int64_t>(data_);
}

auto Json::string() const -> const std::string & {
  return std::get<std::string>(data_);
}

auto Json::boolean() const -> bool { return std::get<bool>(data_); }

auto Json::is_null() const -> bool {
  return std::holds_alternative<std::nullptr_t>(data_);
}

auto Json::is_array() const -> bool {
  return std::holds_alternative<Array>(data_);
}

auto Json::is_object() const -> bool {
  return std::holds_alternative<Object>(data_);
}

auto Json::is_string() const -> bool {
  return std::holds_alternative<std::string>(data_);
}

auto Json::dump(int precision) const -> std::string {
  std::ostringstream out;
  json_writer writer(out, precision);
  JsonAccess::write(writer, *this);
  writer.finish();
  return out.str();
}

void Json::save(const fs::path &path, int precision) const {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, spring::binary_open_mode(std::ios::trunc));
  json_writer writer(out, precision);
  JsonAccess::write(writer, *this);
  writer.finish();
  if (!out) {
    throw std::runtime_error("Cannot write " + path.string());
  }
}

} // namespace test_support
