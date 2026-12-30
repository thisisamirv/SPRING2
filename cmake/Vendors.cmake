# Included from the top-level CMakeLists.txt.

# libdeflate's C compiler requirements, including clang-cl's MSVC compatibility.
if(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang|MSVC)$"
	AND NOT CMAKE_C_COMPILER_VERSION
)
	message(FATAL_ERROR "Cannot determine the C compiler version for libdeflate")
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "GNU"
	AND CMAKE_C_COMPILER_VERSION VERSION_LESS 4.9
)
	message(FATAL_ERROR "libdeflate requires GCC 4.9 or newer")
elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang"
	AND CMAKE_C_COMPILER_VERSION VERSION_LESS 3.9
)
	message(FATAL_ERROR "libdeflate requires Clang 3.9 or newer")
elseif(CMAKE_C_COMPILER_ID STREQUAL "AppleClang")
	# CMake records __apple_build_version__ as the fourth version component.
	if(NOT CMAKE_C_COMPILER_VERSION MATCHES
		"^[0-9]+\\.[0-9]+\\.[0-9]+\\.([0-9]+)$"
	)
		message(FATAL_ERROR
			"Cannot determine the Apple Clang build version for libdeflate"
		)
	endif()
	if(CMAKE_MATCH_1 LESS 8000000)
		message(FATAL_ERROR "libdeflate requires Apple Clang build 8000000 or newer")
	endif()
elseif(CMAKE_C_COMPILER_ID STREQUAL "MSVC"
	AND CMAKE_C_COMPILER_VERSION VERSION_LESS 19.0
)
	message(FATAL_ERROR "libdeflate requires Visual Studio 2015 or newer")
endif()

if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
	if(NOT CMAKE_C_SIMULATE_VERSION)
		message(FATAL_ERROR
			"Cannot determine the MSVC compatibility version for libdeflate"
		)
	elseif(CMAKE_C_SIMULATE_VERSION VERSION_LESS 19.0)
		message(FATAL_ERROR
			"libdeflate requires MSVC compatibility version 19.0 or newer"
		)
	endif()
endif()

# =============================================================================
# Runtime linking options
# =============================================================================

# Option to statically link common GCC runtimes so the executable can run
# on Windows `cmd.exe` without shipping DLLs next to the binary.
set(_spring_static_runtimes_default OFF)
if(WIN32)
	set(_spring_static_runtimes_default ON)
endif()
option(SPRING_STATIC_RUNTIMES
	"Statically link libgcc/libstdc++ on supported toolchains"
	${_spring_static_runtimes_default}
)
unset(_spring_static_runtimes_default)

# Optional shared library with the read-side C API (include/spring2.h).
# Off by default so release and package builds do not ship it.
option(SPRING_BUILD_LIBRARY
	"Build and install libspring2, the shared library exposing the C API"
	OFF
)

# =============================================================================
# Vendor include directory
# =============================================================================

get_filename_component(_spring_vendor_root
	"${CMAKE_CURRENT_LIST_DIR}/.."
	ABSOLUTE
)
set(include_dir "${_spring_vendor_root}/src")

add_library(spring_memory_budget STATIC
	"${_spring_vendor_root}/src/resource/memory_budget.cpp"
)
target_include_directories(spring_memory_budget
	PUBLIC "${_spring_vendor_root}/src"
)
if(MSVC)
	target_compile_options(spring_memory_budget PRIVATE /W4 /WX)
else()
	target_compile_options(spring_memory_budget PRIVATE -Wall -Wextra -Werror)
endif()
find_package(Threads REQUIRED)
target_link_libraries(spring_memory_budget PUBLIC Threads::Threads)

# =============================================================================
# Vendor libraries
# =============================================================================

add_library(pthash INTERFACE)
# Vendor headers are SYSTEM; src/ stays a regular include so first-party
# headers like pthash_windefs.h remain fully diagnosed.
target_include_directories(pthash SYSTEM
	INTERFACE "${build_vendor_dir}"
)
target_include_directories(pthash INTERFACE "${_spring_vendor_root}/src")

