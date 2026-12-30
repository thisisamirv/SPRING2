#include "environment.h"
#include "json_writer.h"
#include "sha256.h"
#include "stream_modes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <regex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// windows.h defines types required by bcrypt.h.
#include <windows.h> // IWYU pragma: keep

#include <bcrypt.h>
#include <minwindef.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace {
namespace fs = std::filesystem;
using spring::json_writer;

struct Component {
  const char *name;
  const char *slug;
  const char *license;
  const char *upstream;
  const char *files;
  const char *description;
  const char *version;
};

constexpr std::array<Component, 6> kComponents{
    {
        {
            .name = "libbsc",
            .slug = "libbsc",
            .license = "Apache-2.0",
            .upstream = "https://github.com/IlyaGrebnov/libbsc",
            .files = "vendor/libbsc.cpp, vendor/libbsc.h",
            .description =
                "Block-sorting compression library (BWT/entropy coding)",
            .version = "",
        },
        {
            .name = "libsais",
            .slug = "libsais",
            .license = "Apache-2.0",
            .upstream = "https://github.com/IlyaGrebnov/libsais",
            .files = "vendor/libsais.c, vendor/libsais.h",
            .description = "Suffix array construction",
            .version = "",
        },
        {
            .name = "libdeflate",
            .slug = "libdeflate",
            .license = "MIT",
            .upstream = "https://github.com/ebiggers/libdeflate",
            .files = "vendor/libdeflate.c, vendor/libdeflate.h",
            .description = "DEFLATE/gzip/CRC-32 implementation",
            .version = "1.25",
        },
        {
            .name = "Cloudflare zlib",
            .slug = "cloudflare-zlib",
            .license = "Zlib",
            .upstream = "https://github.com/cloudflare/zlib",
            .files = "vendor/zlib.c, vendor/zlib.h",
            .description =
                "zlib with Cloudflare performance patches (gzip I/O)",
            .version = "1.2.8",
        },
        {
            .name = "xxHash",
            .slug = "xxhash",
            .license = "BSD-2-Clause",
            .upstream = "https://github.com/Cyan4973/xxHash",
            .files = "vendor/xxhash.h",
            .description = "Non-cryptographic hash functions",
            .version = "",
        },
        {
            .name = "PTHash",
            .slug = "pthash",
            .license = "MIT",
            .upstream = "https://github.com/jermp/pthash",
            .files = "vendor/pthash.hpp",
            .description = "Minimal perfect hash function library",
            .version = "",
        },
    },
};
constexpr std::string_view kReference =
    "data/assay-reference/ref_hg38_gencode49.fa";
constexpr std::string_view kLicense =
    "SPRING2 non-commercial research use (see LICENSE and "
    "REDISTRIBUTION_PERMISSION.md)";

struct Options {
  fs::path output;
  fs::path artifacts;
  std::string version;
  std::string tag;
  std::string commit;
  std::string repository = "thisisamirv/SPRING2";
  std::string timestamp;
  bool help = false;
};

auto parse_args(std::span<char *> arguments) -> Options {
  Options options;
  auto current = arguments.begin();
  if (current != arguments.end()) {
    ++current;
  }
  while (current != arguments.end()) {
    const std::string arg(*current++);
    if (arg == "--help" || arg == "-h") {
      std::cout << "Usage: spring-generate-sbom --output PATH [--version V] "
                   "[--tag TAG] [--commit SHA] [--repository OWNER/REPO] "
                   "[--artifacts DIR] [--timestamp UTC]\n";
      options.help = true;
      return options;
    }
    const auto equal = arg.find('=');
    const std::string name = arg.substr(0, equal);
    if (name != "--output" && name != "--version" && name != "--tag" &&
        name != "--commit" && name != "--repository" && name != "--artifacts" &&
        name != "--timestamp") {
      throw std::runtime_error("Invalid argument: " + arg);
    }
    std::string value;
    if (equal != std::string::npos) {
      value = arg.substr(equal + 1);
    } else if (current != arguments.end()) {
      value = *current++;
    } else {
      throw std::runtime_error("Missing value for " + name);
    }
    if (name == "--output") {
      options.output = value;
    } else if (name == "--version") {
      options.version = value;
    } else if (name == "--tag") {
      options.tag = value;
    } else if (name == "--commit") {
      options.commit = value;
    } else if (name == "--repository") {
      options.repository = value;
    } else if (name == "--artifacts") {
      options.artifacts = value;
    } else {
      options.timestamp = value;
    }
  }
  if (options.output.empty()) {
    throw std::runtime_error("--output is required.");
  }
  return options;
}

