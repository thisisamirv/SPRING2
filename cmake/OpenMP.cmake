# Included from the top-level CMakeLists.txt.

# =============================================================================
# Vendored libbsc/libsais OpenMP (app parallelism uses std::jthread instead)
# =============================================================================

# Spring calls libbsc/libsais from worker threads. LIBSAIS_OPENMP is not
# re-entrant under concurrent outer teams, so keep inner OpenMP off.
option(
    SPRING_DISABLE_LIBBSC_OPENMP
    "Disable OpenMP inside vendored libbsc/libsais (required for safe -t > 1)"
    ON
)

# Application code no longer uses OpenMP. Keep these empty so legacy callers
# that still reference them do not pull in libomp.
set(SPRING_OPENMP_INCLUDE_DIRS "")
set(OpenMP_FOUND FALSE)

if(SPRING_DISABLE_LIBBSC_OPENMP)
    set(SPRING_LIBBSC_OPENMP_DEFINITIONS "")
    message(NOTICE "libbsc/libsais OpenMP definitions suppressed")
else()
    # Not recommended: enabling this without app OpenMP still risks nested
    # libsais OpenMP from multiple std::jthread workers.
    set(SPRING_LIBBSC_OPENMP_DEFINITIONS LIBBSC_OPENMP_SUPPORT LIBSAIS_OPENMP)
    message(
        WARNING
        "SPRING_DISABLE_LIBBSC_OPENMP=OFF: libbsc/libsais OpenMP enabled; "
        "unsafe with -t > 1"
    )
endif()

message(NOTICE "SPRING app parallelism: std::jthread work queue (no OpenMP)")
