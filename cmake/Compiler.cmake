# Included from the top-level CMakeLists.txt.

# =============================================================================
# Compiler frontend and toolchain detection
# =============================================================================

set(SPRING_MSVC_FRONTEND FALSE)
if(
    MSVC
    OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
    OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"
)
    set(SPRING_MSVC_FRONTEND TRUE)
endif()

set(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS FALSE)
if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
    message(NOTICE "Detected compiler: GNU Compiler Collection")
    set(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS TRUE)
elseif("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
    if(SPRING_MSVC_FRONTEND)
        message(
            NOTICE
            "Detected compiler: LLVM Clang with an MSVC-compatible frontend"
        )
    else()
        message(NOTICE "Detected compiler: LLVM Clang or Apple Clang")
        set(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS TRUE)
    endif()
elseif("${CMAKE_CXX_COMPILER_ID}" STREQUAL "MSVC")
    message(NOTICE "Detected compiler: Microsoft Visual C++")
else()
    message(
        FATAL_ERROR
        "Compiler currently not supported by CMake build: ${CMAKE_CXX_COMPILER_ID}"
    )
endif()

# =============================================================================
# Linker selection
# =============================================================================

option(
    SPRING_ENABLE_FAST_LINKER
    "Use a faster linker when supported (mold/lld)"
    ON
)
if(SPRING_ENABLE_FAST_LINKER)
    set(SPRING_FAST_LINKER_FLAG "")

    if(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS AND NOT APPLE AND NOT WIN32)
        find_program(SPRING_MOLD_PROGRAM NAMES mold ld.mold)
        if(SPRING_MOLD_PROGRAM)
            check_linker_flag(CXX "-fuse-ld=mold" SPRING_LINKER_SUPPORTS_MOLD)
            if(SPRING_LINKER_SUPPORTS_MOLD)
                set(SPRING_FAST_LINKER_FLAG "-fuse-ld=mold")
            endif()
        endif()
    endif()

    if(
        SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS
        AND NOT APPLE
        AND NOT WIN32
        AND NOT SPRING_FAST_LINKER_FLAG
    )
        find_program(SPRING_LLD_PROGRAM NAMES ld.lld lld)
        if(SPRING_LLD_PROGRAM)
            check_linker_flag(CXX "-fuse-ld=lld" SPRING_LINKER_SUPPORTS_LLD)
            if(SPRING_LINKER_SUPPORTS_LLD)
                set(SPRING_FAST_LINKER_FLAG "-fuse-ld=lld")
            endif()
        endif()
    endif()

    if(SPRING_FAST_LINKER_FLAG)
        message(NOTICE "Using faster linker flag: ${SPRING_FAST_LINKER_FLAG}")
        add_link_options("${SPRING_FAST_LINKER_FLAG}")
    else()
        message(
            NOTICE
            "Fast linker requested, but no supported linker flag was detected."
        )
    endif()
endif()

# =============================================================================
# Interprocedural optimization (LTO)
# =============================================================================

option(SPRING_ENABLE_IPO "Enable Interprocedural Optimization if supported" ON)

if(
    NOT WIN32
    AND SPRING_ENABLE_IPO
    AND NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION
)
    check_ipo_supported(RESULT result)
    if(result)
        message(NOTICE "Support for Interprocedural Optimization detected.")
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()

# =============================================================================
# Optimization and compiler flags
# =============================================================================

# Native tuning is optional; portability mode targets SSE4.2 + POPCNT so
# std::bitset::count() and explicit limb popcounts use the hardware instruction
# while remaining widely deployable on post-~2008 x86_64 hosts.
option(spring_optimize_for_native "Build with -march=native" OFF)
option(
    spring_optimize_for_portability
    "Build with -msse4.2 -mpopcnt (portable x86_64 with hardware popcount)"
    ON
)
if(spring_optimize_for_portability AND spring_optimize_for_native)
    message(
        WARNING
        "Both spring_optimize_for_portability and spring_optimize_for_native are ON; "
        "using portability (-msse4.2 -mpopcnt). Set -Dspring_optimize_for_portability=OFF to enable -march=native."
    )
endif()

set(SPRING_X86_FAMILY FALSE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i[3-6]86)$")
    set(SPRING_X86_FAMILY TRUE)
endif()

message(NOTICE "Setting compiler flags")
# Do not put -O3 into CMAKE_<LANG>_FLAGS: config-specific flags already supply
# -O3/-O2/-Os for Release-like builds, and a global -O3 would force-optimize
# Debug (where CMAKE_CXX_FLAGS_DEBUG is typically only -g).
if(NOT SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS)
    message(
        NOTICE
        "Skipping GNU-style architecture/aliasing flags for the current compiler frontend"
    )
endif()
if(spring_optimize_for_portability)
    if(SPRING_X86_FAMILY)
        if(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS)
            # SSE4.2 + explicit popcnt: bitset::count and hamming helpers.
            set(FLAGS "${FLAGS} -msse4.2 -mpopcnt")
        else()
            # MSVC/Clang-CL x64 STL bitset::count already uses hardware POPCNT;
            # no extra ISA flag required for the portable popcount path.
            message(
                NOTICE
                "spring_optimize_for_portability: MSVC-compatible x64 uses STL POPCNT by default"
            )
        endif()
    else()
        message(
            NOTICE
            "spring_optimize_for_portability requested on non-x86 target ${CMAKE_SYSTEM_PROCESSOR}; skipping -msse4.2 -mpopcnt"
        )
    endif()
elseif(spring_optimize_for_native)
    if(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS)
        set(FLAGS "${FLAGS} -march=native")
    else()
        message(
            NOTICE
            "spring_optimize_for_native is not currently mapped for the MSVC-compatible frontend; leaving architecture selection to the generator/toolchain"
        )
    endif()
endif()
if(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS AND NOT APPLE)
    # Omitting the frame pointer is skipped on Apple platforms: Apple's
    # compact-unwind "frameless" stepper has been observed to crash inside
    # libunwind.dylib while walking the stack for a thrown C++ exception on
    # frame-pointer-less code, turning a caught std::runtime_error into a
    # SIGSEGV instead of a clean error message.
    set(FLAGS "${FLAGS} -fomit-frame-pointer")
endif()
if(SPRING_COMPILER_SUPPORTS_GNU_STYLE_FLAGS)
    set(FLAGS "${FLAGS} -fstrict-aliasing")
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${FLAGS}")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${FLAGS}")
