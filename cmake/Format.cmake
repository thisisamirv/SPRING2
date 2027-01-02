get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
find_program(_git NAMES git REQUIRED)
if(NOT DEFINED CLANG_FORMAT OR CLANG_FORMAT STREQUAL "")
	set(CLANG_FORMAT clang-format)
endif()
find_program(_clang_format NAMES "${CLANG_FORMAT}" REQUIRED)

execute_process(
	COMMAND "${_git}" -c core.quotepath=false ls-files --cached --others
		--exclude-standard -- "*.c" "*.cc" "*.cpp" "*.cxx" "*.mm" "*.h" "*.hh" "*.hpp"
		"*.hxx"
	WORKING_DIRECTORY "${_root}"
	OUTPUT_VARIABLE _files
	RESULT_VARIABLE _git_result
)
if(NOT _git_result STREQUAL "0")
	message(FATAL_ERROR "Could not list source files with git: ${_git_result}")
endif()
if(_files MATCHES "[;\"\r]")
	message(FATAL_ERROR
		"Source file names requiring Git quoting or containing semicolons are not supported"
	)
endif()
string(REPLACE "\n" ";" _files "${_files}")

function(_format_batch)
	if(ARGC EQUAL 0)
		return()
	endif()
	execute_process(
		COMMAND "${_clang_format}" -i --style=file ${ARGN}
		WORKING_DIRECTORY "${_root}"
		RESULT_VARIABLE _format_result
	)
	if(NOT _format_result STREQUAL "0")
		message(FATAL_ERROR "clang-format failed: ${_format_result}")
	endif()
endfunction()

set(_batch)
foreach(_file IN LISTS _files)
	if(NOT _file STREQUAL "" AND EXISTS "${_root}/${_file}")
		list(APPEND _batch "${_file}")
		list(LENGTH _batch _batch_size)
		if(_batch_size EQUAL 32)
			_format_batch(${_batch})
			set(_batch)
		endif()
	endif()
endforeach()
_format_batch(${_batch})
