cmake_minimum_required(VERSION 3.10)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "No build type selected; defaulting to Release")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build" FORCE)
endif()
if(DEFINED CMAKE_C_FLAGS_RELEASE)
    set(LIBDEFLATE_USER_SET_RELEASE_FLAGS ON)
endif()
if(POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif()
set(VERSION_REGEX "#define LIBDEFLATE_VERSION_STRING[ \t]+\"([0-9\\.]+)\"")
file(
    STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/libdeflate.h
    VERSION_STRING
    REGEX ${VERSION_REGEX}
)
string(REGEX REPLACE ${VERSION_REGEX} "\\1" VERSION_STRING "${VERSION_STRING}")
project(libdeflate LANGUAGES C VERSION ${VERSION_STRING})
# Pruned for SPRING2: static gzip/deflate compress + CRC32 (levels 1-9).
if(NOT LIBDEFLATE_USER_SET_RELEASE_FLAGS)
    set(CMAKE_C_FLAGS_RELEASE
        "-O2 -DNDEBUG"
        CACHE STRING
        "C compiler flags for release builds"
        FORCE
    )
endif()
set(CMAKE_C_STANDARD 99)
if(NOT MSVC)
    add_compile_options(-Wall)
endif()
set(LIB_SOURCES
    common_defs.h
    libdeflate.h
    cpu_features_arm.c
    cpu_features_arm.h
    deflate_constants.h
    lib_common.h
    utils.c
    cpu_features_x86.c
    cpu_features_x86.h
    matchfinder_impl_arm.h
    deflate_compress.c
    deflate_compress.h
    hc_matchfinder.h
    ht_matchfinder.h
    matchfinder_common.h
    matchfinder_defs.h
    matchfinder_impl_x86.h
    crc32_impl_arm.h
    crc32_pmull_helpers.h
    crc32_pmull_wide.h
    crc32.c
    crc32_multipliers.h
    crc32_tables.h
    gzip_constants.h
    crc32_impl_x86.h
    crc32_pclmul_template.h
    gzip_compress.c
)
add_library(libdeflate_static STATIC ${LIB_SOURCES})
add_library(libdeflate::libdeflate_static ALIAS libdeflate_static)
if(WIN32 AND NOT MINGW)
    set(STATIC_LIB_NAME deflatestatic)
else()
    set(STATIC_LIB_NAME deflate)
endif()
set_target_properties(
    libdeflate_static
    PROPERTIES OUTPUT_NAME ${STATIC_LIB_NAME} PUBLIC_HEADER libdeflate.h
)
target_include_directories(
    libdeflate_static
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
)
