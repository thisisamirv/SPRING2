cmake_minimum_required(VERSION 3.15)
project(pthash LANGUAGES CXX)
add_library(pthash INTERFACE)
# Vendor headers are SYSTEM; src/ stays a regular include so first-party
# headers like pthash_windefs.h remain fully diagnosed.
target_include_directories(
    pthash
    SYSTEM
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../bits
        ${CMAKE_CURRENT_SOURCE_DIR}/../xxhash
)
target_include_directories(pthash INTERFACE ${CMAKE_SOURCE_DIR}/src)
