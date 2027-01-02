# Developer tools are built explicitly rather than with the application.
add_executable(spring-valgrind-smoke EXCLUDE_FROM_ALL
	tools/dev/valgrind_smoke.cpp
)
target_compile_definitions(spring-valgrind-smoke
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(spring-valgrind-smoke
	PRIVATE
		"${source_dir}/common"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-valgrind-smoke PRIVATE spring_platform)
spring_apply_common_target_settings(spring-valgrind-smoke)
spring_link_windows_system_libraries(spring-valgrind-smoke)

add_executable(spring-cppcheck EXCLUDE_FROM_ALL tools/dev/cppcheck.cpp)
target_compile_definitions(spring-cppcheck
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(spring-cppcheck
	PRIVATE
		"${source_dir}/common"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-cppcheck PRIVATE spring_platform)
spring_apply_common_target_settings(spring-cppcheck)
spring_link_windows_system_libraries(spring-cppcheck)

add_executable(spring-mint-fixtures EXCLUDE_FROM_ALL
	tools/dev/mint_compat_fixtures.cpp
)
target_compile_definitions(spring-mint-fixtures
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(spring-mint-fixtures
	PRIVATE
		"${source_dir}/common"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-mint-fixtures PRIVATE spring_platform)
spring_apply_common_target_settings(spring-mint-fixtures)
spring_link_windows_system_libraries(spring-mint-fixtures)

add_executable(spring-generate-sbom EXCLUDE_FROM_ALL
	tools/dev/generate_sbom.cpp
	${source_dir}/archive/sha256.cpp
)
target_link_libraries(spring-generate-sbom PRIVATE spring_platform)
target_compile_definitions(spring-generate-sbom
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(spring-generate-sbom
	PRIVATE
		"${source_dir}/common"
		"${source_dir}/archive"
)
if(WIN32)
	target_link_libraries(spring-generate-sbom PRIVATE bcrypt)
elseif(NOT APPLE)
	target_link_libraries(spring-generate-sbom PRIVATE OpenSSL::Crypto)
endif()
spring_apply_common_target_settings(spring-generate-sbom)

add_executable(spring-build-assay-reference EXCLUDE_FROM_ALL
	tools/dev/build_assay_reference.cpp
	tools/dev/support/assay_reference.cpp
	tools/dev/support/recount3_http.cpp
	tools/dev/support/recount3_snapshot.cpp
	${source_dir}/archive/sha256.cpp
)
target_include_directories(spring-build-assay-reference
	PRIVATE
		"${source_dir}/common"
		"${source_dir}/archive"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-build-assay-reference
	PRIVATE
		ZLIB::ZLIB
		Threads::Threads
)
spring_apply_common_target_settings(spring-build-assay-reference)
if(WIN32)
	target_compile_definitions(spring-build-assay-reference
		PRIVATE _WIN32_WINNT=0x0A00
	)
	target_link_libraries(spring-build-assay-reference PRIVATE winhttp)
elseif(APPLE)
	target_sources(spring-build-assay-reference
		PRIVATE tools/dev/support/recount3_http_apple.mm
	)
	target_compile_options(spring-build-assay-reference
		PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
	)
	set_target_properties(spring-build-assay-reference
		PROPERTIES
			OBJCXX_STANDARD 20
			OBJCXX_STANDARD_REQUIRED YES
	)
	target_link_libraries(spring-build-assay-reference
		PRIVATE
			"-framework Foundation"
			objc
	)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	target_include_directories(spring-build-assay-reference SYSTEM
		PRIVATE "${CMAKE_SOURCE_DIR}/vendor"
	)
	target_compile_definitions(spring-build-assay-reference
		PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT
	)
	target_link_libraries(spring-build-assay-reference
		PRIVATE
			OpenSSL::SSL
			OpenSSL::Crypto
	)
else()
	message(FATAL_ERROR "No Snaptron HTTP backend for this platform")
endif()
function(spring_dev_enable_utf8_paths target)
	if(WIN32)
		if(MSVC)
			target_sources(${target}
				PRIVATE "${CMAKE_SOURCE_DIR}/resources/windows/spring2.manifest"
			)
		else()
			file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}-utf8.rc"
				CONTENT "1 24 \"${CMAKE_SOURCE_DIR}/resources/windows/spring2.manifest\"\n"
			)
			target_sources(${target}
				PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}-utf8.rc"
			)
			if(DEFINED spring2_mingw_specs)
				target_link_options(${target}
					PRIVATE "-specs=${spring2_mingw_specs}"
				)
			endif()
		endif()
	endif()
endfunction()
spring_dev_enable_utf8_paths(spring-build-assay-reference)

add_executable(spring-check-archive-spec EXCLUDE_FROM_ALL
	tools/dev/check_archive_spec.cpp
	tools/dev/support/archive_spec.cpp
	tools/dev/support/archive_spec_digest.cpp
	tests/support/json.cpp
)
target_include_directories(spring-check-archive-spec
	PRIVATE
		"${source_dir}/common"
		"${CMAKE_SOURCE_DIR}/tests/support"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-check-archive-spec PRIVATE spring_platform)
if(WIN32)
	target_link_libraries(spring-check-archive-spec PRIVATE bcrypt)
elseif(NOT APPLE)
	target_link_libraries(spring-check-archive-spec PRIVATE OpenSSL::Crypto)
endif()
spring_apply_common_target_settings(spring-check-archive-spec)
spring_link_windows_system_libraries(spring-check-archive-spec)
spring_dev_enable_utf8_paths(spring-check-archive-spec)

set(spring_clang_tidy_sources
	tools/dev/clang_tidy.cpp
	tools/dev/support/command_runner.cpp
	tools/dev/support/compile_database.cpp
	tools/dev/support/lint_cache.cpp
	tests/support/json.cpp
	${source_dir}/archive/sha256.cpp
)
add_executable(spring-clang-tidy EXCLUDE_FROM_ALL ${spring_clang_tidy_sources})
target_compile_definitions(spring-clang-tidy
	PRIVATE SPRING_DEV_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(spring-clang-tidy
	PRIVATE
		"${source_dir}/common"
		"${source_dir}/archive"
		"${CMAKE_SOURCE_DIR}/tests/support"
		"${CMAKE_SOURCE_DIR}/tools/dev/support"
)
target_link_libraries(spring-clang-tidy
	PRIVATE
		spring_platform
		Threads::Threads
)
spring_apply_common_target_settings(spring-clang-tidy)
spring_link_windows_system_libraries(spring-clang-tidy)
spring_dev_enable_utf8_paths(spring-clang-tidy)
