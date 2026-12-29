#include "archive_spec_digest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h supplies types required by bcrypt.h.
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace archive_spec {

auto sha256(std::string_view input) -> std::string {
  std::array<unsigned char, 32> digest{};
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
  if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                        reinterpret_cast<PUCHAR>(&object_size),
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
    if (BCryptHashData(
            hash, reinterpret_cast<PUCHAR>(const_cast<char *>(input.data())),
            length, 0) < 0) {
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
  std::string result;
  result.reserve(digest.size() * 2);
  for (const auto byte : digest) {
    result.push_back(digits[byte >> 4U]);
    result.push_back(digits[byte & 15U]);
  }
  return result;
}

} // namespace archive_spec
