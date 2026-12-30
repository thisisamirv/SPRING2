// DNA/archive I/O / pipeline TUs Builds and verifies per-member SHA-256
// integrity manifests.

#include "archive_integrity.h"

#include "fs_utils.h"
#include "progress.h"
#include "sha256.h"
#include "thread_pool.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {
namespace {

auto trim_ws(const std::string &input) -> std::string {
  size_t begin = 0;
  while (begin < input.size() &&
         (input.at(begin) == ' ' || input.at(begin) == '\t' ||
          input.at(begin) == '\r' || input.at(begin) == '\n')) {
    ++begin;
  }
  size_t end = input.size();
  while (end > begin &&
         (input.at(end - 1) == ' ' || input.at(end - 1) == '\t' ||
          input.at(end - 1) == '\r' || input.at(end - 1) == '\n')) {
    --end;
  }
  return input.substr(begin, end - begin);
}

auto hash_tar_source(const tar_archive_source &source) -> sha256_digest {
  if (source.from_memory) {
    return sha256_bytes(source.contents);
  }
  if (source.disk_path.empty()) {
    throw std::runtime_error(
        "Cannot hash archive member without memory contents or disk path: " +
        source.archive_path);
  }
  return sha256_file(source.disk_path);
}

} // namespace

constexpr std::size_t kCanonicalBytesPerMember = 96;

auto compute_integrity_root(
    const std::vector<archive_member_digest> &sorted_members) -> sha256_digest {
  std::string canonical;
  canonical.reserve(sorted_members.size() * kCanonicalBytesPerMember);
  for (const archive_member_digest &member : sorted_members) {
    canonical.append(member.path);
    canonical.push_back('\n');
    canonical.append(sha256_to_hex(member.digest));
    canonical.push_back('\n');
  }
  return sha256_bytes(canonical);
}

auto serialize_integrity_manifest(const archive_integrity_manifest &manifest)
    -> std::string {
  std::ostringstream output;
  output << "version=" << manifest.version << "\n";
  output << "root=" << sha256_to_hex(manifest.root) << "\n";
  for (const archive_member_digest &member : manifest.members) {
    output << "member=" << member.path << "\t" << sha256_to_hex(member.digest)
           << "\n";
  }
  return output.str();
}

auto parse_integrity_manifest(const std::string &content)
    -> archive_integrity_manifest {
  archive_integrity_manifest manifest;
  bool saw_root = false;
  std::istringstream input(content);
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty()) {
      continue;
    }
    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const std::string key = trim_ws(line.substr(0, eq));
    const std::string value = trim_ws(line.substr(eq + 1));
    if (key == "version") {
      manifest.version = value;
    } else if (key == "root") {
      if (!sha256_from_hex(value, manifest.root)) {
        throw std::runtime_error(
            "Invalid integrity.meta root digest (expected 64 hex chars).");
      }
      saw_root = true;
    } else if (key == "member") {
      const size_t tab = value.find('\t');
      if (tab == std::string::npos) {
        throw std::runtime_error(
            "Invalid integrity.meta member line (expected path<TAB>hex).");
      }
      archive_member_digest entry;
      entry.path = trim_ws(value.substr(0, tab));
      const std::string hex = trim_ws(value.substr(tab + 1));
      if (entry.path.empty() || entry.path == kIntegrityManifestName ||
          !sha256_from_hex(hex, entry.digest)) {
        throw std::runtime_error(
            "Invalid integrity.meta member digest for path: " + entry.path);
      }
      manifest.members.push_back(std::move(entry));
    }
  }

  if (manifest.version != kIntegrityManifestVersion) {
    throw std::runtime_error("Unsupported integrity.meta version: " +
                             manifest.version);
  }
  if (!saw_root) {
    throw std::runtime_error("integrity.meta is missing root= digest.");
  }
  if (manifest.members.empty()) {
    throw std::runtime_error("integrity.meta contains no member digests.");
  }

  std::ranges::sort(manifest.members, {}, &archive_member_digest::path);
  for (size_t i = 1; i < manifest.members.size(); ++i) {
    if (manifest.members.at(i).path == manifest.members.at(i - 1).path) {
      throw std::runtime_error("integrity.meta lists duplicate member path: " +
                               manifest.members.at(i).path);
    }
  }

  const sha256_digest expected_root = compute_integrity_root(manifest.members);
  if (expected_root != manifest.root) {
    throw std::runtime_error(
        "integrity.meta root digest does not match sorted member digest list.");
  }
  return manifest;
}

