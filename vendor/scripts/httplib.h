//
//  httplib.h
//
//  Copyright (c) 2026 Yuji Hirose. All rights reserved.
//  MIT License
//

#if defined(__linux__)

#ifndef CPPHTTPLIB_HTTPLIB_H
#define CPPHTTPLIB_HTTPLIB_H

#define CPPHTTPLIB_VERSION "0.73.0"
#define CPPHTTPLIB_VERSION_NUM "0x004900"

#if defined(__SANITIZE_THREAD__)
#define CPPHTTPLIB_THREAD_SANITIZER
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define CPPHTTPLIB_THREAD_SANITIZER
#endif
#endif

#ifndef CPPHTTPLIB_KEEPALIVE_TIMEOUT_SECOND
#define CPPHTTPLIB_KEEPALIVE_TIMEOUT_SECOND 5
#endif

#ifndef CPPHTTPLIB_KEEPALIVE_PARKING
#define CPPHTTPLIB_KEEPALIVE_PARKING true
#endif

#ifndef CPPHTTPLIB_KEEPALIVE_TIMEOUT_CHECK_INTERVAL_USECOND
#define CPPHTTPLIB_KEEPALIVE_TIMEOUT_CHECK_INTERVAL_USECOND 10000
#endif

#ifndef CPPHTTPLIB_KEEPALIVE_MAX_COUNT
#define CPPHTTPLIB_KEEPALIVE_MAX_COUNT 100
#endif

#ifndef CPPHTTPLIB_CONNECTION_TIMEOUT_SECOND
#define CPPHTTPLIB_CONNECTION_TIMEOUT_SECOND 300
#endif

#ifndef CPPHTTPLIB_CONNECTION_TIMEOUT_USECOND
#define CPPHTTPLIB_CONNECTION_TIMEOUT_USECOND 0
#endif

#ifndef CPPHTTPLIB_CONNECTION_ATTEMPT_DELAY_MSECOND
#define CPPHTTPLIB_CONNECTION_ATTEMPT_DELAY_MSECOND 250
#endif

#ifndef CPPHTTPLIB_SERVER_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_SERVER_READ_TIMEOUT_SECOND 5
#endif

#ifndef CPPHTTPLIB_SERVER_READ_TIMEOUT_USECOND
#define CPPHTTPLIB_SERVER_READ_TIMEOUT_USECOND 0
#endif

#ifndef CPPHTTPLIB_SERVER_WRITE_TIMEOUT_SECOND
#define CPPHTTPLIB_SERVER_WRITE_TIMEOUT_SECOND 5
#endif

#ifndef CPPHTTPLIB_SERVER_WRITE_TIMEOUT_USECOND
#define CPPHTTPLIB_SERVER_WRITE_TIMEOUT_USECOND 0
#endif

#ifndef CPPHTTPLIB_CLIENT_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_CLIENT_READ_TIMEOUT_SECOND 300
#endif

#ifndef CPPHTTPLIB_CLIENT_READ_TIMEOUT_USECOND
#define CPPHTTPLIB_CLIENT_READ_TIMEOUT_USECOND 0
#endif

#ifndef CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_SECOND
#define CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_SECOND 5
#endif

#ifndef CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_USECOND
#define CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_USECOND 0
#endif

#ifndef CPPHTTPLIB_CLIENT_MAX_TIMEOUT_MSECOND
#define CPPHTTPLIB_CLIENT_MAX_TIMEOUT_MSECOND 0
#endif

#ifndef CPPHTTPLIB_EXPECT_100_THRESHOLD
#define CPPHTTPLIB_EXPECT_100_THRESHOLD 1024
#endif

#ifndef CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND
#define CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND 1000
#endif

#ifndef CPPHTTPLIB_WAIT_EARLY_SERVER_RESPONSE_THRESHOLD
#define CPPHTTPLIB_WAIT_EARLY_SERVER_RESPONSE_THRESHOLD (1024 * 1024)
#endif

#ifndef CPPHTTPLIB_WAIT_EARLY_SERVER_RESPONSE_TIMEOUT_MSECOND
#define CPPHTTPLIB_WAIT_EARLY_SERVER_RESPONSE_TIMEOUT_MSECOND 50
#endif

#ifndef CPPHTTPLIB_IDLE_INTERVAL_SECOND
#define CPPHTTPLIB_IDLE_INTERVAL_SECOND 0
#endif

#ifndef CPPHTTPLIB_IDLE_INTERVAL_USECOND
#define CPPHTTPLIB_IDLE_INTERVAL_USECOND 0
#endif

#ifndef CPPHTTPLIB_REQUEST_URI_MAX_LENGTH
#define CPPHTTPLIB_REQUEST_URI_MAX_LENGTH 8192
#endif

#ifndef CPPHTTPLIB_HEADER_MAX_LENGTH
#define CPPHTTPLIB_HEADER_MAX_LENGTH 8192
#endif

#ifndef CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH
#define CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH 32768
#endif

#ifndef CPPHTTPLIB_HEADER_MAX_COUNT
#define CPPHTTPLIB_HEADER_MAX_COUNT 100
#endif

#ifndef CPPHTTPLIB_REDIRECT_MAX_COUNT
#define CPPHTTPLIB_REDIRECT_MAX_COUNT 20
#endif

#ifndef CPPHTTPLIB_INTERIM_RESPONSE_MAX_COUNT
#define CPPHTTPLIB_INTERIM_RESPONSE_MAX_COUNT 100
#endif

#ifndef CPPHTTPLIB_MULTIPART_FORM_DATA_FILE_MAX_COUNT
#define CPPHTTPLIB_MULTIPART_FORM_DATA_FILE_MAX_COUNT 1024
#endif

#ifndef CPPHTTPLIB_PAYLOAD_MAX_LENGTH
#define CPPHTTPLIB_PAYLOAD_MAX_LENGTH (100 * 1024 * 1024)
#endif

#ifndef CPPHTTPLIB_UNREAD_PAYLOAD_MAX_LENGTH
#define CPPHTTPLIB_UNREAD_PAYLOAD_MAX_LENGTH (256 * 1024)
#endif

#ifndef CPPHTTPLIB_SSE_MAX_EVENT_LENGTH
#define CPPHTTPLIB_SSE_MAX_EVENT_LENGTH (16 * 1024 * 1024)
#endif

#ifndef CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH
#define CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH 8192
#endif

#ifndef CPPHTTPLIB_STATIC_FILE_COMPRESSION_MIN_LENGTH

#define CPPHTTPLIB_STATIC_FILE_COMPRESSION_MIN_LENGTH 1400
#endif

#ifndef CPPHTTPLIB_STATIC_FILE_COMPRESSION_MAX_LENGTH
#define CPPHTTPLIB_STATIC_FILE_COMPRESSION_MAX_LENGTH (4 * 1024 * 1024)
#endif

#ifndef CPPHTTPLIB_RANGE_MAX_COUNT
#define CPPHTTPLIB_RANGE_MAX_COUNT 1024
#endif

#ifndef CPPHTTPLIB_REGEX_ROUTE_PATH_MAX_LENGTH
#define CPPHTTPLIB_REGEX_ROUTE_PATH_MAX_LENGTH 256
#endif

#ifndef CPPHTTPLIB_TCP_NODELAY
#define CPPHTTPLIB_TCP_NODELAY false
#endif

#ifndef CPPHTTPLIB_IPV6_V6ONLY
#define CPPHTTPLIB_IPV6_V6ONLY false
#endif

#ifndef CPPHTTPLIB_RECV_BUFSIZ
#define CPPHTTPLIB_RECV_BUFSIZ size_t(16384u)
#endif

#ifndef CPPHTTPLIB_SEND_BUFSIZ
#define CPPHTTPLIB_SEND_BUFSIZ size_t(16384u)
#endif

#ifndef CPPHTTPLIB_COMPRESSION_BUFSIZ
#define CPPHTTPLIB_COMPRESSION_BUFSIZ size_t(16384u)
#endif

#ifndef CPPHTTPLIB_THREAD_POOL_COUNT
#define CPPHTTPLIB_THREAD_POOL_COUNT                                           \
  ((std::max)(8u, std::thread::hardware_concurrency() > 0                      \
                      ? std::thread::hardware_concurrency() - 1                \
                      : 0))
#endif

#ifndef CPPHTTPLIB_THREAD_POOL_MAX_COUNT
#define CPPHTTPLIB_THREAD_POOL_MAX_COUNT (CPPHTTPLIB_THREAD_POOL_COUNT * 4)
#endif

#ifndef CPPHTTPLIB_THREAD_POOL_IDLE_TIMEOUT
#define CPPHTTPLIB_THREAD_POOL_IDLE_TIMEOUT 3
#endif

#ifndef CPPHTTPLIB_RECV_FLAGS
#define CPPHTTPLIB_RECV_FLAGS 0
#endif

#ifndef CPPHTTPLIB_SEND_FLAGS
#define CPPHTTPLIB_SEND_FLAGS 0
#endif

#ifndef CPPHTTPLIB_LISTEN_BACKLOG
#define CPPHTTPLIB_LISTEN_BACKLOG 128
#endif

#ifndef CPPHTTPLIB_MAX_LINE_LENGTH
#define CPPHTTPLIB_MAX_LINE_LENGTH 32768
#endif

static_assert(CPPHTTPLIB_REQUEST_URI_MAX_LENGTH > 0,
              "CPPHTTPLIB_REQUEST_URI_MAX_LENGTH must be positive");
static_assert(CPPHTTPLIB_HEADER_MAX_LENGTH > 0,
              "CPPHTTPLIB_HEADER_MAX_LENGTH must be positive");
static_assert(CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH > 0,
              "CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH must be positive");
static_assert(CPPHTTPLIB_HEADER_MAX_COUNT > 0,
              "CPPHTTPLIB_HEADER_MAX_COUNT must be positive");
static_assert(CPPHTTPLIB_MAX_LINE_LENGTH > 0,
              "CPPHTTPLIB_MAX_LINE_LENGTH must be positive");

#ifndef CPPHTTPLIB_WEBSOCKET_MAX_PAYLOAD_LENGTH
#define CPPHTTPLIB_WEBSOCKET_MAX_PAYLOAD_LENGTH 16777216
#endif

#ifdef CPPHTTPLIB_WEBSOCKET_READ_TIMEOUT_SECOND
#pragma message(                                                               \
    "CPPHTTPLIB_WEBSOCKET_READ_TIMEOUT_SECOND is deprecated; define "          \
    "CPPHTTPLIB_WEBSOCKET_CLIENT_READ_TIMEOUT_SECOND and/or "                  \
    "CPPHTTPLIB_WEBSOCKET_SERVER_READ_TIMEOUT_SECOND instead")
#ifndef CPPHTTPLIB_WEBSOCKET_CLIENT_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_WEBSOCKET_CLIENT_READ_TIMEOUT_SECOND                        \
  CPPHTTPLIB_WEBSOCKET_READ_TIMEOUT_SECOND
#endif
#ifndef CPPHTTPLIB_WEBSOCKET_SERVER_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_WEBSOCKET_SERVER_READ_TIMEOUT_SECOND                        \
  CPPHTTPLIB_WEBSOCKET_READ_TIMEOUT_SECOND
#endif
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_CLIENT_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_WEBSOCKET_CLIENT_READ_TIMEOUT_SECOND 0
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_SERVER_READ_TIMEOUT_SECOND
#define CPPHTTPLIB_WEBSOCKET_SERVER_READ_TIMEOUT_SECOND 300
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_CLOSE_TIMEOUT_SECOND
#define CPPHTTPLIB_WEBSOCKET_CLOSE_TIMEOUT_SECOND 5
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_PING_INTERVAL_SECOND
#define CPPHTTPLIB_WEBSOCKET_PING_INTERVAL_SECOND 30
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_MAX_MISSED_PONGS
#define CPPHTTPLIB_WEBSOCKET_MAX_MISSED_PONGS 0
#endif

#ifndef CPPHTTPLIB_WEBSOCKET_TCP_NODELAY
#define CPPHTTPLIB_WEBSOCKET_TCP_NODELAY true
#endif

#include <arpa/inet.h>
#if !defined(_AIX) && !defined(__MVS__)
#include <ifaddrs.h>
#endif
#ifdef __MVS__
#include <strings.h>
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif
#endif
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <resolv.h>
#undef _res
#include <csignal>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using socket_t = int;
#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#endif

#if defined(__APPLE__) || defined(__FreeBSD__)
#define CPPHTTPLIB_KQUEUE_POLLER
#include <sys/event.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <errno.h>
#include <exception>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <system_error>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__APPLE__) && defined(__clang__) &&                                \
    !defined(CPPHTTPLIB_DISABLE_MACOSX_AUTOMATIC_ROOT_CERTIFICATES) &&         \
    (defined(CPPHTTPLIB_OPENSSL_SUPPORT) ||                                    \
     defined(CPPHTTPLIB_WOLFSSL_SUPPORT))
#if TARGET_OS_OSX
#define CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN
#endif
#endif

#if defined(CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN) &&                      \
    defined(__APPLE__) && !TARGET_OS_OSX
#error                                                                         \
    "CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN is only supported on macOS. On iOS/tvOS/watchOS, supply a CA bundle via set_ca_cert_path()."
#endif

#if defined(_WIN32) &&                                                         \
    !defined(CPPHTTPLIB_DISABLE_WINDOWS_AUTOMATIC_ROOT_CERTIFICATES_UPDATE)
#define CPPHTTPLIB_WINDOWS_AUTOMATIC_ROOT_CERTIFICATES_UPDATE
#endif

#if defined(CPPHTTPLIB_USE_NON_BLOCKING_GETADDRINFO) ||                        \
    defined(CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN)
#if TARGET_OS_MAC && defined(__clang__)
#include <CFNetwork/CFHost.h>
#include <CoreFoundation/CoreFoundation.h>
#endif
#endif

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <iostream>
#include <sstream>

#if defined(OPENSSL_IS_BORINGSSL) || defined(LIBRESSL_VERSION_NUMBER)
#if OPENSSL_VERSION_NUMBER < 0x1010107f
#error Please use OpenSSL or a current version of BoringSSL
#endif
#define SSL_get1_peer_certificate SSL_get_peer_certificate
#elif OPENSSL_VERSION_NUMBER < 0x30000000L
#error Sorry, OpenSSL versions prior to 3.0.0 are not supported
#endif

#define CPPHTTPLIB_SSL_ENABLED

namespace httplib {

namespace detail {

template <class T, class... Args>
typename std::enable_if<!std::is_array<T>::value, std::unique_ptr<T>>::type
make_unique(Args &&...args) {
  return std::unique_ptr<T>(new T(std::forward<Args>(args)...));
}

template <class T>
typename std::enable_if<std::is_array<T>::value, std::unique_ptr<T>>::type
make_unique(std::size_t n) {
  typedef typename std::remove_extent<T>::type RT;
  return std::unique_ptr<T>(new RT[n]);
}

inline bool is_ascii_digit(char c) { return '0' <= c && c <= '9'; }

inline bool is_ascii_alpha(char c) {
  return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z');
}

inline bool is_ascii_alnum(char c) {
  return is_ascii_digit(c) || is_ascii_alpha(c);
}

namespace case_ignore {

inline unsigned char to_lower(int c) {
  const static unsigned char table[256] = {
      0,   1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,  14,
      15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,
      30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,  41,  42,  43,  44,
      45,  46,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,  58,  59,
      60,  61,  62,  63,  64,  97,  98,  99,  100, 101, 102, 103, 104, 105, 106,
      107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121,
      122, 91,  92,  93,  94,  95,  96,  97,  98,  99,  100, 101, 102, 103, 104,
      105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119,
      120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134,
      135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
      150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164,
      165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179,
      180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 224, 225, 226,
      227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241,
      242, 243, 244, 245, 246, 215, 248, 249, 250, 251, 252, 253, 254, 223, 224,
      225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239,
      240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254,
      255,
  };
  return table[(unsigned char)(char)c];
}

inline std::string to_lower(const std::string &s) {
  std::string result = s;
  std::transform(
      result.begin(), result.end(), result.begin(),
      [](unsigned char c) { return static_cast<char>(to_lower(c)); });
  return result;
}

inline bool equal(const std::string &a, const std::string &b) {
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char ca, char cb) {
           return to_lower(ca) == to_lower(cb);
         });
}

template <size_t N>
inline bool equal(const std::string &a, const char (&b)[N]) {
  return a.size() == N - 1 &&
         std::equal(a.begin(), a.end(), b, [](char ca, char cb) {
           return to_lower(ca) == to_lower(cb);
         });
}

struct equal_to {
  bool operator()(const std::string &a, const std::string &b) const {
    return equal(a, b);
  }
};

struct hash {
  size_t operator()(const std::string &key) const {
    size_t h = 0;
    for (auto c : key) {

      h = (((std::numeric_limits<size_t>::max)() >> 6) & h * 33) ^
          static_cast<unsigned char>(to_lower(c));
    }
    return h;
  }
};

template <typename T>
using unordered_set = std::unordered_set<T, detail::case_ignore::hash,
                                         detail::case_ignore::equal_to>;

} // namespace case_ignore

struct scope_exit {
  explicit scope_exit(std::function<void(void)> &&f)
      : exit_function(std::move(f)), execute_on_destruction{true} {}

  scope_exit(scope_exit &&rhs) noexcept
      : exit_function(std::move(rhs.exit_function)),
        execute_on_destruction{rhs.execute_on_destruction} {
    rhs.release();
  }

  ~scope_exit() {
    if (execute_on_destruction) {
      this->exit_function();
    }
  }

  void release() { this->execute_on_destruction = false; }

private:
  scope_exit(const scope_exit &) = delete;
  void operator=(const scope_exit &) = delete;
  scope_exit &operator=(scope_exit &&) = delete;

  std::function<void(void)> exit_function;
  bool execute_on_destruction;
};

template <typename T> struct from_chars_result {
  const char *ptr;
  std::errc ec;
};

template <typename T>
inline from_chars_result<T> from_chars(const char *first, const char *last,
                                       T &value, int base = 10) {
  value = 0;
  const char *p = first;
  bool negative = false;

  if (p != last && *p == '-') {
    negative = true;
    ++p;
  }
  if (p == last) {
    return {first, std::errc::invalid_argument};
  }

  auto radix = static_cast<T>(base);
  T result = 0;
  for (; p != last; ++p) {
    char c = *p;
    int digit = -1;
    if (is_ascii_digit(c)) {
      digit = c - '0';
    } else if ('a' <= c && c <= 'z') {
      digit = c - 'a' + 10;
    } else if ('A' <= c && c <= 'Z') {
      digit = c - 'A' + 10;
    } else {
      break;
    }

    if (digit < 0 || digit >= base) {
      break;
    }
    auto d = static_cast<T>(digit);
    if (result > ((std::numeric_limits<T>::max)() - d) / radix) {
      return {p, std::errc::result_out_of_range};
    }
    result = result * radix + d;
  }

  if (p == first || (negative && p == first + 1)) {
    return {first, std::errc::invalid_argument};
  }

  value = negative ? T(0) - result : result;
  return {p, std::errc{}};
}

inline from_chars_result<double> from_chars(const char *first, const char *last,
                                            double &value) {
  value = 0.0;
  const char *p = first;

  static const double powers_of_ten[] = {
      1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8, 1e9,
      1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18};
  const int max_frac_digits =
      static_cast<int>(sizeof(powers_of_ten) / sizeof(powers_of_ten[0])) - 1;

  uint64_t mantissa = 0;
  int frac_digits = 0;
  bool seen_digit = false;

  const uint64_t limit = ((std::numeric_limits<uint64_t>::max)() - 9) / 10;
  auto accumulate = [&](char c) {
    if (mantissa <= limit) {
      mantissa = mantissa * 10 + static_cast<uint64_t>(c - '0');
      return true;
    }
    return false;
  };

  for (; p != last && is_ascii_digit(*p); ++p) {
    seen_digit = true;
    accumulate(*p);
  }

  if (p != last && *p == '.') {
    ++p;
    for (; p != last && is_ascii_digit(*p); ++p) {
      seen_digit = true;
      if (frac_digits < max_frac_digits && accumulate(*p)) {
        ++frac_digits;
      }
    }
  }

  if (!seen_digit) {
    return {first, std::errc::invalid_argument};
  }

  value = static_cast<double>(mantissa) / powers_of_ten[frac_digits];
  return {p, std::errc{}};
}

inline bool parse_int_in_range(const char *s, size_t len, int lo, int hi,
                               int &out) {
  int val = 0;
  auto r = from_chars(s, s + len, val);
  if (r.ec != std::errc{} || r.ptr != s + len || val < lo || val > hi) {
    return false;
  }
  out = val;
  return true;
}

inline bool parse_port(const char *s, size_t len, int &port) {
  return parse_int_in_range(s, len, 1, 65535, port);
}

inline bool parse_port(const std::string &s, int &port) {
  return parse_port(s.data(), s.size(), port);
}

struct UrlComponents {
  std::string scheme;
  std::string host;
  std::string port;
  std::string path;
  std::string query;
};

inline bool parse_url(const std::string &url, UrlComponents &uc) {
  uc = {};
  size_t pos = 0;

  auto sep = url.find("://");
  if (sep < url.find_first_of("/?#")) {

    uc.scheme = case_ignore::to_lower(url.substr(0, sep));

    if (uc.scheme.empty()) {
      return false;
    }
    for (auto c : uc.scheme) {
      if (c < 'a' || c > 'z') {
        return false;
      }
    }

    pos = sep + 3;
  } else if (url.compare(0, 2, "//") == 0) {
    pos = 2;
  }

  auto has_authority_prefix = pos > 0;
  auto has_authority = has_authority_prefix || (!url.empty() && url[0] != '/' &&
                                                url[0] != '?' && url[0] != '#');
  if (has_authority) {

    if (url.find_first_of("@\\", pos) < url.find_first_of("/?#", pos)) {
      return false;
    }

    if (pos < url.size() && url[pos] == '[') {
      auto close = url.find(']', pos);
      if (close == std::string::npos) {
        return false;
      }
      uc.host = url.substr(pos + 1, close - pos - 1);

      if (uc.host.empty()) {
        return false;
      }
      for (auto c : uc.host) {
        if (!(is_ascii_digit(c) || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F') || c == ':')) {
          return false;
        }
      }

      pos = close + 1;

      if (pos < url.size()) {
        auto c = url[pos];
        if (c != ':' && c != '/' && c != '?' && c != '#') {
          return false;
        }
      }
    } else {
      auto end = url.find_first_of(":/?#", pos);
      if (end == std::string::npos) {
        end = url.size();
      }
      uc.host = url.substr(pos, end - pos);
      pos = end;
    }

    if (pos < url.size() && url[pos] == ':') {
      ++pos;
      auto end = url.find_first_of("/?#", pos);
      if (end == std::string::npos) {
        end = url.size();
      }
      uc.port = url.substr(pos, end - pos);
      pos = end;
    }

    if (!has_authority_prefix && pos < url.size()) {
      uc.host.clear();
      uc.port.clear();
      pos = 0;
    }
  }

  if (pos < url.size() && url[pos] != '?' && url[pos] != '#') {
    auto end = url.find_first_of("?#", pos);
    if (end == std::string::npos) {
      end = url.size();
    }
    uc.path = url.substr(pos, end - pos);
    pos = end;
  }

  if (pos < url.size() && url[pos] == '?') {
    auto end = url.find('#', pos);
    if (end == std::string::npos) {
      end = url.size();
    }
    uc.query = url.substr(pos, end - pos);
  }

  return true;
}

inline std::string remove_dot_segments(const std::string &path) {
  std::string out;
  size_t i = 0;
  while (i < path.size()) {
    auto next = (std::min)(path.find('/', i + 1), path.size());
    auto segment = path.substr(i + 1, next - i - 1);
    auto is_last = next == path.size();
    if (segment == "." || segment == "..") {
      if (segment == "..") {
        out.erase((std::min)(out.rfind('/'), out.size()));
      }
      if (is_last) {
        out += '/';
      }
    } else {
      out += '/';
      out += segment;
    }
    i = next;
  }
  if (out.empty()) {
    out = "/";
  }
  return out;
}

inline std::string resolve_relative_location(const std::string &location,
                                             const std::string &base) {
  if (location.empty() || location[0] == '/') {
    return location;
  }

  if (location.find(':') < location.find_first_of("/?#")) {
    return location;
  }

  auto on_this_host = [](std::string path) -> std::string {
    if (path.compare(0, 2, "//") == 0) {
      path.insert(0, "/.");
    }
    return path;
  };

  if (location[0] == '#') {
    return on_this_host(base.substr(0, base.find('#')) + location);
  }

  auto base_path = base.substr(0, base.find_first_of("?#"));
  if (location[0] == '?') {
    return on_this_host(base_path + location);
  }

  if (base_path.empty() || base_path[0] != '/') {
    base_path = "/";
  }
  auto merged = base_path.substr(0, base_path.rfind('/') + 1) + location;

  auto path_end = (std::min)(merged.find_first_of("?#"), merged.size());
  return on_this_host(remove_dot_segments(merged.substr(0, path_end)) +
                      merged.substr(path_end));
}

} // namespace detail

enum class SSLVerifierResponse {

  NoDecisionMade,

  CertificateAccepted,

  CertificateRejected
};

enum class SystemCAMode { Auto, Enabled, Disabled };

enum StatusCode {

  Continue_100 = 100,
  SwitchingProtocol_101 = 101,
  Processing_102 = 102,
  EarlyHints_103 = 103,

  OK_200 = 200,
  Created_201 = 201,
  Accepted_202 = 202,
  NonAuthoritativeInformation_203 = 203,
  NoContent_204 = 204,
  ResetContent_205 = 205,
  PartialContent_206 = 206,
  MultiStatus_207 = 207,
  AlreadyReported_208 = 208,
  IMUsed_226 = 226,

  MultipleChoices_300 = 300,
  MovedPermanently_301 = 301,
  Found_302 = 302,
  SeeOther_303 = 303,
  NotModified_304 = 304,
  UseProxy_305 = 305,
  unused_306 = 306,
  TemporaryRedirect_307 = 307,
  PermanentRedirect_308 = 308,

  BadRequest_400 = 400,
  Unauthorized_401 = 401,
  PaymentRequired_402 = 402,
  Forbidden_403 = 403,
  NotFound_404 = 404,
  MethodNotAllowed_405 = 405,
  NotAcceptable_406 = 406,
  ProxyAuthenticationRequired_407 = 407,
  RequestTimeout_408 = 408,
  Conflict_409 = 409,
  Gone_410 = 410,
  LengthRequired_411 = 411,
  PreconditionFailed_412 = 412,
  PayloadTooLarge_413 = 413,
  UriTooLong_414 = 414,
  UnsupportedMediaType_415 = 415,
  RangeNotSatisfiable_416 = 416,
  ExpectationFailed_417 = 417,
  ImATeapot_418 = 418,
  MisdirectedRequest_421 = 421,
  UnprocessableContent_422 = 422,
  Locked_423 = 423,
  FailedDependency_424 = 424,
  TooEarly_425 = 425,
  UpgradeRequired_426 = 426,
  PreconditionRequired_428 = 428,
  TooManyRequests_429 = 429,
  RequestHeaderFieldsTooLarge_431 = 431,
  UnavailableForLegalReasons_451 = 451,

  InternalServerError_500 = 500,
  NotImplemented_501 = 501,
  BadGateway_502 = 502,
  ServiceUnavailable_503 = 503,
  GatewayTimeout_504 = 504,
  HttpVersionNotSupported_505 = 505,
  VariantAlsoNegotiates_506 = 506,
  InsufficientStorage_507 = 507,
  LoopDetected_508 = 508,
  NotExtended_510 = 510,
  NetworkAuthenticationRequired_511 = 511,
};

namespace detail {

template <typename Mapped, typename KeyEqual> class insertion_ordered_multimap {
public:
  using key_type = std::string;
  using mapped_type = Mapped;
  using value_type = std::pair<std::string, Mapped>;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using reference = value_type &;
  using const_reference = const value_type &;

private:
  static size_type npos() { return static_cast<size_type>(-1); }

  static bool keys_equal(const std::string &a, const std::string &b) {
    return KeyEqual()(a, b);
  }

  template <typename V> class iterator_t {
  public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = insertion_ordered_multimap::value_type;
    using difference_type = insertion_ordered_multimap::difference_type;
    using pointer = V *;
    using reference = V &;

    iterator_t() : data_(nullptr), idx_(0), size_(0), key_idx_(npos()) {}

    template <typename U,
              typename std::enable_if<std::is_convertible<U *, V *>::value,
                                      int>::type = 0>
    iterator_t(const iterator_t<U> &rhs)
        : data_(rhs.data_), idx_(rhs.idx_), size_(rhs.size_),
          key_idx_(rhs.key_idx_) {}

    reference operator*() const { return data_[idx_]; }
    pointer operator->() const { return data_ + idx_; }

    iterator_t &operator++() {

      if (idx_ >= size_) {
        return *this;
      }
      ++idx_;
      if (key_idx_ != npos()) {
        while (idx_ < size_ && !matches(idx_)) {
          ++idx_;
        }
      }
      return *this;
    }

    iterator_t operator++(int) {
      auto tmp = *this;
      ++*this;
      return tmp;
    }

    iterator_t &operator--() {
      if (idx_ == 0) {
        return *this;
      }
      --idx_;
      if (key_idx_ != npos()) {
        while (idx_ > 0 && !matches(idx_)) {
          --idx_;
        }
      }
      return *this;
    }

    iterator_t operator--(int) {
      auto tmp = *this;
      --*this;
      return tmp;
    }

    template <typename U> bool operator==(const iterator_t<U> &rhs) const {
      return idx_ == rhs.idx_;
    }

    template <typename U> bool operator!=(const iterator_t<U> &rhs) const {
      return idx_ != rhs.idx_;
    }

  private:
    friend class insertion_ordered_multimap;
    template <typename> friend class iterator_t;

    iterator_t(V *data, size_type idx, size_type size, size_type key_idx)
        : data_(data), idx_(idx), size_(size), key_idx_(key_idx) {}

    bool matches(size_type i) const {
      return keys_equal(data_[i].first, data_[key_idx_].first);
    }

    V *data_;
    size_type idx_;
    size_type size_;
    size_type key_idx_;
  };

public:
  using iterator = iterator_t<value_type>;
  using const_iterator = iterator_t<const value_type>;

  insertion_ordered_multimap() = default;
  insertion_ordered_multimap(std::initializer_list<value_type> il)
      : entries_(il) {}
  template <typename InputIt>
  insertion_ordered_multimap(InputIt first, InputIt last)
      : entries_(first, last) {}

  iterator begin() { return make_iter(0, npos()); }
  iterator end() { return make_iter(entries_.size(), npos()); }
  const_iterator begin() const { return make_citer(0, npos()); }
  const_iterator end() const { return make_citer(entries_.size(), npos()); }
  const_iterator cbegin() const { return begin(); }
  const_iterator cend() const { return end(); }

  bool empty() const { return entries_.empty(); }
  size_type size() const { return entries_.size(); }
  void clear() { entries_.clear(); }
  void swap(insertion_ordered_multimap &rhs) { entries_.swap(rhs.entries_); }

  iterator insert(const value_type &val) {
    entries_.push_back(val);
    return make_iter(entries_.size() - 1, npos());
  }

  iterator insert(value_type &&val) {
    entries_.push_back(std::move(val));
    return make_iter(entries_.size() - 1, npos());
  }

  template <typename... Args> iterator emplace(Args &&...args) {
    entries_.emplace_back(std::forward<Args>(args)...);
    return make_iter(entries_.size() - 1, npos());
  }

  template <typename... Args> iterator emplace_front(Args &&...args) {
    entries_.emplace(entries_.begin(), std::forward<Args>(args)...);
    return make_iter(0, npos());
  }

  iterator find(const std::string &key) {
    auto i = index_of(key);
    return i == npos() ? end() : make_iter(i, i);
  }

  const_iterator find(const std::string &key) const {
    auto i = index_of(key);
    return i == npos() ? end() : make_citer(i, i);
  }

  size_type count(const std::string &key) const {
    size_type n = 0;
    for (const auto &entry : entries_) {
      if (keys_equal(entry.first, key)) {
        n++;
      }
    }
    return n;
  }

  std::pair<iterator, iterator> equal_range(const std::string &key) {
    auto i = index_of(key);
    return i == npos() ? std::make_pair(end(), end())
                       : std::make_pair(make_iter(i, i), end());
  }

  std::pair<const_iterator, const_iterator>
  equal_range(const std::string &key) const {
    auto i = index_of(key);
    return i == npos() ? std::make_pair(end(), end())
                       : std::make_pair(make_citer(i, i), end());
  }

  size_type erase(const std::string &key) {
    auto before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [key](const value_type &entry) {
                                    return keys_equal(entry.first, key);
                                  }),
                   entries_.end());
    return before - entries_.size();
  }

  iterator erase(const_iterator pos) {
    entries_.erase(entries_.begin() + static_cast<difference_type>(pos.idx_));
    return make_iter(pos.idx_, npos());
  }

  iterator erase(const_iterator first, const_iterator last) {
    auto from = first.idx_;
    auto to = last.idx_;
    if (from >= to) {
      return make_iter(from, npos());
    }

    auto begin_it = entries_.begin();
    auto from_it = begin_it + static_cast<difference_type>(from);
    auto to_it = begin_it + static_cast<difference_type>(to);

    if (first.key_idx_ == npos()) {
      entries_.erase(from_it, to_it);
    } else {
      auto key = entries_[first.key_idx_].first;
      auto keep = from_it;
      for (auto it = from_it; it != to_it; ++it) {
        if (!keys_equal(it->first, key)) {
          if (keep != it) {
            *keep = std::move(*it);
          }
          ++keep;
        }
      }
      if (keep != to_it) {
        keep = std::move(to_it, entries_.end(), keep);
      } else {
        keep = entries_.end();
      }
      entries_.erase(keep, entries_.end());
    }
    return make_iter(from, npos());
  }

  friend bool operator==(const insertion_ordered_multimap &lhs,
                         const insertion_ordered_multimap &rhs) {
    return lhs.entries_ == rhs.entries_;
  }

  friend bool operator!=(const insertion_ordered_multimap &lhs,
                         const insertion_ordered_multimap &rhs) {
    return !(lhs == rhs);
  }

private:
  size_type index_of(const std::string &key) const {
    for (size_type i = 0; i < entries_.size(); i++) {
      if (keys_equal(entries_[i].first, key)) {
        return i;
      }
    }
    return npos();
  }

  iterator make_iter(size_type idx, size_type key_idx) {
    return iterator(entries_.data(), idx, entries_.size(), key_idx);
  }

  const_iterator make_citer(size_type idx, size_type key_idx) const {
    return const_iterator(entries_.data(), idx, entries_.size(), key_idx);
  }

  std::vector<value_type> entries_;
};

} // namespace detail

using Headers =
    detail::insertion_ordered_multimap<std::string,
                                       detail::case_ignore::equal_to>;

using Params =
    detail::insertion_ordered_multimap<std::string, std::equal_to<std::string>>;
using Match = std::smatch;

struct Progress {
  size_t uploaded = 0;
  size_t upload_total = 0;
  size_t downloaded = 0;
  size_t download_total = 0;
};

using ProgressHandler = std::function<bool(const Progress &progress)>;

namespace detail {

using BodyProgress = std::function<bool(size_t current, size_t total)>;

}

namespace detail {

using any_type_id = const void *;

template <typename T> any_type_id any_typeid() noexcept {
  static const char id = 0;
  return &id;
}

struct any_storage {
  virtual ~any_storage() = default;
  virtual std::unique_ptr<any_storage> clone() const = 0;
  virtual any_type_id type_id() const noexcept = 0;
};

template <typename T> struct any_value final : any_storage {
  T value;
  template <typename U> explicit any_value(U &&v) : value(std::forward<U>(v)) {}
  std::unique_ptr<any_storage> clone() const override {
    return std::unique_ptr<any_storage>(new any_value<T>(value));
  }
  any_type_id type_id() const noexcept override { return any_typeid<T>(); }
};

} // namespace detail

class UserData {
public:
  UserData() = default;
  UserData(UserData &&) noexcept = default;
  UserData &operator=(UserData &&) noexcept = default;

  UserData(const UserData &o) {
    for (const auto &e : o.entries_) {
      if (e.second) {
        entries_[e.first] = e.second->clone();
      }
    }
  }

  UserData &operator=(const UserData &o) {
    if (this != &o) {
      entries_.clear();
      for (const auto &e : o.entries_) {
        if (e.second) {
          entries_[e.first] = e.second->clone();
        }
      }
    }
    return *this;
  }

  template <typename T> void set(const std::string &key, T &&value) {
    using D = typename std::decay<T>::type;
    entries_[key].reset(new detail::any_value<D>(std::forward<T>(value)));
  }

  template <typename T> T *get(const std::string &key) noexcept {
    auto it = entries_.find(key);
    if (it == entries_.end() || !it->second) {
      return nullptr;
    }
    if (it->second->type_id() != detail::any_typeid<T>()) {
      return nullptr;
    }
    return &static_cast<detail::any_value<T> *>(it->second.get())->value;
  }

  template <typename T> const T *get(const std::string &key) const noexcept {
    auto it = entries_.find(key);
    if (it == entries_.end() || !it->second) {
      return nullptr;
    }
    if (it->second->type_id() != detail::any_typeid<T>()) {
      return nullptr;
    }
    return &static_cast<const detail::any_value<T> *>(it->second.get())->value;
  }

  bool has(const std::string &key) const noexcept {
    return entries_.find(key) != entries_.end();
  }

  void erase(const std::string &key) { entries_.erase(key); }

  void clear() noexcept { entries_.clear(); }

private:
  std::unordered_map<std::string, std::unique_ptr<detail::any_storage>>
      entries_;
};

struct Response;
using ResponseHandler = std::function<bool(const Response &response)>;

struct FormData {
  std::string name;
  std::string content;
  std::string filename;
  std::string content_type;
  Headers headers;
};

struct FormField {
  std::string name;
  std::string content;
  Headers headers;
};

using FormFields =
    detail::insertion_ordered_multimap<FormField, std::equal_to<std::string>>;

using FormFiles =
    detail::insertion_ordered_multimap<FormData, std::equal_to<std::string>>;

struct MultipartFormData {
  FormFields fields;
  FormFiles files;

  std::string get_field(const std::string &key, size_t id = 0) const;
  std::vector<std::string> get_fields(const std::string &key) const;
  bool has_field(const std::string &key) const;
  size_t get_field_count(const std::string &key) const;

  FormData get_file(const std::string &key, size_t id = 0) const;
  std::vector<FormData> get_files(const std::string &key) const;
  bool has_file(const std::string &key) const;
  size_t get_file_count(const std::string &key) const;
};

struct UploadFormData {
  std::string name;
  std::string content;
  std::string filename;
  std::string content_type;
};
using UploadFormDataItems = std::vector<UploadFormData>;

class DataSink {
public:
  DataSink() : os(&sb_), sb_(*this) {}

  DataSink(const DataSink &) = delete;
  DataSink &operator=(const DataSink &) = delete;
  DataSink(DataSink &&) = delete;
  DataSink &operator=(DataSink &&) = delete;

  std::function<bool(const char *data, size_t data_len)> write;

  std::function<bool()> is_writable = []() { return true; };
  std::function<void()> done = []() {};
  std::function<void(const Headers &trailer)> done_with_trailer =
      [this](const Headers &) { done(); };

  std::ostream os;

private:
  class data_sink_streambuf final : public std::streambuf {
  public:
    explicit data_sink_streambuf(DataSink &sink) : sink_(sink) {}

  protected:
    std::streamsize xsputn(const char *s, std::streamsize n) override {
      if (sink_.write(s, static_cast<size_t>(n))) {
        return n;
      }
      return 0;
    }

    int_type overflow(int_type ch) override {
      if (traits_type::eq_int_type(ch, traits_type::eof())) {
        return traits_type::not_eof(ch);
      }
      auto c = traits_type::to_char_type(ch);
      if (sink_.write(&c, 1)) {
        return ch;
      }
      return traits_type::eof();
    }

  private:
    DataSink &sink_;
  };

  data_sink_streambuf sb_;
};

using ContentProvider =
    std::function<bool(size_t offset, size_t length, DataSink &sink)>;

using ContentProviderWithoutLength =
    std::function<bool(size_t offset, DataSink &sink)>;

using ContentProviderResourceReleaser = std::function<void(bool success)>;

struct FormDataProvider {
  std::string name;
  ContentProviderWithoutLength provider;
  std::string filename;
  std::string content_type;
};
using FormDataProviderItems = std::vector<FormDataProvider>;

inline FormDataProvider
make_file_provider(const std::string &name, const std::string &filepath,
                   const std::string &filename = std::string(),
                   const std::string &content_type = std::string()) {
  FormDataProvider fdp;
  fdp.name = name;
  fdp.filename = filename.empty() ? filepath : filename;
  fdp.content_type = content_type;
  fdp.provider = [filepath](size_t offset, DataSink &sink) -> bool {
    std::ifstream f(filepath, std::ios::binary);
    if (!f) {
      return false;
    }
    if (offset > 0) {
      f.seekg(static_cast<std::streamoff>(offset));
      if (!f.good()) {
        sink.done();
        return true;
      }
    }
    char buf[8192];
    f.read(buf, sizeof(buf));
    auto n = static_cast<size_t>(f.gcount());
    if (n > 0) {
      return sink.write(buf, n);
    }
    sink.done();
    return true;
  };
  return fdp;
}

inline std::pair<size_t, ContentProvider>
make_file_body(const std::string &filepath) {
  size_t size = 0;
  {
    std::ifstream f(filepath, std::ios::binary | std::ios::ate);
    if (!f) {
      return {0, ContentProvider{}};
    }
    size = static_cast<size_t>(f.tellg());
  }

  ContentProvider provider = [filepath](size_t offset, size_t length,
                                        DataSink &sink) -> bool {
    std::ifstream f(filepath, std::ios::binary);
    if (!f) {
      return false;
    }
    f.seekg(static_cast<std::streamoff>(offset));
    if (!f.good()) {
      return false;
    }
    char buf[8192];
    while (length > 0) {
      auto to_read = (std::min)(sizeof(buf), length);
      f.read(buf, static_cast<std::streamsize>(to_read));
      auto n = static_cast<size_t>(f.gcount());

      if (n == 0) {
        return false;
      }
      if (!sink.write(buf, n)) {
        return false;
      }
      length -= n;
    }
    return true;
  };
  return {size, std::move(provider)};
}

using ContentReceiverWithProgress = std::function<bool(
    const char *data, size_t data_length, size_t offset, size_t total_length)>;

using ContentReceiver =
    std::function<bool(const char *data, size_t data_length)>;

using FormDataHeader = std::function<bool(const FormData &file)>;

using Range = std::pair<ssize_t, ssize_t>;
using Ranges = std::vector<Range>;

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

using ctx_t = void *;
using session_t = void *;
using const_session_t = const void *;
using cert_t = void *;
using ca_store_t = void *;

enum class Version {
  TLS1_2 = 0x0303,
  TLS1_3 = 0x0304,
};

enum class SanType { DNS, IP, EMAIL, URI, OTHER };

struct SanEntry {
  SanType type;
  std::string value;
};

struct VerifyContext {
  session_t session;
  cert_t cert;
  int depth;
  bool preverify_ok;
  long error_code;
  const char *error_string;

  std::string subject_cn() const;
  std::string issuer_name() const;
  bool check_hostname(const char *hostname) const;
  std::vector<SanEntry> sans() const;
  bool validity(time_t &not_before, time_t &not_after) const;
  std::string serial() const;
};

using VerifyCallback = std::function<bool(const VerifyContext &ctx)>;

enum class ErrorCode : int {
  Success = 0,
  WantRead,
  WantWrite,
  PeerClosed,
  Fatal,
  SyscallError,
  CertVerifyFailed,
  HostnameMismatch,
};

struct TlsError {
  ErrorCode code = ErrorCode::Fatal;
  uint64_t backend_code = 0;
  int sys_errno = 0;

  static std::string verify_error_to_string(long error_code);
};

class PeerCert {
public:
  PeerCert();
  PeerCert(PeerCert &&other) noexcept;
  PeerCert &operator=(PeerCert &&other) noexcept;
  ~PeerCert();

  PeerCert(const PeerCert &) = delete;
  PeerCert &operator=(const PeerCert &) = delete;

  explicit operator bool() const;
  std::string subject_cn() const;
  std::string issuer_name() const;
  bool check_hostname(const char *hostname) const;
  std::vector<SanEntry> sans() const;
  bool validity(time_t &not_before, time_t &not_after) const;
  std::string serial() const;

private:
  explicit PeerCert(cert_t cert);
  cert_t cert_ = nullptr;
  friend PeerCert get_peer_cert_from_session(const_session_t session);
};

using ContextSetupCallback = std::function<bool(ctx_t ctx)>;

} // namespace tls
#endif

struct Request {
  std::string method;
  std::string path;
  std::string matched_route;
  Params params;
  Headers headers;
  Headers trailers;
  std::string body;

  std::string remote_addr;
  int remote_port = -1;
  std::string local_addr;
  int local_port = -1;

  std::string version;
  std::string target;
  MultipartFormData form;
  Ranges ranges;
  Match matches;
  std::unordered_map<std::string, std::string> path_params;
  std::function<bool()> is_connection_closed = []() { return true; };

  std::vector<std::string> accept_content_types;
  ResponseHandler response_handler;
  ContentReceiverWithProgress content_receiver;
  ProgressHandler progress_handler;

  bool has_header(const std::string &key) const;
  std::string get_header_value(const std::string &key, const char *def = "",
                               size_t id = 0) const;
  size_t get_header_value_u64(const std::string &key, size_t def = 0,
                              size_t id = 0) const;
  size_t get_header_value_count(const std::string &key) const;
  void set_header(const std::string &key, const std::string &val);

  bool has_trailer(const std::string &key) const;
  std::string get_trailer_value(const std::string &key, size_t id = 0) const;
  size_t get_trailer_value_count(const std::string &key) const;

  bool has_param(const std::string &key) const;
  std::string get_param_value(const std::string &key, size_t id = 0) const;
  std::vector<std::string> get_param_values(const std::string &key) const;
  size_t get_param_value_count(const std::string &key) const;

  bool is_multipart_form_data() const;

  bool body_read_started_ = false;
  bool body_consumed_ = false;
  bool expect_100_continue_pending_ = false;
  size_t redirect_count_ = CPPHTTPLIB_REDIRECT_MAX_COUNT;
  size_t content_length_ = 0;
  ContentProvider content_provider_;
  bool is_chunked_content_provider_ = false;
  size_t authorization_count_ = 0;
  std::chrono::time_point<std::chrono::steady_clock> start_time_ =
      (std::chrono::steady_clock::time_point::min)();

#ifdef CPPHTTPLIB_SSL_ENABLED
  tls::const_session_t ssl = nullptr;
  tls::PeerCert peer_cert() const;
  std::string sni() const;
#endif
};

namespace detail {

enum class EncodingType { None = 0, Gzip, Brotli, Zstd };

class OwnedContentProvider {
public:
  OwnedContentProvider() = default;
  OwnedContentProvider(const OwnedContentProvider &) = delete;
  OwnedContentProvider &operator=(const OwnedContentProvider &) = delete;
  OwnedContentProvider(OwnedContentProvider &&rhs) noexcept { swap(rhs); }
  OwnedContentProvider &operator=(OwnedContentProvider &&rhs) noexcept {

    OwnedContentProvider tmp(std::move(rhs));
    swap(tmp);
    return *this;
  }
  ~OwnedContentProvider() { release(); }

  void release() {
    ContentProviderResourceReleaser fn;
    fn.swap(releaser);
    if (fn) {
      fn(success);
    }
  }

  ContentProvider provider;
  ContentProviderResourceReleaser releaser;
  bool success = false;

private:
  void swap(OwnedContentProvider &rhs) noexcept {
    provider.swap(rhs.provider);
    releaser.swap(rhs.releaser);
    std::swap(success, rhs.success);
  }
};

} // namespace detail

struct Response {
  std::string version;
  int status = -1;
  std::string reason;
  Headers headers;
  Headers trailers;
  std::string body;
  std::string location;

  UserData user_data;

  bool has_header(const std::string &key) const;
  std::string get_header_value(const std::string &key, const char *def = "",
                               size_t id = 0) const;
  size_t get_header_value_u64(const std::string &key, size_t def = 0,
                              size_t id = 0) const;
  size_t get_header_value_count(const std::string &key) const;
  void set_header(const std::string &key, const std::string &val);

  bool has_trailer(const std::string &key) const;
  std::string get_trailer_value(const std::string &key, size_t id = 0) const;
  size_t get_trailer_value_count(const std::string &key) const;

  void set_redirect(const std::string &url, int status = StatusCode::Found_302);

  void set_content(const char *s, size_t n, std::string content_type);
  void set_content(std::string s, std::string content_type);

  void set_content_provider(
      size_t length, std::string content_type, ContentProvider provider,
      ContentProviderResourceReleaser resource_releaser = nullptr);

  void set_content_provider(
      std::string content_type, ContentProviderWithoutLength provider,
      ContentProviderResourceReleaser resource_releaser = nullptr);

  void set_chunked_content_provider(
      std::string content_type, ContentProviderWithoutLength provider,
      ContentProviderResourceReleaser resource_releaser = nullptr);

  void set_file_content(std::string path, std::string content_type);
  void set_file_content(std::string path);

  Response() = default;

  Response(const Response &) = delete;
  Response &operator=(const Response &) = delete;
  Response(Response &&) = default;
  Response &operator=(Response &&) = default;
  ~Response() = default;

  size_t content_length_ = 0;
  bool is_chunked_content_provider_ = false;
  bool is_file_content_provider_ = false;
  std::string file_content_path_;
  std::string file_content_content_type_;

  detail::EncodingType content_coding_ = detail::EncodingType::None;

  detail::OwnedContentProvider owned_provider_;
};

enum class Error {
  Success = 0,
  Unknown,
  Connection,
  BindIPAddress,
  Read,
  Write,
  ExceedRedirectCount,
  Canceled,
  SSLConnection,
  SSLLoadingCerts,
  SSLServerVerification,
  SSLServerHostnameVerification,
  UnsupportedMultipartBoundaryChars,
  Compression,
  ConnectionTimeout,
  ProxyConnection,
  ConnectionClosed,
  Timeout,
  ResourceExhaustion,
  TooManyFormDataFiles,
  ExceedMaxPayloadSize,
  ExceedUriMaxLength,
  ExceedMaxSocketDescriptorCount,
  InvalidRequestLine,
  InvalidHTTPMethod,
  InvalidHTTPVersion,
  InvalidHeaders,
  MultipartParsing,
  OpenFile,
  Listen,
  GetSockName,
  UnsupportedAddressFamily,
  HTTPParsing,
  InvalidRangeHeader,
  UnsupportedContentEncoding,
  WebSocketHandshake,
  UserCallbackException,

  SSLPeerCouldBeClosed_,
};

std::string to_string(Error error);

std::ostream &operator<<(std::ostream &os, const Error &obj);

class Stream {
public:
  virtual ~Stream() = default;

  virtual bool is_readable() const = 0;
  virtual bool wait_readable() const = 0;
  virtual bool wait_writable() const = 0;
  virtual bool is_peer_alive() const { return wait_writable(); }

  virtual ssize_t read(char *ptr, size_t size) = 0;
  virtual ssize_t write(const char *ptr, size_t size) = 0;
  virtual void get_remote_ip_and_port(std::string &ip, int &port) const = 0;
  virtual void get_local_ip_and_port(std::string &ip, int &port) const = 0;
  virtual socket_t socket() const = 0;

  virtual time_t duration() const = 0;

  virtual void set_read_timeout(time_t sec, time_t usec = 0) {
    (void)sec;
    (void)usec;
  }

  virtual void set_max_timeout(time_t msec) { (void)msec; }

  virtual void set_read_interrupt(std::function<bool()> interrupted) {
    (void)interrupted;
  }

  virtual const char *buffered_data(size_t &size) const {
    size = 0;
    return nullptr;
  }

  virtual void consume_buffered(size_t size) { (void)size; }

  ssize_t write(const char *ptr);
  ssize_t write(const std::string &s);

  Error get_error() const { return error_; }

protected:
  Error error_ = Error::Success;
};

using Logger = std::function<void(const Request &, const Response &)>;

enum class Error;
using ErrorLogger = std::function<void(const Error &, const Request *)>;

using SocketOptions = std::function<void(socket_t sock)>;

void default_socket_options(socket_t sock);

bool set_socket_opt(socket_t sock, int level, int optname, int optval);

const char *status_message(int status);

std::string to_string(Error error);

std::ostream &operator<<(std::ostream &os, const Error &obj);

std::string get_bearer_token_auth(const Request &req);

namespace detail {

int close_socket(socket_t sock) noexcept;

ssize_t write_headers(Stream &strm, const Headers &headers);

bool set_socket_opt_time(socket_t sock, int level, int optname, time_t sec,
                         time_t usec);

size_t get_multipart_content_length(const UploadFormDataItems &items,
                                    const std::string &boundary);

ContentProvider
make_multipart_content_provider(const UploadFormDataItems &items,
                                const std::string &boundary);

} // namespace detail

bool is_valid_multipart_boundary(const std::string &boundary);

class Result {
public:
  Result() = default;
  Result(std::unique_ptr<Response> &&res, Error err,
         Headers &&request_headers = Headers{})
      : res_(std::move(res)), err_(err),
        request_headers_(std::move(request_headers)) {}

  operator bool() const { return res_ != nullptr; }
  bool operator==(std::nullptr_t) const { return res_ == nullptr; }
  bool operator!=(std::nullptr_t) const { return res_ != nullptr; }
  const Response &value() const { return *res_; }
  Response &value() { return *res_; }
  const Response &operator*() const { return *res_; }
  Response &operator*() { return *res_; }
  const Response *operator->() const { return res_.get(); }
  Response *operator->() { return res_.get(); }

  Error error() const { return err_; }

  bool has_request_header(const std::string &key) const;
  std::string get_request_header_value(const std::string &key,
                                       const char *def = "",
                                       size_t id = 0) const;
  size_t get_request_header_value_u64(const std::string &key, size_t def = 0,
                                      size_t id = 0) const;
  size_t get_request_header_value_count(const std::string &key) const;

private:
  std::unique_ptr<Response> res_;
  Error err_ = Error::Unknown;
  Headers request_headers_;

#ifdef CPPHTTPLIB_SSL_ENABLED
public:
  Result(std::unique_ptr<Response> &&res, Error err, Headers &&request_headers,
         int ssl_error)
      : res_(std::move(res)), err_(err),
        request_headers_(std::move(request_headers)), ssl_error_(ssl_error) {}
  Result(std::unique_ptr<Response> &&res, Error err, Headers &&request_headers,
         int ssl_error, uint64_t ssl_backend_error)
      : res_(std::move(res)), err_(err),
        request_headers_(std::move(request_headers)), ssl_error_(ssl_error),
        ssl_backend_error_(ssl_backend_error) {}

  int ssl_error() const { return ssl_error_; }
  uint64_t ssl_backend_error() const { return ssl_backend_error_; }

private:
  int ssl_error_ = 0;
  uint64_t ssl_backend_error_ = 0;
#endif
};

namespace detail {

struct ChunkedDecoder;

struct BodyReader {
  Stream *stream = nullptr;
  bool has_content_length = false;
  size_t content_length = 0;
  size_t payload_max_length = CPPHTTPLIB_PAYLOAD_MAX_LENGTH;
  size_t bytes_read = 0;
  bool chunked = false;
  bool eof = false;
  std::unique_ptr<ChunkedDecoder> chunked_decoder;
  Error last_error = Error::Success;

  ssize_t read(char *buf, size_t len);
  bool has_error() const { return last_error != Error::Success; }
};

inline ssize_t read_body_content(Stream *stream, BodyReader &br, char *buf,
                                 size_t len) {
  (void)stream;
  return br.read(buf, len);
}

class decompressor;

enum class NoProxyKind {
  Wildcard,
  HostnameSuffix,
  IPv4Cidr,
  IPv6Cidr,
};

using IPBytes = std::array<uint8_t, 16>;

struct NoProxyEntry {
  NoProxyKind kind = NoProxyKind::Wildcard;
  std::string hostname_pattern;
  IPBytes net{};
  int prefix_bits = 0;
};

struct NormalizedTarget {
  std::string hostname;
  bool is_ipv4 = false;
  bool is_ipv6 = false;
  IPBytes ip{};
};

} // namespace detail

class ClientImpl {
public:
  explicit ClientImpl(const std::string &host);

  explicit ClientImpl(const std::string &host, int port);

  explicit ClientImpl(const std::string &host, int port,
                      const std::string &client_cert_path,
                      const std::string &client_key_path);

  virtual ~ClientImpl();

  virtual bool is_valid() const;

  Result Get(const std::string &path, const Headers &headers,
             ContentReceiver content_receiver,
             ProgressHandler progress = nullptr);
  Result Get(const std::string &path, const Headers &headers,
             ResponseHandler response_handler, ContentReceiver content_receiver,
             ProgressHandler progress = nullptr);

  bool send(Request &req, Response &res, Error &error);
  Result send(const Request &req);

  void stop();

  std::string host() const;
  int port() const;

  size_t is_socket_open() const;
  socket_t socket() const;

  [[deprecated("Use set_direct_hostname_addr_map() instead.")]]
  void set_hostname_addr_map(std::map<std::string, std::string> addr_map);
  void
  set_direct_hostname_addr_map(std::map<std::string, std::string> addr_map);
  void
  set_tunnel_hostname_addr_map(std::map<std::string, std::string> addr_map);

  void set_default_headers(Headers headers);

  void
  set_header_writer(std::function<ssize_t(Stream &, Headers &)> const &writer);

  void set_address_family(int family);
  void set_tcp_nodelay(bool on);
  void set_ipv6_v6only(bool on);
  void set_socket_options(SocketOptions socket_options);

  void set_connection_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void
  set_connection_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_read_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void set_read_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_write_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void set_write_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_max_timeout(time_t msec);
  template <class Rep, class Period>
  void set_max_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_basic_auth(const std::string &username, const std::string &password);
  void set_bearer_token_auth(const std::string &token);

  void set_keep_alive(bool on);
  void set_follow_location(bool on);

  void set_path_encode(bool on);

  void set_compress(bool on);

  void set_decompress(bool on);

  void set_payload_max_length(size_t length);

  void set_interface(const std::string &intf);

  void set_proxy(const std::string &host, int port);
  void set_proxy_basic_auth(const std::string &username,
                            const std::string &password);
  void set_proxy_bearer_token_auth(const std::string &token);
  void set_no_proxy(const std::vector<std::string> &patterns);

  void set_logger(Logger logger);
  void set_error_logger(ErrorLogger error_logger);

protected:
  struct Socket {
    socket_t sock = INVALID_SOCKET;

    bool is_open() const { return sock != INVALID_SOCKET; }

#ifdef CPPHTTPLIB_SSL_ENABLED
    tls::session_t ssl = nullptr;
#endif
  };

  virtual bool create_and_connect_socket(Socket &socket, Error &error);
  virtual bool ensure_socket_connection(Socket &socket, Error &error);
  virtual bool setup_proxy_connection(
      Socket &socket,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error);

  bool is_proxy_enabled_for_host(const std::string &host) const;

  virtual void shutdown_ssl(Socket &socket, bool shutdown_gracefully);
  void shutdown_socket(Socket &socket) const;
  void close_socket(Socket &socket);
  void disconnect(bool gracefully);

  bool socket_reusable();

  bool
  prepare_socket(std::unique_lock<std::mutex> &guard,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 Response &res, bool &success, Error &error);

  void tls_settings_changed() { tls_settings_version_++; }

  std::string make_request_target(const Request &req) const;
  bool process_request(Stream &strm, Request &req, Response &res,
                       bool close_connection, Error &error);

  bool write_content_with_provider(Stream &strm, const Request &req,
                                   const detail::BodyProgress &progress,
                                   Error &error) const;

  void output_log(const Request &req, const Response &res) const;
  void output_error_log(const Error &err, const Request *req) const;

  const std::string host_;
  const int port_;

  Socket socket_;
  mutable std::mutex socket_mutex_;
  std::recursive_mutex request_mutex_;

  size_t send_depth_ = 0;

  size_t socket_tls_settings_version_ = 0;

  size_t socket_requests_in_flight_ = 0;
  std::thread::id socket_requests_are_from_thread_ = std::thread::id();
  bool socket_should_be_closed_when_request_is_done_ = false;

  ClientImpl *redirect_client_ = nullptr;

  std::atomic<size_t> stop_count_{0};

  size_t stop_count_at_start_ = 0;
  size_t request_lock_depth_ = 0;

  std::function<bool()> redirecting_call_stopped_;
  std::function<bool()> stop_interrupt() const {
    auto at_start = stop_count_at_start_;
    return [this, at_start] {
      return stop_count_ != at_start ||
             (redirecting_call_stopped_ && redirecting_call_stopped_());
    };
  }

  class RequestLock {
  public:
    explicit RequestLock(ClientImpl &cli) : RequestLock(cli, cli.stop_count_) {}
    RequestLock(ClientImpl &cli, size_t stop_count)
        : cli_(cli), guard_(cli.request_mutex_) {
      if (cli_.request_lock_depth_++ == 0) {
        cli_.stop_count_at_start_ = stop_count;
      }
    }
    ~RequestLock() { cli_.request_lock_depth_--; }

  private:
    ClientImpl &cli_;
    std::lock_guard<std::recursive_mutex> guard_;
  };

  std::atomic<size_t> tls_settings_version_{0};

  std::map<std::string, std::string> addr_map_;

  std::map<std::string, std::string> tunnel_addr_map_;

  Headers default_headers_;

  std::function<ssize_t(Stream &, Headers &)> header_writer_ =
      detail::write_headers;

  std::string client_cert_path_;
  std::string client_key_path_;

  time_t connection_timeout_sec_ = CPPHTTPLIB_CONNECTION_TIMEOUT_SECOND;
  time_t connection_timeout_usec_ = CPPHTTPLIB_CONNECTION_TIMEOUT_USECOND;
  time_t read_timeout_sec_ = CPPHTTPLIB_CLIENT_READ_TIMEOUT_SECOND;
  time_t read_timeout_usec_ = CPPHTTPLIB_CLIENT_READ_TIMEOUT_USECOND;
  time_t write_timeout_sec_ = CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_SECOND;
  time_t write_timeout_usec_ = CPPHTTPLIB_CLIENT_WRITE_TIMEOUT_USECOND;
  time_t max_timeout_msec_ = CPPHTTPLIB_CLIENT_MAX_TIMEOUT_MSECOND;

  std::string basic_auth_username_;
  std::string basic_auth_password_;
  std::string bearer_token_auth_token_;

  bool keep_alive_ = false;
  bool follow_location_ = false;

  bool path_encode_ = true;

  int address_family_ = AF_UNSPEC;
  bool tcp_nodelay_ = CPPHTTPLIB_TCP_NODELAY;
  bool ipv6_v6only_ = CPPHTTPLIB_IPV6_V6ONLY;
  SocketOptions socket_options_ = nullptr;

  bool compress_ = false;
  bool decompress_ = true;

  size_t payload_max_length_ = CPPHTTPLIB_PAYLOAD_MAX_LENGTH;
  bool has_payload_max_length_ = false;

  std::string interface_;

  std::string proxy_host_;
  int proxy_port_ = -1;

  std::string proxy_basic_auth_username_;
  std::string proxy_basic_auth_password_;
  std::string proxy_bearer_token_auth_token_;

  std::vector<detail::NoProxyEntry> no_proxy_entries_;

  mutable detail::NormalizedTarget host_normalized_;
  mutable bool host_normalized_valid_ = false;

  mutable std::mutex logger_mutex_;
  Logger logger_;
  ErrorLogger error_logger_;

private:
  bool send_(Request &req, Response &res, Error &error);
  Result send_(Request &&req);

  socket_t create_client_socket(Error &error) const;
  bool read_response_line(Stream &strm, const Request &req, Response &res,
                          bool skip_100_continue = true) const;
  bool write_request(Stream &strm, Request &req, bool close_connection,
                     const detail::BodyProgress &progress, Error &error,
                     bool skip_body, bool &rejected_locally);
  bool write_request_body(Stream &strm, Request &req,
                          const detail::BodyProgress &progress, Error &error);
  void prepare_default_headers(Request &r, bool for_stream,
                               const std::string &ct);
  bool redirect(Request &req, Response &res, Error &error);
  bool create_redirect_client(const std::string &scheme,
                              const std::string &host, int port, Request &req,
                              Response &res, const std::string &path,
                              const std::string &location, Error &error);
  template <typename ClientType> void setup_redirect_client(ClientType &client);
  bool send_redirect(ClientImpl &client, Request &req, Response &res,
                     const std::string &path, const std::string &location,
                     Error &error);
  bool handle_request(Stream &strm, Request &req, Response &res,
                      bool close_connection, Error &error);
  bool answers_auth_challenge(const Request &req, const Response &res,
                              std::map<std::string, std::string> &auth) const;
  virtual bool
  process_socket(const Socket &socket,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 std::function<bool(Stream &strm)> callback);
  virtual bool is_ssl() const;

  void add_credential_headers(Request &req);
  std::string proxy_target_prefix() const;

#ifdef CPPHTTPLIB_SSL_ENABLED
public:
  void set_digest_auth(const std::string &username,
                       const std::string &password);
  void set_proxy_digest_auth(const std::string &username,
                             const std::string &password);
  void set_ca_cert_path(const std::string &ca_cert_file_path,
                        const std::string &ca_cert_dir_path = std::string());
  void enable_server_certificate_verification(bool enabled);
  void enable_server_hostname_verification(bool enabled);
  void enable_system_ca(bool enabled);

protected:
  std::string digest_auth_username_;
  std::string digest_auth_password_;
  std::string proxy_digest_auth_username_;
  std::string proxy_digest_auth_password_;
  std::string ca_cert_file_path_;
  std::string ca_cert_dir_path_;
  bool server_certificate_verification_ = true;
  bool server_hostname_verification_ = true;
  SystemCAMode system_ca_mode_ = SystemCAMode::Auto;
  std::string ca_cert_pem_;
  int last_ssl_error_ = 0;
  uint64_t last_backend_error_ = 0;
#endif
};

namespace detail {

class InvalidClientImpl final : public ClientImpl {
public:
  InvalidClientImpl() : ClientImpl(std::string(), 0) {}
  bool is_valid() const override { return false; }

private:
  bool create_and_connect_socket(Socket &, Error &error) override {
    error = Error::Connection;
    return false;
  }
};

} // namespace detail

class Client {
public:
  explicit Client(const std::string &scheme_host_port);

  explicit Client(const std::string &scheme_host_port,
                  const std::string &client_cert_path,
                  const std::string &client_key_path);

  explicit Client(const std::string &host, int port);

  explicit Client(const std::string &host, int port,
                  const std::string &client_cert_path,
                  const std::string &client_key_path);

  Client(Client &&) = default;
  Client &operator=(Client &&) = default;

  ~Client();

  bool is_valid() const;

  Result Get(const std::string &path, const Headers &headers,
             ContentReceiver content_receiver,
             ProgressHandler progress = nullptr);

  bool send(Request &req, Response &res, Error &error);
  Result send(const Request &req);

  void stop();

  std::string host() const;
  int port() const;

  size_t is_socket_open() const;
  socket_t socket() const;

  [[deprecated("Use set_direct_hostname_addr_map() instead.")]]
  void set_hostname_addr_map(std::map<std::string, std::string> addr_map);
  void
  set_direct_hostname_addr_map(std::map<std::string, std::string> addr_map);
  void
  set_tunnel_hostname_addr_map(std::map<std::string, std::string> addr_map);

  void set_default_headers(Headers headers);

  void
  set_header_writer(std::function<ssize_t(Stream &, Headers &)> const &writer);

  void set_address_family(int family);
  void set_tcp_nodelay(bool on);
  void set_socket_options(SocketOptions socket_options);

  void set_connection_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void
  set_connection_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_read_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void set_read_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_write_timeout(time_t sec, time_t usec = 0);
  template <class Rep, class Period>
  void set_write_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_max_timeout(time_t msec);
  template <class Rep, class Period>
  void set_max_timeout(const std::chrono::duration<Rep, Period> &duration);

  void set_basic_auth(const std::string &username, const std::string &password);
  void set_bearer_token_auth(const std::string &token);

  void set_keep_alive(bool on);
  void set_follow_location(bool on);

  void set_path_encode(bool on);

  void set_compress(bool on);

  void set_decompress(bool on);

  void set_payload_max_length(size_t length);

  void set_interface(const std::string &intf);

  void set_proxy(const std::string &host, int port);
  void set_proxy_basic_auth(const std::string &username,
                            const std::string &password);
  void set_proxy_bearer_token_auth(const std::string &token);
  void set_no_proxy(const std::vector<std::string> &patterns);
  void set_logger(Logger logger);
  void set_error_logger(ErrorLogger error_logger);

private:
  std::unique_ptr<ClientImpl> cli_;

#ifdef CPPHTTPLIB_SSL_ENABLED
public:
  void set_digest_auth(const std::string &username,
                       const std::string &password);
  void set_proxy_digest_auth(const std::string &username,
                             const std::string &password);
  void enable_server_certificate_verification(bool enabled);
  void enable_server_hostname_verification(bool enabled);
  void enable_system_ca(bool enabled);
  void set_ca_cert_path(const std::string &ca_cert_file_path,
                        const std::string &ca_cert_dir_path = std::string());

  void set_ca_cert_store(tls::ca_store_t ca_cert_store);
  void load_ca_cert_store(const char *ca_cert, std::size_t size);

  void set_server_certificate_verifier(tls::VerifyCallback verifier);

  void set_session_verifier(
      std::function<SSLVerifierResponse(tls::session_t)> verifier);

  tls::ctx_t tls_context() const;

private:
  bool is_ssl_ = false;
#endif
};

#ifdef CPPHTTPLIB_SSL_ENABLED
class SSLClient final : public ClientImpl {
public:
  explicit SSLClient(const std::string &host);

  explicit SSLClient(const std::string &host, int port);

  explicit SSLClient(const std::string &host, int port,
                     const std::string &client_cert_path,
                     const std::string &client_key_path,
                     const std::string &private_key_password = std::string());

  struct PemMemory {
    const char *cert_pem;
    size_t cert_pem_len;
    const char *key_pem;
    size_t key_pem_len;
    const char *private_key_password;
  };
  explicit SSLClient(const std::string &host, int port, const PemMemory &pem);

  ~SSLClient() override;

  bool is_valid() const override;

  void set_ca_cert_store(tls::ca_store_t ca_cert_store);
  void load_ca_cert_store(const char *ca_cert, std::size_t size);

  void set_server_certificate_verifier(tls::VerifyCallback verifier);

  void set_session_verifier(
      std::function<SSLVerifierResponse(tls::session_t)> verifier);

  tls::ctx_t tls_context() const { return ctx_; }

private:
  bool create_and_connect_socket(Socket &socket, Error &error) override;
  bool ensure_socket_connection(Socket &socket, Error &error) override;
  void shutdown_ssl(Socket &socket, bool shutdown_gracefully) override;
  void shutdown_ssl_impl(Socket &socket, bool shutdown_gracefully);

  bool
  process_socket(const Socket &socket,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 std::function<bool(Stream &strm)> callback) override;
  bool is_ssl() const override;

  bool setup_proxy_connection(
      Socket &socket,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error) override;
  bool connect_with_proxy(
      Socket &sock,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error);
  bool initialize_ssl(Socket &socket, Error &error);

  void init_ctx();
  void reset_ctx_on_error();

  bool load_certs();

  tls::ctx_t ctx_ = nullptr;
  std::mutex ctx_mutex_;
  std::once_flag initialize_cert_;

  bool ca_cert_store_set_ = false;

  bool custom_ca_loaded_ = false;

  std::function<SSLVerifierResponse(tls::session_t)> session_verifier_;

  tls::VerifyCallback server_certificate_verifier_;

  friend class ClientImpl;
};
#endif

namespace detail {

template <typename T, typename U>
inline void duration_to_sec_and_usec(const T &duration, U callback) {
  auto sec = std::chrono::duration_cast<std::chrono::seconds>(duration).count();
  auto usec = std::chrono::duration_cast<std::chrono::microseconds>(
                  duration - std::chrono::seconds(sec))
                  .count();
  callback(static_cast<time_t>(sec), static_cast<time_t>(usec));
}

template <size_t N> inline constexpr size_t str_len(const char (&)[N]) {
  return N - 1;
}

inline bool is_numeric(const std::string &str) {
  return !str.empty() && std::all_of(str.cbegin(), str.cend(), is_ascii_digit);
}

template <typename It> inline It bounded_next(It first, size_t n, It last) {
  for (; n > 0 && first != last; --n) {
    ++first;
  }
  return first;
}

inline size_t get_header_value_u64(const Headers &headers,
                                   const std::string &key, size_t def,
                                   size_t id, bool &is_invalid_value) {
  is_invalid_value = false;
  auto rng = headers.equal_range(key);
  auto it = bounded_next(rng.first, id, rng.second);
  if (it != rng.second) {
    if (is_numeric(it->second)) {

      size_t val = 0;
      const auto &s = it->second;
      auto r = from_chars(s.data(), s.data() + s.size(), val);
      if (r.ec == std::errc::result_out_of_range) {
        is_invalid_value = true;
        return (std::numeric_limits<size_t>::max)();
      }
      return val;
    } else {
      is_invalid_value = true;
    }
  }
  return def;
}

inline size_t get_header_value_u64(const Headers &headers,
                                   const std::string &key, size_t def,
                                   size_t id) {
  auto dummy = false;
  return get_header_value_u64(headers, key, def, id, dummy);
}

} // namespace detail

template <class Rep, class Period>
inline void ClientImpl::set_connection_timeout(
    const std::chrono::duration<Rep, Period> &duration) {
  detail::duration_to_sec_and_usec(duration, [&](time_t sec, time_t usec) {
    set_connection_timeout(sec, usec);
  });
}

template <class Rep, class Period>
inline void ClientImpl::set_read_timeout(
    const std::chrono::duration<Rep, Period> &duration) {
  detail::duration_to_sec_and_usec(
      duration, [&](time_t sec, time_t usec) { set_read_timeout(sec, usec); });
}

template <class Rep, class Period>
inline void ClientImpl::set_write_timeout(
    const std::chrono::duration<Rep, Period> &duration) {
  detail::duration_to_sec_and_usec(
      duration, [&](time_t sec, time_t usec) { set_write_timeout(sec, usec); });
}

template <class Rep, class Period>
inline void ClientImpl::set_max_timeout(
    const std::chrono::duration<Rep, Period> &duration) {
  auto msec =
      std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
  set_max_timeout(static_cast<time_t>(msec));
}

template <class Rep, class Period>
inline void Client::set_connection_timeout(
    const std::chrono::duration<Rep, Period> &duration) {
  cli_->set_connection_timeout(duration);
}

template <class Rep, class Period>
inline void
Client::set_read_timeout(const std::chrono::duration<Rep, Period> &duration) {
  cli_->set_read_timeout(duration);
}

template <class Rep, class Period>
inline void
Client::set_write_timeout(const std::chrono::duration<Rep, Period> &duration) {
  cli_->set_write_timeout(duration);
}

inline void Client::set_max_timeout(time_t msec) {
  cli_->set_max_timeout(msec);
}

template <class Rep, class Period>
inline void
Client::set_max_timeout(const std::chrono::duration<Rep, Period> &duration) {
  cli_->set_max_timeout(duration);
}

std::string hosted_at(const std::string &hostname);

void hosted_at(const std::string &hostname, std::vector<std::string> &addrs);

std::string encode_uri_component(const std::string &value);
std::string encode_uri(const std::string &value);
std::string decode_uri_component(const std::string &value);
std::string decode_uri(const std::string &value);

std::string encode_path_component(const std::string &component);
std::string decode_path_component(const std::string &component);
std::string encode_query_component(const std::string &component,
                                   bool space_as_plus = true);
std::string decode_query_component(const std::string &component,
                                   bool plus_as_space = true);

std::string sanitize_filename(const std::string &filename);

std::string append_query_params(const std::string &path, const Params &params);

std::pair<std::string, std::string> make_range_header(const Ranges &ranges);

std::pair<std::string, std::string>
make_basic_authentication_header(const std::string &username,
                                 const std::string &password,
                                 bool is_proxy = false);

namespace detail {

std::string make_host_and_port_string(const std::string &host, int port,
                                      bool is_ssl);

template <typename T>
bool check_and_write_headers(Stream &strm, Request &req, T header_writer,
                             Error &error);

bool write_data(Stream &strm, const char *d, size_t l);

std::string trim_copy(const std::string &s);

void divide(
    const char *data, std::size_t size, char d,
    std::function<void(const char *, std::size_t, const char *, std::size_t)>
        fn);

void divide(
    const std::string &str, char d,
    std::function<void(const char *, std::size_t, const char *, std::size_t)>
        fn);

void split(const char *b, const char *e, char d,
           std::function<void(const char *, const char *)> fn);

void split(const char *b, const char *e, char d, size_t m,
           std::function<void(const char *, const char *)> fn);

bool split_find(const char *b, const char *e, char d,
                std::function<bool(const char *, const char *)> fn);

bool has_header_token(const Headers &headers, const std::string &key,
                      const std::string &token);

bool process_client_socket(
    socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
    time_t write_timeout_sec, time_t write_timeout_usec,
    time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    std::function<bool(Stream &)> callback);

socket_t create_client_socket(
    const std::string &host, const std::string &ip, int port,
    int address_family, bool tcp_nodelay, bool ipv6_v6only,
    SocketOptions socket_options, time_t connection_timeout_sec,
    time_t connection_timeout_usec, time_t read_timeout_sec,
    time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, const std::string &intf, Error &error,
    const std::function<bool()> &interrupted = nullptr);

const char *get_header_value(const Headers &headers, const std::string &key,
                             const char *def, size_t id);

std::string get_combined_header_value(const Headers &headers,
                                      const std::string &key);

std::string params_to_query_str(const Params &params);

void parse_query_text(const char *data, std::size_t size, Params &params);

void parse_query_text(const std::string &s, Params &params);

bool parse_multipart_boundary(const std::string &content_type,
                              std::string &boundary);

bool parse_range_header(const std::string &s, Ranges &ranges);

bool parse_accept_header(const std::string &s,
                         std::vector<std::string> &content_types);

void parse_disposition_params(const std::string &s, Params &params);

ssize_t send_socket(socket_t sock, const void *ptr, size_t size, int flags);

ssize_t read_socket(socket_t sock, void *ptr, size_t size, int flags);

EncodingType encoding_type(const Request &req, const std::string &content_type);

EncodingType encoding_type(const Request &req, const Response &res,
                           const std::string &content_type);

EncodingType encoding_type(const Request &req, const Response &res);
class BufferStream final : public Stream {
public:
  BufferStream() = default;
  ~BufferStream() override = default;

  bool is_readable() const override;
  bool wait_readable() const override;
  bool wait_writable() const override;
  ssize_t read(char *ptr, size_t size) override;
  ssize_t write(const char *ptr, size_t size) override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  socket_t socket() const override;
  time_t duration() const override;

  const std::string &get_buffer() const;

private:
  std::string buffer;
  size_t position = 0;
};

class compressor {
public:
  virtual ~compressor() = default;

  typedef std::function<bool(const char *data, size_t data_len)> Callback;
  virtual bool compress(const char *data, size_t data_length, bool last,
                        Callback callback) = 0;
};

class decompressor {
public:
  virtual ~decompressor() = default;

  virtual bool is_valid() const = 0;

  typedef std::function<bool(const char *data, size_t data_len)> Callback;
  virtual bool decompress(const char *data, size_t data_length,
                          Callback callback) = 0;
  virtual bool is_finished() const = 0;
};

class nocompressor final : public compressor {
public:
  ~nocompressor() override = default;

  bool compress(const char *data, size_t data_length, bool,
                Callback callback) override;
};

class stream_line_reader {
public:
  stream_line_reader(Stream &strm, char *fixed_buffer,
                     size_t fixed_buffer_size);
  const char *ptr() const;
  size_t size() const;
  bool end_with_crlf() const;
  bool getline();

private:
  void append(char c);
  void append(const char *data, size_t size);

  Stream &strm_;
  char *fixed_buffer_;
  const size_t fixed_buffer_size_;
  size_t fixed_buffer_used_size_ = 0;
  std::string growable_buffer_;
};

bool parse_trailers(stream_line_reader &line_reader, Headers &dest,
                    const Headers &src_headers);

struct ChunkedDecoder {
  Stream &strm;
  size_t chunk_remaining = 0;
  bool finished = false;
  char line_buf[64];
  size_t last_chunk_total = 0;
  size_t last_chunk_offset = 0;
  size_t overhead = 0;

  explicit ChunkedDecoder(Stream &s);

  ssize_t read_payload(char *buf, size_t len, size_t &out_chunk_offset,
                       size_t &out_chunk_total);

  bool parse_trailers_into(Headers &dest, const Headers &src_headers);
};

class mmap {
public:
  mmap(const char *path);
  ~mmap();

  bool open(const char *path);
  void close();

  bool is_open() const;
  size_t size() const;

  size_t read(size_t offset, char *buf, size_t len) const;

private:
  int fd_ = -1;
  size_t size_ = 0;
};

namespace fields {

bool is_token_char(char c);
bool is_token(const std::string &s);
bool is_field_name(const std::string &s);
bool is_vchar(char c);
bool is_obs_text(char c);
bool is_field_vchar(char c);
bool is_field_content(const std::string &s);
bool is_field_value(const std::string &s);
bool is_field_valid(const std::string &name, const std::string &value);
bool is_request_target(const std::string &s);
bool is_host(const std::string &s);

} // namespace fields
} // namespace detail

#ifdef CPPHTTPLIB_SSL_ENABLED

#endif

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

ctx_t create_client_context();
void free_context(ctx_t ctx);
bool set_min_version(ctx_t ctx, Version version);
bool load_ca_pem(ctx_t ctx, const char *pem, size_t len);
bool load_ca_file(ctx_t ctx, const char *file_path);
bool load_ca_dir(ctx_t ctx, const char *dir_path);
bool load_system_certs(ctx_t ctx);
bool set_client_cert_pem(ctx_t ctx, const char *cert, const char *key,
                         const char *password);
bool set_client_cert_file(ctx_t ctx, const char *cert_path,
                          const char *key_path, const char *password);

ctx_t create_server_context();
bool set_server_cert_pem(ctx_t ctx, const char *cert, const char *key,
                         const char *password);
bool set_server_cert_file(ctx_t ctx, const char *cert_path,
                          const char *key_path, const char *password);
bool set_client_ca_file(ctx_t ctx, const char *ca_file, const char *ca_dir);
void set_verify_client(ctx_t ctx, bool require);

session_t create_session(ctx_t ctx, socket_t sock);
void free_session(session_t session);
bool set_sni(session_t session, const char *hostname, bool verify_hostname);

TlsError connect(session_t session);
TlsError accept(session_t session);

bool connect_nonblocking(session_t session, socket_t sock, time_t timeout_sec,
                         time_t timeout_usec, TlsError *err,
                         const std::function<bool()> &interrupted = nullptr);
bool accept_nonblocking(session_t session, socket_t sock, time_t timeout_sec,
                        time_t timeout_usec, TlsError *err,
                        const std::function<bool()> &interrupted = nullptr);

ssize_t read(session_t session, void *buf, size_t len, TlsError &err);
ssize_t write(session_t session, const void *buf, size_t len, TlsError &err);
int pending(const_session_t session);
void shutdown(session_t session, bool graceful);

bool is_peer_closed(session_t session, socket_t sock);
bool is_peer_closed(session_t session, socket_t sock, TlsError &err);

cert_t get_peer_cert(const_session_t session);

size_t get_peer_certs(const_session_t session, std::vector<cert_t> &certs);
void free_cert(cert_t cert);

bool verify_hostname(cert_t cert, const char *hostname);
uint64_t hostname_mismatch_code();
long get_verify_result(const_session_t session);

std::string get_cert_subject_cn(cert_t cert);
std::string get_cert_issuer_name(cert_t cert);
bool get_cert_sans(cert_t cert, std::vector<SanEntry> &sans);
bool get_cert_validity(cert_t cert, time_t &not_before, time_t &not_after);
std::string get_cert_serial(cert_t cert);
bool get_cert_der(cert_t cert, std::vector<unsigned char> &der);
const char *get_sni(const_session_t session);

ca_store_t create_ca_store(const char *pem, size_t len);
void free_ca_store(ca_store_t store);
bool set_ca_store(ctx_t ctx, ca_store_t store);

size_t get_ca_certs(ctx_t ctx, std::vector<cert_t> &certs);
std::vector<std::string> get_ca_names(ctx_t ctx);

bool update_server_cert(ctx_t ctx, const char *cert_pem, const char *key_pem,
                        const char *password);
bool update_server_client_ca(ctx_t ctx, const char *ca_pem);

bool set_verify_callback(ctx_t ctx, VerifyCallback callback);
long get_verify_error(const_session_t session);
std::string verify_error_string(long error_code);

uint64_t peek_error();
uint64_t get_error();
std::string error_string(uint64_t code);

} // namespace tls
#endif

namespace detail {

inline bool set_socket_opt_impl(socket_t sock, int level, int optname,
                                const void *optval, socklen_t optlen) {
  return setsockopt(sock, level, optname, optval, optlen) == 0;
}

inline bool set_socket_opt_time(socket_t sock, int level, int optname,
                                time_t sec, time_t usec) {
  timeval timeout;
  timeout.tv_sec = static_cast<long>(sec);
  timeout.tv_usec = static_cast<decltype(timeout.tv_usec)>(usec);
  return set_socket_opt_impl(sock, level, optname, &timeout, sizeof(timeout));
}

inline bool is_hex(char c, int &v) {
  if (is_ascii_digit(c)) {
    v = c - '0';
    return true;
  } else if ('A' <= c && c <= 'F') {
    v = c - 'A' + 10;
    return true;
  } else if ('a' <= c && c <= 'f') {
    v = c - 'a' + 10;
    return true;
  }
  return false;
}

inline bool from_hex_to_i(const std::string &s, size_t i, size_t cnt,
                          int &val) {
  if (i >= s.size()) {
    return false;
  }

  val = 0;
  for (; cnt; i++, cnt--) {
    if (!s[i]) {
      return false;
    }
    auto v = 0;
    if (is_hex(s[i], v)) {
      val = val * 16 + v;
    } else {
      return false;
    }
  }
  return true;
}

inline std::string from_i_to_hex(size_t n) {
  static const auto charset = "0123456789abcdef";
  std::string ret;
  do {
    ret = charset[n & 15] + ret;
    n >>= 4;
  } while (n > 0);
  return ret;
}

inline bool fits_in_size_t(uint64_t n) {
  return static_cast<uint64_t>(static_cast<size_t>(n)) == n;
}

inline std::string file_mtime_to_http_date(time_t mtime) {

  static const char *const day_names[] = {"Sun", "Mon", "Tue", "Wed",
                                          "Thu", "Fri", "Sat"};
  static const char *const month_names[] = {"Jan", "Feb", "Mar", "Apr",
                                            "May", "Jun", "Jul", "Aug",
                                            "Sep", "Oct", "Nov", "Dec"};

  if (mtime < 0) {
    return std::string();
  }

  struct tm tm_buf;
  if (gmtime_r(&mtime, &tm_buf) == nullptr) {
    return std::string();
  }

  if (tm_buf.tm_wday < 0 || tm_buf.tm_wday > 6 || tm_buf.tm_mon < 0 ||
      tm_buf.tm_mon > 11) {
    return std::string();
  }

  char buf[64];
  auto len = snprintf(buf, sizeof(buf), "%s, %02d %s %04lld %02d:%02d:%02d GMT",
                      day_names[tm_buf.tm_wday], tm_buf.tm_mday,
                      month_names[tm_buf.tm_mon],
                      static_cast<long long>(tm_buf.tm_year) + 1900,
                      tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
  if (len <= 0 || static_cast<size_t>(len) >= sizeof(buf)) {
    return std::string();
  }

  return std::string(buf, static_cast<size_t>(len));
}

inline time_t parse_http_date(const std::string &date_str) {
  struct tm tm_buf;

  const std::locale classic_locale = std::locale::classic();

  auto try_parse = [&](const char *fmt) -> bool {
    std::istringstream ss(date_str);
    ss.imbue(classic_locale);

    memset(&tm_buf, 0, sizeof(tm_buf));
    ss >> std::get_time(&tm_buf, fmt);

    return !ss.fail();
  };

  if (!try_parse("%a, %d %b %Y %H:%M:%S")) {

    if (!try_parse("%A, %d-%b-%y %H:%M:%S")) {

      if (!try_parse("%a %b %d %H:%M:%S %Y")) {
        return static_cast<time_t>(-1);
      }
    }
  }

#if defined _AIX
  return mktime(&tm_buf);
#else
  return timegm(&tm_buf);
#endif
}

inline bool is_weak_etag(const std::string &s) {

  return s.size() > 3 && s[0] == 'W' && s[1] == '/' && s[2] == '"';
}

inline bool is_strong_etag(const std::string &s) {

  return s.size() >= 2 && s[0] == '"' && s.back() == '"';
}

inline size_t to_utf8(int code, char *buff) {
  if (code < 0x0080) {
    buff[0] = static_cast<char>(code & 0x7F);
    return 1;
  } else if (code < 0x0800) {
    buff[0] = static_cast<char>(0xC0 | ((code >> 6) & 0x1F));
    buff[1] = static_cast<char>(0x80 | (code & 0x3F));
    return 2;
  } else if (code < 0xD800) {
    buff[0] = static_cast<char>(0xE0 | ((code >> 12) & 0xF));
    buff[1] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    buff[2] = static_cast<char>(0x80 | (code & 0x3F));
    return 3;
  } else if (code < 0xE000) {
    return 0;
  } else if (code < 0x10000) {
    buff[0] = static_cast<char>(0xE0 | ((code >> 12) & 0xF));
    buff[1] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    buff[2] = static_cast<char>(0x80 | (code & 0x3F));
    return 3;
  } else if (code < 0x110000) {
    buff[0] = static_cast<char>(0xF0 | ((code >> 18) & 0x7));
    buff[1] = static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    buff[2] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    buff[3] = static_cast<char>(0x80 | (code & 0x3F));
    return 4;
  }

  return 0;
}

} // namespace detail

namespace detail {

inline std::string base64_encode(const std::string &in) {
  static const auto lookup =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  std::string out;
  out.reserve(in.size());

  uint32_t val = 0;
  auto valb = -6;

  for (auto c : in) {
    val = (val << 8) + static_cast<uint8_t>(c);
    valb += 8;
    while (valb >= 0) {
      out.push_back(lookup[(val >> valb) & 0x3F]);
      valb -= 6;
    }
  }

  if (valb > -6) {
    out.push_back(lookup[((val << 8) >> (valb + 8)) & 0x3F]);
  }

  while (out.size() % 4) {
    out.push_back('=');
  }

  return out;
}

inline void fill_random_bytes(unsigned char *out, size_t n) {
  thread_local std::random_device rd;
  size_t filled = 0;
  while (filled < n) {
    auto v = rd();
    for (size_t b = 0; b < sizeof(v) && filled < n; ++b, ++filled) {
      out[filled] = static_cast<unsigned char>((v >> (b * 8)) & 0xFFu);
    }
  }
}

} // namespace detail

namespace detail {

inline bool is_valid_path(const std::string &path) {
  if (path.empty() || path[0] != '/') {
    return false;
  }

  auto beg = size_t{1};
  for (auto i = beg; i <= path.size(); i++) {
    if (i < path.size() && path[i] != '/') {
      if (path[i] == '\0' || path[i] == '\\') {
        return false;
      }
      continue;
    }
    auto len = i - beg;
    if ((len == 0 && i < path.size()) ||
        (len > 0 && (path[i - 1] == '.' || path[i - 1] == ' '))) {
      return false;
    }
    beg = i + 1;
  }
  return true;
}

inline bool canonicalize_path(const char *path, std::string &resolved) {
#if defined(PATH_MAX)
  char buf[PATH_MAX];
  if (realpath(path, buf) == nullptr) {
    return false;
  }
  resolved = buf;
#else
  auto buf = realpath(path, nullptr);
  auto guard = scope_exit([&]() { std::free(buf); });
  if (buf == nullptr) {
    return false;
  }
  resolved = buf;
#endif
  return true;
}

inline bool is_path_within_base(const std::string &resolved_path,
                                const std::string &resolved_base) {
  return strncmp(resolved_path.c_str(), resolved_base.c_str(),
                 resolved_base.size()) == 0;
}

inline std::string encode_path(const std::string &s) {
  std::string result;
  result.reserve(s.size());

  for (size_t i = 0; s[i]; i++) {
    switch (s[i]) {
    case ' ':
      result += "%20";
      break;
    case '+':
      result += "%2B";
      break;
    case '\'':
      result += "%27";
      break;
    case ',':
      result += "%2C";
      break;

    case ';':
      result += "%3B";
      break;
    default:
      auto c = static_cast<uint8_t>(s[i]);

      if (c < 0x20 || c == 0x7f || c >= 0x80) {
        result += '%';
        char hex[4];
        auto len = snprintf(hex, sizeof(hex) - 1, "%02X", c);
        assert(len == 2);
        result.append(hex, static_cast<size_t>(len));
      } else {
        result += s[i];
      }
      break;
    }
  }

  return result;
}

inline std::string file_extension(const std::string &path) {
  auto i = path.size();
  while (i > 0 && is_ascii_alnum(path[i - 1])) {
    i--;
  }
  if (i == path.size() || i == 0 || path[i - 1] != '.') {
    return std::string();
  }
  return path.substr(i);
}

inline bool is_space_or_tab(char c) { return c == ' ' || c == '\t'; }

template <typename T>
inline bool parse_header(const char *beg, const char *end, T fn);

template <typename T>
inline bool parse_header(const char *beg, const char *end, T fn) {

  while (beg < end && is_space_or_tab(end[-1])) {
    end--;
  }

  auto p = beg;
  while (p < end && *p != ':') {
    p++;
  }

  auto name = std::string(beg, p);
  if (!detail::fields::is_field_name(name)) {
    return false;
  }

  if (p == end) {
    return false;
  }

  auto key_end = p;

  if (*p++ != ':') {
    return false;
  }

  while (p < end && is_space_or_tab(*p)) {
    p++;
  }

  if (p <= end) {
    auto key_len = key_end - beg;
    if (!key_len) {
      return false;
    }

    auto key = std::string(beg, key_end);
    auto val = std::string(p, end);

    if (!detail::fields::is_field_value(val)) {
      return false;
    }

    fn(key, val);

    return true;
  }

  return false;
}

inline bool parse_trailers(stream_line_reader &line_reader, Headers &dest,
                           const Headers &src_headers) {

  thread_local case_ignore::unordered_set<std::string> prohibited_trailers = {
      "transfer-encoding",
      "content-length",
      "host",
      "authorization",
      "www-authenticate",
      "proxy-authenticate",
      "proxy-authorization",
      "cookie",
      "set-cookie",
      "cache-control",
      "expect",
      "max-forwards",
      "pragma",
      "range",
      "te",
      "age",
      "expires",
      "date",
      "location",
      "retry-after",
      "vary",
      "warning",
      "content-encoding",
      "content-type",
      "content-range",
      "trailer"};

  case_ignore::unordered_set<std::string> declared_trailers;
  auto trailer_header = get_combined_header_value(src_headers, "Trailer");
  if (!trailer_header.empty()) {

    split(trailer_header.data(), trailer_header.data() + trailer_header.size(),
          ',', [&](const char *b, const char *e) {
            if (declared_trailers.size() >= CPPHTTPLIB_HEADER_MAX_COUNT) {
              return;
            }
            std::string key(b, e);
            if (prohibited_trailers.find(key) == prohibited_trailers.end()) {
              declared_trailers.insert(key);
            }
          });
  }

  size_t trailer_header_count = 0;
  while (strcmp(line_reader.ptr(), "\r\n") != 0) {
    if (line_reader.size() > CPPHTTPLIB_HEADER_MAX_LENGTH) {
      return false;
    }

    if (trailer_header_count >= CPPHTTPLIB_HEADER_MAX_COUNT) {
      return false;
    }

    constexpr auto line_terminator_len = 2;
    auto line_beg = line_reader.ptr();
    auto line_end =
        line_reader.ptr() + line_reader.size() - line_terminator_len;

    if (!parse_header(line_beg, line_end,
                      [&](const std::string &key, const std::string &val) {
                        if (declared_trailers.find(key) !=
                            declared_trailers.end()) {
                          dest.emplace(key, val);
                        }
                      })) {
      return false;
    }

    trailer_header_count++;

    if (!line_reader.getline()) {
      return false;
    }
  }

  return true;
}

inline std::pair<size_t, size_t> trim(const char *b, const char *e, size_t left,
                                      size_t right) {
  while (b + left < e && is_space_or_tab(b[left])) {
    left++;
  }
  while (right > 0 && is_space_or_tab(b[right - 1])) {
    right--;
  }
  return std::make_pair(left, right);
}

inline std::string trim_copy(const std::string &s) {
  auto r = trim(s.data(), s.data() + s.size(), 0, s.size());
  return s.substr(r.first, r.second - r.first);
}

inline std::string trim_double_quotes_copy(const std::string &s) {
  if (s.length() >= 2 && s.front() == '"' && s.back() == '"') {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

inline std::string unquote_param(const std::string &s) {
  if (s.size() < 2 || s.front() != '"' || s.back() != '"') {
    return s;
  }
  std::string out;
  for (size_t i = 1; i + 1 < s.size(); i++) {
    if (s[i] == '\\' && i + 2 < s.size() &&
        (s[i + 1] == '"' || s[i + 1] == '\\')) {
      i++;
    }
    out += s[i];
  }
  return out;
}

inline void
divide(const char *data, std::size_t size, char d,
       std::function<void(const char *, std::size_t, const char *, std::size_t)>
           fn) {
  const auto it = std::find(data, data + size, d);
  const auto found = static_cast<std::size_t>(it != data + size);
  const auto lhs_data = data;
  const auto lhs_size = static_cast<std::size_t>(it - data);
  const auto rhs_data = it + found;
  const auto rhs_size = size - lhs_size - found;

  fn(lhs_data, lhs_size, rhs_data, rhs_size);
}

inline void
divide(const std::string &str, char d,
       std::function<void(const char *, std::size_t, const char *, std::size_t)>
           fn) {
  divide(str.data(), str.size(), d, std::move(fn));
}

inline void split(const char *b, const char *e, char d,
                  std::function<void(const char *, const char *)> fn) {
  return split(b, e, d, (std::numeric_limits<size_t>::max)(), std::move(fn));
}

inline void split(const char *b, const char *e, char d, size_t m,
                  std::function<void(const char *, const char *)> fn) {
  size_t i = 0;
  size_t beg = 0;
  size_t count = 1;

  while (e ? (b + i < e) : (b[i] != '\0')) {
    if (b[i] == d && count < m) {
      auto r = trim(b, e, beg, i);
      if (r.first < r.second) {
        fn(&b[r.first], &b[r.second]);
      }
      beg = i + 1;
      count++;
    }
    i++;
  }

  if (i) {
    auto r = trim(b, e, beg, i);
    if (r.first < r.second) {
      fn(&b[r.first], &b[r.second]);
    }
  }
}

inline void split_unquoted(const char *b, const char *e, char d, size_t m,
                           std::function<void(const char *, const char *)> fn) {
  size_t i = 0;
  size_t beg = 0;
  size_t count = 1;
  auto in_quotes = false;

  auto has = [&](size_t j) { return e ? (b + j < e) : (b[j] != '\0'); };
  while (has(i)) {
    if (in_quotes && b[i] == '\\' && has(i + 1)) {

      i++;
    } else if (b[i] == '"') {
      in_quotes = !in_quotes;
    } else if (b[i] == d && !in_quotes && count < m) {
      auto r = trim(b, e, beg, i);
      if (r.first < r.second) {
        fn(&b[r.first], &b[r.second]);
      }
      beg = i + 1;
      count++;
    }
    i++;
  }

  if (i) {
    auto r = trim(b, e, beg, i);
    if (r.first < r.second) {
      fn(&b[r.first], &b[r.second]);
    }
  }
}

inline void split_unquoted(const char *b, const char *e, char d,
                           std::function<void(const char *, const char *)> fn) {
  return split_unquoted(b, e, d, (std::numeric_limits<size_t>::max)(),
                        std::move(fn));
}

inline void divide_param_pair(const char *b, const char *e, std::string &key,
                              std::string &val) {
  divide(
      b, static_cast<std::size_t>(e - b), '=',
      [&](const char *kb, std::size_t klen, const char *vb, std::size_t vlen) {
        const auto kr = trim(kb, kb + klen, 0, klen);
        key.assign(kb + kr.first, kb + kr.second);
        const auto vr = trim(vb, vb + vlen, 0, vlen);
        val.assign(vb + vr.first, vb + vr.second);
      });
}

inline bool split_find(const char *b, const char *e, char d, size_t m,
                       std::function<bool(const char *, const char *)> fn) {
  size_t i = 0;
  size_t beg = 0;
  size_t count = 1;

  while (e ? (b + i < e) : (b[i] != '\0')) {
    if (b[i] == d && count < m) {
      auto r = trim(b, e, beg, i);
      if (r.first < r.second) {
        auto found = fn(&b[r.first], &b[r.second]);
        if (found) {
          return true;
        }
      }
      beg = i + 1;
      count++;
    }
    i++;
  }

  if (i) {
    auto r = trim(b, e, beg, i);
    if (r.first < r.second) {
      auto found = fn(&b[r.first], &b[r.second]);
      if (found) {
        return true;
      }
    }
  }

  return false;
}

inline bool split_find(const char *b, const char *e, char d,
                       std::function<bool(const char *, const char *)> fn) {
  return split_find(b, e, d, (std::numeric_limits<size_t>::max)(),
                    std::move(fn));
}

inline stream_line_reader::stream_line_reader(Stream &strm, char *fixed_buffer,
                                              size_t fixed_buffer_size)
    : strm_(strm), fixed_buffer_(fixed_buffer),
      fixed_buffer_size_(fixed_buffer_size) {}

inline const char *stream_line_reader::ptr() const {
  if (growable_buffer_.empty()) {
    return fixed_buffer_;
  } else {
    return growable_buffer_.data();
  }
}

inline size_t stream_line_reader::size() const {
  if (growable_buffer_.empty()) {
    return fixed_buffer_used_size_;
  } else {
    return growable_buffer_.size();
  }
}

inline bool stream_line_reader::end_with_crlf() const {
  auto end = ptr() + size();
  return size() >= 2 && end[-2] == '\r' && end[-1] == '\n';
}

inline bool stream_line_reader::getline() {
  fixed_buffer_used_size_ = 0;
  growable_buffer_.clear();

#ifndef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
  char prev_byte = 0;
#endif

  for (size_t i = 0;; i++) {

    size_t buffered_size = 0;
    if (auto buffered = strm_.buffered_data(buffered_size)) {
      auto take = buffered_size;
      auto terminated = false;

      for (size_t at = 0; at < buffered_size;) {
        auto nl = static_cast<const char *>(
            memchr(buffered + at, '\n', buffered_size - at));
        if (!nl) {
          break;
        }
        auto pos = static_cast<size_t>(nl - buffered);
#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
        take = pos + 1;
        terminated = true;
        break;
#else

        if ((pos > 0 ? buffered[pos - 1] : prev_byte) == '\r') {
          take = pos + 1;
          terminated = true;
          break;
        }
        at = pos + 1;
#endif
      }

      if (size() + take > CPPHTTPLIB_MAX_LINE_LENGTH) {
        return false;
      }
#ifndef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
      prev_byte = buffered[take - 1];
#endif
      append(buffered, take);
      strm_.consume_buffered(take);
      i += take;
      if (terminated) {
        return true;
      }
      continue;
    }

    if (size() >= CPPHTTPLIB_MAX_LINE_LENGTH) {

      return false;
    }
    char byte;
    auto n = strm_.read(&byte, 1);

    if (n < 0) {
      return false;
    } else if (n == 0) {
      if (i == 0) {
        return false;
      } else {
        break;
      }
    }

    append(byte);

#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
    if (byte == '\n') {
      break;
    }
#else
    if (prev_byte == '\r' && byte == '\n') {
      break;
    }
    prev_byte = byte;
#endif
  }

  return true;
}

inline void stream_line_reader::append(char c) { append(&c, 1); }

inline void stream_line_reader::append(const char *data, size_t size) {

  if (growable_buffer_.empty() &&
      fixed_buffer_used_size_ + size < fixed_buffer_size_) {
    memcpy(fixed_buffer_ + fixed_buffer_used_size_, data, size);
    fixed_buffer_used_size_ += size;
    fixed_buffer_[fixed_buffer_used_size_] = '\0';
  } else {

    if (growable_buffer_.empty()) {
      growable_buffer_.assign(fixed_buffer_, fixed_buffer_used_size_);
    }
    growable_buffer_.append(data, size);
  }
}

inline mmap::mmap(const char *path) { open(path); }

inline mmap::~mmap() { close(); }

inline bool mmap::open(const char *path) {
  close();

  fd_ = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd_ == -1) {
    return false;
  }

  struct stat sb;
  if (fstat(fd_, &sb) == -1 || !S_ISREG(sb.st_mode) ||
      !fits_in_size_t(static_cast<uint64_t>(sb.st_size))) {
    close();
    return false;
  }
  size_ = static_cast<size_t>(sb.st_size);

  return true;
}

inline bool mmap::is_open() const { return fd_ != -1; }

inline size_t mmap::size() const { return size_; }

inline void mmap::close() {
  if (fd_ != -1) {
    ::close(fd_);
    fd_ = -1;
  }
  size_ = 0;
}
inline int close_socket(socket_t sock) noexcept { return close(sock); }

template <typename T> inline ssize_t handle_EINTR(T fn) {
  ssize_t res = 0;
  while (true) {
    res = fn();
    if (res < 0 && errno == EINTR) {
      std::this_thread::sleep_for(std::chrono::microseconds{1});
      continue;
    }
    break;
  }
  return res;
}

inline size_t mmap::read(size_t offset, char *buf, size_t len) const {
  if (offset >= size_) {
    return 0;
  }
  len = (std::min)(len, size_ - offset);
  auto n = handle_EINTR(
      [&]() { return ::pread(fd_, buf, len, static_cast<off_t>(offset)); });
  return n > 0 ? static_cast<size_t>(n) : 0;
}

inline ssize_t read_socket(socket_t sock, void *ptr, size_t size, int flags) {
  return handle_EINTR([&]() { return recv(sock, ptr, size, flags); });
}

inline ssize_t send_socket(socket_t sock, const void *ptr, size_t size,
                           int flags) {
  return handle_EINTR([&]() { return send(sock, ptr, size, flags); });
}

inline int poll_wrapper(struct pollfd *fds, nfds_t nfds, int timeout) {
  return ::poll(fds, nfds, timeout);
}

inline ssize_t select_impl(socket_t sock, short events, time_t sec,
                           time_t usec) {
  struct pollfd pfd;
  pfd.fd = sock;
  pfd.events = events;
  pfd.revents = 0;

  auto timeout = sec < 0 ? -1 : static_cast<int>(sec * 1000 + usec / 1000);

  return handle_EINTR([&]() { return poll_wrapper(&pfd, 1, timeout); });
}

inline ssize_t select_read(socket_t sock, time_t sec, time_t usec) {
  return select_impl(sock, POLLIN, sec, usec);
}

inline ssize_t select_write(socket_t sock, time_t sec, time_t usec) {
  return select_impl(sock, POLLOUT, sec, usec);
}

inline std::chrono::steady_clock::time_point deadline_after(time_t sec,
                                                            time_t usec) {
  auto now = std::chrono::steady_clock::now();
  auto never = (std::chrono::steady_clock::time_point::max)();
  if (sec < 0 ||
      sec >= std::chrono::duration_cast<std::chrono::seconds>(never - now)
                 .count()) {
    return never;
  }
  return now + std::chrono::seconds(sec) + std::chrono::microseconds(usec);
}

inline ssize_t poll_until(struct pollfd *fds, nfds_t nfds,
                          std::chrono::steady_clock::time_point deadline,
                          const std::function<bool()> &interrupted = nullptr) {
  assert(nfds > 0);
  const auto never = (std::chrono::steady_clock::time_point::max)();
  const auto slice_msec = 100;
  while (!(interrupted && interrupted())) {
    auto timeout = -1;
    auto last = true;
    if (deadline != never) {
      auto left_usec = std::chrono::duration_cast<std::chrono::microseconds>(
                           deadline - std::chrono::steady_clock::now())
                           .count();

      auto left_msec =
          (std::max)((left_usec + 999) / 1000, decltype(left_usec){0});
      last = left_msec <= INT_MAX;
      timeout = last ? static_cast<int>(left_msec) : INT_MAX;
    }
    if (interrupted && (timeout < 0 || timeout > slice_msec)) {
      timeout = slice_msec;
      last = false;
    }
    auto ret = handle_EINTR([&]() { return poll_wrapper(fds, nfds, timeout); });
    if (ret != 0 || last) {
      return ret;
    }
  }
  return 0;
}

inline ssize_t
select_until(socket_t sock, short events,
             std::chrono::steady_clock::time_point deadline,
             const std::function<bool()> &interrupted = nullptr) {
  struct pollfd pfd;
  pfd.fd = sock;
  pfd.events = events;
  pfd.revents = 0;
  return poll_until(&pfd, 1, deadline, interrupted);
}

inline ssize_t select_interruptible(socket_t sock, short events, time_t sec,
                                    time_t usec,
                                    const std::function<bool()> &interrupted) {
  if (!interrupted) {
    return select_impl(sock, events, sec, usec);
  }
  return select_until(sock, events, deadline_after(sec, usec), interrupted);
}

inline ssize_t
select_read_interruptible(socket_t sock, time_t sec, time_t usec,
                          const std::function<bool()> &interrupted) {
  return select_interruptible(sock, POLLIN, sec, usec, interrupted);
}

inline bool is_socket_alive(socket_t sock) {
  const auto val = detail::select_read(sock, 0, 0);
  if (val == 0) {
    return true;
  } else if (val < 0 && errno == EBADF) {
    return false;
  }
  char buf[1];
  return detail::read_socket(sock, &buf[0], sizeof(buf), MSG_PEEK) > 0;
}

class SocketStream final : public Stream {
public:
  SocketStream(socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
               time_t write_timeout_sec, time_t write_timeout_usec,
               time_t max_timeout_msec = 0,
               std::chrono::time_point<std::chrono::steady_clock> start_time =
                   (std::chrono::steady_clock::time_point::min)());
  ~SocketStream() override;

  bool is_readable() const override;
  bool wait_readable() const override;
  bool wait_writable() const override;
  bool is_peer_alive() const override;
  ssize_t read(char *ptr, size_t size) override;
  ssize_t write(const char *ptr, size_t size) override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  socket_t socket() const override;
  time_t duration() const override;
  void set_read_timeout(time_t sec, time_t usec = 0) override;
  void set_max_timeout(time_t msec) override;
  void set_read_interrupt(std::function<bool()> interrupted) override;
  const char *buffered_data(size_t &size) const override;
  void consume_buffered(size_t size) override;

  void set_readable_hint() { readable_hint_ = true; }

  void release_buffer();

private:
  bool ensure_readable();

  socket_t sock_;

  std::atomic<time_t> read_timeout_sec_;
  std::atomic<time_t> read_timeout_usec_;
  time_t write_timeout_sec_;
  time_t write_timeout_usec_;
  time_t max_timeout_msec_;
  std::chrono::time_point<std::chrono::steady_clock> start_time_;
  std::function<bool()> read_interrupted_;

  std::vector<char> read_buff_;
  size_t read_buff_off_ = 0;
  size_t read_buff_content_size_ = 0;
  bool readable_hint_ = false;

  static const size_t read_buff_size_ = 1024l * 4;
};

template <typename F>
inline ssize_t keep_alive_while(const std::atomic<socket_t> &svr_sock,
                                socket_t sock, time_t keep_alive_timeout_sec,
                                F keep_waiting) {
  using namespace std::chrono;

  const auto interval_usec =
      CPPHTTPLIB_KEEPALIVE_TIMEOUT_CHECK_INTERVAL_USECOND;

  if (select_read(sock, 0, interval_usec) > 0) {
    return 1;
  }

  const auto start = steady_clock::now() - microseconds{interval_usec};
  const auto timeout = seconds{keep_alive_timeout_sec};

  while (true) {
    if (svr_sock == INVALID_SOCKET) {
      return -1;
    }
    if (!keep_waiting()) {
      return 0;
    }
    auto val = select_read(sock, 0, interval_usec);
    if (val != 0) {
      return val;
    }
    if (steady_clock::now() - start > timeout) {
      return -1;
    }
  }
}

inline bool keep_alive(const std::atomic<socket_t> &svr_sock, socket_t sock,
                       time_t keep_alive_timeout_sec) {
  return keep_alive_while(svr_sock, sock, keep_alive_timeout_sec,
                          [] { return true; }) > 0;
}

template <typename S, typename W, typename T>
inline bool process_server_socket_core(S &strm, size_t &served,
                                       size_t keep_alive_max_count,
                                       W wait_for_next_request, T callback) {
  auto ret = false;

  for (; keep_alive_max_count == 0 || served < keep_alive_max_count; served++) {
    if (!strm.is_readable()) {
      if (!wait_for_next_request()) {
        break;
      }
      strm.set_readable_hint();
    }
    auto close_connection = served + 1 == keep_alive_max_count;
    auto connection_closed = false;
    ret = callback(strm, close_connection, connection_closed);
    if (!ret || connection_closed) {
      break;
    }
  }
  return ret;
}

template <typename T>
inline bool
process_server_socket(const std::atomic<socket_t> &svr_sock, socket_t sock,
                      size_t keep_alive_max_count,
                      time_t keep_alive_timeout_sec, time_t read_timeout_sec,
                      time_t read_timeout_usec, time_t write_timeout_sec,
                      time_t write_timeout_usec, T callback) {

  SocketStream strm(sock, read_timeout_sec, read_timeout_usec,
                    write_timeout_sec, write_timeout_usec);
  size_t served = 0;
  return process_server_socket_core(
      strm, served, keep_alive_max_count,
      [&]() { return keep_alive(svr_sock, sock, keep_alive_timeout_sec); },
      callback);
}

inline bool process_client_socket(
    socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
    time_t write_timeout_sec, time_t write_timeout_usec,
    time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    std::function<bool(Stream &)> callback) {
  SocketStream strm(sock, read_timeout_sec, read_timeout_usec,
                    write_timeout_sec, write_timeout_usec, max_timeout_msec,
                    start_time);
  return callback(strm);
}

inline int shutdown_socket(socket_t sock) noexcept {
  return shutdown(sock, SHUT_RDWR);
}

inline void drain_and_close_socket(socket_t sock,
                                   time_t wait_msec = 100) noexcept {
  shutdown(sock, SHUT_WR);

  char buf[CPPHTTPLIB_RECV_BUFSIZ];
  size_t total = 0;
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_msec);
  auto usec_left = [&]() {
    const auto left = std::chrono::duration_cast<std::chrono::microseconds>(
                          deadline - std::chrono::steady_clock::now())
                          .count();
    return static_cast<time_t>(
        (std::max)(left, std::chrono::microseconds::rep(0)));
  };

  do {
    if (select_read(sock, 0, usec_left()) <= 0) {
      break;
    }
    const auto n = read_socket(sock, buf, sizeof(buf), CPPHTTPLIB_RECV_FLAGS);
    if (n <= 0) {
      break;
    }
    total += static_cast<size_t>(n);
  } while (total < size_t(1024u * 1024u) && usec_left() > 0);

  shutdown_socket(sock);
  close_socket(sock);
}

inline std::string escape_abstract_namespace_unix_domain(const std::string &s) {
  if (s.size() > 1 && s[0] == '\0') {
    auto ret = s;
    ret[0] = '@';
    return ret;
  }
  return s;
}

inline std::string
unescape_abstract_namespace_unix_domain(const std::string &s) {
  if (s.size() > 1 && s[0] == '@') {
    auto ret = s;
    ret[0] = '\0';
    return ret;
  }
  return s;
}

inline void freeaddrinfo_with_timeout(struct addrinfo *res) {
  if (res) {
    freeaddrinfo(res);
  }
}

inline int getaddrinfo_with_timeout(const char *node, const char *service,
                                    const struct addrinfo *hints,
                                    struct addrinfo **res, time_t timeout_sec) {
#ifdef CPPHTTPLIB_USE_NON_BLOCKING_GETADDRINFO
  if (timeout_sec <= 0) {

    return getaddrinfo(node, service, hints, res);
  }

#if TARGET_OS_MAC && defined(__clang__)
  if (!node) {
    return EAI_NONAME;
  }

  CFStringRef hostname_ref = CFStringCreateWithCString(
      kCFAllocatorDefault, node, kCFStringEncodingUTF8);
  if (!hostname_ref) {
    return EAI_MEMORY;
  }

  CFHostRef host_ref = CFHostCreateWithName(kCFAllocatorDefault, hostname_ref);
  CFRelease(hostname_ref);
  if (!host_ref) {
    return EAI_MEMORY;
  }

  struct CFHostContext {
    bool completed = false;
    bool success = false;
    CFArrayRef addresses = nullptr;
    std::mutex mutex;
    std::condition_variable cv;
  } context;

  CFHostClientContext client_context;
  memset(&client_context, 0, sizeof(client_context));
  client_context.info = &context;

  auto callback = [](CFHostRef theHost, CFHostInfoType,
                     const CFStreamError *error, void *info) {
    auto ctx = static_cast<CFHostContext *>(info);
    std::lock_guard<std::mutex> lock(ctx->mutex);

    if (error && error->error != 0) {
      ctx->success = false;
    } else {
      Boolean hasBeenResolved;
      ctx->addresses = CFHostGetAddressing(theHost, &hasBeenResolved);
      if (ctx->addresses && hasBeenResolved) {
        CFRetain(ctx->addresses);
        ctx->success = true;
      } else {
        ctx->success = false;
      }
    }
    ctx->completed = true;
    ctx->cv.notify_one();
  };

  if (!CFHostSetClient(host_ref, callback, &client_context)) {
    CFRelease(host_ref);
    return EAI_SYSTEM;
  }

  CFRunLoopRef run_loop = CFRunLoopGetCurrent();
  CFHostScheduleWithRunLoop(host_ref, run_loop, kCFRunLoopDefaultMode);

  CFStreamError stream_error;
  if (!CFHostStartInfoResolution(host_ref, kCFHostAddresses, &stream_error)) {
    CFHostUnscheduleFromRunLoop(host_ref, run_loop, kCFRunLoopDefaultMode);
    CFRelease(host_ref);
    return EAI_FAIL;
  }

  auto timeout_time =
      std::chrono::steady_clock::now() + std::chrono::seconds(timeout_sec);
  bool timed_out = false;

  {
    std::unique_lock<std::mutex> lock(context.mutex);

    while (!context.completed) {
      auto now = std::chrono::steady_clock::now();
      if (now >= timeout_time) {
        timed_out = true;
        break;
      }

      lock.unlock();
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, true);
      lock.lock();
    }
  }

  CFHostUnscheduleFromRunLoop(host_ref, run_loop, kCFRunLoopDefaultMode);
  CFHostSetClient(host_ref, nullptr, nullptr);

  if (timed_out || !context.completed) {
    CFHostCancelInfoResolution(host_ref, kCFHostAddresses);
    CFRelease(host_ref);
    return EAI_AGAIN;
  }

  if (!context.success || !context.addresses) {
    CFRelease(host_ref);
    return EAI_NODATA;
  }

  CFIndex count = CFArrayGetCount(context.addresses);
  if (count == 0) {
    CFRelease(context.addresses);
    CFRelease(host_ref);
    return EAI_NODATA;
  }

  struct addrinfo *result_addrinfo = nullptr;
  struct addrinfo **current = &result_addrinfo;

  for (CFIndex i = 0; i < count; i++) {
    CFDataRef addr_data =
        static_cast<CFDataRef>(CFArrayGetValueAtIndex(context.addresses, i));
    if (!addr_data)
      continue;

    const struct sockaddr *sockaddr_ptr =
        reinterpret_cast<const struct sockaddr *>(CFDataGetBytePtr(addr_data));
    socklen_t sockaddr_len = static_cast<socklen_t>(CFDataGetLength(addr_data));

    *current = static_cast<struct addrinfo *>(malloc(sizeof(struct addrinfo)));
    if (!*current) {
      freeaddrinfo(result_addrinfo);
      CFRelease(context.addresses);
      CFRelease(host_ref);
      return EAI_MEMORY;
    }

    memset(*current, 0, sizeof(struct addrinfo));

    (*current)->ai_family = sockaddr_ptr->sa_family;
    (*current)->ai_socktype = hints ? hints->ai_socktype : SOCK_STREAM;
    (*current)->ai_protocol = hints ? hints->ai_protocol : IPPROTO_TCP;
    (*current)->ai_addrlen = sockaddr_len;

    (*current)->ai_addr = static_cast<struct sockaddr *>(malloc(sockaddr_len));
    if (!(*current)->ai_addr) {
      freeaddrinfo(result_addrinfo);
      CFRelease(context.addresses);
      CFRelease(host_ref);
      return EAI_MEMORY;
    }
    memcpy((*current)->ai_addr, sockaddr_ptr, sockaddr_len);

    if (service && *service) {
      int port = 0;
      if (parse_port(service, strlen(service), port)) {
        if (sockaddr_ptr->sa_family == AF_INET) {
          reinterpret_cast<struct sockaddr_in *>((*current)->ai_addr)
              ->sin_port = htons(static_cast<uint16_t>(port));
        } else if (sockaddr_ptr->sa_family == AF_INET6) {
          reinterpret_cast<struct sockaddr_in6 *>((*current)->ai_addr)
              ->sin6_port = htons(static_cast<uint16_t>(port));
        }
      }
    }

    current = &((*current)->ai_next);
  }

  CFRelease(context.addresses);
  CFRelease(host_ref);

  *res = result_addrinfo;
  return 0;
#elif defined(_GNU_SOURCE) && defined(__GLIBC__) &&                            \
    (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 2)) &&             \
    !defined(CPPHTTPLIB_THREAD_SANITIZER)

  struct gaicb request{};
  struct gaicb *requests[1] = {&request};
  struct sigevent sevp{};
  struct timespec timeout{timeout_sec, 0};

  request.ar_name = node;
  request.ar_service = service;
  request.ar_request = hints;
  sevp.sigev_notify = SIGEV_NONE;

  int rc = getaddrinfo_a(GAI_NOWAIT, requests, 1, &sevp);
  if (rc != 0) {
    return rc;
  }

  auto cleanup = scope_exit([&] {
    if (request.ar_result) {
      freeaddrinfo(request.ar_result);
    }
  });

  int wait_result = gai_suspend(requests, 1, &timeout);

  if (wait_result == 0 || wait_result == EAI_ALLDONE) {
    int gai_result = gai_error(&request);
    if (gai_result == 0) {
      *res = request.ar_result;
      request.ar_result = nullptr;
      return 0;
    }
    return gai_result;
  }

  gai_cancel(&request);
  while (gai_error(&request) == EAI_INPROGRESS) {
    gai_suspend(requests, 1, nullptr);
  }
  return wait_result;
#else

  struct GetAddrInfoState {
    ~GetAddrInfoState() {
      if (info) {
        freeaddrinfo(info);
      }
    }

    std::mutex mutex;
    std::condition_variable result_cv;
    bool completed = false;
    int result = EAI_SYSTEM;
    std::string node;
    std::string service;
    struct addrinfo hints;
    struct addrinfo *info = nullptr;
  };

  auto state = std::make_shared<GetAddrInfoState>();
  if (node) {
    state->node = node;
  }
  state->service = service;
  state->hints = *hints;

  std::thread resolve_thread([state]() {
    auto thread_result =
        getaddrinfo(state->node.c_str(), state->service.c_str(), &state->hints,
                    &state->info);

    std::lock_guard<std::mutex> lock(state->mutex);
    state->result = thread_result;
    state->completed = true;
    state->result_cv.notify_one();
  });

  std::unique_lock<std::mutex> lock(state->mutex);
  auto finished =
      state->result_cv.wait_for(lock, std::chrono::seconds(timeout_sec),
                                [&] { return state->completed; });

  if (finished) {

    resolve_thread.join();
    *res = state->info;
    state->info = nullptr;
    return state->result;
  } else {

    resolve_thread.detach();
    return EAI_AGAIN;
  }
#endif
#else
  (void)(timeout_sec);
  return getaddrinfo(node, service, hints, res);
#endif
}

inline socket_t create_socket_for(const struct addrinfo &ai, bool tcp_nodelay,
                                  bool ipv6_v6only,
                                  const SocketOptions &socket_options) {
  if (ai.ai_family == AF_UNIX) {
#ifdef SOCK_CLOEXEC
    auto sock =
        socket(ai.ai_family, ai.ai_socktype | SOCK_CLOEXEC, ai.ai_protocol);
#else
    auto sock = socket(ai.ai_family, ai.ai_socktype, ai.ai_protocol);
#endif
    if (sock == INVALID_SOCKET) {
      return INVALID_SOCKET;
    }

#ifndef SOCK_CLOEXEC
    fcntl(sock, F_SETFD, FD_CLOEXEC);
#endif

    if (socket_options) {
      socket_options(sock);
    }

    return sock;
  }

#ifdef SOCK_CLOEXEC
  auto sock =
      socket(ai.ai_family, ai.ai_socktype | SOCK_CLOEXEC, ai.ai_protocol);
#else
  auto sock = socket(ai.ai_family, ai.ai_socktype, ai.ai_protocol);
#endif

  if (sock == INVALID_SOCKET) {
    return INVALID_SOCKET;
  }

#if !defined _WIN32 && !defined SOCK_CLOEXEC
  if (fcntl(sock, F_SETFD, FD_CLOEXEC) == -1) {
    close_socket(sock);
    return INVALID_SOCKET;
  }
#endif

  if (tcp_nodelay) {
    set_socket_opt(sock, IPPROTO_TCP, TCP_NODELAY, 1);
  }

  if (ai.ai_family == AF_INET6) {
    set_socket_opt(sock, IPPROTO_IPV6, IPV6_V6ONLY, ipv6_v6only ? 1 : 0);
  }

  if (socket_options) {
    socket_options(sock);
  }

  return sock;
}

template <typename Open>
socket_t open_socket(const std::string &host, const std::string &ip, int port,
                     int address_family, int socket_flags, Open open,
                     time_t timeout_sec = 0) {

  const char *node = nullptr;
  struct addrinfo hints;
  struct addrinfo *result;

  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_IP;

  if (!ip.empty()) {
    node = ip.c_str();

    hints.ai_family = AF_UNSPEC;
    hints.ai_flags = AI_NUMERICHOST;
  } else {
    if (!host.empty()) {
      node = host.c_str();
    }
    hints.ai_family = address_family;
    hints.ai_flags = socket_flags;
  }

  if (hints.ai_family == AF_UNIX) {
    const auto addrlen = host.length();
    if (addrlen > sizeof(sockaddr_un::sun_path)) {
      return INVALID_SOCKET;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;

    auto unescaped_host = unescape_abstract_namespace_unix_domain(host);
    std::copy(unescaped_host.begin(), unescaped_host.end(), addr.sun_path);

    hints.ai_addr = reinterpret_cast<sockaddr *>(&addr);
    hints.ai_addrlen =
        static_cast<socklen_t>(sizeof(addr) - sizeof(addr.sun_path) + addrlen);

    return open(&hints);
  }

  auto service = std::to_string(port);

  if (getaddrinfo_with_timeout(node, service.c_str(), &hints, &result,
                               timeout_sec)) {
#if defined __linux__ && !defined __ANDROID__
    res_init();
#endif
    return INVALID_SOCKET;
  }
  auto se = detail::scope_exit([&] { freeaddrinfo_with_timeout(result); });

  return open(result);
}

template <typename BindOrConnect>
socket_t create_socket(const std::string &host, const std::string &ip, int port,
                       int address_family, int socket_flags, bool tcp_nodelay,
                       bool ipv6_v6only, SocketOptions socket_options,
                       BindOrConnect bind_or_connect) {
  return open_socket(host, ip, port, address_family, socket_flags,
                     [&](const struct addrinfo *list) -> socket_t {
                       for (auto rp = list; rp; rp = rp->ai_next) {
                         auto sock = create_socket_for(
                             *rp, tcp_nodelay, ipv6_v6only, socket_options);
                         if (sock == INVALID_SOCKET) {
                           continue;
                         }
                         if (bind_or_connect(sock, *rp)) {
                           return sock;
                         }
                         close_socket(sock);
                       }
                       return INVALID_SOCKET;
                     });
}

inline void set_nonblocking(socket_t sock, bool nonblocking) {
  auto flags = fcntl(sock, F_GETFL, 0);
  fcntl(sock, F_SETFL,
        nonblocking ? (flags | O_NONBLOCK) : (flags & (~O_NONBLOCK)));
}

inline bool is_connection_error() { return errno != EINPROGRESS; }

inline bool is_would_block_error() {
  return errno == EAGAIN || errno == EWOULDBLOCK;
}

inline bool bind_ip_address(socket_t sock, const std::string &host) {
  struct addrinfo hints;
  struct addrinfo *result;

  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = 0;

  if (getaddrinfo_with_timeout(host.c_str(), "0", &hints, &result, 0)) {
    return false;
  }

  auto se = detail::scope_exit([&] { freeaddrinfo_with_timeout(result); });

  auto ret = false;
  for (auto rp = result; rp; rp = rp->ai_next) {
    const auto &ai = *rp;
    if (!::bind(sock, ai.ai_addr, static_cast<socklen_t>(ai.ai_addrlen))) {
      ret = true;
      break;
    }
  }

  return ret;
}

#if !defined _WIN32 && !defined ANDROID && !defined _AIX && !defined __MVS__
#define USE_IF2IP
#endif

#ifdef USE_IF2IP
inline std::string if2ip(int address_family, const std::string &ifn) {
  struct ifaddrs *ifap;
  getifaddrs(&ifap);
  auto se = detail::scope_exit([&] { freeifaddrs(ifap); });

  std::string addr_candidate;
  for (auto ifa = ifap; ifa; ifa = ifa->ifa_next) {
    if (ifa->ifa_addr && ifn == ifa->ifa_name &&
        (AF_UNSPEC == address_family ||
         ifa->ifa_addr->sa_family == address_family)) {
      if (ifa->ifa_addr->sa_family == AF_INET) {
        auto sa = reinterpret_cast<struct sockaddr_in *>(ifa->ifa_addr);
        char buf[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &sa->sin_addr, buf, INET_ADDRSTRLEN)) {
          return std::string(buf, INET_ADDRSTRLEN);
        }
      } else if (ifa->ifa_addr->sa_family == AF_INET6) {
        auto sa = reinterpret_cast<struct sockaddr_in6 *>(ifa->ifa_addr);
        if (!IN6_IS_ADDR_LINKLOCAL(&sa->sin6_addr)) {
          char buf[INET6_ADDRSTRLEN] = {};
          if (inet_ntop(AF_INET6, &sa->sin6_addr, buf, INET6_ADDRSTRLEN)) {

            auto s6_addr_head = sa->sin6_addr.s6_addr[0];
            if (s6_addr_head == 0xfc || s6_addr_head == 0xfd) {
              addr_candidate = std::string(buf, INET6_ADDRSTRLEN);
            } else {
              return std::string(buf, INET6_ADDRSTRLEN);
            }
          }
        }
      }
    }
  }
  return addr_candidate;
}
#endif

inline std::vector<const struct addrinfo *>
interleave_address_families(const struct addrinfo *list) {
  std::vector<const struct addrinfo *> first;
  std::vector<const struct addrinfo *> other;
  for (auto rp = list; rp; rp = rp->ai_next) {
    (rp->ai_family == list->ai_family ? first : other).push_back(rp);
  }

  std::vector<const struct addrinfo *> addrs;
  for (size_t i = 0; i < first.size() || i < other.size(); i++) {
    if (i < first.size()) {
      addrs.push_back(first[i]);
    }
    if (i < other.size()) {
      addrs.push_back(other[i]);
    }
  }
  return addrs;
}

inline socket_t
connect_to_any(const std::vector<const struct addrinfo *> &addrs,
               bool tcp_nodelay, bool ipv6_v6only,
               const SocketOptions &socket_options, const std::string &bind_ip,
               time_t timeout_sec, time_t timeout_usec,
               const std::function<bool()> &interrupted, Error &error) {
  using clock = std::chrono::steady_clock;
  const auto delay =
      std::chrono::milliseconds(CPPHTTPLIB_CONNECTION_ATTEMPT_DELAY_MSECOND);
  const auto deadline = deadline_after(timeout_sec, timeout_usec);

  auto next = size_t{0};
  auto next_start = clock::now();
  std::vector<struct pollfd> pending;
  auto se = detail::scope_exit([&] {
    for (const auto &pfd : pending) {
      close_socket(pfd.fd);
    }
  });

  auto start = [&](const struct addrinfo &ai) -> socket_t {
    auto sock = create_socket_for(ai, tcp_nodelay, ipv6_v6only, socket_options);
    if (sock == INVALID_SOCKET) {
      return INVALID_SOCKET;
    }

    if (!bind_ip.empty() && !bind_ip_address(sock, bind_ip)) {
      error = Error::BindIPAddress;
      close_socket(sock);
      return INVALID_SOCKET;
    }

    set_nonblocking(sock, true);
    if (::connect(sock, ai.ai_addr, static_cast<socklen_t>(ai.ai_addrlen)) ==
        0) {
      return sock;
    }
    if (is_connection_error()) {
      error = Error::Connection;
      close_socket(sock);
      return INVALID_SOCKET;
    }

    struct pollfd pfd;
    pfd.fd = sock;
    pfd.events = POLLIN | POLLOUT;
    pfd.revents = 0;
    pending.push_back(pfd);
    next_start = clock::now() + delay;
    return INVALID_SOCKET;
  };

  for (;;) {
    if (next < addrs.size() &&
        (pending.empty() || clock::now() >= next_start)) {
      auto sock = start(*addrs[next++]);
      if (sock != INVALID_SOCKET) {
        return sock;
      }
      continue;
    }
    if (pending.empty()) {
      return INVALID_SOCKET;
    }

    auto wake =
        next < addrs.size() ? (std::min)(next_start, deadline) : deadline;
    auto ret = poll_until(pending.data(), static_cast<nfds_t>(pending.size()),
                          wake, interrupted);
    if (ret < 0) {
      error = Error::Connection;
      return INVALID_SOCKET;
    }
    if (ret == 0) {
      if (interrupted && interrupted()) {
        error = Error::Canceled;
        return INVALID_SOCKET;
      }
      if (clock::now() >= deadline) {
        error = Error::ConnectionTimeout;
        return INVALID_SOCKET;
      }
      continue;
    }

    for (auto it = pending.begin(); it != pending.end();) {
      if (!it->revents) {
        ++it;
        continue;
      }
      auto sock = it->fd;
      it = pending.erase(it);

      auto err = 0;
      socklen_t len = sizeof(err);
      if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&err),
                     &len) >= 0 &&
          !err) {
        return sock;
      }
      close_socket(sock);
      error = Error::Connection;
      next_start = clock::now();
    }
  }
}

inline socket_t
create_client_socket(const std::string &host, const std::string &ip, int port,
                     int address_family, bool tcp_nodelay, bool ipv6_v6only,
                     SocketOptions socket_options,
                     time_t connection_timeout_sec,
                     time_t connection_timeout_usec, time_t read_timeout_sec,
                     time_t read_timeout_usec, time_t write_timeout_sec,
                     time_t write_timeout_usec, const std::string &intf,
                     Error &error, const std::function<bool()> &interrupted) {
  std::string bind_ip;
  if (!intf.empty()) {
#ifdef USE_IF2IP
    bind_ip = if2ip(address_family, intf);
    if (bind_ip.empty()) {
      bind_ip = intf;
    }
#endif
  }

  auto sock = open_socket(
      host, ip, port, address_family, 0,
      [&](const struct addrinfo *list) {
        return connect_to_any(interleave_address_families(list), tcp_nodelay,
                              ipv6_v6only, socket_options, bind_ip,
                              connection_timeout_sec, connection_timeout_usec,
                              interrupted, error);
      },
      connection_timeout_sec);

  if (sock == INVALID_SOCKET) {
    if (error == Error::Success) {
      error = Error::Connection;
    }
    return INVALID_SOCKET;
  }

  set_nonblocking(sock, false);
  set_socket_opt_time(sock, SOL_SOCKET, SO_RCVTIMEO, read_timeout_sec,
                      read_timeout_usec);
  set_socket_opt_time(sock, SOL_SOCKET, SO_SNDTIMEO, write_timeout_sec,
                      write_timeout_usec);
  error = Error::Success;
  return sock;
}

inline bool get_ip_and_port(const struct sockaddr_storage &addr,
                            socklen_t addr_len, std::string &ip, int &port) {
  if (addr.ss_family == AF_INET) {
    port = ntohs(reinterpret_cast<const struct sockaddr_in *>(&addr)->sin_port);
  } else if (addr.ss_family == AF_INET6) {
    port =
        ntohs(reinterpret_cast<const struct sockaddr_in6 *>(&addr)->sin6_port);
  } else {
    return false;
  }

  std::array<char, NI_MAXHOST> ipstr{};
  if (getnameinfo(reinterpret_cast<const struct sockaddr *>(&addr), addr_len,
                  ipstr.data(), static_cast<socklen_t>(ipstr.size()), nullptr,
                  0, NI_NUMERICHOST)) {
    return false;
  }

  ip = ipstr.data();
  return true;
}

inline void get_local_ip_and_port(socket_t sock, std::string &ip, int &port) {
  struct sockaddr_storage addr;
  socklen_t addr_len = sizeof(addr);
  if (!getsockname(sock, reinterpret_cast<struct sockaddr *>(&addr),
                   &addr_len)) {
    get_ip_and_port(addr, addr_len, ip, port);
  }
}

inline void get_remote_ip_and_port(socket_t sock, std::string &ip, int &port) {
  struct sockaddr_storage addr;
  socklen_t addr_len = sizeof(addr);

  if (!getpeername(sock, reinterpret_cast<struct sockaddr *>(&addr),
                   &addr_len)) {
    if (addr.ss_family == AF_UNIX) {
      struct ucred ucred;
      socklen_t len = sizeof(ucred);
      if (getsockopt(sock, SOL_SOCKET, SO_PEERCRED, &ucred, &len) == 0) {
        port = ucred.pid;
      }
      return;
    }
    get_ip_and_port(addr, addr_len, ip, port);
  }
}

inline std::string
find_content_type(const std::string &path,
                  const std::map<std::string, std::string> &user_data,
                  const std::string &default_content_type) {

  auto ext = case_ignore::to_lower(file_extension(path));

  auto it = user_data.find(ext);
  if (it != user_data.end()) {
    return it->second;
  }

  static const struct {
    const char *ext;
    const char *type;
  } types[] = {
      {"css", "text/css"},
      {"csv", "text/csv"},
      {"htm", "text/html"},
      {"html", "text/html"},
      {"js", "text/javascript"},
      {"mjs", "text/javascript"},
      {"txt", "text/plain"},
      {"vtt", "text/vtt"},

      {"apng", "image/apng"},
      {"avif", "image/avif"},
      {"bmp", "image/bmp"},
      {"gif", "image/gif"},
      {"png", "image/png"},
      {"svg", "image/svg+xml"},
      {"webp", "image/webp"},
      {"ico", "image/x-icon"},
      {"tif", "image/tiff"},
      {"tiff", "image/tiff"},
      {"jpg", "image/jpeg"},
      {"jpeg", "image/jpeg"},

      {"mp4", "video/mp4"},
      {"mpeg", "video/mpeg"},
      {"webm", "video/webm"},

      {"mp3", "audio/mpeg"},
      {"mpga", "audio/mpeg"},
      {"weba", "audio/webm"},
      {"wav", "audio/wave"},

      {"otf", "font/otf"},
      {"ttf", "font/ttf"},
      {"woff", "font/woff"},
      {"woff2", "font/woff2"},

      {"7z", "application/x-7z-compressed"},
      {"atom", "application/atom+xml"},
      {"pdf", "application/pdf"},
      {"json", "application/json"},
      {"rss", "application/rss+xml"},
      {"tar", "application/x-tar"},
      {"xht", "application/xhtml+xml"},
      {"xhtml", "application/xhtml+xml"},
      {"xslt", "application/xslt+xml"},
      {"xml", "application/xml"},
      {"gz", "application/gzip"},
      {"zip", "application/zip"},
      {"wasm", "application/wasm"},
  };

  for (const auto &t : types) {
    if (ext == t.ext) {
      return t.type;
    }
  }
  return default_content_type;
}

inline std::string
extract_media_type(const std::string &content_type,
                   std::map<std::string, std::string> *params = nullptr) {

  auto media_type = content_type;
  auto semicolon_pos = media_type.find(';');
  if (semicolon_pos != std::string::npos) {
    auto param_str = media_type.substr(semicolon_pos + 1);
    media_type = media_type.substr(0, semicolon_pos);

    if (params) {

      split_unquoted(param_str.data(), param_str.data() + param_str.size(), ';',
                     [&](const char *b, const char *e) {
                       std::string key;
                       std::string val;
                       divide_param_pair(b, e, key, val);

                       if (!key.empty()) {
                         params->emplace(case_ignore::to_lower(trim_copy(key)),
                                         unquote_param(val));
                       }
                     });
    }
  }

  return trim_copy(media_type);
}

inline bool can_compress_content_type(const std::string &content_type) {

  auto mime_type = case_ignore::to_lower(extract_media_type(content_type));

  static const char *const compressible[] = {
      "image/svg+xml",
      "application/javascript",
      "application/x-javascript",
      "application/json",
      "application/ld+json",
      "application/xml",
      "application/xhtml+xml",
      "application/rss+xml",
      "application/atom+xml",
      "application/xslt+xml",
      "application/protobuf",
  };

  for (auto type : compressible) {
    if (mime_type == type) {
      return true;
    }
  }
  return mime_type != "text/event-stream" && !mime_type.rfind("text/", 0);
}

inline bool parse_quality(const char *b, const char *e, std::string &token,
                          double &quality) {
  quality = 1.0;
  token.clear();

  const char *params_b = nullptr;
  std::size_t params_len = 0;

  divide(
      b, static_cast<std::size_t>(e - b), ';',
      [&](const char *lb, std::size_t llen, const char *rb, std::size_t rlen) {
        auto r = trim(lb, lb + llen, 0, llen);
        if (r.first < r.second) {
          token.assign(lb + r.first, lb + r.second);
        }
        params_b = rb;
        params_len = rlen;
      });

  if (token.empty()) {
    return false;
  }
  if (params_len == 0) {
    return true;
  }

  bool invalid = false;
  split_find(params_b, params_b + params_len, ';',
             (std::numeric_limits<size_t>::max)(),
             [&](const char *pb, const char *pe) -> bool {
               auto len = static_cast<size_t>(pe - pb);
               if (len < 2) {
                 return false;
               }
               if ((pb[0] != 'q' && pb[0] != 'Q') || pb[1] != '=') {
                 return false;
               }

               auto r = trim(pb, pe, 2, len);
               if (r.first >= r.second) {
                 invalid = true;
                 return true;
               }

               double v = 0.0;
               auto res = from_chars(pb + r.first, pb + r.second, v);
               if (res.ec != std::errc{} || res.ptr != pb + r.second ||
                   v < 0.0 || v > 1.0) {
                 invalid = true;
                 return true;
               }
               quality = v;
               return true;
             });

  return !invalid;
}

inline bool is_gzip_encoding(const std::string &encoding) {
  return case_ignore::equal(encoding, "gzip") ||
         case_ignore::equal(encoding, "x-gzip");
}

inline bool is_zlib_encoding(const std::string &encoding) {
  return is_gzip_encoding(encoding) || case_ignore::equal(encoding, "deflate");
}

inline bool is_brotli_encoding(const std::string &encoding) {
  return case_ignore::equal(encoding, "br");
}

inline bool is_zstd_encoding(const std::string &encoding) {
  return case_ignore::equal(encoding, "zstd");
}

inline EncodingType encoding_type(const Request &req,
                                  const std::string &content_type) {
  if (!can_compress_content_type(content_type)) {
    return EncodingType::None;
  }

  auto s = get_combined_header_value(req.headers, "Accept-Encoding");
  if (s.empty()) {
    return EncodingType::None;
  }

  EncodingType best = EncodingType::None;
  double best_q = 0.0;

  auto priority = [](EncodingType t) -> int {
    switch (t) {
    case EncodingType::Brotli:
      return 0;
    case EncodingType::Gzip:
      return 1;
    case EncodingType::Zstd:
      return 2;
    default:
      return 3;
    }
  };

  std::string name;
  split(s.data(), s.data() + s.size(), ',', [&](const char *b, const char *e) {
    double quality = 1.0;
    if (!parse_quality(b, e, name, quality)) {
      return;
    }
    if (quality <= 0.0) {
      return;
    }

    EncodingType type = EncodingType::None;

    if (type == EncodingType::None) {
      return;
    }

    if (quality > best_q ||
        (quality == best_q && priority(type) < priority(best))) {
      best_q = quality;
      best = type;
    }
  });

  return best;
}

inline EncodingType encoding_type(const Request &req, const Response &res,
                                  const std::string &content_type) {

  if (res.has_header("Content-Encoding")) {
    return EncodingType::None;
  }
  return encoding_type(req, content_type);
}

inline EncodingType encoding_type(const Request &req, const Response &res) {
  return encoding_type(req, res, res.get_header_value("Content-Type"));
}

inline std::unique_ptr<compressor> make_compressor(EncodingType type) {
  (void)type;
  return nullptr;
}

inline const char *encoding_name(EncodingType type) {
  switch (type) {
  case EncodingType::Gzip:
    return "gzip";
  case EncodingType::Brotli:
    return "br";
  case EncodingType::Zstd:
    return "zstd";
  default:
    return "";
  }
}

inline bool nocompressor::compress(const char *data, size_t data_length, bool,
                                   Callback callback) {
  if (!data_length) {
    return true;
  }
  return callback(data, data_length);
}

inline bool is_known_content_encoding(const std::string &encoding) {
  return is_zlib_encoding(encoding) || is_brotli_encoding(encoding) ||
         is_zstd_encoding(encoding);
}

inline std::unique_ptr<decompressor>
create_decompressor(const std::string &encoding) {
  std::unique_ptr<decompressor> decompressor;

  if (is_zlib_encoding(encoding)) {
  } else if (is_brotli_encoding(encoding)) {
  } else if (is_zstd_encoding(encoding)) {
  }

  return decompressor;
}

inline std::pair<std::unique_ptr<compressor>, const char *>
create_compressor() {
  return {nullptr, nullptr};
}

inline bool is_prohibited_header_name(const std::string &name) {

  return case_ignore::equal(name, "REMOTE_ADDR") ||
         case_ignore::equal(name, "REMOTE_PORT") ||
         case_ignore::equal(name, "LOCAL_ADDR") ||
         case_ignore::equal(name, "LOCAL_PORT");
}

inline bool has_header(const Headers &headers, const std::string &key) {
  if (is_prohibited_header_name(key)) {
    return false;
  }
  return headers.find(key) != headers.end();
}

inline const char *get_header_value(const Headers &headers,
                                    const std::string &key, const char *def,
                                    size_t id) {
  if (is_prohibited_header_name(key)) {
#ifndef CPPHTTPLIB_NO_EXCEPTIONS
    std::string msg = "Prohibited header name '" + key + "' is specified.";
    throw std::invalid_argument(msg);
#else
    return "";
#endif
  }

  auto rng = headers.equal_range(key);
  auto it = bounded_next(rng.first, id, rng.second);
  if (it != rng.second) {
    return it->second.c_str();
  }
  return def;
}

inline size_t get_header_value_count(const Headers &headers,
                                     const std::string &key) {
  return headers.count(key);
}

inline std::string get_combined_header_value(const Headers &headers,
                                             const std::string &key) {
  std::string combined;
  auto rng = headers.equal_range(key);
  for (auto it = rng.first; it != rng.second; ++it) {

    if (it->second.empty()) {
      continue;
    }
    if (!combined.empty()) {
      combined += ", ";
    }
    combined += it->second;
  }
  return combined;
}

inline bool has_header_token(const Headers &headers, const std::string &key,
                             const std::string &token) {

  auto rng = headers.equal_range(key);
  for (auto it = rng.first; it != rng.second; ++it) {
    const auto &value = it->second;
    if (split_find(value.data(), value.data() + value.size(), ',',
                   [&](const char *b, const char *e) {
                     return case_ignore::equal(std::string(b, e), token);
                   })) {
      return true;
    }
  }
  return false;
}

template <typename Map>
inline typename Map::mapped_type
get_multimap_value(const Map &m, const std::string &key, size_t id) {
  auto rng = m.equal_range(key);
  auto it = bounded_next(rng.first, id, rng.second);
  if (it != rng.second) {
    return it->second;
  }
  return typename Map::mapped_type();
}

inline void set_header(Headers &headers, const std::string &key,
                       const std::string &val) {
  if (fields::is_field_valid(key, val)) {
    headers.emplace(key, val);
  }
}

inline void erase_invalid_fields(Headers &headers) {
  for (auto it = headers.begin(); it != headers.end();) {
    if (fields::is_field_valid(it->first, it->second)) {
      ++it;
    } else {
      it = headers.erase(it);
    }
  }
}

inline bool read_headers(Stream &strm, Headers &headers,
                         size_t max_field_length) {
  const auto bufsiz = 2048;
  char buf[bufsiz];
  stream_line_reader line_reader(strm, buf, bufsiz);

  size_t header_count = 0;

  for (;;) {
    if (!line_reader.getline()) {
      return false;
    }

    auto line_terminator_len = 2;
    if (line_reader.end_with_crlf()) {

      if (line_reader.size() == 2) {
        break;
      }
    } else {
#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR

      if (line_reader.size() == 1) {
        break;
      }
      line_terminator_len = 1;
#else
      continue;
#endif
    }

    if (line_reader.size() > max_field_length) {
      return false;
    }

    if (header_count >= CPPHTTPLIB_HEADER_MAX_COUNT) {
      return false;
    }

    auto end = line_reader.ptr() + line_reader.size() - line_terminator_len;

    if (!parse_header(line_reader.ptr(), end,
                      [&](const std::string &key, const std::string &val) {
                        headers.emplace(key, val);
                      })) {
      return false;
    }

    header_count++;
  }

  auto cl_range = headers.equal_range("Content-Length");
  if (cl_range.first != cl_range.second) {
    const auto &first_val = cl_range.first->second;
    for (auto it = std::next(cl_range.first); it != cl_range.second; ++it) {
      if (it->second != first_val) {
        return false;
      }
    }
  }

  return true;
}

inline bool parse_status_line(const char *line, std::string &version,
                              int &status, std::string &reason) {
  if (std::strncmp(line, "HTTP/1.", 7) != 0 ||
      (line[7] != '0' && line[7] != '1') || line[8] != ' ' ||
      !is_ascii_digit(line[9]) || !is_ascii_digit(line[10]) ||
      !is_ascii_digit(line[11])) {
    return false;
  }

  auto p = line + 12;
  auto reason_begin = p;
  if (*p == ' ') {
    reason_begin = ++p;
    p += std::strcspn(p, "\r\n");
  }
  auto reason_end = p;

#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
  if (*p == '\r') {
    p++;
  }
#else
  if (*p++ != '\r') {
    return false;
  }
#endif
  if (*p++ != '\n' || *p != '\0') {
    return false;
  }

  version.assign(line, 8);
  status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
  reason.assign(reason_begin, reason_end);
  return true;
}

enum class ReadContentResult { Success, PayloadTooLarge, Error };

inline ReadContentResult read_content_with_length(
    Stream &strm, size_t len, ContentReceiverWithProgress out,
    size_t payload_max_length = (std::numeric_limits<size_t>::max)()) {
  char buf[CPPHTTPLIB_RECV_BUFSIZ];

  detail::BodyReader br;
  br.stream = &strm;
  br.has_content_length = true;
  br.content_length = len;
  br.payload_max_length = payload_max_length;
  br.chunked = false;
  br.bytes_read = 0;
  br.last_error = Error::Success;

  size_t r = 0;
  while (r < len) {
    auto read_len = static_cast<size_t>(len - r);
    auto to_read = (std::min)(read_len, CPPHTTPLIB_RECV_BUFSIZ);
    auto n = detail::read_body_content(&strm, br, buf, to_read);
    if (n <= 0) {

      if (br.last_error == Error::ExceedMaxPayloadSize) {
        return ReadContentResult::PayloadTooLarge;
      }
      return ReadContentResult::Error;
    }

    if (!out(buf, static_cast<size_t>(n), r, len)) {
      return ReadContentResult::Error;
    }
    r += static_cast<size_t>(n);
  }

  return ReadContentResult::Success;
}

inline bool exceeds_payload_max_length(size_t size, size_t n,
                                       size_t payload_max_length) {
  return payload_max_length > 0 &&
         (size > payload_max_length || n > payload_max_length - size);
}

inline ReadContentResult
read_content_without_length(Stream &strm, size_t payload_max_length,
                            ContentReceiverWithProgress out) {
  char buf[CPPHTTPLIB_RECV_BUFSIZ];
  size_t r = 0;
  for (;;) {
    auto n = strm.read(buf, CPPHTTPLIB_RECV_BUFSIZ);
    if (n == 0) {
      return ReadContentResult::Success;
    }
    if (n < 0) {
      return ReadContentResult::Error;
    }

    if (exceeds_payload_max_length(r, static_cast<size_t>(n),
                                   payload_max_length)) {
      return ReadContentResult::PayloadTooLarge;
    }

    if (!out(buf, static_cast<size_t>(n), r, 0)) {
      return ReadContentResult::Error;
    }
    r += static_cast<size_t>(n);
  }

  return ReadContentResult::Success;
}

template <typename T>
inline ReadContentResult read_content_chunked(Stream &strm, T &x,
                                              size_t payload_max_length,
                                              ContentReceiverWithProgress out) {
  detail::ChunkedDecoder dec(strm);

  char buf[CPPHTTPLIB_RECV_BUFSIZ];
  size_t total_len = 0;

  for (;;) {
    size_t chunk_offset = 0;
    size_t chunk_total = 0;
    auto n = dec.read_payload(buf, sizeof(buf), chunk_offset, chunk_total);
    if (n < 0) {
      return ReadContentResult::Error;
    }

    if (n == 0) {
      if (!dec.parse_trailers_into(x.trailers, x.headers)) {
        return ReadContentResult::Error;
      }
      return ReadContentResult::Success;
    }

    if (exceeds_payload_max_length(total_len, static_cast<size_t>(n),
                                   payload_max_length)) {
      return ReadContentResult::PayloadTooLarge;
    }

    if (!out(buf, static_cast<size_t>(n), chunk_offset, chunk_total)) {
      return ReadContentResult::Error;
    }

    total_len += static_cast<size_t>(n);
  }
}

inline bool is_chunked_transfer_encoding(const Headers &headers) {

  auto rng = headers.equal_range("Transfer-Encoding");
  if (rng.first == rng.second) {
    return false;
  }

  std::string last_coding;

  for (auto it = rng.first; it != rng.second; ++it) {
    const auto &value = it->second;
    last_coding.clear();
    split(value.data(), value.data() + value.size(), ',',
          [&](const char *b, const char *e) { last_coding.assign(b, e); });
  }

  return case_ignore::equal(last_coding, "chunked");
}

template <typename T> inline bool has_faulty_transfer_encoding(const T &msg) {
  return msg.has_header("Transfer-Encoding") &&
         (msg.has_header("Content-Length") || msg.version == "HTTP/1.0");
}

inline bool has_conflicting_content_length(const Headers &headers) {

  return has_header(headers, "Transfer-Encoding") &&
         get_header_value_u64(headers, "Content-Length", 0, 0) > 0;
}

inline Error response_read_error(const Stream &strm) {
  return strm.get_error() == Error::Timeout ? Error::Timeout : Error::Read;
}

inline Error wait_readable_error(const std::function<bool()> &interrupted) {
  return interrupted && interrupted() ? Error::Read : Error::Timeout;
}

template <typename T, typename U>
bool prepare_content_receiver(T &x, int &status,
                              ContentReceiverWithProgress receiver,
                              bool decompress, size_t payload_max_length,
                              bool &exceed_payload_max_length, U callback) {
  if (decompress) {
    auto encoding = get_combined_header_value(x.headers, "Content-Encoding");
    std::unique_ptr<decompressor> decompressor;

    if (!encoding.empty()) {

      decompressor = detail::create_decompressor(encoding);
      if (!decompressor && detail::is_known_content_encoding(encoding)) {
        status = StatusCode::UnsupportedMediaType_415;
        return false;
      }
    }

    if (decompressor) {
      if (decompressor->is_valid()) {
        size_t decompressed_size = 0;
        auto received = false;
        ContentReceiverWithProgress out = [&](const char *buf, size_t n,
                                              size_t off, size_t len) {
          if (n > 0) {
            received = true;
          }
          return decompressor->decompress(
              buf, n, [&](const char *buf2, size_t n2) {
                if (exceeds_payload_max_length(decompressed_size, n2,
                                               payload_max_length)) {
                  exceed_payload_max_length = true;
                  return false;
                }
                decompressed_size += n2;
                return receiver(buf2, n2, off, len);
              });
        };
        if (!callback(std::move(out))) {
          return false;
        }
        if (received && !decompressor->is_finished()) {
          status = StatusCode::BadRequest_400;
          return false;
        }
        return true;
      } else {
        status = StatusCode::InternalServerError_500;
        return false;
      }
    }
  }

  ContentReceiverWithProgress out = [&](const char *buf, size_t n, size_t off,
                                        size_t len) {
    return receiver(buf, n, off, len);
  };
  return callback(std::move(out));
}

template <typename T>
bool read_content(Stream &strm, T &x, size_t payload_max_length, int &status,
                  BodyProgress progress, ContentReceiverWithProgress receiver,
                  bool decompress) {
  bool exceed_payload_max_length = false;
  return prepare_content_receiver(
      x, status, std::move(receiver), decompress, payload_max_length,
      exceed_payload_max_length,
      [&](const ContentReceiverWithProgress &receive) {
        auto total = size_t{0};
        auto current = size_t{0};
        ContentReceiverWithProgress counted;
        if (progress) {
          counted = [&](const char *buf, size_t n, size_t off, size_t len) {
            if (!receive(buf, n, off, len)) {
              return false;
            }
            current += n;
            return progress(current, total);
          };
        }
        const auto &out = progress ? counted : receive;

        auto ret = true;

        if (is_chunked_transfer_encoding(x.headers)) {
          auto result = read_content_chunked(strm, x, payload_max_length, out);
          if (result == ReadContentResult::Success) {
            ret = true;
          } else if (result == ReadContentResult::PayloadTooLarge) {
            exceed_payload_max_length = true;
            ret = false;
          } else {
            ret = false;
          }
        } else if (!has_header(x.headers, "Content-Length")) {
          auto result =
              read_content_without_length(strm, payload_max_length, out);
          if (result == ReadContentResult::Success) {
            ret = true;
          } else if (result == ReadContentResult::PayloadTooLarge) {
            exceed_payload_max_length = true;
            ret = false;
          } else {
            ret = false;
          }
        } else {
          auto is_invalid_value = false;
          auto len = get_header_value_u64(x.headers, "Content-Length",
                                          (std::numeric_limits<size_t>::max)(),
                                          0, is_invalid_value);

          if (is_invalid_value) {
            ret = false;
          } else if (len > 0) {
            total = static_cast<size_t>(len);
            auto result =
                read_content_with_length(strm, len, out, payload_max_length);
            ret = (result == ReadContentResult::Success);
            if (result == ReadContentResult::PayloadTooLarge) {
              exceed_payload_max_length = true;
            }
          }
        }

        if (!ret) {
          status = exceed_payload_max_length ? StatusCode::PayloadTooLarge_413
                                             : StatusCode::BadRequest_400;
        }
        return ret;
      });
}

inline ssize_t write_request_line(Stream &strm, const std::string &method,
                                  const std::string &path) {

  if (!fields::is_token(method)) {
    return -1;
  }
  if (!fields::is_request_target(path)) {
    return -1;
  }

  std::string s = method;
  s += ' ';
  s += path;
  s += " HTTP/1.1\r\n";
  return strm.write(s.data(), s.size());
}

inline ssize_t write_response_line(Stream &strm, int status,
                                   const std::string &reason = std::string()) {
  std::string s = "HTTP/1.1 ";
  s += std::to_string(status);
  s += ' ';
  if (reason.empty()) {
    s += httplib::status_message(status);
  } else {
    s += reason;
  }
  s += "\r\n";
  return strm.write(s.data(), s.size());
}

inline ssize_t write_headers(Stream &strm, const Headers &headers) {
  ssize_t write_len = 0;
  for (const auto &x : headers) {
    std::string s;
    s = x.first;
    s += ": ";
    s += x.second;
    s += "\r\n";

    auto len = strm.write(s.data(), s.size());
    if (len < 0) {
      return len;
    }
    write_len += len;
  }
  auto len = strm.write("\r\n");
  if (len < 0) {
    return len;
  }
  write_len += len;
  return write_len;
}

inline bool write_data(Stream &strm, const char *d, size_t l) {
  size_t offset = 0;
  while (offset < l) {
    auto length = strm.write(d + offset, l - offset);
    if (length < 0) {
      return false;
    }
    offset += static_cast<size_t>(length);
  }
  return true;
}

inline Error content_provider_error(bool write_ok, bool canceled) {
  return write_ok || canceled ? Error::Canceled : Error::Write;
}

template <typename T>
inline bool
write_content_with_progress(Stream &strm,
                            const ContentProvider &content_provider,
                            size_t offset, size_t length, T is_shutting_down,
                            const BodyProgress &progress, Error &error) {
  size_t end_offset = offset + length;
  size_t start_offset = offset;
  auto ok = true;
  auto canceled = false;
  auto finished = false;
  DataSink data_sink;

  data_sink.write = [&](const char *d, size_t l) -> bool {
    if (ok) {

      if (l > end_offset - offset) {
        l = end_offset - offset;
        ok = false;
      }
      if (write_data(strm, d, l)) {
        offset += l;

        if (progress && l > 0 && !progress(offset - start_offset, length)) {
          ok = false;
          canceled = true;
        }
      } else {
        ok = false;
      }
    }
    return ok;
  };

  data_sink.is_writable = [&]() -> bool { return strm.is_peer_alive(); };

  data_sink.done = [&]() { finished = true; };

  while (offset < end_offset && !finished && !is_shutting_down()) {
    auto last_offset = offset;

    if (!strm.wait_writable() || !strm.is_peer_alive()) {
      error = Error::Write;
      return false;
    } else if (!content_provider(offset, end_offset - offset, data_sink) ||
               !ok) {
      error = content_provider_error(ok, canceled);
      return false;
    }

    if (!finished && offset == last_offset) {
      error = Error::Write;
      return false;
    }
  }

  if (offset < end_offset) {
    error = Error::Write;
    return false;
  }

  error = Error::Success;
  return true;
}

template <typename T>
inline bool write_content(Stream &strm, const ContentProvider &content_provider,
                          size_t offset, size_t length, T is_shutting_down,
                          Error &error) {
  return write_content_with_progress<T>(strm, content_provider, offset, length,
                                        is_shutting_down, nullptr, error);
}

template <typename T>
inline bool write_content(Stream &strm, const ContentProvider &content_provider,
                          size_t offset, size_t length,
                          const T &is_shutting_down) {
  auto error = Error::Success;
  return write_content(strm, content_provider, offset, length, is_shutting_down,
                       error);
}

template <typename T>
inline bool
write_content_without_length(Stream &strm,
                             const ContentProvider &content_provider,
                             const T &is_shutting_down) {
  size_t offset = 0;
  auto data_available = true;
  auto ok = true;
  DataSink data_sink;

  data_sink.write = [&](const char *d, size_t l) -> bool {
    if (ok) {
      offset += l;
      if (!write_data(strm, d, l)) {
        ok = false;
      }
    }
    return ok;
  };

  data_sink.is_writable = [&]() -> bool { return strm.is_peer_alive(); };

  data_sink.done = [&](void) { data_available = false; };

  while (data_available && !is_shutting_down()) {
    if (!strm.wait_writable() || !strm.is_peer_alive()) {
      return false;
    } else if (!content_provider(offset, 0, data_sink)) {
      return false;
    } else if (!ok) {
      return false;
    }
  }
  return !data_available;
}

inline bool compress_content_provider(const ContentProvider &content_provider,
                                      size_t length, compressor &cmp,
                                      std::string &out) {
  size_t offset = 0;
  auto ok = true;
  auto finished = false;
  DataSink data_sink;

  auto append = [&](const char *data, size_t data_len) {
    out.append(data, data_len);
    return true;
  };

  data_sink.write = [&](const char *d, size_t l) -> bool {
    if (!ok) {
      return false;
    }
    offset += l;
    if (l > 0 && !cmp.compress(d, l, false, append)) {
      ok = false;
    }
    return ok;
  };

  data_sink.done = [&]() { finished = true; };

  while (offset < length && !finished) {
    auto prev_offset = offset;
    if (!content_provider(offset, length - offset, data_sink) || !ok) {
      return false;
    }

    if (offset == prev_offset) {
      return false;
    }
  }

  if (offset != length) {
    return false;
  }

  return cmp.compress(nullptr, 0, true, append);
}

inline void set_file_content_provider(Response &res,
                                      const std::shared_ptr<mmap> &m,
                                      const std::string &content_type,
                                      EncodingType encoding) {

  auto buf = std::make_shared<std::vector<char>>(
      (std::min)(m->size(), size_t(256 * 1024)));
  res.set_content_provider(
      m->size(), content_type,
      [m, buf](size_t offset, size_t length, DataSink &sink) -> bool {
        auto n = m->read(offset, buf->data(), (std::min)(length, buf->size()));
        if (n == 0) {
          return false;
        }
        sink.write(buf->data(), n);
        return true;
      });

  res.is_file_content_provider_ = true;
  res.content_coding_ = encoding;
}

template <typename T, typename U>
inline bool write_content_chunked(Stream &strm,
                                  const ContentProvider &content_provider,
                                  const T &is_shutting_down, U &compressor,
                                  const BodyProgress &progress, Error &error) {
  auto offset = size_t{0};
  auto written = size_t{0};
  auto data_available = true;
  auto ok = true;
  auto canceled = false;
  DataSink data_sink;

  auto write_chunk = [&](const char *d, size_t l, bool last) {
    std::string payload;
    if (!compressor.compress(d, l, last,
                             [&](const char *data, size_t data_len) {
                               payload.append(data, data_len);
                               return true;
                             })) {
      return false;
    }
    if (payload.empty()) {
      return true;
    }

    auto chunk = from_i_to_hex(payload.size()) + "\r\n" + payload + "\r\n";
    if (!write_data(strm, chunk.data(), chunk.size())) {
      return false;
    }
    written += payload.size();
    if (progress && !progress(written, 0)) {
      canceled = true;
      return false;
    }
    return true;
  };

  data_sink.write = [&](const char *d, size_t l) -> bool {
    if (ok && l > 0) {
      offset += l;
      if (!write_chunk(d, l, false)) {
        ok = false;
      }
    }
    return ok;
  };

  data_sink.is_writable = [&]() -> bool { return strm.is_peer_alive(); };

  auto done_with_trailer = [&](const Headers *trailer) {
    if (!ok) {
      return;
    }

    data_available = false;

    if (!write_chunk(nullptr, 0, true)) {
      ok = false;
      return;
    }

    constexpr const char done_marker[] = "0\r\n";
    if (!write_data(strm, done_marker, str_len(done_marker))) {
      ok = false;
    }

    if (trailer) {
      for (const auto &kv : *trailer) {

        if (!fields::is_field_valid(kv.first, kv.second)) {
          continue;
        }
        std::string field_line = kv.first + ": " + kv.second + "\r\n";
        if (!write_data(strm, field_line.data(), field_line.size())) {
          ok = false;
        }
      }
    }

    constexpr const char crlf[] = "\r\n";
    if (!write_data(strm, crlf, str_len(crlf))) {
      ok = false;
    }
  };

  data_sink.done = [&](void) { done_with_trailer(nullptr); };

  data_sink.done_with_trailer = [&](const Headers &trailer) {
    done_with_trailer(&trailer);
  };

  while (data_available && !is_shutting_down()) {
    if (!strm.wait_writable() || !strm.is_peer_alive()) {
      error = Error::Write;
      return false;
    } else if (!content_provider(offset, 0, data_sink) || !ok) {
      error = content_provider_error(ok, canceled);
      return false;
    }
  }

  if (data_available) {
    error = Error::Write;
    return false;
  }

  error = Error::Success;
  return true;
}

template <typename T, typename U>
inline bool write_content_chunked(Stream &strm,
                                  const ContentProvider &content_provider,
                                  const T &is_shutting_down, U &compressor) {
  auto error = Error::Success;
  return write_content_chunked(strm, content_provider, is_shutting_down,
                               compressor, nullptr, error);
}

template <typename T>
inline bool redirect(T &cli, Request &req, Response &res,
                     const std::string &path, const std::string &location,
                     Error &error) {
  Request new_req = req;
  new_req.path = path;
  new_req.params.clear();
  new_req.redirect_count_ -= 1;

  if (res.status == StatusCode::SeeOther_303 &&
      (req.method != "GET" && req.method != "HEAD")) {
    new_req.method = "GET";
    new_req.body.clear();
    new_req.content_length_ = 0;
    new_req.content_provider_ = nullptr;
    new_req.is_chunked_content_provider_ = false;

    for (const char *name :
         {"Content-Length", "Content-Type", "Content-Encoding",
          "Content-Language", "Content-Location", "Content-Range", "Expect",
          "Digest", "Content-Digest", "Repr-Digest", "Last-Modified"}) {
      new_req.headers.erase(name);
    }
  }

  Response new_res;

  auto ret = cli.send(new_req, new_res, error);
  if (ret) {
    req = std::move(new_req);
    res = std::move(new_res);

    if (res.location.empty()) {
      res.location = location;
    }
  }
  return ret;
}

inline std::string params_to_query_str(const Params &params) {
  std::string query;

  for (auto it = params.begin(); it != params.end(); ++it) {
    if (it != params.begin()) {
      query += '&';
    }
    query += encode_query_component(it->first);
    query += '=';
    query += encode_query_component(it->second);
  }
  return query;
}

inline void divide_query_pair(const char *b, const char *e, std::string &key,
                              std::string &val) {
  divide(b, static_cast<std::size_t>(e - b), '=',
         [&](const char *lhs_data, std::size_t lhs_size, const char *rhs_data,
             std::size_t rhs_size) {
           key.assign(lhs_data, lhs_size);
           val.assign(rhs_data, rhs_size);
         });
}

inline void parse_query_text(const char *data, std::size_t size,
                             Params &params) {
  std::set<std::string> cache;
  split(data, data + size, '&', [&](const char *b, const char *e) {
    std::string kv(b, e);
    if (cache.find(kv) != cache.end()) {
      return;
    }
    cache.insert(std::move(kv));

    std::string key;
    std::string val;
    divide_query_pair(b, e, key, val);

    if (!key.empty()) {
      params.emplace(decode_query_component(key), decode_query_component(val));
    }
  });
}

inline void parse_query_text(const std::string &s, Params &params) {
  parse_query_text(s.data(), s.size(), params);
}

inline std::string normalize_query_string(const std::string &query) {
  std::string result;
  split(query.data(), query.data() + query.size(), '&',
        [&](const char *b, const char *e) {
          std::string key;
          std::string val;
          divide_query_pair(b, e, key, val);

          if (!key.empty()) {
            auto dec_key = decode_query_component(key);
            auto dec_val = decode_query_component(val);

            if (!result.empty()) {
              result += '&';
            }
            result += encode_query_component(dec_key);
            if (!val.empty() || std::find(b, e, '=') != e) {
              result += '=';
              result += encode_query_component(dec_val);
            }
          }
        });
  return result;
}

inline std::string query_of(const std::string &path) {
  auto fragment_pos = path.find('#');
  auto query_pos = path.find('?');
  return query_pos < fragment_pos
             ? path.substr(query_pos + 1, fragment_pos - query_pos - 1)
             : std::string();
}

inline std::string encode_request_target(const std::string &uri,
                                         bool path_encode) {

  auto target = uri.substr(0, uri.find('#'));

  auto query_pos = target.find('?');
  auto path_part = target.substr(0, query_pos);
  std::string query_part;
  if (query_pos != std::string::npos) {
    query_part = target.substr(query_pos + 1);
  }

  auto result = path_encode ? encode_path(path_part) : std::move(path_part);

  if (!query_part.empty()) {

    if (path_encode) {
      auto normalized = normalize_query_string(query_part);
      if (!normalized.empty()) {
        result += '?';
        result += normalized;
      }
    } else {
      result += '?';
      result += query_part;
    }
  }

  return result;
}

inline bool parse_multipart_boundary(const std::string &content_type,
                                     std::string &boundary) {
  std::map<std::string, std::string> params;
  extract_media_type(content_type, &params);
  auto it = params.find("boundary");
  if (it == params.end()) {
    return false;
  }
  boundary = it->second;

  return !boundary.empty() && boundary.size() <= 70;
}

inline void parse_disposition_params(const std::string &s, Params &params) {
  std::set<std::string> cache;
  split_unquoted(
      s.data(), s.data() + s.size(), ';', [&](const char *b, const char *e) {
        std::string kv(b, e);
        if (cache.find(kv) != cache.end()) {
          return;
        }
        cache.insert(kv);

        std::string key;
        std::string val;
        divide_param_pair(b, e, key, val);

        if (!key.empty()) {
          params.emplace(case_ignore::to_lower(trim_double_quotes_copy(key)),
                         unquote_param(val));
        }
      });
}

#ifdef CPPHTTPLIB_NO_EXCEPTIONS
inline bool parse_range_header(const std::string &s, Ranges &ranges) {
#else
inline bool parse_range_header(const std::string &s, Ranges &ranges) try {
#endif
  auto is_valid = [](const std::string &str) {
    return std::all_of(str.cbegin(), str.cend(), is_ascii_digit);
  };

  if (s.size() > 7 && case_ignore::equal(s.substr(0, 6), "bytes=")) {
    const auto pos = static_cast<size_t>(6);
    const auto len = static_cast<size_t>(s.size() - 6);
    auto all_valid_ranges = true;
    split(&s[pos], &s[pos + len], ',', [&](const char *b, const char *e) {
      if (!all_valid_ranges) {
        return;
      }

      const auto it = std::find(b, e, '-');
      if (it == e) {
        all_valid_ranges = false;
        return;
      }

      const auto lhs = std::string(b, it);
      const auto rhs = std::string(it + 1, e);
      if (!is_valid(lhs) || !is_valid(rhs)) {
        all_valid_ranges = false;
        return;
      }

      ssize_t first = -1;
      if (!lhs.empty()) {

        auto res =
            detail::from_chars(lhs.data(), lhs.data() + lhs.size(), first);
        if (res.ec != std::errc{}) {
          all_valid_ranges = false;
          return;
        }
      }

      ssize_t last = -1;
      if (!rhs.empty()) {

        ssize_t v;
        auto res = detail::from_chars(rhs.data(), rhs.data() + rhs.size(), v);
        if (res.ec == std::errc{}) {
          last = v;
        }
      }

      if ((first == -1 && last == -1) ||
          (first != -1 && last != -1 && first > last)) {
        all_valid_ranges = false;
        return;
      }

      ranges.emplace_back(first, last);
    });
    return all_valid_ranges && !ranges.empty();
  }
  return false;
#ifdef CPPHTTPLIB_NO_EXCEPTIONS
}
#else
} catch (...) {
  return false;
}
#endif

inline std::string remove_quoted_strings(const std::string &s) {
  std::string out;
  auto in_quotes = false;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '"') {
      in_quotes = !in_quotes;
    } else if (!in_quotes) {
      out += s[i];
    } else if (s[i] == '\\') {
      i++;
    }
  }
  return out;
}

inline bool parse_accept_header(const std::string &s,
                                std::vector<std::string> &content_types) {

  if (s.find('"') != std::string::npos) {
    return parse_accept_header(remove_quoted_strings(s), content_types);
  }

  content_types.clear();

  if (s.empty()) {
    return true;
  }

  struct AcceptEntry {
    std::string media_type;
    double quality;
    int order;
  };

  std::vector<AcceptEntry> entries;
  int order = 0;
  bool has_invalid_entry = false;

  split(s.data(), s.data() + s.size(), ',', [&](const char *b, const char *e) {
    std::string entry(b, e);
    entry = trim_copy(entry);

    AcceptEntry accept_entry;
    accept_entry.order = order++;

    if (!parse_quality(entry.data(), entry.data() + entry.size(),
                       accept_entry.media_type, accept_entry.quality)) {
      has_invalid_entry = true;
      return;
    }

    accept_entry.media_type = extract_media_type(accept_entry.media_type);

    if (accept_entry.media_type.empty()) {
      has_invalid_entry = true;
      return;
    }

    if (accept_entry.media_type != "*" &&
        accept_entry.media_type.find('/') == std::string::npos) {
      has_invalid_entry = true;
      return;
    }

    entries.push_back(std::move(accept_entry));
  });

  if (has_invalid_entry) {
    return false;
  }

  std::sort(entries.begin(), entries.end(),
            [](const AcceptEntry &a, const AcceptEntry &b) {
              if (a.quality != b.quality) {
                return a.quality > b.quality;
              }
              return a.order < b.order;
            });

  content_types.reserve(entries.size());
  for (auto &entry : entries) {
    content_types.push_back(std::move(entry.media_type));
  }

  return true;
}

inline std::string random_string(size_t length) {
  constexpr const char data[] =
      "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

  std::string result(length, '\0');
  fill_random_bytes(reinterpret_cast<unsigned char *>(&result[0]), length);
  for (auto &c : result) {
    c = data[static_cast<unsigned char>(c) % (sizeof(data) - 1)];
  }
  return result;
}

inline std::string make_multipart_data_boundary() {
  return "--cpp-httplib-multipart-data-" + detail::random_string(16);
}

inline bool is_multipart_boundary_chars_valid(const std::string &boundary) {
  auto valid = true;
  for (size_t i = 0; i < boundary.size(); i++) {
    auto c = boundary[i];
    if (!is_ascii_alnum(c) && c != '-' && c != '_') {
      valid = false;
      break;
    }
  }
  return valid;
}

inline std::string escape_multipart_field(const std::string &s,
                                          bool quoted = true) {
  std::string result;
  result.reserve(s.size());
  for (auto c : s) {
    switch (c) {
    case '"':
      if (quoted) {
        result += "%22";
      } else {
        result += c;
      }
      break;
    case '\\':

      if (quoted) {
        result += '\\';
      }
      result += c;
      break;
    case '\r':
      result += "%0D";
      break;
    case '\n':
      result += "%0A";
      break;
    default:
      result += c;
      break;
    }
  }
  return result;
}

template <typename T>
inline std::string
serialize_multipart_formdata_item_begin(const T &item,
                                        const std::string &boundary) {
  std::string body = "--" + boundary + "\r\n";
  body += "Content-Disposition: form-data; name=\"" +
          escape_multipart_field(item.name) + "\"";
  if (!item.filename.empty()) {
    body += "; filename=\"" + escape_multipart_field(item.filename) + "\"";
  }
  body += "\r\n";
  if (!item.content_type.empty()) {
    body +=
        "Content-Type: " + escape_multipart_field(item.content_type, false) +
        "\r\n";
  }
  body += "\r\n";

  return body;
}

inline std::string serialize_multipart_formdata_item_end() { return "\r\n"; }

inline std::string
serialize_multipart_formdata_finish(const std::string &boundary) {
  return "--" + boundary + "--\r\n";
}

inline std::string
serialize_multipart_formdata_get_content_type(const std::string &boundary) {
  return "multipart/form-data; boundary=" + boundary;
}

inline std::string
serialize_multipart_formdata(const UploadFormDataItems &items,
                             const std::string &boundary, bool finish = true) {
  std::string body;

  for (const auto &item : items) {
    body += serialize_multipart_formdata_item_begin(item, boundary);
    body += item.content + serialize_multipart_formdata_item_end();
  }

  if (finish) {
    body += serialize_multipart_formdata_finish(boundary);
  }

  return body;
}

inline size_t get_multipart_content_length(const UploadFormDataItems &items,
                                           const std::string &boundary) {
  size_t total = 0;
  for (const auto &item : items) {
    total += serialize_multipart_formdata_item_begin(item, boundary).size();
    total += item.content.size();
    total += serialize_multipart_formdata_item_end().size();
  }
  total += serialize_multipart_formdata_finish(boundary).size();
  return total;
}

struct MultipartSegment {
  const char *data;
  size_t size;
};

inline ContentProvider
make_multipart_content_provider(const UploadFormDataItems &items,
                                const std::string &boundary) {

  std::vector<std::string> owned;
  owned.reserve(items.size() + 1);
  for (const auto &item : items)
    owned.push_back(serialize_multipart_formdata_item_begin(item, boundary));
  owned.push_back(serialize_multipart_formdata_finish(boundary));

  std::vector<MultipartSegment> segs;
  segs.reserve(items.size() * 3 + 1);
  static const char crlf[] = "\r\n";
  for (size_t i = 0; i < items.size(); i++) {
    segs.push_back({owned[i].data(), owned[i].size()});
    segs.push_back({items[i].content.data(), items[i].content.size()});
    segs.push_back({crlf, 2});
  }
  segs.push_back({owned.back().data(), owned.back().size()});

  struct MultipartState {
    std::vector<std::string> owned;
    std::vector<MultipartSegment> segs;
    std::vector<char> buf = std::vector<char>(CPPHTTPLIB_SEND_BUFSIZ);
  };
  auto state = std::make_shared<MultipartState>();
  state->owned = std::move(owned);

  state->segs = std::move(segs);

  return [state](size_t offset, size_t length, DataSink &sink) -> bool {
    auto &buf = state->buf;
    auto buf_size = buf.size();
    size_t buf_len = 0;
    size_t remaining = length;

    size_t pos = 0;
    size_t seg_idx = 0;
    for (; seg_idx < state->segs.size(); seg_idx++) {
      const auto &seg = state->segs[seg_idx];
      if (seg.size > 0 && offset - pos < seg.size) {
        break;
      }
      pos += seg.size;
    }

    size_t seg_offset = (seg_idx < state->segs.size()) ? offset - pos : 0;

    for (; seg_idx < state->segs.size() && remaining > 0; seg_idx++) {
      const auto &seg = state->segs[seg_idx];
      size_t available = seg.size - seg_offset;
      size_t to_copy = (std::min)(available, remaining);
      const char *src = seg.data + seg_offset;
      seg_offset = 0;

      while (to_copy > 0) {
        size_t space = buf_size - buf_len;
        size_t chunk = (std::min)(to_copy, space);
        std::memcpy(buf.data() + buf_len, src, chunk);
        buf_len += chunk;
        src += chunk;
        to_copy -= chunk;
        remaining -= chunk;

        if (buf_len == buf_size) {
          if (!sink.write(buf.data(), buf_len)) {
            return false;
          }
          buf_len = 0;
        }
      }
    }

    if (buf_len > 0) {
      return sink.write(buf.data(), buf_len);
    }
    return true;
  };
}

inline void coalesce_ranges(Ranges &ranges, size_t content_length) {
  if (ranges.size() <= 1)
    return;

  std::sort(ranges.begin(), ranges.end(),
            [](const Range &a, const Range &b) { return a.first < b.first; });

  Ranges coalesced;
  coalesced.reserve(ranges.size());

  for (auto &r : ranges) {
    auto first_pos = r.first;
    auto last_pos = r.second;

    if (first_pos == -1 && last_pos == -1) {
      first_pos = 0;
      last_pos = static_cast<ssize_t>(content_length);
    }

    if (first_pos == -1) {
      first_pos = static_cast<ssize_t>(content_length) - last_pos;
      last_pos = static_cast<ssize_t>(content_length) - 1;
    }

    if (last_pos == -1 || last_pos >= static_cast<ssize_t>(content_length)) {
      last_pos = static_cast<ssize_t>(content_length) - 1;
    }

    if (!(0 <= first_pos && first_pos <= last_pos &&
          last_pos < static_cast<ssize_t>(content_length))) {
      continue;
    }

    if (!coalesced.empty()) {
      auto &prev = coalesced.back();

      if (first_pos <= prev.second + 1 &&
          !(first_pos == prev.first && last_pos == prev.second)) {

        prev.second = (std::max)(prev.second, last_pos);
        continue;
      }
    }

    coalesced.emplace_back(first_pos, last_pos);
  }

  ranges = std::move(coalesced);
}

inline bool is_partial_content(const Request &req, const Response &res) {
  return !req.ranges.empty() && res.status == StatusCode::PartialContent_206;
}

inline bool range_error(Request &req, Response &res) {
  if (is_partial_content(req, res)) {
    if (res.body.empty() && res.owned_provider_.provider &&
        res.content_length_ == 0) {
      req.ranges.clear();
      res.status = StatusCode::OK_200;
      return false;
    }

    ssize_t content_len = static_cast<ssize_t>(
        res.content_length_ ? res.content_length_ : res.body.size());

    Ranges satisfiable_ranges;
    size_t overwrapping_count = 0;

    if (CPPHTTPLIB_RANGE_MAX_COUNT > 0 &&
        req.ranges.size() > CPPHTTPLIB_RANGE_MAX_COUNT) {
      return true;
    }

    satisfiable_ranges.reserve(req.ranges.size());

    for (auto r : req.ranges) {
      auto &first_pos = r.first;
      auto &last_pos = r.second;

      if (first_pos == -1 && last_pos == -1) {
        first_pos = 0;
        last_pos = content_len;
      }

      if (first_pos == -1) {
        first_pos = (std::max)(static_cast<ssize_t>(0), content_len - last_pos);
        last_pos = content_len - 1;
      }

      if (last_pos == -1 || last_pos >= content_len) {
        last_pos = content_len - 1;
      }

      if (!(0 <= first_pos && first_pos <= last_pos &&
            last_pos <= content_len - 1)) {
        continue;
      }

      for (const auto &prev : satisfiable_ranges) {
        if (!(last_pos < prev.first || first_pos > prev.second)) {
          overwrapping_count++;
          if (overwrapping_count > 2) {
            return true;
          }
          break;
        }
      }

      satisfiable_ranges.push_back(r);
    }

    if (satisfiable_ranges.empty()) {
      return true;
    }
    req.ranges = std::move(satisfiable_ranges);

    coalesce_ranges(req.ranges, static_cast<size_t>(content_len));
  }

  return false;
}

inline std::pair<size_t, size_t>
get_range_offset_and_length(Range r, size_t content_length) {
  assert(r.first != -1 && r.second != -1);
  assert(0 <= r.first && r.first < static_cast<ssize_t>(content_length));
  assert(r.first <= r.second &&
         r.second < static_cast<ssize_t>(content_length));
  (void)(content_length);
  return std::make_pair(static_cast<size_t>(r.first),
                        static_cast<size_t>(r.second - r.first) + 1);
}

inline std::string make_content_range_header_field(
    const std::pair<size_t, size_t> &offset_and_length, size_t content_length) {
  auto st = offset_and_length.first;
  auto ed = st + offset_and_length.second - 1;

  std::string field = "bytes ";
  field += std::to_string(st);
  field += '-';
  field += std::to_string(ed);
  field += '/';
  field += std::to_string(content_length);
  return field;
}

template <typename SToken, typename CToken, typename Content>
bool process_multipart_ranges_data(const Request &req,
                                   const std::string &boundary,
                                   const std::string &content_type,
                                   size_t content_length, SToken stoken,
                                   CToken ctoken, Content content) {
  for (size_t i = 0; i < req.ranges.size(); i++) {
    ctoken("--");
    stoken(boundary);
    ctoken("\r\n");
    if (!content_type.empty()) {
      ctoken("Content-Type: ");
      stoken(content_type);
      ctoken("\r\n");
    }

    auto offset_and_length =
        get_range_offset_and_length(req.ranges[i], content_length);

    ctoken("Content-Range: ");
    stoken(make_content_range_header_field(offset_and_length, content_length));
    ctoken("\r\n");
    ctoken("\r\n");

    if (!content(offset_and_length.first, offset_and_length.second)) {
      return false;
    }
    ctoken("\r\n");
  }

  ctoken("--");
  stoken(boundary);
  ctoken("--");

  return true;
}

inline void make_multipart_ranges_data(const Request &req, Response &res,
                                       const std::string &boundary,
                                       const std::string &content_type,
                                       size_t content_length,
                                       std::string &data) {
  process_multipart_ranges_data(
      req, boundary, content_type, content_length,
      [&](const std::string &token) { data += token; },
      [&](const std::string &token) { data += token; },
      [&](size_t offset, size_t length) {
        assert(offset + length <= content_length);
        data += res.body.substr(offset, length);
        return true;
      });
}

inline size_t get_multipart_ranges_data_length(const Request &req,
                                               const std::string &boundary,
                                               const std::string &content_type,
                                               size_t content_length) {
  size_t data_length = 0;

  process_multipart_ranges_data(
      req, boundary, content_type, content_length,
      [&](const std::string &token) { data_length += token.size(); },
      [&](const std::string &token) { data_length += token.size(); },
      [&](size_t, size_t length) {
        data_length += length;
        return true;
      });

  return data_length;
}

template <typename T>
inline bool
write_multipart_ranges_data(Stream &strm, const Request &req, Response &res,
                            const std::string &boundary,
                            const std::string &content_type,
                            size_t content_length, const T &is_shutting_down) {
  return process_multipart_ranges_data(
      req, boundary, content_type, content_length,
      [&](const std::string &token) { strm.write(token); },
      [&](const std::string &token) { strm.write(token); },
      [&](size_t offset, size_t length) {
        return write_content(strm, res.owned_provider_.provider, offset, length,
                             is_shutting_down);
      });
}

inline bool has_framed_body(const Request &req) {
  return is_chunked_transfer_encoding(req.headers) ||
         req.get_header_value_u64("Content-Length") > 0;
}

inline bool expect_content(const Request &req) {
  if (req.method == "POST" || req.method == "PUT" || req.method == "PATCH" ||
      req.method == "DELETE") {
    return true;
  }
  return has_framed_body(req);
}

inline std::string unescape_quoted_pairs(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      out += s[++i];
    } else {
      out += s[i];
    }
  }
  return out;
}

inline std::string escape_quoted_pairs(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (auto c : s) {
    if (c == '\\' || c == '"') {
      out += '\\';
    }
    out += c;
  }
  return out;
}

class ContentProviderAdapter {
public:
  explicit ContentProviderAdapter(
      ContentProviderWithoutLength &&content_provider)
      : content_provider_(std::move(content_provider)) {}

  bool operator()(size_t offset, size_t, DataSink &sink) {
    return content_provider_(offset, sink);
  }

private:
  ContentProviderWithoutLength content_provider_;
};

namespace fields {

inline bool is_token_char(char c) {
  return is_ascii_alnum(c) || c == '!' || c == '#' || c == '$' || c == '%' ||
         c == '&' || c == '\'' || c == '*' || c == '+' || c == '-' ||
         c == '.' || c == '^' || c == '_' || c == '`' || c == '|' || c == '~';
}

inline bool is_token(const std::string &s) {
  if (s.empty()) {
    return false;
  }
  for (auto c : s) {
    if (!is_token_char(c)) {
      return false;
    }
  }
  return true;
}

inline bool is_field_name(const std::string &s) { return is_token(s); }

inline bool is_vchar(char c) { return c >= 33 && c <= 126; }

inline bool is_obs_text(char c) { return 128 <= static_cast<unsigned char>(c); }

inline bool is_field_vchar(char c) { return is_vchar(c) || is_obs_text(c); }

inline bool is_field_content(const std::string &s) {
  if (s.empty()) {
    return true;
  }

  if (s.size() == 1) {
    return is_field_vchar(s[0]);
  } else if (s.size() == 2) {
    return is_field_vchar(s[0]) && is_field_vchar(s[1]);
  } else {
    size_t i = 0;

    if (!is_field_vchar(s[i])) {
      return false;
    }
    i++;

    while (i < s.size() - 1) {
      auto c = s[i++];
      if (c == ' ' || c == '\t' || is_field_vchar(c)) {
      } else {
        return false;
      }
    }

    return is_field_vchar(s[i]);
  }
}

inline bool is_field_value(const std::string &s) { return is_field_content(s); }

inline bool is_field_valid(const std::string &name, const std::string &value) {
  return is_field_name(name) && is_field_value(value);
}

inline bool is_request_target(const std::string &s) {
  return std::all_of(s.begin(), s.end(), is_field_vchar);
}

inline bool is_reason_phrase(const std::string &s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
    return c == '\t' || c == ' ' || is_field_vchar(c);
  });
}

inline bool is_host(const std::string &s) {
  return std::all_of(s.begin(), s.end(), [](char c) {
    return is_ascii_alnum(c) || c == '-' || c == '.' || c == '_' || c == '~' ||
           c == '!' || c == '$' || c == '&' || c == '\'' || c == '(' ||
           c == ')' || c == '*' || c == '+' || c == ',' || c == ';' ||
           c == '=' || c == '%' || c == ':' || c == '[' || c == ']';
  });
}

} // namespace fields

inline void set_request_framing_headers(Request &req) {

  auto wants_length = req.has_header("Content-Length");
  req.headers.erase("Content-Length");
  req.headers.erase("Transfer-Encoding");

  if (!req.body.empty()) {
    req.set_header("Content-Length", std::to_string(req.body.size()));
  } else if (req.content_provider_) {
    if (req.is_chunked_content_provider_) {
      req.set_header("Transfer-Encoding", "chunked");
    } else {
      req.set_header("Content-Length", std::to_string(req.content_length_));
    }
  } else if (wants_length || req.method == "POST" || req.method == "PUT" ||
             req.method == "PATCH") {
    req.set_header("Content-Length", "0");
  }
}

inline bool is_ip_address(const std::string &host) {
  struct in_addr addr4;
  struct in6_addr addr6;
  return inet_pton(AF_INET, host.c_str(), &addr4) == 1 ||
         inet_pton(AF_INET6, host.c_str(), &addr6) == 1;
}

inline std::string canonical_ip(const std::string &addr) {
  struct in6_addr addr6;
  if (addr.find('%') != std::string::npos ||
      inet_pton(AF_INET6, addr.c_str(), &addr6) != 1) {
    return addr;
  }

  char buf[INET6_ADDRSTRLEN];
  if (IN6_IS_ADDR_V4MAPPED(&addr6)) {
    return inet_ntop(AF_INET, &addr6.s6_addr[12], buf, sizeof(buf)) ? buf
                                                                    : addr;
  }
  return inet_ntop(AF_INET6, &addr6, buf, sizeof(buf)) ? buf : addr;
}

inline bool is_trusted_proxy(const std::string &addr,
                             const std::vector<std::string> &trusted_proxies) {
  if (trusted_proxies.empty()) {
    return false;
  }
  return std::find(trusted_proxies.begin(), trusted_proxies.end(),
                   canonical_ip(addr)) != trusted_proxies.end();
}

inline void apply_addr_map(const std::map<std::string, std::string> &addr_map,
                           const std::string &host, std::string &connect_host,
                           std::string &ip) {
  connect_host = host;
  ip.clear();

  auto it = addr_map.find(host);
  if (it == addr_map.end() || it->second.empty()) {
    return;
  }

  if (is_ip_address(it->second)) {
    ip = it->second;
  } else {
    connect_host = it->second;
  }
}

} // namespace detail

#ifdef CPPHTTPLIB_SSL_ENABLED
namespace detail {

class SSLSocketStream final : public Stream {
public:
  SSLSocketStream(
      socket_t sock, tls::session_t session, time_t read_timeout_sec,
      time_t read_timeout_usec, time_t write_timeout_sec,
      time_t write_timeout_usec, time_t max_timeout_msec = 0,
      std::chrono::time_point<std::chrono::steady_clock> start_time =
          (std::chrono::steady_clock::time_point::min)());
  ~SSLSocketStream() override;

  bool is_readable() const override;
  bool wait_readable() const override;
  bool wait_writable() const override;
  bool is_peer_alive() const override;
  ssize_t read(char *ptr, size_t size) override;
  ssize_t write(const char *ptr, size_t size) override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  socket_t socket() const override;
  time_t duration() const override;
  void set_read_timeout(time_t sec, time_t usec = 0) override;
  void set_max_timeout(time_t msec) override;
  void set_read_interrupt(std::function<bool()> interrupted) override;

  void set_readable_hint() { readable_hint_ = true; }

  const tls::TlsError &tls_error() const { return tls_error_; }

private:
  bool ensure_readable();
  bool is_peer_closed() const;
  void set_tls_error(const tls::TlsError &err) const;

  socket_t sock_;
  tls::session_t session_;
  time_t read_timeout_sec_;
  time_t read_timeout_usec_;
  time_t write_timeout_sec_;
  time_t write_timeout_usec_;
  time_t max_timeout_msec_;
  std::chrono::time_point<std::chrono::steady_clock> start_time_;
  std::function<bool()> read_interrupted_;
  bool readable_hint_ = false;

  mutable tls::TlsError tls_error_;
};

inline std::string message_digest(const std::string &s, const EVP_MD *algo) {
  auto context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>(
      EVP_MD_CTX_new(), EVP_MD_CTX_free);

  unsigned int hash_length = 0;
  unsigned char hash[EVP_MAX_MD_SIZE];

  EVP_DigestInit_ex(context.get(), algo, nullptr);
  EVP_DigestUpdate(context.get(), s.c_str(), s.size());
  EVP_DigestFinal_ex(context.get(), hash, &hash_length);

  std::stringstream ss;
  for (auto i = 0u; i < hash_length; ++i) {
    ss << std::hex << std::setw(2) << std::setfill('0')
       << static_cast<unsigned int>(hash[i]);
  }

  return ss.str();
}

inline std::string MD5(const std::string &s) {
  return message_digest(s, EVP_md5());
}

inline std::string SHA_256(const std::string &s) {
  return message_digest(s, EVP_sha256());
}

inline std::string SHA_512(const std::string &s) {
  return message_digest(s, EVP_sha512());
}

template <typename T>
inline bool process_server_socket_ssl(
    const std::atomic<socket_t> &svr_sock, tls::session_t session,
    socket_t sock, size_t keep_alive_max_count, time_t keep_alive_timeout_sec,
    time_t read_timeout_sec, time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, T callback) {

  SSLSocketStream strm(sock, session, read_timeout_sec, read_timeout_usec,
                       write_timeout_sec, write_timeout_usec);
  size_t served = 0;
  return process_server_socket_core(
      strm, served, keep_alive_max_count,
      [&]() { return keep_alive(svr_sock, sock, keep_alive_timeout_sec); },
      callback);
}

template <typename T>
inline bool process_client_socket_ssl(
    tls::session_t session, socket_t sock, time_t read_timeout_sec,
    time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time, T callback) {
  SSLSocketStream strm(sock, session, read_timeout_sec, read_timeout_usec,
                       write_timeout_sec, write_timeout_usec, max_timeout_msec,
                       start_time);
  return callback(strm);
}

using DigestHash = std::string (*)(const std::string &);

inline DigestHash digest_hash(const std::string &algorithm) {
  if (case_ignore::equal(algorithm, "MD5")) {
    return detail::MD5;
  }
  if (case_ignore::equal(algorithm, "SHA-256")) {
    return detail::SHA_256;
  }
  if (case_ignore::equal(algorithm, "SHA-512")) {
    return detail::SHA_512;
  }
  return nullptr;
}

inline std::string select_digest_qop(const std::string &options) {
  std::string qop;
  split(options.data(), options.data() + options.size(), ',',
        [&](const char *b, const char *e) {
          std::string option(b, e);
          if (case_ignore::equal(option, "auth")) {
            qop = "auth";
          } else if (qop.empty() && case_ignore::equal(option, "auth-int")) {
            qop = "auth-int";
          }
        });
  return qop;
}

inline bool parse_www_authenticate(const Response &res,
                                   std::map<std::string, std::string> &auth,
                                   bool is_proxy) {
  auto auth_key = is_proxy ? "Proxy-Authenticate" : "WWW-Authenticate";
  auto combined = get_combined_header_value(res.headers, auth_key);
  if (combined.empty()) {
    return false;
  }

  auto answerable = [](const std::map<std::string, std::string> &c) {
    if (c.find("realm") == c.end() || c.find("nonce") == c.end()) {
      return false;
    }
    auto algo_it = c.find("algorithm");
    if (algo_it != c.end() && !digest_hash(algo_it->second)) {
      return false;
    }
    auto qop_it = c.find("qop");
    return qop_it == c.end() || !select_digest_qop(qop_it->second).empty();
  };

  auto found = false;
  auto in_digest_challenge = false;
  std::map<std::string, std::string> challenge;
  auto take_challenge_if_answerable = [&] {
    if (!found && in_digest_challenge && answerable(challenge)) {
      auth = std::move(challenge);
      found = true;
    }
    challenge.clear();
  };

  split_unquoted(
      combined.data(), combined.data() + combined.size(), ',',
      [&](const char *b, const char *e) {
        std::string segment(b, e);
        auto eq_pos = segment.find('=');

        auto key_part = trim_copy(
            eq_pos == std::string::npos ? segment : segment.substr(0, eq_pos));
        auto space_pos = key_part.find_first_of(" \t");
        if (space_pos != std::string::npos || eq_pos == std::string::npos) {

          take_challenge_if_answerable();
          auto scheme_end =
              space_pos == std::string::npos ? key_part.size() : space_pos;
          in_digest_challenge =
              case_ignore::equal(key_part.substr(0, scheme_end), "Digest");
          if (space_pos == std::string::npos) {

            return;
          }
          key_part = trim_copy(key_part.substr(space_pos + 1));
        }

        if (!in_digest_challenge) {
          return;
        }

        auto val = trim_copy(segment.substr(eq_pos + 1));
        auto unquoted = trim_double_quotes_copy(val);
        if (unquoted.size() != val.size()) {
          unquoted = unescape_quoted_pairs(unquoted);
        }

        challenge[case_ignore::to_lower(key_part)] = std::move(unquoted);
      });
  take_challenge_if_answerable();

  return found;
}

inline std::pair<std::string, std::string> make_digest_authentication_header(
    const Request &req, const std::string &uri,
    const std::map<std::string, std::string> &auth, size_t cnonce_count,
    const std::string &cnonce, const std::string &username,
    const std::string &password, bool is_proxy = false) {
  std::string nc;
  {
    std::stringstream ss;
    ss << std::setfill('0') << std::setw(8) << std::hex << cnonce_count;
    nc = ss.str();
  }

  auto qop_it = auth.find("qop");
  auto qop =
      qop_it == auth.end() ? std::string() : select_digest_qop(qop_it->second);
  assert(qop_it == auth.end() || !qop.empty());

  auto algo_it = auth.find("algorithm");
  auto algo = algo_it == auth.end() ? std::string("MD5") : algo_it->second;
  auto H = digest_hash(algo);
  assert(H);

  std::string response;
  {
    auto A1 = username + ":" + auth.at("realm") + ":" + password;

    auto A2 = req.method + ":" + uri;
    if (qop == "auth-int") {
      A2 += ":" + H(req.body);
    }

    if (qop.empty()) {
      response = H(H(A1) + ":" + auth.at("nonce") + ":" + H(A2));
    } else {
      response = H(H(A1) + ":" + auth.at("nonce") + ":" + nc + ":" + cnonce +
                   ":" + qop + ":" + H(A2));
    }
  }

  auto opaque = (auth.find("opaque") != auth.end()) ? auth.at("opaque") : "";

  auto field =
      "Digest username=\"" + detail::escape_quoted_pairs(username) +
      "\", realm=\"" + detail::escape_quoted_pairs(auth.at("realm")) +
      "\", nonce=\"" + detail::escape_quoted_pairs(auth.at("nonce")) +
      "\", uri=\"" + detail::escape_quoted_pairs(uri) +
      "\", algorithm=" + algo +
      (qop.empty() ? ", response=\""
                   : ", qop=" + qop + ", nc=" + nc + ", cnonce=\"" + cnonce +
                         "\", response=\"") +
      response + "\"" +
      (opaque.empty()
           ? ""
           : ", opaque=\"" + detail::escape_quoted_pairs(opaque) + "\"");

  auto key = is_proxy ? "Proxy-Authorization" : "Authorization";
  return std::make_pair(key, field);
}

inline bool match_hostname(const std::string &pattern,
                           const std::string &hostname) {

  auto host = hostname;
  if (host.size() > 1 && host.back() == '.') {
    host.pop_back();
  }

  if (detail::case_ignore::equal(host, pattern)) {
    return true;
  }

  auto labels = [](const std::string &s) {
    std::vector<std::string> v;
    size_t b = 0;
    while (true) {
      auto e = s.find('.', b);
      v.push_back(s.substr(b, e - b));
      if (e == std::string::npos) {
        return v;
      }
      b = e + 1;
    }
  };
  auto pattern_components = labels(pattern);
  auto host_components = labels(host);
  auto has_empty_label = [](const std::vector<std::string> &v) {
    return std::any_of(v.begin(), v.end(),
                       [](const std::string &l) { return l.empty(); });
  };
  if (has_empty_label(pattern_components) || has_empty_label(host_components)) {
    return false;
  }

  if (host_components.size() != pattern_components.size()) {
    return false;
  }

  const auto &leftmost = pattern_components.front();
  if (leftmost.find('*') != std::string::npos &&
      (pattern_components.size() < 3 ||
       case_ignore::equal(leftmost.substr(0, 4), "xn--"))) {
    return false;
  }

  auto itr = pattern_components.begin();
  for (const auto &h : host_components) {
    auto &p = *itr;
    auto is_leftmost = itr == pattern_components.begin();
    if (!detail::case_ignore::equal(p, h) && !(is_leftmost && p == "*")) {
      bool partial_match = false;
      if (is_leftmost && !p.empty() && p[p.size() - 1] == '*') {
        const auto prefix_length = p.size() - 1;
        if (prefix_length == 0) {
          partial_match = true;
        } else if (h.size() >= prefix_length) {
          partial_match =
              std::equal(p.begin(),
                         p.begin() + static_cast<std::string::difference_type>(
                                         prefix_length),
                         h.begin(), [](const char ca, const char cb) {
                           return detail::case_ignore::to_lower(ca) ==
                                  detail::case_ignore::to_lower(cb);
                         });
        }
      }
      if (!partial_match) {
        return false;
      }
    }
    ++itr;
  }

  return true;
}

inline bool load_client_ca_config(tls::ctx_t ctx,
                                  const std::string &ca_cert_file_path,
                                  const std::string &ca_cert_dir_path,
                                  bool has_custom_store, SystemCAMode mode,
                                  uint64_t &backend_error) {
  auto ret = true;

  if (!ca_cert_file_path.empty()) {
    if (!tls::load_ca_file(ctx, ca_cert_file_path.c_str())) {
      backend_error = tls::get_error();
      ret = false;
    }
  } else if (!ca_cert_dir_path.empty()) {
    if (!tls::load_ca_dir(ctx, ca_cert_dir_path.c_str())) {
      backend_error = tls::get_error();
      ret = false;
    }
  }

  auto has_custom_ca = !ca_cert_file_path.empty() ||
                       !ca_cert_dir_path.empty() || has_custom_store;
  if (mode == SystemCAMode::Enabled ||
      (mode == SystemCAMode::Auto && !has_custom_ca)) {
    if (!tls::load_system_certs(ctx)) {
      backend_error = tls::get_error();
    }
  }

  return ret;
}

inline std::string ca_certs_to_pem(tls::ctx_t ctx) {
  std::string pem;
  std::vector<tls::cert_t> certs;
  tls::get_ca_certs(ctx, certs);
  for (auto cert : certs) {
    std::vector<unsigned char> der;
    if (tls::get_cert_der(cert, der)) {
      auto b64 = base64_encode(std::string(der.begin(), der.end()));
      pem += "-----BEGIN CERTIFICATE-----\n";
      for (size_t i = 0; i < b64.size(); i += 64) {
        pem += b64.substr(i, 64);
        pem += '\n';
      }
      pem += "-----END CERTIFICATE-----\n";
    }
    tls::free_cert(cert);
  }
  return pem;
}

inline const char *pem_c_str(const char *pem, size_t len, std::string &buf) {
  if (!pem || len == 0) {
    return pem;
  }
  buf.assign(pem, len);
  return buf.c_str();
}

struct ClientTlsSessionOptions {

  bool server_hostname_verification = true;
  std::function<SSLVerifierResponse(tls::session_t)> session_verifier;

  std::function<bool()> interrupted;

  std::mutex *ctx_mutex = nullptr;
};

struct ClientTlsSessionError {
  Error error = Error::Success;
  int ssl_error = 0;
  uint64_t backend_error = 0;
};

inline bool setup_client_tls_session(
    const std::string &host, tls::ctx_t ctx, tls::session_t &session,
    socket_t sock, bool server_certificate_verification, time_t timeout_sec,
    time_t timeout_usec, ClientTlsSessionError *out_error = nullptr,
    const ClientTlsSessionOptions &options = ClientTlsSessionOptions()) {
  using namespace tls;

  auto fail = [&](Error error, int ssl_error, uint64_t backend_error) {
    if (out_error) {
      out_error->error = error;
      out_error->ssl_error = ssl_error;
      out_error->backend_error = backend_error;
    }
    return false;
  };

  auto fail_tls = [&](ErrorCode code, uint64_t backend_error) {
    auto error = Error::SSLConnection;
    if (code == ErrorCode::CertVerifyFailed) {
      error = Error::SSLServerVerification;
    } else if (code == ErrorCode::HostnameMismatch) {
      error = Error::SSLServerHostnameVerification;
    }
    return fail(error, static_cast<int>(code), backend_error);
  };

  if (!ctx) {
    session = nullptr;
    return fail(Error::SSLConnection, 0, 0);
  }

  auto windows_verifies_chain = false;

  auto verify_in_handshake =
      server_certificate_verification && !windows_verifies_chain;

  verify_in_handshake = verify_in_handshake && !options.session_verifier;

  {
    std::unique_lock<std::mutex> guard;
    if (options.ctx_mutex) {
      guard = std::unique_lock<std::mutex>(*options.ctx_mutex);
    }

    set_verify_client(ctx, verify_in_handshake);
    session = create_session(ctx, sock);
  }
  if (!session) {
    return fail(Error::SSLConnection, 0, get_error());
  }

  if (!is_ip_address(host)) {
    if (!set_sni(session, host.c_str(),
                 verify_in_handshake && options.server_hostname_verification)) {
      return fail(Error::SSLConnection, 0, get_error());
    }
  }

  TlsError tls_err;
  if (!connect_nonblocking(session, sock, timeout_sec, timeout_usec, &tls_err,
                           options.interrupted)) {
    return fail_tls(tls_err.code, tls_err.backend_code);
  }

  auto verification_status = SSLVerifierResponse::NoDecisionMade;
  if (options.session_verifier) {
    verification_status = options.session_verifier(session);
  }

  if (verification_status == SSLVerifierResponse::CertificateRejected) {
    return fail(Error::SSLServerVerification, 0, get_error());
  }

  if (verification_status == SSLVerifierResponse::NoDecisionMade &&
      server_certificate_verification) {
    if (!windows_verifies_chain) {
      auto verify_result = get_verify_result(session);
      if (verify_result != 0) {
        return fail_tls(ErrorCode::CertVerifyFailed,
                        static_cast<uint64_t>(verify_result));
      }
    }

    auto server_cert = get_peer_cert(session);
    if (!server_cert) {
      return fail_tls(ErrorCode::CertVerifyFailed, get_error());
    }
    auto cert_guard = detail::scope_exit([&] { free_cert(server_cert); });

    if (options.server_hostname_verification) {
      if (!verify_hostname(server_cert, host.c_str())) {
        return fail_tls(ErrorCode::HostnameMismatch, hostname_mismatch_code());
      }
    }
  }

  return true;
}

} // namespace detail
#endif

inline void default_socket_options(socket_t sock) {
  set_socket_opt(sock, SOL_SOCKET,
#ifdef SO_REUSEPORT
                 SO_REUSEPORT,
#else
                 SO_REUSEADDR,
#endif
                 1);
}

inline bool set_socket_opt(socket_t sock, int level, int optname, int optval) {
  return detail::set_socket_opt_impl(sock, level, optname, &optval,
                                     sizeof(optval));
}

inline std::string get_bearer_token_auth(const Request &req) {

  constexpr const char bearer_prefix[] = "Bearer ";
  constexpr auto bearer_prefix_len = detail::str_len(bearer_prefix);
  auto value = req.get_header_value("Authorization");
  if (value.size() >= bearer_prefix_len &&
      detail::case_ignore::equal(value.substr(0, bearer_prefix_len),
                                 bearer_prefix)) {
    auto pos = value.find_first_not_of(' ', bearer_prefix_len);
    if (pos != std::string::npos) {
      return value.substr(pos);
    }
  }
  return "";
}

inline const char *status_message(int status) {
  switch (status) {
  case StatusCode::Continue_100:
    return "Continue";
  case StatusCode::SwitchingProtocol_101:
    return "Switching Protocols";
  case StatusCode::Processing_102:
    return "Processing";
  case StatusCode::EarlyHints_103:
    return "Early Hints";
  case StatusCode::OK_200:
    return "OK";
  case StatusCode::Created_201:
    return "Created";
  case StatusCode::Accepted_202:
    return "Accepted";
  case StatusCode::NonAuthoritativeInformation_203:
    return "Non-Authoritative Information";
  case StatusCode::NoContent_204:
    return "No Content";
  case StatusCode::ResetContent_205:
    return "Reset Content";
  case StatusCode::PartialContent_206:
    return "Partial Content";
  case StatusCode::MultiStatus_207:
    return "Multi-Status";
  case StatusCode::AlreadyReported_208:
    return "Already Reported";
  case StatusCode::IMUsed_226:
    return "IM Used";
  case StatusCode::MultipleChoices_300:
    return "Multiple Choices";
  case StatusCode::MovedPermanently_301:
    return "Moved Permanently";
  case StatusCode::Found_302:
    return "Found";
  case StatusCode::SeeOther_303:
    return "See Other";
  case StatusCode::NotModified_304:
    return "Not Modified";
  case StatusCode::UseProxy_305:
    return "Use Proxy";
  case StatusCode::unused_306:
    return "unused";
  case StatusCode::TemporaryRedirect_307:
    return "Temporary Redirect";
  case StatusCode::PermanentRedirect_308:
    return "Permanent Redirect";
  case StatusCode::BadRequest_400:
    return "Bad Request";
  case StatusCode::Unauthorized_401:
    return "Unauthorized";
  case StatusCode::PaymentRequired_402:
    return "Payment Required";
  case StatusCode::Forbidden_403:
    return "Forbidden";
  case StatusCode::NotFound_404:
    return "Not Found";
  case StatusCode::MethodNotAllowed_405:
    return "Method Not Allowed";
  case StatusCode::NotAcceptable_406:
    return "Not Acceptable";
  case StatusCode::ProxyAuthenticationRequired_407:
    return "Proxy Authentication Required";
  case StatusCode::RequestTimeout_408:
    return "Request Timeout";
  case StatusCode::Conflict_409:
    return "Conflict";
  case StatusCode::Gone_410:
    return "Gone";
  case StatusCode::LengthRequired_411:
    return "Length Required";
  case StatusCode::PreconditionFailed_412:
    return "Precondition Failed";
  case StatusCode::PayloadTooLarge_413:
    return "Content Too Large";
  case StatusCode::UriTooLong_414:
    return "URI Too Long";
  case StatusCode::UnsupportedMediaType_415:
    return "Unsupported Media Type";
  case StatusCode::RangeNotSatisfiable_416:
    return "Range Not Satisfiable";
  case StatusCode::ExpectationFailed_417:
    return "Expectation Failed";
  case StatusCode::ImATeapot_418:
    return "I'm a teapot";
  case StatusCode::MisdirectedRequest_421:
    return "Misdirected Request";
  case StatusCode::UnprocessableContent_422:
    return "Unprocessable Content";
  case StatusCode::Locked_423:
    return "Locked";
  case StatusCode::FailedDependency_424:
    return "Failed Dependency";
  case StatusCode::TooEarly_425:
    return "Too Early";
  case StatusCode::UpgradeRequired_426:
    return "Upgrade Required";
  case StatusCode::PreconditionRequired_428:
    return "Precondition Required";
  case StatusCode::TooManyRequests_429:
    return "Too Many Requests";
  case StatusCode::RequestHeaderFieldsTooLarge_431:
    return "Request Header Fields Too Large";
  case StatusCode::UnavailableForLegalReasons_451:
    return "Unavailable For Legal Reasons";
  case StatusCode::NotImplemented_501:
    return "Not Implemented";
  case StatusCode::BadGateway_502:
    return "Bad Gateway";
  case StatusCode::ServiceUnavailable_503:
    return "Service Unavailable";
  case StatusCode::GatewayTimeout_504:
    return "Gateway Timeout";
  case StatusCode::HttpVersionNotSupported_505:
    return "HTTP Version Not Supported";
  case StatusCode::VariantAlsoNegotiates_506:
    return "Variant Also Negotiates";
  case StatusCode::InsufficientStorage_507:
    return "Insufficient Storage";
  case StatusCode::LoopDetected_508:
    return "Loop Detected";
  case StatusCode::NotExtended_510:
    return "Not Extended";
  case StatusCode::NetworkAuthenticationRequired_511:
    return "Network Authentication Required";

  case StatusCode::InternalServerError_500:
    return "Internal Server Error";
  default:
    return "";
  }
}

inline std::string to_string(const Error error) {
  switch (error) {
  case Error::Success:
    return "Success (no error)";
  case Error::Unknown:
    return "Unknown";
  case Error::Connection:
    return "Could not establish connection";
  case Error::BindIPAddress:
    return "Failed to bind IP address";
  case Error::Read:
    return "Failed to read connection";
  case Error::Write:
    return "Failed to write connection";
  case Error::ExceedRedirectCount:
    return "Maximum redirect count exceeded";
  case Error::Canceled:
    return "Connection handling canceled";
  case Error::SSLConnection:
    return "SSL connection failed";
  case Error::SSLLoadingCerts:
    return "SSL certificate loading failed";
  case Error::SSLServerVerification:
    return "SSL server verification failed";
  case Error::SSLServerHostnameVerification:
    return "SSL server hostname verification failed";
  case Error::UnsupportedMultipartBoundaryChars:
    return "Unsupported HTTP multipart boundary characters";
  case Error::Compression:
    return "Compression failed";
  case Error::ConnectionTimeout:
    return "Connection timed out";
  case Error::ProxyConnection:
    return "Proxy connection failed";
  case Error::ConnectionClosed:
    return "Connection closed by server";
  case Error::Timeout:
    return "Read timeout";
  case Error::ResourceExhaustion:
    return "Resource exhaustion";
  case Error::TooManyFormDataFiles:
    return "Too many form data files";
  case Error::ExceedMaxPayloadSize:
    return "Exceeded maximum payload size";
  case Error::ExceedUriMaxLength:
    return "Exceeded maximum URI length";
  case Error::ExceedMaxSocketDescriptorCount:
    return "Exceeded maximum socket descriptor count";
  case Error::InvalidRequestLine:
    return "Invalid request line";
  case Error::InvalidHTTPMethod:
    return "Invalid HTTP method";
  case Error::InvalidHTTPVersion:
    return "Invalid HTTP version";
  case Error::InvalidHeaders:
    return "Invalid headers";
  case Error::MultipartParsing:
    return "Multipart parsing failed";
  case Error::OpenFile:
    return "Failed to open file";
  case Error::Listen:
    return "Failed to listen on socket";
  case Error::GetSockName:
    return "Failed to get socket name";
  case Error::UnsupportedAddressFamily:
    return "Unsupported address family";
  case Error::HTTPParsing:
    return "HTTP parsing failed";
  case Error::InvalidRangeHeader:
    return "Invalid Range header";
  case Error::UnsupportedContentEncoding:
    return "Unsupported Content-Encoding";
  case Error::WebSocketHandshake:
    return "WebSocket handshake failed";
  case Error::UserCallbackException:
    return "User callback threw an exception";
  default:
    break;
  }

  return "Invalid";
}

inline std::ostream &operator<<(std::ostream &os, const Error &obj) {
  os << to_string(obj);
  os << " (" << static_cast<std::underlying_type<Error>::type>(obj) << ')';
  return os;
}

inline std::string hosted_at(const std::string &hostname) {
  std::vector<std::string> addrs;
  hosted_at(hostname, addrs);
  if (addrs.empty()) {
    return std::string();
  }
  return addrs[0];
}

inline void hosted_at(const std::string &hostname,
                      std::vector<std::string> &addrs) {
  struct addrinfo hints;
  struct addrinfo *result;

  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = 0;

  if (detail::getaddrinfo_with_timeout(hostname.c_str(), nullptr, &hints,
                                       &result, 0)) {
#if defined __linux__ && !defined __ANDROID__
    res_init();
#endif
    return;
  }
  auto se =
      detail::scope_exit([&] { detail::freeaddrinfo_with_timeout(result); });

  for (auto rp = result; rp; rp = rp->ai_next) {
    const auto &addr =
        *reinterpret_cast<struct sockaddr_storage *>(rp->ai_addr);
    std::string ip;
    auto dummy = -1;
    if (detail::get_ip_and_port(addr, sizeof(struct sockaddr_storage), ip,
                                dummy)) {
      addrs.emplace_back(std::move(ip));
    }
  }
}

inline std::string encode_uri_component(const std::string &value) {
  std::ostringstream escaped;
  escaped.fill('0');
  escaped << std::hex;

  for (auto c : value) {
    if (detail::is_ascii_alnum(c) || c == '-' || c == '_' || c == '.' ||
        c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')') {
      escaped << c;
    } else {
      escaped << std::uppercase;
      escaped << '%' << std::setw(2)
              << static_cast<int>(static_cast<unsigned char>(c));
      escaped << std::nouppercase;
    }
  }

  return escaped.str();
}

inline std::string encode_uri(const std::string &value) {
  std::ostringstream escaped;
  escaped.fill('0');
  escaped << std::hex;

  for (auto c : value) {
    if (detail::is_ascii_alnum(c) || c == '-' || c == '_' || c == '.' ||
        c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')' ||
        c == ';' || c == '/' || c == '?' || c == ':' || c == '@' || c == '&' ||
        c == '=' || c == '+' || c == '$' || c == ',' || c == '#') {
      escaped << c;
    } else {
      escaped << std::uppercase;
      escaped << '%' << std::setw(2)
              << static_cast<int>(static_cast<unsigned char>(c));
      escaped << std::nouppercase;
    }
  }

  return escaped.str();
}

inline std::string decode_uri_component(const std::string &value) {
  std::string result;

  for (size_t i = 0; i < value.size(); i++) {
    if (value[i] == '%' && i + 2 < value.size()) {
      auto val = 0;
      if (detail::from_hex_to_i(value, i + 1, 2, val)) {
        result += static_cast<char>(val);
        i += 2;
      } else {
        result += value[i];
      }
    } else {
      result += value[i];
    }
  }

  return result;
}

inline std::string decode_uri(const std::string &value) {
  std::string result;

  for (size_t i = 0; i < value.size(); i++) {
    if (value[i] == '%' && i + 2 < value.size()) {
      auto val = 0;
      if (detail::from_hex_to_i(value, i + 1, 2, val)) {
        auto c = static_cast<char>(val);

        if (c == ';' || c == '/' || c == '?' || c == ':' || c == '@' ||
            c == '&' || c == '=' || c == '+' || c == '$' || c == ',' ||
            c == '#') {
          result += value[i];
          result += value[i + 1];
          result += value[i + 2];
        } else {
          result += c;
        }
        i += 2;
      } else {
        result += value[i];
      }
    } else {
      result += value[i];
    }
  }

  return result;
}

inline std::string encode_path_component(const std::string &component) {
  std::string result;
  result.reserve(component.size() * 3);

  for (size_t i = 0; i < component.size(); i++) {
    auto c = static_cast<unsigned char>(component[i]);

    if (detail::is_ascii_alnum(static_cast<char>(c)) || c == '-' || c == '.' ||
        c == '_' || c == '~') {
      result += static_cast<char>(c);
    }

    else if (c == '!' || c == '$' || c == '&' || c == '\'' || c == '(' ||
             c == ')' || c == '*' || c == '+' || c == ',' || c == ';' ||
             c == '=') {
      result += static_cast<char>(c);
    }

    else if (c == ':') {
      result += static_cast<char>(c);
    }

    else if (c == '@') {
      result += static_cast<char>(c);
    } else {
      result += '%';
      char hex[3];
      snprintf(hex, sizeof(hex), "%02X", c);
      result.append(hex, 2);
    }
  }
  return result;
}

inline std::string decode_path_component(const std::string &component) {
  std::string result;
  result.reserve(component.size());

  for (size_t i = 0; i < component.size(); i++) {
    if (component[i] == '%' && i + 1 < component.size()) {
      if (component[i + 1] == 'u') {

        auto val = 0;

        char buff[4];
        size_t len = 0;
        if (detail::from_hex_to_i(component, i + 2, 4, val) &&
            (len = detail::to_utf8(val, buff)) > 0) {
          result.append(buff, len);
          i += 5;
        } else {

          result += component[i];
        }
      } else {

        auto val = 0;
        if (detail::from_hex_to_i(component, i + 1, 2, val)) {

          result += static_cast<char>(val);
          i += 2;
        } else {
          result += component[i];
        }
      }
    } else {
      result += component[i];
    }
  }
  return result;
}

inline std::string encode_query_component(const std::string &component,
                                          bool space_as_plus) {
  std::string result;
  result.reserve(component.size() * 3);

  for (size_t i = 0; i < component.size(); i++) {
    auto c = static_cast<unsigned char>(component[i]);

    if (detail::is_ascii_alnum(static_cast<char>(c)) || c == '-' || c == '.' ||
        c == '_' || c == '~') {
      result += static_cast<char>(c);
    }

    else if (c == ' ') {
      if (space_as_plus) {
        result += '+';
      } else {
        result += "%20";
      }
    }

    else if (c == '+') {
      if (space_as_plus) {
        result += "%2B";
      } else {
        result += static_cast<char>(c);
      }
    }

    else if (c == '!' || c == '$' || c == '\'' || c == '(' || c == ')' ||
             c == '*' || c == ',' || c == ';') {
      result += static_cast<char>(c);
    }

    else if (c == ':' || c == '@') {
      result += static_cast<char>(c);
    }

    else if (c == '/') {
      result += static_cast<char>(c);
    }

    else if (c == '?') {
      result += static_cast<char>(c);
    } else {
      result += '%';
      char hex[3];
      snprintf(hex, sizeof(hex), "%02X", c);
      result.append(hex, 2);
    }
  }
  return result;
}

inline std::string decode_query_component(const std::string &component,
                                          bool plus_as_space) {
  std::string result;
  result.reserve(component.size());

  for (size_t i = 0; i < component.size(); i++) {
    if (component[i] == '%' && i + 2 < component.size()) {
      auto val = 0;
      if (detail::from_hex_to_i(component, i + 1, 2, val)) {
        result += static_cast<char>(val);
        i += 2;
      } else {
        result += component[i];
      }
    } else if (component[i] == '+' && plus_as_space) {
      result += ' ';
    } else {
      result += component[i];
    }
  }
  return result;
}

inline std::string sanitize_filename(const std::string &filename) {

  auto pos = filename.find_last_of("/\\");
  auto result =
      (pos != std::string::npos) ? filename.substr(pos + 1) : filename;

  result.erase(std::remove(result.begin(), result.end(), '\0'), result.end());

  {
    auto start = result.find_first_not_of(" \t");
    auto end = result.find_last_not_of(" \t");
    result = (start == std::string::npos)
                 ? ""
                 : result.substr(start, end - start + 1);
  }

  if (result == "." || result == "..") {
    return "";
  }

  return result;
}

inline std::string append_query_params(const std::string &path,
                                       const Params &params) {

  auto fragment_pos = path.find('#');
  auto path_with_query = path.substr(0, fragment_pos);
  path_with_query += path_with_query.find('?') == std::string::npos ? '?' : '&';
  path_with_query += detail::params_to_query_str(params);
  if (fragment_pos != std::string::npos) {
    path_with_query.append(path, fragment_pos, std::string::npos);
  }
  return path_with_query;
}

inline std::pair<std::string, std::string>
make_range_header(const Ranges &ranges) {
  std::string field = "bytes=";
  auto i = 0;
  for (const auto &r : ranges) {
    if (i != 0) {
      field += ", ";
    }
    if (r.first != -1) {
      field += std::to_string(r.first);
    }
    field += '-';
    if (r.second != -1) {
      field += std::to_string(r.second);
    }
    i++;
  }
  return std::make_pair("Range", std::move(field));
}

inline std::pair<std::string, std::string>
make_basic_authentication_header(const std::string &username,
                                 const std::string &password, bool is_proxy) {
  auto field = "Basic " + detail::base64_encode(username + ":" + password);
  auto key = is_proxy ? "Proxy-Authorization" : "Authorization";
  return std::make_pair(key, std::move(field));
}

inline std::pair<std::string, std::string>
make_bearer_token_authentication_header(const std::string &token,
                                        bool is_proxy = false) {
  auto field = "Bearer " + token;
  auto key = is_proxy ? "Proxy-Authorization" : "Authorization";
  return std::make_pair(key, std::move(field));
}

namespace detail {

inline void add_authorization_header(Request &req, const std::string &username,
                                     const std::string &password,
                                     const std::string &token, bool is_proxy) {
  if (req.has_header(is_proxy ? "Proxy-Authorization" : "Authorization")) {
    return;
  }
  if (!username.empty() || !password.empty()) {
    req.headers.insert(
        make_basic_authentication_header(username, password, is_proxy));
  } else if (!token.empty()) {
    req.headers.insert(
        make_bearer_token_authentication_header(token, is_proxy));
  }
}

} // namespace detail

inline size_t Request::get_header_value_u64(const std::string &key, size_t def,
                                            size_t id) const {
  return detail::get_header_value_u64(headers, key, def, id);
}

inline bool Request::has_header(const std::string &key) const {
  return detail::has_header(headers, key);
}

inline std::string Request::get_header_value(const std::string &key,
                                             const char *def, size_t id) const {
  return detail::get_header_value(headers, key, def, id);
}

inline size_t Request::get_header_value_count(const std::string &key) const {
  return detail::get_header_value_count(headers, key);
}

inline void Request::set_header(const std::string &key,
                                const std::string &val) {
  detail::set_header(headers, key, val);
}

inline bool Request::has_trailer(const std::string &key) const {
  return trailers.find(key) != trailers.end();
}

inline std::string Request::get_trailer_value(const std::string &key,
                                              size_t id) const {
  return detail::get_multimap_value(trailers, key, id);
}

inline size_t Request::get_trailer_value_count(const std::string &key) const {
  return trailers.count(key);
}

inline bool Request::has_param(const std::string &key) const {
  return params.find(key) != params.end();
}

inline std::string Request::get_param_value(const std::string &key,
                                            size_t id) const {
  return detail::get_multimap_value(params, key, id);
}

inline std::vector<std::string>
Request::get_param_values(const std::string &key) const {
  auto rng = params.equal_range(key);
  std::vector<std::string> values;
  values.reserve(static_cast<size_t>(std::distance(rng.first, rng.second)));
  for (auto it = rng.first; it != rng.second; ++it) {
    values.push_back(it->second);
  }
  return values;
}

inline size_t Request::get_param_value_count(const std::string &key) const {
  return params.count(key);
}

inline bool Request::is_multipart_form_data() const {
  const auto &content_type = get_header_value("Content-Type");
  return detail::case_ignore::equal(detail::extract_media_type(content_type),
                                    "multipart/form-data");
}

inline std::string MultipartFormData::get_field(const std::string &key,
                                                size_t id) const {
  auto rng = fields.equal_range(key);
  auto it = detail::bounded_next(rng.first, id, rng.second);
  if (it != rng.second) {
    return it->second.content;
  }
  return std::string();
}

inline std::vector<std::string>
MultipartFormData::get_fields(const std::string &key) const {
  std::vector<std::string> values;
  auto rng = fields.equal_range(key);
  for (auto it = rng.first; it != rng.second; it++) {
    values.push_back(it->second.content);
  }
  return values;
}

inline bool MultipartFormData::has_field(const std::string &key) const {
  return fields.find(key) != fields.end();
}

inline size_t MultipartFormData::get_field_count(const std::string &key) const {
  return fields.count(key);
}

inline FormData MultipartFormData::get_file(const std::string &key,
                                            size_t id) const {
  return detail::get_multimap_value(files, key, id);
}

inline std::vector<FormData>
MultipartFormData::get_files(const std::string &key) const {
  std::vector<FormData> values;
  auto rng = files.equal_range(key);
  for (auto it = rng.first; it != rng.second; it++) {
    values.push_back(it->second);
  }
  return values;
}

inline bool MultipartFormData::has_file(const std::string &key) const {
  return files.find(key) != files.end();
}

inline size_t MultipartFormData::get_file_count(const std::string &key) const {
  return files.count(key);
}

inline bool is_valid_multipart_boundary(const std::string &boundary) {
  return detail::is_multipart_boundary_chars_valid(boundary);
}

namespace detail {

inline void clear_content_provider(Response &res) {
  auto old = std::move(res.owned_provider_);

  res.content_length_ = 0;
  res.is_chunked_content_provider_ = false;
  res.is_file_content_provider_ = false;
  res.content_coding_ = EncodingType::None;
  res.file_content_path_.clear();
  res.file_content_content_type_.clear();

  old.release();
}

inline void clear_content(Response &res) {
  res.body.clear();
  clear_content_provider(res);
}

inline void replace_status(Response &res, int status) {
  res.status = status;
  res.reason.clear();
}

inline void set_content_type(Response &res, std::string content_type) {
  res.headers.erase("Content-Type");
  if (fields::is_field_value(content_type)) {
    res.headers.emplace("Content-Type", std::move(content_type));
  }
}

inline void prefer_assigned_body(Response &res) {
  if (!res.body.empty() &&
      (res.owned_provider_.provider || !res.file_content_path_.empty())) {
    clear_content_provider(res);
  }
}

inline bool body_allowed_for_status(int status) {
  return status >= 200 && status != StatusCode::NoContent_204 &&
         status != StatusCode::NotModified_304;
}

inline void set_framing_headers(const Request &req, Response &res,
                                const std::string &boundary,
                                const std::string &content_type) {

  auto head_length = req.method == "HEAD"
                         ? res.get_header_value("Content-Length")
                         : std::string();
  res.headers.erase("Content-Length");
  res.headers.erase("Transfer-Encoding");

  if (!body_allowed_for_status(res.status)) {
    return;
  }

  if (res.owned_provider_.provider) {
    if (res.content_length_ == 0) {
      if (res.is_chunked_content_provider_) {
        res.set_header("Transfer-Encoding", "chunked");
      } else if (req.method != "HEAD") {

        res.headers.erase("Keep-Alive");
        if (!has_header_token(res.headers, "Connection", "close")) {
          res.set_header("Connection", "close");
        }
      }
      return;
    }

    auto length = res.content_length_;
    if (is_partial_content(req, res)) {
      length = req.ranges.size() == 1
                   ? get_range_offset_and_length(req.ranges[0], length).second
                   : get_multipart_ranges_data_length(req, boundary,
                                                      content_type, length);
    }
    res.set_header("Content-Length", std::to_string(length));
  } else if (!res.body.empty()) {
    res.set_header("Content-Length", std::to_string(res.body.size()));
  } else {
    res.set_header("Content-Length", head_length.empty() ? "0" : head_length);
  }
}

} // namespace detail

inline size_t Response::get_header_value_u64(const std::string &key, size_t def,
                                             size_t id) const {
  return detail::get_header_value_u64(headers, key, def, id);
}

inline bool Response::has_header(const std::string &key) const {
  return headers.find(key) != headers.end();
}

inline std::string Response::get_header_value(const std::string &key,
                                              const char *def,
                                              size_t id) const {
  return detail::get_header_value(headers, key, def, id);
}

inline size_t Response::get_header_value_count(const std::string &key) const {
  return detail::get_header_value_count(headers, key);
}

inline void Response::set_header(const std::string &key,
                                 const std::string &val) {
  detail::set_header(headers, key, val);
}
inline bool Response::has_trailer(const std::string &key) const {
  return trailers.find(key) != trailers.end();
}

inline std::string Response::get_trailer_value(const std::string &key,
                                               size_t id) const {
  return detail::get_multimap_value(trailers, key, id);
}

inline size_t Response::get_trailer_value_count(const std::string &key) const {
  return trailers.count(key);
}

inline void Response::set_redirect(const std::string &url, int stat) {
  if (detail::fields::is_field_value(url)) {
    set_header("Location", url);
    if (300 <= stat && stat < 400) {
      this->status = stat;
    } else {
      this->status = StatusCode::Found_302;
    }
  }
}

inline void Response::set_content(const char *s, size_t n,
                                  std::string content_type) {
  body.assign(s, n);
  detail::clear_content_provider(*this);
  detail::set_content_type(*this, std::move(content_type));
}

inline void Response::set_content(std::string s, std::string content_type) {
  body = std::move(s);
  detail::clear_content_provider(*this);
  detail::set_content_type(*this, std::move(content_type));
}

inline void Response::set_content_provider(
    size_t in_length, std::string content_type, ContentProvider provider,
    ContentProviderResourceReleaser resource_releaser) {
  detail::clear_content(*this);
  detail::set_content_type(*this, std::move(content_type));

  content_length_ = in_length;
  if (in_length > 0) {
    owned_provider_.provider = std::move(provider);
  }
  owned_provider_.releaser = std::move(resource_releaser);
}

inline void Response::set_content_provider(
    std::string content_type, ContentProviderWithoutLength provider,
    ContentProviderResourceReleaser resource_releaser) {
  detail::clear_content(*this);
  detail::set_content_type(*this, std::move(content_type));

  owned_provider_.provider =
      detail::ContentProviderAdapter(std::move(provider));
  owned_provider_.releaser = std::move(resource_releaser);
}

inline void Response::set_chunked_content_provider(
    std::string content_type, ContentProviderWithoutLength provider,
    ContentProviderResourceReleaser resource_releaser) {
  set_content_provider(std::move(content_type), std::move(provider),
                       std::move(resource_releaser));
  is_chunked_content_provider_ = true;
}

inline void Response::set_file_content(std::string path,
                                       std::string content_type) {
  detail::clear_content(*this);
  headers.erase("Content-Type");

  file_content_path_ = std::move(path);
  file_content_content_type_ = std::move(content_type);
}

inline void Response::set_file_content(std::string path) {
  set_file_content(std::move(path), std::string());
}

inline size_t Result::get_request_header_value_u64(const std::string &key,
                                                   size_t def,
                                                   size_t id) const {
  return detail::get_header_value_u64(request_headers_, key, def, id);
}

inline bool Result::has_request_header(const std::string &key) const {
  return request_headers_.find(key) != request_headers_.end();
}

inline std::string Result::get_request_header_value(const std::string &key,
                                                    const char *def,
                                                    size_t id) const {
  return detail::get_header_value(request_headers_, key, def, id);
}

inline size_t
Result::get_request_header_value_count(const std::string &key) const {
  return request_headers_.count(key);
}

inline ssize_t Stream::write(const char *ptr) {
  return write(ptr, strlen(ptr));
}

inline ssize_t Stream::write(const std::string &s) {
  return write(s.data(), s.size());
}

inline ssize_t detail::BodyReader::read(char *buf, size_t len) {
  if (!stream) {
    last_error = Error::Connection;
    return -1;
  }
  if (eof) {
    return 0;
  }

  if (!chunked) {

    if (has_content_length && bytes_read >= content_length) {
      eof = true;
      return 0;
    }

    auto to_read = len;
    if (has_content_length) {
      auto remaining = content_length - bytes_read;
      to_read = (std::min)(len, remaining);
    }
    auto n = stream->read(buf, to_read);

    if (n < 0 || (n == 0 && has_content_length)) {
      last_error = stream->get_error();
      if (last_error == Error::Success) {
        last_error = Error::Read;
      }
    }
    if (n <= 0) {
      eof = true;
      return n;
    }

    bytes_read += static_cast<size_t>(n);
    if (has_content_length && bytes_read >= content_length) {
      eof = true;
    }
    if (payload_max_length > 0 && bytes_read > payload_max_length) {
      last_error = Error::ExceedMaxPayloadSize;
      eof = true;
      return -1;
    }
    return n;
  }

  if (!chunked_decoder) {
    chunked_decoder.reset(new ChunkedDecoder(*stream));
  }

  size_t chunk_offset = 0;
  size_t chunk_total = 0;
  auto n = chunked_decoder->read_payload(buf, len, chunk_offset, chunk_total);
  if (n < 0) {
    last_error = stream->get_error();
    if (last_error == Error::Success) {
      last_error = Error::Read;
    }
    eof = true;
    return n;
  }

  if (n == 0) {

    eof = true;
    return 0;
  }

  bytes_read += static_cast<size_t>(n);
  if (payload_max_length > 0 && bytes_read > payload_max_length) {
    last_error = Error::ExceedMaxPayloadSize;
    eof = true;
    return -1;
  }
  return n;
}

namespace detail {

inline void calc_actual_timeout(time_t max_timeout_msec, time_t duration_msec,
                                time_t timeout_sec, time_t timeout_usec,
                                time_t &actual_timeout_sec,
                                time_t &actual_timeout_usec) {
  auto timeout_msec = (timeout_sec * 1000) + (timeout_usec / 1000);

  auto actual_timeout_msec =
      (std::min)(max_timeout_msec - duration_msec, timeout_msec);

  if (actual_timeout_msec < 0) {
    actual_timeout_msec = 0;
  }

  actual_timeout_sec = actual_timeout_msec / 1000;
  actual_timeout_usec = (actual_timeout_msec % 1000) * 1000;
}

inline SocketStream::SocketStream(
    socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
    time_t write_timeout_sec, time_t write_timeout_usec,
    time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time)
    : sock_(sock), read_timeout_sec_(read_timeout_sec),
      read_timeout_usec_(read_timeout_usec),
      write_timeout_sec_(write_timeout_sec),
      write_timeout_usec_(write_timeout_usec),
      max_timeout_msec_(max_timeout_msec), start_time_(start_time) {}

inline SocketStream::~SocketStream() = default;

inline bool SocketStream::is_readable() const {
  return read_buff_off_ < read_buff_content_size_;
}

inline bool SocketStream::wait_readable() const {
  if (max_timeout_msec_ <= 0) {
    return select_read_interruptible(sock_, read_timeout_sec_,
                                     read_timeout_usec_, read_interrupted_) > 0;
  }

  time_t read_timeout_sec;
  time_t read_timeout_usec;
  calc_actual_timeout(max_timeout_msec_, duration(), read_timeout_sec_,
                      read_timeout_usec_, read_timeout_sec, read_timeout_usec);

  return select_read_interruptible(sock_, read_timeout_sec, read_timeout_usec,
                                   read_interrupted_) > 0;
}

inline bool SocketStream::wait_writable() const {
  return select_write(sock_, write_timeout_sec_, write_timeout_usec_) > 0;
}

inline bool SocketStream::ensure_readable() {
  if (readable_hint_) {
    readable_hint_ = false;
    return true;
  }
  return wait_readable();
}

inline const char *SocketStream::buffered_data(size_t &size) const {
  size = read_buff_content_size_ - read_buff_off_;
  return size ? read_buff_.data() + read_buff_off_ : nullptr;
}

inline void SocketStream::release_buffer() {
  assert(read_buff_off_ == read_buff_content_size_);
  std::vector<char>().swap(read_buff_);
}

inline void SocketStream::consume_buffered(size_t size) {
  assert(size <= read_buff_content_size_ - read_buff_off_);
  read_buff_off_ += size;
}

inline bool SocketStream::is_peer_alive() const {
  return detail::is_socket_alive(sock_);
}

inline ssize_t SocketStream::read(char *ptr, size_t size) {

  error_ = Error::Success;
  size = (std::min)(size,
                    static_cast<size_t>((std::numeric_limits<ssize_t>::max)()));

  if (read_buff_off_ < read_buff_content_size_) {
    auto remaining_size = read_buff_content_size_ - read_buff_off_;
    if (size <= remaining_size) {
      memcpy(ptr, read_buff_.data() + read_buff_off_, size);
      read_buff_off_ += size;
      return static_cast<ssize_t>(size);
    } else {
      memcpy(ptr, read_buff_.data() + read_buff_off_, remaining_size);
      read_buff_off_ += remaining_size;
      return static_cast<ssize_t>(remaining_size);
    }
  }

  if (!ensure_readable()) {
    error_ = wait_readable_error(read_interrupted_);
    return -1;
  }

  read_buff_off_ = 0;
  read_buff_content_size_ = 0;

  if (size < read_buff_size_) {

    if (read_buff_.empty()) {
      read_buff_.resize(read_buff_size_);
    }
    auto n = read_socket(sock_, read_buff_.data(), read_buff_size_,
                         CPPHTTPLIB_RECV_FLAGS);
    if (n <= 0) {
      if (n == 0) {
        error_ = Error::ConnectionClosed;
      } else {
        error_ = Error::Read;
      }
      return n;
    } else if (n <= static_cast<ssize_t>(size)) {
      memcpy(ptr, read_buff_.data(), static_cast<size_t>(n));
      return n;
    } else {
      memcpy(ptr, read_buff_.data(), size);
      read_buff_off_ = size;
      read_buff_content_size_ = static_cast<size_t>(n);
      return static_cast<ssize_t>(size);
    }
  } else {
    auto n = read_socket(sock_, ptr, size, CPPHTTPLIB_RECV_FLAGS);
    if (n <= 0) {
      if (n == 0) {
        error_ = Error::ConnectionClosed;
      } else {
        error_ = Error::Read;
      }
    }
    return n;
  }
}

inline ssize_t SocketStream::write(const char *ptr, size_t size) {
  if (!wait_writable()) {
    return -1;
  }

  return send_socket(sock_, ptr, size, CPPHTTPLIB_SEND_FLAGS);
}

inline void SocketStream::get_remote_ip_and_port(std::string &ip,
                                                 int &port) const {
  return detail::get_remote_ip_and_port(sock_, ip, port);
}

inline void SocketStream::get_local_ip_and_port(std::string &ip,
                                                int &port) const {
  return detail::get_local_ip_and_port(sock_, ip, port);
}

inline socket_t SocketStream::socket() const { return sock_; }

inline time_t SocketStream::duration() const {
  return static_cast<time_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start_time_)
          .count());
}

inline void SocketStream::set_read_timeout(time_t sec, time_t usec) {
  read_timeout_sec_ = sec;
  read_timeout_usec_ = usec;
}

inline void SocketStream::set_max_timeout(time_t msec) {
  max_timeout_msec_ = msec;
  start_time_ = std::chrono::steady_clock::now();
}

inline void
SocketStream::set_read_interrupt(std::function<bool()> interrupted) {
  read_interrupted_ = std::move(interrupted);
}

inline bool BufferStream::is_readable() const { return true; }

inline bool BufferStream::wait_readable() const { return true; }

inline bool BufferStream::wait_writable() const { return true; }

inline ssize_t BufferStream::read(char *ptr, size_t size) {
#if defined(_MSC_VER) && _MSC_VER < 1910
  auto len_read = buffer._Copy_s(ptr, size, size, position);
#else
  auto len_read = buffer.copy(ptr, size, position);
#endif
  position += static_cast<size_t>(len_read);
  return static_cast<ssize_t>(len_read);
}

inline ssize_t BufferStream::write(const char *ptr, size_t size) {
  buffer.append(ptr, size);
  return static_cast<ssize_t>(size);
}

inline void BufferStream::get_remote_ip_and_port(std::string &, int &) const {}

inline void BufferStream::get_local_ip_and_port(std::string &, int &) const {}

inline socket_t BufferStream::socket() const { return 0; }

inline time_t BufferStream::duration() const { return 0; }

inline const std::string &BufferStream::get_buffer() const { return buffer; }

inline std::string prepare_host_string(const std::string &host) {

  if (host.find(':') == std::string::npos ||
      (!host.empty() && host[0] == '[')) {

    return host;
  } else {

    return "[" + host + "]";
  }
}

inline std::string make_host_and_port_string(const std::string &host, int port,
                                             bool is_ssl) {
  auto result = prepare_host_string(host);

  if ((!is_ssl && port == 80) || (is_ssl && port == 443)) {
    ;
  } else {
    result += ":" + std::to_string(port);
  }

  return result;
}

inline std::string
make_host_and_port_string_always_port(const std::string &host, int port) {
  return prepare_host_string(host) + ":" + std::to_string(port);
}

inline std::string
addr_map_target(const std::map<std::string, std::string> &addr_map,
                const std::string &host) {
  std::string connect_host;
  std::string ip;
  apply_addr_map(addr_map, host, connect_host, ip);
  return ip.empty() ? connect_host : ip;
}

inline std::string
make_connect_request_target(const std::map<std::string, std::string> &addr_map,
                            const std::string &host, int port) {
  return make_host_and_port_string_always_port(addr_map_target(addr_map, host),
                                               port);
}

inline std::string make_default_host_header_value(const std::string &host,
                                                  int port, bool is_ssl,
                                                  int address_family) {
  if (address_family == AF_UNIX) {
    return "localhost";
  }
  return make_host_and_port_string(host, port, is_ssl);
}

inline void add_default_user_agent_header(Request &req) {
#ifndef CPPHTTPLIB_NO_DEFAULT_USER_AGENT
  if (!req.has_header("User-Agent")) {
    req.set_header("User-Agent",
                   std::string("cpp-httplib/") + CPPHTTPLIB_VERSION);
  }
#else
  (void)req;
#endif
}

bool parse_no_proxy_entry(const std::string &token, NoProxyEntry &out);
NormalizedTarget normalize_target(const std::string &host);
bool ip_in_cidr(const IPBytes &ip, const IPBytes &net, int prefix_bits);
bool host_matches_no_proxy(const NormalizedTarget &target,
                           const std::vector<NoProxyEntry> &entries);

inline bool ip_in_cidr(const IPBytes &ip, const IPBytes &net, int prefix_bits) {
  if (prefix_bits < 0 || prefix_bits > 128) {
    return false;
  }
  if (prefix_bits == 0) {
    return true;
  }
  int full_bytes = prefix_bits / 8;
  int rem_bits = prefix_bits % 8;
  if (full_bytes > 0 && std::memcmp(ip.data(), net.data(),
                                    static_cast<size_t>(full_bytes)) != 0) {
    return false;
  }
  if (rem_bits == 0) {
    return true;
  }
  auto i = static_cast<size_t>(full_bytes);
  auto mask = static_cast<uint8_t>(0xFFu << (8 - rem_bits));
  return (ip[i] & mask) == (net[i] & mask);
}

inline bool parse_no_proxy_entry(const std::string &token, NoProxyEntry &out) {
  if (token.empty()) {
    return false;
  }

  if (token == "*") {
    out.kind = NoProxyKind::Wildcard;
    return true;
  }

  auto slash = token.find('/');
  std::string addr_part =
      (slash == std::string::npos) ? token : token.substr(0, slash);
  std::string prefix_part =
      (slash == std::string::npos) ? std::string() : token.substr(slash + 1);

  if (slash != std::string::npos && prefix_part.empty()) {
    return false;
  }

  bool bracketed = addr_part.size() >= 2 && addr_part.front() == '[' &&
                   addr_part.back() == ']';
  if (bracketed) {
    addr_part = addr_part.substr(1, addr_part.size() - 2);
  }

  if (!bracketed) {
    struct in_addr v4;
    if (inet_pton(AF_INET, addr_part.c_str(), &v4) == 1) {
      int prefix = 32;
      if (!prefix_part.empty() &&
          !parse_int_in_range(prefix_part.data(), prefix_part.size(), 0, 32,
                              prefix)) {
        return false;
      }
      out.kind = NoProxyKind::IPv4Cidr;
      std::memcpy(out.net.data(), &v4, sizeof(v4));
      out.prefix_bits = prefix;
      return true;
    }
  }

  struct in6_addr v6;
  if (inet_pton(AF_INET6, addr_part.c_str(), &v6) == 1) {
    int prefix = 128;
    if (!prefix_part.empty() &&
        !parse_int_in_range(prefix_part.data(), prefix_part.size(), 0, 128,
                            prefix)) {
      return false;
    }
    out.kind = NoProxyKind::IPv6Cidr;
    std::memcpy(out.net.data(), &v6, sizeof(v6));
    out.prefix_bits = prefix;
    return true;
  }

  if (bracketed) {
    return false;
  }

  if (slash != std::string::npos) {
    return false;
  }

  if (token.find(':') != std::string::npos) {
    return false;
  }

  std::string hostname = case_ignore::to_lower(token);
  while (!hostname.empty() && hostname.front() == '.') {
    hostname.erase(hostname.begin());
  }
  while (!hostname.empty() && hostname.back() == '.') {
    hostname.pop_back();
  }
  if (hostname.empty()) {
    return false;
  }

  out.kind = NoProxyKind::HostnameSuffix;
  out.hostname_pattern = std::move(hostname);
  return true;
}

inline std::vector<NoProxyEntry>
parse_no_proxy_entries(const std::vector<std::string> &patterns) {
  std::vector<NoProxyEntry> entries;
  entries.reserve(patterns.size());
  for (const auto &p : patterns) {
    auto trimmed = trim_copy(p);
    if (trimmed.empty()) {
      continue;
    }
    NoProxyEntry entry;
    if (parse_no_proxy_entry(trimmed, entry)) {
      entries.push_back(std::move(entry));
    }
  }
  return entries;
}

inline NormalizedTarget normalize_target(const std::string &host) {
  NormalizedTarget t;
  std::string h = host;

  if (h.size() >= 2 && h.front() == '[' && h.back() == ']') {
    h = h.substr(1, h.size() - 2);
  }

  if (!h.empty() && h.back() == '.') {
    h.pop_back();
  }

  t.hostname = case_ignore::to_lower(h);

  if (!t.hostname.empty()) {
    struct in_addr v4;
    struct in6_addr v6;
    if (inet_pton(AF_INET, t.hostname.c_str(), &v4) == 1) {
      t.is_ipv4 = true;
      std::memcpy(t.ip.data(), &v4, sizeof(v4));
    } else if (inet_pton(AF_INET6, t.hostname.c_str(), &v6) == 1) {
      t.is_ipv6 = true;
      std::memcpy(t.ip.data(), &v6, sizeof(v6));
    }
  }
  return t;
}

inline bool host_matches_no_proxy(const NormalizedTarget &target,
                                  const std::vector<NoProxyEntry> &entries) {
  if (target.hostname.empty()) {
    return false;
  }
  for (const auto &e : entries) {
    switch (e.kind) {
    case NoProxyKind::Wildcard:
      return true;
    case NoProxyKind::IPv4Cidr:
      if (target.is_ipv4 && ip_in_cidr(target.ip, e.net, e.prefix_bits)) {
        return true;
      }
      break;
    case NoProxyKind::IPv6Cidr:
      if (target.is_ipv6 && ip_in_cidr(target.ip, e.net, e.prefix_bits)) {
        return true;
      }
      break;
    case NoProxyKind::HostnameSuffix:
      if (target.is_ipv4 || target.is_ipv6) {
        break;
      }
      if (target.hostname == e.hostname_pattern) {
        return true;
      }

      if (target.hostname.size() > e.hostname_pattern.size() + 1) {
        auto offset = target.hostname.size() - e.hostname_pattern.size();
        if (target.hostname[offset - 1] == '.' &&
            target.hostname.compare(offset, e.hostname_pattern.size(),
                                    e.hostname_pattern) == 0) {
          return true;
        }
      }
      break;
    }
  }
  return false;
}

template <typename T>
inline bool check_and_write_headers(Stream &strm, Request &req, T header_writer,
                                    Error &error) {
  for (const auto &h : req.headers) {
    if (!detail::fields::is_field_valid(h.first, h.second)) {
      error = Error::InvalidHeaders;
      return false;
    }
  }

  set_request_framing_headers(req);
  if (header_writer(strm, req.headers) <= 0) {
    error = Error::Write;
    return false;
  }
  return true;
}

} // namespace detail

#ifdef CPPHTTPLIB_SSL_ENABLED
namespace detail {

inline SSLSocketStream::SSLSocketStream(
    socket_t sock, tls::session_t session, time_t read_timeout_sec,
    time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time)
    : sock_(sock), session_(session), read_timeout_sec_(read_timeout_sec),
      read_timeout_usec_(read_timeout_usec),
      write_timeout_sec_(write_timeout_sec),
      write_timeout_usec_(write_timeout_usec),
      max_timeout_msec_(max_timeout_msec), start_time_(start_time) {
  tls_error_.code = tls::ErrorCode::Success;

  SSL_clear_mode(static_cast<SSL *>(session), SSL_MODE_AUTO_RETRY);
}

inline SSLSocketStream::~SSLSocketStream() = default;

inline bool SSLSocketStream::is_readable() const {
  return tls::pending(session_) > 0;
}

inline bool SSLSocketStream::wait_readable() const {
  if (max_timeout_msec_ <= 0) {
    return select_read_interruptible(sock_, read_timeout_sec_,
                                     read_timeout_usec_, read_interrupted_) > 0;
  }

  time_t read_timeout_sec;
  time_t read_timeout_usec;
  calc_actual_timeout(max_timeout_msec_, duration(), read_timeout_sec_,
                      read_timeout_usec_, read_timeout_sec, read_timeout_usec);

  return select_read_interruptible(sock_, read_timeout_sec, read_timeout_usec,
                                   read_interrupted_) > 0;
}

inline bool SSLSocketStream::wait_writable() const {
  return select_write(sock_, write_timeout_sec_, write_timeout_usec_) > 0 &&
         !is_peer_closed();
}

inline bool SSLSocketStream::ensure_readable() {
  if (readable_hint_) {
    readable_hint_ = false;
    return true;
  }
  return wait_readable();
}

inline bool SSLSocketStream::is_peer_alive() const { return !is_peer_closed(); }

inline bool SSLSocketStream::is_peer_closed() const {
  if (tls_error_.code == tls::ErrorCode::Fatal) {
    return true;
  }
  tls::TlsError err;
  auto closed = tls::is_peer_closed(session_, sock_, err);
  if (err.code == tls::ErrorCode::Fatal) {
    set_tls_error(err);
  }
  return closed;
}

inline void SSLSocketStream::set_tls_error(const tls::TlsError &err) const {
  if (tls_error_.code != tls::ErrorCode::Fatal) {
    tls_error_ = err;
  }
}

inline ssize_t SSLSocketStream::read(char *ptr, size_t size) {

  error_ = Error::Success;
  if (tls::pending(session_) > 0) {
    tls::TlsError err;
    auto ret = tls::read(session_, ptr, size, err);
    if (ret == 0 || err.code == tls::ErrorCode::PeerClosed) {
      error_ = Error::ConnectionClosed;
    } else if (ret < 0) {
      set_tls_error(err);
    }
    return ret;
  } else if (ensure_readable()) {
    tls::TlsError err;
    auto ret = tls::read(session_, ptr, size, err);
    if (ret < 0) {
      auto n = 1000;
      while (--n >= 0 && err.code == tls::ErrorCode::WantRead) {
        if (tls::pending(session_) > 0) {
          ret = tls::read(session_, ptr, size, err);
          if (ret >= 0) {
            return ret;
          }
          break;
        } else if (wait_readable()) {
          std::this_thread::sleep_for(std::chrono::microseconds{10});
          ret = tls::read(session_, ptr, size, err);
          if (ret >= 0) {
            return ret;
          }
        } else {
          error_ = wait_readable_error(read_interrupted_);
          break;
        }
      }
      assert(ret < 0);
      set_tls_error(err);
    } else if (ret == 0 || err.code == tls::ErrorCode::PeerClosed) {
      error_ = Error::ConnectionClosed;
    }
    return ret;
  } else {
    error_ = wait_readable_error(read_interrupted_);
    return -1;
  }
}

inline ssize_t SSLSocketStream::write(const char *ptr, size_t size) {
  if (wait_writable()) {
    auto handle_size =
        std::min<size_t>(size, (std::numeric_limits<int>::max)());

    tls::TlsError err;
    auto ret = tls::write(session_, ptr, handle_size, err);
    if (ret < 0) {
      auto n = 1000;
      while (--n >= 0 && err.code == tls::ErrorCode::WantWrite) {
        if (wait_writable()) {
          std::this_thread::sleep_for(std::chrono::microseconds{10});
          ret = tls::write(session_, ptr, handle_size, err);
          if (ret >= 0) {
            return ret;
          }
        } else {
          break;
        }
      }
      assert(ret < 0);
      set_tls_error(err);
    }
    return ret;
  }
  return -1;
}

inline void SSLSocketStream::get_remote_ip_and_port(std::string &ip,
                                                    int &port) const {
  detail::get_remote_ip_and_port(sock_, ip, port);
}

inline void SSLSocketStream::get_local_ip_and_port(std::string &ip,
                                                   int &port) const {
  detail::get_local_ip_and_port(sock_, ip, port);
}

inline socket_t SSLSocketStream::socket() const { return sock_; }

inline time_t SSLSocketStream::duration() const {
  return static_cast<time_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start_time_)
          .count());
}

inline void SSLSocketStream::set_read_timeout(time_t sec, time_t usec) {
  read_timeout_sec_ = sec;
  read_timeout_usec_ = usec;
}

inline void SSLSocketStream::set_max_timeout(time_t msec) {
  max_timeout_msec_ = msec;
  start_time_ = std::chrono::steady_clock::now();
}

inline void
SSLSocketStream::set_read_interrupt(std::function<bool()> interrupted) {
  read_interrupted_ = std::move(interrupted);
}

} // namespace detail
#endif

inline ClientImpl::ClientImpl(const std::string &host)
    : ClientImpl(host, 80, std::string(), std::string()) {}

inline ClientImpl::ClientImpl(const std::string &host, int port)
    : ClientImpl(host, port, std::string(), std::string()) {}

inline ClientImpl::ClientImpl(const std::string &host, int port,
                              const std::string &client_cert_path,
                              const std::string &client_key_path)
    : host_(detail::escape_abstract_namespace_unix_domain(host)), port_(port),
      client_cert_path_(client_cert_path), client_key_path_(client_key_path) {}

inline ClientImpl::~ClientImpl() {

  size_t retry_count = 10;
  while (retry_count-- > 0) {
    {
      std::lock_guard<std::mutex> guard(socket_mutex_);
      if (socket_requests_in_flight_ == 0) {
        break;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }

  std::lock_guard<std::mutex> guard(socket_mutex_);
  shutdown_socket(socket_);
  close_socket(socket_);
}

inline bool ClientImpl::is_valid() const { return true; }

inline bool
ClientImpl::is_proxy_enabled_for_host(const std::string &host) const {
  if (proxy_host_.empty() || proxy_port_ == -1) {
    return false;
  }
  if (no_proxy_entries_.empty()) {
    return true;
  }

  if (host == host_) {
    if (!host_normalized_valid_) {
      host_normalized_ = detail::normalize_target(host_);
      host_normalized_valid_ = true;
    }
    return !detail::host_matches_no_proxy(host_normalized_, no_proxy_entries_);
  }
  auto target = detail::normalize_target(host);
  return !detail::host_matches_no_proxy(target, no_proxy_entries_);
}

inline socket_t ClientImpl::create_client_socket(Error &error) const {
  if (is_proxy_enabled_for_host(host_)) {
    return detail::create_client_socket(
        proxy_host_, std::string(), proxy_port_, address_family_, tcp_nodelay_,
        ipv6_v6only_, socket_options_, connection_timeout_sec_,
        connection_timeout_usec_, read_timeout_sec_, read_timeout_usec_,
        write_timeout_sec_, write_timeout_usec_, interface_, error,
        stop_interrupt());
  }

  std::string connect_host;
  std::string ip;
  detail::apply_addr_map(addr_map_, host_, connect_host, ip);

  return detail::create_client_socket(
      connect_host, ip, port_, address_family_, tcp_nodelay_, ipv6_v6only_,
      socket_options_, connection_timeout_sec_, connection_timeout_usec_,
      read_timeout_sec_, read_timeout_usec_, write_timeout_sec_,
      write_timeout_usec_, interface_, error, stop_interrupt());
}

inline bool ClientImpl::create_and_connect_socket(Socket &socket,
                                                  Error &error) {
  auto sock = create_client_socket(error);
  if (sock == INVALID_SOCKET) {
    return false;
  }
  socket.sock = sock;
  return true;
}

inline bool ClientImpl::ensure_socket_connection(Socket &socket, Error &error) {
  socket_tls_settings_version_ = tls_settings_version_;
  return create_and_connect_socket(socket, error);
}

inline bool ClientImpl::setup_proxy_connection(
    Socket &, std::chrono::time_point<std::chrono::steady_clock>, Response &,
    bool &, Error &) {
  return true;
}

inline void ClientImpl::shutdown_ssl(Socket &, bool) {

  assert(socket_requests_in_flight_ == 0 ||
         socket_requests_are_from_thread_ == std::this_thread::get_id());
}

inline void ClientImpl::shutdown_socket(Socket &socket) const {
  if (socket.sock == INVALID_SOCKET) {
    return;
  }
  detail::shutdown_socket(socket.sock);
}

inline void ClientImpl::close_socket(Socket &socket) {

  assert(socket_requests_in_flight_ == 0 ||
         socket_requests_are_from_thread_ == std::this_thread::get_id());

#ifdef CPPHTTPLIB_SSL_ENABLED
  assert(socket.ssl == nullptr);
#endif

  if (socket.sock == INVALID_SOCKET) {
    return;
  }
  detail::close_socket(socket.sock);
  socket.sock = INVALID_SOCKET;
}

inline void ClientImpl::disconnect(bool gracefully) {
  shutdown_ssl(socket_, gracefully);
  shutdown_socket(socket_);
  close_socket(socket_);
}

inline bool ClientImpl::socket_reusable() {
  if (!socket_.is_open()) {
    return false;
  }

  if (detail::select_read(socket_.sock, 0, 0) != 0) {
    disconnect(false);
    return false;
  }

  if (is_ssl() && socket_tls_settings_version_ != tls_settings_version_) {
    disconnect(true);
    return false;
  }
  return true;
}

inline bool ClientImpl::prepare_socket(
    std::unique_lock<std::mutex> &guard,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) {
  auto stopped = stop_interrupt();
  auto opened = true;
  if (!stopped() && !socket_reusable()) {
    Socket socket;
    guard.unlock();
    opened = ensure_socket_connection(socket, error);
    if (opened) {
      opened = setup_proxy_connection(socket, start_time, res, success, error);
    } else {
      success = false;
    }
    guard.lock();
    socket_ = socket;
  }

  if (stopped()) {
    disconnect(false);
    error = Error::Canceled;
    success = false;
    return false;
  }
  return opened;
}

inline bool ClientImpl::read_response_line(Stream &strm, const Request &req,
                                           Response &res,
                                           bool skip_100_continue) const {
  std::array<char, 2048> buf{};

  detail::stream_line_reader line_reader(strm, buf.data(), buf.size());

  if (!line_reader.getline()) {
    return false;
  }

  if (!detail::parse_status_line(line_reader.ptr(), res.version, res.status,
                                 res.reason)) {
    return req.method == "CONNECT";
  }

  size_t interim_count = 0;
  while (100 <= res.status && res.status < 200 &&
         res.status != StatusCode::SwitchingProtocol_101 &&
         (skip_100_continue || res.status != StatusCode::Continue_100)) {
    if (++interim_count > CPPHTTPLIB_INTERIM_RESPONSE_MAX_COUNT) {
      return false;
    }
    Headers interim_headers;
    if (!detail::read_headers(strm, interim_headers,
                              CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH)) {
      return false;
    }
    if (!line_reader.getline()) {
      return false;
    }

    if (!detail::parse_status_line(line_reader.ptr(), res.version, res.status,
                                   res.reason)) {
      return false;
    }
  }

  return true;
}

inline bool ClientImpl::send(Request &req, Response &res, Error &error) {
  RequestLock request_lock(*this);

  auto outermost = send_depth_++ == 0;
  auto se = detail::scope_exit([&] { send_depth_--; });
  if (outermost) {
    error = Error::Success;
  }

  auto ret = send_(req, res, error);
#ifdef CPPHTTPLIB_SSL_ENABLED
  if (error == Error::SSLPeerCouldBeClosed_) {
    assert(!ret);

    if (last_ssl_error_ != static_cast<int>(tls::ErrorCode::Fatal)) {
      ret = send_(req, res, error);
    }

    if (error == Error::SSLPeerCouldBeClosed_) {
      error = Error::Read;
    }
  }
#endif

  if (outermost && error != Error::Success) {
    output_error_log(error, &req);
  }
  return ret;
}

inline bool ClientImpl::send_(Request &req, Response &res, Error &error) {
#ifdef CPPHTTPLIB_SSL_ENABLED

  if (is_valid()) {
    last_ssl_error_ = 0;
    last_backend_error_ = 0;
  }
#endif

  {
    std::unique_lock<std::mutex> guard(socket_mutex_);

    socket_should_be_closed_when_request_is_done_ = false;

    auto success = true;
    if (!prepare_socket(guard, req.start_time_, res, success, error)) {
      return success;
    }

    if (socket_requests_in_flight_ > 1) {
      assert(socket_requests_are_from_thread_ == std::this_thread::get_id());
    }
    socket_requests_in_flight_ += 1;
    socket_requests_are_from_thread_ = std::this_thread::get_id();
  }

  for (const auto &header : default_headers_) {
    if (req.headers.find(header.first) == req.headers.end()) {
      req.headers.insert(header);
    }
  }

  auto ret = false;
  auto close_connection = !keep_alive_;

  auto se = detail::scope_exit([&]() {
    std::lock_guard<std::mutex> guard(socket_mutex_);
    socket_requests_in_flight_ -= 1;
    if (socket_requests_in_flight_ <= 0) {
      assert(socket_requests_in_flight_ == 0);
      socket_requests_are_from_thread_ = std::thread::id();
    }

    if (socket_should_be_closed_when_request_is_done_ || close_connection ||
        !ret) {
      disconnect(true);
    }
  });

  ret = process_socket(socket_, req.start_time_, [&](Stream &strm) {
    strm.set_read_interrupt(stop_interrupt());
    return handle_request(strm, req, res, close_connection, error);
  });

  if (!ret) {
    if (error == Error::Success) {
      error = Error::Unknown;
    }
  }

  return ret;
}

inline Result ClientImpl::send(const Request &req) {
  auto req2 = req;
  return send_(std::move(req2));
}

inline Result ClientImpl::send_(Request &&req) {
  auto res = detail::make_unique<Response>();
  auto error = Error::Success;
#ifdef CPPHTTPLIB_SSL_ENABLED

  RequestLock request_lock(*this);
#endif
  auto ret = send(req, *res, error);
#ifdef CPPHTTPLIB_SSL_ENABLED
  return Result{ret ? std::move(res) : nullptr, error, std::move(req.headers),
                last_ssl_error_, last_backend_error_};
#else
  return Result{ret ? std::move(res) : nullptr, error, std::move(req.headers)};
#endif
}

inline void ClientImpl::prepare_default_headers(Request &r, bool for_stream,
                                                const std::string &ct) {
  (void)for_stream;

  if (r.method != "CONNECT") {
    for (const auto &header : default_headers_) {
      if (!r.has_header(header.first)) {
        r.headers.insert(header);
      }
    }
  }

  if (!r.has_header("Host")) {
    r.headers.emplace_front(
        "Host", detail::make_default_host_header_value(host_, port_, is_ssl(),
                                                       address_family_));
  }

  if (!r.has_header("Accept")) {
    r.headers.emplace("Accept", "*/*");
  }

  if (!r.content_receiver) {
    if (!r.has_header("Accept-Encoding")) {
      std::string accept_encoding;
      r.set_header("Accept-Encoding", accept_encoding);
    }

    detail::add_default_user_agent_header(r);
  }

  if (!r.body.empty() && !ct.empty() && !r.has_header("Content-Type")) {
    r.headers.emplace("Content-Type", ct);
  }
}

namespace detail {

inline ChunkedDecoder::ChunkedDecoder(Stream &s) : strm(s) {}

inline ssize_t ChunkedDecoder::read_payload(char *buf, size_t len,
                                            size_t &out_chunk_offset,
                                            size_t &out_chunk_total) {
  if (finished) {
    return 0;
  }

  if (chunk_remaining == 0) {
    stream_line_reader lr(strm, line_buf, sizeof(line_buf));
    if (!lr.getline()) {
      return -1;
    }

    const char *eol = lr.ptr() + lr.size();
    if (lr.end_with_crlf()) {
      eol -= 2;
    } else if (eol != lr.ptr() && eol[-1] == '\n') {

      eol -= 1;
    }

    const char *p = lr.ptr();
    int v = 0;
    if (p == eol || !is_hex(*p, v)) {
      return -1;
    }

    size_t chunk_len = 0;
    constexpr size_t chunk_len_max = (std::numeric_limits<size_t>::max)();
    for (; p < eol && is_hex(*p, v); ++p) {
      if (chunk_len > (chunk_len_max >> 4)) {
        return -1;
      }
      chunk_len = (chunk_len << 4) | static_cast<size_t>(v);
    }

    while (p < eol && is_space_or_tab(*p)) {
      ++p;
    }

    if (p < eol && *p != ';') {
      return -1;
    }
    for (; p < eol; ++p) {
      if (!is_space_or_tab(*p) && !fields::is_field_vchar(*p)) {
        return -1;
      }
    }

    overhead += lr.size() + 2;
    overhead = overhead > 16 ? overhead - 16 : 0;
    overhead = chunk_len > overhead / 2 ? 0 : overhead - 2 * chunk_len;
    if (overhead > CPPHTTPLIB_HEADER_MAX_LENGTH) {
      return -1;
    }

    if (chunk_len == 0) {
      chunk_remaining = 0;
      finished = true;
      out_chunk_offset = 0;
      out_chunk_total = 0;
      return 0;
    }

    chunk_remaining = chunk_len;
    last_chunk_total = chunk_remaining;
    last_chunk_offset = 0;
  }

  auto to_read = (std::min)(chunk_remaining, len);
  auto n = strm.read(buf, to_read);
  if (n <= 0) {
    return -1;
  }

  auto offset_before = last_chunk_offset;
  last_chunk_offset += static_cast<size_t>(n);
  chunk_remaining -= static_cast<size_t>(n);

  out_chunk_offset = offset_before;
  out_chunk_total = last_chunk_total;

  if (chunk_remaining == 0) {
    stream_line_reader lr(strm, line_buf, sizeof(line_buf));
    if (!lr.getline()) {
      return -1;
    }
    if (std::strcmp(lr.ptr(), "\r\n") != 0) {
      return -1;
    }
  }

  return n;
}

inline bool ChunkedDecoder::parse_trailers_into(Headers &dest,
                                                const Headers &src_headers) {
  stream_line_reader lr(strm, line_buf, sizeof(line_buf));
  if (!lr.getline()) {
    return false;
  }
  return parse_trailers(lr, dest, src_headers);
}

inline bool is_redirect(const Response &res) {
  switch (res.status) {
  case StatusCode::MovedPermanently_301:
  case StatusCode::Found_302:
  case StatusCode::SeeOther_303:
  case StatusCode::TemporaryRedirect_307:
  case StatusCode::PermanentRedirect_308:
    return !res.get_header_value("Location").empty();
  default:
    return false;
  }
}

} // namespace detail

inline std::string ClientImpl::proxy_target_prefix() const {
  if (is_ssl() || !is_proxy_enabled_for_host(host_)) {
    return std::string();
  }
  return "http://" + detail::make_host_and_port_string(host_, port_, false);
}

inline bool ClientImpl::answers_auth_challenge(
    const Request &req, const Response &res,
    std::map<std::string, std::string> &auth) const {
#ifdef CPPHTTPLIB_SSL_ENABLED
  if ((res.status != StatusCode::Unauthorized_401 &&
       res.status != StatusCode::ProxyAuthenticationRequired_407) ||
      req.authorization_count_ >= 5) {
    return false;
  }
  auto is_proxy = res.status == StatusCode::ProxyAuthenticationRequired_407;

  if (is_proxy && !(!is_ssl() && is_proxy_enabled_for_host(host_))) {
    return false;
  }

  const auto &username =
      is_proxy ? proxy_digest_auth_username_ : digest_auth_username_;
  const auto &password =
      is_proxy ? proxy_digest_auth_password_ : digest_auth_password_;
  return !username.empty() && !password.empty() &&
         detail::parse_www_authenticate(res, auth, is_proxy);
#else
  (void)req;
  (void)res;
  (void)auth;
  return false;
#endif
}

inline bool ClientImpl::handle_request(Stream &strm, Request &req,
                                       Response &res, bool close_connection,
                                       Error &error) {
  if (req.path.empty()) {
    error = Error::Connection;
    return false;
  }

  auto req_save = req;

  bool ret;

  auto prefix = proxy_target_prefix();
  if (!prefix.empty()) {

    if (req.path[0] != '/') {
      error = Error::Write;
      return false;
    }

    auto req2 = req;
    req2.path = prefix + req.path;
    ret = process_request(strm, req2, res, close_connection, error);
    req = std::move(req2);
    req.path = req_save.path;
  } else {
    ret = process_request(strm, req, res, close_connection, error);
  }

  if (!ret) {
    return false;
  }

  {

    std::lock_guard<std::mutex> guard(socket_mutex_);

    if (socket_should_be_closed_when_request_is_done_ || close_connection ||
        strm.is_readable() ||
        detail::has_header_token(res.headers, "Connection", "close") ||
        (res.version == "HTTP/1.0" && res.reason != "Connection established")) {
      disconnect(true);
    }
  }

  if (follow_location_ && detail::is_redirect(res)) {
    req = std::move(req_save);

    return redirect(req, res, error);
  }

#ifdef CPPHTTPLIB_SSL_ENABLED
  std::map<std::string, std::string> auth;
  if (answers_auth_challenge(req, res, auth)) {
    auto is_proxy = res.status == StatusCode::ProxyAuthenticationRequired_407;
    const auto &username =
        is_proxy ? proxy_digest_auth_username_ : digest_auth_username_;
    const auto &password =
        is_proxy ? proxy_digest_auth_password_ : digest_auth_password_;

    Request new_req = req;
    new_req.authorization_count_ += 1;
    new_req.headers.erase(is_proxy ? "Proxy-Authorization" : "Authorization");
    new_req.headers.insert(detail::make_digest_authentication_header(
        req, make_request_target(req), auth, new_req.authorization_count_,
        detail::random_string(10), username, password, is_proxy));

    Response new_res;

    ret = send(new_req, new_res, error);
    if (ret) {
      res = std::move(new_res);
    }
  }
#endif

  return ret;
}

inline bool ClientImpl::redirect(Request &req, Response &res, Error &error) {
  if (req.redirect_count_ == 0) {
    error = Error::ExceedRedirectCount;
    return false;
  }

  auto location = res.get_header_value("location");
  if (location.empty()) {
    return false;
  }

  auto next_url = detail::resolve_relative_location(location, req.path);

  detail::UrlComponents uc;
  if (!detail::parse_url(next_url, uc)) {
    return false;
  }

  if (next_url[0] != '/' && uc.scheme != "http" && uc.scheme != "https") {
    return false;
  }

  auto scheme = is_ssl() ? "https" : "http";

  auto next_scheme = std::move(uc.scheme);
  auto next_host = std::move(uc.host);
  auto port_str = std::move(uc.port);
  auto next_path = std::move(uc.path);
  auto next_query = std::move(uc.query);

  auto has_authority = !next_scheme.empty() || !next_host.empty();
  if (next_scheme.empty()) {
    next_scheme = scheme;
  }

  auto next_port = port_;
  if (!port_str.empty()) {
    if (!detail::parse_port(port_str, next_port)) {
      return false;
    }
  } else if (has_authority) {
    next_port = next_scheme == "https" ? 443 : 80;
  }

  if (next_host.empty()) {
    next_host = host_;
  }
  if (next_path.empty()) {
    next_path = "/";
  }

  if (next_path[0] == '/') {
    next_path = detail::remove_dot_segments(next_path);
  }

  auto path = std::move(next_path) + next_query;

  auto is_same_host = detail::case_ignore::equal(next_host, host_) ||
                      (address_family_ == AF_UNIX &&
                       detail::case_ignore::equal(next_host, "localhost"));

  if (next_scheme == scheme && is_same_host && next_port == port_) {
    return detail::redirect(*this, req, res, path, location, error);
  }

  return create_redirect_client(next_scheme, next_host, next_port, req, res,
                                path, location, error);
}

inline bool ClientImpl::create_redirect_client(
    const std::string &scheme, const std::string &host, int port, Request &req,
    Response &res, const std::string &path, const std::string &location,
    Error &error) {

  auto need_ssl = (scheme == "https");

  auto headers_to_remove = std::vector<std::string>{
      "Host", "Proxy-Authorization", "Authorization", "Cookie", "Cookie2"};

  for (const auto &header_name : headers_to_remove) {
    auto it = req.headers.find(header_name);
    while (it != req.headers.end()) {
      it = req.headers.erase(it);
      it = req.headers.find(header_name);
    }
  }

  if (need_ssl) {
#ifdef CPPHTTPLIB_SSL_ENABLED

    SSLClient redirect_client(host, port);

    setup_redirect_client(redirect_client);

    redirect_client.enable_server_certificate_verification(
        server_certificate_verification_);
    redirect_client.enable_server_hostname_verification(
        server_hostname_verification_);
    redirect_client.system_ca_mode_ = system_ca_mode_;

    redirect_client.set_ca_cert_path(ca_cert_file_path_, ca_cert_dir_path_);

    if (is_ssl()) {
      auto &self = static_cast<SSLClient &>(*this);

      if (self.ca_cert_store_set_) {
        std::string pem;
        {
          std::lock_guard<std::mutex> guard(self.ctx_mutex_);
          pem = detail::ca_certs_to_pem(self.ctx_);
        }
        redirect_client.load_ca_cert_store(pem.data(), pem.size());
        redirect_client.ca_cert_store_set_ = true;
      } else if (self.custom_ca_loaded_) {
        redirect_client.load_ca_cert_store(ca_cert_pem_.c_str(),
                                           ca_cert_pem_.size());
      }
      redirect_client.set_session_verifier(self.session_verifier_);
      if (self.server_certificate_verifier_) {
        redirect_client.set_server_certificate_verifier(
            self.server_certificate_verifier_);
      }
    }

    return send_redirect(redirect_client, req, res, path, location, error);
#else

    error = Error::SSLConnection;
    return false;
#endif
  } else {

    ClientImpl redirect_client(host, port);

    setup_redirect_client(redirect_client);

    return send_redirect(redirect_client, req, res, path, location, error);
  }
}

inline bool ClientImpl::send_redirect(ClientImpl &client, Request &req,
                                      Response &res, const std::string &path,
                                      const std::string &location,
                                      Error &error) {
  auto let_stop_reach = [this](ClientImpl *redirect_client) {
    std::lock_guard<std::mutex> guard(socket_mutex_);
    redirect_client_ = redirect_client;
  };

  client.redirecting_call_stopped_ = stop_interrupt();
  let_stop_reach(&client);
  auto se = detail::scope_exit([&] { let_stop_reach(nullptr); });

  return detail::redirect(client, req, res, path, location, error);
}

template <typename ClientType>
inline void ClientImpl::setup_redirect_client(ClientType &client) {

  client.set_connection_timeout(connection_timeout_sec_,
                                connection_timeout_usec_);
  client.set_read_timeout(read_timeout_sec_, read_timeout_usec_);
  client.set_write_timeout(write_timeout_sec_, write_timeout_usec_);
  client.set_max_timeout(max_timeout_msec_);
  if (has_payload_max_length_) {
    client.set_payload_max_length(payload_max_length_);
  }
  client.set_keep_alive(keep_alive_);
  client.set_follow_location(true);
  client.set_path_encode(path_encode_);
  client.set_compress(compress_);
  client.set_decompress(decompress_);

  client.no_proxy_entries_ = no_proxy_entries_;
  if (!proxy_host_.empty() && proxy_port_ != -1) {
    client.set_proxy(proxy_host_, proxy_port_);

    if (!proxy_basic_auth_username_.empty() ||
        !proxy_basic_auth_password_.empty()) {
      client.set_proxy_basic_auth(proxy_basic_auth_username_,
                                  proxy_basic_auth_password_);
    }
    if (!proxy_bearer_token_auth_token_.empty()) {
      client.set_proxy_bearer_token_auth(proxy_bearer_token_auth_token_);
    }
#ifdef CPPHTTPLIB_SSL_ENABLED
    if (!proxy_digest_auth_username_.empty()) {
      client.set_proxy_digest_auth(proxy_digest_auth_username_,
                                   proxy_digest_auth_password_);
    }
#endif
  }

  client.addr_map_ = addr_map_;
  client.tunnel_addr_map_ = tunnel_addr_map_;

  if (address_family_ == AF_UNIX) {
    auto &target = client.addr_map_[client.host()];
    if (target.empty()) {
      target = detail::addr_map_target(addr_map_, host_);
    }
  }
  client.set_address_family(address_family_);
  client.set_tcp_nodelay(tcp_nodelay_);
  client.set_ipv6_v6only(ipv6_v6only_);
  if (socket_options_) {
    client.set_socket_options(socket_options_);
  }
  if (!interface_.empty()) {
    client.set_interface(interface_);
  }

  if (logger_) {
    client.set_logger(logger_);
  }
}

inline bool
ClientImpl::write_content_with_provider(Stream &strm, const Request &req,
                                        const detail::BodyProgress &progress,
                                        Error &error) const {
  auto is_shutting_down = []() { return false; };

  if (req.is_chunked_content_provider_) {
    auto compressor = compress_ ? detail::create_compressor().first
                                : std::unique_ptr<detail::compressor>();
    if (!compressor) {
      compressor = detail::make_unique<detail::nocompressor>();
    }

    return detail::write_content_chunked(strm, req.content_provider_,
                                         is_shutting_down, *compressor,
                                         progress, error);
  } else {
    return detail::write_content_with_progress(
        strm, req.content_provider_, 0, req.content_length_, is_shutting_down,
        progress, error);
  }
}

inline std::string ClientImpl::make_request_target(const Request &req) const {
  auto target = detail::encode_request_target(req.path, path_encode_);
  if (detail::query_of(req.path).empty() && !req.params.empty()) {
    target = append_query_params(target, req.params);
  }
  return target;
}

inline void ClientImpl::add_credential_headers(Request &req) {

  auto is_connect = req.method == "CONNECT";

  if (!is_connect) {
    detail::add_authorization_header(req, basic_auth_username_,
                                     basic_auth_password_,
                                     bearer_token_auth_token_, false);
  }

  if (is_proxy_enabled_for_host(host_) && (!is_ssl() || is_connect)) {
    detail::add_authorization_header(req, proxy_basic_auth_username_,
                                     proxy_basic_auth_password_,
                                     proxy_bearer_token_auth_token_, true);
  }
}

inline bool ClientImpl::write_request(Stream &strm, Request &req,
                                      bool close_connection,
                                      const detail::BodyProgress &progress,
                                      Error &error, bool skip_body,
                                      bool &rejected_locally) {
  rejected_locally = false;

  if (close_connection) {
    if (!req.has_header("Connection")) {
      req.set_header("Connection", "close");
    }
  }

  std::string ct_for_defaults;
  if (!req.has_header("Content-Type") && !req.body.empty()) {
    ct_for_defaults = "text/plain";
  }
  prepare_default_headers(req, false, ct_for_defaults);

  add_credential_headers(req);

  {
    detail::BufferStream bstrm;

    auto path_with_query = make_request_target(req);

    auto query_part = detail::query_of(req.path);
    if (!query_part.empty()) {
      detail::parse_query_text(query_part, req.params);
    }

    if (detail::write_request_line(bstrm, req.method, path_with_query) < 0) {

      error = Error::Write;
      rejected_locally = true;
      return false;
    }
    if (!detail::check_and_write_headers(bstrm, req, header_writer_, error)) {
      rejected_locally = true;
      return false;
    }

    auto &data = bstrm.get_buffer();
    if (!detail::write_data(strm, data.data(), data.size())) {
      error = Error::Write;
      return false;
    }
  }

  if (skip_body) {
    return true;
  }

  return write_request_body(strm, req, progress, error);
}

inline bool ClientImpl::write_request_body(Stream &strm, Request &req,
                                           const detail::BodyProgress &progress,
                                           Error &error) {
  if (req.body.empty()) {
    return write_content_with_provider(strm, req, progress, error);
  }

  if (progress) {
    auto body_size = req.body.size();
    size_t written = 0;
    auto data = req.body.data();

    while (written < body_size) {
      size_t to_write = (std::min)(CPPHTTPLIB_SEND_BUFSIZ, body_size - written);
      if (!detail::write_data(strm, data + written, to_write)) {
        error = Error::Write;
        return false;
      }
      written += to_write;

      if (!progress(written, body_size)) {
        error = Error::Canceled;
        return false;
      }
    }
  } else {
    if (!detail::write_data(strm, req.body.data(), req.body.size())) {
      error = Error::Write;
      return false;
    }
  }

  return true;
}

inline void ClientImpl::output_log(const Request &req,
                                   const Response &res) const {
  if (logger_) {
    std::lock_guard<std::mutex> guard(logger_mutex_);
    logger_(req, res);
  }
}

inline void ClientImpl::output_error_log(const Error &err,
                                         const Request *req) const {
  if (error_logger_) {
    std::lock_guard<std::mutex> guard(logger_mutex_);
    error_logger_(err, req);
  }
}

inline bool ClientImpl::process_request(Stream &strm, Request &req,
                                        Response &res, bool close_connection,
                                        Error &error) {

  if (CPPHTTPLIB_EXPECT_100_THRESHOLD > 0 && !req.has_header("Expect")) {
    auto body_size = req.body.empty() ? req.content_length_ : req.body.size();
    if (body_size >= CPPHTTPLIB_EXPECT_100_THRESHOLD) {
      req.set_header("Expect", "100-continue");
    }
  }

  auto expect_100_continue =
      detail::has_header_token(req.headers, "Expect", "100-continue");

  Progress progress;
  auto canceled = false;
  auto report_progress = [&]() {
    if (req.progress_handler(progress)) {
      return true;
    }
    canceled = true;
    error = Error::Canceled;
    return false;
  };

  detail::BodyProgress upload_progress;
  if (req.progress_handler) {
    upload_progress = [&](size_t current, size_t total) {
      progress.uploaded = current;
      progress.upload_total = total;
      return report_progress();
    };
  }

  auto rejected_locally = false;
  auto write_request_success =
      write_request(strm, req, close_connection, upload_progress, error,
                    expect_100_continue, rejected_locally);

  if (rejected_locally || canceled) {
    return false;
  }

#ifdef CPPHTTPLIB_SSL_ENABLED
  if (is_ssl() && !expect_100_continue) {
    auto is_proxy_enabled = is_proxy_enabled_for_host(host_);
    if (!is_proxy_enabled) {
      if (!strm.is_peer_alive()) {
        error = Error::SSLPeerCouldBeClosed_;
        return false;
      }
    }
  }
#endif

  auto status_line_read = false;
  if (expect_100_continue && write_request_success) {
    if (CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND > 0) {
      time_t sec = CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND / 1000;
      time_t usec = (CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND % 1000) * 1000;
      strm.set_read_timeout(sec, usec);
      status_line_read = read_response_line(strm, req, res, false);
      strm.set_read_timeout(read_timeout_sec_, read_timeout_usec_);
    }

    if (!status_line_read) {

      if (!write_request_body(strm, req, upload_progress, error)) {
        return false;
      }
      expect_100_continue = false;
    }
  }

  if ((!status_line_read &&
       !read_response_line(strm, req, res, !expect_100_continue)) ||
      !detail::read_headers(strm, res.headers,
                            CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH)) {
    if (write_request_success) {
      error = detail::response_read_error(strm);
    }
    return false;
  }

  if (!write_request_success) {
    return false;
  }

  if (expect_100_continue) {
    if (res.status == StatusCode::Continue_100) {

      if (!write_request_body(strm, req, upload_progress, error)) {
        return false;
      }

      res.headers.clear();
      res.body.clear();
      if (!read_response_line(strm, req, res) ||
          !detail::read_headers(strm, res.headers,
                                CPPHTTPLIB_RESPONSE_HEADER_MAX_LENGTH)) {
        error = detail::response_read_error(strm);
        return false;
      }
    } else {

      std::lock_guard<std::mutex> guard(socket_mutex_);
      socket_should_be_closed_when_request_is_done_ = true;
    }
  }

  auto process_body = res.status != StatusCode::NoContent_204 &&
                      req.method != "HEAD" && req.method != "CONNECT";
  if (process_body) {

    if (res.status != StatusCode::NotModified_304) {
      if (detail::has_conflicting_content_length(res.headers)) {
        error = Error::Read;
        return false;
      }
      if (detail::has_faulty_transfer_encoding(res)) {
        std::lock_guard<std::mutex> guard(socket_mutex_);
        socket_should_be_closed_when_request_is_done_ = true;
      }
    }
  }

  std::map<std::string, std::string> auth;
  auto answered_by_client = (follow_location_ && detail::is_redirect(res)) ||
                            answers_auth_challenge(req, res, auth);

  if (req.response_handler && !answered_by_client) {
    if (!req.response_handler(res)) {
      error = Error::Canceled;
      return false;
    }
  }

  if (process_body) {
    auto out =
        req.content_receiver
            ? static_cast<ContentReceiverWithProgress>(
                  [&](const char *buf, size_t n, size_t off, size_t len) {
                    if (answered_by_client) {
                      return true;
                    }
                    auto ret = req.content_receiver(buf, n, off, len);
                    if (!ret) {
                      error = Error::Canceled;
                    }
                    return ret;
                  })
            : static_cast<ContentReceiverWithProgress>(
                  [&](const char *buf, size_t n, size_t, size_t) {
                    assert(res.body.size() + n <= res.body.max_size());
                    if (detail::exceeds_payload_max_length(
                            res.body.size(), n, payload_max_length_)) {
                      return false;
                    }
                    res.body.append(buf, n);
                    return true;
                  });

    detail::BodyProgress download_progress;
    if (req.progress_handler && !answered_by_client) {
      download_progress = [&](size_t current, size_t total) {
        progress.downloaded = current;
        progress.download_total = total;
        return report_progress();
      };
    }

    if (res.has_header("Content-Length")) {
      if (!req.content_receiver) {
        auto len = res.get_header_value_u64("Content-Length");
        if (len > res.body.max_size()) {
          error = Error::Read;
          return false;
        }

        auto reserve_len =
            (std::min)(static_cast<size_t>(len), size_t(1024 * 1024));
        if (payload_max_length_ > 0) {
          reserve_len = (std::min)(reserve_len, payload_max_length_);
        }
        res.body.reserve(reserve_len);
      }
    }

    if (res.status != StatusCode::NotModified_304) {
      auto content_status = 0;
      auto max_length = (!has_payload_max_length_ && req.content_receiver)
                            ? (std::numeric_limits<size_t>::max)()
                            : payload_max_length_;
      if (!detail::read_content(strm, res, max_length, content_status,
                                std::move(download_progress), std::move(out),
                                decompress_)) {
        if (error != Error::Canceled) {

          switch (content_status) {
          case StatusCode::PayloadTooLarge_413:
            error = Error::ExceedMaxPayloadSize;
            break;
          case StatusCode::UnsupportedMediaType_415:
            error = Error::UnsupportedContentEncoding;
            break;
          case StatusCode::InternalServerError_500:
            error = Error::Compression;
            break;
          default:
            error = detail::response_read_error(strm);
            break;
          }
        }
        return false;
      }
    }
  }

  output_log(req, res);

  return true;
}

inline bool ClientImpl::process_socket(
    const Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    std::function<bool(Stream &strm)> callback) {
  return detail::process_client_socket(
      socket.sock, read_timeout_sec_, read_timeout_usec_, write_timeout_sec_,
      write_timeout_usec_, max_timeout_msec_, start_time, std::move(callback));
}

inline bool ClientImpl::is_ssl() const { return false; }

inline Result ClientImpl::Get(const std::string &path, const Headers &headers,
                              ContentReceiver content_receiver,
                              ProgressHandler progress) {
  return Get(path, headers, nullptr, std::move(content_receiver),
             std::move(progress));
}

inline Result ClientImpl::Get(const std::string &path, const Headers &headers,
                              ResponseHandler response_handler,
                              ContentReceiver content_receiver,
                              ProgressHandler progress) {
  Request req;
  req.method = "GET";
  req.path = path;
  req.headers = headers;
  req.response_handler = std::move(response_handler);
  req.content_receiver =
      [content_receiver](const char *data, size_t data_length, size_t, size_t) {
        return content_receiver(data, data_length);
      };
  req.progress_handler = std::move(progress);
  if (max_timeout_msec_ > 0) {
    req.start_time_ = std::chrono::steady_clock::now();
  }

  return send_(std::move(req));
}

inline void ClientImpl::stop() {
  std::lock_guard<std::mutex> guard(socket_mutex_);

  stop_count_++;
  if (redirect_client_) {
    redirect_client_->stop();
  }

  if (socket_requests_in_flight_ > 0) {
    shutdown_socket(socket_);

    socket_should_be_closed_when_request_is_done_ = true;
    return;
  }

  disconnect(true);
}

inline std::string ClientImpl::host() const { return host_; }

inline int ClientImpl::port() const { return port_; }

inline size_t ClientImpl::is_socket_open() const {
  std::lock_guard<std::mutex> guard(socket_mutex_);
  return socket_.is_open();
}

inline socket_t ClientImpl::socket() const { return socket_.sock; }

inline void ClientImpl::set_connection_timeout(time_t sec, time_t usec) {
  connection_timeout_sec_ = sec;
  connection_timeout_usec_ = usec;
}

inline void ClientImpl::set_read_timeout(time_t sec, time_t usec) {
  read_timeout_sec_ = sec;
  read_timeout_usec_ = usec;
}

inline void ClientImpl::set_write_timeout(time_t sec, time_t usec) {
  write_timeout_sec_ = sec;
  write_timeout_usec_ = usec;
}

inline void ClientImpl::set_max_timeout(time_t msec) {
  max_timeout_msec_ = msec;
}

inline void ClientImpl::set_basic_auth(const std::string &username,
                                       const std::string &password) {
  basic_auth_username_ = username;
  basic_auth_password_ = password;
}

inline void ClientImpl::set_bearer_token_auth(const std::string &token) {
  bearer_token_auth_token_ = token;
}

inline void ClientImpl::set_keep_alive(bool on) { keep_alive_ = on; }

inline void ClientImpl::set_follow_location(bool on) { follow_location_ = on; }

inline void ClientImpl::set_path_encode(bool on) { path_encode_ = on; }

inline void
ClientImpl::set_hostname_addr_map(std::map<std::string, std::string> addr_map) {
  set_direct_hostname_addr_map(std::move(addr_map));
}

inline void ClientImpl::set_direct_hostname_addr_map(
    std::map<std::string, std::string> addr_map) {
  addr_map_ = std::move(addr_map);
}

inline void ClientImpl::set_tunnel_hostname_addr_map(
    std::map<std::string, std::string> addr_map) {
  tunnel_addr_map_ = std::move(addr_map);
}

inline void ClientImpl::set_default_headers(Headers headers) {
  default_headers_ = std::move(headers);
}

inline void ClientImpl::set_header_writer(
    std::function<ssize_t(Stream &, Headers &)> const &writer) {
  header_writer_ = writer;
}

inline void ClientImpl::set_address_family(int family) {
  address_family_ = family;
}

inline void ClientImpl::set_tcp_nodelay(bool on) { tcp_nodelay_ = on; }

inline void ClientImpl::set_ipv6_v6only(bool on) { ipv6_v6only_ = on; }

inline void ClientImpl::set_socket_options(SocketOptions socket_options) {
  socket_options_ = std::move(socket_options);
}

inline void ClientImpl::set_compress(bool on) { compress_ = on; }

inline void ClientImpl::set_decompress(bool on) { decompress_ = on; }

inline void ClientImpl::set_payload_max_length(size_t length) {
  payload_max_length_ = length;
  has_payload_max_length_ = true;
}

inline void ClientImpl::set_interface(const std::string &intf) {
  interface_ = intf;
}

inline void ClientImpl::set_proxy(const std::string &host, int port) {
  proxy_host_ = host;
  proxy_port_ = port;
  std::lock_guard<std::mutex> guard(socket_mutex_);
  disconnect(true);
}

inline void ClientImpl::set_proxy_basic_auth(const std::string &username,
                                             const std::string &password) {
  proxy_basic_auth_username_ = username;
  proxy_basic_auth_password_ = password;
}

inline void ClientImpl::set_proxy_bearer_token_auth(const std::string &token) {
  proxy_bearer_token_auth_token_ = token;
}

inline void ClientImpl::set_no_proxy(const std::vector<std::string> &patterns) {
  no_proxy_entries_ = detail::parse_no_proxy_entries(patterns);
  std::lock_guard<std::mutex> guard(socket_mutex_);
  disconnect(true);
}

#ifdef CPPHTTPLIB_SSL_ENABLED
inline void ClientImpl::set_digest_auth(const std::string &username,
                                        const std::string &password) {
  digest_auth_username_ = username;
  digest_auth_password_ = password;
}

inline void ClientImpl::set_ca_cert_path(const std::string &ca_cert_file_path,
                                         const std::string &ca_cert_dir_path) {
  ca_cert_file_path_ = ca_cert_file_path;
  ca_cert_dir_path_ = ca_cert_dir_path;
}

inline void ClientImpl::set_proxy_digest_auth(const std::string &username,
                                              const std::string &password) {
  proxy_digest_auth_username_ = username;
  proxy_digest_auth_password_ = password;
}

inline void ClientImpl::enable_server_certificate_verification(bool enabled) {
  if (server_certificate_verification_ == enabled) {
    return;
  }
  server_certificate_verification_ = enabled;
  tls_settings_changed();
}

inline void ClientImpl::enable_server_hostname_verification(bool enabled) {
  if (server_hostname_verification_ == enabled) {
    return;
  }
  server_hostname_verification_ = enabled;
  tls_settings_changed();
}

inline void ClientImpl::enable_system_ca(bool enabled) {
  system_ca_mode_ = enabled ? SystemCAMode::Enabled : SystemCAMode::Disabled;
}
#endif

inline void ClientImpl::set_logger(Logger logger) {
  logger_ = std::move(logger);
}

inline void ClientImpl::set_error_logger(ErrorLogger error_logger) {
  error_logger_ = std::move(error_logger);
}

inline Client::Client(const std::string &scheme_host_port)
    : Client(scheme_host_port, std::string(), std::string()) {}

inline Client::Client(const std::string &scheme_host_port,
                      const std::string &client_cert_path,
                      const std::string &client_key_path) {
  detail::UrlComponents uc;
  if (detail::parse_url(scheme_host_port, uc) && !uc.host.empty()) {
    auto &scheme = uc.scheme;

#ifdef CPPHTTPLIB_SSL_ENABLED
    if (!scheme.empty() && (scheme != "http" && scheme != "https")) {
#else
    if (!scheme.empty() && scheme != "http") {
#endif
#ifndef CPPHTTPLIB_NO_EXCEPTIONS
      std::string msg = "'" + scheme + "' scheme is not supported.";
      throw std::invalid_argument(msg);
#endif
      cli_ = detail::make_unique<detail::InvalidClientImpl>();
      return;
    }

    auto is_ssl = scheme == "https";

    auto host = std::move(uc.host);

    auto port = is_ssl ? 443 : 80;
    if (!uc.port.empty() && !detail::parse_port(uc.port, port)) {
      cli_ = detail::make_unique<detail::InvalidClientImpl>();
      return;
    }

    if (is_ssl) {
#ifdef CPPHTTPLIB_SSL_ENABLED
      cli_ = detail::make_unique<SSLClient>(host, port, client_cert_path,
                                            client_key_path);
      is_ssl_ = is_ssl;
#endif
    } else {
      cli_ = detail::make_unique<ClientImpl>(host, port, client_cert_path,
                                             client_key_path);
    }
  } else if (scheme_host_port.compare(0, 2, "//") == 0 ||
             scheme_host_port.find("://") < scheme_host_port.find('/')) {

    cli_ = detail::make_unique<detail::InvalidClientImpl>();
  } else {

    cli_ = detail::make_unique<ClientImpl>(scheme_host_port, 80,
                                           client_cert_path, client_key_path);
  }
}

inline Client::Client(const std::string &host, int port)
    : Client(host, port, std::string(), std::string()) {}

inline Client::Client(const std::string &host, int port,
                      const std::string &client_cert_path,
                      const std::string &client_key_path)
    : cli_(detail::make_unique<ClientImpl>(host, port, client_cert_path,
                                           client_key_path)) {}

inline Client::~Client() = default;

inline bool Client::is_valid() const {
  return cli_ != nullptr && cli_->is_valid();
}

inline Result Client::Get(const std::string &path, const Headers &headers,
                          ContentReceiver content_receiver,
                          ProgressHandler progress) {
  return cli_->Get(path, headers, std::move(content_receiver),
                   std::move(progress));
}

inline bool Client::send(Request &req, Response &res, Error &error) {
  return cli_->send(req, res, error);
}

inline Result Client::send(const Request &req) { return cli_->send(req); }

inline void Client::stop() { cli_->stop(); }

inline std::string Client::host() const { return cli_->host(); }

inline int Client::port() const { return cli_->port(); }

inline size_t Client::is_socket_open() const { return cli_->is_socket_open(); }

inline socket_t Client::socket() const { return cli_->socket(); }

inline void
Client::set_hostname_addr_map(std::map<std::string, std::string> addr_map) {
  cli_->set_direct_hostname_addr_map(std::move(addr_map));
}

inline void Client::set_direct_hostname_addr_map(
    std::map<std::string, std::string> addr_map) {
  cli_->set_direct_hostname_addr_map(std::move(addr_map));
}

inline void Client::set_tunnel_hostname_addr_map(
    std::map<std::string, std::string> addr_map) {
  cli_->set_tunnel_hostname_addr_map(std::move(addr_map));
}

inline void Client::set_default_headers(Headers headers) {
  cli_->set_default_headers(std::move(headers));
}

inline void Client::set_header_writer(
    std::function<ssize_t(Stream &, Headers &)> const &writer) {
  cli_->set_header_writer(writer);
}

inline void Client::set_address_family(int family) {
  cli_->set_address_family(family);
}

inline void Client::set_tcp_nodelay(bool on) { cli_->set_tcp_nodelay(on); }

inline void Client::set_socket_options(SocketOptions socket_options) {
  cli_->set_socket_options(std::move(socket_options));
}

inline void Client::set_connection_timeout(time_t sec, time_t usec) {
  cli_->set_connection_timeout(sec, usec);
}

inline void Client::set_read_timeout(time_t sec, time_t usec) {
  cli_->set_read_timeout(sec, usec);
}

inline void Client::set_write_timeout(time_t sec, time_t usec) {
  cli_->set_write_timeout(sec, usec);
}

inline void Client::set_basic_auth(const std::string &username,
                                   const std::string &password) {
  cli_->set_basic_auth(username, password);
}
inline void Client::set_bearer_token_auth(const std::string &token) {
  cli_->set_bearer_token_auth(token);
}

inline void Client::set_keep_alive(bool on) { cli_->set_keep_alive(on); }
inline void Client::set_follow_location(bool on) {
  cli_->set_follow_location(on);
}

inline void Client::set_path_encode(bool on) { cli_->set_path_encode(on); }

inline void Client::set_compress(bool on) { cli_->set_compress(on); }

inline void Client::set_decompress(bool on) { cli_->set_decompress(on); }

inline void Client::set_payload_max_length(size_t length) {
  cli_->set_payload_max_length(length);
}

inline void Client::set_interface(const std::string &intf) {
  cli_->set_interface(intf);
}

inline void Client::set_proxy(const std::string &host, int port) {
  cli_->set_proxy(host, port);
}
inline void Client::set_proxy_basic_auth(const std::string &username,
                                         const std::string &password) {
  cli_->set_proxy_basic_auth(username, password);
}
inline void Client::set_proxy_bearer_token_auth(const std::string &token) {
  cli_->set_proxy_bearer_token_auth(token);
}
inline void Client::set_no_proxy(const std::vector<std::string> &patterns) {
  cli_->set_no_proxy(patterns);
}

inline void Client::set_logger(Logger logger) {
  cli_->set_logger(std::move(logger));
}

inline void Client::set_error_logger(ErrorLogger error_logger) {
  cli_->set_error_logger(std::move(error_logger));
}

#ifdef CPPHTTPLIB_SSL_ENABLED

inline SSLClient::~SSLClient() {

  shutdown_ssl_impl(socket_, true);
  if (ctx_) {
    tls::free_context(ctx_);
    ctx_ = nullptr;
  }
}

inline bool SSLClient::is_valid() const { return ctx_ != nullptr; }

inline void SSLClient::shutdown_ssl(Socket &socket, bool shutdown_gracefully) {
  shutdown_ssl_impl(socket, shutdown_gracefully);
}

inline void SSLClient::shutdown_ssl_impl(Socket &socket,
                                         bool shutdown_gracefully) {
  if (socket.sock == INVALID_SOCKET) {
    assert(socket.ssl == nullptr);
    return;
  }
  if (socket.ssl) {
    tls::shutdown(socket.ssl, shutdown_gracefully);
    {
      std::lock_guard<std::mutex> guard(ctx_mutex_);
      tls::free_session(socket.ssl);
    }
    socket.ssl = nullptr;
  }
  assert(socket.ssl == nullptr);
}

inline bool SSLClient::process_socket(
    const Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    std::function<bool(Stream &strm)> callback) {
  assert(socket.ssl);
  return detail::process_client_socket_ssl(
      socket.ssl, socket.sock, read_timeout_sec_, read_timeout_usec_,
      write_timeout_sec_, write_timeout_usec_, max_timeout_msec_, start_time,
      [&](detail::SSLSocketStream &strm) {
        auto ret = callback(strm);

        const auto &tls_error = strm.tls_error();
        if (!ret && tls_error.code != tls::ErrorCode::Success) {
          last_ssl_error_ = static_cast<int>(tls_error.code);
          last_backend_error_ = tls_error.backend_code;
        }
        return ret;
      });
}

inline bool SSLClient::is_ssl() const { return true; }

inline bool SSLClient::create_and_connect_socket(Socket &socket, Error &error) {
  if (!is_valid()) {
    error = Error::SSLConnection;
    return false;
  }
  return ClientImpl::create_and_connect_socket(socket, error);
}

inline bool SSLClient::setup_proxy_connection(
    Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) {
  if (!is_proxy_enabled_for_host(host_)) {
    return true;
  }

  if (!connect_with_proxy(socket, start_time, res, success, error)) {
    return false;
  }

  if (!initialize_ssl(socket, error)) {
    shutdown_socket(socket);
    close_socket(socket);
    success = false;
    return false;
  }

  return true;
}

inline bool SSLClient::connect_with_proxy(
    Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) {
  success = true;
  auto connect_target =
      detail::make_connect_request_target(tunnel_addr_map_, host_, port_);
  auto retargeted = connect_target !=
                    detail::make_host_and_port_string_always_port(host_, port_);
  Response proxy_res;
  if (!detail::process_client_socket(
          socket.sock, read_timeout_sec_, read_timeout_usec_,
          write_timeout_sec_, write_timeout_usec_, max_timeout_msec_,
          start_time, [&](Stream &strm) {
            strm.set_read_interrupt(stop_interrupt());
            Request req2;
            req2.method = "CONNECT";
            req2.path = connect_target;
            if (retargeted) {
              req2.set_header("Host", connect_target);
            }
            if (max_timeout_msec_ > 0) {
              req2.start_time_ = std::chrono::steady_clock::now();
            }
            return process_request(strm, req2, proxy_res, false, error);
          })) {

    shutdown_ssl(socket, true);
    shutdown_socket(socket);
    close_socket(socket);
    success = false;
    return false;
  }

  if (proxy_res.status == StatusCode::ProxyAuthenticationRequired_407) {
    if (!proxy_digest_auth_username_.empty() &&
        !proxy_digest_auth_password_.empty()) {
      std::map<std::string, std::string> auth;
      if (detail::parse_www_authenticate(proxy_res, auth, true)) {

        shutdown_ssl(socket, true);
        shutdown_socket(socket);
        close_socket(socket);

        if (!ensure_socket_connection(socket, error)) {
          success = false;
          return false;
        }

        proxy_res = Response();
        if (!detail::process_client_socket(
                socket.sock, read_timeout_sec_, read_timeout_usec_,
                write_timeout_sec_, write_timeout_usec_, max_timeout_msec_,
                start_time, [&](Stream &strm) {
                  strm.set_read_interrupt(stop_interrupt());
                  Request req3;
                  req3.method = "CONNECT";
                  req3.path = connect_target;
                  if (retargeted) {
                    req3.set_header("Host", connect_target);
                  }
                  req3.headers.insert(detail::make_digest_authentication_header(
                      req3, make_request_target(req3), auth, 1,
                      detail::random_string(10), proxy_digest_auth_username_,
                      proxy_digest_auth_password_, true));
                  if (max_timeout_msec_ > 0) {
                    req3.start_time_ = std::chrono::steady_clock::now();
                  }
                  return process_request(strm, req3, proxy_res, false, error);
                })) {

          shutdown_ssl(socket, true);
          shutdown_socket(socket);
          close_socket(socket);
          success = false;
          return false;
        }
      }
    }
  }

  if (proxy_res.status != StatusCode::OK_200) {
    error = Error::ProxyConnection;
    if (proxy_res.status == StatusCode::ProxyAuthenticationRequired_407) {
      res = std::move(proxy_res);
    } else {
      success = false;
    }

    shutdown_ssl(socket, true);
    shutdown_socket(socket);
    close_socket(socket);
    return false;
  }

  return true;
}

inline bool SSLClient::ensure_socket_connection(Socket &socket, Error &error) {
  if (!ClientImpl::ensure_socket_connection(socket, error)) {
    return false;
  }

  if (is_proxy_enabled_for_host(host_)) {
    return true;
  }

  if (!initialize_ssl(socket, error)) {
    shutdown_socket(socket);
    close_socket(socket);
    return false;
  }

  return true;
}

inline SSLClient::SSLClient(const std::string &host)
    : SSLClient(host, 443, std::string(), std::string()) {}

inline SSLClient::SSLClient(const std::string &host, int port)
    : SSLClient(host, port, std::string(), std::string()) {}

inline void SSLClient::init_ctx() {
  ctx_ = tls::create_client_context();
  if (ctx_) {
    tls::set_min_version(ctx_, tls::Version::TLS1_2);
  }
}

inline void SSLClient::reset_ctx_on_error() {
  last_backend_error_ = tls::get_error();
  tls::free_context(ctx_);
  ctx_ = nullptr;
}

inline SSLClient::SSLClient(const std::string &host, int port,
                            const std::string &client_cert_path,
                            const std::string &client_key_path,
                            const std::string &private_key_password)
    : ClientImpl(host, port, client_cert_path, client_key_path) {
  init_ctx();
  if (!ctx_) {
    return;
  }

  if (!client_cert_path.empty() && !client_key_path.empty()) {
    const char *password =
        private_key_password.empty() ? nullptr : private_key_password.c_str();
    if (!tls::set_client_cert_file(ctx_, client_cert_path.c_str(),
                                   client_key_path.c_str(), password)) {
      reset_ctx_on_error();
    }
  }
}

inline SSLClient::SSLClient(const std::string &host, int port,
                            const PemMemory &pem)
    : ClientImpl(host, port) {
  init_ctx();
  if (!ctx_) {
    return;
  }

  if (pem.cert_pem && pem.key_pem) {
    std::string cert_buf, key_buf;
    if (!tls::set_client_cert_pem(
            ctx_, detail::pem_c_str(pem.cert_pem, pem.cert_pem_len, cert_buf),
            detail::pem_c_str(pem.key_pem, pem.key_pem_len, key_buf),
            pem.private_key_password)) {
      reset_ctx_on_error();
    }
  }
}

inline void SSLClient::set_ca_cert_store(tls::ca_store_t ca_cert_store) {
  if (ca_cert_store && ctx_) {

    tls::set_ca_store(ctx_, ca_cert_store);
    ca_cert_store_set_ = true;
  } else if (ca_cert_store) {
    tls::free_ca_store(ca_cert_store);
  }
  custom_ca_loaded_ = true;
  tls_settings_changed();
}

inline void
SSLClient::set_server_certificate_verifier(tls::VerifyCallback verifier) {
  if (!ctx_) {
    return;
  }
  server_certificate_verifier_ = verifier;
  {

    std::lock_guard<std::mutex> guard(ctx_mutex_);
    tls::set_verify_callback(ctx_, std::move(verifier));
  }
  tls_settings_changed();
}

inline void SSLClient::set_session_verifier(
    std::function<SSLVerifierResponse(tls::session_t)> verifier) {
  session_verifier_ = std::move(verifier);
  tls_settings_changed();
}

inline void SSLClient::load_ca_cert_store(const char *ca_cert,
                                          std::size_t size) {
  if (ctx_ && ca_cert && size > 0) {

    if (!ca_cert_pem_.empty() && ca_cert_pem_.back() != '\n') {
      ca_cert_pem_ += '\n';
    }
    ca_cert_pem_.append(ca_cert, size);
    tls::load_ca_pem(ctx_, ca_cert, size);
  }
  custom_ca_loaded_ = true;
  tls_settings_changed();
}

inline bool SSLClient::load_certs() {
  auto ret = true;

  std::call_once(initialize_cert_, [&]() {
    std::lock_guard<std::mutex> guard(ctx_mutex_);

    ret = detail::load_client_ca_config(ctx_, ca_cert_file_path_,
                                        ca_cert_dir_path_, custom_ca_loaded_,
                                        system_ca_mode_, last_backend_error_);
  });

  return ret;
}

inline bool SSLClient::initialize_ssl(Socket &socket, Error &error) {

  if (server_certificate_verification_) {
    if (!load_certs()) {
      error = Error::SSLLoadingCerts;
      return false;
    }
  }

  detail::ClientTlsSessionOptions options;
  options.server_hostname_verification = server_hostname_verification_;
  options.session_verifier = session_verifier_;
  options.interrupted = stop_interrupt();
  options.ctx_mutex = &ctx_mutex_;

  tls::session_t session = nullptr;

  bool success = false;
  auto session_guard = detail::scope_exit([&] {
    if (!success) {
      tls::free_session(session);
    }
  });

  detail::ClientTlsSessionError tls_error;
  if (!detail::setup_client_tls_session(
          host_, ctx_, session, socket.sock, server_certificate_verification_,
          connection_timeout_sec_, connection_timeout_usec_, &tls_error,
          options)) {
    error = tls_error.error;
    last_ssl_error_ = tls_error.ssl_error;
    last_backend_error_ = tls_error.backend_error;
    return false;
  }

  success = true;
  socket.ssl = session;
  return true;
}

inline void Client::set_digest_auth(const std::string &username,
                                    const std::string &password) {
  cli_->set_digest_auth(username, password);
}

inline void Client::set_proxy_digest_auth(const std::string &username,
                                          const std::string &password) {
  cli_->set_proxy_digest_auth(username, password);
}

inline void Client::enable_server_certificate_verification(bool enabled) {
  cli_->enable_server_certificate_verification(enabled);
}

inline void Client::enable_server_hostname_verification(bool enabled) {
  cli_->enable_server_hostname_verification(enabled);
}

inline void Client::enable_system_ca(bool enabled) {
  cli_->enable_system_ca(enabled);
}

inline void Client::set_ca_cert_path(const std::string &ca_cert_file_path,
                                     const std::string &ca_cert_dir_path) {
  cli_->set_ca_cert_path(ca_cert_file_path, ca_cert_dir_path);
}

inline void Client::set_ca_cert_store(tls::ca_store_t ca_cert_store) {
  if (is_ssl_) {
    static_cast<SSLClient &>(*cli_).set_ca_cert_store(ca_cert_store);
  } else if (ca_cert_store) {
    tls::free_ca_store(ca_cert_store);
  }
}

inline void Client::load_ca_cert_store(const char *ca_cert, std::size_t size) {
  if (is_ssl_) {

    static_cast<SSLClient &>(*cli_).load_ca_cert_store(ca_cert, size);
  }
}

inline void
Client::set_server_certificate_verifier(tls::VerifyCallback verifier) {
  if (is_ssl_) {
    static_cast<SSLClient &>(*cli_).set_server_certificate_verifier(
        std::move(verifier));
  }
}

inline void Client::set_session_verifier(
    std::function<SSLVerifierResponse(tls::session_t)> verifier) {
  if (is_ssl_) {
    static_cast<SSLClient &>(*cli_).set_session_verifier(std::move(verifier));
  }
}

inline tls::ctx_t Client::tls_context() const {
  if (is_ssl_) {
    return static_cast<SSLClient &>(*cli_).tls_context();
  }
  return nullptr;
}

#endif

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

inline PeerCert get_peer_cert_from_session(const_session_t session) {
  return PeerCert(get_peer_cert(session));
}

inline bool is_peer_closed(session_t session, socket_t sock) {
  TlsError err;
  return is_peer_closed(session, sock, err);
}

namespace impl {

inline std::mutex &verify_callback_mutex() {
  static std::mutex mutex;
  return mutex;
}

inline bool run_verify_callback(const VerifyCallback &callback,
                                const VerifyContext &ctx) {
#ifdef CPPHTTPLIB_NO_EXCEPTIONS
  return callback(ctx);
#else
  try {
    return callback(ctx);
  } catch (...) {
    return false;
  }
#endif
}

inline bool is_ipv4_address(const std::string &str) {
  int dots = 0;
  for (char c : str) {
    if (c == '.') {
      dots++;
    } else if (!detail::is_ascii_digit(c)) {
      return false;
    }
  }
  return dots == 3;
}

inline bool parse_ipv4(const std::string &str, unsigned char *out) {
  const char *p = str.c_str();
  for (int i = 0; i < 4; i++) {
    if (i > 0) {
      if (*p != '.') {
        return false;
      }
      p++;
    }
    int val = 0;
    int digits = 0;
    while (detail::is_ascii_digit(*p)) {
      val = val * 10 + (*p - '0');
      if (val > 255) {
        return false;
      }
      p++;
      digits++;
    }
    if (digits == 0) {
      return false;
    }

    if (digits > 1 && *(p - digits) == '0') {
      return false;
    }
    out[i] = static_cast<unsigned char>(val);
  }
  return *p == '\0';
}

inline size_t parse_ip_address(const std::string &str, unsigned char *out) {
  if (is_ipv4_address(str)) {
    return parse_ipv4(str, out) ? 4 : 0;
  }
  struct in6_addr addr6 = {};
  if (inet_pton(AF_INET6, str.c_str(), &addr6) == 1) {
    memcpy(out, &addr6, 16);
    return 16;
  }
  return 0;
}

#if !defined(_WIN32) && !(defined(__APPLE__) &&                                \
                          defined(CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN))

inline const char **system_ca_paths() {
  static const char *paths[] = {"/etc/ssl/certs/ca-certificates.crt",
                                "/etc/pki/tls/certs/ca-bundle.crt",
                                "/etc/ssl/ca-bundle.pem",
                                "/etc/pki/tls/cacert.pem",
                                "/etc/ssl/cert.pem",
                                nullptr};
  return paths;
}

inline const char **system_ca_dirs() {
  static const char *dirs[] = {"/etc/ssl/certs", "/etc/pki/tls/certs",
                               "/usr/share/ca-certificates", nullptr};
  return dirs;
}
#endif

} // namespace impl

inline bool set_client_ca_file(ctx_t ctx, const char *ca_file,
                               const char *ca_dir) {
  if (!ctx) {
    return false;
  }

  bool success = true;
  if (ca_file && *ca_file) {
    if (!load_ca_file(ctx, ca_file)) {
      success = false;
    }
  }
  if (ca_dir && *ca_dir) {
    if (!load_ca_dir(ctx, ca_dir)) {
      success = false;
    }
  }

  if (ca_file && *ca_file) {
    auto list = SSL_load_client_CA_file(ca_file);
    if (list) {
      SSL_CTX_set_client_CA_list(static_cast<SSL_CTX *>(ctx), list);
    }
  }

  return success;
}

inline bool set_server_cert_pem(ctx_t ctx, const char *cert, const char *key,
                                const char *password) {
  return set_client_cert_pem(ctx, cert, key, password);
}

inline bool set_server_cert_file(ctx_t ctx, const char *cert_path,
                                 const char *key_path, const char *password) {
  return set_client_cert_file(ctx, cert_path, key_path, password);
}

inline PeerCert::PeerCert() = default;

inline PeerCert::PeerCert(cert_t cert) : cert_(cert) {}

inline PeerCert::PeerCert(PeerCert &&other) noexcept : cert_(other.cert_) {
  other.cert_ = nullptr;
}

inline PeerCert &PeerCert::operator=(PeerCert &&other) noexcept {
  if (this != &other) {
    if (cert_) {
      free_cert(cert_);
    }
    cert_ = other.cert_;
    other.cert_ = nullptr;
  }
  return *this;
}

inline PeerCert::~PeerCert() {
  if (cert_) {
    free_cert(cert_);
  }
}

inline PeerCert::operator bool() const { return cert_ != nullptr; }

inline std::string PeerCert::subject_cn() const {
  return cert_ ? get_cert_subject_cn(cert_) : std::string();
}

inline std::string PeerCert::issuer_name() const {
  return cert_ ? get_cert_issuer_name(cert_) : std::string();
}

inline bool PeerCert::check_hostname(const char *hostname) const {
  return cert_ ? verify_hostname(cert_, hostname) : false;
}

inline std::vector<SanEntry> PeerCert::sans() const {
  std::vector<SanEntry> result;
  if (cert_) {
    get_cert_sans(cert_, result);
  }
  return result;
}

inline bool PeerCert::validity(time_t &not_before, time_t &not_after) const {
  return cert_ ? get_cert_validity(cert_, not_before, not_after) : false;
}

inline std::string PeerCert::serial() const {
  return cert_ ? get_cert_serial(cert_) : std::string();
}

inline std::string VerifyContext::subject_cn() const {
  return cert ? get_cert_subject_cn(cert) : std::string();
}

inline std::string VerifyContext::issuer_name() const {
  return cert ? get_cert_issuer_name(cert) : std::string();
}

inline bool VerifyContext::check_hostname(const char *hostname) const {
  return cert ? verify_hostname(cert, hostname) : false;
}

inline std::vector<SanEntry> VerifyContext::sans() const {
  std::vector<SanEntry> result;
  if (cert) {
    get_cert_sans(cert, result);
  }
  return result;
}

inline bool VerifyContext::validity(time_t &not_before,
                                    time_t &not_after) const {
  return cert ? get_cert_validity(cert, not_before, not_after) : false;
}

inline std::string VerifyContext::serial() const {
  return cert ? get_cert_serial(cert) : std::string();
}

inline std::string TlsError::verify_error_to_string(long error_code) {
  return verify_error_string(error_code);
}

} // namespace tls

inline tls::PeerCert Request::peer_cert() const {
  return tls::get_peer_cert_from_session(ssl);
}

inline std::string Request::sni() const {
  if (!ssl) {
    return std::string();
  }
  const char *s = tls::get_sni(ssl);
  return s ? std::string(s) : std::string();
}

#endif

namespace tls {

namespace impl {

inline ErrorCode map_ssl_error(int ssl_error, int &out_errno) {
  switch (ssl_error) {
  case SSL_ERROR_NONE:
    return ErrorCode::Success;
  case SSL_ERROR_WANT_READ:
    return ErrorCode::WantRead;
  case SSL_ERROR_WANT_WRITE:
    return ErrorCode::WantWrite;
  case SSL_ERROR_ZERO_RETURN:
    return ErrorCode::PeerClosed;
  case SSL_ERROR_SYSCALL:
    out_errno = errno;
    return ErrorCode::SyscallError;
  case SSL_ERROR_SSL:
  default:
    return ErrorCode::Fatal;
  }
}

inline void fill_connect_error(SSL *ssl, int ret, TlsError &err) {
  auto ssl_err = SSL_get_error(ssl, ret);
  auto error = ERR_get_error();
  err.code = map_ssl_error(ssl_err, err.sys_errno);
  err.backend_code = error;
  if (ssl_err != SSL_ERROR_SSL || ERR_GET_LIB(error) != ERR_LIB_SSL ||
      ERR_GET_REASON(error) != SSL_R_CERTIFICATE_VERIFY_FAILED) {
    return;
  }

  auto verify_result = SSL_get_verify_result(ssl);
  if (verify_result == X509_V_OK || verify_result == X509_V_ERR_UNSPECIFIED) {
    return;
  }
  err.code = verify_result == X509_V_ERR_HOSTNAME_MISMATCH
                 ? ErrorCode::HostnameMismatch
                 : ErrorCode::CertVerifyFailed;
  err.backend_code = static_cast<uint64_t>(verify_result);
}

inline STACK_OF(X509_NAME) *
    create_client_ca_list_from_pem(const char *ca_pem) {
  if (!ca_pem) {
    return nullptr;
  }

  auto ca_list = sk_X509_NAME_new_null();
  if (!ca_list) {
    return nullptr;
  }

  BIO *bio = BIO_new_mem_buf(ca_pem, -1);
  if (!bio) {
    sk_X509_NAME_pop_free(ca_list, X509_NAME_free);
    return nullptr;
  }

  X509 *cert = nullptr;
  while ((cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) !=
         nullptr) {
    const X509_NAME *name = X509_get_subject_name(cert);
    if (name) {
      sk_X509_NAME_push(ca_list, X509_NAME_dup(const_cast<X509_NAME *>(name)));
    }
    X509_free(cert);
  }
  BIO_free(bio);

  return ca_list;
}

inline std::string x509_name_to_string(const X509_NAME *name) {
  auto str = X509_NAME_oneline(name, nullptr, 0);
  if (!str) {
    return std::string();
  }
  auto se = detail::scope_exit([&] { OPENSSL_free(str); });
  return std::string(str);
}

inline void free_verify_callback(void *, void *ptr, CRYPTO_EX_DATA *, int, long,
                                 void *) {
  delete static_cast<std::shared_ptr<VerifyCallback> *>(ptr);
}

inline int verify_callback_index() {
  static const auto index = SSL_CTX_get_ex_new_index(
      0, nullptr, nullptr, nullptr, free_verify_callback);
  return index;
}

inline int openssl_verify_callback(int preverify_ok, X509_STORE_CTX *ctx) {

  auto ssl = static_cast<SSL *>(
      X509_STORE_CTX_get_ex_data(ctx, SSL_get_ex_data_X509_STORE_CTX_idx()));
  if (!ssl) {
    return preverify_ok;
  }

  std::shared_ptr<VerifyCallback> callback;
  {
    std::lock_guard<std::mutex> guard(verify_callback_mutex());
    auto stored = static_cast<std::shared_ptr<VerifyCallback> *>(
        SSL_CTX_get_ex_data(SSL_get_SSL_CTX(ssl), verify_callback_index()));
    if (stored) {
      callback = *stored;
    }
  }
  if (!callback) {
    return preverify_ok;
  }

  auto cert = X509_STORE_CTX_get_current_cert(ctx);
  int depth = X509_STORE_CTX_get_error_depth(ctx);
  int error = X509_STORE_CTX_get_error(ctx);

  VerifyContext verify_ctx;
  verify_ctx.session = static_cast<session_t>(ssl);
  verify_ctx.cert = static_cast<cert_t>(cert);
  verify_ctx.depth = depth;
  verify_ctx.preverify_ok = (preverify_ok != 0);
  verify_ctx.error_code = error;
  verify_ctx.error_string =
      (error != X509_V_OK) ? X509_verify_cert_error_string(error) : nullptr;

  auto accepted = run_verify_callback(*callback, verify_ctx);

  if (!SSL_is_server(ssl) &&
      (SSL_get_verify_mode(ssl) & SSL_VERIFY_FAIL_IF_NO_PEER_CERT)) {
    accepted = accepted && preverify_ok;
  }
  return accepted ? 1 : 0;
}

inline void apply_verify_mode(SSL_CTX *ssl_ctx, bool require) {
  auto has_callback =
      SSL_CTX_get_ex_data(ssl_ctx, verify_callback_index()) != nullptr;
  auto mode = require ? (SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT)
                      : (has_callback ? SSL_VERIFY_PEER : SSL_VERIFY_NONE);
  SSL_CTX_set_verify(ssl_ctx, mode,
                     has_callback ? openssl_verify_callback : nullptr);
}

#if !defined(OPENSSL_IS_BORINGSSL) && !defined(LIBRESSL_VERSION_NUMBER) &&     \
    OPENSSL_VERSION_NUMBER >= 0x30300000L
#define CPPHTTPLIB_HAS_X509_STORE_GET1_OBJECTS
#endif

inline STACK_OF(X509_OBJECT) * get_store_objects(X509_STORE *store) {
#ifdef CPPHTTPLIB_HAS_X509_STORE_GET1_OBJECTS
  return X509_STORE_get1_objects(store);
#else
  return X509_STORE_get0_objects(store);
#endif
}

inline void release_store_objects(STACK_OF(X509_OBJECT) * objs) {
#ifdef CPPHTTPLIB_HAS_X509_STORE_GET1_OBJECTS
  sk_X509_OBJECT_pop_free(objs, X509_OBJECT_free);
#else
  (void)objs;
#endif
}

} // namespace impl

inline ctx_t create_client_context() {
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  if (ctx) {

    SSL_CTX_clear_mode(ctx, SSL_MODE_AUTO_RETRY);

    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
  }
  return static_cast<ctx_t>(ctx);
}

inline void free_context(ctx_t ctx) {
  if (ctx) {
    SSL_CTX_free(static_cast<SSL_CTX *>(ctx));
  }
}

inline bool set_min_version(ctx_t ctx, Version version) {
  if (!ctx)
    return false;
  return SSL_CTX_set_min_proto_version(static_cast<SSL_CTX *>(ctx),
                                       static_cast<uint16_t>(version)) == 1;
}

inline bool load_ca_pem(ctx_t ctx, const char *pem, size_t len) {
  if (!ctx || !pem || len == 0)
    return false;

  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);
  auto store = SSL_CTX_get_cert_store(ssl_ctx);
  if (!store)
    return false;

  auto bio = BIO_new_mem_buf(pem, static_cast<int>(len));
  if (!bio)
    return false;

  bool ok = true;
  X509 *cert = nullptr;
  while ((cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) !=
         nullptr) {
    if (X509_STORE_add_cert(store, cert) != 1) {

      auto err = ERR_peek_last_error();
      if (ERR_GET_REASON(err) != X509_R_CERT_ALREADY_IN_HASH_TABLE) {
        ok = false;
      }
    }
    X509_free(cert);
    if (!ok)
      break;
  }
  BIO_free(bio);

  ERR_clear_error();
  return ok;
}

inline bool load_ca_file(ctx_t ctx, const char *file_path) {
  if (!ctx || !file_path)
    return false;
  return SSL_CTX_load_verify_locations(static_cast<SSL_CTX *>(ctx), file_path,
                                       nullptr) == 1;
}

inline bool load_ca_dir(ctx_t ctx, const char *dir_path) {
  if (!ctx || !dir_path)
    return false;
  return SSL_CTX_load_verify_locations(static_cast<SSL_CTX *>(ctx), nullptr,
                                       dir_path) == 1;
}

inline bool load_system_certs(ctx_t ctx) {
  if (!ctx)
    return false;
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  return SSL_CTX_set_default_verify_paths(ssl_ctx) == 1;
}

inline bool set_client_cert_pem(ctx_t ctx, const char *cert, const char *key,
                                const char *password) {
  if (!ctx || !cert || !key)
    return false;

  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto cert_bio = BIO_new_mem_buf(cert, -1);
  if (!cert_bio)
    return false;

  auto x509 = PEM_read_bio_X509(cert_bio, nullptr, nullptr, nullptr);
  BIO_free(cert_bio);
  if (!x509)
    return false;

  auto cert_ok = SSL_CTX_use_certificate(ssl_ctx, x509) == 1;
  X509_free(x509);
  if (!cert_ok)
    return false;

  auto key_bio = BIO_new_mem_buf(key, -1);
  if (!key_bio)
    return false;

  auto pkey = PEM_read_bio_PrivateKey(key_bio, nullptr, nullptr,
                                      password ? const_cast<char *>(password)
                                               : nullptr);
  BIO_free(key_bio);
  if (!pkey)
    return false;

  auto key_ok = SSL_CTX_use_PrivateKey(ssl_ctx, pkey) == 1;
  EVP_PKEY_free(pkey);

  return key_ok && SSL_CTX_check_private_key(ssl_ctx) == 1;
}

inline bool set_client_cert_file(ctx_t ctx, const char *cert_path,
                                 const char *key_path, const char *password) {
  if (!ctx || !cert_path || !key_path)
    return false;

  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  if (password && password[0] != '\0') {
    SSL_CTX_set_default_passwd_cb_userdata(
        ssl_ctx, reinterpret_cast<void *>(const_cast<char *>(password)));
  }

  return SSL_CTX_use_certificate_chain_file(ssl_ctx, cert_path) == 1 &&
         SSL_CTX_use_PrivateKey_file(ssl_ctx, key_path, SSL_FILETYPE_PEM) == 1;
}

inline ctx_t create_server_context() {
  SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
  if (ctx) {

    SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION |
                                 SSL_OP_NO_SESSION_RESUMPTION_ON_RENEGOTIATION |
                                 SSL_OP_NO_RENEGOTIATION);
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);

    static const unsigned char sid_ctx[] = "cpp-httplib";
    SSL_CTX_set_session_id_context(ctx, sid_ctx, sizeof(sid_ctx) - 1);
  }
  return static_cast<ctx_t>(ctx);
}

inline void set_verify_client(ctx_t ctx, bool require) {
  if (!ctx)
    return;
  impl::apply_verify_mode(static_cast<SSL_CTX *>(ctx), require);
}

inline session_t create_session(ctx_t ctx, socket_t sock) {
  if (!ctx || sock == INVALID_SOCKET)
    return nullptr;

  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);
  SSL *ssl = SSL_new(ssl_ctx);
  if (!ssl)
    return nullptr;

  SSL_clear_mode(ssl, SSL_MODE_AUTO_RETRY);

  auto bio = BIO_new_socket(static_cast<int>(sock), BIO_NOCLOSE);
  if (!bio) {
    SSL_free(ssl);
    return nullptr;
  }

  SSL_set_bio(ssl, bio, bio);
  return static_cast<session_t>(ssl);
}

inline void free_session(session_t session) {
  if (session) {
    SSL_free(static_cast<SSL *>(session));
  }
}

inline bool set_sni(session_t session, const char *hostname,
                    bool verify_hostname) {
  if (!session || !hostname)
    return false;

  auto ssl = static_cast<SSL *>(session);

  if (verify_hostname) {
    auto param = SSL_get0_param(ssl);
    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    if (X509_VERIFY_PARAM_set1_host(param, hostname, strlen(hostname)) != 1) {
      return false;
    }
  }

#if defined(OPENSSL_IS_BORINGSSL)
  return SSL_set_tlsext_host_name(ssl, hostname) == 1;
#else

  return SSL_ctrl(ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name,
                  static_cast<void *>(const_cast<char *>(hostname))) == 1;
#endif
}

inline TlsError connect(session_t session) {
  if (!session) {
    return TlsError();
  }

  auto ssl = static_cast<SSL *>(session);
  auto ret = SSL_connect(ssl);

  TlsError err;
  if (ret == 1) {
    err.code = ErrorCode::Success;
  } else {
    impl::fill_connect_error(ssl, ret, err);
  }
  return err;
}

inline TlsError accept(session_t session) {
  if (!session) {
    return TlsError();
  }

  auto ssl = static_cast<SSL *>(session);
  auto ret = SSL_accept(ssl);

  TlsError err;
  if (ret == 1) {
    err.code = ErrorCode::Success;
  } else {
    auto ssl_err = SSL_get_error(ssl, ret);
    err.code = impl::map_ssl_error(ssl_err, err.sys_errno);
    err.backend_code = ERR_get_error();
  }
  return err;
}

inline bool connect_nonblocking(session_t session, socket_t sock,
                                time_t timeout_sec, time_t timeout_usec,
                                TlsError *err,
                                const std::function<bool()> &interrupted) {
  if (!session) {
    if (err) {
      err->code = ErrorCode::Fatal;
    }
    return false;
  }

  auto ssl = static_cast<SSL *>(session);
  auto bio = SSL_get_rbio(ssl);

  detail::set_nonblocking(sock, true);
  if (bio) {
    BIO_set_nbio(bio, 1);
  }

  auto cleanup = detail::scope_exit([&]() {
    if (bio) {
      BIO_set_nbio(bio, 0);
    }
    detail::set_nonblocking(sock, false);
  });

  auto deadline = detail::deadline_after(timeout_sec, timeout_usec);
  auto res = 0;
  while ((res = SSL_connect(ssl)) != 1) {
    auto ssl_err = SSL_get_error(ssl, res);
    switch (ssl_err) {
    case SSL_ERROR_WANT_READ:
      if (detail::select_until(sock, POLLIN, deadline, interrupted) > 0) {
        continue;
      }
      break;
    case SSL_ERROR_WANT_WRITE:
      if (detail::select_until(sock, POLLOUT, deadline, interrupted) > 0) {
        continue;
      }
      break;
    default:
      break;
    }
    if (err) {
      impl::fill_connect_error(ssl, res, *err);
    }
    return false;
  }
  if (err) {
    err->code = ErrorCode::Success;
  }
  return true;
}

inline bool accept_nonblocking(session_t session, socket_t sock,
                               time_t timeout_sec, time_t timeout_usec,
                               TlsError *err,
                               const std::function<bool()> &interrupted) {
  if (!session) {
    if (err) {
      err->code = ErrorCode::Fatal;
    }
    return false;
  }

  auto ssl = static_cast<SSL *>(session);
  auto bio = SSL_get_rbio(ssl);

  detail::set_nonblocking(sock, true);
  if (bio) {
    BIO_set_nbio(bio, 1);
  }

  auto cleanup = detail::scope_exit([&]() {
    if (bio) {
      BIO_set_nbio(bio, 0);
    }
    detail::set_nonblocking(sock, false);
  });

  auto deadline = detail::deadline_after(timeout_sec, timeout_usec);
  auto res = 0;
  while ((res = SSL_accept(ssl)) != 1) {
    auto ssl_err = SSL_get_error(ssl, res);
    switch (ssl_err) {
    case SSL_ERROR_WANT_READ:
      if (detail::select_until(sock, POLLIN, deadline, interrupted) > 0) {
        continue;
      }
      break;
    case SSL_ERROR_WANT_WRITE:
      if (detail::select_until(sock, POLLOUT, deadline, interrupted) > 0) {
        continue;
      }
      break;
    default:
      break;
    }
    if (err) {
      err->code = impl::map_ssl_error(ssl_err, err->sys_errno);
      err->backend_code = ERR_get_error();
    }
    return false;
  }
  if (err) {
    err->code = ErrorCode::Success;
  }
  return true;
}

inline ssize_t read(session_t session, void *buf, size_t len, TlsError &err) {
  if (!session || !buf) {
    err.code = ErrorCode::Fatal;
    return -1;
  }

  auto ssl = static_cast<SSL *>(session);
  constexpr auto max_len =
      static_cast<size_t>((std::numeric_limits<int>::max)());
  if (len > max_len) {
    len = max_len;
  }
  auto ret = SSL_read(ssl, buf, static_cast<int>(len));

  if (ret > 0) {
    err.code = ErrorCode::Success;
    return ret;
  }

  auto ssl_err = SSL_get_error(ssl, ret);
  err.code = impl::map_ssl_error(ssl_err, err.sys_errno);
  if (err.code == ErrorCode::PeerClosed) {
    return 0;
  }
  if (err.code == ErrorCode::Fatal) {
    err.backend_code = ERR_get_error();
  }
  return -1;
}

inline ssize_t write(session_t session, const void *buf, size_t len,
                     TlsError &err) {
  if (!session || !buf) {
    err.code = ErrorCode::Fatal;
    return -1;
  }

  auto ssl = static_cast<SSL *>(session);
  auto ret = SSL_write(ssl, buf, static_cast<int>(len));

  if (ret > 0) {
    err.code = ErrorCode::Success;
    return ret;
  }

  auto ssl_err = SSL_get_error(ssl, ret);
  err.code = impl::map_ssl_error(ssl_err, err.sys_errno);
  if (err.code == ErrorCode::Fatal) {
    err.backend_code = ERR_get_error();
  }
  return -1;
}

inline int pending(const_session_t session) {
  if (!session)
    return 0;
  return SSL_pending(static_cast<SSL *>(const_cast<void *>(session)));
}

inline void shutdown(session_t session, bool graceful) {
  if (!session)
    return;

  auto ssl = static_cast<SSL *>(session);
  if (graceful) {

    SSL_shutdown(ssl);
  }
}

inline bool is_peer_closed(session_t session, socket_t sock, TlsError &err) {
  err = TlsError();
  err.code = ErrorCode::Success;
  if (!session)
    return true;

  detail::set_nonblocking(sock, true);
  auto se = detail::scope_exit([&]() { detail::set_nonblocking(sock, false); });

  auto ssl = static_cast<SSL *>(session);
  char buf;

  ERR_clear_error();
  auto ret = SSL_peek(ssl, &buf, 1);
  if (ret > 0)
    return false;

  auto ssl_err = SSL_get_error(ssl, ret);
  if (ssl_err == SSL_ERROR_SSL) {
    err.code = ErrorCode::Fatal;
    err.backend_code = ERR_get_error();
    return true;
  }
  return ssl_err == SSL_ERROR_ZERO_RETURN;
}

inline cert_t get_peer_cert(const_session_t session) {
  if (!session)
    return nullptr;
  return static_cast<cert_t>(SSL_get1_peer_certificate(
      static_cast<SSL *>(const_cast<void *>(session))));
}

inline size_t get_peer_certs(const_session_t session,
                             std::vector<cert_t> &certs) {
  certs.clear();
  if (!session) {
    return 0;
  }
  auto ssl = static_cast<const SSL *>(session);

  if (SSL_is_server(ssl)) {
    if (auto leaf = get_peer_cert(session)) {
      certs.push_back(leaf);
    }
  }
  if (auto sk = SSL_get_peer_cert_chain(ssl)) {
    auto count = sk_X509_num(sk);
    for (decltype(count) i = 0; i < count; i++) {
      auto x509 = sk_X509_value(sk, i);
      X509_up_ref(x509);
      certs.push_back(static_cast<cert_t>(x509));
    }
  }
  return certs.size();
}

inline void free_cert(cert_t cert) {
  if (cert) {
    X509_free(static_cast<X509 *>(cert));
  }
}

inline bool verify_hostname(cert_t cert, const char *hostname) {
  if (!cert || !hostname)
    return false;

  auto x509 = static_cast<X509 *>(cert);

  if (detail::is_ip_address(hostname)) {
    return X509_check_ip_asc(x509, hostname, 0) == 1;
  }
  return X509_check_host(x509, hostname, strlen(hostname),
                         X509_CHECK_FLAG_NEVER_CHECK_SUBJECT, nullptr) == 1;
}

inline uint64_t hostname_mismatch_code() {
  return static_cast<uint64_t>(X509_V_ERR_HOSTNAME_MISMATCH);
}

inline long get_verify_result(const_session_t session) {
  if (!session)
    return X509_V_ERR_UNSPECIFIED;
  return SSL_get_verify_result(static_cast<SSL *>(const_cast<void *>(session)));
}

inline std::string get_cert_subject_cn(cert_t cert) {
  if (!cert)
    return "";
  auto x509 = static_cast<X509 *>(cert);
  auto subject_name = X509_get_subject_name(x509);
  if (!subject_name)
    return "";

  auto idx = X509_NAME_get_index_by_NID(subject_name, NID_commonName, -1);
  if (idx < 0)
    return "";

  auto entry = X509_NAME_get_entry(subject_name, idx);
  if (!entry)
    return "";

  auto data = X509_NAME_ENTRY_get_data(entry);
  if (!data)
    return "";

  return std::string(
      reinterpret_cast<const char *>(ASN1_STRING_get0_data(data)),
      static_cast<size_t>(ASN1_STRING_length(data)));
}

inline std::string get_cert_issuer_name(cert_t cert) {
  if (!cert)
    return "";
  auto x509 = static_cast<X509 *>(cert);
  auto issuer_name = X509_get_issuer_name(x509);
  if (!issuer_name)
    return "";

  return impl::x509_name_to_string(issuer_name);
}

inline bool get_cert_sans(cert_t cert, std::vector<SanEntry> &sans) {
  sans.clear();
  if (!cert)
    return false;
  auto x509 = static_cast<X509 *>(cert);

  auto names = static_cast<GENERAL_NAMES *>(
      X509_get_ext_d2i(x509, NID_subject_alt_name, nullptr, nullptr));
  if (!names)
    return true;

  auto count = sk_GENERAL_NAME_num(names);
  for (decltype(count) i = 0; i < count; i++) {
    auto gen = sk_GENERAL_NAME_value(names, i);
    if (!gen)
      continue;

    SanEntry entry;
    switch (gen->type) {
    case GEN_DNS:
      entry.type = SanType::DNS;
      if (gen->d.dNSName) {
        entry.value = std::string(
            reinterpret_cast<const char *>(
                ASN1_STRING_get0_data(gen->d.dNSName)),
            static_cast<size_t>(ASN1_STRING_length(gen->d.dNSName)));
      }
      break;
    case GEN_IPADD:
      entry.type = SanType::IP;
      if (gen->d.iPAddress) {
        auto data = ASN1_STRING_get0_data(gen->d.iPAddress);
        auto len = ASN1_STRING_length(gen->d.iPAddress);
        if (len == 4) {

          char buf[INET_ADDRSTRLEN];
          inet_ntop(AF_INET, data, buf, sizeof(buf));
          entry.value = buf;
        } else if (len == 16) {

          char buf[INET6_ADDRSTRLEN];
          inet_ntop(AF_INET6, data, buf, sizeof(buf));
          entry.value = buf;
        }
      }
      break;
    case GEN_EMAIL:
      entry.type = SanType::EMAIL;
      if (gen->d.rfc822Name) {
        entry.value = std::string(
            reinterpret_cast<const char *>(
                ASN1_STRING_get0_data(gen->d.rfc822Name)),
            static_cast<size_t>(ASN1_STRING_length(gen->d.rfc822Name)));
      }
      break;
    case GEN_URI:
      entry.type = SanType::URI;
      if (gen->d.uniformResourceIdentifier) {
        entry.value = std::string(
            reinterpret_cast<const char *>(
                ASN1_STRING_get0_data(gen->d.uniformResourceIdentifier)),
            static_cast<size_t>(
                ASN1_STRING_length(gen->d.uniformResourceIdentifier)));
      }
      break;
    default:
      entry.type = SanType::OTHER;
      break;
    }

    if (!entry.value.empty()) {
      sans.push_back(std::move(entry));
    }
  }

  GENERAL_NAMES_free(names);
  return true;
}

inline bool get_cert_validity(cert_t cert, time_t &not_before,
                              time_t &not_after) {
  if (!cert)
    return false;
  auto x509 = static_cast<X509 *>(cert);

  auto nb = X509_get0_notBefore(x509);
  auto na = X509_get0_notAfter(x509);
  if (!nb || !na)
    return false;

  ASN1_TIME *epoch = ASN1_TIME_new();
  if (!epoch)
    return false;
  auto se = detail::scope_exit([&] { ASN1_TIME_free(epoch); });

  if (!ASN1_TIME_set(epoch, 0))
    return false;

  int pday, psec;

  if (!ASN1_TIME_diff(&pday, &psec, epoch, nb))
    return false;
  not_before = 86400 * (time_t)pday + psec;

  if (!ASN1_TIME_diff(&pday, &psec, epoch, na))
    return false;
  not_after = 86400 * (time_t)pday + psec;

  return true;
}

inline std::string get_cert_serial(cert_t cert) {
  if (!cert)
    return "";
  auto x509 = static_cast<X509 *>(cert);

  auto serial = X509_get_serialNumber(x509);
  if (!serial)
    return "";

  auto bn = ASN1_INTEGER_to_BN(serial, nullptr);
  if (!bn)
    return "";

  auto hex = BN_bn2hex(bn);
  BN_free(bn);
  if (!hex)
    return "";

  std::string result(hex);
  OPENSSL_free(hex);
  return result;
}

inline bool get_cert_der(cert_t cert, std::vector<unsigned char> &der) {
  if (!cert)
    return false;
  auto x509 = static_cast<X509 *>(cert);
  auto len = i2d_X509(x509, nullptr);
  if (len < 0)
    return false;
  der.resize(static_cast<size_t>(len));
  auto p = der.data();
  i2d_X509(x509, &p);
  return true;
}

inline const char *get_sni(const_session_t session) {
  if (!session)
    return nullptr;
  auto ssl = static_cast<SSL *>(const_cast<void *>(session));
  return SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name);
}

inline uint64_t peek_error() { return ERR_peek_last_error(); }

inline uint64_t get_error() { return ERR_get_error(); }

inline std::string error_string(uint64_t code) {
  char buf[256];
  ERR_error_string_n(static_cast<decltype(ERR_get_error())>(code), buf,
                     sizeof(buf));
  return std::string(buf);
}

inline ca_store_t create_ca_store(const char *pem, size_t len) {
  auto mem = BIO_new_mem_buf(pem, static_cast<int>(len));
  if (!mem) {
    return nullptr;
  }
  auto mem_guard = detail::scope_exit([&] { BIO_free_all(mem); });

  auto inf = PEM_X509_INFO_read_bio(mem, nullptr, nullptr, nullptr);
  if (!inf) {
    return nullptr;
  }

  auto store = X509_STORE_new();
  if (store) {
    auto count = sk_X509_INFO_num(inf);
    for (decltype(count) i = 0; i < count; i++) {
      auto itmp = sk_X509_INFO_value(inf, i);
      if (!itmp) {
        continue;
      }
      if (itmp->x509) {
        X509_STORE_add_cert(store, itmp->x509);
      }
      if (itmp->crl) {
        X509_STORE_add_crl(store, itmp->crl);
      }
    }
  }

  sk_X509_INFO_pop_free(inf, X509_INFO_free);
  return static_cast<ca_store_t>(store);
}

inline void free_ca_store(ca_store_t store) {
  if (store) {
    X509_STORE_free(static_cast<X509_STORE *>(store));
  }
}

inline bool set_ca_store(ctx_t ctx, ca_store_t store) {
  if (!ctx || !store) {
    return false;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);
  auto x509_store = static_cast<X509_STORE *>(store);

  if (SSL_CTX_get_cert_store(ssl_ctx) == x509_store) {
    return true;
  }

  SSL_CTX_set_cert_store(ssl_ctx, x509_store);
  return true;
}

inline size_t get_ca_certs(ctx_t ctx, std::vector<cert_t> &certs) {
  certs.clear();
  if (!ctx) {
    return 0;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto store = SSL_CTX_get_cert_store(ssl_ctx);
  if (!store) {
    return 0;
  }

  auto objs = impl::get_store_objects(store);
  if (!objs) {
    return 0;
  }
  auto se = detail::scope_exit([&] { impl::release_store_objects(objs); });

  auto count = sk_X509_OBJECT_num(objs);
  for (decltype(count) i = 0; i < count; i++) {
    auto obj = sk_X509_OBJECT_value(objs, i);
    if (!obj) {
      continue;
    }
    if (X509_OBJECT_get_type(obj) == X509_LU_X509) {
      auto x509 = X509_OBJECT_get0_X509(obj);
      if (x509) {

        X509_up_ref(x509);
        certs.push_back(static_cast<cert_t>(x509));
      }
    }
  }
  return certs.size();
}

inline std::vector<std::string> get_ca_names(ctx_t ctx) {
  std::vector<std::string> names;
  if (!ctx) {
    return names;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto store = SSL_CTX_get_cert_store(ssl_ctx);
  if (!store) {
    return names;
  }

  auto objs = impl::get_store_objects(store);
  if (!objs) {
    return names;
  }
  auto se = detail::scope_exit([&] { impl::release_store_objects(objs); });

  auto count = sk_X509_OBJECT_num(objs);
  for (decltype(count) i = 0; i < count; i++) {
    auto obj = sk_X509_OBJECT_value(objs, i);
    if (!obj) {
      continue;
    }
    if (X509_OBJECT_get_type(obj) == X509_LU_X509) {
      auto x509 = X509_OBJECT_get0_X509(obj);
      if (x509) {
        auto subject = X509_get_subject_name(x509);
        if (subject) {
          names.push_back(impl::x509_name_to_string(subject));
        }
      }
    }
  }
  return names;
}

inline bool update_server_cert(ctx_t ctx, const char *cert_pem,
                               const char *key_pem, const char *password) {
  if (!ctx || !cert_pem || !key_pem) {
    return false;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto cert_bio = BIO_new_mem_buf(cert_pem, -1);
  if (!cert_bio) {
    return false;
  }
  auto cert = PEM_read_bio_X509(cert_bio, nullptr, nullptr, nullptr);
  BIO_free(cert_bio);
  if (!cert) {
    return false;
  }

  auto key_bio = BIO_new_mem_buf(key_pem, -1);
  if (!key_bio) {
    X509_free(cert);
    return false;
  }
  auto key = PEM_read_bio_PrivateKey(key_bio, nullptr, nullptr,
                                     password ? const_cast<char *>(password)
                                              : nullptr);
  BIO_free(key_bio);
  if (!key) {
    X509_free(cert);
    return false;
  }

  auto ret = SSL_CTX_use_certificate(ssl_ctx, cert) == 1 &&
             SSL_CTX_use_PrivateKey(ssl_ctx, key) == 1;

  X509_free(cert);
  EVP_PKEY_free(key);
  return ret;
}

inline bool update_server_client_ca(ctx_t ctx, const char *ca_pem) {
  if (!ctx || !ca_pem) {
    return false;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto store = create_ca_store(ca_pem, strlen(ca_pem));
  if (!store) {
    return false;
  }

#if defined(OPENSSL_IS_BORINGSSL) || defined(LIBRESSL_VERSION_NUMBER)
  unsigned char ticket_keys[48];
#else
  unsigned char ticket_keys[80];
#endif
  if (RAND_bytes(ticket_keys, sizeof(ticket_keys)) != 1 ||
      SSL_CTX_set_tlsext_ticket_keys(ssl_ctx, ticket_keys,
                                     sizeof(ticket_keys)) != 1) {
    free_ca_store(store);
    return false;
  }

  SSL_CTX_set_cert_store(ssl_ctx, static_cast<X509_STORE *>(store));

  auto ca_list = impl::create_client_ca_list_from_pem(ca_pem);
  if (ca_list) {

    SSL_CTX_set_client_CA_list(ssl_ctx, ca_list);
  }

#if OPENSSL_VERSION_NUMBER >= 0x30400000L
  SSL_CTX_flush_sessions_ex(ssl_ctx, (std::numeric_limits<time_t>::max)());
#else
  SSL_CTX_flush_sessions(ssl_ctx, (std::numeric_limits<long>::max)());
#endif

  return true;
}

inline bool set_verify_callback(ctx_t ctx, VerifyCallback callback) {
  if (!ctx) {
    return false;
  }
  auto ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto index = impl::verify_callback_index();
  if (index < 0) {
    return false;
  }
  std::shared_ptr<VerifyCallback> *stored = nullptr;
  if (callback) {
    stored = new std::shared_ptr<VerifyCallback>(
        std::make_shared<VerifyCallback>(std::move(callback)));
  }
  std::shared_ptr<VerifyCallback> *previous = nullptr;
  {
    std::lock_guard<std::mutex> guard(impl::verify_callback_mutex());
    previous = static_cast<std::shared_ptr<VerifyCallback> *>(
        SSL_CTX_get_ex_data(ssl_ctx, index));
    if (SSL_CTX_set_ex_data(ssl_ctx, index, stored) != 1) {
      delete stored;
      return false;
    }
  }

  delete previous;

  if (stored) {
    SSL_CTX_set_options(ssl_ctx, SSL_OP_NO_TICKET);
    SSL_CTX_set_session_cache_mode(ssl_ctx, SSL_SESS_CACHE_OFF);
#if !defined(OPENSSL_IS_BORINGSSL) && !defined(LIBRESSL_VERSION_NUMBER)

    SSL_CTX_set_num_tickets(ssl_ctx, 0);
#endif
  }

  auto require =
      (SSL_CTX_get_verify_mode(ssl_ctx) & SSL_VERIFY_FAIL_IF_NO_PEER_CERT) != 0;
  impl::apply_verify_mode(ssl_ctx, require);
  return true;
}

inline long get_verify_error(const_session_t session) {
  if (!session) {
    return -1;
  }
  auto ssl = static_cast<SSL *>(const_cast<void *>(session));
  return SSL_get_verify_result(ssl);
}

inline std::string verify_error_string(long error_code) {
  if (error_code == X509_V_OK) {
    return "";
  }
  const char *str = X509_verify_cert_error_string(static_cast<int>(error_code));
  return str ? str : "unknown error";
}

} // namespace tls

} // namespace httplib

#endif

#endif
