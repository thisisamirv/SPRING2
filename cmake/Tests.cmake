# Included from the top-level CMakeLists.txt.

# =============================================================================
# Tests
# =============================================================================

option(
    SPRING_BUILD_TESTS
    "Build unit, integration, and smoke test executables"
    OFF
)
if(NOT SPRING_BUILD_TESTS)
    message(NOTICE "SPRING_BUILD_TESTS=OFF; skipping test targets")
    return()
endif()

enable_testing()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(SPRING_TEST_OUTPUT_DIR "${CMAKE_SOURCE_DIR}/out/tests")
file(MAKE_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}")

# Keep failure injection out of spring2 and the optional C API library. Tests
# link a separately compiled core so their injected failures cannot affect
# production binaries built with SPRING_BUILD_TESTS=ON.
spring_add_core_object_library(spring_core_test)
target_compile_definitions(
    spring_core_test
    PRIVATE SPRING_ENABLE_TEST_FAILURE_INJECTION
)

function(
    spring_add_doctest_source_groups
    target
    prefix
    sources
    source_suffix
    timeout
)
    foreach(source IN LISTS sources)
        get_filename_component(source_name "${source}" NAME)
        get_filename_component(group_name "${source}" NAME_WE)
        string(REGEX REPLACE "_${source_suffix}$" "" group_name "${group_name}")
        add_test(
            NAME "${prefix}_${group_name}"
            COMMAND "${target}" "--source-file=*${source_name}"
        )
        # Groups in one executable share their temporary-file namespace.
        set_tests_properties(
            "${prefix}_${group_name}"
            PROPERTIES
                TIMEOUT "${timeout}"
                RESOURCE_LOCK "${prefix}_workdir"
                WORKING_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}"
        )
    endforeach()
endfunction()

set(unit_test_sources
    tests/unit/unit_tests.cpp
    tests/unit/app_unit_tests.cpp
    tests/unit/archive_unit_tests.cpp
    tests/unit/common_unit_tests.cpp
    tests/unit/compression_unit_tests.cpp
    tests/unit/concurrency_unit_tests.cpp
    tests/unit/decompression_unit_tests.cpp
    tests/unit/encode_unit_tests.cpp
    tests/unit/preprocess_unit_tests.cpp
    tests/unit/reorder_unit_tests.cpp
    tests/unit/resource_unit_tests.cpp
    tests/unit/libbsc_unit_tests.cpp
    tests/unit/libsais_unit_tests.cpp
    tests/unit/libdeflate_unit_tests.cpp
)

