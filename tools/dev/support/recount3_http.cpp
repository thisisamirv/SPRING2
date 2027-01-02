#include "recount3_http.h"

#ifdef _WIN32

#include <windows.h> // IWYU pragma: keep

#include <errhandlingapi.h>
#include <minwindef.h>
#include <stringapiset.h>
#include <winhttp.h>
#include <winnls.h>

#include <array>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace recount3_http {
namespace {
constexpr std::size_t kMaxResponse = std::size_t{1024} * 1024U;
constexpr int kConnectTimeoutMs = 10000;
constexpr int kTransferTimeoutMs = 30000;
constexpr std::size_t kEncodingBufferSize = 256;
constexpr std::size_t kReadBufferSize = 16384;
struct HandleCloser {
  void operator()(void *handle) const { WinHttpCloseHandle(handle); }
};
using Handle = std::unique_ptr<void, HandleCloser>;

[[noreturn]] void fail(const char *operation) {
  throw std::runtime_error(std::string(operation) + " (WinHTTP error " +
                           std::to_string(GetLastError()) + ")");
}

auto perform(const std::string &path, const wchar_t *host, INTERNET_PORT port,
             bool secure) -> Response {
  const Handle session(
      WinHttpOpen(L"SPRING2-assay-reference/1", WINHTTP_ACCESS_TYPE_NO_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session) {
    fail("WinHttpOpen failed");
  }
  if (WinHttpSetTimeouts(session.get(), kConnectTimeoutMs, kConnectTimeoutMs,
                         kTransferTimeoutMs, kTransferTimeoutMs) == 0) {
    fail("WinHttpSetTimeouts failed");
  }
  const Handle connection(WinHttpConnect(session.get(), host, port, 0));
  if (!connection) {
    fail("WinHttpConnect failed");
  }
  const std::wstring wide_path(path.begin(), path.end());
  const Handle request(WinHttpOpenRequest(
      connection.get(), L"GET", wide_path.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
  if (!request) {
    fail("WinHttpOpenRequest failed");
  }
  DWORD disabled = WINHTTP_DISABLE_REDIRECTS;
  if (WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled,
                       sizeof(disabled)) == 0) {
    fail("WinHttpSetOption failed");
  }
  constexpr std::wstring_view headers = L"Accept-Encoding: identity\r\n";
  if (WinHttpSendRequest(request.get(), headers.data(),
                         static_cast<DWORD>(headers.size()),
                         WINHTTP_NO_REQUEST_DATA, 0, 0, 0) == 0 ||
      WinHttpReceiveResponse(request.get(), nullptr) == 0) {
    fail("WinHTTP request failed");
  }
  std::array<wchar_t, kEncodingBufferSize> encoding{};
  DWORD index = 0;
  for (;;) {
    DWORD size = sizeof(encoding);
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_ENCODING,
                            WINHTTP_HEADER_NAME_BY_INDEX, encoding.data(),
                            &size, &index) == 0) {
      if (GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND) {
        fail("WinHttpQueryHeaders failed");
      }
      break;
    }
    if (encoding.front() != L'\0' &&
        CompareStringOrdinal(encoding.data(), -1, L"identity", -1, TRUE) !=
            CSTR_EQUAL) {
      throw std::runtime_error("Unsupported Snaptron Content-Encoding");
    }
  }
  DWORD status = 0;
  DWORD size = sizeof(status);
  if (WinHttpQueryHeaders(request.get(),
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                          WINHTTP_NO_HEADER_INDEX) == 0) {
    fail("WinHttpQueryHeaders failed");
  }
  Response response{.status = static_cast<int>(status), .body = {}};
  std::array<char, kReadBufferSize> buffer{};
  for (;;) {
    DWORD count = 0;
    if (WinHttpReadData(request.get(), buffer.data(),
                        static_cast<DWORD>(buffer.size()), &count) == 0) {
      fail("WinHttpReadData failed");
    }
    if (count == 0) {
      break;
    }
    if (count > kMaxResponse - response.body.size()) {
      throw std::runtime_error("Snaptron response exceeds 1 MiB");
    }
    response.body.append(buffer.data(), count);
  }
  return response;
}
} // namespace

