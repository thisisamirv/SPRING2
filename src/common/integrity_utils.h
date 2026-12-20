// Declares CRC and integrity-check helpers used to validate reconstructed
// read, quality, and identifier streams.

#ifndef SPRING_INTEGRITY_UTILS_H_
#define SPRING_INTEGRITY_UTILS_H_

#include "bounded_access.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <libdeflate.h>
#include <limits>
#include <span>
#include <string>

namespace spring {

/**
 * @brief Update a running CRC32 with one record.
 *
 * When length_framed is true (new archives), a little-endian uint32 length is
 * mixed in before the payload so boundary shifts between records (e.g. AA|TT
 * vs A|ATT) cannot collide. When false, only the raw payload is hashed for
 * compatibility with older archives.
 *
 * Uses libdeflate's CRC-32 (same IEEE polynomial as zlib).
 */
inline void update_record_crc(uint32_t &crc, const std::string &data,
                              const bool length_framed = true) {
  if (length_framed) {
    const uint32_t len = static_cast<uint32_t>(
        std::min(data.size(),
                 static_cast<size_t>(std::numeric_limits<uint32_t>::max())));
    const std::array<uint8_t, 4> len_bytes{
        static_cast<uint8_t>(len),
        static_cast<uint8_t>(len >> 8U),
        static_cast<uint8_t>(len >> 16U),
        static_cast<uint8_t>(len >> 24U),
    };
    crc = libdeflate_crc32(crc, len_bytes.data(), sizeof(len_bytes));
  }

  if (!data.empty()) {
    crc = libdeflate_crc32(crc, data.data(), data.size());
  }
}

/**
 * @brief Result of comparing reconstructed digests against archive metadata.
 *
 * When digests were not stored in the archive, mismatch stays false and no
 * per-stream flags are set. A stored CRC of 0 is valid and is compared when
 * digests are present.
 */
// Fixed two-stream C arrays are kept for existing archive/result consumers.
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,misc-non-private-member-variables-in-classes)
struct lossless_digest_check {
  bool mismatch = false;
  int stream_count = 0;
  bool sequence_mismatch[2] = {false, false};
  bool quality_mismatch[2] = {false, false};
  bool id_mismatch[2] = {false, false};
};
// NOLINTEND(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,misc-non-private-member-variables-in-classes)

/**
 * @brief Which digest channels are bit-exact and should be compared.
 *
 * Quality is omitted when ill_bin/binary binning is used: stored quality CRCs
 * historically hashed pre-bin values and are not written for new binned
 * archives. Sequence (and ids when preserved) are still verified.
 */
struct digest_channel_mask {
  // Value type intentionally remains an aggregate for designated callers.
  // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
  bool sequence = false;
  bool quality = false;
  bool id = false;
  // NOLINTEND(misc-non-private-member-variables-in-classes)

  [[nodiscard]] auto any() const -> bool { return sequence || quality || id; }
};

/**
 * @brief Outcome of an integrity digest verification attempt.
 *
 * Callers must not treat skipped_* as a successful digest compare.
 */
enum class digest_check_status : std::uint8_t {
  verified,           // Compared enabled channels; match
  skipped_lossy,      // No verifiable channels (e.g. order stripped)
  skipped_no_digests, // Channels exist but metadata has no CRC block
  mismatch,           // Compared and failed
};

struct digest_verification_result {
  digest_check_status status = digest_check_status::skipped_lossy;
  lossless_digest_check check{};
  digest_channel_mask channels{};
};

/**
 * @brief Channels that can be verified for the given archive flags.
 *
 * Requires preserved order (CRC is order-sensitive). Quality is only checked
 * when preserved and not quality-binned.
 */
inline auto
digest_channels_for_archive(const bool preserve_order,
                            const bool preserve_quality, const bool preserve_id,
                            const bool ill_bin_flag, const bool bin_thr_flag)
    -> digest_channel_mask {
  digest_channel_mask channels;
  if (!preserve_order) {
    return channels;
  }
  channels.sequence = true;
  channels.quality = preserve_quality && !ill_bin_flag && !bin_thr_flag;
  channels.id = preserve_id;
  return channels;
}

/**
 * @brief Whether any digest channel can be verified for this archive.
 */
inline auto archive_supports_digest_check(const bool preserve_order,
                                          const bool preserve_quality,
                                          const bool preserve_id,
                                          const bool ill_bin_flag,
                                          const bool bin_thr_flag) -> bool {
  return digest_channels_for_archive(preserve_order, preserve_quality,
                                     preserve_id, ill_bin_flag, bin_thr_flag)
      .any();
}

// Backward-compatible name used by existing call sites.
inline auto archive_supports_lossless_digest_check(const bool preserve_order,
                                                   const bool preserve_quality,
                                                   const bool preserve_id,
                                                   const bool ill_bin_flag,
                                                   const bool bin_thr_flag)
    -> bool {
  return archive_supports_digest_check(preserve_order, preserve_quality,
                                       preserve_id, ill_bin_flag, bin_thr_flag);
}

