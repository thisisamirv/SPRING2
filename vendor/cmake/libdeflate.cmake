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
    STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/scripts/libdeflate.h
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
add_library(libdeflate_static STATIC scripts/libdeflate.c scripts/libdeflate.h)
add_library(libdeflate::libdeflate_static ALIAS libdeflate_static)
target_include_directories(
    libdeflate_static
    PRIVATE ${CMAKE_SOURCE_DIR}/src/common
)
target_link_libraries(libdeflate_static PRIVATE spring_memory_budget)
if(WIN32 AND NOT MINGW)
    set(STATIC_LIB_NAME deflatestatic)
else()
    set(STATIC_LIB_NAME deflate)
endif()
set_target_properties(
    libdeflate_static
    PROPERTIES OUTPUT_NAME ${STATIC_LIB_NAME} PUBLIC_HEADER scripts/libdeflate.h
)
target_include_directories(
    libdeflate_static
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/scripts>
)
