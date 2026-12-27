//
//  httplib.h
//
//  Copyright (c) 2026 Yuji Hirose. All rights reserved.
//  MIT License
//

#ifdef __linux__

#include <asm-generic/socket.h>
#include <bits/types/struct_timeval.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <initializer_list>
#include <limits>
#include <locale>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/opensslv.h>
#include <openssl/pem.h>
#include <openssl/prov_ssl.h>
#include <openssl/sslerr.h>
#include <openssl/tls1.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <stdexcept>
#include <sys/poll.h>

#ifndef CPPHTTPLIB_HTTPLIB_H
#define CPPHTTPLIB_HTTPLIB_H

#define CPPHTTPLIB_VERSION "0.73.0"
#define CPPHTTPLIB_VERSION_NUM "0x004900"

#ifdef __SANITIZE_THREAD__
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
#define CPPHTTPLIB_PAYLOAD_MAX_LENGTH (size_t{100} * 1024 * 1024)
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
#include <netdb.h>
#include <netinet/in.h>
#include <resolv.h>
#undef _res
#include <algorithm>
#include <netinet/tcp.h>
#include <poll.h>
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
#include <bit>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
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
#include <span>
#include <sstream>
#include <string>
#include <string_view>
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
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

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

struct SocketTimeout {
  time_t seconds;
  time_t microseconds;
};

inline constexpr time_t milliseconds_per_second = 1000;
inline constexpr time_t microseconds_per_millisecond = 1000;
inline constexpr int http_default_port = 80;
inline constexpr int https_default_port = 443;
inline constexpr int status_code_hundreds_multiplier = 100;

template <class T, class... Args>
  requires(!std::is_array_v<T>)
auto make_unique(Args &&...args) -> std::unique_ptr<T> {
  return std::unique_ptr<T>(new T(std::forward<Args>(args)...));
}

template <class T>
  requires(std::is_array_v<T>)
auto make_unique(std::size_t count) -> std::unique_ptr<T> {
  using RT = std::remove_extent_t<T>;
  return std::unique_ptr<T>(new RT[count]);
}

inline auto is_ascii_digit(char character) -> bool {
  return '0' <= character && character <= '9';
}

inline auto is_ascii_alpha(char character) -> bool {
  return ('a' <= character && character <= 'z') ||
         ('A' <= character && character <= 'Z');
}

inline auto is_ascii_alnum(char character) -> bool {
  return is_ascii_digit(character) || is_ascii_alpha(character);
}

namespace case_ignore {

inline auto to_lower(int character) -> unsigned char {
  static constexpr std::array<unsigned char, 256> lowercase_table = {
#include "../tables/httplib_lowercase_table.inc"
  };
  return lowercase_table.at(
      static_cast<unsigned char>(static_cast<char>(character)));
}

inline auto to_lower(const std::string &value) -> std::string {
  std::string result = value;
  std::ranges::transform(result, result.begin(), [](unsigned char character) {
    return static_cast<char>(to_lower(character));
  });
  return result;
}

inline auto equal(std::string_view left, std::string_view right) -> bool {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin(),
                    [](char left_character, char right_character) {
                      return to_lower(left_character) ==
                             to_lower(right_character);
                    });
}

struct equal_to {
  auto operator()(const std::string &left, const std::string &right) const
      -> bool {
    return equal(left, right);
  }
};

struct hash {
  auto operator()(const std::string &key) const -> size_t {
    constexpr size_t hash_shift_bits = 6;
    constexpr size_t hash_multiplier = 33;
    size_t hash_value = 0;
    for (const auto character : key) {
      hash_value = (((std::numeric_limits<size_t>::max)() >> hash_shift_bits) &
                    hash_value * hash_multiplier) ^
                   static_cast<size_t>(to_lower(character));
    }
    return hash_value;
  }
};

template <typename T>
using unordered_set = std::unordered_set<T, detail::case_ignore::hash,
                                         detail::case_ignore::equal_to>;

} // namespace case_ignore

struct scope_exit {
  scope_exit(const scope_exit &) = delete;
  void operator=(const scope_exit &) = delete;
  auto operator=(scope_exit &&) -> scope_exit & = delete;

  explicit scope_exit(std::function<void(void)> &&function)
      : exit_function(std::move(function)) {}

  scope_exit(scope_exit &&other) noexcept
      : exit_function(std::move(other.exit_function)),
        execute_on_destruction{other.execute_on_destruction} {
    other.release();
  }

  ~scope_exit() {
    if (execute_on_destruction) {
      this->exit_function();
    }
  }

  void release() { this->execute_on_destruction = false; }

private:
  std::function<void(void)> exit_function;
  bool execute_on_destruction{true};
};

template <typename T> struct from_chars_result {
  size_t parsed_chars;
  std::errc ec;
};

template <typename T>
inline auto from_chars(std::string_view input, T &value, int base = 10)
    -> from_chars_result<T> {
  value = 0;
  size_t current = 0;
  bool negative = false;
  bool has_digit = false;

  if (current < input.size() && input[current] == '-') {
    negative = true;
    ++current;
  }
  if (current == input.size()) {
    return {0, std::errc::invalid_argument};
  }

  auto radix = static_cast<T>(base);
  T result = 0;
  for (; current < input.size(); ++current) {
    const char character = input[current];
    int digit = -1;
    if (is_ascii_digit(character)) {
      digit = character - '0';
    } else if ('a' <= character && character <= 'z') {
      digit = character - 'a' + 10;
    } else if ('A' <= character && character <= 'Z') {
      digit = character - 'A' + 10;
    } else {
      break;
    }

    if (digit < 0 || digit >= base) {
      break;
    }
    auto converted_digit = static_cast<T>(digit);
    if (result > ((std::numeric_limits<T>::max)() - converted_digit) / radix) {
      return {current, std::errc::result_out_of_range};
    }
    result = (result * radix) + converted_digit;
    has_digit = true;
  }

  if (!has_digit) {
    return {0, std::errc::invalid_argument};
  }

  value = negative ? T(0) - result : result;
  return {current, std::errc{}};
}

inline auto from_chars(std::string_view input, double &value)
    -> from_chars_result<double> {
  value = 0.0;
  size_t current = 0;

  static const std::array powers_of_ten = {
      1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8, 1e9,
      1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18};
  const int max_frac_digits = static_cast<int>(powers_of_ten.size()) - 1;

  uint64_t mantissa = 0;
  int frac_digits = 0;
  bool seen_digit = false;

  const uint64_t limit = ((std::numeric_limits<uint64_t>::max)() - 9) / 10;
  auto accumulate = [&](char character) {
    if (mantissa <= limit) {
      mantissa = (mantissa * 10) + static_cast<uint64_t>(character - '0');
      return true;
    }
    return false;
  };

  for (; current < input.size() && is_ascii_digit(input[current]); ++current) {
    seen_digit = true;
    accumulate(input[current]);
  }

  if (current < input.size() && input[current] == '.') {
    ++current;
    for (; current < input.size() && is_ascii_digit(input[current]);
         ++current) {
      seen_digit = true;
      if (frac_digits < max_frac_digits && accumulate(input[current])) {
        ++frac_digits;
      }
    }
  }

  if (!seen_digit) {
    return {.parsed_chars = 0, .ec = std::errc::invalid_argument};
  }

  value = static_cast<double>(mantissa) / powers_of_ten.at(frac_digits);
  return {.parsed_chars = current, .ec = std::errc{}};
}

inline auto parse_int_in_range(std::string_view input, int lower_bound,
                               int upper_bound, int &output) -> bool {
  int parsed_value = 0;
  auto parse_result = from_chars(input, parsed_value);
  if (parse_result.ec != std::errc{} ||
      parse_result.parsed_chars != input.size() || parsed_value < lower_bound ||
      parsed_value > upper_bound) {
    return false;
  }
  output = parsed_value;
  return true;
}

inline auto parse_port(std::string_view text, int &port) -> bool {
  return parse_int_in_range(text, 1, 65535, port);
}

inline auto parse_port(const std::string &text, int &port) -> bool {
  return parse_port(std::string_view(text), port);
}

struct UrlComponents {
  std::string scheme;
  std::string host;
  std::string port;
  std::string path;
  std::string query;
};

inline auto parse_url_scheme(const std::string &url, UrlComponents &components,
                             size_t &pos) -> bool {
  auto sep = url.find("://");
  if (sep < url.find_first_of("/?#")) {
    components.scheme = case_ignore::to_lower(url.substr(0, sep));
    if (components.scheme.empty()) {
      return false;
    }
    for (const auto character : components.scheme) {
      if (character < 'a' || character > 'z') {
        return false;
      }
    }
    pos = sep + 3;
  } else if (url.starts_with("//")) {
    pos = 2;
  }
  return true;
}

inline auto parse_url_authority(const std::string &url,
                                UrlComponents &components, size_t &pos,
                                bool has_authority_prefix) -> bool {
  const bool has_authority =
      has_authority_prefix ||
      (!url.empty() && url[0] != '/' && url[0] != '?' && url[0] != '#');
  if (!has_authority) {
    return true;
  }

  if (url.find_first_of("@\\", pos) < url.find_first_of("/?#", pos)) {
    return false;
  }

  if (pos < url.size() && url[pos] == '[') {
    const auto close = url.find(']', pos);
    if (close == std::string::npos) {
      return false;
    }
    components.host = url.substr(pos + 1, close - pos - 1);
    if (components.host.empty()) {
      return false;
    }
    for (const auto character : components.host) {
      if (!is_ascii_digit(character) && (character < 'a' || character > 'f') &&
          (character < 'A' || character > 'F') && character != ':') {
        return false;
      }
    }

    pos = close + 1;
    if (pos < url.size()) {
      const auto character = url[pos];
      if (character != ':' && character != '/' && character != '?' &&
          character != '#') {
        return false;
      }
    }
  } else {
    auto end = url.find_first_of(":/?#", pos);
    if (end == std::string::npos) {
      end = url.size();
    }
    components.host = url.substr(pos, end - pos);
    pos = end;
  }

  if (pos < url.size() && url[pos] == ':') {
    ++pos;
    auto end = url.find_first_of("/?#", pos);
    if (end == std::string::npos) {
      end = url.size();
    }
    components.port = url.substr(pos, end - pos);
    pos = end;
  }

  if (!has_authority_prefix && pos < url.size()) {
    components.host.clear();
    components.port.clear();
    pos = 0;
  }
  return true;
}

