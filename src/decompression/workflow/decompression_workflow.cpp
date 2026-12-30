// pipeline TUs enable-all remainder Implements the top-level decompression
// workflows on top of the shared workflow helpers.

#include "app/command_internal.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "common/test_failure_injection.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "decompression/workflow/grouped_lane_recovery.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "interrupt.h"
#include "params.h"
#include "progress.h"
#include "thread_pool.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

namespace {

class StagedOutputs {
public:
  StagedOutputs() = default;
  StagedOutputs(const StagedOutputs &) = delete;
  auto operator=(const StagedOutputs &) -> StagedOutputs & = delete;
  StagedOutputs(StagedOutputs &&) = delete;
  auto operator=(StagedOutputs &&) -> StagedOutputs & = delete;

  ~StagedOutputs() {
    for (const auto &entry : entries_) {
      std::error_code ec;
      std::filesystem::remove(entry.staged, ec);
      if (ec) {
        static_cast<void>(
            std::fputs("Warning: failed to remove staged output.\n", stderr));
      }
      ec.clear();
      std::filesystem::remove(entry.directory, ec);
      if (ec) {
        static_cast<void>(
            std::fputs("Warning: failed to remove staging directory; it may "
                       "contain an output backup.\n",
                       stderr));
      }
    }
  }

  auto add(const std::string &output) -> std::string {
    namespace fs = std::filesystem;
    fs::path target = fs::absolute(fs::path(output));
    std::error_code ec;
    const auto link_status = fs::symlink_status(target, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
      throw std::runtime_error("Failed to inspect output path: " + output +
                               ": " + ec.message());
    }
    if (fs::is_symlink(link_status)) {
      target = fs::canonical(target);
    }
    if (fs::exists(target) && !fs::is_regular_file(target)) {
      throw std::runtime_error("Output path is not a regular file: " + output);
    }

    static std::atomic<uint64_t> next_id{0};
    const auto tick =
        std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path directory;
    constexpr int kMaxStagingAttempts = 100;
    for (int attempt = 0; attempt < kMaxStagingAttempts; ++attempt) {
      directory =
          target.parent_path() / (".spring2-output-" + std::to_string(tick) +
                                  "-" + std::to_string(next_id.fetch_add(1)));
      ec.clear();
      if (fs::create_directory(directory, ec)) {
        break;
      }
      if (ec) {
        throw std::runtime_error("Failed to create output staging directory: " +
                                 ec.message());
      }
      directory.clear();
    }
    if (directory.empty()) {
      throw std::runtime_error("Failed to allocate output staging directory.");
    }
    Entry entry{
        .target = target,
        .directory = directory,
        .staged = {},
        .backup = {},
    };
    entry.staged = entry.directory / fs::path(output).filename();
    entry.backup = entry.staged;
    entry.backup += ".spring2-backup";
    entries_.push_back(std::move(entry));
    return entries_.back().staged.string();
  }

