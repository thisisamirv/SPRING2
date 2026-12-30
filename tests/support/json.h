#ifndef SPRING_TESTS_SUPPORT_JSON_H_
#define SPRING_TESTS_SUPPORT_JSON_H_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace test_support {

class Json {
public:
  using Array = std::vector<Json>;
  struct Object {
    std::vector<std::string> keys;
    std::vector<Json> values;
  };

  Json() = default;
  explicit Json(bool value) : data_(value) {}
  explicit Json(int value) : data_(static_cast<std::int64_t>(value)) {}
  explicit Json(std::int64_t value) : data_(value) {}
  explicit Json(std::uint64_t value) : data_(value) {}
  explicit Json(double value) : data_(value) {}
  explicit Json(const char *value) : data_(std::string(value)) {}
  explicit Json(std::string value) : data_(std::move(value)) {}
  explicit Json(Array value) : data_(std::move(value)) {}
  template <typename T> explicit Json(const std::optional<T> &value) {
    if (value) {
      *this = Json(*value);
    }
  }

  static auto object() -> Json;
  static auto parse(std::string_view text) -> Json;

  auto set(const std::string &key, Json value) -> Json &;
  template <typename T>
    requires(!std::same_as<std::remove_cvref_t<T>, Json> &&
             std::constructible_from<Json, T &&>)
  auto set(const std::string &key, T &&value) -> Json & {
    return set(key, Json(std::forward<T>(value)));
  }
  auto erase(const std::string &key) -> bool;
  [[nodiscard]] auto find(const std::string &key) const -> const Json *;
  [[nodiscard]] auto at(const std::string &key) const -> const Json &;
  [[nodiscard]] auto items() -> Array &;
  [[nodiscard]] auto items() const -> const Array &;
  [[nodiscard]] auto number() const -> double;
  [[nodiscard]] auto integer() const -> std::int64_t;
  [[nodiscard]] auto string() const -> const std::string &;
  [[nodiscard]] auto boolean() const -> bool;
  [[nodiscard]] auto is_null() const -> bool;
  [[nodiscard]] auto is_array() const -> bool;
  [[nodiscard]] auto is_object() const -> bool;
  [[nodiscard]] auto is_string() const -> bool;
  [[nodiscard]] auto dump(int precision = 12) const -> std::string;
  void save(const std::filesystem::path &path, int precision = 12) const;

private:
  std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double,
               std::string, Array, Object>
      data_ = nullptr;
  friend struct JsonAccess;
};

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_JSON_H_
