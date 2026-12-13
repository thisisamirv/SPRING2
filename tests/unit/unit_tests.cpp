#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../support/doctest.h"

#if defined(_WIN32) && defined(__GNUC__) && !defined(__clang__) &&             \
    defined(_OPENMP)
#include <thread>

TEST_CASE("OpenMP work on a C++ thread survives thread and process shutdown") {
  int participants = 0;
  std::thread worker([&] {
#pragma omp parallel num_threads(2) reduction(+ : participants)
    ++participants;
  });
  worker.join();
  CHECK(participants > 0);
}
#endif