  void commit() {
    namespace fs = std::filesystem;
    try {
      std::size_t install_index = 0;
      for (auto &entry : entries_) {
        ++install_index;
        if (fs::exists(entry.target)) {
          fs::permissions(entry.staged, fs::status(entry.target).permissions());
          fs::rename(entry.target, entry.backup);
          entry.backed_up = true;
        }
        const std::string failpoint =
            "decompression-install-" + std::to_string(install_index);
        if (spring::test_hooks::failure_requested(failpoint)) {
          throw fs::filesystem_error(
              "Injected decompression output rename failure", entry.staged,
              entry.target, std::make_error_code(std::errc::permission_denied));
        }
        fs::rename(entry.staged, entry.target);
        entry.installed = true;
      }
    } catch (const fs::filesystem_error &failure) {
      std::string message = "Failed to install decompressed outputs: ";
      message += failure.what();
      for (const auto &entry : std::views::reverse(entries_)) {
        std::error_code ec;
        if (entry.installed) {
          fs::remove(entry.target, ec);
          if (ec) {
            message += "; failed to remove output " + entry.target.string() +
                       ": " + ec.message();
            continue;
          }
        }
        if (entry.backed_up) {
          fs::rename(entry.backup, entry.target, ec);
          if (ec) {
            message += "; original retained at " + entry.backup.string() +
                       ": " + ec.message();
          }
        }
      }
      throw std::runtime_error(message);
    }
    // The new outputs are already in place, so failing to delete a backup of
    // the previous files must not turn a successful run into a failure.
    for (const auto &entry : entries_) {
      if (!entry.backed_up) {
        continue;
      }
      std::error_code remove_error;
      fs::remove(entry.backup, remove_error);
      if (remove_error) {
        // A read-only original keeps its permission bits on the backup.
        fs::permissions(entry.backup, fs::perms::owner_write,
                        fs::perm_options::add, remove_error);
        remove_error.clear();
        fs::remove(entry.backup, remove_error);
      }
      if (remove_error) {
        std::cerr << "Warning: could not remove the backup of the previous "
                  << entry.target.string() << " (" << entry.backup.string()
                  << "): " << remove_error.message() << "\n";
      }
    }
  }

private:
  struct Entry {
    std::filesystem::path target;
    std::filesystem::path directory;
    std::filesystem::path staged;
    std::filesystem::path backup;
    bool backed_up = false;
    bool installed = false;
  };
  std::vector<Entry> entries_;
};

auto peek_grouped_member_params(const std::string &member_archive_bytes)
    -> compression_params {
  auto contents = read_files_from_tar_bytes(member_archive_bytes, {"cp.bin"});
  if (!contents.contains("cp.bin")) {
    throw std::runtime_error(
        "Could not find cp.bin while reading grouped member metadata.");
  }
  compression_params cp{};
  decompression_archive_artifact artifact;
  artifact.files = std::move(contents);
  artifact.scratch_dir.clear();
  try {
    read_archive_compression_params(artifact, cp);
  } catch (const std::exception &ex) {
    throw std::runtime_error(
        std::string("Could not parse cp.bin while reading grouped metadata: ") +
        ex.what());
  }
  return cp;
}

auto peek_member_stream_was_gzipped(const std::string &member_archive_bytes,
                                    const int stream_index) -> bool {
  if (stream_index < 0 || stream_index > 1) {
    throw std::runtime_error(
        "Invalid stream index while peeking gzip metadata.");
  }
  const compression_params cp =
      peek_grouped_member_params(member_archive_bytes);
  return spring::at(cp.gzip.streams, static_cast<std::size_t>(stream_index))
      .was_gzipped;
}

// Content digests are enforced separately, so a formatting difference warns
// instead of withholding otherwise verified records.
void warn_if_text_format_differs(const DecompressionSink &sink) {
  if (!sink.text_format_matches()) {
    Logger::log_warning(
        "Record content was verified, but the output does not reproduce the "
        "original text formatting.");
  }
}

void verify_decompression_digests(DecompressionSink &sink,
                                  const compression_params &cp,
                                  const digest_channel_mask channels) {
  // Only show the timed "Verifying integrity" step when a real CRC compare
  // will run. Lossy / no-digest archives skip without a no-op timed stage.
  if (!channels.any()) {
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return "Integrity digest check skipped: no verifiable "
             "channels (e.g. order stripped).";
    });
  } else if (!cp.read_info.digests_present) {
    // Legacy Spring / pre-digest SPRING2 archives cannot verify record digests.
    Logger::log_warning(
        "Archive has verifiable channels but no stored digests; skipping "
        "reconstructed-digest verification.");
  } else {
    run_timed_step("Verifying integrity ...", "Integrity check", [&]() -> void {
      std::array<std::uint32_t, 2> seq_crc{};
      std::array<std::uint32_t, 2> qual_crc{};
      std::array<std::uint32_t, 2> id_crc{};
      sink.get_digests(
          {.sequence = seq_crc, .quality = qual_crc, .id = id_crc});
      const digest_verification_result result = verify_reconstructed_digests(
          channels, /*digests_present=*/true, cp.encoding.paired_end,
          digest_comparison{
              .stored =
                  {
                      .sequence = cp.read_info.sequence_crc,
                      .quality = cp.read_info.quality_crc,
                      .id = cp.read_info.id_crc,
                  },
              .actual =
                  {
                      .sequence = seq_crc,
                      .quality = qual_crc,
                      .id = id_crc,
                  },
          });

      switch (result.status) {
      case digest_check_status::verified:
        spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
          return ("Integrity digests verified (channels: sequence" +
                  std::string(result.channels.quality ? "+quality" : "") +
                  std::string(result.channels.id ? "+id" : "") + ").");
        });
        break;
      case digest_check_status::skipped_lossy:
      case digest_check_status::skipped_no_digests:
        // Unreachable: gated on channels.any() && digests_present above.
        break;
      case digest_check_status::mismatch:
        for (int stream_index = 0; stream_index < result.check.stream_count;
             ++stream_index) {
          const auto index = static_cast<std::size_t>(stream_index);
          if (spring::at(result.check.sequence_mismatch, index)) {
            Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                              " sequence digest mismatch.");
          }
          if (spring::at(result.check.quality_mismatch, index)) {
            Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                              " quality digest mismatch.");
          }
          if (spring::at(result.check.id_mismatch, index)) {
            Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                              " ID digest mismatch.");
          }
        }
        Logger::log_error("Integrity check failed during decompression.");
        throw std::runtime_error(
            "ARCHIVE INTEGRITY CHECK FAILED: Reconstructed data does not match "
            "original digests. The archive may be corrupted.");
      }
    });
  }
}

