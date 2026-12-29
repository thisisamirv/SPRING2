#ifndef SPRING_TESTS_SUPPORT_FASTQ_FIXTURES_H_
#define SPRING_TESTS_SUPPORT_FASTQ_FIXTURES_H_

#include <fstream>
#include <string>

namespace test_support {

inline constexpr int default_read_length = 80;

void write_fastq_record(std::ofstream &output, const std::string &read_id,
                        const std::string &sequence, const std::string &quality,
                        bool quality_header_has_id, bool use_crlf);
void create_custom_fastq(const std::string &path, int num_records,
                         bool quality_header_has_id, bool use_crlf,
                         int read_len = default_read_length);
struct LateLongFastq {
  std::string path;
  int short_records{};
  int total_records{};
  int short_len{};
  int long_len{};
};
void create_late_long_fastq(const LateLongFastq &options);

struct DelayedCrlfFastq {
  std::string path;
  int total_records{};
  int lf_records{};
  int read_len = default_read_length;
};
void create_delayed_crlf_fastq(const DelayedCrlfFastq &options);

struct PairedFastqs {
  std::string r1_path;
  std::string r2_path;
  int num_records{};
  bool r1_quality_header_has_id{};
  bool r2_quality_header_has_id{};
  bool r1_use_crlf{};
  bool r2_use_crlf{};
};
void create_custom_paired_fastqs(const PairedFastqs &options);

struct GzipCopy {
  std::string input_path;
  std::string output_path;
  int level{};
};
void create_gzip_copy(const GzipCopy &options);
void create_dummy_fastq(const std::string &path, int num_records);
void create_atac_like_fastq(const std::string &path, int num_records);
void create_sparse_atac_like_fastq(const std::string &path, int num_records);
struct GroupedRnaFastqs {
  std::string r1_path;
  std::string r2_path;
  std::string i1_path;
  std::string i2_path;
  int num_records{};
};
void create_grouped_sc_rna_like_fastqs(const GroupedRnaFastqs &options);

} // namespace test_support

#endif // SPRING_TESTS_SUPPORT_FASTQ_FIXTURES_H_
