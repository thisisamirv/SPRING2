# Included from the top-level CMakeLists.txt.

# =============================================================================
# Target helper functions
# =============================================================================

set(win_resources "")
if(WIN32)
    set(win_resources "${CMAKE_CURRENT_BINARY_DIR}/generated/spring2.rc")
endif()

# =============================================================================
# Main application target
# =============================================================================

add_executable(spring2 ${source_dir}/main.cpp ${win_resources})

# Shared target configuration helpers.
option(
    SPRING_ENABLE_PRECOMPILED_HEADERS
    "Use precompiled headers to speed up compilation"
    ON
)

set(THREADS_PREFER_PTHREAD_FLAG TRUE)
find_package(Threads REQUIRED)

set(spring_libs
    libdeflate::libdeflate_static
    ZLIB::ZLIB
    libbsc
    pthash
    Threads::Threads
)

function(spring_enable_precompiled_headers_if_requested target_name)
    if(SPRING_ENABLE_PRECOMPILED_HEADERS)
        target_precompile_headers(${target_name} PRIVATE ${source_dir}/pch.h)
    endif()
endfunction()

if(SPRING_ENABLE_PRECOMPILED_HEADERS)
    message(NOTICE "Precompiled headers enabled for faster rebuilds")
endif()

function(spring_apply_common_target_settings target_name)
    # Fail the build on any warning in this target's compilation units.
    # Warnings from third-party headers are only suppressed when those headers
    # are provided via SYSTEM include directories (e.g. vendored targets);
    # any non-SYSTEM third-party header included here is still diagnosed.
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Werror)
    endif()

    # On Windows with MSVC-frontend compilers (MSVC and ClangCL), the default
    # thread stack is 1 MB. libsais recursion can exceed that and fault as
    # 0xC0000005. Raise committed stack to 8 MB for every Spring executable
    # (app + tests), not only spring2.
    if(WIN32 AND MSVC)
        get_target_property(_spring_target_type ${target_name} TYPE)
        if(_spring_target_type STREQUAL "EXECUTABLE")
            target_link_options(${target_name} PRIVATE /STACK:8388608)
        endif()
    endif()
endfunction()

function(spring_link_project_libraries target_name link_scope)
    target_link_libraries(${target_name} ${link_scope} ${spring_libs})
endfunction()

function(spring_add_core_object_library target_name)
    add_library(${target_name} OBJECT ${core_source_files})
    spring_enable_precompiled_headers_if_requested(${target_name})
    target_include_directories(
        ${target_name}
        PRIVATE ${spring_app_include_dirs}
    )
    spring_apply_common_target_settings(${target_name})
    spring_link_project_libraries(${target_name} PRIVATE)
endfunction()

function(spring_link_windows_system_libraries target_name)
    if(WIN32)
        target_link_libraries(${target_name} PRIVATE ws2_32 psapi)
    endif()
endfunction()

# The template-heavy compression dispatch files can exceed the default COFF
# section limit. Use the extended object format without reducing debug info.
if(MSVC)
    set_source_files_properties(
        ${source_dir}/encode/compression_dispatch_encoder.cpp
        PROPERTIES COMPILE_OPTIONS "/bigobj"
    )
elseif(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(
        ${source_dir}/encode/compression_dispatch_encoder.cpp
        ${source_dir}/reorder/compression_dispatch_reorder.cpp
        PROPERTIES COMPILE_OPTIONS "-Wa,-mbig-obj"
    )
endif()

# Production core used by the executable and optional C API library.
spring_add_core_object_library(spring_core)

# Application target.
spring_enable_precompiled_headers_if_requested(spring2)

# Spring headers live in src/, while vendor/scripts/ exposes bundled libraries such
# as libbsc, pthash, and the vendored libdeflate sources.
target_include_directories(spring2 PRIVATE ${spring_app_include_dirs})
spring_apply_common_target_settings(spring2)
target_link_libraries(spring2 PRIVATE spring_core)
spring_link_project_libraries(spring2 PUBLIC)
spring_link_windows_system_libraries(spring2)

if(WIN32)
    # Merge UTF-8 activeCodePage into the linker-embedded app manifest so
    # narrow main() argv uses UTF-8 on Windows 10 1903+ (avoid embedding the
    # same RT_MANIFEST via .rc, which duplicates CMake's /MANIFEST:EMBED).
    if(MSVC)
        target_link_options(
            spring2
            PRIVATE "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/src/spring2.manifest"
        )
    endif()
endif()

# =============================================================================
# Windows runtime DLL bundling
# =============================================================================

# Populated for install/copy even when some CRT pieces are statically linked.
set(SPRING_RUNTIME_DLL_PATHS "")

function(spring_resolve_compiler_dll dll_name out_path)
    get_filename_component(_compiler_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(_candidate "${_compiler_bin_dir}/${dll_name}")
    if(EXISTS "${_candidate}")
        set(${out_path} "${_candidate}" PARENT_SCOPE)
        return()
    endif()

    if(
        CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
        OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
    )
        execute_process(
            COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=${dll_name}
            OUTPUT_VARIABLE _print_path
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(
            _print_path
            AND NOT _print_path STREQUAL dll_name
            AND EXISTS "${_print_path}"
        )
            set(${out_path} "${_print_path}" PARENT_SCOPE)
            return()
        endif()
    endif()

    set(${out_path} "" PARENT_SCOPE)
endfunction()

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    if(SPRING_STATIC_RUNTIMES)
        message(NOTICE "SPRING: linking libgcc/libstdc++ statically")
        # Match the option text: static libgcc/libstdc++, not a fully static
        # binary (-static).
        target_link_options(spring2 PRIVATE -static-libgcc -static-libstdc++)
    else()
        set(_spring_gcc_runtime_dlls
            libstdc++-6.dll
            libgcc_s_seh-1.dll
            libwinpthread-1.dll
        )
        foreach(_dll IN LISTS _spring_gcc_runtime_dlls)
            spring_resolve_compiler_dll("${_dll}" _resolved_dll_path)
            if(_resolved_dll_path)
                list(APPEND SPRING_RUNTIME_DLL_PATHS "${_resolved_dll_path}")
            else()
                message(
                    NOTICE
                    "SPRING: runtime DLL ${_dll} not found for bundling"
                )
            endif()
        endforeach()
    endif()
endif()

list(REMOVE_DUPLICATES SPRING_RUNTIME_DLL_PATHS)

if(WIN32 AND SPRING_RUNTIME_DLL_PATHS)
    add_custom_target(
        copy_runtime_dlls
        ALL
        COMMENT "Copying runtime DLLs next to spring2 executable"
    )
    add_dependencies(copy_runtime_dlls spring2)
    foreach(_src IN LISTS SPRING_RUNTIME_DLL_PATHS)
        get_filename_component(_dll "${_src}" NAME)
        if(EXISTS "${_src}")
            add_custom_command(
                TARGET copy_runtime_dlls
                POST_BUILD
                COMMAND
                    ${CMAKE_COMMAND} -E copy_if_different "${_src}"
                    "$<TARGET_FILE_DIR:spring2>/${_dll}"
            )
        endif()
    endforeach()
endif()
