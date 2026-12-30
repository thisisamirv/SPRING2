#include "metadata_http.h"

#if defined(SPRING_METADATA_OPENSSL_MODULE) && defined(__linux__)

#include <httplib.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <exception>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void write_error(char *error, std::size_t capacity,
                 std::string_view message) noexcept {
  if (capacity == 0) {
    return;
  }
  const auto size = std::min(message.size(), capacity - 1);
  if (size != 0) {
    std::memcpy(error, message.data(), size);
  }
  std::span<char>(error, capacity)[size] = '\0';
}

} // namespace

extern "C" auto spring2_metadata_openssl_get_v1(
    // The path and host order is part of the stable plugin ABI.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    const char *path, const char *host, unsigned short port, bool secure,
    bool (*sink)(const char *, std::size_t, void *), void *context, int *status,
    char *error, std::size_t error_capacity) noexcept -> int {
  try {
    const auto origin = std::string(secure ? "https://" : "http://") + host +
                        ":" + std::to_string(port);
    httplib::Client client(origin);
    constexpr int kConnectTimeoutSeconds = 10;
    constexpr int kReadTimeoutSeconds = 30;
    constexpr std::size_t kMaxResponseBytes = std::size_t{1024} * 1024U;
    client.set_connection_timeout(kConnectTimeoutSeconds);
    client.set_read_timeout(kReadTimeoutSeconds);
    client.set_payload_max_length(kMaxResponseBytes);
    client.set_follow_location(false);
    client.enable_server_certificate_verification(true);
    client.enable_server_hostname_verification(true);
    const httplib::Headers headers{{"Accept-Encoding", "identity"}};
    const auto response = client.Get(
        path, headers, [sink, context](const char *data, std::size_t length) {
          return sink(data, length, context);
        });
    if (!response) {
      throw std::runtime_error("OpenSSL HTTPS request failed: " +
                               httplib::to_string(response.error()));
    }
    *status = response->status;
    return 0;
  } catch (const std::exception &exception) {
    write_error(error, error_capacity, exception.what());
  } catch (...) {
    write_error(error, error_capacity, "Unknown OpenSSL backend error.");
  }
  return -1;
}

#elif defined(_WIN32)

#include <windows.h> // IWYU pragma: keep

#include <errhandlingapi.h>
#include <minwindef.h>
#include <winhttp.h>
#ifdef _MSC_VER
#include <corecrt_wstring.h>
#endif