add_library(libbsc STATIC
	"${build_vendor_dir}/libbsc.cpp"
	"${build_vendor_dir}/libsais.c"
)
target_include_directories(libbsc
	PUBLIC
		"${build_vendor_dir}"
		"${_spring_vendor_root}/src"
		"${_spring_vendor_root}/src/common"
)
target_link_libraries(libbsc PRIVATE spring_memory_budget)
set(SPRING_LIBBSC_FLAG_TEXT "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}")
foreach(flag_var
	CMAKE_C_FLAGS_DEBUG
	CMAKE_C_FLAGS_RELEASE
	CMAKE_C_FLAGS_RELWITHDEBINFO
	CMAKE_C_FLAGS_MINSIZEREL
	CMAKE_CXX_FLAGS_DEBUG
	CMAKE_CXX_FLAGS_RELEASE
	CMAKE_CXX_FLAGS_RELWITHDEBINFO
	CMAKE_CXX_FLAGS_MINSIZEREL
)
	if(DEFINED ${flag_var})
		string(APPEND SPRING_LIBBSC_FLAG_TEXT " ${${flag_var}}")
	endif()
endforeach()
if(SPRING_LIBBSC_FLAG_TEXT MATCHES "(^|[ 	])(-|/)fsanitize=")
	target_compile_definitions(libbsc PRIVATE LIBBSC_NO_UNALIGNED_ACCESS)
endif()
if(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND SPRING_MSVC_FRONTEND)
	target_compile_options(libbsc PRIVATE -Wno-unused-variable)
endif()

# Pruned for SPRING2: static gzip/deflate compress + CRC32 (levels 1-9).
add_library(libdeflate_static STATIC
	"${build_vendor_dir}/libdeflate.c"
	"${build_vendor_dir}/libdeflate.h"
)
add_library(libdeflate::libdeflate_static ALIAS libdeflate_static)
set_target_properties(libdeflate_static PROPERTIES C_STANDARD 99)
if(NOT MSVC)
	target_compile_options(libdeflate_static PRIVATE -Wall)
endif()
target_include_directories(libdeflate_static
	PRIVATE "${_spring_vendor_root}/src/common"
	PUBLIC $<BUILD_INTERFACE:${build_vendor_dir}>
)
target_link_libraries(libdeflate_static PRIVATE spring_memory_budget)
if(WIN32 AND NOT MINGW)
	set(STATIC_LIB_NAME deflatestatic)
else()
	set(STATIC_LIB_NAME deflate)
endif()
set_target_properties(libdeflate_static
	PROPERTIES OUTPUT_NAME ${STATIC_LIB_NAME}
)

# Pruned for SPRING2: gzip input, inflate, uncompress, and checksums.
add_library(spring_cloudflare_zlib STATIC "${build_vendor_dir}/zlib.c")
# OpenSSL may also link a full zlib. Keep this reduced implementation's
# exported symbols separate so both libraries can coexist.
target_compile_definitions(spring_cloudflare_zlib
	PUBLIC
		ZLIB_CONST
		crc32=spring_zlib_crc32
		gzbuffer=spring_zlib_gzbuffer
		gzclose=spring_zlib_gzclose
		gzerror=spring_zlib_gzerror
		gzoffset=spring_zlib_gzoffset
		gzopen=spring_zlib_gzopen
		gzread=spring_zlib_gzread
		inflate=spring_zlib_inflate
		inflateEnd=spring_zlib_inflateEnd
		inflateInit2_=spring_zlib_inflateInit2_
		uncompress=spring_zlib_uncompress
)
target_include_directories(spring_cloudflare_zlib
	PUBLIC "${build_vendor_dir}"
	PRIVATE "${_spring_vendor_root}/src/common"
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(spring_cloudflare_zlib
		PRIVATE
			-fno-lto
			-fno-strict-aliasing
	)
endif()
if(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND SPRING_MSVC_FRONTEND)
	target_compile_options(spring_cloudflare_zlib PRIVATE -Wno-unused-variable)
endif()

# The gzip trailer CRC uses libdeflate_crc32 (libdeflate is added first).
target_link_libraries(spring_cloudflare_zlib
	PRIVATE
		libdeflate::libdeflate_static
		spring_memory_budget
)
add_library(ZLIB::ZLIB ALIAS spring_cloudflare_zlib)
