// Parsing and diagnostics unit tests.
#include "../../src/common/json_writer.h"
#include "../../tools/dev/support/compile_database.h"
#include "../support/doctest/doctest.h"
#include "../support/json.h"
#include "core_utils.h"
#include "environment.h"
#include "parse_utils.h"
#include "platform.h"
#include "progress.h"
#include "sra_accessions.h"
#include "test_environment.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using spring::format_uint_with_commas;
using spring::has_suffix;
using spring::is_cli_option_token;
using spring::parse_double_or_throw;
using spring::parse_int_or_throw;

namespace {

TEST_CASE(
    "Clang-tidy removes CMake C++ and Objective-C++ precompiled headers") {
  const std::vector<std::string> arguments{
      "clang++",
      "-Xclang",
      "-include-pch",
      "-Xclang",
      "cmake_pch.objcxx.hxx.pch",
      "-include",
      "cmake_pch.hxx",
      "-include",
      "project_header.h",
      "source.cpp",
  };
  const std::vector<std::string> expected{"clang++", "-include",
                                          "project_header.h", "source.cpp"};
  CHECK(spring::dev::tidy::sanitize_arguments(arguments) == expected);
}

class ScopedLogCapture {
public:
  explicit ScopedLogCapture(std::ostream &output)
      : previous_(std::cout.rdbuf(output.rdbuf())) {}
  ~ScopedLogCapture() noexcept {
    spring::Logger::set_level(spring::log_level::quiet);
    try {
      std::cout.rdbuf(previous_);
    } catch (const std::ios_base::failure &) {
      std::terminate();
    }
  }
  ScopedLogCapture(const ScopedLogCapture &) = delete;
  auto operator=(const ScopedLogCapture &) -> ScopedLogCapture & = delete;
  ScopedLogCapture(ScopedLogCapture &&) = delete;
  auto operator=(ScopedLogCapture &&) -> ScopedLogCapture & = delete;

private:
  std::streambuf *previous_;
};

TEST_CASE("Lazy logging evaluates messages only at enabled levels") {
  std::ostringstream output;
  {
    const ScopedLogCapture capture(output);
    int info_evaluations = 0;
    int debug_evaluations = 0;
    const auto info = [&] {
      ++info_evaluations;
      return "info";
    };
    const auto debug = [&] {
      ++debug_evaluations;
      return "debug";
    };

    spring::Logger::set_level(spring::log_level::quiet);
    spring::Logger::log_info_lazy(info);
    spring::Logger::log_debug_lazy(debug);
    CHECK(info_evaluations == 0);
    CHECK(debug_evaluations == 0);

    spring::Logger::set_level(spring::log_level::info);
    spring::Logger::log_info_lazy(info);
    spring::Logger::log_debug_lazy(debug);
    CHECK(info_evaluations == 1);
    CHECK(debug_evaluations == 0);

    spring::Logger::set_level(spring::log_level::debug);
    spring::Logger::log_info_lazy(info);
    spring::Logger::log_debug_lazy(debug);
    CHECK(info_evaluations == 2);
    CHECK(debug_evaluations == 1);
  }
  CHECK(output.str() == "info\ninfo\n[DEBUG] debug\n");
}

TEST_CASE("Binary read streams preserve bytes and report missing files") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-binary-read-" + std::to_string(tick));
  const std::array<char, 4> expected{'\r', '\n', '\0', '\x1a'};
  {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(expected.data(),
                 static_cast<std::streamsize>(expected.size()));
    REQUIRE(output.good());
  }
  const std::string filename = path.string();
  std::unique_ptr<std::FILE, int (*)(std::FILE *)> stream(
      spring::platform::open_binary_read(filename.c_str()), &std::fclose);
  REQUIRE(stream != nullptr);
  std::array<char, 4> actual{};
  CHECK(std::fread(actual.data(), 1, actual.size(), stream.get()) ==
        expected.size());
  CHECK(actual == expected);
  CHECK(std::fclose(stream.release()) == 0);
  CHECK(std::filesystem::remove(path));
  CHECK(spring::platform::open_binary_read(filename.c_str()) == nullptr);
}

TEST_CASE("Byte pointer helpers preserve constness and object storage") {
  constexpr unsigned char kByte = 42;
  uint32_t value = 0;
  const uint32_t *const const_value = &value;
  static_assert(std::is_same_v<decltype(spring::byte_ptr(&value)), char *>);
  static_assert(
      std::is_same_v<decltype(spring::byte_ptr(const_value)), const char *>);
  static_assert(std::is_same_v<decltype(spring::unsigned_byte_ptr(&value)),
                               unsigned char *>);
  static_assert(std::is_same_v<decltype(spring::unsigned_byte_ptr(const_value)),
                               const unsigned char *>);
  *spring::unsigned_byte_ptr(&value) = kByte;
  CHECK(*spring::byte_ptr(const_value) == static_cast<char>(kByte));
  CHECK(*spring::unsigned_byte_ptr(const_value) == kByte);
}

