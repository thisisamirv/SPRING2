#if defined(__APPLE__) || defined(SPRING_APPLE_HTTP_WRAPPER_TESTING)

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../support/doctest/doctest.h"

#include "apple_http_result.h"
#include "metadata_http.h"
#include "metadata_http_apple.h"
#include "recount3_http.h"
#include "recount3_http_apple.h"

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
struct test_state {
  spring::apple_http_result metadata_result;
  spring::apple_http_result recount_result;
  std::string metadata_url;
  std::string recount_url;
};

auto state() -> test_state & {
  static test_state value;
  return value;
}
} // namespace

namespace spring {
auto metadata_http_apple_request(const std::string &url) -> apple_http_result {
  state().metadata_url = url;
  return std::move(state().metadata_result);
}
} // namespace spring

namespace recount3_http {
auto apple_request(const std::string &url) -> spring::apple_http_result {
  state().recount_url = url;
  return std::move(state().recount_result);
}
} // namespace recount3_http

TEST_CASE("Apple HTTP wrappers construct URLs and return responses") {
  constexpr int kMetadataStatus = 201;
  constexpr int kRecountStatus = 202;
  auto &[metadata_result, recount_result, metadata_url, recount_url] = state();
  metadata_result = {.body = "metadata", .status = kMetadataStatus};
  const auto metadata = spring::metadata_http_get("/metadata");
  CHECK(metadata_url == "https://www.ebi.ac.uk:443/metadata");
  CHECK(metadata.status == kMetadataStatus);
  CHECK(metadata.body == "metadata");

  recount_result = {.body = "recount", .status = kRecountStatus};
  const auto recount = recount3_http::get("/recount");
  CHECK(recount_url == "https://snaptron.cs.jhu.edu:443/recount");
  CHECK(recount.status == kRecountStatus);
  CHECK(recount.body == "recount");

#ifdef SPRING_METADATA_TESTING
  constexpr auto kMetadataPort = 8080;
  metadata_result = {};
  spring::metadata_http_get_for_test("/test", kMetadataPort, false);
  CHECK(metadata_url == "http://127.0.0.1:8080/test");
#endif
#ifdef SPRING_RECOUNT3_HTTP_TESTING
  constexpr auto kRecountPort = 8081;
  recount_result = {};
  recount3_http::get_for_test("/test", kRecountPort, true);
  CHECK(recount_url == "https://127.0.0.1:8081/test");
#endif
}

TEST_CASE("Apple HTTP wrappers propagate errors in priority order") {
  auto &metadata_result = state().metadata_result;
  auto &recount_result = state().recount_result;
  metadata_result = {.error = "transport error",
                     .exception = std::make_exception_ptr(
                         std::runtime_error("callback error")),
                     .oversized = true};
  CHECK_THROWS_WITH(spring::metadata_http_get("/"), "callback error");
  metadata_result = {.error = "transport error", .oversized = true};
  CHECK_THROWS_WITH(spring::metadata_http_get("/"),
                    "Metadata response exceeds 1 MiB.");
  metadata_result = {.error = "transport error"};
  CHECK_THROWS_WITH(spring::metadata_http_get("/"), "transport error");

  recount_result = {.error = "transport error",
                    .exception = std::make_exception_ptr(
                        std::runtime_error("callback error")),
                    .oversized = true};
  CHECK_THROWS_WITH(recount3_http::get("/"), "callback error");
  recount_result = {.error = "transport error", .oversized = true};
  CHECK_THROWS_WITH(recount3_http::get("/"), "Snaptron response exceeds 1 MiB");
  recount_result = {.error = "transport error"};
  CHECK_THROWS_WITH(recount3_http::get("/"), "transport error");
}

#endif