constexpr std::size_t kSha1Bytes = 20;
auto sha1(const std::vector<unsigned char> &input)
    -> std::array<unsigned char, kSha1Bytes> {
  std::array<unsigned char, kSha1Bytes> digest{};
#ifdef _WIN32
  if (input.size() > std::numeric_limits<ULONG>::max()) {
    throw std::runtime_error("UUID name is too long.");
  }
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr,
                                  0) < 0) {
    throw std::runtime_error("Cannot initialize UUID digest.");
  }
  const auto close_algorithm = [](void *handle) {
    BCryptCloseAlgorithmProvider(handle, 0);
  };
  std::unique_ptr<void, decltype(close_algorithm)> algorithm_guard(
      algorithm, close_algorithm);
  ULONG object_size = 0;
  ULONG returned = 0;
  // BCrypt's property API writes the native integer through a byte pointer.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  auto *object_size_bytes = reinterpret_cast<PUCHAR>(&object_size);
  const auto property_status =
      BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, object_size_bytes,
                        static_cast<ULONG>(sizeof(object_size)), &returned, 0);
  if (property_status < 0 || returned != sizeof(object_size)) {
    throw std::runtime_error("Cannot initialize UUID digest.");
  }
  std::vector<unsigned char> hash_object(object_size);
  BCRYPT_HASH_HANDLE hash_handle = nullptr;
  const auto create_status = BCryptCreateHash(
      algorithm, &hash_handle, hash_object.data(), object_size, nullptr, 0, 0);
  if (create_status < 0) {
    throw std::runtime_error("Cannot initialize UUID digest.");
  }
  const auto destroy_hash = [](void *handle) { BCryptDestroyHash(handle); };
  std::unique_ptr<void, decltype(destroy_hash)> hash_guard(hash_handle,
                                                           destroy_hash);
  auto copy = input;
  const auto update_status = BCryptHashData(hash_handle, copy.data(),
                                            static_cast<ULONG>(copy.size()), 0);
  const auto finish_status =
      update_status >= 0
          ? BCryptFinishHash(hash_handle, digest.data(),
                             static_cast<ULONG>(digest.size()), 0)
          : update_status;
  const auto destroy_status = BCryptDestroyHash(hash_guard.release());
  const auto close_status =
      BCryptCloseAlgorithmProvider(algorithm_guard.release(), 0);
  if (update_status < 0 || finish_status < 0 || destroy_status < 0 ||
      close_status < 0) {
    throw std::runtime_error("Cannot compute UUID digest.");
  }
#elif defined(__APPLE__)
  if (input.size() > std::numeric_limits<CC_LONG>::max()) {
    throw std::runtime_error("UUID name is too long.");
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  const auto *result =
      CC_SHA1(input.data(), static_cast<CC_LONG>(input.size()), digest.data());
#pragma clang diagnostic pop
  if (result == nullptr) {
    throw std::runtime_error("Cannot compute UUID digest.");
  }
#else
  unsigned int length = 0;
  if (EVP_Digest(input.data(), input.size(), digest.data(), &length, EVP_sha1(),
                 nullptr) != 1 ||
      length != digest.size()) {
    throw std::runtime_error("Cannot compute UUID digest.");
  }
#endif
  return digest;
}