#include <array>
#include <cstddef>
#include <cwchar>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {
namespace {

constexpr int kConnectTimeoutMs = 10000;
constexpr int kTransferTimeoutMs = 30000;
constexpr std::size_t kEncodingHeaderChars = 256;
constexpr std::size_t kReadBufferBytes = 16384;
constexpr std::size_t kMaxResponseBytes = std::size_t{1024} * 1024U;

struct handle_closer {
  void operator()(void *handle) const { WinHttpCloseHandle(handle); }
};
using http_handle = std::unique_ptr<void, handle_closer>;

[[noreturn]] void fail(const char *operation) {
  const auto error = GetLastError();
  throw std::runtime_error(std::string(operation) + " (WinHTTP error " +
                           std::to_string(error) + ")");
}

auto perform_request(const std::string &path, const wchar_t *host,
                     INTERNET_PORT port, bool secure)
    -> metadata_http_response {
  const http_handle session(
      WinHttpOpen(L"SPRING2", WINHTTP_ACCESS_TYPE_NO_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session) {
    fail("WinHttpOpen failed");
  }
  if (WinHttpSetTimeouts(session.get(), kConnectTimeoutMs, kConnectTimeoutMs,
                         kTransferTimeoutMs, kTransferTimeoutMs) == 0) {
    fail("WinHttpSetTimeouts failed");
  }
  const http_handle connection(WinHttpConnect(session.get(), host, port, 0));
  if (!connection) {
    fail("WinHttpConnect failed");
  }
  const std::wstring wide_path(path.begin(), path.end());
  const http_handle request(WinHttpOpenRequest(
      connection.get(), L"GET", wide_path.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
  if (!request) {
    fail("WinHttpOpenRequest failed");
  }
  DWORD disable = WINHTTP_DISABLE_REDIRECTS;
  if (WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disable,
                       sizeof(disable)) == 0) {
    fail("WinHttpSetOption failed");
  }
  constexpr std::wstring_view headers = L"Accept-Encoding: identity\r\n";
  if (WinHttpSendRequest(request.get(), headers.data(),
                         static_cast<DWORD>(headers.size()),
                         WINHTTP_NO_REQUEST_DATA, 0, 0, 0) == 0 ||
      WinHttpReceiveResponse(request.get(), nullptr) == 0) {
    fail("WinHTTP request failed");
  }
  std::array<wchar_t, kEncodingHeaderChars> encoding{};
  DWORD encoding_index = 0;
  for (;;) {
    auto encoding_size = static_cast<DWORD>(sizeof(encoding));
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_ENCODING,
                            WINHTTP_HEADER_NAME_BY_INDEX, encoding.data(),
                            &encoding_size, &encoding_index) == 0) {
      if (GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND) {
        fail("WinHttpQueryHeaders failed");
      }
      break;
    }
    if (encoding.front() != L'\0' &&
        _wcsicmp(encoding.data(), L"identity") != 0) {
      throw std::runtime_error("Unsupported metadata Content-Encoding.");
    }
  }
  DWORD status = 0;
  DWORD status_size = sizeof(status);
  if (WinHttpQueryHeaders(request.get(),
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                          WINHTTP_NO_HEADER_INDEX) == 0) {
    fail("WinHttpQueryHeaders failed");
  }
  metadata_http_response response{
      .status = static_cast<int>(status),
      .body = {},
  };
  std::array<char, kReadBufferBytes> buffer{};
  for (;;) {
    DWORD count = 0;
    if (WinHttpReadData(request.get(), buffer.data(),
                        static_cast<DWORD>(buffer.size()), &count) == 0) {
      fail("WinHttpReadData failed");
    }
    if (count == 0) {
      break;
    }
    if (count > kMaxResponseBytes - response.body.size()) {
      throw std::runtime_error("Metadata response exceeds 1 MiB.");
    }
    response.body.append(buffer.data(), count);
  }
  return response;
}

} // namespace

auto metadata_http_get(const std::string &path) -> metadata_http_response {
  return perform_request(path, L"www.ebi.ac.uk", INTERNET_DEFAULT_HTTPS_PORT,
                         true);
}

#ifdef SPRING_METADATA_TESTING
auto metadata_http_get_for_test(const std::string &path, unsigned short port,
                                bool secure, bool use_openssl)
    -> metadata_http_response {
  (void)use_openssl;
  return perform_request(path, L"127.0.0.1", port, secure);
}
#endif

} // namespace spring

#elif defined(__APPLE__)

#import <Foundation/Foundation.h>

#include <cstddef>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

@interface SpringMetadataDelegate : NSObject <NSURLSessionDataDelegate> {
@public
  std::string body;
  std::string error;
  std::exception_ptr exception;
  NSInteger status;
  BOOL oversized;
  dispatch_semaphore_t done;
}
@end

@implementation SpringMetadataDelegate
- (void)URLSession:(NSURLSession *)session
                          task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response
                    newRequest:(NSURLRequest *)request
             completionHandler:
                 (void (^)(NSURLRequest *_Nullable))completionHandler {
  (void)session;
  (void)task;
  (void)response;
  (void)request;
  completionHandler(nil);
}

- (void)URLSession:(NSURLSession *)session
              dataTask:(NSURLSessionDataTask *)task
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:
         (void (^)(NSURLSessionResponseDisposition))completionHandler {
  (void)session;
  (void)task;
  if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
    NSHTTPURLResponse *http_response = (NSHTTPURLResponse *)response;
    status = http_response.statusCode;
    for (id key in http_response.allHeaderFields) {
      if ([key isKindOfClass:[NSString class]] &&
          [(NSString *)key caseInsensitiveCompare:@"Content-Encoding"] ==
              NSOrderedSame) {
        id value = http_response.allHeaderFields[key];
        if ([value isKindOfClass:[NSString class]] &&
            [(NSString *)value length] != 0 &&
            [(NSString *)value caseInsensitiveCompare:@"identity"] !=
                NSOrderedSame) {
          try {
            error = "Unsupported metadata Content-Encoding.";
          } catch (...) {
            exception = std::current_exception();
          }
          completionHandler(NSURLSessionResponseCancel);
          return;
        }
      }
    }
    completionHandler(NSURLSessionResponseAllow);
  } else {
    try {
      error = "NSURLSession returned a non-HTTP response.";
    } catch (...) {
      exception = std::current_exception();
    }
    completionHandler(NSURLSessionResponseCancel);
  }
}