void decompress_archive_artifact(const decompression_archive_artifact &artifact,
                                 const std::vector<std::string> &input_paths,
                                 const std::vector<std::string> &output_paths,
                                 const int num_thr, const bool unzip_flag) {
  const auto decompression_start = clock_type::now();
  auto *progress_ptr = ProgressBar::GlobalInstance();
  ProgressBar dummy_progress(progress_ptr == nullptr);
  compression_params cp{};

  const std::string container_label =
      input_paths.empty() ? std::string("archive") : input_paths.front();
  require_archive_integrity(artifact.files, container_label,
                            /*warn_if_absent=*/true);

  read_archive_compression_params(artifact, cp);
  const archive_decompression_plan decompression_plan =
      build_archive_decompression_plan(cp);
  ensure_archive_decompression_plan_supported(decompression_plan);

  const bool paired_end = cp.encoding.paired_end;
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return (
        "Archive metadata: paired_end=" +
        std::string(cp.encoding.paired_end ? "true" : "false") +
        ", long_mode=" + std::string(cp.encoding.long_flag ? "true" : "false") +
        ", preserve_order=" +
        std::string(cp.encoding.preserve_order ? "true" : "false") +
        ", preserve_quality=" +
        std::string(cp.encoding.preserve_quality ? "true" : "false") +
        ", preserve_id=" +
        std::string(cp.encoding.preserve_id ? "true" : "false") +
        ", fasta_mode=" +
        std::string(cp.encoding.fasta_mode ? "true" : "false") +
        ", archive_format_version=" +
        std::to_string(decompression_plan.archive_format_version) +
        ", compressor_version=" + decompression_plan.compressor_version +
        ", decompression_route=" +
        archive_decompression_route_name(decompression_plan));
  });

  const decompression_io_config io_config = resolve_decompression_io(
      input_paths, output_paths, paired_end, cp.gzip.streams.at(0).was_gzipped,
      cp.gzip.streams.at(1).was_gzipped, unzip_flag,
      cp.read_info.input_filename_1, cp.read_info.input_filename_2,
      cp.encoding.fasta_mode);
  validate_output_targets(
      io_config.archive_path,
      paired_end ? std::vector<std::string>{io_config.output_path_1,
                                            io_config.output_path_2,}
                 : std::vector<std::string>{io_config.output_path_1});

  auto const has_compressed_suffix = [](const std::string &path) -> bool {
    return path_has_gzip_suffix(path);
  };

  std::array<bool, 2> should_gzip{};
  std::array<bool, 2> should_bgzf{};
  std::array<int, 2> compression_levels{
      cp.encoding.compression_level,
      cp.encoding.compression_level,
  };
  for (int stream_index = 0; stream_index < (paired_end ? 2 : 1);
       ++stream_index) {
    const auto index = static_cast<std::size_t>(stream_index);
    const std::string &path =
        (stream_index == 0) ? io_config.output_path_1 : io_config.output_path_2;
    if (!unzip_flag && has_compressed_suffix(path)) {
      should_gzip.at(index) = true;
      should_bgzf.at(index) = spring::at(cp.gzip.streams, index).is_bgzf;
      compression_levels.at(index) = gzip_output_compression_level(
          spring::at(cp.gzip.streams, index), cp.encoding.compression_level);
    }
  }

  const std::array<bool, 2> write_enabled{true, true};
  StagedOutputs staged;
  const std::string staged_output_1 = staged.add(io_config.output_path_1);
  const std::string staged_output_2 =
      paired_end ? staged.add(io_config.output_path_2) : std::string();
  const auto sink = std::make_unique<FileDecompressionSink>(
      staged_output_1, staged_output_2, cp, num_thr, compression_levels,
      should_gzip, should_bgzf, write_enabled);

  execute_archive_decompression_plan(artifact, *sink, cp, decompression_plan,
                                     num_thr);

  const digest_channel_mask channels = digest_channels_for_archive(
      cp.encoding.preserve_order, cp.encoding.preserve_quality,
      cp.encoding.preserve_id, cp.quality.ill_bin_flag,
      cp.quality.bin_thr_flag);
  verify_decompression_digests(*sink, cp, channels);
  warn_if_text_format_differs(*sink);
  sink->close();
  staged.commit();

  const auto decompression_end = clock_type::now();
  if (Logger::is_info_enabled()) {
    std::cout << "Total time for decompression: "
              << std::chrono::duration_cast<std::chrono::seconds>(
                     decompression_end - decompression_start)
                     .count()
              << " s\n";
  } else {
    auto &progress = (progress_ptr != nullptr) ? *progress_ptr : dummy_progress;
    progress.finalize();
  }
}

