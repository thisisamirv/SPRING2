cmake_minimum_required(VERSION 3.31)
project(spring_cloudflare_zlib C)
# Pruned for SPRING2: gzip input, inflate, uncompress, and checksums.
add_library(spring_cloudflare_zlib STATIC scripts/zlib.c)
# OpenSSL may also link a full zlib. Keep this reduced implementation's
# exported symbols separate so both libraries can coexist.
target_compile_definitions(
    spring_cloudflare_zlib
    PUBLIC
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
target_include_directories(
    spring_cloudflare_zlib
    PUBLIC scripts
    PRIVATE ${CMAKE_SOURCE_DIR}/src/common
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(
        spring_cloudflare_zlib
        PRIVATE -fno-lto -fno-strict-aliasing
    )
endif()
if(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND SPRING_MSVC_FRONTEND)
    target_compile_options(spring_cloudflare_zlib PRIVATE -Wno-unused-variable)
endif()

# The gzip trailer CRC uses libdeflate_crc32 (libdeflate is added first).
target_link_libraries(
    spring_cloudflare_zlib
    PRIVATE libdeflate::libdeflate_static spring_memory_budget
)

add_library(ZLIB::ZLIB ALIAS spring_cloudflare_zlib)