auto serial_number(const std::string &name) -> std::string {
  constexpr std::array<unsigned char, 16> kUrlNamespace{
      0x6b, 0xa7, 0xb8, 0x11, 0x9d, 0xad, 0x11, 0xd1,
      0x80, 0xb4, 0x00, 0xc0, 0x4f, 0xd4, 0x30, 0xc8,
  };
  constexpr std::size_t kVersionByte = 6;
  constexpr std::size_t kVariantByte = 8;
  constexpr unsigned int kVersionMask = 0x0fU;
  constexpr unsigned int kVersionFive = 0x50U;
  constexpr unsigned int kVariantMask = 0x3fU;
  constexpr unsigned int kVariantRfc4122 = 0x80U;
  constexpr std::size_t kFirstHyphen = 4;
  constexpr std::size_t kLastHyphen = 10;
  std::vector<unsigned char> bytes(kUrlNamespace.begin(), kUrlNamespace.end());
  bytes.insert(bytes.end(), name.begin(), name.end());
  auto digest = sha1(bytes);
  digest.at(kVersionByte) = static_cast<unsigned char>(
      (static_cast<unsigned int>(digest.at(kVersionByte)) & kVersionMask) |
      kVersionFive);
  digest.at(kVariantByte) = static_cast<unsigned char>(
      (static_cast<unsigned int>(digest.at(kVariantByte)) & kVariantMask) |
      kVariantRfc4122);
  std::ostringstream result;
  result << "urn:uuid:" << std::hex << std::setfill('0');
  for (std::size_t index = 0; index < kUrlNamespace.size(); ++index) {
    if (index == kFirstHyphen || index == kVersionByte ||
        index == kVariantByte || index == kLastHyphen) {
      result << '-';
    }
    result << std::setw(2) << static_cast<unsigned>(digest.at(index));
  }
  return result.str();
}

