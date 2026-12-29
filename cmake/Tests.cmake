# Included from the top-level CMakeLists.txt.

# =============================================================================
# Tests
# =============================================================================

option(SPRING_BUILD_TESTS
	"Build unit, integration, and smoke test executables"
	OFF
)
if(NOT SPRING_BUILD_TESTS)
	message(NOTICE "SPRING_BUILD_TESTS=OFF; skipping test targets")
	return()
endif()

enable_testing()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(cppcheck-driver-tests tests/dev/cppcheck_driver_tests.cpp)
target_include_directories(cppcheck-driver-tests PRIVATE "${source_dir}/common")
target_link_libraries(cppcheck-driver-tests PRIVATE spring_platform)
target_compile_definitions(cppcheck-driver-tests
	PRIVATE
		SPRING_CPPCHECK_DRIVER="$<TARGET_FILE:spring-cppcheck>"
		SPRING_DEV_TEST_ROOT="${CMAKE_SOURCE_DIR}"
)
spring_apply_common_target_settings(cppcheck-driver-tests)
spring_link_windows_system_libraries(cppcheck-driver-tests)
add_dependencies(cppcheck-driver-tests spring-cppcheck)
add_test(NAME cppcheck_driver COMMAND cppcheck-driver-tests)

add_executable(mint-fixtures-test-tool EXCLUDE_FROM_ALL
	tools/dev/mint_compat_fixtures.cpp
)
target_include_directories(mint-fixtures-test-tool
	PRIVATE "${source_dir}/common" "${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_compile_definitions(mint-fixtures-test-tool
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_BINARY_DIR}/mint-fixture-test-data"
)
target_link_libraries(mint-fixtures-test-tool PRIVATE spring_platform)
spring_apply_common_target_settings(mint-fixtures-test-tool)
spring_link_windows_system_libraries(mint-fixtures-test-tool)

add_executable(mint-fixtures-tests tests/dev/mint_fixture_tests.cpp)
target_include_directories(mint-fixtures-tests PRIVATE "${source_dir}/common")
target_compile_definitions(mint-fixtures-tests
	PRIVATE
		SPRING_MINT_TEST_ROOT="${CMAKE_BINARY_DIR}/mint-fixture-test-data"
		SPRING_MINT_TEST_TOOL="$<TARGET_FILE:mint-fixtures-test-tool>"
)
target_link_libraries(mint-fixtures-tests PRIVATE spring_platform)
spring_apply_common_target_settings(mint-fixtures-tests)
spring_link_windows_system_libraries(mint-fixtures-tests)
add_dependencies(mint-fixtures-tests mint-fixtures-test-tool)
add_test(NAME mint_fixtures COMMAND mint-fixtures-tests)

add_executable(sbom-generator-tests
	tests/dev/sbom_generator_tests.cpp
	tests/support/json.cpp
)
target_include_directories(sbom-generator-tests
	PRIVATE "${source_dir}/common" "${CMAKE_SOURCE_DIR}/tests/support"
)
target_compile_definitions(sbom-generator-tests
	PRIVATE SPRING_SBOM_TEST_TOOL="$<TARGET_FILE:spring-generate-sbom>"
)
target_link_libraries(sbom-generator-tests PRIVATE spring_platform)
spring_apply_common_target_settings(sbom-generator-tests)
spring_link_windows_system_libraries(sbom-generator-tests)
add_dependencies(sbom-generator-tests spring-generate-sbom)
add_test(NAME sbom_generator COMMAND sbom-generator-tests)

