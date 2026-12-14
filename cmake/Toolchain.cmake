# Included from the top-level CMakeLists.txt.

# =============================================================================
# MSVC runtime library (CRT) selection and compiler cache
# =============================================================================

if(MSVC)
    # CMAKE_MSVC_RUNTIME_LIBRARY is also passed as a -D cache argument from
    # bld.bat (conda) and analogous build scripts. The CACHE+FORCE here
    # ensures it also takes effect for local/IDE builds where the -D arg is
    # not provided.
    #
    # ClangCL uses LLVM libomp, which creates OMP worker threads via the raw
    # Win32 CreateThread() API rather than _beginthreadex(). With the static
    # CRT (/MT), the MSVC per-thread runtime state (_tiddata) is not
    # initialised via DllMain(DLL_THREAD_ATTACH) for those worker threads,
    # because static CRT code lives in the EXE rather than a DLL. Clang's
    # C++ exception-handling frames interact with that uninitialised state in
    # a way that causes 0xC0000005 (ACCESS_VIOLATION) crashes inside OMP
    # parallel regions. The dynamic CRT (/MD) avoids this because
    # vcruntime140.dll's DllMain fires DLL_THREAD_ATTACH for every thread,
    # including CreateThread-created worker threads, and fully initialises
    # per-thread state before any user code runs.
    #
    # MSVC uses vcomp.dll for OpenMP, which calls _beginthreadex() and
    # therefore initialises per-thread CRT state correctly even with /MT.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # ClangCL: dynamic CRT (/MD, /MDd).
        # Single-config generators (Ninja): pick from CMAKE_BUILD_TYPE so
        # try_compile probes do not see a config genex that some ClangCL
        # C ABI checks mishandle.
        # Multi-config generators (Visual Studio): must use a genex so Debug
        # configs actually get MultiThreadedDLLDebug.
        if(CMAKE_CONFIGURATION_TYPES)
            set(_spring_clangcl_crt
                "MultiThreadedDLL$<$<CONFIG:Debug>:Debug>"
            )
        elseif(CMAKE_BUILD_TYPE STREQUAL "Debug")
            set(_spring_clangcl_crt "MultiThreadedDLLDebug")
        else()
            set(_spring_clangcl_crt "MultiThreadedDLL")
        endif()
        set(CMAKE_MSVC_RUNTIME_LIBRARY
            "${_spring_clangcl_crt}"
            CACHE STRING
            "MSVC runtime library"
            FORCE
        )
    else()
        # MSVC: static CRT (/MT, /MTd)
        set(CMAKE_MSVC_RUNTIME_LIBRARY
            "MultiThreaded$<$<CONFIG:Debug>:Debug>"
            CACHE STRING
            "MSVC runtime library"
            FORCE
        )
    endif()
endif()

option(
    SPRING_ENABLE_COMPILER_CACHE
    "Use sccache/ccache as compiler launcher when available"
    ON
)
if(SPRING_ENABLE_COMPILER_CACHE)
    if(WIN32)
        find_program(SPRING_COMPILER_CACHE_PROGRAM NAMES sccache)
    else()
        find_program(SPRING_COMPILER_CACHE_PROGRAM NAMES ccache sccache)
    endif()

    if(SPRING_COMPILER_CACHE_PROGRAM)
        message(
            NOTICE
            "Using compiler cache launcher: ${SPRING_COMPILER_CACHE_PROGRAM}"
        )
        set(CMAKE_C_COMPILER_LAUNCHER
            "${SPRING_COMPILER_CACHE_PROGRAM}"
            CACHE STRING
            "C compiler launcher"
            FORCE
        )
        set(CMAKE_CXX_COMPILER_LAUNCHER
            "${SPRING_COMPILER_CACHE_PROGRAM}"
            CACHE STRING
            "CXX compiler launcher"
            FORCE
        )
    else()
        message(
            NOTICE
            "Compiler cache requested, but no sccache/ccache executable was found on PATH."
        )
    endif()
endif()

# The project supports GNU-like and MSVC-compatible C++20 toolchains.

# =============================================================================
# Build type
# =============================================================================

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(NOTICE "Setting build type to 'Release' as none was specified.")
    set(CMAKE_BUILD_TYPE
        "Release"
        CACHE STRING
        "Choose the type of build."
        FORCE
    )
    set_property(
        CACHE CMAKE_BUILD_TYPE
        PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo"
    )
endif()

# =============================================================================
# Platform-specific vendor build options
# =============================================================================

option(LIBRAPIDARCHIVE_WITH_ISAL "Build rapidgzip with Intel ISA-L support" ON)
# Default ISA-L off outside x86_64/AMD64 (and always on Apple): local Linux
# ARM builds previously required a manual -DLIBRAPIDARCHIVE_WITH_ISAL=OFF.
if(
    APPLE
    OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
)
    set(LIBRAPIDARCHIVE_WITH_ISAL OFF CACHE BOOL "" FORCE)
endif()
if(APPLE)
    # Several vendored libs (e.g. libdeflate) unconditionally compile both their
    # arm/ and x86/ CPU-feature-detection sources and rely on #ifdef guards to
    # make the non-matching one an empty translation unit. Apple's ranlib warns
    # "has no symbols" for those empty .o files; this is harmless, so silence it.
    set(CMAKE_C_ARCHIVE_FINISH
        "<CMAKE_RANLIB> -no_warning_for_no_symbols <TARGET>"
    )
    set(CMAKE_CXX_ARCHIVE_FINISH
        "<CMAKE_RANLIB> -no_warning_for_no_symbols <TARGET>"
    )
endif()

# =============================================================================
# Global C++ standard and project-wide settings
# =============================================================================

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(CheckLinkerFlag)
include(CheckIPOSupported)
include(CheckSymbolExists)
include(GNUInstallDirs)