auto get(const std::string &path) -> Response {
  return perform(path, L"snaptron.cs.jhu.edu", INTERNET_DEFAULT_HTTPS_PORT,
                 true);
}
#ifdef SPRING_RECOUNT3_HTTP_TESTING
auto get_for_test(const std::string &path, unsigned short port, bool secure)
    -> Response {
  return perform(path, L"127.0.0.1", port, secure);
}
#endif
} // namespace recount3_http

#elif defined(__APPLE__)

#include "recount3_http_apple.h"

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace recount3_http {
namespace {
auto perform(const std::string &path, const char *host, unsigned short port,
             bool secure) -> Response {
  const auto url = std::string(secure ? "https://" : "http://") + host + ":" +
                   std::to_string(port) + path;
  auto result = apple_request(url);
  if (result.exception) {
    std::rethrow_exception(result.exception);
  }
  if (result.oversized) {
    throw std::runtime_error("Snaptron response exceeds 1 MiB");
  }
  if (!result.error.empty()) {
    throw std::runtime_error(result.error);
  }
  return {.status = result.status, .body = std::move(result.body)};
}
} // namespace

auto get(const std::string &path) -> Response {
  constexpr auto kHttpsPort = 443;
  return perform(path, "snaptron.cs.jhu.edu", kHttpsPort, true);
}
#ifdef SPRING_RECOUNT3_HTTP_TESTING
auto get_for_test(const std::string &path, unsigned short port, bool secure)
    -> Response {
  return perform(path, "127.0.0.1", port, secure);
}
#endif
} // namespace recount3_http

#elif defined(__linux__)

#include <httplib.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>

namespace recount3_http {
namespace {
auto perform(const std::string &path, const char *host, unsigned short port,
             bool secure) -> Response {
  const auto origin = std::string(secure ? "https://" : "http://") + host +
                      ":" + std::to_string(port);
  httplib::Client client(origin);
  constexpr auto kConnectionTimeoutSeconds = 10;
  constexpr auto kReadTimeoutSeconds = 30;
  client.set_connection_timeout(kConnectionTimeoutSeconds);
  client.set_read_timeout(kReadTimeoutSeconds);
  client.set_follow_location(false);
  client.set_decompress(false);
  client.enable_server_certificate_verification(true);
  client.enable_server_hostname_verification(true);
  constexpr std::size_t limit = std::size_t{1024} * 1024U;
  bool oversized = false;
  std::string body;
  const auto response =
      client.Get(path,
                 {{"Accept-Encoding", "identity"},
                  {"User-Agent", "SPRING2-assay-reference/1"}},
                 [&](const char *data, std::size_t length) {
                   if (length > limit - body.size()) {
                     oversized = true;
                     return false;
                   }
                   body.append(data, length);
                   return true;
                 });
  if (oversized) {
    throw std::runtime_error("Snaptron response exceeds 1 MiB");
  }
  if (!response) {
    throw std::runtime_error("Snaptron HTTPS request failed: " +
                             httplib::to_string(response.error()));
  }
  const auto range = response->headers.equal_range("Content-Encoding");
  for (auto it = range.first; it != range.second; ++it) {
    auto encoding = it->second;
    std::ranges::transform(encoding, encoding.begin(), [](unsigned char ch) {
      return static_cast<char>(std::tolower(ch));
    });
    if (!encoding.empty() && encoding != "identity") {
      throw std::runtime_error("Unsupported Snaptron Content-Encoding");
    }
  }
  return {.status = response->status, .body = std::move(body)};
}
} // namespace
auto get(const std::string &path) -> Response {
  constexpr auto kHttpsPort = 443;
  return perform(path, "snaptron.cs.jhu.edu", kHttpsPort, true);
}
#ifdef SPRING_RECOUNT3_HTTP_TESTING
auto get_for_test(const std::string &path, unsigned short port, bool secure)
    -> Response {
  return perform(path, "127.0.0.1", port, secure);
}
#endif
} // namespace recount3_http

#else
#error "No Snaptron HTTP backend for this platform"
#endif
