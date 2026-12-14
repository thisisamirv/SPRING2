#include "../support/doctest.h"
#include "assay_detector.h"

#include <filesystem>
#include <string>

using namespace spring;

namespace {

TEST_CASE("Testing AssayDetector with Real Data") {
  AssayDetector detector;

#ifdef UNIT_TEST_ASSET_DIR
  const std::string data_dir =
      (std::filesystem::path(UNIT_TEST_ASSET_DIR)).generic_string() + "/";
#else
  const std::string data_dir = "tests/data/";
#endif

#ifdef UNIT_TEST_REFERENCE_DIR
  const std::string ref_path =
      (std::filesystem::path(UNIT_TEST_REFERENCE_DIR) / "ref_hg38_gencode49.fa")
          .generic_string();
#else
  const std::string ref_path = "tools/assay-reference/ref_hg38_gencode49.fa";
#endif

  INFO("Missing assay reference FASTA: " << ref_path);
  REQUIRE(std::filesystem::exists(ref_path));

  SUBCASE("Detect Bisulfite (test_3)") {
    const std::string r1 = data_dir + "test_3_R1.fastq.gz";
    const std::string r2 = data_dir + "test_3_R2.fastq.gz";
    INFO("Missing bisulfite fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    AssayDetector::DetectionResult res = detector.detect(r1, r2, "", "", "");
    CHECK(res.assay == "bisulfite");
    CHECK(res.confidence.find("-depletion") != std::string::npos);
  }

  SUBCASE("Detect sc-ATAC (test_4)") {
    const std::string r1 = data_dir + "test_4_R1.fastq.gz";
    const std::string r2 = data_dir + "test_4_R2.fastq.gz";
    const std::string r3 = data_dir + "test_4_R3.fastq.gz";
    const std::string i1 = data_dir + "test_4_I1.fastq.gz";
    INFO("Missing sc-ATAC fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    REQUIRE(std::filesystem::exists(r3));
    REQUIRE(std::filesystem::exists(i1));
    AssayDetector::DetectionResult res = detector.detect(r1, r2, r3, i1, "");
    CHECK(res.assay == "sc-atac");
    CHECK(res.confidence.find("Tn5 adapters") != std::string::npos);
  }

  SUBCASE("Detect sc-RNA (test_5)") {
    const std::string r1 = data_dir + "test_5_R1.fastq.gz";
    const std::string r2 = data_dir + "test_5_R2.fastq.gz";
    const std::string i1 = data_dir + "test_5_I1.fastq.gz";
    const std::string i2 = data_dir + "test_5_I2.fastq.gz";
    INFO("Missing sc-RNA fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    REQUIRE(std::filesystem::exists(i1));
    REQUIRE(std::filesystem::exists(i2));
    AssayDetector::DetectionResult res = detector.detect(r1, r2, "", i1, i2);
    CHECK(res.assay == "sc-rna");
    CHECK(res.confidence.find("poly-A/T tails") != std::string::npos);
  }

  SUBCASE("Detect DNA (test_1)") {
    const std::string r1 = data_dir + "test_1.fastq.gz";
    INFO("Missing DNA fixture: " << r1);
    REQUIRE(std::filesystem::exists(r1));
    AssayDetector::DetectionResult res = detector.detect(r1, "", "", "", "");
    CHECK(res.assay == "dna");
  }
}

} // namespace
