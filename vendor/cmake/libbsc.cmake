cmake_minimum_required(VERSION 3.31)
project(libbsc C CXX)
add_library(libbsc STATIC scripts/libbsc.cpp scripts/libsais.c)
target_include_directories(
    libbsc
    PUBLIC scripts ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
)
target_link_libraries(libbsc PRIVATE spring_memory_budget)
set(SPRING_LIBBSC_FLAG_TEXT "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}")
foreach(
    flag_var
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