TEST_CASE("Shared test environment overrides restore nested values") {
  const std::string name = "SPRING2_SCOPED_ENV_TEST_" +
                           std::to_string(spring::platform::process_id());
  const auto original = spring::read_environment_variable(name);
  {
    const test_support::ScopedEnvVar outer(
        {.name = name.c_str(), .value = "outer"});
    CHECK(spring::read_environment_variable(name).value_or("") == "outer");
    {
      const test_support::ScopedEnvVar inner(
          {.name = name.c_str(), .value = nullptr});
      CHECK_FALSE(spring::read_environment_variable(name).has_value());
    }
    CHECK(spring::read_environment_variable(name).value_or("") == "outer");
    {
      const test_support::ScopedEnvVar empty(
          {.name = name.c_str(), .value = ""});
      const auto value = spring::read_environment_variable(name);
      REQUIRE(value.has_value());
      CHECK(value.value_or("not empty").empty());
    }
    CHECK(spring::read_environment_variable(name).value_or("") == "outer");
    {
      const test_support::ScopedEnvVar crt_only({
          .name = name.c_str(),
          .value = "crt-outer",
          .windows_sync = test_support::WindowsEnvironmentSync::crt_only,
      });
      {
        const test_support::ScopedEnvVar inner(
            {.name = name.c_str(), .value = "inner"});
      }
      CHECK(spring::read_environment_variable(name).value_or("") ==
            "crt-outer");
    }
    CHECK(spring::read_environment_variable(name).value_or("") == "outer");
    {
      const test_support::ScopedEnvVar crt_only({
          .name = name.c_str(),
          .value = "",
          .windows_sync = test_support::WindowsEnvironmentSync::crt_only,
      });
#ifdef _WIN32
      CHECK_FALSE(spring::read_environment_variable(name).has_value());
#else
      const auto value = spring::read_environment_variable(name);
      REQUIRE(value.has_value());
      CHECK(value.value_or("not empty").empty());
#endif
    }
    CHECK(spring::read_environment_variable(name).value_or("") == "outer");
  }
  CHECK(spring::read_environment_variable(name) == original);
  const test_support::EnvVar invalid{.name = "invalid=name", .value = "value"};
  CHECK_THROWS_AS(static_cast<void>(test_support::ScopedEnvVar(invalid)),
                  std::invalid_argument);
}

TEST_CASE("doctest substring matchers accept lvalues and temporaries") {
  const doctest::Contains matcher("needle");
  doctest::AssertData::StringContains copied(matcher);
  doctest::AssertData::StringContains moved(doctest::Contains("needle"));
  CHECK(copied.check("a needle here"));
  CHECK(moved.check("a needle here"));
  CHECK_FALSE(copied.check("absent"));
  CHECK_FALSE(moved.check("absent"));
}

TEST_CASE("doctest formats long double NaN matchers") {
  const doctest::IsNaN matcher(std::nanl(""));
  const doctest::String formatted =
      doctest::String("IsNaN( ") + doctest::toString(matcher.value) + " )";
  CHECK(doctest::toString(matcher) == formatted);
  CHECK(doctest::toString(!matcher) == doctest::String("! ") + formatted);
}

TEST_CASE("JSON object setters preserve value conversions") {
  constexpr int kCount = 42;
  constexpr int kPresentValue = 7;
  auto object = test_support::Json::object();
  object.set("count", kCount);
  object.set("name", "sample");
  object.set("enabled", true);
  object.set("present", std::optional<int>{kPresentValue});
  object.set("missing", std::optional<int>{});
  test_support::Json::Array items;
  items.emplace_back(3);
  object.set("items", std::move(items));

  const auto parsed = test_support::Json::parse(object.dump());
  CHECK(parsed.at("count").integer() == kCount);
  CHECK(parsed.at("name").string() == "sample");
  CHECK(parsed.at("enabled").boolean());
  CHECK(parsed.at("present").integer() == kPresentValue);
  CHECK(parsed.at("missing").is_null());
  REQUIRE(parsed.at("items").items().size() == 1);
  CHECK(parsed.at("items").items().front().integer() == 3);
}