void decompress_standard(const std::vector<std::string> &input_paths,
                         const std::vector<std::string> &output_paths,
                         const int num_thr, const bool unzip_flag) {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_memory(input_paths.at(0));
  artifact.scratch_dir.clear();
  decompress_archive_artifact(artifact, input_paths, output_paths, num_thr,
                              unzip_flag);
}

void decompress_standard_from_memory(
    const std::string &archive_contents, std::string_view archive_label,
    const std::vector<std::string> &output_paths, const int num_thr,
    const bool unzip_flag) {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_bytes(archive_contents);
  artifact.scratch_dir.clear();
  decompress_archive_artifact(artifact, {std::string(archive_label)},
                              output_paths, num_thr, unzip_flag);
}

void materialize_aliased_group_output_from_memory(
    const std::string &read_archive_contents, std::string_view alias_source,
    const std::string &alias_output_path, const int num_thr,
    const bool unzip_flag) {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_bytes(read_archive_contents);
  artifact.scratch_dir.clear();

  compression_params cp{};
  read_archive_compression_params(artifact, cp);
  const archive_decompression_plan decompression_plan =
      build_archive_decompression_plan(cp);
  ensure_archive_decompression_plan_supported(decompression_plan);

  const auto selected_stream =
      static_cast<std::size_t>((alias_source == "R2") ? 1 : 0);
  std::array<bool, 2> should_gzip{};
  std::array<bool, 2> should_bgzf{};
  std::array<bool, 2> write_enabled{};
  std::array<int, 2> compression_levels{
      cp.encoding.compression_level,
      cp.encoding.compression_level,
  };
  write_enabled.at(selected_stream) = true;
  if (!unzip_flag && path_has_gzip_suffix(alias_output_path)) {
    should_gzip.at(selected_stream) = true;
    should_bgzf.at(selected_stream) =
        spring::at(cp.gzip.streams, selected_stream).is_bgzf;
    compression_levels.at(selected_stream) = gzip_output_compression_level(
        spring::at(cp.gzip.streams, selected_stream),
        cp.encoding.compression_level);
  }

  const std::string output_path_1 =
      (selected_stream == 0) ? alias_output_path : std::string();
  const std::string output_path_2 =
      (selected_stream == 1) ? alias_output_path : std::string();
  StagedOutputs staged;
  const std::string staged_output = staged.add(alias_output_path);
  FileDecompressionSink sink(
      selected_stream == 0 ? staged_output : output_path_1,
      selected_stream == 1 ? staged_output : output_path_2, cp, num_thr,
      compression_levels, should_gzip, should_bgzf, write_enabled);
  require_archive_integrity(artifact.files, alias_output_path,
                            /*warn_if_absent=*/true);
  execute_archive_decompression_plan(artifact, sink, cp, decompression_plan,
                                     num_thr);

  const digest_channel_mask channels = digest_channels_for_archive(
      cp.encoding.preserve_order, cp.encoding.preserve_quality,
      cp.encoding.preserve_id, cp.quality.ill_bin_flag,
      cp.quality.bin_thr_flag);
  std::array<std::uint32_t, 2> seq_crc{};
  std::array<std::uint32_t, 2> qual_crc{};
  std::array<std::uint32_t, 2> id_crc{};
  if (channels.any()) {
    sink.get_digests({.sequence = seq_crc, .quality = qual_crc, .id = id_crc});
  }
  const digest_verification_result result = verify_reconstructed_digests(
      channels, cp.read_info.digests_present, cp.encoding.paired_end,
      digest_comparison{
          .stored =
              {
                  .sequence = cp.read_info.sequence_crc,
                  .quality = cp.read_info.quality_crc,
                  .id = cp.read_info.id_crc,
              },
          .actual =
              {
                  .sequence = seq_crc,
                  .quality = qual_crc,
                  .id = id_crc,
              },
      });
  switch (result.status) {
  case digest_check_status::verified:
  case digest_check_status::skipped_lossy:
    break;
  case digest_check_status::skipped_no_digests:
    Logger::log_warning(
        "Archive has verifiable channels but no stored digests; skipping "
        "reconstructed-digest verification.");
    break;
  case digest_check_status::mismatch:
    for (int stream_index = 0; stream_index < result.check.stream_count;
         ++stream_index) {
      const auto index = static_cast<std::size_t>(stream_index);
      if (spring::at(result.check.sequence_mismatch, index)) {
        Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                          " sequence digest mismatch.");
      }
      if (spring::at(result.check.quality_mismatch, index)) {
        Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                          " quality digest mismatch.");
      }
      if (spring::at(result.check.id_mismatch, index)) {
        Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                          " ID digest mismatch.");
      }
    }
    throw std::runtime_error(
        "ARCHIVE INTEGRITY CHECK FAILED: Reconstructed data does not match "
        "original digests. The archive may be corrupted.");
  }
  warn_if_text_format_differs(sink);
  sink.close();
  staged.commit();
}

