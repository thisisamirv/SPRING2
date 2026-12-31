#include "../../tools/dev/support/recount3_snapshot.h"
#include "../support/doctest/doctest.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <sstream>
#include <string>
#include <vector>

namespace {

TEST_CASE(
    "Recount3 cohort rejects benchmarks, duplicates, and non-RNA samples") {
  const std::string header =
      "# comment\nrail_id\trun_accession\tstudy_accession\tlibrary_strategy\n";
  std::istringstream good(header + "2\tSRR2\tSTUDY\tRNA-Seq\n"
                                   "1\tSRR1\tSTUDY\tRNA-Seq\n");
  CHECK(recount3_snapshot::read_samples(good) ==
        std::vector<std::size_t>{2, 1});
  std::istringstream duplicate(header + "2\tSRR2\tSTUDY\tRNA-Seq\n"
                                        "2\tSRR1\tSTUDY\tRNA-Seq\n");
  CHECK_THROWS(recount3_snapshot::read_samples(duplicate));
  std::istringstream run(header + "2\tSRR554369\tSTUDY\tRNA-Seq\n");
  CHECK_THROWS(recount3_snapshot::read_samples(run));
  std::istringstream study(header + "2\tSRR2\tPRJNA774147\tRNA-Seq\n");
  CHECK_THROWS(recount3_snapshot::read_samples(study));
  std::istringstream dna(header + "2\tSRR2\tSTUDY\tWGS\n");
  CHECK_THROWS(recount3_snapshot::read_samples(dna));
}

TEST_CASE("Recount3 query encodes region and cohort parameters") {
  const std::vector<recount3_snapshot::Region> regions = {
      {
          .transcript = "t1",
          .chromosome = "chr1",
          .start = 10,
          .end = 100,
          .strand = "+",
      },
      {
          .transcript = "t2",
          .chromosome = "chr 2",
          .start = 20,
          .end = 200,
          .strand = "-",
      },
  };
  CHECK(recount3_snapshot::request_path(regions, {2, 1}) ==
        "/srav3h/snaptron?regions=chr1%3A10-100%2Cchr%202%3A20-200"
        "&contains=1&fields=snaptron_id%2Cchromosome%2Cstart%2Cend%2Cstrand"
        "%2Csamples%2Csamples_count&sids=2%2C1");
}

TEST_CASE("Recount3 regions match selected transcripts to GTF gene spans") {
  const auto path =
      std::filesystem::path(SPRING_TEST_OUTPUT_DIR) / "recount3_test.gtf";
  const std::string gtf = "# annotation\n"
                          "chr1\tsrc\tgene\t10\t100\t.\t+\t.\tgene_id \"g1\";\n"
                          "chr2\tsrc\tgene\t20\t200\t.\t-\t.\tgene_id \"g2\";\n"
                          "chr2\tsrc\ttranscript\t20\t200\t.\t-\t.\tgene_id "
                          "\"g2\"; transcript_id \"t2\";\n"
                          "chr1\tsrc\ttranscript\t10\t100\t.\t+\t.\tgene_id "
                          "\"g1\"; transcript_id \"t1\";\n";
  std::ofstream output(path, std::ios::binary);
  REQUIRE(output.write(gtf.data(), static_cast<std::streamsize>(gtf.size())));
  output.close();
  REQUIRE(output);
  const auto regions = recount3_snapshot::read_regions(path, {"t1", "t2"});
  REQUIRE(regions.size() == 2);
  CHECK(regions.at(0).transcript == "t2");
  CHECK(regions.at(0).chromosome == "chr2");
  CHECK(regions.at(0).start == 20);
  CHECK(regions.at(0).end == 200);
  CHECK(regions.at(0).strand == "-");
  CHECK(regions.at(1).transcript == "t1");
  CHECK_THROWS(recount3_snapshot::read_regions(path, {"t1", "missing"}));
  CHECK_THROWS(recount3_snapshot::read_regions(path, {"t1", "t1"}));
  std::ofstream extra(path, std::ios::app);
  extra << "chr1\tsrc\ttranscript\t10\t100\t.\t+\t.\t"
           "gene_id \"g1\"; transcript_id \"t2\";\n";
  extra.close();
  REQUIRE(extra);
  CHECK_THROWS(recount3_snapshot::read_regions(path, {"t1", "t2"}));
  std::filesystem::remove(path);
}

TEST_CASE(
    "Recount3 snapshot requires one owner and validates source and header") {
  const std::string header = "DataSource:Type\tsnaptron_id\tchromosome\tstart\t"
                             "end\tstrand\tsamples\tsamples_count\n";
  const std::vector<recount3_snapshot::Region> regions = {
      {
          .transcript = "t1",
          .chromosome = "chr1",
          .start = 10,
          .end = 100,
          .strand = "+",
      },
      {
          .transcript = "t2",
          .chromosome = "chr1",
          .start = 50,
          .end = 150,
          .strand = "+",
      },
      {
          .transcript = "t3",
          .chromosome = "chr1",
          .start = 10,
          .end = 100,
          .strand = "-",
      },
  };
  std::istringstream input(header + "srav3h:I\t1\tchr1\t10\t49\t+\t,2:3\t1\n"
                                    "srav3h:I\t2\tchr1\t50\t90\t+\t,2:4\t1\n"
                                    "srav3h:I\t3\tchr1\t10\t100\t-\t,2:5\t1\n"
                                    "srav3h:I\t4\tchr2\t10\t20\t+\t,2:3\t1\n");
  const auto snapshot = recount3_snapshot::annotate(input, regions);
  CHECK(snapshot.rows == 2);
  CHECK(snapshot.skipped == 2);
  CHECK(snapshot.text.find("srav3h:I\t1\tchr1\t10\t49\t+\t,2:3\t1\tt1\n") !=
        std::string::npos);
  CHECK(snapshot.text.find("srav3h:I\t3\tchr1\t10\t100\t-\t,2:5\t1\tt3\n") !=
        std::string::npos);
  std::istringstream wrong_header("bad\n");
  CHECK_THROWS(recount3_snapshot::annotate(wrong_header, regions));
  std::istringstream wrong_source(header +
                                  "other\t1\tchr1\t10\t20\t+\t,2:3\t1\n");
  CHECK_THROWS(recount3_snapshot::annotate(wrong_source, regions));
}
} // namespace