auto build_integrity_manifest_from_memory(
    const std::unordered_map<std::string, std::string> &members)
    -> archive_integrity_manifest {
  archive_integrity_manifest manifest;
  manifest.members.reserve(members.size());
  for (const auto &[path, contents] : members) {
    if (path == kIntegrityManifestName) {
      continue;
    }
    manifest.members.push_back(
        {.path = path, .digest = sha256_bytes(contents)});
  }
  std::ranges::sort(manifest.members, {}, &archive_member_digest::path);
  if (manifest.members.empty()) {
    throw std::runtime_error(
        "Cannot build integrity.meta: archive has no members.");
  }
  manifest.root = compute_integrity_root(manifest.members);
  return manifest;
}

void append_integrity_manifest_to_sources(
    std::vector<tar_archive_source> &sources) {
  const auto stale = std::ranges::remove_if(
      sources, [](const tar_archive_source &source) -> bool {
        return source.archive_path == kIntegrityManifestName;
      });
  sources.erase(stale.begin(), stale.end());

  archive_integrity_manifest manifest;
  manifest.members.reserve(sources.size());
  for (const tar_archive_source &source : sources) {
    manifest.members.push_back(
        {.path = source.archive_path, .digest = hash_tar_source(source)});
  }
  std::ranges::sort(manifest.members, {}, &archive_member_digest::path);
  if (manifest.members.empty()) {
    throw std::runtime_error(
        "Cannot append integrity.meta: no archive sources.");
  }
  for (size_t i = 1; i < manifest.members.size(); ++i) {
    if (manifest.members.at(i).path == manifest.members.at(i - 1).path) {
      throw std::runtime_error(
          "Duplicate archive member path when building integrity.meta: " +
          manifest.members.at(i).path);
    }
  }
  manifest.root = compute_integrity_root(manifest.members);

  sources.push_back({
      .archive_path = kIntegrityManifestName,
      .disk_path = std::string(),
      .contents = serialize_integrity_manifest(manifest),
      .from_memory = true,
  });
}

auto verify_archive_integrity(
    const std::unordered_map<std::string, std::string> &files,
    const int num_threads) -> archive_integrity_result {
  archive_integrity_result result;
  const auto manifest_it = files.find(kIntegrityManifestName);
  if (manifest_it == files.end()) {
    result.status = archive_integrity_status::skipped_absent;
    result.detail = "integrity.meta absent";
    return result;
  }

  try {
    const archive_integrity_manifest manifest =
        parse_integrity_manifest(manifest_it->second);

    constexpr std::size_t kParallelHashThreshold = 1U << 20U;
    std::vector<const std::string *> payloads(manifest.members.size(), nullptr);
    std::vector<std::size_t> jobs;
    std::size_t total_bytes = 0;
    for (std::size_t index = 0; index < manifest.members.size(); ++index) {
      const auto file_it = files.find(manifest.members.at(index).path);
      if (file_it != files.end()) {
        payloads.at(index) = &file_it->second;
        jobs.push_back(index);
        total_bytes += std::min(file_it->second.size(),
                                kParallelHashThreshold - total_bytes);
      }
    }

    const bool parallel = num_threads > 1 && jobs.size() > 1 &&
                          total_bytes >= kParallelHashThreshold;
    std::vector<sha256_digest> computed;
    if (parallel) {
      computed.resize(manifest.members.size());
      // Distribute the largest members across workers rather than one shard.
      std::ranges::sort(jobs, [&](std::size_t left, std::size_t right) {
        return payloads.at(left)->size() > payloads.at(right)->size();
      });
      const auto workers = static_cast<int>(std::min<std::size_t>(
          static_cast<std::size_t>(num_threads), jobs.size()));
      parallel_for(0, workers, workers, [&](std::int64_t worker) {
        for (auto pos = static_cast<std::size_t>(worker); pos < jobs.size();
             pos += static_cast<std::size_t>(workers)) {
          const std::size_t index = jobs.at(pos);
          computed.at(index) = sha256_bytes(*payloads.at(index));
        }
      });
    }

    for (std::size_t index = 0; index < manifest.members.size(); ++index) {
      const archive_member_digest &expected = manifest.members.at(index);
      const std::string *payload = payloads.at(index);
      if (payload == nullptr) {
        result.status = archive_integrity_status::mismatch;
        result.detail =
            "missing member listed in integrity.meta: " + expected.path;
        return result;
      }
      const sha256_digest actual =
          parallel ? computed.at(index) : sha256_bytes(*payload);
      if (actual != expected.digest) {
        result.status = archive_integrity_status::mismatch;
        result.detail = "SHA-256 mismatch for member: " + expected.path +
                        " (expected " + sha256_to_hex(expected.digest) +
                        ", actual " + sha256_to_hex(actual) + ")";
        return result;
      }
    }

    // Reject undeclared payload members (tamper / incomplete manifest).
    for (const auto &[path, contents] : files) {
      (void)contents;
      if (path == kIntegrityManifestName) {
        continue;
      }
      const auto found = std::ranges::lower_bound(manifest.members, path, {},
                                                  &archive_member_digest::path);
      if (found == manifest.members.end() || found->path != path) {
        result.status = archive_integrity_status::mismatch;
        result.detail =
            "archive contains member not listed in integrity.meta: " + path;
        return result;
      }
    }

    result.status = archive_integrity_status::verified;
    result.detail = "root=" + sha256_to_hex(manifest.root) +
                    ", members=" + std::to_string(manifest.members.size());
    return result;
  } catch (const std::exception &ex) {
    result.status = archive_integrity_status::mismatch;
    result.detail = ex.what();
    return result;
  }
}