TEST_CASE("SRA run accessions are extracted only from valid record headers") {
  CHECK(spring::sra_accession_from_header("@SRR390728.1 1/1") == "SRR390728");
  CHECK(spring::sra_accession_from_header(">SRR123.42/2") == "SRR123");
  CHECK(spring::sra_accession_from_header("@SRR123") == "SRR123");
  CHECK(spring::sra_accession_from_header("@ERR046047.1 IL33/1") ==
        "ERR046047");
  CHECK(spring::sra_accession_from_header(">ERR123") == "ERR123");
  CHECK(spring::sra_accession_from_header("@DRR000001.1/2") == "DRR000001");
  CHECK(spring::sra_accession_from_header("@SRR390728.1.2 1 length=72") ==
        "SRR390728");
  for (const auto *header : {
           "@other_SRR123.1",
           "@SRR123abc",
           "@SRR123.foo",
           "@SRR123.1suffix",
           "@SRR123.1.",
           "@SRR123.1.a",
           "@SRR123.1.2.3",
           "@SRR.1",
           "SRR123.1",
           "@ERR.1",
           "@ERR123abc",
           "@ERX123.1",
       }) {
    CHECK(spring::sra_accession_from_header(header).empty());
  }
}

TEST_CASE("SRA metadata rejects malformed and duplicate accessions") {
  spring::sra_accession_set accessions{"DRR4", "ERR3", "SRR1", "SRR20"};
  CHECK(spring::parse_sra_accessions(
            spring::serialize_sra_accessions(accessions)) == accessions);
  CHECK_THROWS_AS(
      static_cast<void>(spring::parse_sra_accessions(
          "version=SPRING2_SRA_V1\naccession=SRR1\naccession=SRR1\n")),
      std::runtime_error);
  CHECK_THROWS_AS(static_cast<void>(spring::parse_sra_accessions(
                      "version=SPRING2_SRA_V1\naccession=SRR1x\n")),
                  std::runtime_error);
  CHECK_THROWS_AS(static_cast<void>(
                      spring::parse_sra_accessions("version=SPRING2_SRA_V1\n")),
                  std::runtime_error);
}

TEST_CASE("Testing integer parsing") {
  CHECK(parse_int_or_throw("123", "err") == 123);
  CHECK(parse_int_or_throw("-456", "err") == -456);
  CHECK_THROWS_AS(parse_int_or_throw("abc", "err"), std::runtime_error);
  CHECK_THROWS_AS(parse_int_or_throw("", "err"), std::runtime_error);
}

TEST_CASE("Testing double parsing") {
  constexpr double kParsedPositive = 1.23;
  constexpr double kParsedNegative = 4.56;
  CHECK(parse_double_or_throw("1.23", "err") ==
        doctest::Approx(kParsedPositive));
  CHECK(parse_double_or_throw("-4.56", "err") ==
        doctest::Approx(-kParsedNegative));
  CHECK_THROWS_AS(parse_double_or_throw("abc", "err"), std::runtime_error);
}

TEST_CASE("format_uint_with_commas groups thousands") {
  CHECK(format_uint_with_commas(0) == "0");
  CHECK(format_uint_with_commas(12) == "12");
  CHECK(format_uint_with_commas(999) == "999");
  CHECK(format_uint_with_commas(1000) == "1,000");
  CHECK(format_uint_with_commas(241219622) == "241,219,622");
  CHECK(format_uint_with_commas(13584361348ULL) == "13,584,361,348");
}

TEST_CASE("is_cli_option_token treats numeric literals as values") {
  CHECK(is_cli_option_token("-t"));
  CHECK(is_cli_option_token("--threads"));
  CHECK(is_cli_option_token("--"));
  CHECK_FALSE(is_cli_option_token("sample.sp"));
  CHECK_FALSE(is_cli_option_token("-5"));
  CHECK_FALSE(is_cli_option_token("-1.5"));
  CHECK_FALSE(is_cli_option_token("-.5"));
  CHECK_FALSE(is_cli_option_token("+3"));
  CHECK(is_cli_option_token("-out.sp"));
  CHECK(is_cli_option_token("--5"));
}

TEST_CASE("has_suffix recognizes exact trailing matches") {
  CHECK(has_suffix("filename.fastq.gz", ".gz"));
  CHECK(has_suffix("filename.fastq.gz", ".fastq.gz"));
  CHECK_FALSE(has_suffix("filename.fastq.gz", ".fastq"));
  CHECK(has_suffix("filename.fastq.gz", ""));
  CHECK_FALSE(has_suffix("", ".gz"));
}

auto render_json(const std::function<void(spring::json_writer &)> &build)
    -> std::string {
  std::ostringstream out;
  spring::json_writer writer(out);
  build(writer);
  writer.finish();
  return out.str();
}

