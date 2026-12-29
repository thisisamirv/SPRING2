#ifndef SPRING_TESTS_SUPPORT_JSON_H_
#define SPRING_TESTS_SUPPORT_JSON_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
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
  Json(bool value) : data_(value) {}
  Json(int value) : data_(static_cast<std::int64_t>(value)) {}
  Json(std::int64_t value) : data_(value) {}
  Json(std::uint64_t value) : data_(value) {}
  Json(double value) : data_(value) {}
  Json(const char *value) : data_(std::string(value)) {}
  Json(std::string value) : data_(std::move(value)) {}
  Json(Array value) : data_(std::move(value)) {}
  template <typename T> Json(const std::optional<T> &value) {
    if (value) {
      *this = Json(*value);
    }
  }

  static auto object() -> Json;
  static auto parse(std::string_view text) -> Json;

  auto set(const std::string &key, Json value) -> Json &;
  [[nodiscard]] auto at(const std::string &key) const -> const Json &;
  [[nodiscard]] auto items() const -> const Array &;
  [[nodiscard]] auto number() const -> double;
  [[nodiscard]] auto integer() const -> std::int64_t;
  [[nodiscard]] auto string() const -> const std::string &;
  void save(const std::filesystem::path &path, int precision = 12) const;

private:
  std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double,
               std::string, Array, Object>
      data_ = nullptr;
  friend struct JsonAccess;
};

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_JSON_H_
