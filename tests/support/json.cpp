// Minimal JSON document model for benchmark results and reports.

#include "json.h"

#include "json_writer.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <numeric>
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
    throw std::runtime_error("Malformed benchmark result JSON.");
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

  // The documents read here are our own, so only ASCII escapes occur.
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
        if (current == 'n') {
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
      const auto number = static_cast<std::uint64_t>(std::stoull(token));
      if (number <= static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max())) {
        return {static_cast<std::int64_t>(number)};
      }
      return {number};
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
  auto &object = std::get<Object>(data_);
  const auto found = std::find(object.keys.begin(), object.keys.end(), key);
  if (found == object.keys.end()) {
    object.keys.push_back(key);
    object.values.push_back(std::move(value));
  } else {
    object.values[static_cast<std::size_t>(found - object.keys.begin())] =
        std::move(value);
  }
  return *this;
}

auto Json::at(const std::string &key) const -> const Json & {
  const auto &object = std::get<Object>(data_);
  const auto found = std::find(object.keys.begin(), object.keys.end(), key);
  if (found == object.keys.end()) {
    throw std::runtime_error("Missing JSON field: " + key);
  }
  return object.values[static_cast<std::size_t>(found - object.keys.begin())];
}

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
