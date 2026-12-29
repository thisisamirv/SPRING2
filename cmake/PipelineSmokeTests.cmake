file(MAKE_DIRECTORY "${WORK_DIR}")
set(archive "${WORK_DIR}/archive.sp")
set(output "${WORK_DIR}/output")
set(error "${WORK_DIR}/stderr")
set(fastq "${ASSET_DIR}/fixture_4.fastq")
set(fasta "${ASSET_DIR}/fixture_2.fasta")

function(run_spring input expected)
    execute_process(
        COMMAND "${SPRING_BINARY}" ${ARGN}
        INPUT_FILE "${input}"
        OUTPUT_FILE "${output}"
        ERROR_FILE "${error}"
        RESULT_VARIABLE status
    )
    if(expected STREQUAL "success" AND NOT status STREQUAL "0")
        file(READ "${error}" diagnostics)
        message(
            FATAL_ERROR
            "Command failed (${status}): ${ARGN}\n${diagnostics}"
        )
    elseif(expected STREQUAL "failure" AND status STREQUAL "0")
        message(FATAL_ERROR "Command unexpectedly succeeded: ${ARGN}")
    endif()
endfunction()

function(assert_empty_output)
    file(SIZE "${output}" output_size)
    if(NOT output_size EQUAL 0)
        message(FATAL_ERROR "Failure wrote ${output_size} bytes to stdout")
    endif()
endfunction()

function(assert_output_matches expected)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E compare_files "${output}" "${expected}"
        RESULT_VARIABLE difference
    )
    if(NOT difference EQUAL 0)
        message(FATAL_ERROR "Pipeline output differs from ${expected}")
    endif()
endfunction()

# Both ends use standard streams, including gzip sniffing and audit logging.
foreach(fixture IN ITEMS "5.fastq" "3.fasta")
    if(fixture STREQUAL "5.fastq")
        set(expected "${fastq}")
    else()
        set(expected "${fasta}")
    endif()
    run_spring("${ASSET_DIR}/fixture_${fixture}.gz" success
        -c -R1 - -o - -a -v debug -t 1 -w "${WORK_DIR}"
    )
    file(COPY_FILE "${output}" "${archive}")
    run_spring("${archive}" success -d -i - -o - -a -v debug -t 1)
    assert_output_matches("${expected}")
endforeach()

# Exercise stdin to a named file and a named input to stdout separately.
file(REMOVE "${archive}")
run_spring("${fastq}" success -c -R1 - -o "${archive}" -t 1 -w "${WORK_DIR}")
assert_empty_output()
run_spring("${fastq}" success -d -i "${archive}" -o - -t 1)
assert_output_matches("${fastq}")
run_spring("${fastq}" success -c -R1 "${fastq}" -o - -t 1)
file(COPY_FILE "${output}" "${archive}")
run_spring("${archive}" success -d -i - -o - -t 1)
assert_output_matches("${fastq}")
run_spring("${archive}" success -d -i - -o "${WORK_DIR}/restored" -t 1)
assert_empty_output()
execute_process(
    COMMAND
        "${CMAKE_COMMAND}" -E compare_files "${WORK_DIR}/restored" "${fastq}"
    RESULT_VARIABLE difference
)
if(NOT difference EQUAL 0)
    message(FATAL_ERROR "Named output differs after stdin decompression")
endif()

run_spring("${fastq}" failure -c -R1 - -t 1)
assert_empty_output()
run_spring("${fastq}" failure -c -R1 - -R2 - -o - -t 1)
assert_empty_output()
run_spring("${fastq}" failure -d -i "${archive}" -o - "${WORK_DIR}/other")
assert_empty_output()
run_spring("${fastq}" failure -d -i - -o - -t 1)
assert_empty_output()
run_spring("${archive}" failure -c -R1 - -o - -w "${WORK_DIR}" -t 1)
assert_empty_output()
run_spring("${fastq}" failure -c -R1 - -o - --unknown-option)
assert_empty_output()
run_spring("${archive}" failure --update -i - -o "${WORK_DIR}/update.sp")
run_spring("${archive}" failure --preview -i -)

# A single stdin lane is valid in a paired archive, but stdout is ambiguous.
file(REMOVE "${archive}")
run_spring("${ASSET_DIR}/fixture_8.fastq" success
    -c -R1 "${fastq}" -R2 - -o "${archive}" -t 1
)
run_spring("${fastq}" success -d -i "${archive}"
    -o "${WORK_DIR}/read1" "${WORK_DIR}/read2" -t 1
)
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E compare_files "${WORK_DIR}/read1" "${fastq}"
    RESULT_VARIABLE difference
)
if(NOT difference EQUAL 0)
    message(FATAL_ERROR "Paired R1 differs after stdin compression")
endif()
execute_process(
    COMMAND
        "${CMAKE_COMMAND}" -E compare_files "${WORK_DIR}/read2"
        "${ASSET_DIR}/fixture_8.fastq"
    RESULT_VARIABLE difference
)
if(NOT difference EQUAL 0)
    message(FATAL_ERROR "Paired R2 differs after stdin compression")
endif()
run_spring("${fastq}" failure -d -i "${archive}" -o - -t 1)
assert_empty_output()
file(READ "${error}" diagnostics)
if(NOT diagnostics MATCHES "paired-end")
    message(FATAL_ERROR "Expected paired-end rejection: ${diagnostics}")
endif()

file(REMOVE "${archive}")
run_spring("${fastq}" success -c -R1 "${fastq}"
    -R2 "${ASSET_DIR}/fixture_8.fastq" -R3 "${fastq}" -o "${archive}" -t 1
)
run_spring("${fastq}" failure -d -i "${archive}" -o - -t 1)
assert_empty_output()
file(READ "${error}" diagnostics)
if(NOT diagnostics MATCHES "grouped")
    message(FATAL_ERROR "Expected grouped rejection: ${diagnostics}")
endif()

file(GLOB leftover_workspaces "${WORK_DIR}/.spring2-pipe-*")
if(leftover_workspaces)
    message(
        FATAL_ERROR
        "Pipeline workspaces were not cleaned: ${leftover_workspaces}"
    )
endif()
