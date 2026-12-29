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

add_executable(spring2 ${source_dir}/app/main.cpp ${win_resources})

if(APPLE)
    enable_language(OBJCXX)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_path(SPRING_CURL_INCLUDE_DIR curl/curl.h REQUIRED)
    find_package(OpenSSL 3 REQUIRED)
    add_library(
        spring2_metadata_openssl
        MODULE
        "${source_dir}/archive/inspection/metadata_http.cpp"
    )
    set_target_properties(spring2_metadata_openssl PROPERTIES PREFIX "")
    target_compile_features(spring2_metadata_openssl PRIVATE cxx_std_20)
    target_compile_definitions(
        spring2_metadata_openssl
        PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT SPRING_METADATA_OPENSSL_MODULE
    )
    target_include_directories(
        spring2_metadata_openssl
        SYSTEM
        PRIVATE "${CMAKE_SOURCE_DIR}/vendor/scripts"
    )
    target_link_libraries(
        spring2_metadata_openssl
        PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads
    )
endif()

function(spring_enable_sra_metadata target_name)
    target_sources(
        ${target_name}
        PRIVATE ${source_dir}/archive/inspection/sra_metadata.cpp
    )
    if(WIN32)
        target_sources(
            ${target_name}
            PRIVATE "${source_dir}/archive/inspection/metadata_http.cpp"
        )
        target_compile_definitions(${target_name} PRIVATE _WIN32_WINNT=0x0A00)
        target_link_libraries(${target_name} PRIVATE winhttp)
    elseif(APPLE)
        target_sources(
            ${target_name}
            PRIVATE "${source_dir}/archive/inspection/metadata_http.cpp"
        )
        set_source_files_properties(
            "${source_dir}/archive/inspection/metadata_http.cpp"
            PROPERTIES LANGUAGE OBJCXX
        )
        target_compile_options(
            ${target_name}
            PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
        )
        set_target_properties(
            ${target_name}
            PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED YES
        )
        target_link_libraries(
            ${target_name}
            PRIVATE "-framework Foundation" objc
        )
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(
            ${target_name}
            PRIVATE "${source_dir}/archive/inspection/metadata_http.cpp"
        )
        target_include_directories(
            ${target_name}
            SYSTEM
            PRIVATE "${SPRING_CURL_INCLUDE_DIR}"
        )
        target_compile_definitions(
            ${target_name}
            PRIVATE SPRING_METADATA_INSTALL_LIBDIR="${CMAKE_INSTALL_LIBDIR}"
        )
        target_link_libraries(${target_name} PRIVATE ${CMAKE_DL_LIBS})
        add_dependencies(${target_name} spring2_metadata_openssl)
    else()
        message(FATAL_ERROR "No SRA metadata HTTP backend for this platform")
    endif()
endfunction()

# Shared target configuration helpers.
option(
    SPRING_ENABLE_PRECOMPILED_HEADERS
    "Use precompiled headers to speed up compilation"
    ON
)

set(THREADS_PREFER_PTHREAD_FLAG TRUE)
set(spring_libs
    spring_memory_budget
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

add_library(spring_platform STATIC ${source_dir}/common/platform.cpp)
set_target_properties(spring_platform PROPERTIES POSITION_INDEPENDENT_CODE ON)
spring_apply_common_target_settings(spring_platform)

function(spring_add_core_object_library target_name)
    add_library(${target_name} OBJECT ${core_source_files})
    spring_enable_precompiled_headers_if_requested(${target_name})
    target_include_directories(
        ${target_name}
        PRIVATE ${spring_app_include_dirs}
    )
    spring_apply_common_target_settings(${target_name})
    target_link_libraries(${target_name} PUBLIC spring_platform)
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
        ${source_dir}/reorder/compression_dispatch_reorder.cpp
        PROPERTIES COMPILE_OPTIONS "/bigobj"
    )