auto require_grouped_member(
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::string &member_name) -> const std::string & {
  const auto member_it = archive_files.find(member_name);
  if (member_it == archive_files.end()) {
    throw std::runtime_error("Grouped archive is missing required member: " +
                             member_name);
  }
  return member_it->second;
}

auto resolve_grouped_output_paths(const bundle_manifest &manifest,
                                  const std::vector<std::string> &output_paths)
    -> std::vector<std::string> {
  if (output_paths.empty()) {
    return build_default_grouped_output_paths(manifest);
  }
  if (output_paths.size() == 1) {
    std::vector<std::string> resolved_outputs = {
        output_paths.at(0) + ".R1",
        output_paths.at(0) + ".R2",
    };
    if (manifest.has_r3) {
      resolved_outputs.push_back(output_paths.at(0) + ".R3");
    }
    if (manifest.has_index) {
      resolved_outputs.push_back(output_paths.at(0) + ".I1");
      if (manifest.has_i2) {
        resolved_outputs.push_back(output_paths.at(0) + ".I2");
      }
    }
    return resolved_outputs;
  }

  std::size_t expected = 2;
  if (manifest.has_r3) {
    ++expected;
  }
  if (manifest.has_index) {
    expected += manifest.has_i2 ? 2 : 1;
  }
  if (output_paths.size() != expected) {
    throw std::runtime_error(
        "Grouped decompression output count does not match bundle layout.");
  }
  return output_paths;
}

struct grouped_recovery_metadata {
  compression_params reads_params{};
  bool attempt_lane_recovery = false;
};

