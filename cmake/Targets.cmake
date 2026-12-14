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

add_executable(
    spring2
    ${source_dir}/main.cpp
    ${core_source_files}
    ${win_resources}
)

# Shared target configuration helpers.
option(
    SPRING_ENABLE_PRECOMPILED_HEADERS
    "Use precompiled headers to speed up compilation"
    ON
)

set(spring_libs
    libdeflate::libdeflate_static
    libzstd_static
    ZLIB::ZLIB
    libbsc
    pthash
    rapidgzip::rapidgzip
    archive_static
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
    if(WIN32)
        target_compile_definitions(${target_name} PRIVATE LIBARCHIVE_STATIC)
    endif()

    # Fail the build on any warning in this target's compilation units.
    # Warnings from third-party headers are only suppressed when those headers
    # are provided via SYSTEM include directories (e.g. vendored targets);
    # any non-SYSTEM third-party header included here is still diagnosed.
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Werror)
    endif()

    if(SPRING_OPENMP_INCLUDE_DIRS)
        target_include_directories(
            ${target_name}
            SYSTEM
            PRIVATE ${SPRING_OPENMP_INCLUDE_DIRS}
        )
    endif()

    # On Windows with MSVC-frontend compilers (MSVC and ClangCL), the default
    # thread stack is 1 MB. libsais recursion under /Od can exceed that and
    # fault as 0xC0000005. Raise committed stack to 8 MB for every Spring
    # executable (app + tests), not only spring2.
    if(WIN32 AND MSVC)
        get_target_property(_spring_target_type ${target_name} TYPE)
        if(_spring_target_type STREQUAL "EXECUTABLE")
            target_link_options(${target_name} PRIVATE /STACK:8388608)
        endif()
    endif()
endfunction()

function(spring_link_project_libraries target_name link_scope)
    target_link_libraries(${target_name} ${link_scope} ${spring_libs})
    if(TARGET OpenMP::OpenMP_CXX)
        target_link_libraries(${target_name} ${link_scope} OpenMP::OpenMP_CXX)
    endif()
endfunction()

function(spring_link_windows_system_libraries target_name)
    if(WIN32)
        target_link_libraries(${target_name} PRIVATE ws2_32 psapi)
    endif()
endfunction()

# compression_dispatch_encoder.cpp instantiates encoder_main<> for 24 bitset
# sizes; each instantiation now includes substantial inline disk-spill logic.
# On MSVC/ClangCL the resulting object file can exceed the default COFF section
# limit - raise it with /bigobj.
if(MSVC)
    set_source_files_properties(
        ${source_dir}/encode/compression_dispatch_encoder.cpp
        PROPERTIES COMPILE_OPTIONS "/bigobj"
    )
endif()

# Application target.
spring_enable_precompiled_headers_if_requested(spring2)

# Spring headers live in src/, while vendor/ exposes bundled libraries such
# as BBHash, libbsc, id_compression, and the vendored libdeflate sources.
target_include_directories(spring2 PRIVATE ${spring_app_include_dirs})
target_include_directories(spring2 SYSTEM PRIVATE ${LIBARCHIVE_DIR}/libarchive)
spring_apply_common_target_settings(spring2)
spring_link_project_libraries(spring2 PUBLIC)
spring_link_windows_system_libraries(spring2)

if(WIN32)
    # Merge UTF-8 activeCodePage into the linker-embedded app manifest so
    # narrow main() argv uses UTF-8 on Windows 10 1903+ (avoid embedding the
    # same RT_MANIFEST via .rc, which duplicates CMake's /MANIFEST:EMBED).
    if(MSVC)
        target_link_options(
            spring2
            PRIVATE
            "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/src/spring2.manifest"
        )
    endif()
endif()

# =============================================================================
# Windows runtime DLL bundling
# =============================================================================

# Populated for install/copy even when some CRT pieces are statically linked.
# OpenMP is often still a DLL on MinGW/ClangCL and must ship next to spring2.
set(SPRING_RUNTIME_DLL_PATHS "")

function(spring_library_implies_shared_dll lib_path out_var)
    if(
        lib_path MATCHES "\\.dll(\\.a)?$"
        OR lib_path MATCHES "\\.so(\\.[0-9]+)*$"
        OR lib_path MATCHES "\\.dylib$"
    )
        set(${out_var} TRUE PARENT_SCOPE)
    else()
        set(${out_var} FALSE PARENT_SCOPE)
    endif()
endfunction()

