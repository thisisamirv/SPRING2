# Included from the top-level CMakeLists.txt after Tests.cmake.

# =============================================================================
# C API tests (only when both the library and the tests are enabled)
# =============================================================================

if(NOT SPRING_BUILD_LIBRARY OR NOT SPRING_BUILD_TESTS)
	return()
endif()

# Plain C on purpose: proves the public header is valid C.
add_executable(capi-tests
	${CMAKE_SOURCE_DIR}/tests/integration/capi_integration_tests.c
)
set_target_properties(capi-tests PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF)
if(NOT WIN32)
	target_compile_definitions(capi-tests PRIVATE _POSIX_C_SOURCE=200809L)
endif()
if(MSVC)
	target_compile_options(capi-tests PRIVATE /W4 /WX)
else()
	target_compile_options(capi-tests PRIVATE -Wall -Wextra -Werror)
endif()
target_link_libraries(capi-tests PRIVATE spring2::spring2)

add_test(
	NAME capi_c
	COMMAND capi-tests "${CMAKE_SOURCE_DIR}/data/fixtures"
		"${CMAKE_SOURCE_DIR}/data/mint" "${SPRING_TEST_OUTPUT_DIR}/capi_corrupt.sp"
)
set_tests_properties(capi_c
	PROPERTIES
		TIMEOUT 300
		WORKING_DIRECTORY "${SPRING_TEST_OUTPUT_DIR}"
)
