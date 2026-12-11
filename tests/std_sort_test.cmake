if(NOT DEFINED PROGRAM OR NOT DEFINED SOURCE OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "PROGRAM, SOURCE, and OUTPUT are required")
endif()

execute_process(
    COMMAND "${PROGRAM}" -O2 "${SOURCE}" -o "${OUTPUT}"
    RESULT_VARIABLE compile_result
    OUTPUT_VARIABLE compile_stdout
    ERROR_VARIABLE compile_stderr
)
if(NOT compile_result EQUAL 0)
    message(FATAL_ERROR "std sort example failed to compile:\n${compile_stdout}\n${compile_stderr}")
endif()

execute_process(
    COMMAND "${OUTPUT}"
    TIMEOUT 15
    RESULT_VARIABLE run_result
    OUTPUT_VARIABLE run_stdout
    ERROR_VARIABLE run_stderr
)
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "std sort runtime test failed (exit ${run_result}):\n${run_stdout}\n${run_stderr}")
endif()
