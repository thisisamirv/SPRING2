// Samples input properties and text forms before preprocessing.
#ifndef SPRING_STARTUP_INPUT_SAMPLING_H_
#define SPRING_STARTUP_INPUT_SAMPLING_H_

#include "input_preparation.h"
#include <string>

namespace spring {

auto sample_startup_input(const std::string &input_1,
                          const std::string &input_2, bool paired_end,
                          bool fasta_input) -> input_detection_summary;

} // namespace spring

#endif // SPRING_STARTUP_INPUT_SAMPLING_H_
