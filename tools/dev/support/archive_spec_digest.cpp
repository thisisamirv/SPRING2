#include "archive_spec_digest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// windows.h supplies types required by bcrypt.h.
#include <windows.h> // IWYU pragma: keep

#include <bcrypt.h>
#include <minwindef.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace archive_spec {

auto sha256(std::string_view input) -> std::string {
  constexpr std::size_t kSha256Bytes = 32;
  std::array<unsigned char, kSha256Bytes> digest{};
#ifdef _WIN32
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                  0) < 0) {
    throw std::runtime_error("Cannot initialize SHA-256.");
  }
  const auto close_algorithm = [](void *handle) {
    BCryptCloseAlgorithmProvider(handle, 0);
  };
  std::unique_ptr<void, decltype(close_algorithm)> algorithm_guard(
      algorithm, close_algorithm);
  ULONG object_size = 0;
  ULONG returned = 0;
  // BCrypt writes the native property value through a byte pointer.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  auto *object_size_bytes = reinterpret_cast<PUCHAR>(&object_size);
  if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, object_size_bytes,
                        static_cast<ULONG>(sizeof(object_size)), &returned,
                        0) < 0 ||
      returned != sizeof(object_size)) {
    throw std::runtime_error("Cannot initialize SHA-256.");
  }
  std::vector<unsigned char> object(object_size);
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptCreateHash(algorithm, &hash, object.data(), object_size, nullptr, 0,
                       0) < 0) {
    throw std::runtime_error("Cannot initialize SHA-256.");
  }
  const auto destroy_hash = [](void *handle) { BCryptDestroyHash(handle); };
  std::unique_ptr<void, decltype(destroy_hash)> hash_guard(hash, destroy_hash);
  while (!input.empty()) {
    const auto length = static_cast<ULONG>(
        std::min<std::size_t>(input.size(), std::numeric_limits<ULONG>::max()));
    // BCryptHashData reads the input despite its non-const byte pointer API.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
    auto *mutable_data = const_cast<char *>(input.data());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    auto *bytes = reinterpret_cast<PUCHAR>(mutable_data);
    if (BCryptHashData(hash, bytes, length, 0) < 0) {
      throw std::runtime_error("Cannot compute SHA-256.");
    }
    input.remove_prefix(length);
  }
  const auto finish = BCryptFinishHash(hash, digest.data(),
                                       static_cast<ULONG>(digest.size()), 0);
  const auto destroy = BCryptDestroyHash(hash_guard.release());
  const auto close = BCryptCloseAlgorithmProvider(algorithm_guard.release(), 0);
  if (finish < 0 || destroy < 0 || close < 0) {
    throw std::runtime_error("Cannot compute SHA-256.");
  }
#elif defined(__APPLE__)
  CC_SHA256_CTX context{};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  if (CC_SHA256_Init(&context) != 1) {
    throw std::runtime_error("Cannot initialize SHA-256.");
  }
  while (!input.empty()) {
    const auto length = static_cast<CC_LONG>(std::min<std::size_t>(
        input.size(), std::numeric_limits<CC_LONG>::max()));
    if (CC_SHA256_Update(&context, input.data(), length) != 1) {
      throw std::runtime_error("Cannot compute SHA-256.");
    }
    input.remove_prefix(length);
  }
  if (CC_SHA256_Final(digest.data(), &context) != 1) {
    throw std::runtime_error("Cannot compute SHA-256.");
  }
#pragma clang diagnostic pop
#else
  unsigned int length = 0;
  if (EVP_Digest(input.data(), input.size(), digest.data(), &length,
                 EVP_sha256(), nullptr) != 1 ||
      length != digest.size()) {
    throw std::runtime_error("Cannot compute SHA-256.");
  }
#endif
  constexpr std::string_view digits = "0123456789abcdef";
  constexpr unsigned int kNibbleBits = 4;
  constexpr unsigned int kNibbleMask = 0x0fU;
  std::string result;
  result.reserve(digest.size() * 2);
  for (const auto byte : digest) {
    result.push_back(digits.at(byte >> kNibbleBits));
    result.push_back(digits.at(byte & kNibbleMask));
  }
  return result;
}

} // namespace archive_spec
