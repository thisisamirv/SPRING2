// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Streaming
// archive reader utilities and DecompressionSink implementations used to pull
// records out of SPRING archives for library-style consumers.
#include "archive_stream_reader.h"
#include "app/command_internal.h"
#include "archive_index.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "decompression/decompress_archive_io.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "params.h"
#include "progress.h"
#include "resource/memory_budget.h"
#include "sha256.h"
#include "tar_utils.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <queue>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace spring {

namespace {

constexpr std::size_t kProgressLogInterval = 128;
constexpr uint64_t kNanosecondsPerMillisecond = 1'000'000ULL;

constexpr std::array kBlockMemberPrefixes{
    "read_flag.txt.",
    "read_noise.txt.",
    "read_noisepos.bin.",
    "read_pos.bin.",
    "read_pos_pair.bin.",
    "read_rev.txt.",
    "read_rev_pair.txt.",
    "read_lengths.bin.",
    "read_unaligned.txt.",
    "read_1.",
    "read_2.",
    "readlength_1.",
    "readlength_2.",
    "quality_1.",
    "quality_2.",
    "id_1.",
    "id_2.",
    "fasta_layout_1.",
    "fasta_layout_2.",
};

auto range_member_needed(std::string_view name,
                         const decompression_block_range &blocks) -> bool {
  for (const std::string_view prefix : kBlockMemberPrefixes) {
    if (!name.starts_with(prefix)) {
      continue;
    }
    auto suffix = name.substr(prefix.size());
    if (suffix.ends_with(".bsc")) {
      suffix.remove_suffix(4);
    }
    uint32_t number = 0;
    const auto *const suffix_begin = suffix.data();
    const auto *const suffix_end =
        std::next(suffix_begin, static_cast<std::ptrdiff_t>(suffix.size()));
    const auto [end, error] = std::from_chars(suffix_begin, suffix_end, number);
    if (error == std::errc{} && end == suffix_end) {
      return number >= blocks.first && number < blocks.end;
    }
    break;
  }
  return true;
}

auto first_block_member_needed(std::string_view name) -> bool {
  if (name == "cp.bin" || name.starts_with("read_seq.bin") ||
      name == "id_1.bsc" || name == "id_2.bsc" || name == "format_1.bsc" ||
      name == "format_2.bsc" || name == "tail_1.bin" || name == "tail_2.bin" ||
      name == "atac_adapter_1.bin.bsc" || name == "atac_adapter_2.bin.bsc" ||
      name == "cb_prefix.dna.bsc" || name == "cb_prefix.qual.bsc") {
    return true;
  }
  const auto prefix =
      std::ranges::find_if(kBlockMemberPrefixes, [name](std::string_view item) {
        return name.starts_with(item);
      });
  if (prefix == kBlockMemberPrefixes.end()) {
    return false;
  }
  const auto suffix = name.substr(std::string_view(*prefix).size());
  return suffix == "0" || suffix == "0.bsc";
}

auto load_first_block_members(tar::Reader &reader, const std::string &label)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> members;
  std::unordered_map<std::string, sha256_digest> digests;
  std::optional<std::string> manifest;
  std::optional<std::string> index_contents;
  std::vector<tar::Entry> index_entries;
  constexpr std::size_t kReadBufferBytes = 65536;
  std::array<char, kReadBufferBytes> buffer{};
  tar::Entry entry;
  std::size_t retained_bytes = 0;
  while (reader.next(entry)) {
    const std::string name = normalize_archive_entry_name(entry.path);
    if (name.empty() || entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error("Archive contains unsupported entry type: " +
                               name);
    }
    validate_archive_entry_name(name);
    if (name == kArchiveIndexName &&
        entry.size > max_archive_index_size(index_entries)) {
      throw std::runtime_error("Range index is too large for archive members.");
    }
    if (name != kArchiveIndexName && name != kIntegrityManifestName) {
      auto indexed_entry = entry;
      indexed_entry.path = name;
      index_entries.push_back(std::move(indexed_entry));
    }
    if (members.contains(name)) {
      throw std::runtime_error("Duplicate archive member: " + name);
    }
    auto [member, inserted] = members.emplace(name, std::string{});
    static_cast<void>(inserted);
    const bool retain = name == kIntegrityManifestName ||
                        name == kArchiveIndexName ||
                        first_block_member_needed(name);
    Sha256 hash;
    for (;;) {
      const auto count =
          reader.read_payload_chunk(buffer.data(), buffer.size());
      if (count == 0) {
        break;
      }
      hash.update(buffer.data(), count);
      if (retain) {
        member->second.append(buffer.data(), count);
        retained_bytes += count;
      }
    }
    if (name == kIntegrityManifestName) {
      manifest = std::move(member->second);
    } else if (name == kArchiveIndexName) {
      index_contents = member->second;
      digests.emplace(name, hash.final());
    } else {
      digests.emplace(name, hash.final());
    }
  }
  require_archive_integrity_digests(digests, manifest ? &*manifest : nullptr,
                                    label);
  if (index_contents) {
    validate_archive_index(*index_contents, index_entries);
  }
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("First-block archive members retained: " +
            std::to_string(retained_bytes) + " bytes");
  });
  return members;
}

