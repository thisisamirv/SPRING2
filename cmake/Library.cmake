# Included from the top-level CMakeLists.txt.

# =============================================================================
# libspring2: shared library exposing the read-side C API
# =============================================================================
#
# The library bundles the whole SPRING2 core and its vendored dependencies and
# exports only the spring2_* C functions from include/spring2/spring2.h, so
# loading it into another process (Python, R, ...) cannot clash with that
# process's own zlib or libdeflate.

if(NOT SPRING_BUILD_LIBRARY)
    return()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Version of the C API (include/spring2/spring2.h), independent of the SPRING2
# release version. While the major version is 0 every minor version is
# binary-incompatible with the others, so the SONAME carries only the major
# version and the CMake package version check requires the same minor version.
set(SPRING2_API_HEADER "${CMAKE_SOURCE_DIR}/include/spring2/spring2.h")
foreach(_part IN ITEMS MAJOR MINOR PATCH)
    file(
        STRINGS "${SPRING2_API_HEADER}"
        _line
        REGEX "^#define SPRING2_API_VERSION_${_part} [0-9]+$"
    )
    if(NOT _line MATCHES "SPRING2_API_VERSION_${_part} ([0-9]+)$")
        message(
            FATAL_ERROR
            "Unable to read SPRING2_API_VERSION_${_part} from ${SPRING2_API_HEADER}"
        )
    endif()
    set(SPRING2_API_VERSION_${_part} "${CMAKE_MATCH_1}")
endforeach()
set(SPRING2_API_VERSION
    "${SPRING2_API_VERSION_MAJOR}.${SPRING2_API_VERSION_MINOR}.${SPRING2_API_VERSION_PATCH}"
)

add_library(spring2_lib SHARED ${source_dir}/capi/spring2_capi.cpp)
add_library(spring2::spring2 ALIAS spring2_lib)
target_sources(spring2_lib PRIVATE $<TARGET_OBJECTS:spring_core>)
target_link_libraries(spring2_lib PRIVATE spring_platform)

# Hide everything that is not part of the C API. The linker scripts below are
# what actually enforce this for the vendored C code and the C++ core.
set_target_properties(
    spring_core
    spring2_lib
    PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
)
set_target_properties(
    spring2_lib
    PROPERTIES
        OUTPUT_NAME spring2
        EXPORT_NAME spring2
        VERSION "${SPRING2_API_VERSION}"
        SOVERSION "${SPRING2_API_VERSION_MAJOR}"
)

target_compile_definitions(spring2_lib PRIVATE SPRING2_BUILDING_LIBRARY)
target_include_directories(
    spring2_lib
    PRIVATE ${spring_app_include_dirs}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
spring_apply_common_target_settings(spring2_lib)
spring_link_project_libraries(spring2_lib PRIVATE)
spring_link_windows_system_libraries(spring2_lib)

if(APPLE)
    set(_spring2_exports "${CMAKE_SOURCE_DIR}/src/capi/spring2.exports")
    target_link_options(
        spring2_lib
        PRIVATE "LINKER:-exported_symbols_list,${_spring2_exports}"
    )
    set_property(
        TARGET spring2_lib
        APPEND
        PROPERTY LINK_DEPENDS "${_spring2_exports}"
    )
elseif(UNIX)
    set(_spring2_exports "${CMAKE_SOURCE_DIR}/src/capi/spring2.map")
    target_link_options(
        spring2_lib
        PRIVATE
            "LINKER:--version-script=${_spring2_exports}"
            "LINKER:--exclude-libs,ALL"
    )
    set_property(
        TARGET spring2_lib
        APPEND
        PROPERTY LINK_DEPENDS "${_spring2_exports}"
    )
endif()

# Same runtime policy as the executable: no libstdc++/libgcc DLL dependency.
# The library is also loaded by hosts that do not search PATH for dependencies
# (e.g. Python's ctypes), so it additionally links winpthread statically.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND SPRING_STATIC_RUNTIMES)
    target_link_options(spring2_lib PRIVATE -static)
endif()

# =============================================================================
# Install: library, header, CMake package and pkg-config file
# =============================================================================

install(
    TARGETS spring2_lib
    EXPORT spring2Targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(
    FILES ${CMAKE_SOURCE_DIR}/include/spring2/spring2.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/spring2
)

set(SPRING2_CMAKE_INSTALL_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/spring2)
install(
    EXPORT spring2Targets
    NAMESPACE spring2::
    DESTINATION ${SPRING2_CMAKE_INSTALL_DIR}
)
configure_package_config_file(
    ${CMAKE_SOURCE_DIR}/cmake/spring2Config.cmake.in
    ${CMAKE_BINARY_DIR}/spring2Config.cmake
    INSTALL_DESTINATION ${SPRING2_CMAKE_INSTALL_DIR}
)
write_basic_package_version_file(
    ${CMAKE_BINARY_DIR}/spring2ConfigVersion.cmake
    VERSION ${SPRING2_API_VERSION}
    COMPATIBILITY SameMinorVersion
)
install(
    FILES
        ${CMAKE_BINARY_DIR}/spring2Config.cmake
        ${CMAKE_BINARY_DIR}/spring2ConfigVersion.cmake
    DESTINATION ${SPRING2_CMAKE_INSTALL_DIR}
)

# The .pc file locates the install prefix relative to itself (<prefix>/<libdir>/
# pkgconfig), so it stays correct when `cmake --install --prefix` overrides the
# prefix chosen at configure time or the package is relocated.
string(
    REPLACE "/"
    ";"
    _spring2_pc_dir_parts
    "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
)
set(_spring2_pc_ups "")
foreach(_part IN LISTS _spring2_pc_dir_parts)
    list(APPEND _spring2_pc_ups "..")
endforeach()
string(JOIN "/" SPRING2_PC_PREFIX_FROM_PCFILEDIR ${_spring2_pc_ups})
configure_file(
    ${CMAKE_SOURCE_DIR}/cmake/spring2.pc.in
    ${CMAKE_BINARY_DIR}/spring2.pc
    @ONLY
)
install(
    FILES ${CMAKE_BINARY_DIR}/spring2.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