TEST_CASE("json_writer emits nested objects and arrays deterministically") {
  const std::string json = render_json([](spring::json_writer &writer) -> void {
    writer.begin_object();
    writer.field("name", "spring2");
    writer.field("count", 3);
    writer.field("big", std::numeric_limits<uint64_t>::max());
    writer.field("flag", true);
    writer.field_null("missing");
    writer.key("items");
    writer.begin_array();
    writer.value(1);
    writer.value("two");
    writer.begin_object();
    writer.end_object();
    writer.end_array();
    writer.key("empty");
    writer.begin_array();
    writer.end_array();
    writer.end_object();
  });
  CHECK(json == "{\n"
                "  \"name\": \"spring2\",\n"
                "  \"count\": 3,\n"
                "  \"big\": 18446744073709551615,\n"
                "  \"flag\": true,\n"
                "  \"missing\": null,\n"
                "  \"items\": [\n"
                "    1,\n"
                "    \"two\",\n"
                "    {}\n"
                "  ],\n"
                "  \"empty\": []\n"
                "}\n");
}

TEST_CASE("json_writer escapes control characters, quotes and backslashes") {
  const std::string json = render_json([](spring::json_writer &writer) -> void {
    writer.value(std::string_view("a\"b\\c\n\r\t\b\f\x01\x1f/"));
  });
  CHECK(json == "\"a\\\"b\\\\c\\n\\r\\t\\b\\f\\u0001\\u001f/\"\n");
}

TEST_CASE("json_writer keeps valid UTF-8 and replaces invalid bytes") {
  // U+00E9 (2 bytes), U+20AC (3 bytes), U+1F600 (4 bytes) pass through.
  const std::string valid = "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80";
  CHECK(render_json([&](spring::json_writer &writer) -> void {
          writer.value(valid);
        }) == "\"" + valid + "\"\n");

  const std::array<std::string_view, 6> invalid = {
      std::string_view("\xFF", 1),             // not a lead byte
      std::string_view("\xC3", 1),             // truncated 2-byte sequence
      std::string_view("\xC0\xAF", 2),         // overlong '/'
      std::string_view("\xED\xA0\x80", 3),     // UTF-16 surrogate
      std::string_view("\xF4\x90\x80\x80", 4), // above U+10FFFF
      std::string_view("\xE2\x82", 2),         // truncated 3-byte sequence
  };
  for (const std::string_view bytes : invalid) {
    const std::string json = render_json(
        [&](spring::json_writer &writer) -> void { writer.value(bytes); });
    CAPTURE(bytes.size());
    CHECK(json.find("\\ufffd") != std::string::npos);
    // Only ASCII remains, so the document is valid UTF-8 by construction.
    for (const char character : json) {
      CHECK(static_cast<unsigned char>(character) < 0x80);
    }
  }
}

TEST_CASE("json_writer writes finite doubles and nulls for non-finite") {
  constexpr double kHalfAndQuarter = 2.5;
  constexpr double kNegativeEighth = -0.125;
  const std::string json =
      render_json([&](spring::json_writer &writer) -> void {
        writer.begin_array();
        writer.value(kHalfAndQuarter);
        writer.value(kNegativeEighth);
        writer.value(std::numeric_limits<double>::quiet_NaN());
        writer.value(std::numeric_limits<double>::infinity());
        writer.end_array();
      });
  CHECK(json == "[\n  2.5,\n  -0.125,\n  null,\n  null\n]\n");
}

TEST_CASE("json_writer can preserve full double precision") {
  const double value = std::nextafter(1.0, 2.0);
  std::ostringstream out;
  spring::json_writer writer(out, std::numeric_limits<double>::max_digits10);
  writer.value(value);
  writer.finish();
  CHECK(std::stod(out.str()) == value);
}

TEST_CASE("json_writer rejects structural misuse") {
  std::ostringstream out;
  {
    spring::json_writer writer(out);
    writer.begin_object();
    CHECK_THROWS_AS(writer.value(1), std::logic_error);
    CHECK_THROWS_AS(writer.end_array(), std::logic_error);
    writer.key("k");
    CHECK_THROWS_AS(writer.key("again"), std::logic_error);
    CHECK_THROWS_AS(writer.end_object(), std::logic_error);
    writer.value(1);
    writer.end_object();
    CHECK_THROWS_AS(writer.value(2), std::logic_error);
    writer.finish();
  }
  {
    spring::json_writer writer(out);
    CHECK_THROWS_AS(writer.finish(), std::logic_error);
    writer.begin_array();
    CHECK_THROWS_AS(writer.key("x"), std::logic_error);
    CHECK_THROWS_AS(writer.finish(), std::logic_error);
  }
}

} // namespace