void copy_crc_lane(std::span<const uint32_t, 2> source,
                   std::span<uint32_t, 2> dest) {
  spring::at(dest, 0) = spring::at(source, 0);
  spring::at(dest, 1) = spring::at(source, 1);
}

auto take_record(std::span<std::string> ids, std::span<std::string> reads,
                 std::span<const std::string> qualities, uint32_t index)
    -> ReadRecord {
  ReadRecord record;
  record.id = spring::at(ids, index);
  record.sequence = spring::at(reads, index);
  if (!qualities.empty()) {
    record.quality = spring::at(qualities, index);
  }
  return record;
}

class SpringReaderShutdown final : public std::exception {
public:
  [[nodiscard]] auto what() const noexcept -> const char * override {
    return "SpringReader shutdown requested";
  }
};

/**
 * @brief Sink implementation that buffers records into a thread-safe queue.
 */
class BufferDecompressionSink : public DecompressionSink {
public:
  using StepPair = std::pair<std::vector<ReadRecord>, std::vector<ReadRecord>>;

  BufferDecompressionSink(std::queue<StepPair> &queue, std::mutex &mutex,
                          std::condition_variable &cv, bool &shutdown_requested,
                          bool paired_end, size_t max_queue_size,
                          bool digest_length_framed, int emit_stream_only = -1)
      : queue_(queue), mutex_(mutex), cv_(cv),
        shutdown_requested_(shutdown_requested), paired_end_(paired_end),
        max_queue_size_(max_queue_size), emit_stream_only_(emit_stream_only) {
    set_digest_length_framed(digest_length_framed);
  }

  [[nodiscard]] auto reports_progress() const -> bool override { return false; }

  void consume_step(std::string *id_buffer, int stream_index,
                    std::string *read_buffer, uint32_t count,
                    const std::string *quality_buffer) override {

    std::unique_lock<std::mutex> lock(mutex_.get());
    const auto wait_start = std::chrono::steady_clock::now();
    const bool was_full = queue_.get().size() >= max_queue_size_;
    // Throttle decompression if the queue is full
    cv_.get().wait(
        lock, std::bind_front(&BufferDecompressionSink::queue_has_room, this));
    if (shutdown_requested_.get()) {
      throw SpringReaderShutdown();
    }
    if (was_full) {
      wait_events_++;
      wait_ns_total_ += static_cast<uint64_t>(
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now() - wait_start)
              .count());
    }

    const std::span<std::string> ids(id_buffer, count);
    const std::span<std::string> reads(read_buffer, count);
    std::span<const std::string> qualities;
    if (quality_buffer != nullptr) {
      qualities = std::span<const std::string>(quality_buffer, count);
    }
    for (uint32_t i = 0; i < count; ++i) {
      const std::string *quality =
          qualities.empty() ? nullptr : &spring::at(qualities, i);
      update_stream_digests(stream_index, spring::at(reads, i), quality,
                            spring::at(ids, i));
    }