add_executable(unit-tests ${unit_test_sources})
target_sources(
    unit-tests
    PRIVATE tests/support/test_main.cpp tests/support/test_environment.cpp
)
spring_enable_precompiled_headers_if_requested(unit-tests)
target_include_directories(unit-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(unit-tests)
target_link_libraries(
    unit-tests
    PRIVATE spring_core_test spring_allocation_operators
)
spring_link_project_libraries(unit-tests PRIVATE)
spring_link_windows_system_libraries(unit-tests)
spring_enable_sra_metadata(unit-tests)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Archive tests directly exercise the vendored OpenSSL HTTP client.
    target_link_libraries(unit-tests PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()

target_compile_definitions(
    unit-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        SPRING_METADATA_TESTING
        SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
        UNIT_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
set(unit_test_group_sources ${unit_test_sources})
list(REMOVE_ITEM unit_test_group_sources tests/unit/unit_tests.cpp)
spring_add_doctest_source_groups(
    unit-tests
    unit
    "${unit_test_group_sources}"
    unit_tests
    60
)
set_tests_properties(unit_common PROPERTIES TIMEOUT 300)
set_tests_properties(unit_resource PROPERTIES TIMEOUT 300)
set_tests_properties(unit_compression PROPERTIES TIMEOUT 300)
set_tests_properties(unit_concurrency PROPERTIES TIMEOUT 300)

set(integration_test_sources
    tests/integration/integration_tests.cpp
    tests/integration/integration_test_support.cpp
    tests/integration/alignment_integration_tests.cpp
    tests/integration/archive_integration_tests.cpp
    tests/integration/compat_integration_tests.cpp
    tests/integration/grouped_integration_tests.cpp
    tests/integration/inspection_integration_tests.cpp
    tests/integration/metadata_integration_tests.cpp
    tests/integration/reader_integration_tests.cpp
    tests/integration/recovery_integration_tests.cpp
    tests/integration/reorder_integration_tests.cpp
    tests/integration/storage_integration_tests.cpp
    tests/integration/update_integration_tests.cpp
)
add_executable(integration-tests ${integration_test_sources})
target_sources(
    integration-tests
    PRIVATE tests/support/test_main.cpp tests/support/test_environment.cpp
)
add_dependencies(integration-tests spring2)
spring_enable_precompiled_headers_if_requested(integration-tests)
target_include_directories(
    integration-tests
    PRIVATE ${spring_test_include_dirs}
)
spring_apply_common_target_settings(integration-tests)
target_link_libraries(
    integration-tests
    PRIVATE spring_core_test spring_allocation_operators
)
spring_link_project_libraries(integration-tests PRIVATE)
spring_link_windows_system_libraries(integration-tests)

target_compile_definitions(
    integration-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
        SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
        INTEGRATION_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)

set(integration_test_group_sources ${integration_test_sources})
list(
    REMOVE_ITEM integration_test_group_sources
    tests/integration/integration_tests.cpp
    tests/integration/integration_test_support.cpp
)
spring_add_doctest_source_groups(
    integration-tests
    integration
    "${integration_test_group_sources}"
    integration_tests
    600
)
set_tests_properties(integration_compat PROPERTIES TIMEOUT 1200)
set_tests_properties(
    integration_metadata
    integration_reader
    integration_reorder
    integration_storage
    PROPERTIES TIMEOUT 300
)

set(smoke_test_sources
    tests/smoke/smoke_tests.cpp
    tests/smoke/smoke_test_support.cpp
    tests/smoke/roundtrip_smoke_tests.cpp
    tests/smoke/cli_smoke_tests.cpp
)
add_executable(smoke-tests ${smoke_test_sources})
target_sources(smoke-tests PRIVATE tests/support/test_main.cpp)
add_dependencies(smoke-tests spring2)
target_include_directories(smoke-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(smoke-tests)
target_link_libraries(smoke-tests PRIVATE spring_platform)
spring_link_project_libraries(smoke-tests PRIVATE)
spring_link_windows_system_libraries(smoke-tests)

target_compile_definitions(
    smoke-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
        SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
        SMOKE_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
        SMOKE_TEST_OUTPUT_ROOT="${SPRING_TEST_OUTPUT_DIR}/smoke"
)

set(smoke_test_group_sources ${smoke_test_sources})
list(
    REMOVE_ITEM smoke_test_group_sources
    tests/smoke/smoke_tests.cpp
    tests/smoke/smoke_test_support.cpp
)
spring_add_doctest_source_groups(
    smoke-tests
    smoke
    "${smoke_test_group_sources}"
    smoke_tests
    240
)
set_tests_properties(smoke_cli PROPERTIES TIMEOUT 360)

add_test(
    NAME smoke_pipeline
    COMMAND
        "${CMAKE_COMMAND}" "-DSPRING_BINARY=$<TARGET_FILE:spring2>"
        "-DASSET_DIR=${CMAKE_SOURCE_DIR}/tests/data"
        "-DWORK_DIR=${SPRING_TEST_OUTPUT_DIR}/pipeline-smoke" -P
        "${CMAKE_SOURCE_DIR}/cmake/PipelineSmokeTests.cmake"
)
set_tests_properties(smoke_pipeline PROPERTIES TIMEOUT 360)

# Independent Python reader for docs/spec/ARCHIVE_FORMAT.md: parses every
# frozen compat fixture and cross-checks cp.bin against `spring2 -p --json`.
add_test(
    NAME spec_reader
    COMMAND
        ${Python3_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/tools/dev/check_archive_spec.py" --spring2
        $<TARGET_FILE:spring2> "${CMAKE_SOURCE_DIR}/tests/data/compat"
)
set_tests_properties(
    spec_reader
    PROPERTIES TIMEOUT 600 WORKING_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}"
)