inline auto parse_url(const std::string &url, UrlComponents &uc) -> bool {
  uc = {};
  size_t pos = 0;
  if (!parse_url_scheme(url, uc, pos)) {
    return false;
  }

  const bool has_authority_prefix = pos > 0;
  if (!parse_url_authority(url, uc, pos, has_authority_prefix)) {
    return false;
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

inline auto remove_dot_segments(const std::string &path) -> std::string {
  std::string normalized_path;
  size_t position = 0;
  while (position < path.size()) {
    auto next_position = (std::min)(path.find('/', position + 1), path.size());
    auto segment = path.substr(position + 1, next_position - position - 1);
    auto is_last = next_position == path.size();
    if (segment == "." || segment == "..") {
      if (segment == "..") {
        normalized_path.erase(
            (std::min)(normalized_path.rfind('/'), normalized_path.size()));
      }
      if (is_last) {
        normalized_path += '/';
      }
    } else {
      normalized_path += '/';
      normalized_path += segment;
    }
    position = next_position;
  }
  if (normalized_path.empty()) {
    normalized_path = "/";
  }
  return normalized_path;
}

inline auto resolve_relative_location(const std::string &location,
                                      const std::string &base) -> std::string {
  if (location.empty() || location[0] == '/') {
    return location;
  }

  if (location.find(':') < location.find_first_of("/?#")) {
    return location;
  }

  auto on_this_host = [](std::string path) -> std::string {
    if (path.starts_with("//")) {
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
  static auto npos() -> size_type { return static_cast<size_type>(-1); }

  static auto keys_equal(const std::string &left, const std::string &right)
      -> bool {
    return KeyEqual()(left, right);
  }

  template <typename V> class iterator_t {
  public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = insertion_ordered_multimap::value_type;
    using difference_type = insertion_ordered_multimap::difference_type;
    using pointer = V *;
    using reference = V &;

    iterator_t() : data_(), idx_(0), size_(0), key_idx_(npos()) {}

    template <typename U>
    // NOLINTNEXTLINE(google-explicit-constructor, hicpp-explicit-conversions): iterator conversion is intentional.
    iterator_t(const iterator_t<U> &rhs)
      requires(std::is_convertible_v<U *, V *>)
        : data_(rhs.data_), idx_(rhs.idx_), size_(rhs.size_),
          key_idx_(rhs.key_idx_) {}

    auto operator*() const -> reference { return data_[idx_]; }
    auto operator->() const -> pointer { return std::addressof(data_[idx_]); }

    auto operator++() -> iterator_t & {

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

    auto operator++(int) -> iterator_t {
      auto tmp = *this;
      ++*this;
      return tmp;
    }

    auto operator--() -> iterator_t & {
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

    auto operator--(int) -> iterator_t {
      auto tmp = *this;
      --*this;
      return tmp;
    }

    template <typename U>
    auto operator==(const iterator_t<U> &rhs) const -> bool {
      return idx_ == rhs.idx_;
    }

    template <typename U>
    auto operator!=(const iterator_t<U> &rhs) const -> bool {
      return idx_ != rhs.idx_;
    }

  private:
    friend class insertion_ordered_multimap;
    template <typename> friend class iterator_t;

    iterator_t(V *data, size_type idx, size_type size, size_type key_idx)
        : data_(data, size), idx_(idx), size_(size), key_idx_(key_idx) {}

    [[nodiscard]] auto matches(size_type index) const -> bool {
      return keys_equal(data_[index].first, data_[key_idx_].first);
    }

    std::span<V> data_;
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

  auto begin() -> iterator { return make_iter(0, npos()); }
  auto end() -> iterator { return make_iter(entries_.size(), npos()); }
  [[nodiscard]] auto begin() const -> const_iterator {
    return make_citer(0, npos());
  }
  [[nodiscard]] auto end() const -> const_iterator {
    return make_citer(entries_.size(), npos());
  }
  [[nodiscard]] auto cbegin() const -> const_iterator { return begin(); }
  [[nodiscard]] auto cend() const -> const_iterator { return end(); }

  [[nodiscard]] auto empty() const -> bool { return entries_.empty(); }
  [[nodiscard]] auto size() const -> size_type { return entries_.size(); }
  void clear() { entries_.clear(); }
  void swap(insertion_ordered_multimap &rhs) noexcept {
    entries_.swap(rhs.entries_);
  }

  auto insert(const value_type &val) -> iterator {
    entries_.push_back(val);
    return make_iter(entries_.size() - 1, npos());
  }

  auto insert(value_type &&val) -> iterator {
    entries_.push_back(std::move(val));
    return make_iter(entries_.size() - 1, npos());
  }

  template <typename... Args> auto emplace(Args &&...args) -> iterator {
    entries_.emplace_back(std::forward<Args>(args)...);
    return make_iter(entries_.size() - 1, npos());
  }

  template <typename... Args> auto emplace_front(Args &&...args) -> iterator {
    entries_.emplace(entries_.begin(), std::forward<Args>(args)...);
    return make_iter(0, npos());
  }

  auto find(const std::string &key) -> iterator {
    auto index = index_of(key);
    return index == npos() ? end() : make_iter(index, index);
  }

  [[nodiscard]] auto find(const std::string &key) const -> const_iterator {
    auto index = index_of(key);
    return index == npos() ? end() : make_citer(index, index);
  }

  [[nodiscard]] auto count(const std::string &key) const -> size_type {
    size_type match_count = 0;
    for (const auto &entry : entries_) {
      if (keys_equal(entry.first, key)) {
        match_count++;
      }
    }
    return match_count;
  }

  auto equal_range(const std::string &key) -> std::pair<iterator, iterator> {
    auto index = index_of(key);
    return index == npos() ? std::make_pair(end(), end())
                           : std::make_pair(make_iter(index, index), end());
  }

  [[nodiscard]] auto equal_range(const std::string &key) const
      -> std::pair<const_iterator, const_iterator> {
    auto index = index_of(key);
    return index == npos() ? std::make_pair(end(), end())
                           : std::make_pair(make_citer(index, index), end());
  }

  auto erase(const std::string &key) -> size_type {
    auto before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [key](const value_type &entry) {
                                    return keys_equal(entry.first, key);
                                  }),
                   entries_.end());
    return before - entries_.size();
  }

  auto erase(const_iterator pos) -> iterator {
    entries_.erase(entries_.begin() + static_cast<difference_type>(pos.idx_));
    return make_iter(pos.idx_, npos());
  }

  auto erase(const_iterator first, const_iterator last) -> iterator {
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

  friend auto operator==(const insertion_ordered_multimap &lhs,
                         const insertion_ordered_multimap &rhs) -> bool {
    return lhs.entries_ == rhs.entries_;
  }

  friend auto operator!=(const insertion_ordered_multimap &lhs,
                         const insertion_ordered_multimap &rhs) -> bool {
    return !(lhs == rhs);
  }

private:
  [[nodiscard]] auto index_of(const std::string &key) const -> size_type {
    for (size_type index = 0; index < entries_.size(); index++) {
      if (keys_equal(entries_[index].first, key)) {
        return index;
      }
    }
    return npos();
  }

  auto make_iter(size_type idx, size_type key_idx) -> iterator {
    return iterator(entries_.data(), idx, entries_.size(), key_idx);
  }

  [[nodiscard]] auto make_citer(size_type idx, size_type key_idx) const
      -> const_iterator {
    return const_iterator(entries_.data(), idx, entries_.size(), key_idx);
  }

  std::vector<value_type> entries_;
};

} // namespace detail

using Headers =
    detail::insertion_ordered_multimap<std::string,
                                       detail::case_ignore::equal_to>;

using Params = detail::insertion_ordered_multimap<std::string, std::equal_to<>>;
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

} // namespace detail

namespace detail {

using any_type_id = const void *;

template <typename T> auto any_typeid() noexcept -> any_type_id {
  static const char id = 0;
  return &id;
}

struct any_storage {
  any_storage(const any_storage &) = default;
  auto operator=(const any_storage &) -> any_storage & = default;
  any_storage(any_storage &&) noexcept = default;
  auto operator=(any_storage &&) noexcept -> any_storage & = default;

  virtual ~any_storage() = default;
  [[nodiscard]] virtual auto clone() const -> std::unique_ptr<any_storage> = 0;
  [[nodiscard]] virtual auto type_id() const noexcept -> any_type_id = 0;
};

template <typename T> struct any_value final : any_storage {
  T value;
  template <typename U>
    requires(!std::is_same_v<std::remove_cvref_t<U>, any_value<T>>)
  explicit any_value(U &&value_arg) : value(std::forward<U>(value_arg)) {}
  [[nodiscard]] auto clone() const -> std::unique_ptr<any_storage> override {
    return std::unique_ptr<any_storage>(new any_value<T>(value));
  }
  [[nodiscard]] auto type_id() const noexcept -> any_type_id override {
    return any_typeid<T>();
  }
};

} // namespace detail

class UserData {
public:
  UserData() = default;
  ~UserData() = default;
  UserData(UserData &&) noexcept = default;
  auto operator=(UserData &&) noexcept -> UserData & = default;

  UserData(const UserData &other) {
    for (const auto &entry : other.entries_) {
      if (entry.second) {
        entries_[entry.first] = entry.second->clone();
      }
    }
  }

  auto operator=(const UserData &other) -> UserData & {
    if (this != &other) {
      entries_.clear();
      for (const auto &entry : other.entries_) {
        if (entry.second) {
          entries_[entry.first] = entry.second->clone();
        }
      }
    }
    return *this;
  }

  template <typename T> void set(const std::string &key, T &&value) {
    using D = std::decay_t<T>;
    entries_[key] =
        detail::make_unique<detail::any_value<D>>(std::forward<T>(value));
  }

  template <typename T> auto get(const std::string &key) noexcept -> T * {
    auto it = entries_.find(key);
    if (it == entries_.end() || !it->second) {
      return nullptr;
    }
    if (it->second->type_id() != detail::any_typeid<T>()) {
      return nullptr;
    }
    return &static_cast<detail::any_value<T> *>(it->second.get())->value;
  }

  template <typename T>
  auto get(const std::string &key) const noexcept -> const T * {
    auto it = entries_.find(key);
    if (it == entries_.end() || !it->second) {
      return nullptr;
    }
    if (it->second->type_id() != detail::any_typeid<T>()) {
      return nullptr;
    }
    return &static_cast<const detail::any_value<T> *>(it->second.get())->value;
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
    detail::insertion_ordered_multimap<FormField, std::equal_to<>>;

using FormFiles = detail::insertion_ordered_multimap<FormData, std::equal_to<>>;

struct MultipartFormData {
  FormFields fields;
  FormFiles files;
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
  ~DataSink() = default;

  DataSink(const DataSink &) = delete;
  auto operator=(const DataSink &) -> DataSink & = delete;
  DataSink(DataSink &&) = delete;
  auto operator=(DataSink &&) -> DataSink & = delete;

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
    auto xsputn(const char *source, std::streamsize count)
        -> std::streamsize override {
      if (sink_.write(source, static_cast<size_t>(count))) {
        return count;
      }
      return 0;
    }

    auto overflow(int_type ch) -> int_type override {
      if (traits_type::eq_int_type(ch, traits_type::eof())) {
        return traits_type::not_eof(ch);
      }
      auto character = traits_type::to_char_type(ch);
      if (sink_.write(&character, 1)) {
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

struct FormDataProvider {
  std::string name;
  ContentProviderWithoutLength provider;
  std::string filename;
  std::string content_type;
};
using FormDataProviderItems = std::vector<FormDataProvider>;

using ContentReceiverWithProgress = std::function<bool(
    const char *data, size_t data_length, size_t offset, size_t total_length)>;

using ContentReceiver =
    std::function<bool(const char *data, size_t data_length)>;

using FormDataHeader = std::function<bool(const FormData &file)>;

// NOLINTNEXTLINE(misc-include-cleaner): POSIX defines ssize_t in platform headers.
using Range = std::pair<ssize_t, ssize_t>;
using Ranges = std::vector<Range>;

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

using ctx_t = void *;
using session_t = void *;
using const_session_t = const void *;
using cert_t = void *;

enum class Version {
  TLS1_2 = 0x0303,
  TLS1_3 = 0x0304,
};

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
};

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

  auto has_header(const std::string &key) const -> bool;
  auto get_header_value(const std::string &key, const char *def = "",
                        size_t id = 0) const -> std::string;
  auto get_header_value_u64(const std::string &key, size_t def = 0,
                            size_t id = 0) const -> size_t;
  auto get_header_value_count(const std::string &key) const -> size_t;
  void set_header(const std::string &key, const std::string &val);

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
#endif
};

namespace detail {

enum class EncodingType : std::uint8_t { None = 0, Gzip, Brotli, Zstd };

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

  auto has_header(const std::string &key) const -> bool;
  auto get_header_value(const std::string &key, const char *def = "",
                        size_t id = 0) const -> std::string;
  auto get_header_value_u64(const std::string &key, size_t def = 0,
                            size_t id = 0) const -> size_t;
  auto get_header_value_count(const std::string &key) const -> size_t;
  void set_header(const std::string &key, const std::string &val);

  Response() = default;

  Response(const Response &) = delete;
  auto operator=(const Response &) -> Response & = delete;
  Response(Response &&) = default;
  auto operator=(Response &&) -> Response & = default;
  ~Response() = default;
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

auto to_string(Error error) -> std::string;

auto operator<<(std::ostream &os, const Error &obj) -> std::ostream &;

class Stream {
public:
  Stream() = default;
  Stream(const Stream &) = delete;
  auto operator=(const Stream &) -> Stream & = delete;
  Stream(Stream &&) = delete;
  auto operator=(Stream &&) -> Stream & = delete;

  virtual ~Stream() = default;

  [[nodiscard]] virtual auto is_readable() const -> bool = 0;
  [[nodiscard]] virtual auto wait_readable() const -> bool = 0;
  [[nodiscard]] virtual auto wait_writable() const -> bool = 0;
  [[nodiscard]] virtual auto is_peer_alive() const -> bool {
    return wait_writable();
  }

  virtual auto read(char *ptr, size_t size) -> ssize_t = 0;
  virtual auto write(const char *ptr, size_t size) -> ssize_t = 0;
  virtual void get_remote_ip_and_port(std::string &ip, int &port) const = 0;
  virtual void get_local_ip_and_port(std::string &ip, int &port) const = 0;
  [[nodiscard]] virtual auto socket() const -> socket_t = 0;

  [[nodiscard]] virtual auto duration() const -> time_t = 0;

  virtual void set_read_timeout(time_t sec, time_t usec) {
    (void)sec;
    (void)usec;
  }

  void set_read_timeout(time_t sec) { set_read_timeout(sec, 0); }

  virtual void set_max_timeout(time_t msec) { (void)msec; }

  virtual void set_read_interrupt(const std::function<bool()> &interrupted) {
    (void)interrupted;
  }

  virtual auto buffered_data(size_t &size) const -> const char * {
    size = 0;
    return nullptr;
  }

  virtual void consume_buffered(size_t size) { (void)size; }

  auto write(const char *ptr) -> ssize_t;
  auto write(const std::string &data) -> ssize_t;

  [[nodiscard]] auto get_error() const -> Error { return error_; }

protected:
  Error error_ = Error::Success;
};

using Logger = std::function<void(const Request &, const Response &)>;

enum class Error;
using ErrorLogger = std::function<void(const Error &, const Request *)>;

using SocketOptions = std::function<void(socket_t sock)>;

auto set_socket_opt(socket_t sock, int level, int optname, int optval) -> bool;

namespace detail {

auto close_socket(socket_t sock) noexcept -> int;

auto write_headers(Stream &strm, const Headers &headers) -> ssize_t;

auto set_socket_opt_time(socket_t sock, int level, int optname,
                         SocketTimeout timeout) -> bool;

} // namespace detail

class Result {
public:
  Result() = default;
  Result(std::unique_ptr<Response> &&res, Error err,
         Headers &&request_headers = Headers{})
      : res_(std::move(res)), err_(err),
        request_headers_(std::move(request_headers)) {}

  explicit operator bool() const { return res_ != nullptr; }
  auto operator==(std::nullptr_t) const -> bool { return res_ == nullptr; }
  auto operator!=(std::nullptr_t) const -> bool { return res_ != nullptr; }
  [[nodiscard]] auto value() const -> const Response & { return *res_; }
  auto value() -> Response & { return *res_; }
  auto operator*() const -> const Response & { return *res_; }
  auto operator*() -> Response & { return *res_; }
  auto operator->() const -> const Response * { return res_.get(); }
  auto operator->() -> Response * { return res_.get(); }

  [[nodiscard]] auto error() const -> Error { return err_; }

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

  auto read(char *buf, size_t len) -> ssize_t;
};

inline auto read_body_content(Stream *stream, BodyReader &br, char *buf,
                              size_t len) -> ssize_t {
  (void)stream;
  return br.read(buf, len);
}

class decompressor;

enum class NoProxyKind : std::uint8_t {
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
  ClientImpl(const ClientImpl &) = delete;
  auto operator=(const ClientImpl &) -> ClientImpl & = delete;
  ClientImpl(ClientImpl &&) = delete;
  auto operator=(ClientImpl &&) -> ClientImpl & = delete;

  explicit ClientImpl(const std::string &host);

  explicit ClientImpl(const std::string &host, int port);

  explicit ClientImpl(const std::string &host, int port,
                      std::string client_cert_path,
                      std::string client_key_path);

  virtual ~ClientImpl();

  virtual auto is_valid() const -> bool;

  auto Get(const std::string &path, const Headers &headers,
           const ContentReceiver &content_receiver,
           ProgressHandler progress = nullptr) -> Result;
  auto Get(const std::string &path, const Headers &headers,
           ResponseHandler response_handler,
           const ContentReceiver &content_receiver,
           ProgressHandler progress = nullptr) -> Result;

  auto send(Request &req, Response &res, Error &error) -> bool;
  auto send(const Request &req) -> Result;

  void stop();

  auto host() const -> std::string;
  auto port() const -> int;

  auto is_socket_open() const -> size_t;
  auto socket() const -> socket_t;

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

    [[nodiscard]] auto is_open() const -> bool {
      return sock != INVALID_SOCKET;
    }

#ifdef CPPHTTPLIB_SSL_ENABLED
    tls::session_t ssl = nullptr;
#endif
  };

  virtual auto create_and_connect_socket(Socket &socket, Error &error) -> bool;
  virtual auto ensure_socket_connection(Socket &socket, Error &error) -> bool;
  virtual auto setup_proxy_connection(
      Socket &socket,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error) -> bool;

  auto is_proxy_enabled_for_host(const std::string &host) const -> bool;

  virtual void shutdown_ssl(Socket &socket, bool shutdown_gracefully);
  static void shutdown_socket(Socket &socket);
  void close_socket(Socket &socket);
  void disconnect(bool gracefully);

  auto socket_reusable() -> bool;

  auto
  prepare_socket(std::unique_lock<std::mutex> &guard,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 Response &res, bool &success, Error &error) -> bool;

  void tls_settings_changed() { tls_settings_version_++; }

  auto make_request_target(const Request &req) const -> std::string;
  auto process_request(Stream &strm, Request &req, Response &res,
                       bool close_connection, Error &error) -> bool;

  auto write_content_with_provider(Stream &strm, const Request &req,
                                   const detail::BodyProgress &progress,
                                   Error &error) const -> bool;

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
  std::thread::id socket_requests_are_from_thread_;
  bool socket_should_be_closed_when_request_is_done_ = false;

  ClientImpl *redirect_client_ = nullptr;

  std::atomic<size_t> stop_count_{0};

  size_t stop_count_at_start_ = 0;
  size_t request_lock_depth_ = 0;

  std::function<bool()> redirecting_call_stopped_;
  auto stop_interrupt() const -> std::function<bool()> {
    auto at_start = stop_count_at_start_;
    return [this, at_start] {
      return stop_count_ != at_start ||
             (redirecting_call_stopped_ && redirecting_call_stopped_());
    };
  }

  class RequestLock {
  public:
    RequestLock(const RequestLock &) = delete;
    auto operator=(const RequestLock &) -> RequestLock & = delete;
    RequestLock(RequestLock &&) = delete;
    auto operator=(RequestLock &&) -> RequestLock & = delete;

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
  auto send_(Request &req, Response &res, Error &error) -> bool;
  auto send_(Request req) -> Result;

  auto create_client_socket(Error &error) const -> socket_t;
  static auto read_response_line(Stream &strm, const Request &req,
                                 Response &res, bool skip_100_continue = true)
      -> bool;
  auto write_request(Stream &strm, Request &req, bool close_connection,
                     const detail::BodyProgress &progress, Error &error,
                     bool skip_body, bool &rejected_locally) -> bool;
  auto write_request_body(Stream &strm, Request &req,
                          const detail::BodyProgress &progress, Error &error)
      -> bool;
  void prepare_default_headers(Request &request, bool for_stream,
                               const std::string &ct);
  auto redirect(Request &req, Response &res, Error &error) -> bool;
  auto create_redirect_client(std::string_view scheme, const std::string &host,
                              int port, Request &req, Response &res,
                              const std::string &path,
                              const std::string &location, Error &error)
      -> bool;
  template <typename ClientType> void setup_redirect_client(ClientType &client);
  auto send_redirect(ClientImpl &client, Request &req, Response &res,
                     const std::string &path, const std::string &location,
                     Error &error) -> bool;
  auto handle_request(Stream &strm, Request &req, Response &res,
                      bool close_connection, Error &error) -> bool;
  auto answers_auth_challenge(const Request &req, const Response &res,
                              std::map<std::string, std::string> &auth) const
      -> bool;
  virtual auto
  process_socket(const Socket &socket,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 const std::function<bool(Stream &strm)> &callback) -> bool;
  virtual auto is_ssl() const -> bool;

  void add_credential_headers(Request &req);
  auto proxy_target_prefix() const -> std::string;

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
  int last_ssl_error_ = 0;
  uint64_t last_backend_error_ = 0;
#endif
};

namespace detail {

class InvalidClientImpl final : public ClientImpl {
public:
  InvalidClientImpl() : ClientImpl(std::string(), 0) {}
  auto is_valid() const -> bool override { return false; }

private:
  auto create_and_connect_socket(Socket & /*socket*/, Error &error)
      -> bool override {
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
  auto operator=(Client &&) -> Client & = default;
  Client(const Client &) = delete;
  auto operator=(const Client &) -> Client & = delete;

  ~Client();

  [[nodiscard]] auto is_valid() const -> bool;

  auto Get(const std::string &path, const Headers &headers,
           const ContentReceiver &content_receiver,
           ProgressHandler progress = nullptr) -> Result;

  auto send(Request &req, Response &res, Error &error) -> bool;
  auto send(const Request &req) -> Result;

  void stop();

  [[nodiscard]] auto host() const -> std::string;
  [[nodiscard]] auto port() const -> int;

  [[nodiscard]] auto is_socket_open() const -> size_t;
  [[nodiscard]] auto socket() const -> socket_t;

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

private:
  bool is_ssl_ = false;
#endif
};

#ifdef CPPHTTPLIB_SSL_ENABLED
class SSLClient final : public ClientImpl {
public:
  SSLClient(const SSLClient &) = delete;
  auto operator=(const SSLClient &) -> SSLClient & = delete;
  SSLClient(SSLClient &&) = delete;
  auto operator=(SSLClient &&) -> SSLClient & = delete;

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

  auto is_valid() const -> bool override;

private:
  auto create_and_connect_socket(Socket &socket, Error &error) -> bool override;
  auto ensure_socket_connection(Socket &socket, Error &error) -> bool override;
  void shutdown_ssl(Socket &socket, bool shutdown_gracefully) override;
  void shutdown_ssl_impl(Socket &socket, bool shutdown_gracefully);

  auto
  process_socket(const Socket &socket,
                 std::chrono::time_point<std::chrono::steady_clock> start_time,
                 const std::function<bool(Stream &strm)> &callback)
      -> bool override;
  auto is_ssl() const -> bool override;

  auto setup_proxy_connection(
      Socket &socket,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error) -> bool override;
  auto connect_with_proxy(
      Socket &sock,
      std::chrono::time_point<std::chrono::steady_clock> start_time,
      Response &res, bool &success, Error &error) -> bool;
  auto initialize_ssl(Socket &socket, Error &error) -> bool;

  void init_ctx();
  void reset_ctx_on_error();

  auto load_certs() -> bool;

  tls::ctx_t ctx_ = nullptr;
  std::mutex ctx_mutex_;
  std::once_flag initialize_cert_;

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

inline auto is_numeric(const std::string &str) -> bool {
  return !str.empty() && std::ranges::all_of(str, is_ascii_digit);
}

template <typename It>
inline auto bounded_next(It first, size_t count, It last) -> It {
  for (; count > 0 && first != last; --count) {
    ++first;
  }
  return first;
}

inline auto get_header_value_u64(const Headers &headers, const std::string &key,
                                 size_t def, bool &is_invalid_value, size_t id)
    -> size_t {
  is_invalid_value = false;
  auto rng = headers.equal_range(key);
  auto it = bounded_next(rng.first, id, rng.second);
  if (it != rng.second) {
    if (is_numeric(it->second)) {

      size_t val = 0;
      const auto &value_string = it->second;
      std::string_view const value_view(value_string);
      auto parse_result = from_chars(value_view, val);
      if (parse_result.ec == std::errc::result_out_of_range) {
        is_invalid_value = true;
        return (std::numeric_limits<size_t>::max)();
      }
      return val;
    }
    is_invalid_value = true;
  }
  return def;
}

inline auto get_header_value_u64(const Headers &headers, const std::string &key,
                                 size_t def, size_t id) -> size_t {
  auto dummy = false;
  return get_header_value_u64(headers, key, def, dummy, id);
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

auto hosted_at(const std::string &hostname) -> std::string;

void hosted_at(const std::string &hostname, std::vector<std::string> &addrs);

auto encode_path_component(const std::string &component) -> std::string;
auto decode_path_component(const std::string &component) -> std::string;
auto encode_query_component(const std::string &component,
                            bool space_as_plus = true) -> std::string;
auto decode_query_component(const std::string &component,
                            bool plus_as_space = true) -> std::string;

auto append_query_params(const std::string &path, const Params &params)
    -> std::string;

auto make_basic_authentication_header(const std::string &username,
                                      const std::string &password,
                                      bool is_proxy = false)
    -> std::pair<std::string, std::string>;

namespace detail {

auto make_host_and_port_string(const std::string &host, int port, bool is_ssl)
    -> std::string;

template <typename T>
auto check_and_write_headers(Stream &strm, Request &req, const T &header_writer,
                             Error &error) -> bool;

auto write_data(Stream &strm, std::string_view data) -> bool;
auto write_data(Stream &strm, const char *data, size_t data_length) -> bool;

auto trim_copy(std::string_view input) -> std::string;

void divide(std::string_view input, char delimiter,
            const std::function<void(std::string_view, std::string_view)> &fn);

void divide(const std::string &value, char delimiter,
            const std::function<void(std::string_view, std::string_view)> &fn);

void split(std::string_view input, char delimiter,
           const std::function<void(std::string_view)> &fn);

void split(std::string_view input, char delimiter, size_t max_parts,
           const std::function<void(std::string_view)> &fn);

void split_unquoted(std::string_view input, char delimiter, size_t max_parts,
                    const std::function<void(std::string_view)> &fn);

void split_unquoted(std::string_view input, char delimiter,
                    const std::function<void(std::string_view)> &fn);

auto split_find(std::string_view input, char delimiter,
                const std::function<bool(std::string_view)> &fn) -> bool;

auto has_header_token(const Headers &headers, const std::string &key,
                      std::string_view token) -> bool;

auto process_client_socket(
    socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
    time_t write_timeout_sec, time_t write_timeout_usec,
    time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    const std::function<bool(Stream &)> &callback) -> bool;

auto create_client_socket(const std::string &host, const std::string &ip,
                          int port, int address_family, bool tcp_nodelay,
                          bool ipv6_v6only, SocketOptions socket_options,
                          time_t connection_timeout_sec,
                          time_t connection_timeout_usec,
                          time_t read_timeout_sec, time_t read_timeout_usec,
                          time_t write_timeout_sec, time_t write_timeout_usec,
                          const std::string &intf, Error &error,
                          const std::function<bool()> &interrupted = nullptr)
    -> socket_t;

auto get_header_value(const Headers &headers, const std::string &key,
                      const char *def, size_t id) -> const char *;

auto get_combined_header_value(const Headers &headers, const std::string &key)
    -> std::string;

auto params_to_query_str(const Params &params) -> std::string;

void parse_query_text(const char *data, std::size_t size, Params &params);

void parse_query_text(const std::string &query_text, Params &params);

auto send_socket(socket_t sock, const void *ptr, size_t size, int flags)
    -> ssize_t;

auto read_socket(socket_t sock, void *ptr, size_t size, int flags) -> ssize_t;

auto encoding_type(const Request &req, const std::string &content_type)
    -> EncodingType;

auto encoding_type(const Request &req, const Response &res,
                   const std::string &content_type) -> EncodingType;

auto encoding_type(const Request &req, const Response &res) -> EncodingType;
class BufferStream final : public Stream {
public:
  BufferStream() = default;
  BufferStream(const BufferStream &) = delete;
  auto operator=(const BufferStream &) -> BufferStream & = delete;
  BufferStream(BufferStream &&) = delete;
  auto operator=(BufferStream &&) -> BufferStream & = delete;
  ~BufferStream() override = default;

  [[nodiscard]] auto is_readable() const -> bool override;
  [[nodiscard]] auto wait_readable() const -> bool override;
  [[nodiscard]] auto wait_writable() const -> bool override;
  auto read(char *ptr, size_t size) -> ssize_t override;
  auto write(const char *ptr, size_t size) -> ssize_t override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  [[nodiscard]] auto socket() const -> socket_t override;
  [[nodiscard]] auto duration() const -> time_t override;

  [[nodiscard]] auto get_buffer() const -> const std::string &;

private:
  std::string buffer;
  size_t position = 0;
};

class compressor {
public:
  compressor() = default;
  compressor(const compressor &) = default;
  auto operator=(const compressor &) -> compressor & = default;
  compressor(compressor &&) = default;
  auto operator=(compressor &&) -> compressor & = default;

  virtual ~compressor() = default;

  using Callback = std::function<bool(const char *data, size_t data_len)>;
  virtual auto compress(const char *data, size_t data_length, bool last,
                        Callback callback) -> bool = 0;
};

class decompressor {
public:
  decompressor() = default;
  decompressor(const decompressor &) = default;
  auto operator=(const decompressor &) -> decompressor & = default;
  decompressor(decompressor &&) = default;
  auto operator=(decompressor &&) -> decompressor & = default;

  virtual ~decompressor() = default;

  [[nodiscard]] virtual auto is_valid() const -> bool = 0;

  using Callback = std::function<bool(const char *data, size_t data_len)>;
  virtual auto decompress(const char *data, size_t data_length,
                          Callback callback) -> bool = 0;
  [[nodiscard]] virtual auto is_finished() const -> bool = 0;
};

class nocompressor final : public compressor {
public:
  nocompressor() = default;
  nocompressor(const nocompressor &) = default;
  auto operator=(const nocompressor &) -> nocompressor & = default;
  nocompressor(nocompressor &&) = default;
  auto operator=(nocompressor &&) -> nocompressor & = default;

  ~nocompressor() override = default;

  auto compress(const char *data, size_t data_length, bool /*last*/,
                Callback callback) -> bool override;
};

class stream_line_reader {
public:
  stream_line_reader(Stream &strm, char *fixed_buffer,
                     size_t fixed_buffer_size);
  [[nodiscard]] auto ptr() const -> const char *;
  [[nodiscard]] auto size() const -> size_t;
  [[nodiscard]] auto end_with_crlf() const -> bool;
  auto getline() -> bool;

private:
  void append(char character);
  void append(const char *data, size_t size);

  Stream &strm_;
  char *fixed_buffer_;
  const size_t fixed_buffer_size_;
  size_t fixed_buffer_used_size_ = 0;
  std::string growable_buffer_;
};

auto parse_trailers(stream_line_reader &line_reader, Headers &dest,
                    const Headers &src_headers) -> bool;

struct ChunkedDecoder {
  Stream &strm;
  size_t chunk_remaining = 0;
  bool finished = false;
  std::array<char, 64> line_buf{};
  size_t last_chunk_total = 0;
  size_t last_chunk_offset = 0;
  size_t overhead = 0;

  explicit ChunkedDecoder(Stream &stream);

  auto read_payload(char *buf, size_t len, size_t &out_chunk_offset,
                    size_t &out_chunk_total) -> ssize_t;

  auto parse_trailers_into(Headers &dest, const Headers &src_headers) -> bool;
};

class mmap {
public:
  explicit mmap(const char *path);
  ~mmap();
  mmap(const mmap &) = delete;
  auto operator=(const mmap &) -> mmap & = delete;
  mmap(mmap &&) = delete;
  auto operator=(mmap &&) -> mmap & = delete;

  auto open(const char *path) -> bool;
  void close();

  [[nodiscard]] auto is_open() const -> bool;
  [[nodiscard]] auto size() const -> size_t;

  auto read(size_t offset, char *buf, size_t len) const -> size_t;

private:
  int fd_ = -1;
  size_t size_ = 0;
};

namespace fields {

auto is_token_char(char character) -> bool;
auto is_token(std::string_view value) -> bool;
auto is_field_name(const std::string &name) -> bool;
auto is_vchar(char character) -> bool;
auto is_obs_text(char character) -> bool;
auto is_field_vchar(char character) -> bool;
auto is_field_content(const std::string &value) -> bool;
auto is_field_value(const std::string &value) -> bool;
auto is_field_valid(const std::string &name, const std::string &value) -> bool;
auto is_request_target(const std::string &target) -> bool;

} // namespace fields
} // namespace detail

#ifdef CPPHTTPLIB_SSL_ENABLED

#endif

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

auto create_client_context() -> ctx_t;
void free_context(ctx_t ctx);
auto set_min_version(ctx_t ctx, Version version) -> bool;
auto load_ca_file(ctx_t ctx, const char *file_path) -> bool;
auto load_ca_dir(ctx_t ctx, const char *dir_path) -> bool;
auto load_system_certs(ctx_t ctx) -> bool;
auto set_client_cert_pem(ctx_t ctx, const char *cert, const char *key,
                         const char *password) -> bool;
auto set_client_cert_file(ctx_t ctx, const char *cert_path,
                          const char *key_path, const char *password) -> bool;
void set_verify_client(ctx_t ctx, bool require);

auto create_session(ctx_t ctx, socket_t sock) -> session_t;
void free_session(session_t session);
auto set_sni(session_t session, const char *hostname, bool verify_hostname)
    -> bool;

auto connect(session_t session) -> TlsError;
auto connect_nonblocking(session_t session, socket_t sock,
                         detail::SocketTimeout timeout, TlsError *err,
                         const std::function<bool()> &interrupted = nullptr)
    -> bool;
auto read(session_t session, void *buf, size_t len, TlsError &err) -> ssize_t;
auto write(session_t session, const void *buf, size_t len, TlsError &err)
    -> ssize_t;
auto pending(const_session_t session) -> int;
void shutdown(session_t session, bool graceful);

auto is_peer_closed(session_t session, socket_t sock) -> bool;
auto is_peer_closed(session_t session, socket_t sock, TlsError &err) -> bool;

auto get_peer_cert(const_session_t session) -> cert_t;
void free_cert(cert_t cert);
auto verify_hostname(cert_t cert, const char *hostname) -> bool;
auto hostname_mismatch_code() -> uint64_t;
auto get_verify_result(const_session_t session) -> std::int64_t;
auto get_error() -> uint64_t;

} // namespace tls
#endif

namespace detail {

inline auto set_socket_opt_impl(socket_t sock, int level, int optname,
                                const void *optval, socklen_t optlen) -> bool {
  return setsockopt(sock, level, optname, optval, optlen) == 0;
}

inline auto set_socket_opt_time(socket_t sock, int level, int optname,
                                SocketTimeout timeout) -> bool {
  timeval timeout_value{};
  timeout_value.tv_sec =
      static_cast<decltype(timeout_value.tv_sec)>(timeout.seconds);
  timeout_value.tv_usec =
      static_cast<decltype(timeout_value.tv_usec)>(timeout.microseconds);
  return set_socket_opt_impl(sock, level, optname, &timeout_value,
                             sizeof(timeout_value));
}

inline auto is_hex(char character, int &hex_value) -> bool {
  if (is_ascii_digit(character)) {
    hex_value = character - '0';
    return true;
  }
  if ('A' <= character && character <= 'F') {
    hex_value = character - 'A' + 10;
    return true;
  }
  if ('a' <= character && character <= 'f') {
    hex_value = character - 'a' + 10;
    return true;
  }
  return false;
}

inline auto from_hex_to_i(const std::string &input, size_t position,
                          size_t digit_count, int &value) -> bool {
  if (position >= input.size()) {
    return false;
  }

  value = 0;
  for (; digit_count != 0U; position++, digit_count--) {
    if (position >= input.size() || input[position] == 0) {
      return false;
    }
    auto hex_value = 0;
    if (is_hex(input[position], hex_value)) {
      value = (value * 16) + hex_value;
    } else {
      return false;
    }
  }
  return true;
}

inline auto from_i_to_hex(size_t value) -> std::string {
  constexpr size_t hex_digit_mask = 15;
  constexpr size_t hex_shift_bits = 4;
  constexpr std::string_view charset = "0123456789abcdef";
  std::string ret;
  while (true) {
    ret.push_back(charset[value & hex_digit_mask]);
    value >>= hex_shift_bits;
    if (value == 0) {
      break;
    }
  }
  std::ranges::reverse(ret);
  return ret;
}

inline auto fits_in_size_t(uint64_t value) -> bool {
  return static_cast<uint64_t>(static_cast<size_t>(value)) == value;
}

inline auto to_utf8(int code, std::span<char, 4> buff) -> size_t {
  constexpr uint32_t utf8_two_byte_lead = 0xC0;
  constexpr uint32_t utf8_three_byte_lead = 0xE0;
  constexpr uint32_t utf8_four_byte_lead = 0xF0;
  constexpr uint32_t utf8_continuation_byte = 0x80;
  constexpr uint32_t utf8_payload_mask = 0x3F;
  constexpr uint32_t utf8_ascii_payload_mask = 0x7F;
  constexpr uint32_t utf8_two_byte_payload_mask = 0x1F;
  constexpr uint32_t utf8_three_byte_payload_mask = 0xF;
  constexpr uint32_t utf8_four_byte_payload_mask = 0x7;
  constexpr uint32_t utf8_two_byte_payload_shift = 6;
  constexpr uint32_t utf8_three_byte_payload_shift = 12;
  constexpr uint32_t utf8_four_byte_payload_shift = 18;
  constexpr int unicode_surrogate_start = 0xD800;
  constexpr int unicode_surrogate_end = 0xE000;
  constexpr int unicode_max_code_point = 0x110000;
  auto const unsigned_code = static_cast<uint32_t>(code);

  if (code < 0x0080) {
    buff[0] = static_cast<char>(unsigned_code & utf8_ascii_payload_mask);
    return 1;
  }
  if (code < 0x0800) {
    buff[0] = static_cast<char>(
        utf8_two_byte_lead | ((unsigned_code >> utf8_two_byte_payload_shift) &
                              utf8_two_byte_payload_mask));
    buff[1] = static_cast<char>(utf8_continuation_byte |
                                (unsigned_code & utf8_payload_mask));
    return 2;
  }
  if (code >= unicode_surrogate_start && code < unicode_surrogate_end) {
    return 0;
  }
  if (code < 0x10000) {
    buff[0] =
        static_cast<char>(utf8_three_byte_lead |
                          ((unsigned_code >> utf8_three_byte_payload_shift) &
                           utf8_three_byte_payload_mask));
    buff[1] = static_cast<char>(
        utf8_continuation_byte |
        ((unsigned_code >> utf8_two_byte_payload_shift) & utf8_payload_mask));
    buff[2] = static_cast<char>(utf8_continuation_byte |
                                (unsigned_code & utf8_payload_mask));
    return 3;
  }
  if (code < unicode_max_code_point) {
    buff[0] = static_cast<char>(
        utf8_four_byte_lead | ((unsigned_code >> utf8_four_byte_payload_shift) &
                               utf8_four_byte_payload_mask));
    buff[1] = static_cast<char>(
        utf8_continuation_byte |
        ((unsigned_code >> utf8_three_byte_payload_shift) & utf8_payload_mask));
    buff[2] = static_cast<char>(
        utf8_continuation_byte |
        ((unsigned_code >> utf8_two_byte_payload_shift) & utf8_payload_mask));
    buff[3] = static_cast<char>(utf8_continuation_byte |
                                (unsigned_code & utf8_payload_mask));
    return 4;
  }

  return 0;
}

inline auto to_utf8(int code, char *buff) -> size_t {
  return to_utf8(code, std::span<char, 4>{buff, 4});
}

} // namespace detail

namespace detail {

inline auto base64_encode(const std::string &in) -> std::string {
  constexpr uint32_t base64_index_mask = 0x3F;
  constexpr std::string_view lookup =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  std::string out;
  out.reserve(in.size());

  uint32_t val = 0;
  auto valb = -6;
  constexpr unsigned int byte_shift = 8;

  for (auto input_byte : in) {
    val = (val << byte_shift) + static_cast<uint8_t>(input_byte);
    valb += 8;
    while (valb >= 0) {
      out.push_back(
          lookup[(val >> static_cast<unsigned int>(valb)) & base64_index_mask]);
      valb -= 6;
    }
  }

  if (valb > -6) {
    out.push_back(
        lookup[((val << byte_shift) >> static_cast<unsigned int>(valb + 8)) &
               base64_index_mask]);
  }

  while ((out.size() % 4) != 0U) {
    out.push_back('=');
  }

  return out;
}

inline void fill_random_bytes(std::span<char> out) {
  thread_local std::random_device rd;
  size_t filled = 0;
  while (filled < out.size()) {
    auto random_value = rd();
    for (size_t byte_index = 0;
         byte_index < sizeof(random_value) && filled < out.size();
         ++byte_index, ++filled) {
      auto const byte = static_cast<unsigned char>(
          (random_value >> (byte_index * 8)) & 0xFFU);
      out[filled] = std::bit_cast<char>(byte);
    }
  }
}

} // namespace detail

namespace detail {

inline void append_percent_encoded_byte(std::string &result,
                                        unsigned char byte) {
  constexpr std::string_view digits = "0123456789ABCDEF";
  auto const value = static_cast<unsigned int>(byte);
  result += '%';
  result += digits[value >> 4U];
  result += digits[value & 0x0FU];
}

inline auto encode_path(const std::string &path) -> std::string {
  std::string result;
  result.reserve(path.size());

  for (size_t position = 0; position < path.size() && path[position] != '\0';
       position++) {
    switch (path[position]) {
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
      auto byte = static_cast<uint8_t>(path[position]);

      if (byte < 0x20 || byte == 0x7f || byte >= 0x80) {
        append_percent_encoded_byte(result, byte);
      } else {
        result += path[position];
      }
      break;
    }
  }

  return result;
}

inline auto is_space_or_tab(char character) -> bool {
  return character == ' ' || character == '\t';
}

template <typename T>
inline auto parse_header(std::string_view header, T fn) -> bool;

template <typename T>
inline auto parse_header(std::string_view header, T fn) -> bool {
  while (!header.empty() && is_space_or_tab(header.back())) {
    header.remove_suffix(1);
  }

  auto const colon_position = header.find(':');
  if (colon_position == std::string_view::npos) {
    return false;
  }

  auto name = std::string(header.substr(0, colon_position));
  if (!detail::fields::is_field_name(name)) {
    return false;
  }

  auto const key_len = colon_position;
  if (key_len == 0) {
    return false;
  }

  auto value_start = colon_position + 1;
  while (value_start < header.size() && is_space_or_tab(header[value_start])) {
    ++value_start;
  }

  auto key = std::string(header.substr(0, key_len));
  auto val = std::string(header.substr(value_start));
  if (!detail::fields::is_field_value(val)) {
    return false;
  }

  fn(key, val);
  return true;
}

inline auto parse_trailers(stream_line_reader &line_reader, Headers &dest,
                           const Headers &src_headers) -> bool {

  thread_local const case_ignore::unordered_set<std::string>
      prohibited_trailers = {"transfer-encoding",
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

    split(trailer_header, ',', [&](std::string_view field) {
      if (declared_trailers.size() >= CPPHTTPLIB_HEADER_MAX_COUNT) {
        return;
      }
      std::string const key(field);
      if (!prohibited_trailers.contains(key)) {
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
    auto const line = std::string_view(
        line_reader.ptr(), line_reader.size() - line_terminator_len);
    if (!parse_header(line,
                      [&](const std::string &key, const std::string &val) {
                        if (declared_trailers.contains(key)) {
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

inline auto trim_view(std::string_view input) -> std::string_view {
  while (!input.empty() && is_space_or_tab(input.front())) {
    input.remove_prefix(1);
  }
  while (!input.empty() && is_space_or_tab(input.back())) {
    input.remove_suffix(1);
  }
  return input;
}

inline auto trim_copy(std::string_view input) -> std::string {
  return std::string(trim_view(input));
}

inline auto trim_double_quotes_copy(const std::string &value) -> std::string {
  if (value.length() >= 2 && value.front() == '"' && value.back() == '"') {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

inline auto unquote_param(const std::string &value) -> std::string {
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
    return value;
  }
  std::string unquoted_value;
  for (size_t position = 1; position + 1 < value.size(); position++) {
    if (value[position] == '\\' && position + 2 < value.size() &&
        (value[position + 1] == '"' || value[position + 1] == '\\')) {
      position++;
    }
    unquoted_value += value[position];
  }
  return unquoted_value;
}

inline void
divide(std::string_view input, char delimiter,
       const std::function<void(std::string_view, std::string_view)> &fn) {
  auto const delimiter_position = input.find(delimiter);
  auto const lhs = input.substr(0, delimiter_position);
  auto const rhs = delimiter_position == std::string_view::npos
                       ? std::string_view{}
                       : input.substr(delimiter_position + 1);
  fn(lhs, rhs);
}

inline void
divide(const std::string &value, char delimiter,
       const std::function<void(std::string_view, std::string_view)> &fn) {
  divide(std::string_view(value), delimiter, fn);
}

inline void split(std::string_view input, char delimiter,
                  const std::function<void(std::string_view)> &fn) {
  split(input, delimiter, (std::numeric_limits<size_t>::max)(), fn);
}

inline void split(std::string_view input, char delimiter, size_t max_parts,
                  const std::function<void(std::string_view)> &fn) {
  size_t position = 0;
  size_t segment_begin = 0;
  size_t part_count = 1;

  while (position < input.size()) {
    if (input[position] == delimiter && part_count < max_parts) {
      auto segment =
          trim_view(input.substr(segment_begin, position - segment_begin));
      if (!segment.empty()) {
        fn(segment);
      }
      segment_begin = position + 1;
      part_count++;
    }
    position++;
  }

  if (position != 0U) {
    auto segment =
        trim_view(input.substr(segment_begin, position - segment_begin));
    if (!segment.empty()) {
      fn(segment);
    }
  }
}

inline void split_unquoted(std::string_view input, char delimiter,
                           size_t max_parts,
                           const std::function<void(std::string_view)> &fn) {
  size_t position = 0;
  size_t segment_begin = 0;
  size_t part_count = 1;
  auto in_quotes = false;

  while (position < input.size()) {
    if (in_quotes && input[position] == '\\' && position + 1 < input.size()) {
      position++;
    } else if (input[position] == '"') {
      in_quotes = !in_quotes;
    } else if (input[position] == delimiter && !in_quotes &&
               part_count < max_parts) {
      auto segment =
          trim_view(input.substr(segment_begin, position - segment_begin));
      if (!segment.empty()) {
        fn(segment);
      }
      segment_begin = position + 1;
      part_count++;
    }
    position++;
  }

  if (position != 0U) {
    auto segment =
        trim_view(input.substr(segment_begin, position - segment_begin));
    if (!segment.empty()) {
      fn(segment);
    }
  }
}

inline void split_unquoted(std::string_view input, char delimiter,
                           const std::function<void(std::string_view)> &fn) {
  split_unquoted(input, delimiter, (std::numeric_limits<size_t>::max)(), fn);
}

inline auto divide_param_pair(std::string_view input)
    -> std::pair<std::string, std::string> {
  std::pair<std::string, std::string> result;
  divide(input, '=',
         [&](std::string_view key_part, std::string_view value_part) {
           result.first = trim_copy(key_part);
           result.second = trim_copy(value_part);
         });
  return result;
}

inline auto split_find(std::string_view input, char delimiter, size_t max_parts,
                       const std::function<bool(std::string_view)> &fn)
    -> bool {
  size_t position = 0;
  size_t segment_begin = 0;
  size_t part_count = 1;

  while (position < input.size()) {
    if (input[position] == delimiter && part_count < max_parts) {
      auto segment =
          trim_view(input.substr(segment_begin, position - segment_begin));
      if (!segment.empty()) {
        auto found = fn(segment);
        if (found) {
          return true;
        }
      }
      segment_begin = position + 1;
      part_count++;
    }
    position++;
  }

  if (position != 0U) {
    auto segment =
        trim_view(input.substr(segment_begin, position - segment_begin));
    if (!segment.empty()) {
      auto found = fn(segment);
      if (found) {
        return true;
      }
    }
  }

  return false;
}

inline auto split_find(std::string_view input, char delimiter,
                       const std::function<bool(std::string_view)> &fn)
    -> bool {
  return split_find(input, delimiter, (std::numeric_limits<size_t>::max)(), fn);
}

inline stream_line_reader::stream_line_reader(Stream &strm, char *fixed_buffer,
                                              size_t fixed_buffer_size)
    : strm_(strm), fixed_buffer_(fixed_buffer),
      fixed_buffer_size_(fixed_buffer_size) {}

inline auto stream_line_reader::ptr() const -> const char * {
  if (growable_buffer_.empty()) {
    return fixed_buffer_;
  }
  return growable_buffer_.data();
}

inline auto stream_line_reader::size() const -> size_t {
  if (growable_buffer_.empty()) {
    return fixed_buffer_used_size_;
  }
  return growable_buffer_.size();
}

inline auto stream_line_reader::end_with_crlf() const -> bool {
  auto const line_size = size();
  return line_size >= 2 && std::string_view(ptr(), line_size).ends_with("\r\n");
}

inline auto stream_line_reader::getline() -> bool {
  fixed_buffer_used_size_ = 0;
  growable_buffer_.clear();

#ifndef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
  char prev_byte = 0;
#endif

  for (size_t i = 0;; i++) {

    size_t buffered_size = 0;
    if (const auto *buffered = strm_.buffered_data(buffered_size)) {
      auto const buffered_view = std::string_view(buffered, buffered_size);
      auto take = buffered_size;
      auto terminated = false;

      for (size_t at = 0; at < buffered_size;) {
        auto const pos = buffered_view.find('\n', at);
        if (pos == std::string_view::npos) {
          break;
        }
#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
        take = pos + 1;
        terminated = true;
        break;
#else

        if ((pos > 0 ? buffered_view[pos - 1] : prev_byte) == '\r') {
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
      prev_byte = buffered_view[take - 1];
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
    char byte = 0;
    auto bytes_read = strm_.read(&byte, 1);

    if (bytes_read < 0) {
      return false;
    }
    if (bytes_read == 0) {
      if (i == 0) {
        return false;
      }
      break;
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

inline void stream_line_reader::append(char character) {
  append(&character, 1);
}

inline void stream_line_reader::append(const char *data, size_t size) {

  if (growable_buffer_.empty() &&
      fixed_buffer_used_size_ + size < fixed_buffer_size_) {
    auto fixed_buffer = std::span<char>(fixed_buffer_, fixed_buffer_size_);
    memcpy(fixed_buffer.subspan(fixed_buffer_used_size_, size).data(), data,
           size);
    fixed_buffer_used_size_ += size;
    fixed_buffer[fixed_buffer_used_size_] = '\0';
  } else {

    if (growable_buffer_.empty()) {
      growable_buffer_.assign(fixed_buffer_, fixed_buffer_used_size_);
    }
    growable_buffer_.append(data, size);
  }
}

inline mmap::mmap(const char *path) { open(path); }

inline mmap::~mmap() { close(); }

inline auto mmap::open(const char *path) -> bool {
  close();

  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg, hicpp-vararg): POSIX open is variadic.
  fd_ = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd_ == -1) {
    return false;
  }

  struct stat sb{};
  if (fstat(fd_, &sb) == -1 || !S_ISREG(sb.st_mode) ||
      !fits_in_size_t(static_cast<uint64_t>(sb.st_size))) {
    close();
    return false;
  }
  size_ = static_cast<size_t>(sb.st_size);

  return true;
}

inline auto mmap::is_open() const -> bool { return fd_ != -1; }

inline auto mmap::size() const -> size_t { return size_; }

inline void mmap::close() {
  if (fd_ != -1) {
    ::close(fd_);
    fd_ = -1;
  }
  size_ = 0;
}
inline auto close_socket(socket_t sock) noexcept -> int { return close(sock); }

template <typename T> inline auto handle_EINTR(T fn) -> ssize_t {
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

inline auto mmap::read(size_t offset, char *buf, size_t len) const -> size_t {
  if (offset >= size_) {
    return 0;
  }
  len = (std::min)(len, size_ - offset);
  auto bytes_read = handle_EINTR([&]() {
    // NOLINTNEXTLINE(misc-include-cleaner): pread requires POSIX off_t.
    return ::pread(fd_, buf, len, static_cast<off_t>(offset));
  });
  return bytes_read > 0 ? static_cast<size_t>(bytes_read) : 0;
}

inline auto read_socket(socket_t sock, void *ptr, size_t size, int flags)
    -> ssize_t {
  return handle_EINTR([&]() { return recv(sock, ptr, size, flags); });
}

inline auto send_socket(socket_t sock, const void *ptr, size_t size, int flags)
    -> ssize_t {
  return handle_EINTR([&]() { return send(sock, ptr, size, flags); });
}

inline auto poll_wrapper(struct pollfd *fds, nfds_t nfds, int timeout) -> int {
  return ::poll(fds, nfds, timeout);
}

inline auto select_impl(socket_t sock, std::int16_t events, time_t sec,
                        time_t usec) -> ssize_t {
  struct pollfd pfd{};
  pfd.fd = sock;
  pfd.events = events;
  pfd.revents = 0;

  auto timeout = sec < 0
                     ? -1
                     : static_cast<int>((sec * milliseconds_per_second) +
                                        (usec / microseconds_per_millisecond));

  return handle_EINTR([&]() { return poll_wrapper(&pfd, 1, timeout); });
}

inline auto select_read(socket_t sock, time_t sec, time_t usec) -> ssize_t {
  return select_impl(sock, POLLIN, sec, usec);
}

inline auto select_write(socket_t sock, time_t sec, time_t usec) -> ssize_t {
  return select_impl(sock, POLLOUT, sec, usec);
}

inline auto deadline_after(time_t sec, time_t usec)
    -> std::chrono::steady_clock::time_point {
  auto now = std::chrono::steady_clock::now();
  auto never = (std::chrono::steady_clock::time_point::max)();
  if (sec < 0 ||
      sec >= std::chrono::duration_cast<std::chrono::seconds>(never - now)
                 .count()) {
    return never;
  }
  return now + std::chrono::seconds(sec) + std::chrono::microseconds(usec);
}

inline auto poll_until(struct pollfd *fds, nfds_t nfds,
                       std::chrono::steady_clock::time_point deadline,
                       const std::function<bool()> &interrupted = nullptr)
    -> ssize_t {
  assert(nfds > 0);
  const auto never = (std::chrono::steady_clock::time_point::max)();
  constexpr auto slice_msec = 100;
  while (!(interrupted && interrupted())) {
    auto timeout = -1;
    auto last = true;
    if (deadline != never) {
      auto left_usec = std::chrono::duration_cast<std::chrono::microseconds>(
                           deadline - std::chrono::steady_clock::now())
                           .count();

      auto left_msec =
          (std::max)((left_usec + microseconds_per_millisecond - 1) /
                         microseconds_per_millisecond,
                     decltype(left_usec){0});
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

inline auto select_until(socket_t sock, std::int16_t events,
                         std::chrono::steady_clock::time_point deadline,
                         const std::function<bool()> &interrupted = nullptr)
    -> ssize_t {
  struct pollfd pfd{};
  pfd.fd = sock;
  pfd.events = events;
  pfd.revents = 0;
  return poll_until(&pfd, 1, deadline, interrupted);
}

inline auto select_interruptible(socket_t sock, std::int16_t events, time_t sec,
                                 time_t usec,
                                 const std::function<bool()> &interrupted)
    -> ssize_t {
  if (!interrupted) {
    return select_impl(sock, events, sec, usec);
  }
  return select_until(sock, events, deadline_after(sec, usec), interrupted);
}

inline auto select_read_interruptible(socket_t sock, time_t sec, time_t usec,
                                      const std::function<bool()> &interrupted)
    -> ssize_t {
  return select_interruptible(sock, POLLIN, sec, usec, interrupted);
}

inline auto is_socket_alive(socket_t sock) -> bool {
  const auto val = detail::select_read(sock, 0, 0);
  if (val == 0) {
    return true;
  }
  if (val < 0 && errno == EBADF) {
    return false;
  }
  char buf{};
  return detail::read_socket(sock, &buf, sizeof(buf), MSG_PEEK) > 0;
}

class SocketStream final : public Stream {
public:
  SocketStream(const SocketStream &) = delete;
  auto operator=(const SocketStream &) -> SocketStream & = delete;
  SocketStream(SocketStream &&) = delete;
  auto operator=(SocketStream &&) -> SocketStream & = delete;

  SocketStream(socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
               time_t write_timeout_sec, time_t write_timeout_usec,
               time_t max_timeout_msec = 0,
               std::chrono::time_point<std::chrono::steady_clock> start_time =
                   (std::chrono::steady_clock::time_point::min)());
  ~SocketStream() override;

  [[nodiscard]] auto is_readable() const -> bool override;
  [[nodiscard]] auto wait_readable() const -> bool override;
  [[nodiscard]] auto wait_writable() const -> bool override;
  [[nodiscard]] auto is_peer_alive() const -> bool override;
  auto read(char *ptr, size_t size) -> ssize_t override;
  auto write(const char *ptr, size_t size) -> ssize_t override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  [[nodiscard]] auto socket() const -> socket_t override;
  [[nodiscard]] auto duration() const -> time_t override;
  using Stream::set_read_timeout;
  void set_read_timeout(time_t sec, time_t usec) override;
  void set_max_timeout(time_t msec) override;
  void set_read_interrupt(const std::function<bool()> &interrupted) override;
  auto buffered_data(size_t &size) const -> const char * override;
  void consume_buffered(size_t size) override;

private:
  [[nodiscard]] auto ensure_readable() const -> bool;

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
  static const size_t read_buff_size_ = 1024L * 4;
};

inline auto process_client_socket(
    socket_t sock, time_t read_timeout_sec, time_t read_timeout_usec,
    time_t write_timeout_sec, time_t write_timeout_usec,
    time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    const std::function<bool(Stream &)> &callback) -> bool {
  SocketStream strm(sock, read_timeout_sec, read_timeout_usec,
                    write_timeout_sec, write_timeout_usec, max_timeout_msec,
                    start_time);
  return callback(strm);
}

inline auto shutdown_socket(socket_t sock) noexcept -> int {
  return shutdown(sock, SHUT_RDWR);
}

inline auto escape_abstract_namespace_unix_domain(const std::string &input)
    -> std::string {
  if (input.size() > 1 && input[0] == '\0') {
    auto ret = input;
    ret[0] = '@';
    return ret;
  }
  return input;
}

inline auto unescape_abstract_namespace_unix_domain(const std::string &input)
    -> std::string {
  if (input.size() > 1 && input[0] == '@') {
    auto ret = input;
    ret[0] = '\0';
    return ret;
  }
  return input;
}

inline void freeaddrinfo_with_timeout(struct addrinfo *res) {
  if (res != nullptr) {
    freeaddrinfo(res);
  }
}

inline auto getaddrinfo_with_timeout(const char *node, const char *service,
                                     const struct addrinfo *hints,
                                     struct addrinfo **res, time_t timeout_sec)
    -> int {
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

    *current =
        static_cast<struct addrinfo *>(std::malloc(sizeof(struct addrinfo)));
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

    (*current)->ai_addr =
        static_cast<struct sockaddr *>(std::malloc(sockaddr_len));
    if (!(*current)->ai_addr) {
      freeaddrinfo(result_addrinfo);
      CFRelease(context.addresses);
      CFRelease(host_ref);
      return EAI_MEMORY;
    }
    memcpy((*current)->ai_addr, sockaddr_ptr, sockaddr_len);

    if (service && *service) {
      int port = 0;
      if (parse_port(std::string_view(service, strlen(service)), port)) {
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

inline auto create_socket_for(const struct addrinfo &ai, bool tcp_nodelay,
                              bool ipv6_v6only,
                              const SocketOptions &socket_options) -> socket_t {
  if (ai.ai_family == AF_UNIX) {
#ifdef SOCK_CLOEXEC
    auto sock =
        socket(ai.ai_family,
               static_cast<int>(static_cast<unsigned int>(ai.ai_socktype) |
                                static_cast<unsigned int>(SOCK_CLOEXEC)),
               ai.ai_protocol);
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
      socket(ai.ai_family,
             static_cast<int>(static_cast<unsigned int>(ai.ai_socktype) |
                              static_cast<unsigned int>(SOCK_CLOEXEC)),
             ai.ai_protocol);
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

template <typename Address>
inline auto as_sockaddr(Address *address) -> sockaddr * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket
  // APIs use sockaddr as the common address-buffer type.
  return reinterpret_cast<sockaddr *>(address);
}

template <typename Address>
inline auto as_sockaddr(const Address *address) -> const sockaddr * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket
  // APIs use sockaddr as the common address-buffer type.
  return reinterpret_cast<const sockaddr *>(address);
}

template <typename Open>
auto open_socket(const std::string &host, const std::string &ip, int port,
                 int address_family, int socket_flags, Open open,
                 time_t timeout_sec = 0) -> socket_t {

  const char *node = nullptr;
  struct addrinfo hints{};
  struct addrinfo *result = nullptr;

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
    std::ranges::copy(unescaped_host, std::begin(addr.sun_path));

    hints.ai_addr = as_sockaddr(&addr);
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

inline void set_nonblocking(socket_t sock, bool nonblocking) {
  auto flags = fcntl(sock, F_GETFL, 0);
  auto const unsigned_flags = static_cast<unsigned int>(flags);
  auto const nonblocking_flag = static_cast<unsigned int>(O_NONBLOCK);
  auto const updated_flags = nonblocking
                                 ? (unsigned_flags | nonblocking_flag)
                                 : (unsigned_flags & (~nonblocking_flag));
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg, hicpp-vararg): POSIX fcntl is variadic.
  fcntl(sock, F_SETFL, static_cast<int>(updated_flags));
}

inline auto is_connection_error() -> bool { return errno != EINPROGRESS; }

inline auto bind_ip_address(socket_t sock, const std::string &host) -> bool {
  struct addrinfo hints{};
  struct addrinfo *result = nullptr;

  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = 0;

  if (getaddrinfo_with_timeout(host.c_str(), "0", &hints, &result, 0) != 0) {
    return false;
  }

  auto se = detail::scope_exit([&] { freeaddrinfo_with_timeout(result); });

  auto ret = false;
  for (auto *rp = result; rp != nullptr; rp = rp->ai_next) {
    const auto &ai = *rp;
    if (::bind(sock, ai.ai_addr, static_cast<socklen_t>(ai.ai_addrlen)) == 0) {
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
inline auto if2ip(int address_family, const std::string &ifn) -> std::string {
  struct ifaddrs *ifap = nullptr;
  getifaddrs(&ifap);
  auto se = detail::scope_exit([&] { freeifaddrs(ifap); });

  std::string addr_candidate;
  for (auto *ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
    if ((ifa->ifa_addr != nullptr) && ifn == ifa->ifa_name &&
        (AF_UNSPEC == address_family ||
         std::cmp_equal(ifa->ifa_addr->sa_family, address_family))) {
      if (ifa->ifa_addr->sa_family == AF_INET) {
        struct sockaddr_in address{};
        std::memcpy(&address, ifa->ifa_addr, sizeof(address));
        std::array<char, INET_ADDRSTRLEN> buf{};
        if (inet_ntop(AF_INET, &address.sin_addr, buf.data(),
                      INET_ADDRSTRLEN) != nullptr) {
          return {buf.begin(), std::ranges::find(buf, '\0')};
        }
      } else if (ifa->ifa_addr->sa_family == AF_INET6) {
        struct sockaddr_in6 address{};
        std::memcpy(&address, ifa->ifa_addr, sizeof(address));
        if (!IN6_IS_ADDR_LINKLOCAL(&address.sin6_addr)) {
          std::array<char, INET6_ADDRSTRLEN> buf{};
          if (inet_ntop(AF_INET6, &address.sin6_addr, buf.data(),
                        INET6_ADDRSTRLEN) != nullptr) {

            auto s6_addr_head = address.sin6_addr.s6_addr[0];
            constexpr unsigned char unique_local_prefix = 0xfc;
            constexpr unsigned char unique_local_prefix_alternate = 0xfd;
            if (s6_addr_head == unique_local_prefix ||
                s6_addr_head == unique_local_prefix_alternate) {
              addr_candidate =
                  std::string(buf.begin(), std::ranges::find(buf, '\0'));
            } else {
              return {buf.begin(), std::ranges::find(buf, '\0')};
            }
          }
        }
      }
    }
  }
  return addr_candidate;
}
#endif

inline auto interleave_address_families(const struct addrinfo *list)
    -> std::vector<const struct addrinfo *> {
  std::vector<const struct addrinfo *> first;
  std::vector<const struct addrinfo *> other;
  for (const auto *rp = list; rp != nullptr; rp = rp->ai_next) {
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

inline auto connect_to_any(const std::vector<const struct addrinfo *> &addrs,
                           bool tcp_nodelay, bool ipv6_v6only,
                           const SocketOptions &socket_options,
                           const std::string &bind_ip, time_t timeout_sec,
                           time_t timeout_usec,
                           const std::function<bool()> &interrupted,
                           Error &error) -> socket_t {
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

    struct pollfd pfd{};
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
      if (it->revents == 0) {
        ++it;
        continue;
      }
      auto sock = it->fd;
      it = pending.erase(it);

      auto err = 0;
      socklen_t len = sizeof(err);
      if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &len) >= 0 &&
          (err == 0)) {
        return sock;
      }
      close_socket(sock);
      error = Error::Connection;
      next_start = clock::now();
    }
  }
}

inline auto create_client_socket(
    const std::string &host, const std::string &ip, int port,
    int address_family, bool tcp_nodelay, bool ipv6_v6only,
    SocketOptions socket_options, time_t connection_timeout_sec,
    time_t connection_timeout_usec, time_t read_timeout_sec,
    time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, const std::string &intf, Error &error,
    const std::function<bool()> &interrupted) -> socket_t {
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
  set_socket_opt_time(sock, SOL_SOCKET, SO_RCVTIMEO,
                      {read_timeout_sec, read_timeout_usec});
  set_socket_opt_time(sock, SOL_SOCKET, SO_SNDTIMEO,
                      {write_timeout_sec, write_timeout_usec});
  error = Error::Success;
  return sock;
}

inline auto get_ip_and_port(const struct sockaddr_storage &addr,
                            socklen_t addr_len, std::string &ip, int &port)
    -> bool {
  if (addr.ss_family == AF_INET) {
    struct sockaddr_in address{};
    std::memcpy(&address, &addr, sizeof(address));
    port = ntohs(address.sin_port);
  } else if (addr.ss_family == AF_INET6) {
    struct sockaddr_in6 address{};
    std::memcpy(&address, &addr, sizeof(address));
    port = ntohs(address.sin6_port);
  } else {
    return false;
  }

  std::array<char, NI_MAXHOST> ipstr{};
  if (getnameinfo(as_sockaddr(&addr), addr_len, ipstr.data(),
                  static_cast<socklen_t>(ipstr.size()), nullptr, 0,
                  NI_NUMERICHOST) != 0) {
    return false;
  }

  ip = ipstr.data();
  return true;
}

inline void get_local_ip_and_port(socket_t sock, std::string &ip, int &port) {
  struct sockaddr_storage addr{};
  socklen_t addr_len = sizeof(addr);
  if (getsockname(sock, as_sockaddr(&addr), &addr_len) == 0) {
    get_ip_and_port(addr, addr_len, ip, port);
  }
}

inline void get_remote_ip_and_port(socket_t sock, std::string &ip, int &port) {
  struct sockaddr_storage addr{};
  socklen_t addr_len = sizeof(addr);

  if (getpeername(sock, as_sockaddr(&addr), &addr_len) == 0) {
    if (addr.ss_family == AF_UNIX) {
      struct ucred ucred{};
      socklen_t len = sizeof(ucred);
      if (getsockopt(sock, SOL_SOCKET, SO_PEERCRED, &ucred, &len) == 0) {
        port = ucred.pid;
      }
      return;
    }
    get_ip_and_port(addr, addr_len, ip, port);
  }
}

inline auto
extract_media_type(const std::string &content_type,
                   std::map<std::string, std::string> *params = nullptr)
    -> std::string {

  auto media_type = content_type;
  auto semicolon_pos = media_type.find(';');
  if (semicolon_pos != std::string::npos) {
    auto param_str = media_type.substr(semicolon_pos + 1);
    media_type = media_type.substr(0, semicolon_pos);

    if (params != nullptr) {

      split_unquoted(param_str, ';', [&](std::string_view param) {
        auto [key, val] = divide_param_pair(param);

        if (!key.empty()) {
          params->emplace(case_ignore::to_lower(trim_copy(key)),
                          unquote_param(val));
        }
      });
    }
  }

  return trim_copy(media_type);
}

inline auto can_compress_content_type(const std::string &content_type) -> bool {

  auto mime_type = case_ignore::to_lower(extract_media_type(content_type));

  static const std::array<std::string_view, 11> compressible = {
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

  for (const auto type : compressible) {
    if (mime_type == type) {
      return true;
    }
  }
  return mime_type != "text/event-stream" && mime_type.starts_with("text/");
}

inline auto parse_quality(std::string_view input, std::string &token,
                          double &quality) -> bool {
  quality = 1.0;
  token.clear();

  std::string_view params;
  divide(input, ';', [&](std::string_view value, std::string_view options) {
    token = trim_copy(value);
    params = options;
  });

  if (token.empty()) {
    return false;
  }
  if (params.empty()) {
    return true;
  }

  bool invalid = false;
  split_find(params, ';', [&](std::string_view parameter) -> bool {
    if (parameter.size() < 2) {
      return false;
    }
    if ((parameter[0] != 'q' && parameter[0] != 'Q') || parameter[1] != '=') {
      return false;
    }

    auto value = trim_view(parameter.substr(2));
    if (value.empty()) {
      invalid = true;
      return true;
    }

    double parsed_quality = 0.0;
    auto const result = from_chars(value, parsed_quality);
    if (result.ec != std::errc{} || result.parsed_chars != value.size() ||
        parsed_quality < 0.0 || parsed_quality > 1.0) {
      invalid = true;
      return true;
    }
    quality = parsed_quality;
    return true;
  });

  return !invalid;
}

inline auto is_gzip_encoding(const std::string &encoding) -> bool {
  return case_ignore::equal(encoding, "gzip") ||
         case_ignore::equal(encoding, "x-gzip");
}

inline auto is_zlib_encoding(const std::string &encoding) -> bool {
  return is_gzip_encoding(encoding) || case_ignore::equal(encoding, "deflate");
}

inline auto is_brotli_encoding(const std::string &encoding) -> bool {
  return case_ignore::equal(encoding, "br");
}

inline auto is_zstd_encoding(const std::string &encoding) -> bool {
  return case_ignore::equal(encoding, "zstd");
}

inline auto encoding_type(const Request &req, const std::string &content_type)
    -> EncodingType {
  if (!can_compress_content_type(content_type)) {
    return EncodingType::None;
  }

  auto accept_encoding =
      get_combined_header_value(req.headers, "Accept-Encoding");
  if (accept_encoding.empty()) {
    return EncodingType::None;
  }

  EncodingType best = EncodingType::None;
  double best_q = 0.0;

  auto priority = [](EncodingType encoding) -> int {
    switch (encoding) {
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
  split(accept_encoding, ',', [&](std::string_view encoding) {
    double quality = 1.0;
    if (!parse_quality(encoding, name, quality)) {
      return;
    }
    if (quality <= 0.0) {
      return;
    }

    EncodingType const type = EncodingType::None;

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

inline auto encoding_type(const Request &req, const Response &res,
                          const std::string &content_type) -> EncodingType {

  if (res.has_header("Content-Encoding")) {
    return EncodingType::None;
  }
  return encoding_type(req, content_type);
}

inline auto encoding_type(const Request &req, const Response &res)
    -> EncodingType {
  return encoding_type(req, res, res.get_header_value("Content-Type"));
}

inline auto nocompressor::compress(const char *data, size_t data_length,
                                   bool /*last*/, Callback callback) -> bool {
  if (data_length == 0U) {
    return true;
  }
  return callback(data, data_length);
}

inline auto is_known_content_encoding(const std::string &encoding) -> bool {
  return is_zlib_encoding(encoding) || is_brotli_encoding(encoding) ||
         is_zstd_encoding(encoding);
}

inline auto create_decompressor(const std::string & /*encoding*/)
    -> std::unique_ptr<decompressor> {
  return nullptr;
}

inline auto create_compressor()
    -> std::pair<std::unique_ptr<compressor>, const char *> {
  return {nullptr, nullptr};
}

inline auto is_prohibited_header_name(const std::string &name) -> bool {

  return case_ignore::equal(name, "REMOTE_ADDR") ||
         case_ignore::equal(name, "REMOTE_PORT") ||
         case_ignore::equal(name, "LOCAL_ADDR") ||
         case_ignore::equal(name, "LOCAL_PORT");
}

inline auto has_header(const Headers &headers, const std::string &key) -> bool {
  if (is_prohibited_header_name(key)) {
    return false;
  }
  return headers.find(key) != headers.end();
}

inline auto get_header_value(const Headers &headers, const std::string &key,
                             const char *def, size_t id) -> const char * {
  if (is_prohibited_header_name(key)) {
#ifndef CPPHTTPLIB_NO_EXCEPTIONS
    std::string const msg =
        "Prohibited header name '" + key + "' is specified.";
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

inline auto get_header_value_count(const Headers &headers,
                                   const std::string &key) -> size_t {
  return headers.count(key);
}

inline auto get_combined_header_value(const Headers &headers,
                                      const std::string &key) -> std::string {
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

inline auto has_header_token(const Headers &headers, const std::string &key,
                             std::string_view token) -> bool {

  auto rng = headers.equal_range(key);
  for (auto it = rng.first; it != rng.second; ++it) {
    const auto &value = it->second;
    if (split_find(value, ',', [&](std::string_view field) {
          return case_ignore::equal(field, token);
        })) {
      return true;
    }
  }
  return false;
}

inline void set_header(Headers &headers, const std::string &key,
                       const std::string &val) {
  if (fields::is_field_valid(key, val)) {
    headers.emplace(key, val);
  }
}

inline auto read_headers(Stream &strm, Headers &headers,
                         size_t max_field_length) -> bool {
  const auto bufsiz = 2048;
  std::array<char, bufsiz> buf{};
  stream_line_reader line_reader(strm, buf.data(), buf.size());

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

    auto const line = std::string_view(
        line_reader.ptr(), line_reader.size() - line_terminator_len);
    if (!parse_header(line,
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

inline auto parse_status_line(std::string_view line, std::string &version,
                              int &status, std::string &reason) -> bool {
  if (line.size() < 12 || !line.starts_with("HTTP/1.") ||
      (line[7] != '0' && line[7] != '1') || line[8] != ' ' ||
      !is_ascii_digit(line[9]) || !is_ascii_digit(line[10]) ||
      !is_ascii_digit(line[11])) {
    return false;
  }

  auto position = size_t{12};
  auto reason_begin = position;
  if (position < line.size() && line[position] == ' ') {
    reason_begin = ++position;
    auto const reason_end_position = line.find_first_of("\r\n", position);
    position = reason_end_position == std::string_view::npos
                   ? line.size()
                   : reason_end_position;
  }
  auto const reason_end = position;

#ifdef CPPHTTPLIB_ALLOW_LF_AS_LINE_TERMINATOR
  if (position < line.size() && line[position] == '\r') {
    ++position;
  }
#else
  if (position >= line.size() || line[position] != '\r') {
    return false;
  }
  ++position;
#endif
  if (position >= line.size() || line[position] != '\n') {
    return false;
  }
  ++position;
  if (position != line.size()) {
    return false;
  }

  version.assign(line.substr(0, 8));
  status = ((line[9] - '0') * status_code_hundreds_multiplier) +
           ((line[10] - '0') * 10) + (line[11] - '0');
  reason.assign(line.substr(reason_begin, reason_end - reason_begin));
  return true;
}

enum class ReadContentResult : std::uint8_t { Success, PayloadTooLarge, Error };

inline auto read_content_with_length(
    Stream &strm, size_t len, const ContentReceiverWithProgress &out,
    size_t payload_max_length = (std::numeric_limits<size_t>::max)())
    -> ReadContentResult {
  std::array<char, CPPHTTPLIB_RECV_BUFSIZ> buf{};

  detail::BodyReader br;
  br.stream = &strm;
  br.has_content_length = true;
  br.content_length = len;
  br.payload_max_length = payload_max_length;
  br.chunked = false;
  br.bytes_read = 0;
  br.last_error = Error::Success;

  size_t bytes_processed = 0;
  while (bytes_processed < len) {
    auto read_len = (len - bytes_processed);
    auto to_read = (std::min)(read_len, CPPHTTPLIB_RECV_BUFSIZ);
    auto bytes_read = detail::read_body_content(&strm, br, buf.data(), to_read);
    if (bytes_read <= 0) {

      if (br.last_error == Error::ExceedMaxPayloadSize) {
        return ReadContentResult::PayloadTooLarge;
      }
      return ReadContentResult::Error;
    }

    if (!out(buf.data(), static_cast<size_t>(bytes_read), bytes_processed,
             len)) {
      return ReadContentResult::Error;
    }
    bytes_processed += static_cast<size_t>(bytes_read);
  }

  return ReadContentResult::Success;
}

inline auto exceeds_payload_max_length(size_t current_size,
                                       size_t incoming_size,
                                       size_t payload_max_length) -> bool {
  return payload_max_length > 0 &&
         (current_size > payload_max_length ||
          incoming_size > payload_max_length - current_size);
}

inline auto read_content_without_length(Stream &strm, size_t payload_max_length,
                                        const ContentReceiverWithProgress &out)
    -> ReadContentResult {
  std::array<char, CPPHTTPLIB_RECV_BUFSIZ> buf{};
  size_t total_bytes_read = 0;
  for (;;) {
    auto bytes_read = strm.read(buf.data(), buf.size());
    if (bytes_read == 0) {
      return ReadContentResult::Success;
    }
    if (bytes_read < 0) {
      return ReadContentResult::Error;
    }

    if (exceeds_payload_max_length(total_bytes_read,
                                   static_cast<size_t>(bytes_read),
                                   payload_max_length)) {
      return ReadContentResult::PayloadTooLarge;
    }

    if (!out(buf.data(), static_cast<size_t>(bytes_read), total_bytes_read,
             0)) {
      return ReadContentResult::Error;
    }
    total_bytes_read += static_cast<size_t>(bytes_read);
  }

  return ReadContentResult::Success;
}

template <typename T>
inline auto read_content_chunked(Stream &strm, T &message,
                                 size_t payload_max_length,
                                 const ContentReceiverWithProgress &out)
    -> ReadContentResult {
  detail::ChunkedDecoder dec(strm);

  std::array<char, CPPHTTPLIB_RECV_BUFSIZ> buf{};
  size_t total_len = 0;

  for (;;) {
    size_t chunk_offset = 0;
    size_t chunk_total = 0;
    auto bytes_read =
        dec.read_payload(buf.data(), buf.size(), chunk_offset, chunk_total);
    if (bytes_read < 0) {
      return ReadContentResult::Error;
    }

    if (bytes_read == 0) {
      if (!dec.parse_trailers_into(message.trailers, message.headers)) {
        return ReadContentResult::Error;
      }
      return ReadContentResult::Success;
    }

    if (exceeds_payload_max_length(total_len, static_cast<size_t>(bytes_read),
                                   payload_max_length)) {
      return ReadContentResult::PayloadTooLarge;
    }

    if (!out(buf.data(), static_cast<size_t>(bytes_read), chunk_offset,
             chunk_total)) {
      return ReadContentResult::Error;
    }

    total_len += static_cast<size_t>(bytes_read);
  }
}

inline auto is_chunked_transfer_encoding(const Headers &headers) -> bool {

  auto rng = headers.equal_range("Transfer-Encoding");
  if (rng.first == rng.second) {
    return false;
  }

  std::string last_coding;

  for (auto it = rng.first; it != rng.second; ++it) {
    const auto &value = it->second;
    last_coding.clear();
    split(value, ',',
          [&](std::string_view coding) { last_coding.assign(coding); });
  }

  return case_ignore::equal(last_coding, "chunked");
}

template <typename T>
inline auto has_faulty_transfer_encoding(const T &msg) -> bool {
  return msg.has_header("Transfer-Encoding") &&
         (msg.has_header("Content-Length") || msg.version == "HTTP/1.0");
}

inline auto has_conflicting_content_length(const Headers &headers) -> bool {

  return has_header(headers, "Transfer-Encoding") &&
         get_header_value_u64(headers, "Content-Length", 0, 0) > 0;
}

inline auto response_read_error(const Stream &strm) -> Error {
  return strm.get_error() == Error::Timeout ? Error::Timeout : Error::Read;
}

inline auto wait_readable_error(const std::function<bool()> &interrupted)
    -> Error {
  return interrupted && interrupted() ? Error::Read : Error::Timeout;
}

template <typename T, typename U>
auto prepare_content_receiver(T &message, int &status,
                              const ContentReceiverWithProgress &receiver,
                              bool decompress, size_t payload_max_length,
                              bool &exceed_payload_max_length, U callback)
    -> bool {
  if (decompress) {
    auto encoding =
        get_combined_header_value(message.headers, "Content-Encoding");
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
        ContentReceiverWithProgress const out =
            [&](const char *buffer, size_t buffer_size, size_t offset,
                size_t total_length) {
              if (buffer_size > 0) {
                received = true;
              }
              return decompressor->decompress(
                  buffer, buffer_size,
                  [&](const char *decompressed_buffer,
                      size_t decompressed_size_now) {
                    if (exceeds_payload_max_length(decompressed_size,
                                                   decompressed_size_now,
                                                   payload_max_length)) {
                      exceed_payload_max_length = true;
                      return false;
                    }
                    decompressed_size += decompressed_size_now;
                    return receiver(decompressed_buffer, decompressed_size_now,
                                    offset, total_length);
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
      }
      status = StatusCode::InternalServerError_500;
      return false;
    }
  }

  ContentReceiverWithProgress const out = [&](const char *buffer,
                                              size_t buffer_size, size_t offset,
                                              size_t total_length) {
    return receiver(buffer, buffer_size, offset, total_length);
  };
  return callback(std::move(out));
}

template <typename T>
auto read_content(Stream &strm, T &message, size_t payload_max_length,
                  int &status, const BodyProgress &progress,
                  const ContentReceiverWithProgress &receiver, bool decompress)
    -> bool {
  bool exceed_payload_max_length = false;
  return prepare_content_receiver(
      message, status, std::move(receiver), decompress, payload_max_length,
      exceed_payload_max_length,
      [&](const ContentReceiverWithProgress &receive) {
        auto total = size_t{0};
        auto current = size_t{0};
        ContentReceiverWithProgress counted;
        if (progress) {
          counted = [&](const char *buffer, size_t buffer_size, size_t offset,
                        size_t total_length) {
            if (!receive(buffer, buffer_size, offset, total_length)) {
              return false;
            }
            current += buffer_size;
            return progress(current, total);
          };
        }
        const auto &out = progress ? counted : receive;

        auto ret = true;

        if (is_chunked_transfer_encoding(message.headers)) {
          auto result =
              read_content_chunked(strm, message, payload_max_length, out);
          if (result == ReadContentResult::Success) {
            ret = true;
          } else if (result == ReadContentResult::PayloadTooLarge) {
            exceed_payload_max_length = true;
            ret = false;
          } else {
            ret = false;
          }
        } else if (!has_header(message.headers, "Content-Length")) {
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
          auto len = get_header_value_u64(message.headers, "Content-Length",
                                          (std::numeric_limits<size_t>::max)(),
                                          is_invalid_value, 0);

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

inline auto write_request_line(Stream &strm, std::string_view method,
                               const std::string &path) -> ssize_t {

  if (!fields::is_token(method)) {
    return -1;
  }
  if (!fields::is_request_target(path)) {
    return -1;
  }

  std::string request_line(method);
  request_line += ' ';
  request_line += path;
  request_line += " HTTP/1.1\r\n";
  return strm.write(request_line.data(), request_line.size());
}

inline auto write_headers(Stream &strm, const Headers &headers) -> ssize_t {
  ssize_t write_len = 0;
  for (const auto &header : headers) {
    std::string line;
    line = header.first;
    line += ": ";
    line += header.second;
    line += "\r\n";

    auto len = strm.write(line.data(), line.size());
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

inline auto write_data(Stream &strm, std::string_view data) -> bool {
  size_t offset = 0;
  while (offset < data.size()) {
    auto const remaining = data.substr(offset);
    auto length = strm.write(remaining.data(), remaining.size());
    if (length < 0) {
      return false;
    }
    offset += static_cast<size_t>(length);
  }
  return true;
}

inline auto write_data(Stream &strm, const char *data, size_t data_length)
    -> bool {
  return data_length == 0
             ? true
             : write_data(strm, std::string_view(data, data_length));
}

inline auto content_provider_error(bool write_ok, bool canceled) -> Error {
  return write_ok || canceled ? Error::Canceled : Error::Write;
}

template <typename T>
inline auto write_content_with_progress(Stream &strm,
                                        const ContentProvider &content_provider,
                                        size_t offset, size_t length,
                                        T is_shutting_down,
                                        const BodyProgress &progress,
                                        Error &error) -> bool {
  size_t const end_offset = offset + length;
  size_t const start_offset = offset;
  auto ok = true;
  auto canceled = false;
  auto finished = false;
  DataSink data_sink;

  data_sink.write = [&](const char *data, size_t data_length) -> bool {
    if (ok) {

      if (data_length > end_offset - offset) {
        data_length = end_offset - offset;
        ok = false;
      }
      if (write_data(strm, data, data_length)) {
        offset += data_length;

        if (progress && data_length > 0 &&
            !progress(offset - start_offset, length)) {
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
    }
    if (!content_provider(offset, end_offset - offset, data_sink) || !ok) {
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
inline auto write_content(Stream &strm, const ContentProvider &content_provider,
                          size_t offset, size_t length, T is_shutting_down,
                          Error &error) -> bool {
  return write_content_with_progress<T>(strm, content_provider, offset, length,
                                        is_shutting_down, nullptr, error);
}

template <typename T>
inline auto write_content(Stream &strm, const ContentProvider &content_provider,
                          size_t offset, size_t length,
                          const T &is_shutting_down) -> bool {
  auto error = Error::Success;
  return write_content(strm, content_provider, offset, length, is_shutting_down,
                       error);
}

template <typename T, typename U>
inline auto write_content_chunked(Stream &strm,
                                  const ContentProvider &content_provider,
                                  const T &is_shutting_down, U &compressor,
                                  const BodyProgress &progress, Error &error)
    -> bool {
  auto offset = size_t{0};
  auto written = size_t{0};
  auto data_available = true;
  auto ok = true;
  auto canceled = false;
  DataSink data_sink;

  auto write_chunk = [&](const char *data, size_t data_length, bool last) {
    std::string payload;
    if (!compressor.compress(data, data_length, last,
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

  data_sink.write = [&](const char *data, size_t data_length) -> bool {
    if (ok && data_length > 0) {
      offset += data_length;
      if (!write_chunk(data, data_length, false)) {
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

    constexpr std::string_view done_marker = "0\r\n";
    if (!write_data(strm, done_marker.data(), done_marker.size())) {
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

    constexpr std::string_view crlf = "\r\n";
    if (!write_data(strm, crlf.data(), crlf.size())) {
      ok = false;
    }
  };

  data_sink.done = [&]() { done_with_trailer(nullptr); };

  data_sink.done_with_trailer = [&](const Headers &trailer) {
    done_with_trailer(&trailer);
  };

  while (data_available && !is_shutting_down()) {
    if (!strm.wait_writable() || !strm.is_peer_alive()) {
      error = Error::Write;
      return false;
    }
    if (!content_provider(offset, 0, data_sink) || !ok) {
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
inline auto write_content_chunked(Stream &strm,
                                  const ContentProvider &content_provider,
                                  const T &is_shutting_down, U &compressor)
    -> bool {
  auto error = Error::Success;
  return write_content_chunked(strm, content_provider, is_shutting_down,
                               compressor, nullptr, error);
}

template <typename T>
inline auto redirect(T &cli, Request &req, Response &res,
                     const std::string &path, const std::string &location,
                     Error &error) -> bool {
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

inline auto params_to_query_str(const Params &params) -> std::string {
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

inline void divide_query_pair(std::string_view pair, std::string &key,
                              std::string &value) {
  divide(pair, '=', [&](std::string_view lhs, std::string_view rhs) {
    key.assign(lhs);
    value.assign(rhs);
  });
}

inline void parse_query_text(const char *data, std::size_t size,
                             Params &params) {
  std::set<std::string> cache;
  split(std::string_view(data, size), '&', [&](std::string_view segment) {
    std::string kv(segment);
    if (cache.contains(kv)) {
      return;
    }
    cache.insert(std::move(kv));

    std::string key;
    std::string val;
    divide_query_pair(segment, key, val);

    if (!key.empty()) {
      params.emplace(decode_query_component(key), decode_query_component(val));
    }
  });
}

inline void parse_query_text(const std::string &query_text, Params &params) {
  parse_query_text(query_text.data(), query_text.size(), params);
}

inline auto normalize_query_string(const std::string &query) -> std::string {
  std::string result;
  split(query, '&', [&](std::string_view segment) {
    std::string key;
    std::string val;
    divide_query_pair(segment, key, val);

    if (!key.empty()) {
      auto decoded_key = decode_query_component(key);
      auto decoded_value = decode_query_component(val);

      if (!result.empty()) {
        result += '&';
      }
      result += encode_query_component(decoded_key);
      if (!val.empty() || segment.find('=') != std::string_view::npos) {
        result += '=';
        result += encode_query_component(decoded_value);
      }
    }
  });
  return result;
}

inline auto query_of(const std::string &path) -> std::string {
  auto fragment_pos = path.find('#');
  auto query_pos = path.find('?');
  return query_pos < fragment_pos
             ? path.substr(query_pos + 1, fragment_pos - query_pos - 1)
             : std::string();
}

inline auto encode_request_target(const std::string &uri, bool path_encode)
    -> std::string {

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

inline auto random_string(size_t length) -> std::string {
  constexpr std::string_view data =
      "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

  std::string result(length, '\0');
  fill_random_bytes(std::span<char>(result.data(), result.size()));
  for (auto &character : result) {
    character = data[static_cast<unsigned char>(character) % data.size()];
  }
  return result;
}

inline auto unescape_quoted_pairs(const std::string &input) -> std::string {
  std::string out;
  out.reserve(input.size());
  for (size_t position = 0; position < input.size(); position++) {
    if (input[position] == '\\' && position + 1 < input.size()) {
      out += input[++position];
    } else {
      out += input[position];
    }
  }
  return out;
}

inline auto escape_quoted_pairs(const std::string &input) -> std::string {
  std::string out;
  out.reserve(input.size());
  for (auto character : input) {
    if (character == '\\' || character == '"') {
      out += '\\';
    }
    out += character;
  }
  return out;
}

namespace fields {

inline auto is_token_char(char character) -> bool {
  return is_ascii_alnum(character) || character == '!' || character == '#' ||
         character == '$' || character == '%' || character == '&' ||
         character == '\'' || character == '*' || character == '+' ||
         character == '-' || character == '.' || character == '^' ||
         character == '_' || character == '`' || character == '|' ||
         character == '~';
}

inline auto is_token(std::string_view value) -> bool {
  return !value.empty() && std::ranges::all_of(value, is_token_char);
}

inline auto is_field_name(const std::string &name) -> bool {
  return is_token(name);
}

inline auto is_vchar(char character) -> bool {
  constexpr int max_visible_ascii_character = 126;
  return character >= 33 && character <= max_visible_ascii_character;
}

inline auto is_obs_text(char character) -> bool {
  return 128 <= static_cast<unsigned char>(character);
}

inline auto is_field_vchar(char character) -> bool {
  return is_vchar(character) || is_obs_text(character);
}

inline auto is_field_content(const std::string &value) -> bool {
  if (value.empty()) {
    return true;
  }

  if (value.size() == 1) {
    return is_field_vchar(value[0]);
  }
  if (value.size() == 2) {
    return is_field_vchar(value[0]) && is_field_vchar(value[1]);
  }
  size_t position = 0;

  if (!is_field_vchar(value[position])) {
    return false;
  }
  position++;

  while (position < value.size() - 1) {
    auto character = value[position++];
    if (character != ' ' && character != '\t' && !is_field_vchar(character)) {
      return false;
    }
  }

  return is_field_vchar(value.back());
}

inline auto is_field_value(const std::string &value) -> bool {
  return is_field_content(value);
}

inline auto is_field_valid(const std::string &name, const std::string &value)
    -> bool {
  return is_field_name(name) && is_field_value(value);
}

inline auto is_request_target(const std::string &target) -> bool {
  return std::ranges::all_of(target, is_field_vchar);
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

inline auto is_ip_address(const std::string &host) -> bool {
  struct in_addr addr4{};
  struct in6_addr addr6{};
  return inet_pton(AF_INET, host.c_str(), &addr4) == 1 ||
         inet_pton(AF_INET6, host.c_str(), &addr6) == 1;
}

inline auto apply_addr_map(const std::map<std::string, std::string> &addr_map,
                           const std::string &host)
    -> std::pair<std::string, std::string> {
  auto connect_host = host;
  std::string ip;

  auto it = addr_map.find(host);
  if (it == addr_map.end() || it->second.empty()) {
    return {std::move(connect_host), std::move(ip)};
  }

  if (is_ip_address(it->second)) {
    ip = it->second;
  } else {
    connect_host = it->second;
  }
  return {std::move(connect_host), std::move(ip)};
}

} // namespace detail

#ifdef CPPHTTPLIB_SSL_ENABLED
namespace detail {

class SSLSocketStream final : public Stream {
public:
  SSLSocketStream(const SSLSocketStream &) = delete;
  auto operator=(const SSLSocketStream &) -> SSLSocketStream & = delete;
  SSLSocketStream(SSLSocketStream &&) = delete;
  auto operator=(SSLSocketStream &&) -> SSLSocketStream & = delete;

  SSLSocketStream(
      socket_t sock, tls::session_t session, time_t read_timeout_sec,
      time_t read_timeout_usec, time_t write_timeout_sec,
      time_t write_timeout_usec, time_t max_timeout_msec = 0,
      std::chrono::time_point<std::chrono::steady_clock> start_time =
          (std::chrono::steady_clock::time_point::min)());
  ~SSLSocketStream() override;

  auto is_readable() const -> bool override;
  auto wait_readable() const -> bool override;
  auto wait_writable() const -> bool override;
  auto is_peer_alive() const -> bool override;
  auto read(char *ptr, size_t size) -> ssize_t override;
  auto write(const char *ptr, size_t size) -> ssize_t override;
  void get_remote_ip_and_port(std::string &ip, int &port) const override;
  void get_local_ip_and_port(std::string &ip, int &port) const override;
  auto socket() const -> socket_t override;
  auto duration() const -> time_t override;
  using Stream::set_read_timeout;
  void set_read_timeout(time_t sec, time_t usec) override;
  void set_max_timeout(time_t msec) override;
  void set_read_interrupt(const std::function<bool()> &interrupted) override;

  auto tls_error() const -> const tls::TlsError & { return tls_error_; }

private:
  [[nodiscard]] auto ensure_readable() const -> bool;
  auto is_peer_closed() const -> bool;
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
  mutable tls::TlsError tls_error_;
};

inline auto message_digest(const std::string &input, const EVP_MD *algorithm)
    -> std::string {
  auto context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>(
      EVP_MD_CTX_new(), EVP_MD_CTX_free);

  unsigned int hash_length = 0;
  std::array<unsigned char, EVP_MAX_MD_SIZE> hash{};

  EVP_DigestInit_ex(context.get(), algorithm, nullptr);
  EVP_DigestUpdate(context.get(), input.c_str(), input.size());
  EVP_DigestFinal_ex(context.get(), hash.data(), &hash_length);

  std::stringstream ss;
  for (auto index = 0U; index < hash_length; ++index) {
    ss << std::hex << std::setw(2) << std::setfill('0')
       << static_cast<unsigned int>(hash.at(index));
  }

  return ss.str();
}

inline auto MD5(const std::string &input) -> std::string {
  return message_digest(input, EVP_md5());
}

inline auto SHA_256(const std::string &input) -> std::string {
  return message_digest(input, EVP_sha256());
}

inline auto SHA_512(const std::string &input) -> std::string {
  return message_digest(input, EVP_sha512());
}

template <typename T>
inline auto process_client_socket_ssl(
    tls::session_t session, socket_t sock, time_t read_timeout_sec,
    time_t read_timeout_usec, time_t write_timeout_sec,
    time_t write_timeout_usec, time_t max_timeout_msec,
    std::chrono::time_point<std::chrono::steady_clock> start_time, T callback)
    -> bool {
  SSLSocketStream strm(sock, session, read_timeout_sec, read_timeout_usec,
                       write_timeout_sec, write_timeout_usec, max_timeout_msec,
                       start_time);
  return callback(strm);
}

using DigestHash = std::string (*)(const std::string &);

inline auto digest_hash(const std::string &algorithm) -> DigestHash {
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

inline auto select_digest_qop(const std::string &options) -> std::string {
  std::string qop;
  split(options, ',', [&](std::string_view option) {
    if (case_ignore::equal(option, "auth")) {
      qop = "auth";
    } else if (qop.empty() && case_ignore::equal(option, "auth-int")) {
      qop = "auth-int";
    }
  });
  return qop;
}

inline auto parse_www_authenticate(const Response &res,
                                   std::map<std::string, std::string> &auth,
                                   bool is_proxy) -> bool {
  const auto *auth_key = is_proxy ? "Proxy-Authenticate" : "WWW-Authenticate";
  auto combined = get_combined_header_value(res.headers, auth_key);
  if (combined.empty()) {
    return false;
  }

  auto answerable = [](const std::map<std::string, std::string> &challenge) {
    if (!challenge.contains("realm") || !challenge.contains("nonce")) {
      return false;
    }
    auto algo_it = challenge.find("algorithm");
    if (algo_it != challenge.end() && !digest_hash(algo_it->second)) {
      return false;
    }
    auto qop_it = challenge.find("qop");
    return qop_it == challenge.end() ||
           !select_digest_qop(qop_it->second).empty();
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

  split_unquoted(combined, ',', [&](std::string_view segment) {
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

inline auto make_digest_authentication_header(
    const Request &req, const std::string &uri,
    const std::map<std::string, std::string> &auth, size_t cnonce_count,
    const std::string &cnonce, const std::string &username,
    const std::string &password, bool is_proxy = false)
    -> std::pair<std::string, std::string> {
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
  auto hash_function = digest_hash(algo);
  assert(hash_function);

  std::string response;
  {
    auto A1 = username + ":" + auth.at("realm") + ":" + password;

    auto A2 = req.method + ":" + uri;
    if (qop == "auth-int") {
      A2 += ":" + hash_function(req.body);
    }

    if (qop.empty()) {
      response = hash_function(hash_function(A1) + ":" + auth.at("nonce") +
                               ":" + hash_function(A2));
    } else {
      response =
          hash_function(hash_function(A1) + ":" + auth.at("nonce") + ":" + nc +
                        ":" + cnonce + ":" + qop + ":" + hash_function(A2));
    }
  }

  auto opaque = (auth.contains("opaque")) ? auth.at("opaque") : "";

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

  const auto *key = is_proxy ? "Proxy-Authorization" : "Authorization";
  return std::make_pair(key, field);
}

inline auto load_client_ca_config(tls::ctx_t ctx,
                                  const std::string &ca_cert_file_path,
                                  const std::string &ca_cert_dir_path,
                                  SystemCAMode mode, uint64_t &backend_error)
    -> bool {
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

  auto has_custom_ca = !ca_cert_file_path.empty() || !ca_cert_dir_path.empty();
  if (mode == SystemCAMode::Enabled ||
      (mode == SystemCAMode::Auto && !has_custom_ca)) {
    if (!tls::load_system_certs(ctx)) {
      backend_error = tls::get_error();
    }
  }

  return ret;
}

inline auto pem_c_str(const char *pem, size_t len, std::string &buf) -> const
    char * {
  if ((pem == nullptr) || len == 0) {
    return pem;
  }
  buf.assign(pem, len);
  return buf.c_str();
}

struct ClientTlsSessionOptions {

  bool server_hostname_verification = true;
  std::function<bool()> interrupted;

  std::mutex *ctx_mutex = nullptr;
};

struct ClientTlsSessionError {
  Error error = Error::Success;
  int ssl_error = 0;
  uint64_t backend_error = 0;
};

inline auto setup_client_tls_session(
    const std::string &host, tls::ctx_t ctx, tls::session_t &session,
    socket_t sock, bool server_certificate_verification, time_t timeout_sec,
    time_t timeout_usec, ClientTlsSessionError *out_error = nullptr,
    const ClientTlsSessionOptions &options = ClientTlsSessionOptions())
    -> bool {
  using tls::connect_nonblocking;
  using tls::create_session;
  using tls::ErrorCode;
  using tls::free_cert;
  using tls::get_error;
  using tls::get_peer_cert;
  using tls::get_verify_result;
  using tls::hostname_mismatch_code;
  using tls::set_sni;
  using tls::set_verify_client;
  using tls::TlsError;
  using tls::verify_hostname;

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

  if (ctx == nullptr) {
    session = nullptr;
    return fail(Error::SSLConnection, 0, 0);
  }

  {
    std::unique_lock<std::mutex> guard;
    if (options.ctx_mutex != nullptr) {
      guard = std::unique_lock<std::mutex>(*options.ctx_mutex);
    }

    set_verify_client(ctx, server_certificate_verification);
    session = create_session(ctx, sock);
  }
  if (session == nullptr) {
    return fail(Error::SSLConnection, 0, get_error());
  }

  if (!is_ip_address(host)) {
    if (!set_sni(session, host.c_str(),
                 server_certificate_verification &&
                     options.server_hostname_verification)) {
      return fail(Error::SSLConnection, 0, get_error());
    }
  }

  TlsError tls_err;
  if (!connect_nonblocking(
          session, sock, {.seconds = timeout_sec, .microseconds = timeout_usec},
          &tls_err, options.interrupted)) {
    return fail_tls(tls_err.code, tls_err.backend_code);
  }

  if (server_certificate_verification) {
    auto verify_result = get_verify_result(session);
    if (verify_result != 0) {
      return fail_tls(ErrorCode::CertVerifyFailed,
                      static_cast<uint64_t>(verify_result));
    }

    auto *server_cert = get_peer_cert(session);
    if (server_cert == nullptr) {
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

inline auto set_socket_opt(socket_t sock, int level, int optname, int optval)
    -> bool {
  return detail::set_socket_opt_impl(sock, level, optname, &optval,
                                     sizeof(optval));
}

inline auto to_string(const Error error) -> std::string {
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

inline auto operator<<(std::ostream &os, const Error &obj) -> std::ostream & {
  os << to_string(obj);
  os << " (" << static_cast<std::underlying_type_t<Error>>(obj) << ')';
  return os;
}

inline auto hosted_at(const std::string &hostname) -> std::string {
  std::vector<std::string> addrs;
  hosted_at(hostname, addrs);
  if (addrs.empty()) {
    return {};
  }
  return addrs[0];
}

inline void hosted_at(const std::string &hostname,
                      std::vector<std::string> &addrs) {
  struct addrinfo hints{};
  struct addrinfo *result = nullptr;

  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = 0;

  if (detail::getaddrinfo_with_timeout(hostname.c_str(), nullptr, &hints,
                                       &result, 0) != 0) {
#if defined __linux__ && !defined __ANDROID__
    res_init();
#endif
    return;
  }
  auto se =
      detail::scope_exit([&] { detail::freeaddrinfo_with_timeout(result); });

  for (auto *rp = result; rp != nullptr; rp = rp->ai_next) {
    struct sockaddr_storage addr{};
    if (rp->ai_addrlen > sizeof(addr)) {
      continue;
    }
    std::memcpy(&addr, rp->ai_addr, rp->ai_addrlen);
    std::string ip;
    auto dummy = -1;
    if (detail::get_ip_and_port(addr, sizeof(struct sockaddr_storage), ip,
                                dummy)) {
      addrs.emplace_back(std::move(ip));
    }
  }
}

inline auto encode_path_component(const std::string &component) -> std::string {
  std::string result;
  result.reserve(component.size() * 3);

  for (const char character : component) {
    auto byte = static_cast<unsigned char>(character);

    if (detail::is_ascii_alnum(static_cast<char>(byte)) || byte == '-' ||
        byte == '.' || byte == '_' || byte == '~' || byte == '!' ||
        byte == '$' || byte == '&' || byte == '\'' || byte == '(' ||
        byte == ')' || byte == '*' || byte == '+' || byte == ',' ||
        byte == ';' || byte == '=' || byte == ':' || byte == '@') {
      result += static_cast<char>(byte);
    } else {
      detail::append_percent_encoded_byte(result, byte);
    }
  }
  return result;
}

inline auto decode_path_component(const std::string &component) -> std::string {
  std::string result;
  result.reserve(component.size());

  for (size_t index = 0; index < component.size(); index++) {
    if (component[index] == '%' && index + 1 < component.size()) {
      if (component[index + 1] == 'u') {

        auto val = 0;

        std::array<char, 4> buff{};
        size_t len = 0;
        if (detail::from_hex_to_i(component, index + 2, 4, val)) {
          len = detail::to_utf8(val, std::span<char, 4>(buff));
        }
        if (len > 0) {
          result.append(buff.data(), len);
          index += 5;
        } else {

          result += component[index];
        }
      } else {

        auto val = 0;
        if (detail::from_hex_to_i(component, index + 1, 2, val)) {

          result += static_cast<char>(val);
          index += 2;
        } else {
          result += component[index];
        }
      }
    } else {
      result += component[index];
    }
  }
  return result;
}

inline auto encode_query_component(const std::string &component,
                                   bool space_as_plus) -> std::string {
  std::string result;
  result.reserve(component.size() * 3);

  for (const char character : component) {
    auto byte = static_cast<unsigned char>(character);

    if (detail::is_ascii_alnum(static_cast<char>(byte)) || byte == '-' ||
        byte == '.' || byte == '_' || byte == '~') {
      result += static_cast<char>(byte);
      continue;
    }

    if (byte == ' ') {
      if (space_as_plus) {
        result += '+';
      } else {
        result += "%20";
      }
      continue;
    }

    if (byte == '+' && space_as_plus) {
      result += "%2B";
      continue;
    }

    if (byte == '!' || byte == '$' || byte == '\'' || byte == '(' ||
        byte == ')' || byte == '*' || byte == '+' || byte == ',' ||
        byte == ';' || byte == ':' || byte == '@' || byte == '/' ||
        byte == '?') {
      result += static_cast<char>(byte);
      continue;
    }
    detail::append_percent_encoded_byte(result, byte);
  }
  return result;
}

inline auto decode_query_component(const std::string &component,
                                   bool plus_as_space) -> std::string {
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

inline auto append_query_params(const std::string &path, const Params &params)
    -> std::string {

  auto fragment_pos = path.find('#');
  auto path_with_query = path.substr(0, fragment_pos);
  path_with_query += path_with_query.find('?') == std::string::npos ? '?' : '&';
  path_with_query += detail::params_to_query_str(params);
  if (fragment_pos != std::string::npos) {
    path_with_query.append(path, fragment_pos);
  }
  return path_with_query;
}

inline auto make_basic_authentication_header(const std::string &username,
                                             const std::string &password,
                                             bool is_proxy)
    -> std::pair<std::string, std::string> {
  auto field = "Basic " + detail::base64_encode(username + ":" + password);
  const auto *key = is_proxy ? "Proxy-Authorization" : "Authorization";
  return std::make_pair(key, std::move(field));
}

inline auto make_bearer_token_authentication_header(const std::string &token,
                                                    bool is_proxy = false)
    -> std::pair<std::string, std::string> {
  auto field = "Bearer " + token;
  const auto *key = is_proxy ? "Proxy-Authorization" : "Authorization";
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

inline auto Request::get_header_value_u64(const std::string &key, size_t def,
                                          size_t id) const -> size_t {
  return detail::get_header_value_u64(headers, key, def, id);
}

inline auto Request::has_header(const std::string &key) const -> bool {
  return detail::has_header(headers, key);
}

inline auto Request::get_header_value(const std::string &key, const char *def,
                                      size_t id) const -> std::string {
  return detail::get_header_value(headers, key, def, id);
}

inline auto Request::get_header_value_count(const std::string &key) const
    -> size_t {
  return detail::get_header_value_count(headers, key);
}

inline void Request::set_header(const std::string &key,
                                const std::string &val) {
  detail::set_header(headers, key, val);
}

inline auto Response::get_header_value_u64(const std::string &key, size_t def,
                                           size_t id) const -> size_t {
  return detail::get_header_value_u64(headers, key, def, id);
}

inline auto Response::has_header(const std::string &key) const -> bool {
  return headers.find(key) != headers.end();
}

inline auto Response::get_header_value(const std::string &key, const char *def,
                                       size_t id) const -> std::string {
  return detail::get_header_value(headers, key, def, id);
}

inline auto Response::get_header_value_count(const std::string &key) const
    -> size_t {
  return detail::get_header_value_count(headers, key);
}

inline void Response::set_header(const std::string &key,
                                 const std::string &val) {
  detail::set_header(headers, key, val);
}
inline auto Stream::write(const char *ptr) -> ssize_t {
  return write(ptr, strlen(ptr));
}

inline auto Stream::write(const std::string &data) -> ssize_t {
  return write(data.data(), data.size());
}

inline auto detail::BodyReader::read(char *buf, size_t len) -> ssize_t {
  if (stream == nullptr) {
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
    auto read_result = stream->read(buf, to_read);

    if (read_result < 0 || (read_result == 0 && has_content_length)) {
      last_error = stream->get_error();
      if (last_error == Error::Success) {
        last_error = Error::Read;
      }
    }
    if (read_result <= 0) {
      eof = true;
      return read_result;
    }

    bytes_read += static_cast<size_t>(read_result);
    if (has_content_length && bytes_read >= content_length) {
      eof = true;
    }
    if (payload_max_length > 0 && bytes_read > payload_max_length) {
      last_error = Error::ExceedMaxPayloadSize;
      eof = true;
      return -1;
    }
    return read_result;
  }

  if (!chunked_decoder) {
    chunked_decoder = std::make_unique<ChunkedDecoder>(*stream);
  }

  size_t chunk_offset = 0;
  size_t chunk_total = 0;
  auto payload_bytes_read =
      chunked_decoder->read_payload(buf, len, chunk_offset, chunk_total);
  if (payload_bytes_read < 0) {
    last_error = stream->get_error();
    if (last_error == Error::Success) {
      last_error = Error::Read;
    }
    eof = true;
    return payload_bytes_read;
  }

  if (payload_bytes_read == 0) {

    eof = true;
    return 0;
  }

  bytes_read += static_cast<size_t>(payload_bytes_read);
  if (payload_max_length > 0 && bytes_read > payload_max_length) {
    last_error = Error::ExceedMaxPayloadSize;
    eof = true;
    return -1;
  }
  return payload_bytes_read;
}

namespace detail {

inline void calc_actual_timeout(time_t max_timeout_msec, time_t duration_msec,
                                time_t timeout_sec, time_t timeout_usec,
                                time_t &actual_timeout_sec,
                                time_t &actual_timeout_usec) {
  auto timeout_msec = (timeout_sec * milliseconds_per_second) +
                      (timeout_usec / microseconds_per_millisecond);

  auto actual_timeout_msec =
      (std::min)(max_timeout_msec - duration_msec, timeout_msec);

  actual_timeout_msec = std::max<time_t>(actual_timeout_msec, 0);

  actual_timeout_sec = actual_timeout_msec / milliseconds_per_second;
  actual_timeout_usec = (actual_timeout_msec % milliseconds_per_second) *
                        microseconds_per_millisecond;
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

inline auto SocketStream::is_readable() const -> bool {
  return read_buff_off_ < read_buff_content_size_;
}

inline auto SocketStream::wait_readable() const -> bool {
  if (max_timeout_msec_ <= 0) {
    return select_read_interruptible(sock_, read_timeout_sec_,
                                     read_timeout_usec_, read_interrupted_) > 0;
  }

  time_t read_timeout_sec = 0;
  time_t read_timeout_usec = 0;
  calc_actual_timeout(max_timeout_msec_, duration(), read_timeout_sec_,
                      read_timeout_usec_, read_timeout_sec, read_timeout_usec);

  return select_read_interruptible(sock_, read_timeout_sec, read_timeout_usec,
                                   read_interrupted_) > 0;
}

inline auto SocketStream::wait_writable() const -> bool {
  return select_write(sock_, write_timeout_sec_, write_timeout_usec_) > 0;
}

inline auto SocketStream::ensure_readable() const -> bool {
  return wait_readable();
}

inline auto SocketStream::buffered_data(size_t &size) const -> const char * {
  size = read_buff_content_size_ - read_buff_off_;
  return size != 0U
             ? std::span<const char>(read_buff_.data(), read_buff_.size())
                   .subspan(read_buff_off_, size)
                   .data()
             : nullptr;
}

inline void SocketStream::consume_buffered(size_t size) {
  assert(size <= read_buff_content_size_ - read_buff_off_);
  read_buff_off_ += size;
}

inline auto SocketStream::is_peer_alive() const -> bool {
  return detail::is_socket_alive(sock_);
}

inline auto SocketStream::read(char *ptr, size_t size) -> ssize_t {

  error_ = Error::Success;
  size = (std::min)(size,
                    static_cast<size_t>((std::numeric_limits<ssize_t>::max)()));

  if (read_buff_off_ < read_buff_content_size_) {
    auto remaining_size = read_buff_content_size_ - read_buff_off_;
    auto const remaining =
        std::span<const char>(read_buff_.data(), read_buff_.size())
            .subspan(read_buff_off_);
    if (size <= remaining_size) {
      memcpy(ptr, remaining.data(), size);
      read_buff_off_ += size;
      return static_cast<ssize_t>(size);
    }
    memcpy(ptr, remaining.data(), remaining_size);
    read_buff_off_ += remaining_size;
    return static_cast<ssize_t>(remaining_size);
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
    auto bytes_read = read_socket(sock_, read_buff_.data(), read_buff_size_,
                                  CPPHTTPLIB_RECV_FLAGS);
    if (bytes_read <= 0) {
      if (bytes_read == 0) {
        error_ = Error::ConnectionClosed;
      } else {
        error_ = Error::Read;
      }
      return bytes_read;
    }
    if (std::cmp_less_equal(bytes_read, size)) {
      memcpy(ptr, read_buff_.data(), static_cast<size_t>(bytes_read));
      return bytes_read;
    }
    memcpy(ptr, read_buff_.data(), size);
    read_buff_off_ = size;
    read_buff_content_size_ = static_cast<size_t>(bytes_read);
    return static_cast<ssize_t>(size);
  }
  auto bytes_read = read_socket(sock_, ptr, size, CPPHTTPLIB_RECV_FLAGS);
  if (bytes_read <= 0) {
    if (bytes_read == 0) {
      error_ = Error::ConnectionClosed;
    } else {
      error_ = Error::Read;
    }
  }
  return bytes_read;
}

inline auto SocketStream::write(const char *ptr, size_t size) -> ssize_t {
  if (!wait_writable()) {
    return -1;
  }

  return send_socket(sock_, ptr, size, CPPHTTPLIB_SEND_FLAGS);
}

inline void SocketStream::get_remote_ip_and_port(std::string &ip,
                                                 int &port) const {
  detail::get_remote_ip_and_port(sock_, ip, port);
}

inline void SocketStream::get_local_ip_and_port(std::string &ip,
                                                int &port) const {
  detail::get_local_ip_and_port(sock_, ip, port);
}

inline auto SocketStream::socket() const -> socket_t { return sock_; }

inline auto SocketStream::duration() const -> time_t {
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
SocketStream::set_read_interrupt(const std::function<bool()> &interrupted) {
  read_interrupted_ = interrupted;
}

inline auto BufferStream::is_readable() const -> bool { return true; }

inline auto BufferStream::wait_readable() const -> bool { return true; }

inline auto BufferStream::wait_writable() const -> bool { return true; }

inline auto BufferStream::read(char *ptr, size_t size) -> ssize_t {
#if defined(_MSC_VER) && _MSC_VER < 1910
  auto len_read = buffer._Copy_s(ptr, size, size, position);
#else
  auto len_read = buffer.copy(ptr, size, position);
#endif
  position += static_cast<size_t>(len_read);
  return static_cast<ssize_t>(len_read);
}

inline auto BufferStream::write(const char *ptr, size_t size) -> ssize_t {
  buffer.append(ptr, size);
  return static_cast<ssize_t>(size);
}

inline void BufferStream::get_remote_ip_and_port(std::string & /*ip*/,
                                                 int & /*port*/) const {}

inline void BufferStream::get_local_ip_and_port(std::string & /*ip*/,
                                                int & /*port*/) const {}

inline auto BufferStream::socket() const -> socket_t { return 0; }

inline auto BufferStream::duration() const -> time_t { return 0; }

inline auto BufferStream::get_buffer() const -> const std::string & {
  return buffer;
}

inline auto prepare_host_string(const std::string &host) -> std::string {

  if (host.find(':') == std::string::npos ||
      (!host.empty() && host[0] == '[')) {

    return host;
  }
  return "[" + host + "]";
}

inline auto make_host_and_port_string(const std::string &host, int port,
                                      bool is_ssl) -> std::string {
  auto result = prepare_host_string(host);

  if ((!is_ssl && port == http_default_port) ||
      (is_ssl && port == https_default_port)) {
    ;
  } else {
    result += ":" + std::to_string(port);
  }

  return result;
}

inline auto make_host_and_port_string_always_port(const std::string &host,
                                                  int port) -> std::string {
  return prepare_host_string(host) + ":" + std::to_string(port);
}

inline auto addr_map_target(const std::map<std::string, std::string> &addr_map,
                            const std::string &host) -> std::string {
  auto [connect_host, ip] = apply_addr_map(addr_map, host);
  return ip.empty() ? connect_host : ip;
}

inline auto
make_connect_request_target(const std::map<std::string, std::string> &addr_map,
                            const std::string &host, int port) -> std::string {
  return make_host_and_port_string_always_port(addr_map_target(addr_map, host),
                                               port);
}

inline auto make_default_host_header_value(const std::string &host, int port,
                                           bool is_ssl, int address_family)
    -> std::string {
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

auto parse_no_proxy_entry(const std::string &token, NoProxyEntry &out) -> bool;
auto normalize_target(const std::string &host) -> NormalizedTarget;
auto ip_in_cidr(const IPBytes &ip, const IPBytes &net, int prefix_bits) -> bool;
auto host_matches_no_proxy(const NormalizedTarget &target,
                           const std::vector<NoProxyEntry> &entries) -> bool;

inline auto ip_in_cidr(const IPBytes &ip, const IPBytes &net, int prefix_bits)
    -> bool {
  if (prefix_bits < 0 || prefix_bits > 128) {
    return false;
  }
  if (prefix_bits == 0) {
    return true;
  }
  int const full_bytes = prefix_bits / 8;
  int const rem_bits = prefix_bits % 8;
  if (full_bytes > 0 && std::memcmp(ip.data(), net.data(),
                                    static_cast<size_t>(full_bytes)) != 0) {
    return false;
  }
  if (rem_bits == 0) {
    return true;
  }
  auto byte_index = static_cast<size_t>(full_bytes);
  auto mask =
      static_cast<uint8_t>(0xFFU << static_cast<unsigned int>(8 - rem_bits));
  auto const unsigned_mask = static_cast<unsigned int>(mask);
  return (static_cast<unsigned int>(ip.at(byte_index)) & unsigned_mask) ==
         (static_cast<unsigned int>(net.at(byte_index)) & unsigned_mask);
}

inline auto parse_no_proxy_entry(const std::string &token, NoProxyEntry &out)
    -> bool {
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

  bool const bracketed = addr_part.size() >= 2 && addr_part.front() == '[' &&
                         addr_part.back() == ']';
  if (bracketed) {
    addr_part = addr_part.substr(1, addr_part.size() - 2);
  }

  if (!bracketed) {
    struct in_addr v4{};
    if (inet_pton(AF_INET, addr_part.c_str(), &v4) == 1) {
      int prefix = 32;
      if (!prefix_part.empty() &&
          !parse_int_in_range(prefix_part, 0, 32, prefix)) {
        return false;
      }
      out.kind = NoProxyKind::IPv4Cidr;
      std::memcpy(out.net.data(), &v4, sizeof(v4));
      out.prefix_bits = prefix;
      return true;
    }
  }

  struct in6_addr v6{};
  if (inet_pton(AF_INET6, addr_part.c_str(), &v6) == 1) {
    int prefix = 128;
    if (!prefix_part.empty() &&
        !parse_int_in_range(prefix_part, 0, 128, prefix)) {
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

inline auto parse_no_proxy_entries(const std::vector<std::string> &patterns)
    -> std::vector<NoProxyEntry> {
  std::vector<NoProxyEntry> entries;
  entries.reserve(patterns.size());
  for (const auto &pattern : patterns) {
    auto trimmed = trim_copy(pattern);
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

inline auto normalize_target(const std::string &host) -> NormalizedTarget {
  NormalizedTarget target;
  std::string normalized_host = host;

  if (normalized_host.size() >= 2 && normalized_host.front() == '[' &&
      normalized_host.back() == ']') {
    normalized_host = normalized_host.substr(1, normalized_host.size() - 2);
  }

  if (!normalized_host.empty() && normalized_host.back() == '.') {
    normalized_host.pop_back();
  }

  target.hostname = case_ignore::to_lower(normalized_host);

  if (!target.hostname.empty()) {
    struct in_addr v4{};
    struct in6_addr v6{};
    if (inet_pton(AF_INET, target.hostname.c_str(), &v4) == 1) {
      target.is_ipv4 = true;
      std::memcpy(target.ip.data(), &v4, sizeof(v4));
    } else if (inet_pton(AF_INET6, target.hostname.c_str(), &v6) == 1) {
      target.is_ipv6 = true;
      std::memcpy(target.ip.data(), &v6, sizeof(v6));
    }
  }
  return target;
}

inline auto host_matches_no_proxy(const NormalizedTarget &target,
                                  const std::vector<NoProxyEntry> &entries)
    -> bool {
  if (target.hostname.empty()) {
    return false;
  }
  for (const auto &entry : entries) {
    switch (entry.kind) {
    case NoProxyKind::Wildcard:
      return true;
    case NoProxyKind::IPv4Cidr:
      if (target.is_ipv4 &&
          ip_in_cidr(target.ip, entry.net, entry.prefix_bits)) {
        return true;
      }
      break;
    case NoProxyKind::IPv6Cidr:
      if (target.is_ipv6 &&
          ip_in_cidr(target.ip, entry.net, entry.prefix_bits)) {
        return true;
      }
      break;
    case NoProxyKind::HostnameSuffix:
      if (target.is_ipv4 || target.is_ipv6) {
        break;
      }
      if (target.hostname == entry.hostname_pattern) {
        return true;
      }

      if (target.hostname.size() > entry.hostname_pattern.size() + 1) {
        auto offset = target.hostname.size() - entry.hostname_pattern.size();
        if (target.hostname[offset - 1] == '.' &&
            target.hostname.compare(offset, entry.hostname_pattern.size(),
                                    entry.hostname_pattern) == 0) {
          return true;
        }
      }
      break;
    }
  }
  return false;
}

template <typename T>
inline auto check_and_write_headers(Stream &strm, Request &req,
                                    const T &header_writer, Error &error)
    -> bool {
  for (const auto &header : req.headers) {
    if (!detail::fields::is_field_valid(header.first, header.second)) {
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

inline auto SSLSocketStream::is_readable() const -> bool {
  return tls::pending(session_) > 0;
}

inline auto SSLSocketStream::wait_readable() const -> bool {
  if (max_timeout_msec_ <= 0) {
    return select_read_interruptible(sock_, read_timeout_sec_,
                                     read_timeout_usec_, read_interrupted_) > 0;
  }

  time_t read_timeout_sec = 0;
  time_t read_timeout_usec = 0;
  calc_actual_timeout(max_timeout_msec_, duration(), read_timeout_sec_,
                      read_timeout_usec_, read_timeout_sec, read_timeout_usec);

  return select_read_interruptible(sock_, read_timeout_sec, read_timeout_usec,
                                   read_interrupted_) > 0;
}

inline auto SSLSocketStream::wait_writable() const -> bool {
  return select_write(sock_, write_timeout_sec_, write_timeout_usec_) > 0 &&
         !is_peer_closed();
}

inline auto SSLSocketStream::ensure_readable() const -> bool {
  return wait_readable();
}

inline auto SSLSocketStream::is_peer_alive() const -> bool {
  return !is_peer_closed();
}

inline auto SSLSocketStream::is_peer_closed() const -> bool {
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

inline auto SSLSocketStream::read(char *ptr, size_t size) -> ssize_t {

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
  }
  if (!ensure_readable()) {
    error_ = wait_readable_error(read_interrupted_);
    return -1;
  }

  tls::TlsError err;
  auto ret = tls::read(session_, ptr, size, err);
  if (ret < 0) {
    constexpr int tls_io_retry_limit = 1000;
    auto attempts_remaining = tls_io_retry_limit;
    while (--attempts_remaining >= 0 && err.code == tls::ErrorCode::WantRead) {
      if (tls::pending(session_) > 0) {
        ret = tls::read(session_, ptr, size, err);
        if (ret >= 0) {
          return ret;
        }
        break;
      }
      if (wait_readable()) {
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
}

inline auto SSLSocketStream::write(const char *ptr, size_t size) -> ssize_t {
  if (wait_writable()) {
    auto handle_size =
        std::min<size_t>(size, (std::numeric_limits<int>::max)());

    tls::TlsError err;
    auto ret = tls::write(session_, ptr, handle_size, err);
    if (ret < 0) {
      constexpr int tls_io_retry_limit = 1000;
      auto attempts_remaining = tls_io_retry_limit;
      while (--attempts_remaining >= 0 &&
             err.code == tls::ErrorCode::WantWrite) {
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

inline auto SSLSocketStream::socket() const -> socket_t { return sock_; }

inline auto SSLSocketStream::duration() const -> time_t {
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
SSLSocketStream::set_read_interrupt(const std::function<bool()> &interrupted) {
  read_interrupted_ = interrupted;
}

} // namespace detail
#endif

inline ClientImpl::ClientImpl(const std::string &host)
    : ClientImpl(host, detail::http_default_port, std::string(),
                 std::string()) {}

inline ClientImpl::ClientImpl(const std::string &host, int port)
    : ClientImpl(host, port, std::string(), std::string()) {}

inline ClientImpl::ClientImpl(const std::string &host, int port,
                              std::string client_cert_path,
                              std::string client_key_path)
    : host_(detail::escape_abstract_namespace_unix_domain(host)), port_(port),
      client_cert_path_(std::move(client_cert_path)),
      client_key_path_(std::move(client_key_path)) {}

inline ClientImpl::~ClientImpl() {

  size_t retry_count = 10;
  while (retry_count-- > 0) {
    {
      std::scoped_lock const guard(socket_mutex_);
      if (socket_requests_in_flight_ == 0) {
        break;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }

  std::scoped_lock const guard(socket_mutex_);
  shutdown_socket(socket_);
  close_socket(socket_);
}

inline auto ClientImpl::is_valid() const -> bool { return true; }

inline auto ClientImpl::is_proxy_enabled_for_host(const std::string &host) const
    -> bool {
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

inline auto ClientImpl::create_client_socket(Error &error) const -> socket_t {
  if (is_proxy_enabled_for_host(host_)) {
    return detail::create_client_socket(
        proxy_host_, std::string(), proxy_port_, address_family_, tcp_nodelay_,
        ipv6_v6only_, socket_options_, connection_timeout_sec_,
        connection_timeout_usec_, read_timeout_sec_, read_timeout_usec_,
        write_timeout_sec_, write_timeout_usec_, interface_, error,
        stop_interrupt());
  }

  auto [connect_host, ip] = detail::apply_addr_map(addr_map_, host_);

  return detail::create_client_socket(
      connect_host, ip, port_, address_family_, tcp_nodelay_, ipv6_v6only_,
      socket_options_, connection_timeout_sec_, connection_timeout_usec_,
      read_timeout_sec_, read_timeout_usec_, write_timeout_sec_,
      write_timeout_usec_, interface_, error, stop_interrupt());
}

inline auto ClientImpl::create_and_connect_socket(Socket &socket, Error &error)
    -> bool {
  auto sock = create_client_socket(error);
  if (sock == INVALID_SOCKET) {
    return false;
  }
  socket.sock = sock;
  return true;
}

inline auto ClientImpl::ensure_socket_connection(Socket &socket, Error &error)
    -> bool {
  socket_tls_settings_version_ = tls_settings_version_;
  return create_and_connect_socket(socket, error);
}

inline auto ClientImpl::setup_proxy_connection(
    Socket & /*unused*/,
    std::chrono::time_point<std::chrono::steady_clock> /*unused*/,
    Response & /*unused*/, bool & /*unused*/, Error & /*unused*/) -> bool {
  return true;
}

inline void ClientImpl::shutdown_ssl(Socket & /*unused*/, bool /*unused*/) {

  assert(socket_requests_in_flight_ == 0 ||
         socket_requests_are_from_thread_ == std::this_thread::get_id());
}

inline void ClientImpl::shutdown_socket(Socket &socket) {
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

inline auto ClientImpl::socket_reusable() -> bool {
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

inline auto ClientImpl::prepare_socket(
    std::unique_lock<std::mutex> &guard,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) -> bool {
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

inline auto ClientImpl::read_response_line(Stream &strm, const Request &req,
                                           Response &res,
                                           bool skip_100_continue) -> bool {
  std::array<char, 2048> buf{};

  detail::stream_line_reader line_reader(strm, buf.data(), buf.size());

  if (!line_reader.getline()) {
    return false;
  }

  if (!detail::parse_status_line(
          std::string_view(line_reader.ptr(), line_reader.size()), res.version,
          res.status, res.reason)) {
    return req.method == "CONNECT";
  }

  size_t interim_count = 0;
  while (StatusCode::Continue_100 <= res.status &&
         res.status < StatusCode::OK_200 &&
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

    if (!detail::parse_status_line(
            std::string_view(line_reader.ptr(), line_reader.size()),
            res.version, res.status, res.reason)) {
      return false;
    }
  }

  return true;
}

inline auto ClientImpl::send(Request &req, Response &res, Error &error)
    -> bool {
  RequestLock const request_lock(*this);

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

inline auto ClientImpl::send_(Request &req, Response &res, Error &error)
    -> bool {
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
    std::scoped_lock const guard(socket_mutex_);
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

inline auto ClientImpl::send(const Request &req) -> Result {
  auto req2 = req;
  return send_(std::move(req2));
}

inline auto ClientImpl::send_(Request req) -> Result {
  auto res = detail::make_unique<Response>();
  auto error = Error::Success;
#ifdef CPPHTTPLIB_SSL_ENABLED

  RequestLock const request_lock(*this);
#endif
  auto ret = send(req, *res, error);
#ifdef CPPHTTPLIB_SSL_ENABLED
  return Result{ret ? std::move(res) : nullptr, error, std::move(req.headers),
                last_ssl_error_, last_backend_error_};
#else
  return Result{ret ? std::move(res) : nullptr, error, std::move(req.headers)};
#endif
}

inline void ClientImpl::prepare_default_headers(Request &request,
                                                bool for_stream,
                                                const std::string &ct) {
  (void)for_stream;

  if (request.method != "CONNECT") {
    for (const auto &header : default_headers_) {
      if (!request.has_header(header.first)) {
        request.headers.insert(header);
      }
    }
  }

  if (!request.has_header("Host")) {
    request.headers.emplace_front(
        "Host", detail::make_default_host_header_value(host_, port_, is_ssl(),
                                                       address_family_));
  }

  if (!request.has_header("Accept")) {
    request.headers.emplace("Accept", "*/*");
  }

  if (!request.content_receiver) {
    if (!request.has_header("Accept-Encoding")) {
      std::string const accept_encoding;
      request.set_header("Accept-Encoding", accept_encoding);
    }

    detail::add_default_user_agent_header(request);
  }

  if (!request.body.empty() && !ct.empty() &&
      !request.has_header("Content-Type")) {
    request.headers.emplace("Content-Type", ct);
  }
}

namespace detail {

inline ChunkedDecoder::ChunkedDecoder(Stream &stream) : strm(stream) {}

inline auto ChunkedDecoder::read_payload(char *buf, size_t len,
                                         size_t &out_chunk_offset,
                                         size_t &out_chunk_total) -> ssize_t {
  if (finished) {
    return 0;
  }

  if (chunk_remaining == 0) {
    stream_line_reader lr(strm, line_buf.data(), line_buf.size());
    if (!lr.getline()) {
      return -1;
    }

    auto const line = std::string_view(lr.ptr(), lr.size());
    auto eol = line.size();
    if (lr.end_with_crlf()) {
      eol -= 2;
    } else if (eol != 0 && line[eol - 1] == '\n') {
      eol -= 1;
    }

    size_t position = 0;
    int hex_digit_value = 0;
    if (position == eol || !is_hex(line[position], hex_digit_value)) {
      return -1;
    }

    size_t chunk_len = 0;
    constexpr size_t chunk_len_max = (std::numeric_limits<size_t>::max)();
    constexpr size_t chunk_len_shift_bits = 4;
    for (; position < eol && is_hex(line[position], hex_digit_value);
         ++position) {
      if (chunk_len > (chunk_len_max >> chunk_len_shift_bits)) {
        return -1;
      }
      chunk_len = (chunk_len << chunk_len_shift_bits) |
                  static_cast<size_t>(hex_digit_value);
    }

    while (position < eol && is_space_or_tab(line[position])) {
      ++position;
    }

    if (position < eol && line[position] != ';') {
      return -1;
    }
    for (; position < eol; ++position) {
      if (!is_space_or_tab(line[position]) &&
          !fields::is_field_vchar(line[position])) {
        return -1;
      }
    }

    overhead += lr.size() + 2;
    overhead = overhead > 16 ? overhead - 16 : 0;
    overhead = chunk_len > overhead / 2 ? 0 : overhead - (2 * chunk_len);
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
  auto bytes_read = strm.read(buf, to_read);
  if (bytes_read <= 0) {
    return -1;
  }

  auto offset_before = last_chunk_offset;
  last_chunk_offset += static_cast<size_t>(bytes_read);
  chunk_remaining -= static_cast<size_t>(bytes_read);

  out_chunk_offset = offset_before;
  out_chunk_total = last_chunk_total;

  if (chunk_remaining == 0) {
    stream_line_reader lr(strm, line_buf.data(), line_buf.size());
    if (!lr.getline()) {
      return -1;
    }
    if (std::strcmp(lr.ptr(), "\r\n") != 0) {
      return -1;
    }
  }

  return bytes_read;
}

inline auto ChunkedDecoder::parse_trailers_into(Headers &dest,
                                                const Headers &src_headers)
    -> bool {
  stream_line_reader lr(strm, line_buf.data(), line_buf.size());
  if (!lr.getline()) {
    return false;
  }
  return parse_trailers(lr, dest, src_headers);
}

inline auto is_redirect(const Response &res) -> bool {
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

inline auto ClientImpl::proxy_target_prefix() const -> std::string {
  if (is_ssl() || !is_proxy_enabled_for_host(host_)) {
    return {};
  }
  return "http://" + detail::make_host_and_port_string(host_, port_, false);
}

inline auto ClientImpl::answers_auth_challenge(
    const Request &req, const Response &res,
    std::map<std::string, std::string> &auth) const -> bool {
#ifdef CPPHTTPLIB_SSL_ENABLED
  if ((res.status != StatusCode::Unauthorized_401 &&
       res.status != StatusCode::ProxyAuthenticationRequired_407) ||
      req.authorization_count_ >= 5) {
    return false;
  }
  auto is_proxy = res.status == StatusCode::ProxyAuthenticationRequired_407;

  if (is_proxy && (is_ssl() || !is_proxy_enabled_for_host(host_))) {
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

inline auto ClientImpl::handle_request(Stream &strm, Request &req,
                                       Response &res, bool close_connection,
                                       Error &error) -> bool {
  if (req.path.empty()) {
    error = Error::Connection;
    return false;
  }

  auto req_save = req;

  bool ret = false;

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

    std::scoped_lock const guard(socket_mutex_);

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

inline auto ClientImpl::redirect(Request &req, Response &res, Error &error)
    -> bool {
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

  const auto *scheme = is_ssl() ? "https" : "http";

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
    next_port = next_scheme == "https" ? detail::https_default_port
                                       : detail::http_default_port;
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

inline auto ClientImpl::create_redirect_client(
    std::string_view scheme, const std::string &host, int port, Request &req,
    Response &res, const std::string &path, const std::string &location,
    Error &error) -> bool {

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

inline auto ClientImpl::send_redirect(ClientImpl &client, Request &req,
                                      Response &res, const std::string &path,
                                      const std::string &location, Error &error)
    -> bool {
  auto let_stop_reach = [this](ClientImpl *redirect_client) {
    std::scoped_lock const guard(socket_mutex_);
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

inline auto
ClientImpl::write_content_with_provider(Stream &strm, const Request &req,
                                        const detail::BodyProgress &progress,
                                        Error &error) const -> bool {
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
  }
  return detail::write_content_with_progress(strm, req.content_provider_, 0,
                                             req.content_length_,
                                             is_shutting_down, progress, error);
}

inline auto ClientImpl::make_request_target(const Request &req) const
    -> std::string {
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

inline auto ClientImpl::write_request(Stream &strm, Request &req,
                                      bool close_connection,
                                      const detail::BodyProgress &progress,
                                      Error &error, bool skip_body,
                                      bool &rejected_locally) -> bool {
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

    const auto &data = bstrm.get_buffer();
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

inline auto ClientImpl::write_request_body(Stream &strm, Request &req,
                                           const detail::BodyProgress &progress,
                                           Error &error) -> bool {
  if (req.body.empty()) {
    return write_content_with_provider(strm, req, progress, error);
  }

  if (progress) {
    auto body_size = req.body.size();
    size_t written = 0;
    while (written < body_size) {
      size_t const to_write =
          (std::min)(CPPHTTPLIB_SEND_BUFSIZ, body_size - written);
      if (!detail::write_data(
              strm, std::string_view(req.body).substr(written, to_write))) {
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
    std::scoped_lock const guard(logger_mutex_);
    logger_(req, res);
  }
}

inline void ClientImpl::output_error_log(const Error &err,
                                         const Request *req) const {
  if (error_logger_) {
    std::scoped_lock const guard(logger_mutex_);
    error_logger_(err, req);
  }
}

inline auto ClientImpl::process_request(Stream &strm, Request &req,
                                        Response &res, bool close_connection,
                                        Error &error) -> bool {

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
      time_t const sec = CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND /
                         detail::milliseconds_per_second;
      time_t const usec =
          static_cast<time_t>(CPPHTTPLIB_EXPECT_100_TIMEOUT_MSECOND %
                              detail::milliseconds_per_second) *
          detail::microseconds_per_millisecond;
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

      std::scoped_lock const guard(socket_mutex_);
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
        std::scoped_lock const guard(socket_mutex_);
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
                  [&](const char *buf, size_t data_size, size_t off,
                      size_t len) {
                    if (answered_by_client) {
                      return true;
                    }
                    auto ret = req.content_receiver(buf, data_size, off, len);
                    if (!ret) {
                      error = Error::Canceled;
                    }
                    return ret;
                  })
            : static_cast<ContentReceiverWithProgress>(
                  [&](const char *buf, size_t data_size, size_t, size_t) {
                    assert(res.body.size() + data_size <= res.body.max_size());
                    if (detail::exceeds_payload_max_length(
                            res.body.size(), data_size, payload_max_length_)) {
                      return false;
                    }
                    res.body.append(buf, data_size);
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

        auto reserve_len = (std::min)(len, static_cast<size_t>(1024 * 1024));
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
                                download_progress, out, decompress_)) {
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

inline auto ClientImpl::process_socket(
    const Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    const std::function<bool(Stream &strm)> &callback) -> bool {
  return detail::process_client_socket(
      socket.sock, read_timeout_sec_, read_timeout_usec_, write_timeout_sec_,
      write_timeout_usec_, max_timeout_msec_, start_time, callback);
}

inline auto ClientImpl::is_ssl() const -> bool { return false; }

inline auto ClientImpl::Get(const std::string &path, const Headers &headers,
                            const ContentReceiver &content_receiver,
                            ProgressHandler progress) -> Result {
  return Get(path, headers, nullptr, content_receiver, std::move(progress));
}

inline auto ClientImpl::Get(const std::string &path, const Headers &headers,
                            ResponseHandler response_handler,
                            const ContentReceiver &content_receiver,
                            ProgressHandler progress) -> Result {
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
  std::scoped_lock const guard(socket_mutex_);

  stop_count_++;
  if (redirect_client_ != nullptr) {
    redirect_client_->stop();
  }

  if (socket_requests_in_flight_ > 0) {
    shutdown_socket(socket_);

    socket_should_be_closed_when_request_is_done_ = true;
    return;
  }

  disconnect(true);
}

inline auto ClientImpl::host() const -> std::string { return host_; }

inline auto ClientImpl::port() const -> int { return port_; }

inline auto ClientImpl::is_socket_open() const -> size_t {
  std::scoped_lock const guard(socket_mutex_);
  return static_cast<size_t>(socket_.is_open());
}

inline auto ClientImpl::socket() const -> socket_t { return socket_.sock; }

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
  std::scoped_lock const guard(socket_mutex_);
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
  std::scoped_lock const guard(socket_mutex_);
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
      std::string const msg = "'" + scheme + "' scheme is not supported.";
      throw std::invalid_argument(msg);
#endif
      cli_ = detail::make_unique<detail::InvalidClientImpl>();
      return;
    }

    auto is_ssl = scheme == "https";

    auto host = std::move(uc.host);

    auto port = is_ssl ? detail::https_default_port : detail::http_default_port;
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
  } else if (scheme_host_port.starts_with("//") ||
             scheme_host_port.find("://") < scheme_host_port.find('/')) {

    cli_ = detail::make_unique<detail::InvalidClientImpl>();
  } else {

    cli_ = detail::make_unique<ClientImpl>(scheme_host_port,
                                           detail::http_default_port,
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

inline auto Client::is_valid() const -> bool {
  return cli_ != nullptr && cli_->is_valid();
}

inline auto Client::Get(const std::string &path, const Headers &headers,
                        const ContentReceiver &content_receiver,
                        ProgressHandler progress) -> Result {
  return cli_->Get(path, headers, content_receiver, std::move(progress));
}

inline auto Client::send(Request &req, Response &res, Error &error) -> bool {
  return cli_->send(req, res, error);
}

inline auto Client::send(const Request &req) -> Result {
  return cli_->send(req);
}

inline void Client::stop() { cli_->stop(); }

inline auto Client::host() const -> std::string { return cli_->host(); }

inline auto Client::port() const -> int { return cli_->port(); }

inline auto Client::is_socket_open() const -> size_t {
  return cli_->is_socket_open();
}

inline auto Client::socket() const -> socket_t { return cli_->socket(); }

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
  if (ctx_ != nullptr) {
    tls::free_context(ctx_);
    ctx_ = nullptr;
  }
}

inline auto SSLClient::is_valid() const -> bool { return ctx_ != nullptr; }

inline void SSLClient::shutdown_ssl(Socket &socket, bool shutdown_gracefully) {
  shutdown_ssl_impl(socket, shutdown_gracefully);
}

inline void SSLClient::shutdown_ssl_impl(Socket &socket,
                                         bool shutdown_gracefully) {
  if (socket.sock == INVALID_SOCKET) {
    assert(socket.ssl == nullptr);
    return;
  }
  if (socket.ssl != nullptr) {
    tls::shutdown(socket.ssl, shutdown_gracefully);
    {
      std::scoped_lock const guard(ctx_mutex_);
      tls::free_session(socket.ssl);
    }
    socket.ssl = nullptr;
  }
  assert(socket.ssl == nullptr);
}

inline auto SSLClient::process_socket(
    const Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    const std::function<bool(Stream &strm)> &callback) -> bool {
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

inline auto SSLClient::is_ssl() const -> bool { return true; }

inline auto SSLClient::create_and_connect_socket(Socket &socket, Error &error)
    -> bool {
  if (!is_valid()) {
    error = Error::SSLConnection;
    return false;
  }
  return ClientImpl::create_and_connect_socket(socket, error);
}

inline auto SSLClient::setup_proxy_connection(
    Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) -> bool {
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

inline auto SSLClient::connect_with_proxy(
    Socket &socket,
    std::chrono::time_point<std::chrono::steady_clock> start_time,
    Response &res, bool &success, Error &error) -> bool {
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

inline auto SSLClient::ensure_socket_connection(Socket &socket, Error &error)
    -> bool {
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
    : SSLClient(host, detail::https_default_port, std::string(),
                std::string()) {}

inline SSLClient::SSLClient(const std::string &host, int port)
    : SSLClient(host, port, std::string(), std::string()) {}

inline void SSLClient::init_ctx() {
  ctx_ = tls::create_client_context();
  if (ctx_ != nullptr) {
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
  if (ctx_ == nullptr) {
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
  if (ctx_ == nullptr) {
    return;
  }

  if ((pem.cert_pem != nullptr) && (pem.key_pem != nullptr)) {
    std::string cert_buf;
    std::string key_buf;
    if (!tls::set_client_cert_pem(
            ctx_, detail::pem_c_str(pem.cert_pem, pem.cert_pem_len, cert_buf),
            detail::pem_c_str(pem.key_pem, pem.key_pem_len, key_buf),
            pem.private_key_password)) {
      reset_ctx_on_error();
    }
  }
}

inline auto SSLClient::load_certs() -> bool {
  auto ret = true;

  std::call_once(initialize_cert_, [&]() {
    std::scoped_lock const guard(ctx_mutex_);

    ret = detail::load_client_ca_config(ctx_, ca_cert_file_path_,
                                        ca_cert_dir_path_, system_ca_mode_,
                                        last_backend_error_);
  });

  return ret;
}

inline auto SSLClient::initialize_ssl(Socket &socket, Error &error) -> bool {

  if (server_certificate_verification_) {
    if (!load_certs()) {
      error = Error::SSLLoadingCerts;
      return false;
    }
  }

  detail::ClientTlsSessionOptions options;
  options.server_hostname_verification = server_hostname_verification_;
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

#endif

#ifdef CPPHTTPLIB_SSL_ENABLED

namespace tls {

inline auto is_peer_closed(session_t session, socket_t sock) -> bool {
  TlsError err;
  return is_peer_closed(session, sock, err);
}

} // namespace tls

#endif

namespace tls {

namespace impl {

inline auto map_ssl_error(int ssl_error, int &out_errno) -> ErrorCode {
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

inline void apply_verify_mode(SSL_CTX *ssl_ctx, bool require) {
  auto mode = require ? (SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT)
                      : SSL_VERIFY_NONE;
  SSL_CTX_set_verify(ssl_ctx, mode, nullptr);
}

} // namespace impl

inline auto create_client_context() -> ctx_t {
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  if (ctx != nullptr) {

    SSL_CTX_clear_mode(ctx, SSL_MODE_AUTO_RETRY);

    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
  }
  return static_cast<ctx_t>(ctx);
}

inline void free_context(ctx_t ctx) {
  if (ctx != nullptr) {
    SSL_CTX_free(static_cast<SSL_CTX *>(ctx));
  }
}

inline auto set_min_version(ctx_t ctx, Version version) -> bool {
  if (ctx == nullptr) {
    return false;
  }
  return SSL_CTX_set_min_proto_version(static_cast<SSL_CTX *>(ctx),
                                       static_cast<uint16_t>(version)) == 1;
}

inline auto load_ca_file(ctx_t ctx, const char *file_path) -> bool {
  if ((ctx == nullptr) || (file_path == nullptr)) {
    return false;
  }
  return SSL_CTX_load_verify_locations(static_cast<SSL_CTX *>(ctx), file_path,
                                       nullptr) == 1;
}

inline auto load_ca_dir(ctx_t ctx, const char *dir_path) -> bool {
  if ((ctx == nullptr) || (dir_path == nullptr)) {
    return false;
  }
  return SSL_CTX_load_verify_locations(static_cast<SSL_CTX *>(ctx), nullptr,
                                       dir_path) == 1;
}

inline auto load_system_certs(ctx_t ctx) -> bool {
  if (ctx == nullptr) {
    return false;
  }
  auto *ssl_ctx = static_cast<SSL_CTX *>(ctx);

  return SSL_CTX_set_default_verify_paths(ssl_ctx) == 1;
}

inline auto set_client_cert_pem(ctx_t ctx, const char *cert, const char *key,
                                const char *password) -> bool {
  if ((ctx == nullptr) || (cert == nullptr) || (key == nullptr)) {
    return false;
  }

  auto *ssl_ctx = static_cast<SSL_CTX *>(ctx);

  auto *cert_bio = BIO_new_mem_buf(cert, -1);
  if (cert_bio == nullptr) {
    return false;
  }

  auto *x509 = PEM_read_bio_X509(cert_bio, nullptr, nullptr, nullptr);
  BIO_free(cert_bio);
  if (x509 == nullptr) {
    return false;
  }

  auto cert_ok = SSL_CTX_use_certificate(ssl_ctx, x509) == 1;
  X509_free(x509);
  if (!cert_ok) {
    return false;
  }

  auto *key_bio = BIO_new_mem_buf(key, -1);
  if (key_bio == nullptr) {
    return false;
  }

  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's password callback API is not const-correct.
  auto *mutable_password = const_cast<char *>(password);
  auto *pkey =
      PEM_read_bio_PrivateKey(key_bio, nullptr, nullptr, mutable_password);
  BIO_free(key_bio);
  if (pkey == nullptr) {
    return false;
  }

  auto key_ok = SSL_CTX_use_PrivateKey(ssl_ctx, pkey) == 1;
  EVP_PKEY_free(pkey);

  return key_ok && SSL_CTX_check_private_key(ssl_ctx) == 1;
}

inline auto set_client_cert_file(ctx_t ctx, const char *cert_path,
                                 const char *key_path, const char *password)
    -> bool {
  if ((ctx == nullptr) || (cert_path == nullptr) || (key_path == nullptr)) {
    return false;
  }

  auto *ssl_ctx = static_cast<SSL_CTX *>(ctx);

  if ((password != nullptr) && *password != '\0') {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's userdata API is not const-correct.
    auto *mutable_password = const_cast<char *>(password);
    SSL_CTX_set_default_passwd_cb_userdata(
        ssl_ctx, static_cast<void *>(mutable_password));
  }

  return SSL_CTX_use_certificate_chain_file(ssl_ctx, cert_path) == 1 &&
         SSL_CTX_use_PrivateKey_file(ssl_ctx, key_path, SSL_FILETYPE_PEM) == 1;
}

inline void set_verify_client(ctx_t ctx, bool require) {
  if (ctx == nullptr) {
    return;
  }
  impl::apply_verify_mode(static_cast<SSL_CTX *>(ctx), require);
}

inline auto create_session(ctx_t ctx, socket_t sock) -> session_t {
  if ((ctx == nullptr) || sock == INVALID_SOCKET) {
    return nullptr;
  }

  auto *ssl_ctx = static_cast<SSL_CTX *>(ctx);
  SSL *ssl = SSL_new(ssl_ctx);
  if (ssl == nullptr) {
    return nullptr;
  }

  SSL_clear_mode(ssl, SSL_MODE_AUTO_RETRY);

  auto *bio = BIO_new_socket(static_cast<int>(sock), BIO_NOCLOSE);
  if (bio == nullptr) {
    SSL_free(ssl);
    return nullptr;
  }

  SSL_set_bio(ssl, bio, bio);
  return static_cast<session_t>(ssl);
}

inline void free_session(session_t session) {
  if (session != nullptr) {
    SSL_free(static_cast<SSL *>(session));
  }
}

inline auto set_sni(session_t session, const char *hostname,
                    bool verify_hostname) -> bool {
  if ((session == nullptr) || (hostname == nullptr)) {
    return false;
  }

  auto *ssl = static_cast<SSL *>(session);

  if (verify_hostname) {
    auto *param = SSL_get0_param(ssl);
    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    if (X509_VERIFY_PARAM_set1_host(param, hostname, strlen(hostname)) != 1) {
      return false;
    }
  }

#ifdef OPENSSL_IS_BORINGSSL
  return SSL_set_tlsext_host_name(ssl, hostname) == 1;
#else

  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's control API requires a mutable pointer.
  auto *mutable_hostname = const_cast<char *>(hostname);
  return SSL_ctrl(ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name,
                  static_cast<void *>(mutable_hostname)) == 1;
#endif
}

inline auto connect(session_t session) -> TlsError {
  if (session == nullptr) {
    return {};
  }

  auto *ssl = static_cast<SSL *>(session);
  auto ret = SSL_connect(ssl);

  TlsError err;
  if (ret == 1) {
    err.code = ErrorCode::Success;
  } else {
    impl::fill_connect_error(ssl, ret, err);
  }
  return err;
}

inline auto connect_nonblocking(session_t session, socket_t sock,
                                detail::SocketTimeout timeout, TlsError *err,
                                const std::function<bool()> &interrupted)
    -> bool {
  if (session == nullptr) {
    if (err != nullptr) {
      err->code = ErrorCode::Fatal;
    }
    return false;
  }

  auto *ssl = static_cast<SSL *>(session);
  auto *bio = SSL_get_rbio(ssl);

  detail::set_nonblocking(sock, true);
  if (bio != nullptr) {
    BIO_set_nbio(bio, 1);
  }

  auto cleanup = detail::scope_exit([&]() {
    if (bio) {
      BIO_set_nbio(bio, 0);
    }
    detail::set_nonblocking(sock, false);
  });

  auto deadline = detail::deadline_after(timeout.seconds, timeout.microseconds);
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
    if (err != nullptr) {
      impl::fill_connect_error(ssl, res, *err);
    }
    return false;
  }
  if (err != nullptr) {
    err->code = ErrorCode::Success;
  }
  return true;
}

inline auto read(session_t session, void *buf, size_t len, TlsError &err)
    -> ssize_t {
  if ((session == nullptr) || (buf == nullptr)) {
    err.code = ErrorCode::Fatal;
    return -1;
  }

  auto *ssl = static_cast<SSL *>(session);
  constexpr auto max_len =
      static_cast<size_t>((std::numeric_limits<int>::max)());
  len = std::min(len, max_len);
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

inline auto write(session_t session, const void *buf, size_t len, TlsError &err)
    -> ssize_t {
  if ((session == nullptr) || (buf == nullptr)) {
    err.code = ErrorCode::Fatal;
    return -1;
  }

  auto *ssl = static_cast<SSL *>(session);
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

inline auto pending(const_session_t session) -> int {
  if (session == nullptr) {
    return 0;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's read-only API lacks a const session type.
  auto *mutable_session = const_cast<void *>(session);
  return SSL_pending(static_cast<SSL *>(mutable_session));
}

inline void shutdown(session_t session, bool graceful) {
  if (session == nullptr) {
    return;
  }

  auto *ssl = static_cast<SSL *>(session);
  if (graceful) {

    SSL_shutdown(ssl);
  }
}

inline auto is_peer_closed(session_t session, socket_t sock, TlsError &err)
    -> bool {
  err = TlsError();
  err.code = ErrorCode::Success;
  if (session == nullptr) {
    return true;
  }

  detail::set_nonblocking(sock, true);
  auto se = detail::scope_exit([&]() { detail::set_nonblocking(sock, false); });

  auto *ssl = static_cast<SSL *>(session);
  char buf = 0;

  ERR_clear_error();
  auto ret = SSL_peek(ssl, &buf, 1);
  if (ret > 0) {
    return false;
  }

  auto ssl_err = SSL_get_error(ssl, ret);
  if (ssl_err == SSL_ERROR_SSL) {
    err.code = ErrorCode::Fatal;
    err.backend_code = ERR_get_error();
    return true;
  }
  return ssl_err == SSL_ERROR_ZERO_RETURN;
}

inline auto get_peer_cert(const_session_t session) -> cert_t {
  if (session == nullptr) {
    return nullptr;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's read-only API lacks a const session type.
  auto *mutable_session = const_cast<void *>(session);
  return static_cast<cert_t>(
      SSL_get1_peer_certificate(static_cast<SSL *>(mutable_session)));
}

inline void free_cert(cert_t cert) {
  if (cert != nullptr) {
    X509_free(static_cast<X509 *>(cert));
  }
}

inline auto verify_hostname(cert_t cert, const char *hostname) -> bool {
  if ((cert == nullptr) || (hostname == nullptr)) {
    return false;
  }

  auto *x509 = static_cast<X509 *>(cert);

  if (detail::is_ip_address(hostname)) {
    return X509_check_ip_asc(x509, hostname, 0) == 1;
  }
  return X509_check_host(x509, hostname, strlen(hostname),
                         X509_CHECK_FLAG_NEVER_CHECK_SUBJECT, nullptr) == 1;
}

inline auto hostname_mismatch_code() -> uint64_t {
  return static_cast<uint64_t>(X509_V_ERR_HOSTNAME_MISMATCH);
}

inline auto get_verify_result(const_session_t session) -> std::int64_t {
  if (session == nullptr) {
    return X509_V_ERR_UNSPECIFIED;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): OpenSSL's read-only API lacks a const session type.
  auto *mutable_session = const_cast<void *>(session);
  return SSL_get_verify_result(static_cast<SSL *>(mutable_session));
}

inline auto get_error() -> uint64_t { return ERR_get_error(); }
} // namespace tls

} // namespace httplib

#endif

#endif
