if(NOT DEFINED PROGRAM OR NOT DEFINED SOURCE OR NOT DEFINED OUTPUT OR NOT DEFINED STDLIB)
    message(FATAL_ERROR "PROGRAM, SOURCE, OUTPUT, and STDLIB are required")
endif()
execute_process(
    COMMAND "${PROGRAM}" -I "${STDLIB}" "${SOURCE}" -o "${OUTPUT}"
    RESULT_VARIABLE compile_result
    OUTPUT_VARIABLE compile_stdout
    ERROR_VARIABLE compile_stderr
)
if(NOT compile_result EQUAL 0)
    message(FATAL_ERROR "ArgonUI application failed to compile/link:\n${compile_stdout}\n${compile_stderr}")
endif()
execute_process(
    COMMAND "${OUTPUT}"
    RESULT_VARIABLE run_result
    OUTPUT_VARIABLE run_stdout
    ERROR_VARIABLE run_stderr
)
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "ArgonUI application failed at runtime (exit ${run_result}):\n${run_stdout}\n${run_stderr}")
endif()