/**
 * @brief Compare reconstructed digests to stored archive digests.
 *
 * @param digests_present Whether the archive metadata includes the CRC block.
 * @param paired_end Whether both mate streams should be checked.
 * @param channels Which of seq/quality/id to compare (others ignored).
 */
// Preserve the established stream/channel parameter ordering.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline auto
check_lossless_digests(const bool digests_present, const bool paired_end,
                       const digest_channel_mask channels,
                       const std::span<const uint32_t, 2> stored_seq,
                       const std::span<const uint32_t, 2> stored_qual,
                       const std::span<const uint32_t, 2> stored_id,
                       const std::span<const uint32_t, 2> actual_seq,
                       const std::span<const uint32_t, 2> actual_qual,
                       const std::span<const uint32_t, 2> actual_id)
    -> lossless_digest_check {
  lossless_digest_check result;
  if (!digests_present || !channels.any()) {
    return result;
  }

  result.stream_count = paired_end ? 2 : 1;
  for (int i = 0; i < result.stream_count; ++i) {
    if (channels.sequence) {
      spring::at(result.sequence_mismatch, static_cast<std::size_t>(i)) =
          spring::at(actual_seq, static_cast<std::size_t>(i)) !=
          spring::at(stored_seq, static_cast<std::size_t>(i));
    }
    if (channels.quality) {
      spring::at(result.quality_mismatch, static_cast<std::size_t>(i)) =
          spring::at(actual_qual, static_cast<std::size_t>(i)) !=
          spring::at(stored_qual, static_cast<std::size_t>(i));
    }
    if (channels.id) {
      spring::at(result.id_mismatch, static_cast<std::size_t>(i)) =
          spring::at(actual_id, static_cast<std::size_t>(i)) !=
          spring::at(stored_id, static_cast<std::size_t>(i));
    }
    if (spring::at(result.sequence_mismatch, static_cast<std::size_t>(i)) ||
        spring::at(result.quality_mismatch, static_cast<std::size_t>(i)) ||
        spring::at(result.id_mismatch, static_cast<std::size_t>(i))) {
      result.mismatch = true;
    }
  }
  return result;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/**
 * @brief Compare all channels (legacy helper for fully lossless archives).
 */
inline auto
check_lossless_digests(const bool digests_present, const bool paired_end,
                       const std::span<const uint32_t, 2> stored_seq,
                       const std::span<const uint32_t, 2> stored_qual,
                       const std::span<const uint32_t, 2> stored_id,
                       const std::span<const uint32_t, 2> actual_seq,
                       const std::span<const uint32_t, 2> actual_qual,
                       const std::span<const uint32_t, 2> actual_id)
    -> lossless_digest_check {
  return check_lossless_digests(
      digests_present, paired_end,
      digest_channel_mask{.sequence = true, .quality = true, .id = true},
      stored_seq, stored_qual, stored_id, actual_seq, actual_qual, actual_id);
}

/**
 * @brief Classify digest verification: verified, skipped, or mismatch.
 */
inline auto
verify_reconstructed_digests(const digest_channel_mask channels,
                             const bool digests_present, const bool paired_end,
                             const std::span<const uint32_t, 2> stored_seq,
                             const std::span<const uint32_t, 2> stored_qual,
                             const std::span<const uint32_t, 2> stored_id,
                             const std::span<const uint32_t, 2> actual_seq,
                             const std::span<const uint32_t, 2> actual_qual,
                             const std::span<const uint32_t, 2> actual_id)
    -> digest_verification_result {
  digest_verification_result result;
  result.channels = channels;
  if (!channels.any()) {
    result.status = digest_check_status::skipped_lossy;
    return result;
  }
  if (!digests_present) {
    result.status = digest_check_status::skipped_no_digests;
    return result;
  }
  result.check = check_lossless_digests(true, paired_end, channels, stored_seq,
                                        stored_qual, stored_id, actual_seq,
                                        actual_qual, actual_id);
  result.status = result.check.mismatch ? digest_check_status::mismatch
                                        : digest_check_status::verified;
  return result;
}

/**
 * @brief Classify digest verification from archive preserve/bin flags.
 */
inline auto verify_reconstructed_digests(
    const bool preserve_order, const bool preserve_quality,
    const bool preserve_id, const bool ill_bin_flag, const bool bin_thr_flag,
    const bool digests_present, const bool paired_end,
    const std::span<const uint32_t, 2> stored_seq,
    const std::span<const uint32_t, 2> stored_qual,
    const std::span<const uint32_t, 2> stored_id,
    const std::span<const uint32_t, 2> actual_seq,
    const std::span<const uint32_t, 2> actual_qual,
    const std::span<const uint32_t, 2> actual_id)
    -> digest_verification_result {
  return verify_reconstructed_digests(
      digest_channels_for_archive(preserve_order, preserve_quality, preserve_id,
                                  ill_bin_flag, bin_thr_flag),
      digests_present, paired_end, stored_seq, stored_qual, stored_id,
      actual_seq, actual_qual, actual_id);
}

} // namespace spring

#endif // SPRING_INTEGRITY_UTILS_H_