auto timestamp_now() -> std::string {
  std::time_t value = std::time(nullptr);
  if (const auto epoch = spring::read_environment_variable("SOURCE_DATE_EPOCH");
      epoch && !epoch->empty()) {
    std::size_t consumed = 0;
    const auto parsed = std::stoll(*epoch, &consumed);
    if (consumed != epoch->size() ||
        static_cast<decltype(parsed)>(static_cast<std::time_t>(parsed)) !=
            parsed) {
      throw std::runtime_error("Invalid SOURCE_DATE_EPOCH.");
    }
    value = static_cast<std::time_t>(parsed);
  }
  std::tm utc{};
#ifdef _WIN32
  if (gmtime_s(&utc, &value) != 0) {
#else
  if (gmtime_r(&value, &utc) == nullptr) {
#endif
    throw std::runtime_error("Cannot obtain UTC timestamp.");
  }
  constexpr std::size_t kTimestampBufferSize = 32;
  std::array<char, kTimestampBufferSize> output{};
  if (std::strftime(output.data(), output.size(), "%Y-%m-%dT%H:%M:%SZ", &utc) ==
      0) {
    throw std::runtime_error("Cannot format UTC timestamp.");
  }
  return output.data();
}

auto component_ref(const Component &component) -> std::string {
  std::string ref = std::string("pkg:generic/") + component.slug;
  if (*component.version != '\0') {
    ref += std::string("@") + component.version;
  }
  return ref;
}

void property(json_writer &writer, std::string_view name,
              std::string_view value) {
  writer.begin_object();
  writer.field("name", name);
  writer.field("value", value);
  writer.end_object();
}

void hash(json_writer &writer, std::string_view value) {
  writer.key("hashes");
  writer.begin_array();
  writer.begin_object();
  writer.field("alg", "SHA-256");
  writer.field("content", value);
  writer.end_object();
  writer.end_array();
}

void reference(json_writer &writer, std::string_view type, std::string_view url,
               std::string_view comment = {}, std::string_view digest = {}) {
  writer.begin_object();
  writer.field("type", type);
  writer.field("url", url);
  if (!comment.empty()) {
    writer.field("comment", comment);
  }
  if (!digest.empty()) {
    hash(writer, digest);
  }
  writer.end_object();
}

void license(json_writer &writer, std::string_view key,
             std::string_view value) {
  writer.key("licenses");
  writer.begin_array();
  writer.begin_object();
  writer.key("license");
  writer.begin_object();
  writer.field(key, value);
  writer.end_object();
  writer.end_object();
  writer.end_array();
}

void vendored_component(json_writer &writer, const Component &component) {
  const auto ref = component_ref(component);
  writer.begin_object();
  writer.field("type", "library");
  writer.field("bom-ref", ref);
  writer.field("name", component.name);
  writer.field("description", component.description);
  writer.field("scope", "required");
  license(writer, "id", component.license);
  writer.field("purl", ref);
  writer.key("externalReferences");
  writer.begin_array();
  reference(writer, "vcs", component.upstream);
  writer.end_array();
  writer.key("properties");
  writer.begin_array();
  property(writer, "spring2:vendored", "true");
  property(writer, "spring2:modified", "pruned/amalgamated");
  property(writer, "spring2:files", component.files);
  writer.end_array();
  if (*component.version != '\0') {
    writer.field("version", component.version);
  }
  writer.end_object();
}

void reference_component(json_writer &writer, const fs::path &root) {
  writer.begin_object();
  writer.field("type", "file");
  writer.field("bom-ref", std::string("file:") + std::string(kReference));
  writer.field("name", "SPRING2 assay reference (hg38 / GENCODE v49)");
  writer.field("version", "GRCh38.p14-GENCODE-v49");
  writer.field("description",
               "Curated genomic reference data embedded for assay detection; "
               "see docs/dev/ASSAY_REFERENCE.md");
  writer.field("scope", "required");
  hash(writer, spring::sha256_to_hex(
                   spring::sha256_file((root / kReference).string())));
  writer.key("externalReferences");
  writer.begin_array();
  reference(writer, "distribution",
            "https://www.gencodegenes.org/human/release_49.html");
  reference(writer, "distribution",
            "https://ftp.ebi.ac.uk/pub/databases/gencode/Gencode_human/"
            "release_49/gencode.v49.annotation.gtf.gz",
            "Pinned annotation used to reproduce the assay reference.",
            "d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4");
  reference(
      writer, "distribution",
      "https://hgdownload.soe.ucsc.edu/goldenPath/hg38/bigZips/hg38.fa.gz",
      "Pinned genome used to reproduce the assay reference.",
      "c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4");
  reference(writer, "documentation",
            "https://ftp.ncbi.nlm.nih.gov/genomes/all/GCA/000/001/405/"
            "GCA_000001405.29_GRCh38.p14/"
            "GCA_000001405.29_GRCh38.p14_assembly_report.txt");
  reference(writer, "website",
            "https://www.gencodegenes.org/pages/data_access.html");
  reference(writer, "website", "https://www.ebi.ac.uk/about/terms-of-use/");
  reference(writer, "website",
            "https://www.ensembl.org/info/about/legal/disclaimer.html");
  reference(writer, "website",
            "https://www.ncbi.nlm.nih.gov/home/about/policies/");
  reference(writer, "website", "https://genome.ucsc.edu/license/");
  writer.end_array();
  writer.key("properties");
  writer.begin_array();
  property(writer, "spring2:files", kReference);
  property(writer, "spring2:license-status",
           "No named SPDX license identified; upstream describes project data "
           "as open/unrestricted, but third-party restrictions may apply; no "
           "license asserted");
  property(writer, "spring2:provenance",
           "The reference can be reproduced byte-for-byte from the pinned UCSC "
           "hg38 genome and GENCODE v49 annotation; see "
           "docs/dev/ASSAY_REFERENCE.md");
  writer.end_array();
  writer.end_object();
}

void write_sbom(const Options &options, const fs::path &root,
                const std::vector<fs::path> &artifacts) {
  std::ostringstream document;
  json_writer writer(document);
  const std::string app_ref = "pkg:generic/spring2@" + options.version;
  const std::string repo_url = "https://github.com/" + options.repository;
  const std::string serial =
      serial_number(repo_url + "@" + options.commit + "/" +
                    (options.tag.empty() ? options.version : options.tag));
  writer.begin_object();
  writer.field("bomFormat", "CycloneDX");
  writer.field("specVersion", "1.5");
  writer.field("serialNumber", serial);
  writer.field("version", 1);
  writer.key("metadata");
  writer.begin_object();
  writer.field("timestamp", options.timestamp);
  writer.key("tools");
  writer.begin_object();
  writer.key("components");
  writer.begin_array();
  writer.begin_object();
  writer.field("type", "application");
  writer.field("name", "tools/dev/generate_sbom.cpp");
  writer.field("author", "SPRING2");
  writer.end_object();
  writer.end_array();
  writer.end_object();
  writer.key("component");
  writer.begin_object();
  writer.field("type", "application");
  writer.field("bom-ref", app_ref);
  writer.field("name", "SPRING2");
  writer.field("version", options.version);
  writer.field("description", "FASTQ/FASTA compressor");
  license(writer, "name", kLicense);
  writer.field("purl", app_ref);
  writer.key("externalReferences");
  writer.begin_array();
  reference(writer, "vcs", repo_url);
  reference(writer, "website", "https://spring2.readthedocs.io/");
  writer.end_array();
  writer.key("properties");
  writer.begin_array();
  if (!options.tag.empty()) {
    property(writer, "spring2:tag", options.tag);
  }
  if (!options.commit.empty()) {
    property(writer, "spring2:commit", options.commit);
  }
  writer.end_array();
  writer.end_object();
  writer.end_object();
  writer.key("components");
  writer.begin_array();
  for (const auto &component : kComponents) {
    vendored_component(writer, component);
  }
  reference_component(writer, root);
  for (const auto &artifact : artifacts) {
    writer.begin_object();
    writer.field("type", "file");
    writer.field("bom-ref", "file:" + artifact.filename().string());
    writer.field("name", artifact.filename().string());
    hash(writer, spring::sha256_to_hex(spring::sha256_file(artifact.string())));
    writer.end_object();
  }
  writer.end_array();
  writer.key("dependencies");
  writer.begin_array();
  writer.begin_object();
  writer.field("ref", app_ref);
  writer.key("dependsOn");
  writer.begin_array();
  for (const auto &component : kComponents) {
    writer.value(component_ref(component));
  }
  writer.value(std::string("file:") + std::string(kReference));
  writer.end_array();
  writer.end_object();
  writer.end_array();
  writer.end_object();
  writer.finish();
  std::ofstream output(options.output,
                       spring::binary_open_mode(std::ios::trunc));
  if (!output) {
    throw std::runtime_error("Cannot write SBOM: " + options.output.string());
  }
  output << document.str();
  output.close();
  if (!output) {
    throw std::runtime_error("Cannot write SBOM: " + options.output.string());
  }
}

auto read_version(const fs::path &root) -> std::string {
  const fs::path header = root / "src" / "common" / "version.h";
  std::ifstream input(header, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read version header: " + header.string());
  }
  const std::string text((std::istreambuf_iterator<char>(input)),
                         std::istreambuf_iterator<char>());
  if (input.bad()) {
    throw std::runtime_error("Cannot read version header: " + header.string());
  }
  static const std::regex version(R"regex(VERSION\s*=\s*"([^"]+)")regex");
  std::smatch match;
  if (!std::regex_search(text, match, version)) {
    throw std::runtime_error("cannot find VERSION in " + header.string());
  }
  return match.str(1);
}

void validate_components(const fs::path &root) {
  for (const auto &component : kComponents) {
    const std::string files(component.files);
    std::size_t start = 0;
    while (true) {
      const auto end = files.find(", ", start);
      const auto name = files.substr(start, end - start);
      if (!fs::is_regular_file(root / name)) {
        throw std::runtime_error("vendored file listed in SBOM is missing: " +
                                 name);
      }
      if (end == std::string::npos) {
        break;
      }
      start = end + 2;
    }
  }
  if (!fs::is_regular_file(root / kReference)) {
    throw std::runtime_error("assay reference listed in SBOM is missing: " +
                             std::string(kReference));
  }
}
} // namespace

// The standard main signature requires mutable argv; exceptions are caught
// below.
// NOLINTNEXTLINE(bugprone-exception-escape,misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    Options options =
        parse_args(std::span(argv, static_cast<std::size_t>(argc)));
    if (options.help) {
      return 0;
    }
    const fs::path root(SPRING_DEV_ROOT_DIR);
    if (options.version.empty()) {
      options.version = read_version(root);
    }
    if (options.timestamp.empty()) {
      options.timestamp = timestamp_now();
    }
    validate_components(root);
    std::vector<fs::path> artifacts;
    if (!options.artifacts.empty()) {
      for (const auto &entry : fs::directory_iterator(options.artifacts)) {
        if (entry.is_regular_file() &&
            entry.path().filename().string().starts_with("spring2-")) {
          artifacts.push_back(entry.path());
        }
      }
      std::ranges::sort(artifacts);
      if (artifacts.empty()) {
        throw std::runtime_error("no spring2-* artifacts found in " +
                                 options.artifacts.string());
      }
    }
    write_sbom(options, root, artifacts);
    std::cout << "wrote " << options.output.string() << " ("
              << kComponents.size() << " vendored components, "
              << artifacts.size() << " artifacts)\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
