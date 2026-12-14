// Declares structures and APIs for handling BGZF (Block Gzipped Format) data,
// enabling random access or multi-threaded reading of compressed inputs.

#ifndef SPRING_BGZF_H_
#define SPRING_BGZF_H_

#include <string>
#include <vector>

namespace spring {

// 28-byte empty BGZF EOF marker (BSIZE == 27). Append once at the end of a
// complete BGZF stream so htslib-style readers do not treat it as truncated.
std::string bgzf_eof_block();

std::vector<std::string> bgzf_compress_buffer(const std::string &buffer,
                                              int level = 6);

} // namespace spring

#endif
