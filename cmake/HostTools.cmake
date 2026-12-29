# Included from the top-level CMakeLists.txt.

# =============================================================================
# Path variables
# =============================================================================

set(source_dir ${CMAKE_SOURCE_DIR}/src)
set(vendor_dir ${CMAKE_SOURCE_DIR}/vendor)
set(build_vendor_dir ${vendor_dir})
set(include_dir ${CMAKE_SOURCE_DIR}/src)
set(tools_dir ${CMAKE_SOURCE_DIR}/tools)

# =============================================================================
# Host tools: Ninja
# =============================================================================

if(CMAKE_GENERATOR MATCHES "^Ninja")
    set(SPRING_VENDORED_NINJA_EXECUTABLE "")
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
            set(SPRING_VENDORED_NINJA_EXECUTABLE
                "${tools_dir}/ninja/winarm64/ninja.exe"
            )
        else()
            set(SPRING_VENDORED_NINJA_EXECUTABLE
                "${tools_dir}/ninja/win/ninja.exe"
            )
        endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        set(SPRING_VENDORED_NINJA_EXECUTABLE
            "${tools_dir}/ninja/mac/ninja"
        )
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
            set(SPRING_VENDORED_NINJA_EXECUTABLE
                "${tools_dir}/ninja/linux-aarch64/ninja"
            )
        else()
            set(SPRING_VENDORED_NINJA_EXECUTABLE
                "${tools_dir}/ninja/linux/ninja"
            )
        endif()
    endif()

    if(CMAKE_MAKE_PROGRAM)
        if(NOT EXISTS "${CMAKE_MAKE_PROGRAM}")
            message(
                FATAL_ERROR
                "CMAKE_MAKE_PROGRAM does not exist: ${CMAKE_MAKE_PROGRAM}"
            )
        endif()
        file(
            REAL_PATH "${CMAKE_MAKE_PROGRAM}"
            SPRING_CONFIGURED_NINJA_EXECUTABLE_REAL
        )
        set(CMAKE_MAKE_PROGRAM
            "${SPRING_CONFIGURED_NINJA_EXECUTABLE_REAL}"
            CACHE FILEPATH
            "Ninja executable used by CMake"
            FORCE
        )
        message(NOTICE "Using configured Ninja: ${CMAKE_MAKE_PROGRAM}")
    elseif(
        SPRING_VENDORED_NINJA_EXECUTABLE
        AND EXISTS "${SPRING_VENDORED_NINJA_EXECUTABLE}"
    )
        file(
            REAL_PATH "${SPRING_VENDORED_NINJA_EXECUTABLE}"
            SPRING_NINJA_EXECUTABLE_REAL
        )
        set(CMAKE_MAKE_PROGRAM
            "${SPRING_NINJA_EXECUTABLE_REAL}"
            CACHE FILEPATH
            "Ninja executable used by CMake"
            FORCE
        )
        message(NOTICE "Using vendored Ninja: ${CMAKE_MAKE_PROGRAM}")
    endif()
endif()