namespace {

auto enforce_integrity_result(const archive_integrity_result &result,
                              const std::string &archive_label,
                              bool warn_if_absent) -> archive_integrity_result {
  switch (result.status) {
  case archive_integrity_status::verified:
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("Container integrity verified for " + archive_label + " (" +
              result.detail + ")");
    });
    return result;
  case archive_integrity_status::skipped_absent:
    if (warn_if_absent) {
      Logger::log_warning("Archive has no integrity.meta; container SHA-256 "
                          "was not verified (" +
                          archive_label + ").");
    }
    return result;
  case archive_integrity_status::mismatch:
    Logger::log_error("Container integrity check failed for " + archive_label +
                      ": " + result.detail);
    throw std::runtime_error("ARCHIVE CONTAINER INTEGRITY CHECK FAILED: " +
                             result.detail + " (" + archive_label + ")");
  }
  return result;
}

} // namespace

auto require_archive_integrity_result(
    const std::unordered_map<std::string, std::string> &files,
    const std::string &archive_label, bool warn_if_absent,
    const int num_threads) -> archive_integrity_result {
  return enforce_integrity_result(verify_archive_integrity(files, num_threads),
                                  archive_label, warn_if_absent);
}

void require_archive_integrity(
    const std::unordered_map<std::string, std::string> &files,
    const std::string &archive_label, bool warn_if_absent) {
  static_cast<void>(
      require_archive_integrity_result(files, archive_label, warn_if_absent));
}

void require_archive_integrity_digests(
    const std::unordered_map<std::string, sha256_digest> &digests,
    const std::string *manifest_content, const std::string &archive_label) {
  if (manifest_content == nullptr) {
    static_cast<void>(enforce_integrity_result(
        {
            .status = archive_integrity_status::skipped_absent,
            .detail = "integrity.meta absent",
        },
        archive_label, true));
    return;
  }
  const auto result = [&]() -> archive_integrity_result {
    try {
      const auto manifest = parse_integrity_manifest(*manifest_content);
      for (const auto &expected : manifest.members) {
        const auto actual = digests.find(expected.path);
        if (actual == digests.end()) {
          return {
              .status = archive_integrity_status::mismatch,
              .detail =
                  "missing member listed in integrity.meta: " + expected.path,
          };
        }
        if (actual->second != expected.digest) {
          return {
              .status = archive_integrity_status::mismatch,
              .detail = "SHA-256 mismatch for member: " + expected.path +
                        " (expected " + sha256_to_hex(expected.digest) +
                        ", actual " + sha256_to_hex(actual->second) + ")",
          };
        }
      }
      if (digests.size() != manifest.members.size()) {
        return {
            .status = archive_integrity_status::mismatch,
            .detail = "archive contains member not listed in integrity.meta",
        };
      }
      return {
          .status = archive_integrity_status::verified,
          .detail = "root=" + sha256_to_hex(manifest.root) +
                    ", members=" + std::to_string(manifest.members.size()),
      };
    } catch (const std::exception &ex) {
      return {
          .status = archive_integrity_status::mismatch,
          .detail = ex.what(),
      };
    }
  }();
  static_cast<void>(enforce_integrity_result(result, archive_label, true));
}

} // namespace spring