    // Aliased R3: decode both mates for digests, but only queue the selected
    // stream as single-end records.
    if (emit_stream_only_ >= 0) {
      if (stream_index != emit_stream_only_) {
        return;
      }
      current_step_.first.clear();
      current_step_.first.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        current_step_.first.push_back(take_record(ids, reads, qualities, i));
      }
      current_step_.second.clear();
      queue_.get().push(std::move(current_step_));
      max_queue_depth_ = std::max(max_queue_depth_,
                                  static_cast<uint64_t>(queue_.get().size()));
      steps_pushed_++;
      records_pushed_ += count;
      current_step_ = {};
      lock.unlock();
      cv_.get().notify_all();
      return;
    }

    if (stream_index == 0) {
      current_step_.first.clear();
      current_step_.first.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        current_step_.first.push_back(take_record(ids, reads, qualities, i));
      }
      if (!paired_end_) {
        queue_.get().push(std::move(current_step_));
        max_queue_depth_ = std::max(max_queue_depth_,
                                    static_cast<uint64_t>(queue_.get().size()));
        steps_pushed_++;
        records_pushed_ += count;
        current_step_ = {}; // Reset
        lock.unlock();
        cv_.get().notify_all();
      }
    } else {
      // stream_index == 1
      current_step_.second.clear();
      current_step_.second.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        current_step_.second.push_back(take_record(ids, reads, qualities, i));
      }
      if (current_step_.first.size() != current_step_.second.size()) {
        throw std::runtime_error(
            "Paired-end decompression step has mismatched mate counts (" +
            std::to_string(current_step_.first.size()) + " vs " +
            std::to_string(current_step_.second.size()) + ").");
      }
      queue_.get().push(std::move(current_step_));
      max_queue_depth_ = std::max(max_queue_depth_,
                                  static_cast<uint64_t>(queue_.get().size()));
      steps_pushed_++;
      records_pushed_ += count;
      current_step_ = {}; // Reset
      lock.unlock();
      cv_.get().notify_all();
    }

    if ((steps_pushed_ > 0) && (steps_pushed_ % kProgressLogInterval == 0)) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("block_id=spring-reader:sink, SpringReader sink "
                "progress: pushed_steps=" +
                std::to_string(steps_pushed_) +
                ", pushed_records=" + std::to_string(records_pushed_) +
                ", backpressure_events=" + std::to_string(wait_events_) +
                ", max_queue_depth=" + std::to_string(max_queue_depth_));
      });
    }
  }

  void log_summary() const {
    const uint64_t wait_ms = wait_ns_total_ / kNanosecondsPerMillisecond;
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=spring-reader:sink, SpringReader sink summary: "
              "pushed_steps=" +
              std::to_string(steps_pushed_) +
              ", pushed_records=" + std::to_string(records_pushed_) +
              ", backpressure_events=" + std::to_string(wait_events_) +
              ", backpressure_wait_ms=" + std::to_string(wait_ms) +
              ", max_queue_depth=" + std::to_string(max_queue_depth_));
    });
  }

  void copy_digests(const decompression_digest_buffers &out) const {
    get_digests(
        {.sequence = out.sequence, .quality = out.quality, .id = out.id});
  }

  [[nodiscard]] auto queue_has_room() const -> bool {
    return queue_.get().size() < max_queue_size_ || shutdown_requested_.get();
  }

private:
  std::reference_wrapper<std::queue<StepPair>> queue_;
  std::reference_wrapper<std::mutex> mutex_;
  std::reference_wrapper<std::condition_variable> cv_;
  std::reference_wrapper<bool> shutdown_requested_;
  bool paired_end_;
  size_t max_queue_size_;
  int emit_stream_only_ = -1;
  StepPair current_step_;
  uint64_t steps_pushed_ = 0;
  uint64_t records_pushed_ = 0;
  uint64_t wait_events_ = 0;
  uint64_t wait_ns_total_ = 0;
  uint64_t max_queue_depth_ = 0;
};

} // namespace

class SpringReader::Impl {
public:
  // Disallow copying and moving for safety of background thread and resources.
  Impl(const Impl &) = delete;
  auto operator=(const Impl &) -> Impl & = delete;
  Impl(Impl &&) = delete;
  auto operator=(Impl &&) -> Impl & = delete;