- (void)URLSession:(NSURLSession *)session
          dataTask:(NSURLSessionDataTask *)task
    didReceiveData:(NSData *)data {
  (void)session;
  constexpr std::size_t kMaxResponseBytes = std::size_t{1024} * 1024U;
  if (data.length > kMaxResponseBytes - body.size()) {
    oversized = YES;
    [task cancel];
    return;
  }
  try {
    body.append(static_cast<const char *>(data.bytes), data.length);
  } catch (...) {
    exception = std::current_exception();
    [task cancel];
  }
}

- (void)URLSession:(NSURLSession *)session
                    task:(NSURLSessionTask *)task
    didCompleteWithError:(NSError *_Nullable)taskError {
  (void)session;
  (void)task;
  try {
    if (taskError && error.empty()) {
      const char *description = taskError.localizedDescription.UTF8String;
      error = description ? description : "NSURLSession request failed.";
    }
  } catch (...) {
    exception = std::current_exception();
  }
  dispatch_semaphore_signal(done);
}
@end

namespace spring {
namespace {

auto perform_request(const std::string &path, const char *host,
                     unsigned short port, bool secure)
    -> metadata_http_response {
  @autoreleasepool {
    const auto url_string = std::string(secure ? "https://" : "http://") +
                            host + ":" + std::to_string(port) + path;
    NSString *url_text = [NSString stringWithUTF8String:url_string.c_str()];
    if (!url_text) {
      throw std::runtime_error("Cannot encode metadata URL.");
    }
    NSURL *url = [NSURL URLWithString:url_text];
    if (!url) {
      throw std::runtime_error("Cannot construct metadata URL.");
    }
    SpringMetadataDelegate *delegate = [SpringMetadataDelegate new];
    if (!delegate) {
      throw std::runtime_error("Cannot create NSURLSession delegate.");
    }
    delegate->done = dispatch_semaphore_create(0);
    if (!delegate->done) {
      throw std::runtime_error("Cannot create metadata request semaphore.");
    }
    NSURLSessionConfiguration *configuration =
        [NSURLSessionConfiguration ephemeralSessionConfiguration];
    if (!configuration) {
      throw std::runtime_error("Cannot create NSURLSession configuration.");
    }
    constexpr int kRequestTimeoutSeconds = 30;
    configuration.timeoutIntervalForRequest = kRequestTimeoutSeconds;
    configuration.connectionProxyDictionary =
        @{@"HTTPEnable" : @0,
          @"HTTPSEnable" : @0};
    NSOperationQueue *queue = [NSOperationQueue new];
    if (!queue) {
      throw std::runtime_error("Cannot create NSURLSession delegate queue.");
    }
    queue.maxConcurrentOperationCount = 1;
    NSURLSession *session = [NSURLSession sessionWithConfiguration:configuration
                                                          delegate:delegate
                                                     delegateQueue:queue];
    if (!session) {
      throw std::runtime_error("Cannot create NSURLSession.");
    }
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    if (!request) {
      [session invalidateAndCancel];
      throw std::runtime_error("Cannot create metadata request.");
    }
    [request setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];
    NSURLSessionDataTask *task = [session dataTaskWithRequest:request];
    if (!task) {
      [session invalidateAndCancel];
      throw std::runtime_error("Cannot create NSURLSession task.");
    }
    [task resume];
    dispatch_semaphore_wait(delegate->done, DISPATCH_TIME_FOREVER);
    [session finishTasksAndInvalidate];
    if (delegate->exception) {
      std::rethrow_exception(delegate->exception);
    }
    if (delegate->oversized) {
      throw std::runtime_error("Metadata response exceeds 1 MiB.");
    }
    if (!delegate->error.empty()) {
      throw std::runtime_error(delegate->error);
    }
    return {static_cast<int>(delegate->status), std::move(delegate->body)};
  }
}

} // namespace

auto metadata_http_get(const std::string &path) -> metadata_http_response {
  constexpr unsigned short kHttpsPort = 443;
  return perform_request(path, "www.ebi.ac.uk", kHttpsPort, true);
}

#ifdef SPRING_METADATA_TESTING
auto metadata_http_get_for_test(const std::string &path, unsigned short port,
                                bool secure, bool use_openssl)
    -> metadata_http_response {
  (void)use_openssl;
  return perform_request(path, "127.0.0.1", port, secure);
}
#endif

} // namespace spring