add_executable(assay-reference-tests
	tests/dev/assay_reference_tests.cpp
	tools/dev/support/assay_reference.cpp
	${source_dir}/archive/sha256.cpp
)
target_include_directories(assay-reference-tests
	PRIVATE "${source_dir}/common" "${source_dir}/archive"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_compile_definitions(assay-reference-tests
	PRIVATE SPRING_ASSAY_TEST_TOOL="$<TARGET_FILE:spring-build-assay-reference>"
)
target_link_libraries(assay-reference-tests
	PRIVATE spring_platform ZLIB::ZLIB Threads::Threads
)
spring_apply_common_target_settings(assay-reference-tests)
spring_link_windows_system_libraries(assay-reference-tests)
spring_dev_enable_utf8_paths(assay-reference-tests)
add_dependencies(assay-reference-tests spring-build-assay-reference)
add_test(NAME assay_reference COMMAND assay-reference-tests)

add_executable(archive-spec-core-tests
	tests/dev/archive_spec_tests.cpp
	tools/dev/support/archive_spec.cpp
	tools/dev/support/archive_spec_digest.cpp
	tests/support/json.cpp
)
target_include_directories(archive-spec-core-tests
	PRIVATE "${source_dir}/common" "${CMAKE_SOURCE_DIR}/tools/dev/support"
		"${CMAKE_SOURCE_DIR}/tests/support"
)
target_compile_definitions(archive-spec-core-tests
	PRIVATE
		SPRING_SPEC_FIXTURES="${CMAKE_SOURCE_DIR}/data/mint"
		SPRING_SPEC_TOOL="$<TARGET_FILE:spring-check-archive-spec>"
)
target_link_libraries(archive-spec-core-tests PRIVATE spring_platform)
if(WIN32)
	target_link_libraries(archive-spec-core-tests PRIVATE bcrypt)
elseif(NOT APPLE)
	target_link_libraries(archive-spec-core-tests PRIVATE OpenSSL::Crypto)
endif()
spring_apply_common_target_settings(archive-spec-core-tests)
spring_link_windows_system_libraries(archive-spec-core-tests)
spring_dev_enable_utf8_paths(archive-spec-core-tests)
add_dependencies(archive-spec-core-tests spring-check-archive-spec)
add_test(NAME archive_spec_core COMMAND archive-spec-core-tests)
set_tests_properties(archive_spec_core PROPERTIES TIMEOUT 600)

add_executable(compile-database-tests
	tests/dev/compile_database_tests.cpp
	tools/dev/support/compile_database.cpp
	tools/dev/support/command_runner.cpp
	tests/support/json.cpp
)
target_include_directories(compile-database-tests
	PRIVATE "${source_dir}/common" "${CMAKE_SOURCE_DIR}/tools/dev/support"
		"${CMAKE_SOURCE_DIR}/tests/support"
)
target_link_libraries(compile-database-tests PRIVATE spring_platform Threads::Threads)
if(WIN32)
	target_link_libraries(compile-database-tests PRIVATE shell32)
endif()
spring_apply_common_target_settings(compile-database-tests)
spring_link_windows_system_libraries(compile-database-tests)
spring_dev_enable_utf8_paths(compile-database-tests)
add_test(NAME compile_database COMMAND compile-database-tests)
set_tests_properties(compile_database PROPERTIES TIMEOUT 60)

add_executable(lint-cache-tests
	tests/dev/lint_cache_tests.cpp
	tools/dev/support/lint_cache.cpp
	tests/support/json.cpp
	${source_dir}/archive/sha256.cpp
)
target_include_directories(lint-cache-tests
	PRIVATE "${source_dir}/common" "${source_dir}/archive"
		"${CMAKE_SOURCE_DIR}/tools/dev/support" "${CMAKE_SOURCE_DIR}/tests/support"
)
target_link_libraries(lint-cache-tests PRIVATE spring_platform)
spring_apply_common_target_settings(lint-cache-tests)
spring_link_windows_system_libraries(lint-cache-tests)
spring_dev_enable_utf8_paths(lint-cache-tests)
add_test(NAME lint_cache COMMAND lint-cache-tests)

add_executable(clang-tidy-test-tool EXCLUDE_FROM_ALL ${spring_clang_tidy_sources})
target_compile_definitions(clang-tidy-test-tool
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_BINARY_DIR}/clang-tidy-test-data"
)
target_include_directories(clang-tidy-test-tool PRIVATE
	"${source_dir}/common" "${source_dir}/archive"
	"${CMAKE_SOURCE_DIR}/tests/support" "${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(clang-tidy-test-tool PRIVATE spring_platform Threads::Threads)
spring_apply_common_target_settings(clang-tidy-test-tool)
spring_link_windows_system_libraries(clang-tidy-test-tool)
spring_dev_enable_utf8_paths(clang-tidy-test-tool)

add_executable(clang-tidy-driver-tests
	tests/dev/clang_tidy_driver_tests.cpp
	tests/support/json.cpp
)
target_include_directories(clang-tidy-driver-tests PRIVATE
	"${source_dir}/common" "${CMAKE_SOURCE_DIR}/tests/support"
)
target_compile_definitions(clang-tidy-driver-tests PRIVATE
	SPRING_TIDY_TEST_ROOT="${CMAKE_BINARY_DIR}/clang-tidy-test-data"
	SPRING_TIDY_TEST_TOOL="$<TARGET_FILE:clang-tidy-test-tool>"
)
target_link_libraries(clang-tidy-driver-tests PRIVATE spring_platform)
spring_apply_common_target_settings(clang-tidy-driver-tests)
spring_link_windows_system_libraries(clang-tidy-driver-tests)
spring_dev_enable_utf8_paths(clang-tidy-driver-tests)
add_dependencies(clang-tidy-driver-tests clang-tidy-test-tool)
add_test(NAME clang_tidy_driver COMMAND clang-tidy-driver-tests)
set_tests_properties(clang_tidy_driver PROPERTIES TIMEOUT 120)

set(SPRING_TEST_OUTPUT_DIR "${CMAKE_SOURCE_DIR}/out/tests")
file(MAKE_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}")

# Keep failure injection out of spring2 and the optional C API library. Tests
# link a separately compiled core so their injected failures cannot affect
# production binaries built with SPRING_BUILD_TESTS=ON.
spring_add_core_object_library(spring_core_test)
target_compile_definitions(spring_core_test
	PRIVATE SPRING_ENABLE_TEST_FAILURE_INJECTION
)

function(spring_add_doctest_source_groups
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
		set_tests_properties("${prefix}_${group_name}"
			PROPERTIES
				TIMEOUT "${timeout}"
				RESOURCE_LOCK "${prefix}_workdir"
				WORKING_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}"
		)
	endforeach()
endfunction()

set(unit_test_sources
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
target_sources(unit-tests
	PRIVATE
		tests/support/test_main.cpp
		tests/support/test_environment.cpp
)
spring_enable_precompiled_headers_if_requested(unit-tests)
target_include_directories(unit-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(unit-tests)
target_link_libraries(unit-tests
	PRIVATE
		spring_core_test
		spring_allocation_operators
)
spring_link_project_libraries(unit-tests PRIVATE)
spring_link_windows_system_libraries(unit-tests)
spring_enable_sra_metadata(unit-tests)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	# Archive tests directly exercise the vendored OpenSSL HTTP client.
	target_link_libraries(unit-tests PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()

target_compile_definitions(unit-tests
	PRIVATE
		DOCTEST_CONFIG_USE_STD_HEADERS
		SPRING_METADATA_TESTING
		SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
		UNIT_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/data/fixtures"
)
spring_add_doctest_source_groups(
	unit-tests
	unit
	"${unit_test_sources}"
	unit_tests
	60
)
set_tests_properties(unit_common PROPERTIES TIMEOUT 300)
set_tests_properties(unit_resource PROPERTIES TIMEOUT 300)
set_tests_properties(unit_compression PROPERTIES TIMEOUT 300)
set_tests_properties(unit_concurrency PROPERTIES TIMEOUT 300)

set(integration_test_sources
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
target_sources(integration-tests
	PRIVATE
		tests/support/test_main.cpp
		tests/support/test_environment.cpp
		tests/support/test_file_io.cpp
		tests/support/archive_fixtures.cpp
		tests/support/command_line.cpp
		tests/support/fastq_fixtures.cpp
		tests/support/filesystem_helpers.cpp
)
add_dependencies(integration-tests spring2)
spring_enable_precompiled_headers_if_requested(integration-tests)
target_include_directories(integration-tests
	PRIVATE ${spring_test_include_dirs}
)
spring_apply_common_target_settings(integration-tests)
target_link_libraries(integration-tests
	PRIVATE
		spring_core_test
		spring_allocation_operators
)
spring_link_project_libraries(integration-tests PRIVATE)
spring_link_windows_system_libraries(integration-tests)

target_compile_definitions(integration-tests
	PRIVATE
		DOCTEST_CONFIG_USE_STD_HEADERS
		SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
		SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
		INTEGRATION_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/data/fixtures"
		SPRING_TEST_MINT_DIR="${CMAKE_SOURCE_DIR}/data/mint"
)

spring_add_doctest_source_groups(
	integration-tests
	integration
	"${integration_test_sources}"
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
	tests/smoke/roundtrip_smoke_tests.cpp
	tests/smoke/cli_smoke_tests.cpp
)
add_executable(smoke-tests ${smoke_test_sources})
target_sources(smoke-tests
	PRIVATE
		tests/support/test_main.cpp
		tests/support/test_file_io.cpp
		tests/support/test_environment.cpp
		tests/support/application_runner.cpp
		tests/support/file_assertions.cpp
		tests/support/test_workspace.cpp
)
add_dependencies(smoke-tests spring2)
target_include_directories(smoke-tests PRIVATE ${spring_test_include_dirs})
spring_apply_common_target_settings(smoke-tests)
target_link_libraries(smoke-tests PRIVATE spring_platform)
spring_link_project_libraries(smoke-tests PRIVATE)
spring_link_windows_system_libraries(smoke-tests)

target_compile_definitions(smoke-tests
	PRIVATE
		DOCTEST_CONFIG_USE_STD_HEADERS
		SPRING_TEST_OUTPUT_DIR="${SPRING_TEST_OUTPUT_DIR}"
		SPRING2_EXECUTABLE="$<TARGET_FILE:spring2>"
		SMOKE_TEST_ASSET_DIR="${CMAKE_SOURCE_DIR}/data/fixtures"
		SMOKE_TEST_OUTPUT_ROOT="${SPRING_TEST_OUTPUT_DIR}/smoke"
		SPRING_TEST_MINT_DIR="${CMAKE_SOURCE_DIR}/data/mint"
)

spring_add_doctest_source_groups(
	smoke-tests
	smoke
	"${smoke_test_sources}"
	smoke_tests
	240
)
set_tests_properties(smoke_cli PROPERTIES TIMEOUT 360)

add_test(
	NAME smoke_pipeline
	COMMAND "${CMAKE_COMMAND}" "-DSPRING_BINARY=$<TARGET_FILE:spring2>"
		"-DASSET_DIR=${CMAKE_SOURCE_DIR}/data/fixtures"
		"-DWORK_DIR=${SPRING_TEST_OUTPUT_DIR}/pipeline-smoke" -P
		"${CMAKE_SOURCE_DIR}/cmake/PipelineSmokeTests.cmake"
)
set_tests_properties(smoke_pipeline PROPERTIES TIMEOUT 360)

# Independent reader for docs/spec/ARCHIVE_FORMAT.md: parses every
# frozen compat fixture and cross-checks cp.bin against `spring2 -p --json`.
add_test(
	NAME spec_reader
	COMMAND spring-check-archive-spec --spring2
		$<TARGET_FILE:spring2> "${CMAKE_SOURCE_DIR}/data/mint"
)
set_tests_properties(spec_reader
	PROPERTIES
		TIMEOUT 600
		WORKING_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}"
)