  Impl(std::string archive_path, SpringReaderLane lane, int num_thr,
       SpringReaderScope scope, std::optional<SpringReaderRange> range = {})
      : archive_path_(std::move(archive_path)), lane_(lane),
        user_num_thr_(num_thr), scope_(scope), range_(range) {
    artifact_.scratch_dir.clear();
    std::optional<bundle_manifest> alias_manifest;
    if (range_) {
      open_range(alias_manifest);
    } else {
      const auto manifest_contents =
          scope_ == SpringReaderScope::FirstBlock
              ? read_files_from_nested_tars(archive_path_,
                                            {kBundleManifestName}, {})
              : read_files_from_tar_memory(archive_path_,
                                           {kBundleManifestName});
      if (manifest_contents.contains(kBundleManifestName)) {
        const bundle_manifest manifest = read_bundle_manifest_from_string(
            manifest_contents.at(kBundleManifestName));
        if (scope_ == SpringReaderScope::FirstBlock) {
          open_grouped_first_block(manifest);
          if (lane_ == SpringReaderLane::Read3 &&
              !manifest.read3_alias_source.empty()) {
            alias_manifest = manifest;
          }
        } else {
          open_grouped_member(manifest);
        }
      } else {
        if (lane_ != SpringReaderLane::Reads) {
          throw std::runtime_error(
              "SpringReaderLane::Read3 and SpringReaderLane::Index require a "
              "grouped SPRING2 bundle archive.");
        }
        if (scope_ == SpringReaderScope::FirstBlock) {
          tar::Reader reader{tar::FromFile{archive_path_}};
          artifact_.files = load_first_block_members(reader, archive_path_);
        } else {
          artifact_.files = read_all_files_from_tar_memory(archive_path_);
        }
      }
    }

    if (!range_ && scope_ != SpringReaderScope::FirstBlock) {
      require_archive_integrity(artifact_.files, archive_path_,
                                /*warn_if_absent=*/true);
    }

    if (!artifact_.contains("cp.bin")) {
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return "block_id=spring-reader:metadata, SpringReader metadata "
               "open failure: path=cp.bin, expected_bytes=1, "
               "actual_bytes=0, index=0";
      });
      throw std::runtime_error("Failed to read archive metadata.");
    }
    try {
      read_archive_compression_params(artifact_, params_);
    } catch (const std::exception &) {
      throw std::runtime_error("Failed to parse archive metadata.");
    }
    if (alias_manifest) {
      verify_read3_alias_binding(*alias_manifest, params_,
                                 /*require_digests=*/false);
    }
    decompression_plan_ = build_archive_decompression_plan(params_);
    ensure_archive_decompression_plan_supported(decompression_plan_);

    decode_num_thr_ =
        (user_num_thr_ > 0) ? user_num_thr_ : params_.encoding.num_thr;

    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("block_id=spring-reader:init, SpringReader init: archive=" +
              archive_path_ + ", lane=" + lane_name(lane_) + ", paired_end=" +
              std::string(params_.encoding.paired_end ? "true" : "false") +
              ", expose_single_end=" +
              std::string(expose_as_single_end_ ? "true" : "false") +
              ", long_mode=" +
              std::string(params_.encoding.long_flag ? "true" : "false") +
              ", archive_format_version=" +
              std::to_string(decompression_plan_.archive_format_version) +
              ", compressor_version=" + decompression_plan_.compressor_version +
              ", decompression_route=" +
              archive_decompression_route_name(decompression_plan_) +
              ", encoding_threads=" + std::to_string(params_.encoding.num_thr) +
              ", decoding_threads=" + std::to_string(decode_num_thr_));
    });

    // Start worker thread
    if (!worker_stack_.try_reserve(1)) {
      throw std::bad_alloc();
    }
    worker_thread_ = std::thread(&Impl::run_worker, this);
  }

  ~Impl() {
    {
      std::scoped_lock<std::mutex> const lock(mutex_);
      shutdown_requested_ = true;
    }
    cv_.notify_all();
    if (worker_thread_.joinable()) {
      worker_thread_.join();
    }
  }

  auto next(ReadRecord &mate1, ReadRecord *mate2) -> bool {
    if (!range_) {
      return next_untrimmed(mate1, mate2);
    }
    if (range_remaining_ == 0) {
      if (!range_drained_) {
        while (next_untrimmed(mate1, mate2)) {
        }
        range_drained_ = true;
      }
      return false;
    }
    while (range_skip_ > 0) {
      if (!next_untrimmed(mate1, mate2)) {
        throw std::runtime_error("Archive ended before requested range.");
      }
      --range_skip_;
    }
    if (!next_untrimmed(mate1, mate2)) {
      throw std::runtime_error("Archive ended before requested range.");
    }
    --range_remaining_;
    return true;
  }

  auto next_untrimmed(ReadRecord &mate1, ReadRecord *mate2) -> bool {
    for (;;) {
      if (!current_step_cache_.first.empty() &&
          cache_pos_ < current_step_cache_.first.size()) {
        if (mate2 != nullptr && current_step_cache_.second.size() !=
                                    current_step_cache_.first.size()) {
          throw std::runtime_error(
              "Paired-end SpringReader step has mismatched mate counts (" +
              std::to_string(current_step_cache_.first.size()) + " vs " +
              std::to_string(current_step_cache_.second.size()) + ").");
        }
        mate1 = std::move(current_step_cache_.first.at(cache_pos_));
        if (mate2 != nullptr) {
          *mate2 = std::move(current_step_cache_.second.at(cache_pos_));
        }
        cache_pos_++;

        const bool empty_mate1 = mate1.id.empty() && mate1.sequence.empty();
        const bool empty_mate2 = (mate2 == nullptr) ||
                                 (mate2->id.empty() && mate2->sequence.empty());
        if (empty_mate1 && empty_mate2) {
          throw std::runtime_error(
              "Corrupt archive: SpringReader encountered an empty record "
              "(missing id and sequence); refusing to skip silently");
        }

        return true;
      }

      // Try to get next batch
      std::unique_lock<std::mutex> lock(mutex_);
      const bool queue_was_empty = queue_.empty() && !worker_done_;
      const auto wait_start = std::chrono::steady_clock::now();
      cv_.wait(lock, std::bind_front(&Impl::batch_ready, this));
      if (queue_was_empty) {
        consumer_wait_events_++;
        consumer_wait_ns_total_ += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - wait_start)
                .count());
      }

      if (worker_exception_) {
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return (
              "block_id=spring-reader:consumer, SpringReader consumer rethrow: "
              "archive=" +
              archive_path_ +
              ", popped_batches=" + std::to_string(queue_batches_popped_) +
              ", popped_records=" + std::to_string(queue_records_popped_) +
              ", queued_batches=" + std::to_string(queue_.size()));
        });
        std::rethrow_exception(worker_exception_);
      }

      if (queue_.empty() && worker_done_) {
        return false;
      }

      current_step_cache_ = std::move(queue_.front());
      queue_.pop();
      queue_batches_popped_++;
      queue_records_popped_ += current_step_cache_.first.size();
      lock.unlock();
      cv_.notify_all(); // Notify worker that space is available

      if (mate2 != nullptr && current_step_cache_.second.size() !=
                                  current_step_cache_.first.size()) {
        throw std::runtime_error(
            "Paired-end SpringReader step has mismatched mate counts (" +
            std::to_string(current_step_cache_.first.size()) + " vs " +
            std::to_string(current_step_cache_.second.size()) + ").");
      }

      if ((queue_batches_popped_ > 0) &&
          (queue_batches_popped_ % kProgressLogInterval == 0)) {
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("block_id=spring-reader:consumer, SpringReader consumer "
                  "progress: "
                  "popped_batches=" +
                  std::to_string(queue_batches_popped_) +
                  ", popped_records=" + std::to_string(queue_records_popped_) +
                  ", wait_events=" + std::to_string(consumer_wait_events_) +
                  ", wait_ms=" +
                  std::to_string(consumer_wait_ns_total_ /
                                 kNanosecondsPerMillisecond));
        });
      }

      cache_pos_ = 0;
      // Skip empty batches instead of treating them as EOF; a spurious empty
      // push must not end the stream while the worker may still produce data.
      if (current_step_cache_.first.empty()) {
        continue;
      }
    }
  }

  [[nodiscard]] auto params() const -> const compression_params & {
    return params_;
  }

  [[nodiscard]] auto lane() const -> SpringReaderLane { return lane_; }

  [[nodiscard]] auto api_paired_end() const -> bool {
    return params_.encoding.paired_end && !expose_as_single_end_;
  }

  void get_digests(const decompression_digest_buffers &out) {
    std::scoped_lock<std::mutex> const lock(mutex_);
    const bool cache_drained = current_step_cache_.first.empty() ||
                               cache_pos_ >= current_step_cache_.first.size();
    if (worker_exception_) {
      std::rethrow_exception(worker_exception_);
    }
    if (!worker_done_ || !queue_.empty() || !cache_drained || !digests_ready_) {
      throw std::runtime_error(
          "SpringReader digests are only available after the archive has "
          "been fully consumed.");
    }
    copy_crc_lane(sequence_crc_, out.sequence);
    copy_crc_lane(quality_crc_, out.quality);
    copy_crc_lane(id_crc_, out.id);
  }

  [[nodiscard]] auto verify_digests() -> lossless_digest_check {
    std::array<uint32_t, 2> seq_crc{};
    std::array<uint32_t, 2> qual_crc{};
    std::array<uint32_t, 2> id_crc{};
    get_digests(decompression_digest_buffers{
        .sequence = seq_crc,
        .quality = qual_crc,
        .id = id_crc,
    });

    const digest_verification_result result = verify_reconstructed_digests(
        params_.encoding.preserve_order, params_.encoding.preserve_quality,
        params_.encoding.preserve_id, params_.quality.ill_bin_flag,
        params_.quality.bin_thr_flag, params_.read_info.digests_present,
        params_.encoding.paired_end,
        digest_comparison{
            .stored =
                {
                    .sequence = params_.read_info.sequence_crc,
                    .quality = params_.read_info.quality_crc,
                    .id = params_.read_info.id_crc,
                },
            .actual =
                {
                    .sequence = seq_crc,
                    .quality = qual_crc,
                    .id = id_crc,
                },
        });
    if (result.status == digest_check_status::skipped_lossy ||
        result.status == digest_check_status::skipped_no_digests) {
      return {};
    }
    return result.check;
  }

