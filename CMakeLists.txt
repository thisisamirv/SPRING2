# Top-level CMake build for the Spring executable and its bundled third-party
# dependencies. Implementation details live under cmake/.

cmake_minimum_required(VERSION 3.31)

set(CMAKE_MESSAGE_LOG_LEVEL NOTICE)

project(SPRING2)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(ProjectSetup)
include(Toolchain)
include(Compiler)
include(HostTools)
include(Clangd)
include(Vendors)
include(Sources)
include(Targets)
include(DevTools)
include(Library)
include(Install)
include(Tests)
include(LibraryTests)
include(Fuzz)
include(Benchmarks)