void inspect_grouped_recovery_metadata(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    grouped_recovery_metadata &metadata, const bool require_aligned_lanes) {
  if (!manifest.has_index && !manifest.has_r3) {
    return;
  }

  metadata.reads_params = peek_grouped_member_params(
      require_grouped_member(archive_files, manifest.read_archive_name));
  const auto version =
      build_archive_decompression_plan(metadata.reads_params).archive_version;
  const bool legacy_grouped_version =
      version.valid &&
      (version.major < 1 ||
       (version.major == 1 &&
        (version.minor < 4 || (version.minor == 4 && version.patch == 0))));
  const bool unordered_read3 =
      legacy_grouped_version && manifest.has_r3 &&
      manifest.read3_alias_source.empty() &&
      !peek_grouped_member_params(
           require_grouped_member(archive_files, manifest.read3_archive_name))
           .encoding.preserve_order;
  const bool unordered_index =
      legacy_grouped_version && manifest.has_index &&
      !peek_grouped_member_params(
           require_grouped_member(archive_files, manifest.index_archive_name))
           .encoding.preserve_order;
  bool needs_recovery = legacy_grouped_version &&
                        (!metadata.reads_params.encoding.preserve_order ||
                         unordered_read3 || unordered_index);
  if (require_aligned_lanes) {
    bool any_unordered = !metadata.reads_params.encoding.preserve_order;
    bool uncertain = !version.valid || legacy_grouped_version;
    const auto inspect_secondary = [&](const std::string &name) {
      const auto cp = peek_grouped_member_params(
          require_grouped_member(archive_files, name));
      const auto member_version =
          build_archive_decompression_plan(cp).archive_version;
      any_unordered |= !cp.encoding.preserve_order;
      uncertain |= !member_version.valid ||
                   cp.read_info.compressor_version !=
                       metadata.reads_params.read_info.compressor_version;
    };
    if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
      inspect_secondary(manifest.read3_archive_name);
    }
    if (manifest.has_index) {
      inspect_secondary(manifest.index_archive_name);
    }
    needs_recovery |= any_unordered && uncertain;
  }
  if (needs_recovery) {
    metadata.attempt_lane_recovery =
        manifest.has_index ||
        (manifest.has_r3 && manifest.read3_alias_source.empty());
    Logger::log_error(
        "WARNING: This grouped archive may contain independently reordered "
        "lanes; "
        "restored records may not align across read, read-3, and index "
        "groups.");
  }
}

void apply_generated_grouped_output_names(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    std::vector<std::string> &resolved_outputs, const bool unzip_flag) {
  std::size_t out_idx = 0;
  const std::string &read_member =
      require_grouped_member(archive_files, manifest.read_archive_name);
  resolved_outputs.at(out_idx) = apply_generated_decompress_output_name(
      resolved_outputs.at(out_idx),
      peek_member_stream_was_gzipped(read_member, 0), unzip_flag);
  ++out_idx;
  resolved_outputs.at(out_idx) = apply_generated_decompress_output_name(
      resolved_outputs.at(out_idx),
      peek_member_stream_was_gzipped(read_member, 1), unzip_flag);
  ++out_idx;

  if (manifest.has_r3) {
    bool r3_was_gzipped = false;
    if (!manifest.read3_alias_source.empty()) {
      const int alias_stream = (manifest.read3_alias_source == "R2") ? 1 : 0;
      r3_was_gzipped =
          peek_member_stream_was_gzipped(read_member, alias_stream);
    } else {
      r3_was_gzipped = peek_member_stream_was_gzipped(
          require_grouped_member(archive_files, manifest.read3_archive_name),
          0);
    }
    resolved_outputs.at(out_idx) = apply_generated_decompress_output_name(
        resolved_outputs.at(out_idx), r3_was_gzipped, unzip_flag);
    ++out_idx;
  }
  if (!manifest.has_index) {
    return;
  }

  const std::string &index_member =
      require_grouped_member(archive_files, manifest.index_archive_name);
  resolved_outputs.at(out_idx) = apply_generated_decompress_output_name(
      resolved_outputs.at(out_idx),
      peek_member_stream_was_gzipped(index_member, 0), unzip_flag);
  ++out_idx;
  if (manifest.has_i2) {
    resolved_outputs.at(out_idx) = apply_generated_decompress_output_name(
        resolved_outputs.at(out_idx),
        peek_member_stream_was_gzipped(index_member, 1), unzip_flag);
  }
}

