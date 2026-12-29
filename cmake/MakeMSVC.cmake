if(NOT DEFINED SPRING_MAKE_BUILD_DIR)
	message(FATAL_ERROR "SPRING_MAKE_BUILD_DIR is required")
endif()

set(_args)
set(_forward FALSE)
math(EXPR _last_arg "${CMAKE_ARGC} - 1")
foreach(_index RANGE 0 ${_last_arg})
	set(_arg "${CMAKE_ARGV${_index}}")
	if(_forward)
		if(_arg MATCHES "[;\"%!\r\n]")
			message(FATAL_ERROR
				"Unsupported character in CMake argument: ${_arg}"
			)
		endif()
		list(APPEND _args "${_arg}")
	elseif(_arg STREQUAL "--")
		set(_forward TRUE)
	endif()
endforeach()
if(NOT _forward OR NOT _args)
	message(FATAL_ERROR "A CMake command is required after --")
endif()

set(_compiler "")
set(_cache "${SPRING_MAKE_BUILD_DIR}/CMakeCache.txt")
if(EXISTS "${_cache}")
	file(STRINGS "${_cache}"
		_compiler_line
		REGEX "^CMAKE_CXX_COMPILER:[^=]+="
		LIMIT_COUNT 1
	)
	string(REGEX REPLACE "^[^=]*=" "" _compiler "${_compiler_line}")
	file(TO_CMAKE_PATH "${_compiler}" _compiler)
endif()

get_filename_component(_compiler_name "${_compiler}" NAME)
string(TOLOWER "${_compiler_name}" _compiler_name)
set(_load_msvc FALSE)
if(_compiler_name STREQUAL "cl.exe")
	if("$ENV{INCLUDE}" STREQUAL "" OR "$ENV{LIB}" STREQUAL "")
		set(_load_msvc TRUE)
	endif()
endif()
if(_load_msvc)
	if(NOT
		_compiler
		MATCHES
		"^(.+)/VC/Tools/MSVC/([^/]+)/bin/Host([^/]+)/([^/]+)/[Cc][Ll]\\.[Ee][Xx][Ee]$"
	)
		message(FATAL_ERROR
			"Cannot determine the Visual Studio environment for ${_compiler}. "
			"Run Make from a Visual Studio developer shell."
		)
	endif()
	set(_vsdevcmd "${CMAKE_MATCH_1}/Common7/Tools/VsDevCmd.bat")
	set(_version "${CMAKE_MATCH_2}")
	string(TOLOWER "${CMAKE_MATCH_3}" _host)
	string(TOLOWER "${CMAKE_MATCH_4}" _target)
	if(NOT _version MATCHES "^[0-9]+(\\.[0-9]+)*$")
		message(FATAL_ERROR "Unsupported MSVC toolset version: ${_version}")
	endif()
	if(NOT _host MATCHES "^(x86|x64|arm|arm64)$")
		message(FATAL_ERROR "Unsupported MSVC host architecture: ${_host}")
	endif()
	if(NOT _target MATCHES "^(x86|x64|arm|arm64)$")
		message(FATAL_ERROR "Unsupported MSVC target architecture: ${_target}")
	endif()
	if(_host STREQUAL "x64")
		set(_host amd64)
	endif()
	if(_target STREQUAL "x64")
		set(_target amd64)
	endif()
	if(NOT EXISTS "${_vsdevcmd}")
		message(FATAL_ERROR
			"Visual Studio environment script not found: ${_vsdevcmd}"
		)
	endif()
	foreach(_path IN ITEMS "${_vsdevcmd}" "${CMAKE_COMMAND}")
		if(_path MATCHES "[;%!\r\n]")
			message(FATAL_ERROR "Unsupported shell character in path: ${_path}")
		endif()
		if(_path MATCHES "[&|<>^()]" AND NOT _path MATCHES "[ \t]")
			message(FATAL_ERROR "Unsupported shell character in path: ${_path}")
		endif()
	endforeach()
	foreach(_arg IN LISTS _args)
		if(_arg MATCHES "[&|<>^()]")
			message(FATAL_ERROR
				"Unsupported shell character in CMake argument: ${_arg}"
			)
		endif()
	endforeach()
	execute_process(
		COMMAND "$ENV{ComSpec}" /d /v:off /c call "${_vsdevcmd}" -no_logo
			"-host_arch=${_host}" "-arch=${_target}" "-vcvars_ver=${_version}" >nul &&
			"${CMAKE_COMMAND}" ${_args}
		RESULT_VARIABLE _result
	)
else()
	execute_process(COMMAND "${CMAKE_COMMAND}" ${_args} RESULT_VARIABLE _result)
endif()

if(NOT _result STREQUAL "0")
	message(FATAL_ERROR "CMake command failed: ${_result}")
endif()
