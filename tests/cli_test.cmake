if(NOT DEFINED PROGRAM OR NOT DEFINED SOURCE OR NOT DEFINED EXPECTED_EXIT)
    message(FATAL_ERROR "PROGRAM, SOURCE, and EXPECTED_EXIT are required")
endif()

execute_process(
    COMMAND "${PROGRAM}" "${SOURCE}"
    RESULT_VARIABLE actual_exit
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)

if(NOT "${actual_exit}" STREQUAL "${EXPECTED_EXIT}")
    message(FATAL_ERROR
        "Expected exit code ${EXPECTED_EXIT}, got ${actual_exit}.\n"
        "stdout:\n${stdout}\n"
        "stderr:\n${stderr}"
    )
endif()

if("${EXPECTED_EXIT}" STREQUAL "1" AND NOT stderr MATCHES "invalid.argon:[0-9]+:[0-9]+: error:")
    message(FATAL_ERROR "Expected a source-positioned diagnostic, got:\n${stderr}")
endif()

# Exit code 2 is shared by missing files and invalid command-line options.
# Only assert a file-open diagnostic when the test argument is a filename.
if("${EXPECTED_EXIT}" STREQUAL "2" AND NOT "${SOURCE}" MATCHES "^-"
   AND NOT stderr MATCHES "cannot open")
    message(FATAL_ERROR "Expected a file-open diagnostic, got:\n${stderr}")
endif()