void decompress_grouped_read3(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::vector<std::string> &staged_outputs, const int num_thr,
    const bool unzip_flag, std::size_t &next_output) {
  if (!manifest.has_r3) {
    return;
  }
  if (!manifest.read3_alias_source.empty()) {
    const std::string &read_member =
        require_grouped_member(archive_files, manifest.read_archive_name);
    verify_read3_alias_binding(manifest, read_member,
                               /*require_digests=*/false);
    materialize_aliased_group_output_from_memory(
        read_member, manifest.read3_alias_source,
        staged_outputs.at(next_output++), num_thr, unzip_flag);
    return;
  }
  decompress_standard_from_memory(
      require_grouped_member(archive_files, manifest.read3_archive_name),
      manifest.read3_archive_name, {staged_outputs.at(next_output++)}, num_thr,
      unzip_flag);
}

void decompress_grouped_index(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::vector<std::string> &staged_outputs, const int num_thr,
    const bool unzip_flag, std::size_t &next_output) {
  if (!manifest.has_index) {
    return;
  }
  std::vector<std::string> index_outputs = {
      staged_outputs.at(next_output++),
  };
  if (manifest.has_i2) {
    index_outputs.push_back(staged_outputs.at(next_output++));
  }
  decompress_standard_from_memory(
      require_grouped_member(archive_files, manifest.index_archive_name),
      manifest.index_archive_name, index_outputs, num_thr, unzip_flag);
}

void decompress_grouped_members(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::vector<std::string> &staged_outputs, const int num_thr,
    const bool unzip_flag) {
  const std::vector<std::string> read_outputs = {
      staged_outputs.at(0),
      staged_outputs.at(1),
  };
  decompress_standard_from_memory(
      require_grouped_member(archive_files, manifest.read_archive_name),
      manifest.read_archive_name, read_outputs, num_thr, unzip_flag);

  std::size_t next_output = 2;
  decompress_grouped_read3(manifest, archive_files, staged_outputs, num_thr,
                           unzip_flag, next_output);
  decompress_grouped_index(manifest, archive_files, staged_outputs, num_thr,
                           unzip_flag, next_output);
}

auto build_grouped_recovery_lanes(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::vector<std::string> &staged_outputs)
    -> std::vector<grouped_recovery_lane> {
  std::vector<grouped_recovery_lane> lanes;
  std::size_t lane_output = 2;
  if (manifest.has_r3) {
    if (manifest.read3_alias_source.empty()) {
      grouped_recovery_lane lane{};
      lane.paths.at(0) = staged_outputs.at(lane_output);
      lane.params = peek_grouped_member_params(
          require_grouped_member(archive_files, manifest.read3_archive_name));
      lanes.push_back(std::move(lane));
    }
    ++lane_output;
  }
  if (manifest.has_index) {
    grouped_recovery_lane lane{};
    lane.paths.at(0) = staged_outputs.at(lane_output++);
    lane.paired = manifest.has_i2;
    if (manifest.has_i2) {
      lane.paths.at(1) = staged_outputs.at(lane_output);
    }
    lane.params = peek_grouped_member_params(
        require_grouped_member(archive_files, manifest.index_archive_name));
    lanes.push_back(std::move(lane));
  }
  return lanes;
}

void recover_grouped_lane_order_if_needed(
    const bundle_manifest &manifest,
    const std::unordered_map<std::string, std::string> &archive_files,
    const std::vector<std::string> &staged_outputs,
    grouped_recovery_metadata &metadata, const bool unzip_flag,
    const bool require_aligned_lanes) {
  if (!metadata.attempt_lane_recovery) {
    return;
  }
  grouped_recovery_lane reads{};
  reads.paths = {staged_outputs.at(0), staged_outputs.at(1)};
  reads.params = std::move(metadata.reads_params);
  reads.paired = true;
  const std::vector<grouped_recovery_lane> lanes =
      build_grouped_recovery_lanes(manifest, archive_files, staged_outputs);
  const auto recovery_dir =
      std::filesystem::path(staged_outputs.at(0)).parent_path() / "alignment";
  const std::string failure =
      recover_grouped_lane_order(reads, lanes, recovery_dir, unzip_flag);
  if (!failure.empty()) {
    if (require_aligned_lanes) {
      throw std::runtime_error("Grouped lanes could not be realigned: " +
                               failure);
    }
    Logger::log_error("WARNING: Grouped lanes could not be realigned: " +
                      failure + ". Restoring them in their archived order.");
  } else {
    Logger::log_error("Grouped lane alignment restored using read IDs.");
  }
}