elseif(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(
        ${source_dir}/encode/compression_dispatch_encoder.cpp
        ${source_dir}/reorder/compression_dispatch_reorder.cpp
        PROPERTIES COMPILE_OPTIONS "-Wa,-mbig-obj"
    )
endif()

# Replacement global operator new/delete: linking this target routes an
# executable's C++ heap through the tracked allocator.
add_library(
    spring_allocation_operators
    OBJECT
    ${source_dir}/resource/memory_budget_operators.cpp
)
spring_apply_common_target_settings(spring_allocation_operators)
target_link_libraries(spring_allocation_operators PUBLIC spring_memory_budget)
# LTO would inline the operators into their callers, where the compiler may
# assume nothing precedes a new'ed object and miscompile the header reads.
set_target_properties(
    spring_allocation_operators
    PROPERTIES INTERPROCEDURAL_OPTIMIZATION FALSE
)
if(NOT MSVC)
    target_compile_options(spring_allocation_operators PRIVATE -fno-lto)
endif()
# A C++ runtime DLL keeps its own operator new/delete on Windows, so memory
# crossing the DLL boundary would corrupt the heap.
if(MINGW)
    target_link_options(
        spring_allocation_operators
        INTERFACE -static-libgcc -static-libstdc++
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
target_link_libraries(spring2 PRIVATE spring_core spring_allocation_operators)
spring_link_project_libraries(spring2 PUBLIC)
spring_link_windows_system_libraries(spring2)
spring_enable_sra_metadata(spring2)

if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs
        RESULT_VARIABLE spring_gcc_specs_result
        OUTPUT_VARIABLE spring_gcc_specs
        ERROR_VARIABLE spring_gcc_specs_error
    )
    if(NOT "${spring_gcc_specs_result}" STREQUAL "0")
        message(
            FATAL_ERROR
            "Unable to inspect MinGW GCC linker specs: ${spring_gcc_specs_error}"
        )
    endif()

    set(spring_default_manifest_spec "%:if-exists(default-manifest.o%s)")
    string(
        FIND "${spring_gcc_specs}"
        "${spring_default_manifest_spec}"
        spring_default_manifest_spec_index
    )
    if(NOT spring_default_manifest_spec_index EQUAL -1)
        string(FIND "${spring_gcc_specs}" "*endfile:" spring_endfile_start)
        if(spring_endfile_start EQUAL -1)
            message(FATAL_ERROR "MinGW GCC specs have no *endfile: section")
        endif()

        string(LENGTH "*endfile:" spring_endfile_header_length)
        math(
            EXPR spring_endfile_body_start
            "${spring_endfile_start} + ${spring_endfile_header_length}"
        )
        string(
            SUBSTRING "${spring_gcc_specs}"
            ${spring_endfile_body_start}
            -1
            spring_endfile_tail
        )
        string(FIND "${spring_endfile_tail}" "\n*" spring_next_spec_start)
        if(spring_next_spec_start EQUAL -1)
            set(spring_endfile_body "${spring_endfile_tail}")
        else()
            string(
                SUBSTRING "${spring_endfile_tail}"
                0
                ${spring_next_spec_start}
                spring_endfile_body
            )
        endif()
        string(
            FIND "${spring_endfile_body}"
            "${spring_default_manifest_spec}"
            spring_default_manifest_endfile_index
        )
        if(spring_default_manifest_endfile_index EQUAL -1)
            message(
                FATAL_ERROR
                "MinGW GCC injects default-manifest.o outside its *endfile spec"
            )
        endif()
        string(
            REPLACE "${spring_default_manifest_spec}"
            ""
            spring_endfile_body
            "${spring_endfile_body}"
        )

        set(spring2_mingw_specs
            "${CMAKE_CURRENT_BINARY_DIR}/generated/spring2-mingw.specs"
        )
        file(WRITE "${spring2_mingw_specs}" "*endfile:${spring_endfile_body}\n")
        # Some MinGW GCC toolchains inject default-manifest.o from *endfile.
        # Drop only that token because spring2.rc embeds the app manifest.
        target_link_options(spring2 PRIVATE "-specs=${spring2_mingw_specs}")
    endif()
endif()

if(WIN32)
    # Merge UTF-8 activeCodePage into the embedded app manifest so narrow
    # main() argv uses UTF-8 on Windows 10 1903+. Listing it as a source lets
    # CMake merge it for incremental (Debug) and full links alike.
    if(MSVC)
        target_sources(
            spring2
            PRIVATE ${CMAKE_SOURCE_DIR}/resources/windows/spring2.manifest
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
