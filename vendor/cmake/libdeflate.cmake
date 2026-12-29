cmake_minimum_required(VERSION 3.31)
project(libdeflate LANGUAGES C)
# Pruned for SPRING2: static gzip/deflate compress + CRC32 (levels 1-9).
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
    PROPERTIES OUTPUT_NAME ${STATIC_LIB_NAME}
)
target_include_directories(
    libdeflate_static
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/scripts>
)