void decompress_grouped_bundle(const std::string &archive_path,
                               const std::vector<std::string> &output_paths,
                               const int num_thr, const bool unzip_flag,
                               const std::string &manifest_text,
                               const bool require_aligned_lanes) {
  const bundle_manifest manifest =
      read_bundle_manifest_from_string(manifest_text);
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return "Detected grouped bundle archive (reads + optional read3 + "
           "optional index reads).";
  });
  const bool generated_grouped_names =
      output_paths.empty() || output_paths.size() == 1;
  std::vector<std::string> resolved_outputs =
      resolve_grouped_output_paths(manifest, output_paths);

  const auto archive_files = read_all_files_from_tar_memory(archive_path);
  require_archive_integrity(archive_files, archive_path,
                            /*warn_if_absent=*/true);
  grouped_recovery_metadata recovery_metadata{};
  inspect_grouped_recovery_metadata(manifest, archive_files, recovery_metadata,
                                    require_aligned_lanes);

  // Match standard-archive behavior: generated names restore .gz from each
  // member's gzip metadata, and --unzip strips .gz from those names.
  if (generated_grouped_names) {
    apply_generated_grouped_output_names(manifest, archive_files,
                                         resolved_outputs, unzip_flag);
  }

  validate_output_targets(archive_path, resolved_outputs);
  StagedOutputs grouped_staged;
  std::vector<std::string> staged_outputs;
  staged_outputs.reserve(resolved_outputs.size());
  std::ranges::transform(
      resolved_outputs, std::back_inserter(staged_outputs),
      [&](const auto &output) { return grouped_staged.add(output); });

  decompress_grouped_members(manifest, archive_files, staged_outputs, num_thr,
                             unzip_flag);
  recover_grouped_lane_order_if_needed(manifest, archive_files, staged_outputs,
                                       recovery_metadata, unzip_flag,
                                       require_aligned_lanes);

  grouped_staged.commit();
  ProgressBar::SetGlobalInstance(nullptr);
}

} // namespace

void decompress(const std::vector<std::string> &input_paths,
                const std::vector<std::string> &output_paths, const int num_thr,
                const log_level verbosity_level, const bool unzip_flag,
                const bool require_aligned_lanes) {
  Logger::set_level(verbosity_level);
  throw_if_interrupted();
  if (num_thr <= 0) {
    throw std::runtime_error(
        "Number of decompression threads must be positive.");
  }
  // Cap 2-arg parallel_for sites to CLI -t.
  const ScopedParallelThreadBudget parallel_budget(num_thr);

  ProgressBar progress(verbosity_level == log_level::quiet);
  ProgressBar::SetGlobalInstance(&progress);

  spring::Logger::log_info_lazy(
      [&]() -> decltype(auto) { return "Starting decompression..."; });
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Decompression request: threads=" + std::to_string(num_thr) +
            ", unzip=" + std::string(unzip_flag ? "true" : "false"));
  });

  if (input_paths.size() != 1) {
    throw std::runtime_error("Number of input files not equal to 1");
  }

  const auto manifest_contents =
      read_files_from_tar_memory(input_paths.at(0), {kBundleManifestName});
  if (manifest_contents.contains(kBundleManifestName)) {
    decompress_grouped_bundle(
        input_paths.at(0), output_paths, num_thr, unzip_flag,
        manifest_contents.at(kBundleManifestName), require_aligned_lanes);
    return;
  }

  decompress_standard(input_paths, output_paths, num_thr, unzip_flag);
}

} // namespace spring
