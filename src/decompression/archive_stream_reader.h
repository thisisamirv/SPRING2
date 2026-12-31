// Declares the SpringReader streaming decompression API used by library-style
// consumers of SPRING2 archives.

#ifndef SPRING_ARCHIVE_STREAM_READER_H_
#define SPRING_ARCHIVE_STREAM_READER_H_

#include "archive_record_reconstruction.h"
#include "integrity_utils.h"
#include <cstdint>
#include <memory>
#include <string>

namespace spring {

/**
 * @brief Which member of a grouped SPRING2 bundle SpringReader should stream.
 *
 * Non-grouped archives only support Reads. Grouped bundles may also expose
 * Read3 and Index when those lanes were present at compression time.
 *
 * - Reads: R1 (and R2 when paired) from the primary read member.
 * - Read3: the R3 lane (dedicated member, or an R1/R2 alias streamed as
 *   single-end records via next(ReadRecord&)).
 * - Index: I1 (and I2 when present) from the index member.
 */
enum class SpringReaderLane : uint8_t {
  Reads,
  Read3,
  Index,
};

enum class SpringReaderScope : uint8_t {
  All,
  // Reconstruct at most one read block per lane, not the entire archive.
  FirstBlock,
};

struct SpringReaderRange {
  uint64_t start = 0;
  uint64_t end = 0;
};

/**
 * @brief High-level streaming interface for decompressing SPRING2 archives.
 *
 * This class provides a library-style "pull" API. It handles archive
 * extraction, temporary resource management, and leverages background
 * pre-fetching to maintain high throughout without stalling the caller.
 *
 * For grouped bundles, pass SpringReaderLane to select Reads, Read3, or Index.
 * The default constructor opens the primary read member only (R1/R2).
 */
class SpringReader {
public:
  /**
   * @brief Opens a SPRING2 archive for streaming the primary read lane.
   *
   * Equivalent to SpringReader(path, SpringReaderLane::Reads, num_thr).
   *
   * @param archive_path Path to the .sp archive.
   * @param num_thr Number of threads to use for background decompression (0 for
   * auto).
   */
  explicit SpringReader(const std::string &archive_path, int num_thr = 0);

  /**
   * @brief Opens a SPRING2 archive for streaming a specific grouped lane.
   *
   * @param archive_path Path to the .sp archive.
   * @param lane Grouped member to stream (Reads, Read3, or Index).
   * @param num_thr Number of threads to use for background decompression (0 for
   * auto).
   * @param scope Whether to reconstruct the whole member or only its first
   * read block. FirstBlock streams archive members and retains only the first
   * block and required shared streams. Integrity checks still read every
   * member, and shared-stream decoding is not memory-bounded.
   * @throws std::runtime_error if the lane is absent or the archive is not a
   * grouped bundle (for Read3/Index).
   */
  SpringReader(const std::string &archive_path, SpringReaderLane lane,
               int num_thr = 0,
               SpringReaderScope scope = SpringReaderScope::All);

  // Opens the zero-based half-open range in the selected lane's output order.
  SpringReader(const std::string &archive_path, SpringReaderLane lane,
               int num_thr, SpringReaderRange range);

  ~SpringReader();

  // Prevent copying to manage background thread safety.
  SpringReader(const SpringReader &) = delete;
  auto operator=(const SpringReader &) -> SpringReader & = delete;
  SpringReader(SpringReader &&) = delete;
  auto operator=(SpringReader &&) -> SpringReader & = delete;

  /**
   * @brief Lane selected at construction (always Reads for non-grouped
   * archives).
   */
  [[nodiscard]] auto lane() const -> SpringReaderLane;

  /**
   * @brief True when next(mate1, mate2) is the valid call for this reader,
   * false when next(record) is.
   */
  [[nodiscard]] auto paired_end() const -> bool;

  /**
   * @brief Access the compression parameters and metadata stored in the
   * selected archive member.
   */
  [[nodiscard]] auto params() const -> const compression_params &;

  /**
   * @brief Fetches the next record for single-end archives (or an aliased R3
   * lane exposed as single-end).
   *
   * @param record Output struct to populate.
   * @return true if a record was successfully read, false if EOF is reached.
   * @throws std::runtime_error on paired-end archives (use the paired-end
   * overload).
   */
  auto next(ReadRecord &record) -> bool;

  /**
   * @brief Fetches the next pair of records for paired-end archives.
   *
   * @param mate1 Output struct for the first mate.
   * @param mate2 Output struct for the second mate.
   * @return true if a pair was successfully read, false if EOF is reached.
   * @throws std::runtime_error on single-end archives (use the single-end
   * overload).
   */
  auto next(ReadRecord &mate1, ReadRecord &mate2) -> bool;

  /**
   * @brief Retrieves the computed integrity digests for the selected member.
   *
   * Digests are only available in All scope after the archive has been fully
   * consumed via next(). Calling earlier or in FirstBlock scope throws. Prefer
   * verify_digests() when the goal is to compare against params().read_info.
   */
  void get_digests(const decompression_digest_buffers &output);

  /**
   * @brief Compare reconstructed digests to params().read_info CRCs.
   *
   * Requires the same full-consume precondition as get_digests(). Compares
   * sequence always when order is preserved; quality only when preserved and
   * not ill_bin/binary-binned; ids when preserved. Returns an empty check
   * (mismatch == false) when no channels are verifiable or digests were not
   * stored.
   */
  [[nodiscard]] auto verify_digests() -> lossless_digest_check;

private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace spring

#endif // SPRING_ARCHIVE_STREAM_READER_H_