private:
  auto mark_worker_done(const std::exception_ptr &error, bool digests_ready)
      -> void {
    try {
      {
        std::scoped_lock<std::mutex> const lock(mutex_);
        if (error) {
          worker_exception_ = error;
        }
        if (digests_ready) {
          digests_ready_ = true;
        }
        worker_done_ = true;
      }
      cv_.notify_all();
    } catch (const std::exception &failure) {
      static_cast<void>(failure.what());
    }
  }

  auto run_worker() -> void {
    try {
      const auto worker_start = std::chrono::steady_clock::now();
      const bool sink_paired_end =
          params_.encoding.paired_end && emit_stream_only_ < 0;
      BufferDecompressionSink sink(
          queue_, mutex_, cv_, shutdown_requested_, sink_paired_end, 2,
          params_.read_info.digest_length_framed, emit_stream_only_);
      execute_archive_decompression_plan(
          artifact_, sink, params_, decompression_plan_, decode_num_thr_,
          scope_ == SpringReaderScope::FirstBlock, range_blocks_);
      sink.log_summary();
      sink.copy_digests(decompression_digest_buffers{
          .sequence = sequence_crc_,
          .quality = quality_crc_,
          .id = id_crc_,
      });
      const auto elapsed_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now() - worker_start)
              .count();
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return ("block_id=spring-reader:worker, SpringReader worker "
                "finished: elapsed_ms=" +
                std::to_string(elapsed_ms));
      });
      mark_worker_done(nullptr, !range_ && scope_ == SpringReaderScope::All);
    } catch (const SpringReaderShutdown &) {
      mark_worker_done(nullptr, false);
    } catch (...) {
      const std::exception_ptr error = std::current_exception();
      try {
        std::scoped_lock<std::mutex> const lock(mutex_);
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("block_id=spring-reader:worker, SpringReader worker error "
                  "branch: archive=" +
                  archive_path_ +
                  ", queued_batches=" + std::to_string(queue_.size()) +
                  ", popped_batches=" + std::to_string(queue_batches_popped_));
        });
      } catch (const std::exception &failure) {
        static_cast<void>(failure.what());
      }
      mark_worker_done(error, false);
    }
  }

  [[nodiscard]] auto batch_ready() const -> bool {
    return !queue_.empty() || worker_done_;
  }

  static auto lane_name(SpringReaderLane lane) -> const char * {
    switch (lane) {
    case SpringReaderLane::Reads:
      return "reads";
    case SpringReaderLane::Read3:
      return "read3";
    case SpringReaderLane::Index:
      return "index";
    }
    return "unknown";
  }

  auto load_range_selection(const std::function<bool(std::string_view)> &select)
      -> indexed_archive_selection {
    if (range_group_member_.empty()) {
      tar::Reader reader{tar::FromFile{archive_path_}};
      return read_indexed_archive_selection(reader, select);
    }
    tar::Reader outer{tar::FromFile{archive_path_}};
    std::unordered_set<std::string> names;
    std::optional<indexed_archive_selection> selected;
    tar::Entry entry;
    while (outer.next(entry)) {
      const std::string name = normalize_archive_entry_name(entry.path);
      if (name.empty() || entry.type == tar::EntryType::Directory) {
        outer.skip_payload();
        continue;
      }
      if (entry.type != tar::EntryType::Regular) {
        throw std::runtime_error("Archive contains unsupported entry type: " +
                                 name);
      }
      validate_archive_entry_name(name);
      if (!names.insert(name).second) {
        throw std::runtime_error("Duplicate archive member: " + name);
      }
      if (name == range_group_member_) {
        tar::Reader nested(
            [&](char *dst, size_t count) {
              return outer.read_payload_chunk(dst, count);
            },
            [&](uint64_t count) { outer.skip_payload_chunk(count); });
        selected = read_indexed_archive_selection(nested, select);
        outer.skip_payload();
      } else if (name == kBundleManifestName) {
        if (outer.read_payload() != range_bundle_contents_) {
          throw std::runtime_error("Grouped archive metadata changed.");
        }
      } else if (name == kIntegrityManifestName) {
        if (!range_outer_integrity_ ||
            outer.read_payload() != *range_outer_integrity_) {
          throw std::runtime_error(
              "Grouped archive integrity metadata changed.");
        }
      } else {
        outer.skip_payload();
      }
    }
    if (!selected || !names.contains(kBundleManifestName) ||
        names.contains(kIntegrityManifestName) !=
            range_outer_integrity_.has_value()) {
      throw std::runtime_error(
          "Grouped archive members changed or are missing.");
    }
    if (range_outer_integrity_) {
      const auto manifest = parse_integrity_manifest(*range_outer_integrity_);
      if (manifest.members.size() != names.size() - 1) {
        throw std::runtime_error(
            "Grouped integrity manifest member count mismatch.");
      }
      for (const auto &member : manifest.members) {
        if (!names.contains(member.path) ||
            member.path == kIntegrityManifestName) {
          throw std::runtime_error(
              "Grouped integrity manifest member mismatch.");
        }
        if (member.path == kBundleManifestName &&
            member.digest != sha256_bytes(range_bundle_contents_)) {
          throw std::runtime_error(
              "Grouped metadata integrity digest mismatch.");
        }
      }
    }
    return std::move(*selected);
  }

  void open_range(std::optional<bundle_manifest> &alias_manifest) {
    if (!range_) {
      throw std::logic_error("Range opening requires a record range.");
    }
    const auto &range = *range_;
    if (range.start > range.end) {
      throw std::invalid_argument("Record range is reversed.");
    }
    const auto outer = read_files_from_tar_memory(
        archive_path_, {kBundleManifestName, kIntegrityManifestName});
    if (const auto bundle = outer.find(kBundleManifestName);
        bundle != outer.end()) {
      range_bundle_contents_ = bundle->second;
      if (const auto integrity = outer.find(kIntegrityManifestName);
          integrity != outer.end()) {
        range_outer_integrity_ = integrity->second;
      }
      const auto manifest = read_bundle_manifest_from_string(bundle->second);
      switch (lane_) {
      case SpringReaderLane::Reads:
        range_group_member_ = manifest.read_archive_name;
        break;
      case SpringReaderLane::Read3:
        if (!manifest.has_r3) {
          throw std::runtime_error(
              "Grouped archive does not contain an R3 lane.");
        }
        if (manifest.read3_alias_source.empty()) {
          range_group_member_ = manifest.read3_archive_name;
        } else {
          range_group_member_ = manifest.read_archive_name;
          emit_stream_only_ = manifest.read3_alias_source == "R2" ? 1 : 0;
          expose_as_single_end_ = true;
          alias_manifest = manifest;
        }
        break;
      case SpringReaderLane::Index:
        if (!manifest.has_index) {
          throw std::runtime_error(
              "Grouped archive does not contain an index lane.");
        }
        range_group_member_ = manifest.index_archive_name;
        break;
      }
    } else if (lane_ != SpringReaderLane::Reads) {
      throw std::runtime_error("Selected lane is unsupported for a standard "
                               "archive.");
    }
    auto metadata = load_range_selection(
        [](std::string_view name) { return name == "cp.bin"; });
    artifact_.files = std::move(metadata.members);
    read_archive_compression_params(artifact_, params_);
    if (params_.read_info.archive_format_version != ARCHIVE_FORMAT_VERSION_V3 ||
        params_.read_info.legacy_spring ||
        params_.encoding.cb_prefix_stripped ||
        params_.encoding.poly_at_stripped ||
        params_.encoding.atac_adapter_stripped) {
      throw std::runtime_error("Unsupported archive format for range reads.");
    }
    ensure_archive_decompression_plan_supported(
        build_archive_decompression_plan(params_));
    const uint64_t count = params_.encoding.paired_end
                               ? params_.read_info.num_reads / 2
                               : params_.read_info.num_reads;
    const uint32_t block_size =
        resolve_num_reads_per_block(params_, params_.encoding.long_flag);
    if (range.end > count) {
      throw std::invalid_argument("Record range is out of bounds.");
    }
    decompression_block_range blocks;
    if (range.start != range.end) {
      blocks.first = static_cast<uint32_t>(range.start / block_size);
      blocks.end = static_cast<uint32_t>(((range.end - 1) / block_size) + 1);
      range_skip_ =
          range.start - (static_cast<uint64_t>(blocks.first) * block_size);
    }
    range_remaining_ = range.end - range.start;
    range_blocks_ = blocks;
    const auto metadata_bytes = artifact_.require("cp.bin");
    auto selected = load_range_selection([&](std::string_view name) {
      return name == "cp.bin" ||
             (range_remaining_ > 0 && range_member_needed(name, blocks));
    });
    const auto cp = selected.members.find("cp.bin");
    if (cp == selected.members.end() || cp->second != metadata_bytes) {
      throw std::runtime_error(
          "Archive metadata changed during range opening.");
    }
    artifact_.files = std::move(selected.members);
  }

  void open_grouped_first_block(const bundle_manifest &manifest) {
    std::string member_name;
    switch (lane_) {
    case SpringReaderLane::Reads:
      member_name = manifest.read_archive_name;
      break;
    case SpringReaderLane::Read3:
      if (!manifest.has_r3) {
        throw std::runtime_error(
            "Grouped archive does not contain an R3 lane.");
      }
      if (manifest.read3_alias_source.empty()) {
        member_name = manifest.read3_archive_name;
      } else {
        member_name = manifest.read_archive_name;
        emit_stream_only_ = manifest.read3_alias_source == "R2" ? 1 : 0;
        expose_as_single_end_ = true;
      }
      break;
    case SpringReaderLane::Index:
      if (!manifest.has_index) {
        throw std::runtime_error(
            "Grouped archive does not contain an index lane.");
      }
      member_name = manifest.index_archive_name;
      break;
    }
    tar::Reader outer{tar::FromFile{archive_path_}};
    tar::Entry entry;
    while (outer.next(entry)) {
      const std::string name = normalize_archive_entry_name(entry.path);
      if (name == member_name && entry.type == tar::EntryType::Regular) {
        tar::Reader nested{[&](char *data, std::size_t size) {
          return outer.read_payload_chunk(data, size);
        }};
        artifact_.files =
            load_first_block_members(nested, archive_path_ + "/" + member_name);
        return;
      }
      outer.skip_payload();
    }
    throw std::runtime_error("Failed to read grouped archive member: " +
                             member_name);
  }

  void load_member_archive_bytes(const std::string &member_name) {
    const auto grouped_archives =
        read_files_from_tar_memory(archive_path_, {member_name});
    auto const member_it = grouped_archives.find(member_name);
    if (member_it == grouped_archives.end()) {
      throw std::runtime_error("Failed to read grouped archive member: " +
                               member_name);
    }
    artifact_.files = read_all_files_from_tar_bytes(member_it->second);
  }

  void open_grouped_member(const bundle_manifest &manifest) {
    switch (lane_) {
    case SpringReaderLane::Reads:
      load_member_archive_bytes(manifest.read_archive_name);
      break;
    case SpringReaderLane::Read3: {
      if (!manifest.has_r3) {
        throw std::runtime_error(
            "Grouped archive does not contain an R3 lane.");
      }
      if (!manifest.read3_alias_source.empty()) {
        // R3 aliases R1 or R2 from the primary read member: stream that mate
        // alone via next(ReadRecord&).
        const auto read_member_bytes = read_files_from_tar_memory(
            archive_path_, {manifest.read_archive_name});
        auto const member_it =
            read_member_bytes.find(manifest.read_archive_name);
        if (member_it == read_member_bytes.end()) {
          throw std::runtime_error("Failed to read grouped archive member: " +
                                   manifest.read_archive_name);
        }
        verify_read3_alias_binding(manifest, member_it->second,
                                   /*require_digests=*/false);
        artifact_.files = read_all_files_from_tar_bytes(member_it->second);
        emit_stream_only_ = (manifest.read3_alias_source == "R2") ? 1 : 0;
        expose_as_single_end_ = true;
      } else {
        load_member_archive_bytes(manifest.read3_archive_name);
      }
      break;
    }
    case SpringReaderLane::Index:
      if (!manifest.has_index) {
        throw std::runtime_error(
            "Grouped archive does not contain an index lane.");
      }
      load_member_archive_bytes(manifest.index_archive_name);
      break;
    }
  }

  std::string archive_path_;
  SpringReaderLane lane_ = SpringReaderLane::Reads;
  decompression_archive_artifact artifact_;
  compression_params params_;
  archive_decompression_plan decompression_plan_;
  int user_num_thr_;
  SpringReaderScope scope_;
  std::optional<SpringReaderRange> range_;
  std::optional<decompression_block_range> range_blocks_;
  std::string range_group_member_;
  std::string range_bundle_contents_;
  std::optional<std::string> range_outer_integrity_;
  uint64_t range_skip_ = 0;
  uint64_t range_remaining_ = 0;
  bool range_drained_ = false;
  int decode_num_thr_ = 1;
  int emit_stream_only_ = -1;
  bool expose_as_single_end_ = false;

  ScopedThreadStackReservation worker_stack_;
  std::thread worker_thread_;
  std::queue<BufferDecompressionSink::StepPair> queue_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool shutdown_requested_ = false;
  bool worker_done_ = false;
  bool digests_ready_ = false;
  std::exception_ptr worker_exception_ = nullptr;
  std::array<uint32_t, 2> sequence_crc_{};
  std::array<uint32_t, 2> quality_crc_{};
  std::array<uint32_t, 2> id_crc_{};
  uint64_t consumer_wait_events_ = 0;
  uint64_t consumer_wait_ns_total_ = 0;
  uint64_t queue_batches_popped_ = 0;
  uint64_t queue_records_popped_ = 0;

  BufferDecompressionSink::StepPair current_step_cache_;
  size_t cache_pos_ = 0;
};

