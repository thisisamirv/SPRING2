# Included from the top-level CMakeLists.txt.

# =============================================================================
# Installation
# =============================================================================

# Installation logic for a clean release footprint
if(APPLE)
    set(SPRING_INSTALL_RPATH "@loader_path/../lib")
elseif(UNIX AND NOT WIN32)
    set(SPRING_INSTALL_RPATH "$ORIGIN/../lib")
endif()

if(DEFINED SPRING_INSTALL_RPATH)
    foreach(_target IN ITEMS spring2)
        set_target_properties(
            ${_target}
            PROPERTIES
                BUILD_WITH_INSTALL_RPATH OFF
                INSTALL_RPATH "${SPRING_INSTALL_RPATH}"
        )
    endforeach()
endif()

function(resolve_unix_runtime_library out_path)
    foreach(_candidate IN LISTS ARGN)
        execute_process(
            COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=${_candidate}
            OUTPUT_VARIABLE _resolved
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(
            _resolved
            AND NOT _resolved STREQUAL _candidate
            AND EXISTS "${_resolved}"
        )
            set(${out_path} "${_resolved}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_path} "" PARENT_SCOPE)
endfunction()

# Standalone tarball/AppImage installs may ship compiler GCC DLLs next to
# spring2. Conda/package managers that already depend on those runtimes
# (run_exports) must disable this to avoid clobbering host libs in the prefix.
option(
    SPRING_BUNDLE_RUNTIME_LIBS
    "Install bundled compiler shared runtimes with spring2"
    ON
)

set(INSTALL_TARGETS spring2)
if(TARGET spring2_metadata_openssl)
    list(APPEND INSTALL_TARGETS spring2_metadata_openssl)
endif()
install(
    TARGETS ${INSTALL_TARGETS}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

if(SPRING_BUNDLE_RUNTIME_LIBS)
    if(WIN32)
        foreach(_src IN LISTS SPRING_RUNTIME_DLL_PATHS)
            if(EXISTS "${_src}")
                install(FILES "${_src}" DESTINATION ${CMAKE_INSTALL_BINDIR})
            endif()
        endforeach()
    endif()
endif()