function(spring_resolve_compiler_dll dll_name out_path)
    get_filename_component(_compiler_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(_candidate "${_compiler_bin_dir}/${dll_name}")
    if(EXISTS "${_candidate}")
        set(${out_path} "${_candidate}" PARENT_SCOPE)
        return()
    endif()

    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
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

function(spring_resolve_openmp_runtime_dll out_path)
    set(_openmp_candidates libgomp-1.dll libgomp.dll libomp.dll libomp-1.dll)

    if(DEFINED OpenMP_CXX_LIB_NAMES)
        foreach(_omp_name IN LISTS OpenMP_CXX_LIB_NAMES)
            list(APPEND _openmp_candidates "lib${_omp_name}-1.dll")
            list(APPEND _openmp_candidates "lib${_omp_name}.dll")
            list(APPEND _openmp_candidates "${_omp_name}.dll")
        endforeach()
    endif()
    list(REMOVE_DUPLICATES _openmp_candidates)

    # Prefer locating the DLL beside a known OpenMP link library.
    set(_omp_lib_hints "")
    if(DEFINED SPRING_OPENMP_MANUAL_LIBRARY AND SPRING_OPENMP_MANUAL_LIBRARY)
        list(APPEND _omp_lib_hints "${SPRING_OPENMP_MANUAL_LIBRARY}")
    endif()
    if(DEFINED OpenMP_CXX_LIBRARIES)
        list(APPEND _omp_lib_hints ${OpenMP_CXX_LIBRARIES})
    endif()
    if(DEFINED OpenMP_omp_LIBRARY)
        list(APPEND _omp_lib_hints "${OpenMP_omp_LIBRARY}")
    endif()
    if(DEFINED OpenMP_gomp_LIBRARY)
        list(APPEND _omp_lib_hints "${OpenMP_gomp_LIBRARY}")
    endif()

    foreach(_hint IN LISTS _omp_lib_hints)
        if(NOT _hint OR NOT EXISTS "${_hint}")
            continue()
        endif()
        spring_library_implies_shared_dll("${_hint}" _hint_shared)
        if(NOT _hint_shared AND NOT _hint MATCHES "\\.lib$")
            # Static .a with no DLL dependency.
            continue()
        endif()
        get_filename_component(_hint_dir "${_hint}" DIRECTORY)
        foreach(_cand IN LISTS _openmp_candidates)
            foreach(_subdir IN ITEMS "" "/../bin" "/bin")
                set(_cand_path "${_hint_dir}${_subdir}/${_cand}")
                if(EXISTS "${_cand_path}")
                    file(REAL_PATH "${_cand_path}" _cand_real)
                    set(${out_path} "${_cand_real}" PARENT_SCOPE)
                    return()
                endif()
            endforeach()
        endforeach()
    endforeach()

    foreach(_candidate IN LISTS _openmp_candidates)
        spring_resolve_compiler_dll("${_candidate}" _resolved)
        if(_resolved)
            set(${out_path} "${_resolved}" PARENT_SCOPE)
            return()
        endif()
    endforeach()

    set(${out_path} "" PARENT_SCOPE)
endfunction()

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    if(SPRING_STATIC_RUNTIMES)
        message(NOTICE "SPRING: linking libgcc/libstdc++ statically")
        # Match the option text: static libgcc/libstdc++, not a fully static
        # binary (-static). OpenMP may still be a DLL on shared MinGW toolchains;
        # that DLL is resolved and bundled below when present.
        target_link_options(
            spring2
            PRIVATE
            -static-libgcc
            -static-libstdc++
        )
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
                message(NOTICE "SPRING: runtime DLL ${_dll} not found for bundling")
            endif()
        endforeach()
    endif()
endif()

if(WIN32 AND NOT SPRING_DISABLE_OPENMP)
    # Detect whether OpenMP was linked as a static archive (.a) or needs a DLL.
    set(_spring_openmp_needs_dll FALSE)
    set(_spring_openmp_link_libs "")
    if(DEFINED SPRING_OPENMP_MANUAL_LIBRARY AND SPRING_OPENMP_MANUAL_LIBRARY)
        list(APPEND _spring_openmp_link_libs "${SPRING_OPENMP_MANUAL_LIBRARY}")
    endif()
    if(DEFINED OpenMP_gomp_LIBRARY)
        list(APPEND _spring_openmp_link_libs "${OpenMP_gomp_LIBRARY}")
    endif()
    if(DEFINED OpenMP_omp_LIBRARY)
        list(APPEND _spring_openmp_link_libs "${OpenMP_omp_LIBRARY}")
    endif()
    if(DEFINED OpenMP_CXX_LIBRARIES)
        list(APPEND _spring_openmp_link_libs ${OpenMP_CXX_LIBRARIES})
    endif()

    if(_spring_openmp_link_libs)
        foreach(_omp_lib IN LISTS _spring_openmp_link_libs)
            spring_library_implies_shared_dll("${_omp_lib}" _omp_shared)
            if(_omp_shared OR _omp_lib MATCHES "\\.lib$")
                set(_spring_openmp_needs_dll TRUE)
                break()
            endif()
        endforeach()
    else()
        # No library metadata (unusual); try to find a DLL anyway for bundling.
        set(_spring_openmp_needs_dll TRUE)
    endif()

    if(_spring_openmp_needs_dll)
        spring_resolve_openmp_runtime_dll(_resolved_openmp_runtime)
        if(_resolved_openmp_runtime)
            list(APPEND SPRING_RUNTIME_DLL_PATHS "${_resolved_openmp_runtime}")
            message(NOTICE "SPRING: bundling OpenMP runtime ${_resolved_openmp_runtime}")
        else()
            message(
                WARNING
                "SPRING: OpenMP appears to require a shared runtime DLL, but none was found for bundling"
            )
        endif()
    else()
        message(NOTICE "SPRING: OpenMP linked as a static archive; no OpenMP DLL to bundle")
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