SpringReader::SpringReader(const std::string &archive_path, int num_thr)
    : impl_(std::make_unique<Impl>(archive_path, SpringReaderLane::Reads,
                                   num_thr, SpringReaderScope::All)) {}

SpringReader::SpringReader(const std::string &archive_path,
                           SpringReaderLane lane, int num_thr,
                           SpringReaderScope scope)
    : impl_(std::make_unique<Impl>(archive_path, lane, num_thr, scope)) {}

SpringReader::SpringReader(const std::string &archive_path,
                           SpringReaderLane lane, int num_thr,
                           SpringReaderRange range)
    : impl_(std::make_unique<Impl>(archive_path, lane, num_thr,
                                   SpringReaderScope::All, range)) {}

SpringReader::~SpringReader() = default;

auto SpringReader::lane() const -> SpringReaderLane { return impl_->lane(); }

auto SpringReader::paired_end() const -> bool {
  return impl_->api_paired_end();
}

auto SpringReader::params() const -> const compression_params & {
  return impl_->params();
}

auto SpringReader::next(ReadRecord &record) -> bool {
  if (impl_->api_paired_end()) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return "block_id=spring-reader:api, SpringReader API mode "
             "mismatch: next(record) called for paired-end archive";
    });
    throw std::runtime_error("Archive is paired-end, use next(mate1, mate2)");
  }
  return impl_->next(record, nullptr);
}

auto SpringReader::next(ReadRecord &mate1, ReadRecord &mate2) -> bool {
  if (!impl_->api_paired_end()) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return "block_id=spring-reader:api, SpringReader API mode mismatch: "
             "next(mate1,mate2) called for single-end archive";
    });
    throw std::runtime_error("Archive is single-end, use next(record)");
  }
  return impl_->next(mate1, &mate2);
}

void SpringReader::get_digests(const decompression_digest_buffers &output) {
  impl_->get_digests(output);
}

auto SpringReader::verify_digests() -> lossless_digest_check {
  return impl_->verify_digests();
}

} // namespace spring
