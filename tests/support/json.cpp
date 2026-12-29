// Minimal JSON document model for benchmark results and reports.

#include "json.h"

#include "json_writer.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>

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
    std::sort(order.begin(), order.end(), [&object](auto left, auto right) {
      return object.keys[left] < object.keys[right];
    });
    writer.begin_object();
    for (const std::size_t index : order) {
      writer.key(object.keys[index]);
      write(writer, object.values[index]);
    }
    writer.end_object();
  }

  template <typename T> static void emit(json_writer &writer, const T &value) {
    writer.value(value);
  }
};

namespace {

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
           std::isspace(static_cast<unsigned char>(text_[position_])) != 0) {
      ++position_;
    }
  }

  auto consume(char expected) -> bool {
    skip_space();
    if (position_ < text_.size() && text_[position_] == expected) {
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
      const auto digit = text_[position_++];
      code_point <<= 4U;
      if (digit >= '0' && digit <= '9') {
        code_point |= static_cast<std::uint32_t>(digit - '0');
      } else if (digit >= 'a' && digit <= 'f') {
        code_point |= static_cast<std::uint32_t>(digit - 'a' + 10);
      } else if (digit >= 'A' && digit <= 'F') {
        code_point |= static_cast<std::uint32_t>(digit - 'A' + 10);
      } else {
        fail();
      }
    }
    return code_point;
  }

  static void append_utf8(std::string &result, std::uint32_t point) {
    if (point < 0x80U) {
      result += static_cast<char>(point);
    } else if (point < 0x800U) {
      result += static_cast<char>(0xc0U | (point >> 6U));
      result += static_cast<char>(0x80U | (point & 0x3fU));
    } else if (point < 0x10000U) {
      result += static_cast<char>(0xe0U | (point >> 12U));
      result += static_cast<char>(0x80U | ((point >> 6U) & 0x3fU));
      result += static_cast<char>(0x80U | (point & 0x3fU));
    } else {
      result += static_cast<char>(0xf0U | (point >> 18U));
      result += static_cast<char>(0x80U | ((point >> 12U) & 0x3fU));
      result += static_cast<char>(0x80U | ((point >> 6U) & 0x3fU));
      result += static_cast<char>(0x80U | (point & 0x3fU));
    }
  }

  auto string() -> std::string {
    expect('"');
    std::string result;
    while (position_ < text_.size() && text_[position_] != '"') {
      char current = text_[position_++];
      if (current == '\\') {
        if (position_ >= text_.size()) {
          fail();
        }
        current = text_[position_++];
        if (current == 'u') {
          auto point = hex_quad();
          if (point >= 0xd800U && point <= 0xdbffU) {
            if (text_.substr(position_, 2) != "\\u") {
              fail();
            }
            position_ += 2;
            const auto low = hex_quad();
            if (low < 0xdc00U || low > 0xdfffU) {
              fail();
            }
            point = 0x10000U + ((point - 0xd800U) << 10U) + low - 0xdc00U;
          } else if (point >= 0xdc00U && point <= 0xdfffU) {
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
           std::string_view("+-.eE0123456789").find(text_[position_]) !=
               std::string_view::npos) {
      ++position_;
    }
    const std::string token(text_.substr(begin, position_ - begin));
    if (token.empty()) {
      fail();
    }
    if (token.find_first_of(".eE") == std::string::npos) {
      if (token.front() == '-') {
        return {static_cast<std::int64_t>(std::stoll(token))};
      }
      const auto integer = static_cast<std::uint64_t>(std::stoull(token));
      if (integer <= static_cast<std::uint64_t>(
                         std::numeric_limits<std::int64_t>::max())) {
        return {static_cast<std::int64_t>(integer)};
      }
      return {integer};
    }
    return {std::stod(token)};
  }

  auto value() -> Json {
    skip_space();
    if (position_ >= text_.size()) {
      fail();
    }
    if (text_[position_] == '"') {
      return {string()};
    }
    if (consume('[')) {
      Json::Array items;
      if (!consume(']')) {
        do {
          items.push_back(value());
        } while (consume(','));
        expect(']');
      }
      return {std::move(items)};
    }
    if (consume('{')) {
      Json result = Json::object();
      if (!consume('}')) {
        do {
          skip_space();
          const std::string key = string();
          expect(':');
          result.set(key, value());
        } while (consume(','));
        expect('}');
      }
      return result;
    }
    if (literal("true")) {
      return {true};
    }
    if (literal("false")) {
      return {false};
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
  const auto found = std::find(fields.keys.begin(), fields.keys.end(), key);
  if (found == fields.keys.end()) {
    fields.keys.push_back(key);
    fields.values.push_back(std::move(value));
  } else {
    fields.values[static_cast<std::size_t>(found - fields.keys.begin())] =
        std::move(value);
  }
  return *this;
}

auto Json::erase(const std::string &key) -> bool {
  auto &fields = std::get<Object>(data_);
  const auto found = std::find(fields.keys.begin(), fields.keys.end(), key);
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
  const auto found = std::find(fields.keys.begin(), fields.keys.end(), key);
  return found == fields.keys.end() ? nullptr
                                    : &fields.values[static_cast<std::size_t>(
                                          found - fields.keys.begin())];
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
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  json_writer writer(out, precision);
  JsonAccess::write(writer, *this);
  writer.finish();
  if (!out) {
    throw std::runtime_error("Cannot write " + path.string());
  }
}

} // namespace test_support
