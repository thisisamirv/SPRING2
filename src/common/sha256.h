// Compact SHA-256 (FIPS 180-4) for archive member integrity digests.

#ifndef SPRING_SHA256_H_
#define SPRING_SHA256_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace spring {

constexpr std::size_t kSha256DigestBytes = 32;
constexpr std::size_t kSha256BlockBytes = 64;
constexpr std::size_t kSha256StateWords = 8;
using sha256_digest = std::array<std::uint8_t, kSha256DigestBytes>;

class Sha256 {
public:
  // prefer_hardware=false forces the portable path (used to cross-check the
  // accelerated one).
  explicit Sha256(bool prefer_hardware = true);
  void update(const void *data, std::size_t length);
  void update(std::string_view data);
  auto final() -> sha256_digest;

private:
  void transform(std::span<const std::uint8_t, kSha256BlockBytes> block);
  void transform_blocks(std::span<const std::uint8_t> blocks);
  std::uint64_t bit_length_ = 0;
  std::array<std::uint32_t, kSha256StateWords> state_{};
  std::array<std::uint8_t, kSha256BlockBytes> buffer_{};
  std::size_t buffer_len_ = 0;
  // Only read when SHA-NI code is compiled in.
  [[maybe_unused]] bool use_hardware_ = false;
};

auto sha256_bytes(std::string_view data) -> sha256_digest;
auto sha256_file(const std::string &path) -> sha256_digest;
auto sha256_to_hex(const sha256_digest &digest) -> std::string;
auto sha256_from_hex(std::string_view hex, sha256_digest &out) -> bool;

} // namespace spring

#endif // SPRING_SHA256_H_
