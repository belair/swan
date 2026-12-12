cmake_minimum_required(VERSION 3.16)
project(Swan VERSION 0.1.0 LANGUAGES C CXX)

find_program(LLVM_CONFIG_EXECUTABLE NAMES llvm-config llvm-config-20 llvm-config-19 llvm-config-18 llvm-config-17 llvm-config-16 llvm-config-15 llvm-config-14)
if(NOT LLVM_CONFIG_EXECUTABLE)
    message(FATAL_ERROR "LLVM development tools are required (install llvm-dev).")
endif()
execute_process(
    COMMAND ${LLVM_CONFIG_EXECUTABLE} --cmakedir
    OUTPUT_VARIABLE LLVM_CMAKE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE LLVM_CONFIG_RESULT
)
if(NOT LLVM_CONFIG_RESULT EQUAL 0)
    message(FATAL_ERROR "Could not locate LLVM CMake package using llvm-config.")
endif()
find_package(LLVM CONFIG REQUIRED PATHS "${LLVM_CMAKE_DIR}" NO_DEFAULT_PATH)
add_definitions(${LLVM_DEFINITIONS})
llvm_map_components_to_libnames(SWAN_LLVM_LIBS Core Support Analysis Passes native)

# The compiler implementation is C++17. Use the host toolchain to build swanc;
# Swan source compilation will use LLVM APIs directly, not a compiler driver.

