// Per-member SHA-256 integrity manifests for SPRING2 tar archives.
//
// New archives store integrity.meta listing SHA-256 of every member payload
// plus a root hash over the sorted digest list. Legacy archives without the
// file skip container-hash verification.

#ifndef SPRING_ARCHIVE_INTEGRITY_H_
#define SPRING_ARCHIVE_INTEGRITY_H_

#include "fs_utils.h"
#include "sha256.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {

inline constexpr const char *kIntegrityManifestName = "integrity.meta";
inline constexpr const char *kIntegrityManifestVersion = "SPRING2_INTEGRITY_V1";

struct archive_member_digest {
  std::string path;
  sha256_digest digest{};
};

struct archive_integrity_manifest {
  std::string version = kIntegrityManifestVersion;
  sha256_digest root{};
  std::vector<archive_member_digest> members; // sorted by path
};

enum class archive_integrity_status : std::uint8_t {
  verified,       // Manifest present and all digests match
  skipped_absent, // No integrity.meta (legacy archive)
  mismatch,       // Manifest present but digests/root failed
};

struct archive_integrity_result {
  archive_integrity_status status = archive_integrity_status::skipped_absent;
  std::string detail;
};

auto compute_integrity_root(
    const std::vector<archive_member_digest> &sorted_members) -> sha256_digest;

auto serialize_integrity_manifest(const archive_integrity_manifest &manifest)
    -> std::string;

auto parse_integrity_manifest(const std::string &content)
    -> archive_integrity_manifest;

auto build_integrity_manifest_from_memory(
    const std::unordered_map<std::string, std::string> &members)
    -> archive_integrity_manifest;

// Hash each source payload, append integrity.meta as an in-memory tar source.
// Existing integrity.meta entries in sources are ignored/replaced.
void append_integrity_manifest_to_sources(
    std::vector<tar_archive_source> &sources);

// Verify members in an already-extracted tar map against integrity.meta.
auto verify_archive_integrity(
    const std::unordered_map<std::string, std::string> &files,
    int num_threads = 1) -> archive_integrity_result;

// Throws on mismatch. Warns and returns on skipped_absent when warn_if_absent.
void require_archive_integrity(
    const std::unordered_map<std::string, std::string> &files,
    const std::string &archive_label, bool warn_if_absent = true);

// Verify streamed member digests against an optional integrity manifest.
void require_archive_integrity_digests(
    const std::unordered_map<std::string, sha256_digest> &digests,
    const std::string *manifest_content, const std::string &archive_label);

// Same checks and messages as require_archive_integrity, but returns the
// verification result so callers can report which state applied.
auto require_archive_integrity_result(
    const std::unordered_map<std::string, std::string> &files,
    const std::string &archive_label, bool warn_if_absent = true,
    int num_threads = 1) -> archive_integrity_result;

} // namespace spring

#endif // SPRING_ARCHIVE_INTEGRITY_H_
