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
target_compile_definitions(
    spring_core
    PRIVATE SPRING_ENABLE_TEST_FAILURE_INJECTION
)

set(unit_test_sources
    tests/unit/unit_tests.cpp
    tests/unit/assay_unit_tests.cpp
    tests/unit/archive_unit_tests.cpp
    tests/unit/reorder_unit_tests.cpp
    tests/unit/workflow_unit_tests.cpp
    tests/unit/common_unit_tests.cpp
    tests/unit/libbsc_unit_tests.cpp
    tests/unit/libsais_unit_tests.cpp
    tests/unit/libdeflate_unit_tests.cpp
    tests/unit/preprocess_unit_tests.cpp
    tests/unit/encoder_unit_tests.cpp
    tests/unit/decompress_archive_io_unit_tests.cpp
)

add_executable(unit-tests ${unit_test_sources})
spring_enable_precompiled_headers_if_requested(unit-tests)
target_include_directories(unit-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(unit-tests)
target_link_libraries(unit-tests PRIVATE spring_core)
spring_link_project_libraries(unit-tests PRIVATE)
spring_link_windows_system_libraries(unit-tests)

target_compile_definitions(
    unit-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        UNIT_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
        UNIT_TEST_REFERENCE_DIR="${CMAKE_SOURCE_DIR}/tools/assay-reference"
)
add_test(NAME unit_tests COMMAND unit-tests)
# Bound runaway/hanging suites (default CTest timeout is ~116 days).
set_tests_properties(unit_tests PROPERTIES TIMEOUT 1800)

set(integration_test_sources
    tests/integration/integration_tests.cpp
    tests/integration/integration_test_support.cpp
    tests/integration/archive_integration_tests.cpp
    tests/integration/assay_integration_tests.cpp
    tests/integration/workflow_integration_tests.cpp
)
add_executable(integration-tests ${integration_test_sources})
add_dependencies(integration-tests spring2)
spring_enable_precompiled_headers_if_requested(integration-tests)
target_include_directories(
    integration-tests
    PRIVATE ${spring_test_include_dirs}
)
spring_apply_common_target_settings(integration-tests)
target_link_libraries(integration-tests PRIVATE spring_core)
spring_link_project_libraries(integration-tests PRIVATE)
spring_link_windows_system_libraries(integration-tests)

target_compile_definitions(
    integration-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
        INTEGRATION_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
add_test(NAME integration_tests COMMAND integration-tests)
set_tests_properties(integration_tests PROPERTIES TIMEOUT 3600)

set(smoke_test_sources
    tests/smoke/smoke_tests.cpp
    tests/smoke/smoke_test_support.cpp
    tests/smoke/roundtrip_smoke_tests.cpp
    tests/smoke/cli_smoke_tests.cpp
)
add_executable(smoke-tests ${smoke_test_sources})
add_dependencies(smoke-tests spring2)
target_include_directories(smoke-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(smoke-tests)
spring_link_project_libraries(smoke-tests PRIVATE)
spring_link_windows_system_libraries(smoke-tests)

target_compile_definitions(
    smoke-tests
    PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS
        SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
        SMOKE_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/tests/data"
        SMOKE_TEST_OUTPUT_ROOT="${CMAKE_BINARY_DIR}/tests/smoke"
)
add_test(NAME smoke_tests COMMAND smoke-tests)
set_tests_properties(
    smoke_tests
    PROPERTIES TIMEOUT 3600 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
)