#elif defined(__linux__)

#include <curl/curl.h>
#include <curl/easy.h>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace spring {
namespace {

constexpr std::size_t kMaxResponse = std::size_t{1024} * 1024U;

struct library_closer {
  void operator()(void *library) const { dlclose(library); }
};
using library_handle = std::unique_ptr<void, library_closer>;

template <typename T>
auto optional_symbol(void *library, const char *name) -> T {
  // POSIX specifies converting dlsym's result to the corresponding function
  // pointer.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  return reinterpret_cast<T>(dlsym(library, name));
}

struct curl_api {
  library_handle library{dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL)};
  decltype(&curl_global_init) global_init = nullptr;
  decltype(&curl_global_cleanup) global_cleanup = nullptr;
  decltype(&curl_easy_init) init = nullptr;
  decltype(&curl_easy_cleanup) cleanup = nullptr;
  decltype(&curl_easy_setopt) setopt = nullptr;
  decltype(&curl_easy_perform) perform = nullptr;
  decltype(&curl_easy_getinfo) getinfo = nullptr;
  decltype(&curl_easy_strerror) strerror = nullptr;
  decltype(&curl_version_info) version_info = nullptr;
  bool initialized = false;
  bool supports_https = false;

  curl_api() {
    if (!library) {
      return;
    }
    global_init = optional_symbol<decltype(global_init)>(library.get(),
                                                         "curl_global_init");
    global_cleanup = optional_symbol<decltype(global_cleanup)>(
        library.get(), "curl_global_cleanup");
    init = optional_symbol<decltype(init)>(library.get(), "curl_easy_init");
    cleanup =
        optional_symbol<decltype(cleanup)>(library.get(), "curl_easy_cleanup");
    setopt =
        optional_symbol<decltype(setopt)>(library.get(), "curl_easy_setopt");
    perform =
        optional_symbol<decltype(perform)>(library.get(), "curl_easy_perform");
    getinfo =
        optional_symbol<decltype(getinfo)>(library.get(), "curl_easy_getinfo");
    strerror = optional_symbol<decltype(strerror)>(library.get(),
                                                   "curl_easy_strerror");
    version_info = optional_symbol<decltype(version_info)>(library.get(),
                                                           "curl_version_info");
    const std::array symbols_loaded{
        global_init != nullptr,  global_cleanup != nullptr,
        init != nullptr,         cleanup != nullptr,
        setopt != nullptr,       perform != nullptr,
        getinfo != nullptr,      strerror != nullptr,
        version_info != nullptr,
    };
    if (std::ranges::find(symbols_loaded, false) != symbols_loaded.end() ||
        global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
      return;
    }
    initialized = true;
    const auto *version = version_info(CURLVERSION_FIRST);
    if (version != nullptr && version->protocols != nullptr) {
      // libcurl exposes protocols as a null-terminated pointer array.
      // NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      for (const auto *protocol = version->protocols; *protocol != nullptr;
           ++protocol) {
        if (std::string_view(*protocol) == "https") {
          supports_https = true;
          break;
        }
        // NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      }
    }
  }

  ~curl_api() {
    if (initialized) {
      global_cleanup();
    }
  }
  curl_api(const curl_api &) = delete;
  auto operator=(const curl_api &) -> curl_api & = delete;
  curl_api(curl_api &&) = delete;
  auto operator=(curl_api &&) -> curl_api & = delete;
};