message(STATUS "Swan version: ${PROJECT_VERSION}")
message(STATUS "Swan host C compiler: ${CMAKE_C_COMPILER}")
message(STATUS "Swan host C++ compiler: ${CMAKE_CXX_COMPILER}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
find_package(Threads REQUIRED)

enable_testing()

add_library(swan_runtime STATIC runtime/src/memory.cpp runtime/Runtime.cpp)
target_include_directories(swan_runtime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/runtime/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(swan_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(swan_runtime PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(swan_runtime PUBLIC Threads::Threads)
install(DIRECTORY runtime/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

add_library(swan_ui_runtime runtime/src/ui.cpp runtime/src/ui_animation.cpp)
target_include_directories(swan_ui_runtime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/runtime/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(swan_ui_runtime PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(swan_ui_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(swan_ui_runtime_tests tests/runtime_ui_tests.cpp)
target_link_libraries(swan_ui_runtime_tests PRIVATE swan_ui_runtime)
target_compile_options(swan_ui_runtime_tests PRIVATE -UNDEBUG)
add_test(NAME swan_ui_runtime_tests COMMAND swan_ui_runtime_tests)

add_executable(swan_ui_animation_tests tests/runtime_ui_animation_tests.cpp)
target_link_libraries(swan_ui_animation_tests PRIVATE swan_ui_runtime)
target_compile_options(swan_ui_animation_tests PRIVATE -UNDEBUG)
add_test(NAME swan_ui_animation_tests COMMAND swan_ui_animation_tests)

add_executable(swan_runtime_memory_tests tests/runtime_memory_tests.cpp)
target_link_libraries(swan_runtime_memory_tests PRIVATE swan_runtime)
target_compile_options(swan_runtime_memory_tests PRIVATE -UNDEBUG)
add_test(NAME swan_runtime_memory_tests COMMAND swan_runtime_memory_tests)

add_executable(swan_runtime_api_tests tests/runtime_api_tests.cpp)
target_link_libraries(swan_runtime_api_tests PRIVATE swan_runtime)
target_compile_options(swan_runtime_api_tests PRIVATE -UNDEBUG)
add_test(NAME swan_runtime_api_tests COMMAND swan_runtime_api_tests)

add_library(basicc_lexer
    src/Lexer.cpp
)
target_include_directories(basicc_lexer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(basicc_lexer PRIVATE -Wall -Wextra -Wpedantic)

add_library(swan_macro_expansion src/MacroExpansion.cpp)
target_include_directories(swan_macro_expansion PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(swan_macro_expansion PUBLIC basicc_lexer)
target_compile_options(swan_macro_expansion PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_parser src/Parser.cpp)
target_include_directories(basicc_parser PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_parser PUBLIC basicc_lexer)
target_compile_options(basicc_parser PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_semantic src/SemanticAnalyzer.cpp src/TraitResolution.cpp)
target_include_directories(basicc_semantic PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_semantic PUBLIC basicc_parser)
target_compile_options(basicc_semantic PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_ir
    src/IR.cpp
)

target_include_directories(basicc_ir PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(basicc_ir PUBLIC basicc_semantic)

target_compile_options(basicc_ir PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_optimizer src/Optimizer.cpp)
target_include_directories(basicc_optimizer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_optimizer PUBLIC basicc_ir)
target_compile_options(basicc_optimizer PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_codegen src/CodeGenerator.cpp)
target_include_directories(basicc_codegen PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_codegen PUBLIC basicc_optimizer)
target_compile_options(basicc_codegen PRIVATE -Wall -Wextra -Wpedantic)

add_executable(basicc_codegen_tests tests/codegen_tests.cpp)
target_link_libraries(basicc_codegen_tests PRIVATE basicc_codegen)
target_compile_options(basicc_codegen_tests PRIVATE -UNDEBUG)
target_compile_definitions(basicc_codegen_tests PRIVATE
    BASIC_C_COMPILER_PATH="${CMAKE_C_COMPILER}"
)
add_test(NAME basicc_codegen_tests COMMAND basicc_codegen_tests)

add_executable(basicc_ir_optimizer_tests tests/ir_optimizer_tests.cpp)
target_link_libraries(basicc_ir_optimizer_tests PRIVATE basicc_optimizer)
target_compile_options(basicc_ir_optimizer_tests PRIVATE -UNDEBUG)
add_test(NAME basicc_ir_optimizer_tests COMMAND basicc_ir_optimizer_tests)

add_library(basicc_compiler src/Compiler.cpp)
target_include_directories(basicc_compiler PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_compiler PUBLIC basicc_optimizer swan_macro_expansion)
target_compile_options(basicc_compiler PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(basicc_compiler PRIVATE
    SWAN_STDLIB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/stdlib"
    SWAN_INSTALL_STDLIB_DIR="${CMAKE_INSTALL_FULL_DATADIR}/swan/stdlib"
)

add_executable(swan-lex tools/swan-lex.cpp)
target_link_libraries(swan-lex PRIVATE basicc_lexer)
target_compile_definitions(swan-lex PRIVATE SWAN_VERSION="${PROJECT_VERSION}")

add_executable(swanc tools/swanc.cpp)
target_link_libraries(swanc PRIVATE basicc_compiler)
target_compile_definitions(swanc PRIVATE SWAN_VERSION="${PROJECT_VERSION}")
add_dependencies(swanc swan_runtime swan_ui_runtime)
target_compile_definitions(swanc PRIVATE
    SWAN_RUNTIME_LIBRARY_PATH="$<TARGET_FILE:swan_runtime>"
    SWAN_INSTALL_RUNTIME_LIBRARY_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/${CMAKE_STATIC_LIBRARY_PREFIX}swan_runtime${CMAKE_STATIC_LIBRARY_SUFFIX}"
    SWAN_RUNTIME_LIBRARY_FILENAME="$<TARGET_FILE_NAME:swan_runtime>"
    SWAN_UI_RUNTIME_LIBRARY_PATH="$<TARGET_FILE:swan_ui_runtime>"
    SWAN_UI_RUNTIME_LIBRARY_FILENAME="$<TARGET_FILE_NAME:swan_ui_runtime>"
    SWAN_INSTALL_LIBDIR="${CMAKE_INSTALL_LIBDIR}"
    SWAN_LINKER_DRIVER="${CMAKE_CXX_COMPILER}"
)

add_executable(basicc_compiler_tests tests/compiler_tests.cpp)
target_link_libraries(basicc_compiler_tests PRIVATE basicc_compiler)
target_compile_options(basicc_compiler_tests PRIVATE -UNDEBUG)
target_compile_definitions(basicc_compiler_tests PRIVATE
    SWAN_TEST_STDLIB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/stdlib"
)
add_test(NAME basicc_compiler_tests COMMAND basicc_compiler_tests)

add_executable(basicc_lexer_tests tests/lexer_tests.cpp)
target_link_libraries(basicc_lexer_tests PRIVATE basicc_lexer)
target_compile_options(basicc_lexer_tests PRIVATE -UNDEBUG)
add_test(NAME basicc_lexer_tests COMMAND basicc_lexer_tests)

add_executable(basicc_semantic_tests tests/semantic_tests.cpp)
target_link_libraries(basicc_semantic_tests PRIVATE basicc_semantic)
target_compile_options(basicc_semantic_tests PRIVATE -UNDEBUG)
add_test(NAME basicc_semantic_tests COMMAND basicc_semantic_tests)

add_executable(basicc_ir_tests tests/ir_tests.cpp)

target_link_libraries(basicc_ir_tests PRIVATE basicc_ir)

target_compile_options(basicc_ir_tests PRIVATE -UNDEBUG)

add_test(NAME basicc_ir_tests COMMAND basicc_ir_tests)

add_executable(basicc_parser_smoke tests/parser_smoke.cpp)
target_link_libraries(basicc_parser_smoke PRIVATE basicc_parser)
target_compile_options(basicc_parser_smoke PRIVATE -UNDEBUG)
add_test(NAME basicc_parser_smoke COMMAND basicc_parser_smoke)

# Exercise the actual command-line programs, not only their underlying libraries.
add_test(NAME swanc_valid_source
    COMMAND swanc ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.swan
)
add_test(NAME swanc_swanui_import
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/swanui_smoke.swan
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/swanui_smoke_test
        -DSTDLIB=${CMAKE_CURRENT_SOURCE_DIR}/stdlib
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/swanui_smoke_test.cmake
)
add_test(NAME swanc_std_sort
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/std_sort.swan
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/std_sort_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_sort_test.cmake
)
add_test(NAME swanc_multiple_sources
    COMMAND swanc
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.swan
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.swan
)
add_test(NAME swanc_invalid_source
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/invalid.swan
        -DEXPECTED_EXIT=1
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)
add_test(NAME swanc_missing_file
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/does-not-exist.swan
        -DEXPECTED_EXIT=2
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)
add_test(NAME swanc_version COMMAND swanc --version)
set_tests_properties(swanc_version PROPERTIES PASS_REGULAR_EXPRESSION "swanc ${PROJECT_VERSION}")
add_test(NAME swanc_help COMMAND swanc --help)
set_tests_properties(swanc_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: swanc")
add_test(NAME swan_lex_version COMMAND swan-lex --version)
set_tests_properties(swan_lex_version PROPERTIES PASS_REGULAR_EXPRESSION "swan-lex ${PROJECT_VERSION}")
add_test(NAME swan_lex_help COMMAND swan-lex --help)
set_tests_properties(swan_lex_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: swan-lex")
add_test(NAME swan_lex_unknown_option
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swan-lex>
        -DSOURCE=--unknown
        -DEXPECTED_EXIT=2
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)


option(BASIC_C_ENABLE_FUZZING "Build the libFuzzer lexer and parser targets" OFF)
if(BASIC_C_ENABLE_FUZZING)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "BASIC_C_ENABLE_FUZZING requires Clang with libFuzzer support.")
    endif()

    target_compile_options(basicc_lexer PRIVATE -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)
    target_compile_options(basicc_parser PRIVATE -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)

    add_executable(basicc_lexer_fuzz tests/lexer_fuzz.cpp)
    target_link_libraries(basicc_lexer_fuzz PRIVATE basicc_lexer)
    target_compile_options(basicc_lexer_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
        -fno-omit-frame-pointer
        -Wall -Wextra -Wpedantic
    )
    target_link_options(basicc_lexer_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
    )

    add_executable(basicc_parser_fuzz tests/parser_fuzz.cpp)
    target_link_libraries(basicc_parser_fuzz PRIVATE basicc_parser basicc_lexer)
    target_compile_options(basicc_parser_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
        -fno-omit-frame-pointer
        -Wall -Wextra -Wpedantic
    )
    target_link_options(basicc_parser_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
    )
endif()

install(TARGETS swan_ui_runtime basicc_lexer swan_macro_expansion basicc_parser basicc_semantic basicc_ir basicc_optimizer basicc_codegen basicc_compiler swan_runtime swan-lex swanc
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY runtime/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY stdlib/ DESTINATION ${CMAKE_INSTALL_DATADIR}/swan/stdlib)

# SIL optimizer is independently buildable and testable.
add_library(swan_sil_optimizer
    src/SIL.cpp
    src/PipelineStage.cpp
)
target_include_directories(swan_sil_optimizer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(swan_sil_optimizer PRIVATE -Wall -Wextra -Wpedantic)

# Modular compiler pipeline stages. Each input-bearing API performs the corresponding
# lowering, analysis, verification, optimization, or backend operation.
add_library(swan_compiler_pipeline
    src/SourceManagerAndModuleResolver.cpp
    src/HIR.cpp
    src/THIR.cpp
    src/THIROptimizer.cpp
    src/MIR.cpp
    src/CMMSourcePipeline.cpp
    src/CMMAnalysis.cpp
    src/CMMStoragePlanner.cpp
    src/CMMOperations.cpp
    src/CMMVerifier.cpp
    src/Monomorphization.cpp
    src/LLVMIR.cpp
    src/LLVMBackend.cpp
    src/Linker.cpp
    src/Emitter.cpp
    src/PassManager.cpp
)
target_include_directories(swan_compiler_pipeline PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(swan_compiler_pipeline SYSTEM PUBLIC ${LLVM_INCLUDE_DIRS})
target_compile_options(swan_compiler_pipeline PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(swan_compiler_pipeline PRIVATE SWAN_HAS_LLVM=1)
target_link_libraries(swan_compiler_pipeline PUBLIC ${SWAN_LLVM_LIBS} swan_sil_optimizer basicc_ir)
target_link_libraries(basicc_compiler PUBLIC swan_compiler_pipeline)

add_executable(swan_llvm_ir_tests tests/llvm_ir_tests.cpp)
target_link_libraries(swan_llvm_ir_tests PRIVATE swan_compiler_pipeline)
target_compile_options(swan_llvm_ir_tests PRIVATE -UNDEBUG)
add_test(NAME swan_llvm_ir_tests COMMAND swan_llvm_ir_tests)


add_executable(swan_macro_expansion_tests tests/macro_expansion_tests.cpp)
target_link_libraries(swan_macro_expansion_tests PRIVATE swan_macro_expansion basicc_parser)
target_compile_options(swan_macro_expansion_tests PRIVATE -UNDEBUG)
add_test(NAME swan_macro_expansion_tests COMMAND swan_macro_expansion_tests)

add_executable(swan_source_manager_tests tests/source_manager_tests.cpp)
target_link_libraries(swan_source_manager_tests PRIVATE swan_compiler_pipeline)
target_compile_options(swan_source_manager_tests PRIVATE -UNDEBUG)
add_test(NAME swan_source_manager_tests COMMAND swan_source_manager_tests)

add_executable(swan_module_resolver_tests tests/module_resolver_tests.cpp)
target_link_libraries(swan_module_resolver_tests PRIVATE swan_compiler_pipeline)
target_compile_options(swan_module_resolver_tests PRIVATE -UNDEBUG)
add_test(NAME swan_module_resolver_tests COMMAND swan_module_resolver_tests)

add_executable(swan_monomorphization_tests tests/monomorphization_tests.cpp)
target_link_libraries(swan_monomorphization_tests PRIVATE swan_compiler_pipeline)
target_compile_options(swan_monomorphization_tests PRIVATE -UNDEBUG)
add_test(NAME swan_monomorphization_tests COMMAND swan_monomorphization_tests)

add_executable(swan_sil_optimizer_tests tests/sil_optimizer_tests.cpp)
target_link_libraries(swan_sil_optimizer_tests PRIVATE swan_sil_optimizer)
target_compile_options(swan_sil_optimizer_tests PRIVATE -UNDEBUG)
add_test(NAME swan_sil_optimizer_tests COMMAND swan_sil_optimizer_tests)

add_executable(swan_mir_tests tests/mir_tests.cpp)
target_link_libraries(swan_mir_tests PRIVATE swan_compiler_pipeline)
target_compile_options(swan_mir_tests PRIVATE -UNDEBUG)
add_test(NAME swan_mir_tests COMMAND swan_mir_tests)

add_executable(swan_compiler_pipeline_tests tests/pipeline_skeleton_tests.cpp)
target_link_libraries(swan_compiler_pipeline_tests PRIVATE swan_compiler_pipeline basicc_semantic)
target_compile_options(swan_compiler_pipeline_tests PRIVATE -UNDEBUG)
add_test(NAME swan_compiler_pipeline_tests COMMAND swan_compiler_pipeline_tests)

install(TARGETS swan_sil_optimizer swan_compiler_pipeline
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)


option(SWAN_ENABLE_RUNTIME_SANITIZERS
    "Build the Swan runtime and its tests with AddressSanitizer and UndefinedBehaviorSanitizer"
    OFF
)
if(SWAN_ENABLE_RUNTIME_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(FATAL_ERROR "Runtime sanitizers require Clang or GCC.")
    endif()
    foreach(target swan_runtime swan_runtime_memory_tests swan_runtime_api_tests swan_ui_runtime swan_ui_runtime_tests swan_ui_animation_tests)
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
        )
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()