template <typename T> auto symbol(void *library, const char *name) -> T {
  const auto result = optional_symbol<T>(library, name);
  if (result == nullptr) {
    throw std::runtime_error(std::string("Missing shared library symbol: ") +
                             name);
  }
  return result;
}

using response_sink = bool (*)(const char *, std::size_t, void *);
// The module's C ABI specifies an unsigned short port.
// NOLINTNEXTLINE(google-runtime-int)
using openssl_get_fn = int (*)(const char *, const char *, unsigned short, bool,
                               response_sink, void *, int *, char *,
                               std::size_t);

struct openssl_module {
  library_handle library;
  openssl_get_fn get = nullptr;
  std::string error;

  openssl_module() {
    std::error_code path_error;
    const auto executable =
        std::filesystem::read_symlink("/proc/self/exe", path_error);
    if (path_error) {
      error =
          "Cannot locate the OpenSSL metadata module: " + path_error.message();
      return;
    }
    const auto directory = executable.parent_path();
    const std::array candidates = {directory / "spring2_metadata_openssl.so",
                                   directory / ".." /
                                       SPRING_METADATA_INSTALL_LIBDIR /
                                       "spring2_metadata_openssl.so"};
    for (const auto &candidate : candidates) {
      library.reset(dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL));
      if (!library) {
        // dlerror is thread-local on POSIX.
        // NOLINTNEXTLINE(concurrency-mt-unsafe)
        error = dlerror();
        continue;
      }
      get = symbol<openssl_get_fn>(library.get(),
                                   "spring2_metadata_openssl_get_v1");
      return;
    }
  }
};

struct response_buffer {
  std::string body;
  std::exception_ptr error;
  bool oversized = false;
  bool unsupported_encoding = false;
};

auto equal_ascii_case_insensitive(std::string_view left, std::string_view right)
    -> bool {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    auto character = left[i];
    if (character >= 'A' && character <= 'Z') {
      character += 'a' - 'A';
    }
    if (character != right[i]) {
      return false;
    }
  }
  return true;
}

auto inspect_header(char *data, std::size_t size, std::size_t count,
                    void *context) noexcept -> std::size_t {
  if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
    return 0;
  }
  const auto bytes = size * count;
  std::string_view line(data, bytes);
  constexpr std::string_view name = "content-encoding:";
  if (line.size() >= name.size() &&
      equal_ascii_case_insensitive(line.substr(0, name.size()), name)) {
    line.remove_prefix(name.size());
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
      line.remove_prefix(1);
    }
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' ||
                             line.back() == '\r' || line.back() == '\n')) {
      line.remove_suffix(1);
    }
    if (!line.empty() && !equal_ascii_case_insensitive(line, "identity")) {
      auto &buffer = *static_cast<response_buffer *>(context);
      buffer.unsupported_encoding = true;
      return 0;
    }
  }
  return bytes;
}

auto append_chunk(const char *data, std::size_t bytes, void *context) noexcept
    -> bool {
  auto &buffer = *static_cast<response_buffer *>(context);
  if (bytes > kMaxResponse - buffer.body.size()) {
    buffer.oversized = true;
    return false;
  }
  try {
    buffer.body.append(data, bytes);
  } catch (...) {
    buffer.error = std::current_exception();
    return false;
  }
  return true;
}

auto append_response(char *data, std::size_t size, std::size_t count,
                     void *context) noexcept -> std::size_t {
  if (size != 0 && count > kMaxResponse / size) {
    auto &buffer = *static_cast<response_buffer *>(context);
    buffer.oversized = true;
    return 0;
  }
  const auto bytes = size * count;
  return append_chunk(data, bytes, context) ? bytes : 0;
}

auto openssl_fallback(const std::string &path, const char *host,
                      unsigned short port, bool secure)
    -> metadata_http_response {
  static const openssl_module module;
  if (module.get == nullptr) {
    throw std::runtime_error("Neither libcurl nor the OpenSSL metadata module "
                             "is available: " +
                             module.error);
  }
  response_buffer buffer;
  int status = 0;
  constexpr std::size_t kErrorMessageBytes = 1024;
  std::array<char, kErrorMessageBytes> message{};
  const auto result =
      module.get(path.c_str(), host, port, secure, &append_chunk, &buffer,
                 &status, message.data(), message.size());
  if (buffer.error) {
    std::rethrow_exception(buffer.error);
  }
  if (buffer.oversized) {
    throw std::runtime_error("Metadata response exceeds 1 MiB.");
  }
  if (result != 0) {
    throw std::runtime_error(message[0] != '\0'
                                 ? message.data()
                                 : "OpenSSL metadata module failed.");
  }
  return {.status = status, .body = std::move(buffer.body)};
}

auto perform_request(const std::string &path, const char *host,
                     unsigned short port, bool secure, bool use_openssl)
    -> metadata_http_response {
  static const curl_api api;
  if (use_openssl || !api.supports_https) {
    return openssl_fallback(path, host, port, secure);
  }
  std::unique_ptr<CURL, decltype(api.cleanup)> curl(api.init(), api.cleanup);
  if (!curl) {
    throw std::runtime_error("libcurl initialization failed.");
  }
  response_buffer buffer;
  const auto url = std::string(secure ? "https://" : "http://") + host + ":" +
                   std::to_string(port) + path;
  const auto set = [&](CURLoption option, auto value) {
    const auto result = api.setopt(curl.get(), option, value);
    if (result != CURLE_OK) {
      throw std::runtime_error(std::string("libcurl configuration failed: ") +
                               api.strerror(result));
    }
  };
  set(CURLOPT_URL, url.c_str());
  set(CURLOPT_PROXY, "");
  set(CURLOPT_FOLLOWLOCATION, 0L);
  set(CURLOPT_SSL_VERIFYPEER, 1L);
  set(CURLOPT_SSL_VERIFYHOST, 2L);
  set(CURLOPT_ACCEPT_ENCODING, "identity");
  set(CURLOPT_HTTP_CONTENT_DECODING, 0L);
  constexpr auto kConnectTimeoutSeconds = 10L;
  constexpr auto kLowSpeedTimeoutSeconds = 30L;
  set(CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
  set(CURLOPT_LOW_SPEED_LIMIT, 1L);
  set(CURLOPT_LOW_SPEED_TIME, kLowSpeedTimeoutSeconds);
  set(CURLOPT_NOSIGNAL, 1L);
  set(CURLOPT_WRITEFUNCTION, &append_response);
  set(CURLOPT_WRITEDATA, &buffer);
  set(CURLOPT_HEADERFUNCTION, &inspect_header);
  set(CURLOPT_HEADERDATA, &buffer);
  const auto result = api.perform(curl.get());
  if (buffer.error) {
    std::rethrow_exception(buffer.error);
  }
  if (buffer.oversized) {
    throw std::runtime_error("Metadata response exceeds 1 MiB.");
  }
  if (buffer.unsupported_encoding) {
    throw std::runtime_error("Unsupported metadata Content-Encoding.");
  }
  if (result != CURLE_OK) {
    throw std::runtime_error(std::string("libcurl request failed: ") +
                             api.strerror(result));
  }
  // CURLINFO_RESPONSE_CODE requires a pointer to long.
  // NOLINTNEXTLINE(google-runtime-int)
  long status = 0;
  const auto info_result =
      api.getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &status);
  if (info_result != CURLE_OK) {
    throw std::runtime_error(std::string("libcurl status query failed: ") +
                             api.strerror(info_result));
  }
  return {.status = static_cast<int>(status), .body = std::move(buffer.body)};
}

} // namespace

auto metadata_http_get(const std::string &path) -> metadata_http_response {
  constexpr std::uint16_t kHttpsPort = 443;
  return perform_request(path, "www.ebi.ac.uk", kHttpsPort, true, false);
}

#ifdef SPRING_METADATA_TESTING
auto metadata_http_get_for_test(const std::string &path, unsigned short port,
                                bool secure, bool use_openssl)
    -> metadata_http_response {
  return perform_request(path, "127.0.0.1", port, secure, use_openssl);
}
#endif

} // namespace spring
#else
#error "No SRA metadata HTTP backend for this platform"
#endif
