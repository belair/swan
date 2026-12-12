cmake_minimum_required(VERSION 3.16)
project(Argon VERSION 0.1.0 LANGUAGES C CXX)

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
llvm_map_components_to_libnames(ARGON_LLVM_LIBS Core Support Analysis Passes native)

# The compiler implementation is C++17. Use the host toolchain to build argonc;
# Argon source compilation will use LLVM APIs directly, not a compiler driver.

message(STATUS "Argon version: ${PROJECT_VERSION}")
message(STATUS "Argon host C compiler: ${CMAKE_C_COMPILER}")
message(STATUS "Argon host C++ compiler: ${CMAKE_CXX_COMPILER}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
find_package(Threads REQUIRED)

enable_testing()

add_library(argon_runtime STATIC runtime/src/memory.cpp runtime/Runtime.cpp)
target_include_directories(argon_runtime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/runtime/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(argon_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(argon_runtime PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(argon_runtime PUBLIC Threads::Threads)
install(DIRECTORY runtime/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

add_library(argon_ui_runtime runtime/src/ui.cpp runtime/src/ui_animation.cpp)
target_include_directories(argon_ui_runtime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/runtime/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(argon_ui_runtime PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(argon_ui_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(argon_ui_runtime_tests tests/runtime_ui_tests.cpp)
target_link_libraries(argon_ui_runtime_tests PRIVATE argon_ui_runtime)
target_compile_options(argon_ui_runtime_tests PRIVATE -UNDEBUG)
add_test(NAME argon_ui_runtime_tests COMMAND argon_ui_runtime_tests)

add_executable(argon_ui_animation_tests tests/runtime_ui_animation_tests.cpp)
target_link_libraries(argon_ui_animation_tests PRIVATE argon_ui_runtime)
target_compile_options(argon_ui_animation_tests PRIVATE -UNDEBUG)
add_test(NAME argon_ui_animation_tests COMMAND argon_ui_animation_tests)

add_executable(argon_runtime_memory_tests tests/runtime_memory_tests.cpp)
target_link_libraries(argon_runtime_memory_tests PRIVATE argon_runtime)
target_compile_options(argon_runtime_memory_tests PRIVATE -UNDEBUG)
add_test(NAME argon_runtime_memory_tests COMMAND argon_runtime_memory_tests)

add_executable(argon_runtime_api_tests tests/runtime_api_tests.cpp)
target_link_libraries(argon_runtime_api_tests PRIVATE argon_runtime)
target_compile_options(argon_runtime_api_tests PRIVATE -UNDEBUG)
add_test(NAME argon_runtime_api_tests COMMAND argon_runtime_api_tests)

add_library(argonc_lexer
    src/Lexer.cpp
)
target_include_directories(argonc_lexer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(argonc_lexer PRIVATE -Wall -Wextra -Wpedantic)

add_library(argon_macro_expansion src/MacroExpansion.cpp)
target_include_directories(argon_macro_expansion PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argon_macro_expansion PUBLIC argonc_lexer)
target_compile_options(argon_macro_expansion PRIVATE -Wall -Wextra -Wpedantic)

add_library(argonc_parser src/Parser.cpp)
target_include_directories(argonc_parser PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argonc_parser PUBLIC argonc_lexer)
target_compile_options(argonc_parser PRIVATE -Wall -Wextra -Wpedantic)

add_library(argonc_semantic src/SemanticAnalyzer.cpp src/TraitResolution.cpp)
target_include_directories(argonc_semantic PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argonc_semantic PUBLIC argonc_parser)
target_compile_options(argonc_semantic PRIVATE -Wall -Wextra -Wpedantic)

add_library(argonc_ir
    src/IR.cpp
)

target_include_directories(argonc_ir PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(argonc_ir PUBLIC argonc_semantic)

target_compile_options(argonc_ir PRIVATE -Wall -Wextra -Wpedantic)

add_library(argonc_optimizer src/Optimizer.cpp)
target_include_directories(argonc_optimizer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argonc_optimizer PUBLIC argonc_ir)
target_compile_options(argonc_optimizer PRIVATE -Wall -Wextra -Wpedantic)

add_library(argonc_codegen src/CodeGenerator.cpp)
target_include_directories(argonc_codegen PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argonc_codegen PUBLIC argonc_optimizer)
target_compile_options(argonc_codegen PRIVATE -Wall -Wextra -Wpedantic)

add_executable(argonc_codegen_tests tests/codegen_tests.cpp)
target_link_libraries(argonc_codegen_tests PRIVATE argonc_codegen)
target_compile_options(argonc_codegen_tests PRIVATE -UNDEBUG)
target_compile_definitions(argonc_codegen_tests PRIVATE
    BASIC_C_COMPILER_PATH="${CMAKE_C_COMPILER}"
)
add_test(NAME argonc_codegen_tests COMMAND argonc_codegen_tests)

add_executable(argonc_ir_optimizer_tests tests/ir_optimizer_tests.cpp)
target_link_libraries(argonc_ir_optimizer_tests PRIVATE argonc_optimizer)
target_compile_options(argonc_ir_optimizer_tests PRIVATE -UNDEBUG)
add_test(NAME argonc_ir_optimizer_tests COMMAND argonc_ir_optimizer_tests)

add_library(argonc_compiler src/Compiler.cpp)
target_include_directories(argonc_compiler PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(argonc_compiler PUBLIC argonc_optimizer argon_macro_expansion)
target_compile_options(argonc_compiler PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(argonc_compiler PRIVATE
    ARGON_STDLIB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/stdlib"
    ARGON_INSTALL_STDLIB_DIR="${CMAKE_INSTALL_FULL_DATADIR}/argon/stdlib"
)

add_executable(argon-lex tools/argon-lex.cpp)
target_link_libraries(argon-lex PRIVATE argonc_lexer)
target_compile_definitions(argon-lex PRIVATE ARGON_VERSION="${PROJECT_VERSION}")

add_executable(argonc tools/argonc.cpp)
target_link_libraries(argonc PRIVATE argonc_compiler)
target_compile_definitions(argonc PRIVATE ARGON_VERSION="${PROJECT_VERSION}")
add_dependencies(argonc argon_runtime argon_ui_runtime)
target_compile_definitions(argonc PRIVATE
    ARGON_RUNTIME_LIBRARY_PATH="$<TARGET_FILE:argon_runtime>"
    ARGON_INSTALL_RUNTIME_LIBRARY_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/${CMAKE_STATIC_LIBRARY_PREFIX}argon_runtime${CMAKE_STATIC_LIBRARY_SUFFIX}"
    ARGON_RUNTIME_LIBRARY_FILENAME="$<TARGET_FILE_NAME:argon_runtime>"
    ARGON_UI_RUNTIME_LIBRARY_PATH="$<TARGET_FILE:argon_ui_runtime>"
    ARGON_UI_RUNTIME_LIBRARY_FILENAME="$<TARGET_FILE_NAME:argon_ui_runtime>"
    ARGON_INSTALL_LIBDIR="${CMAKE_INSTALL_LIBDIR}"
    ARGON_LINKER_DRIVER="${CMAKE_CXX_COMPILER}"
)

add_executable(argonc_compiler_tests tests/compiler_tests.cpp)
target_link_libraries(argonc_compiler_tests PRIVATE argonc_compiler)
target_compile_options(argonc_compiler_tests PRIVATE -UNDEBUG)
target_compile_definitions(argonc_compiler_tests PRIVATE
    ARGON_TEST_STDLIB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/stdlib"
)
add_test(NAME argonc_compiler_tests COMMAND argonc_compiler_tests)

add_executable(argonc_lexer_tests tests/lexer_tests.cpp)
target_link_libraries(argonc_lexer_tests PRIVATE argonc_lexer)
target_compile_options(argonc_lexer_tests PRIVATE -UNDEBUG)
add_test(NAME argonc_lexer_tests COMMAND argonc_lexer_tests)

add_executable(argonc_semantic_tests tests/semantic_tests.cpp)
target_link_libraries(argonc_semantic_tests PRIVATE argonc_semantic)
target_compile_options(argonc_semantic_tests PRIVATE -UNDEBUG)
add_test(NAME argonc_semantic_tests COMMAND argonc_semantic_tests)

add_executable(argonc_ir_tests tests/ir_tests.cpp)

target_link_libraries(argonc_ir_tests PRIVATE argonc_ir)

target_compile_options(argonc_ir_tests PRIVATE -UNDEBUG)

add_test(NAME argonc_ir_tests COMMAND argonc_ir_tests)

add_executable(argonc_parser_smoke tests/parser_smoke.cpp)
target_link_libraries(argonc_parser_smoke PRIVATE argonc_parser)
target_compile_options(argonc_parser_smoke PRIVATE -UNDEBUG)
add_test(NAME argonc_parser_smoke COMMAND argonc_parser_smoke)

# Exercise the actual command-line programs, not only their underlying libraries.
add_test(NAME argonc_valid_source
    COMMAND argonc ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.argon
)
add_test(NAME argonc_argonui_import
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:argonc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/argonui_smoke.argon
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/argonui_smoke_test
        -DSTDLIB=${CMAKE_CURRENT_SOURCE_DIR}/stdlib
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/argonui_smoke_test.cmake
)
add_test(NAME argonc_std_sort
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:argonc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/std_sort.argon
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/std_sort_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_sort_test.cmake
)
add_test(NAME argonc_multiple_sources
    COMMAND argonc
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.argon
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.argon
)
add_test(NAME argonc_invalid_source
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:argonc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/invalid.argon
        -DEXPECTED_EXIT=1
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)
add_test(NAME argonc_missing_file
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:argonc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/does-not-exist.argon
        -DEXPECTED_EXIT=2
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)
add_test(NAME argonc_version COMMAND argonc --version)
set_tests_properties(argonc_version PROPERTIES PASS_REGULAR_EXPRESSION "argonc ${PROJECT_VERSION}")
add_test(NAME argonc_help COMMAND argonc --help)
set_tests_properties(argonc_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: argonc")
add_test(NAME argon_lex_version COMMAND argon-lex --version)
set_tests_properties(argon_lex_version PROPERTIES PASS_REGULAR_EXPRESSION "argon-lex ${PROJECT_VERSION}")
add_test(NAME argon_lex_help COMMAND argon-lex --help)
set_tests_properties(argon_lex_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: argon-lex")
add_test(NAME argon_lex_unknown_option
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:argon-lex>
        -DSOURCE=--unknown
        -DEXPECTED_EXIT=2
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)


option(BASIC_C_ENABLE_FUZZING "Build the libFuzzer lexer and parser targets" OFF)
if(BASIC_C_ENABLE_FUZZING)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "BASIC_C_ENABLE_FUZZING requires Clang with libFuzzer support.")
    endif()

    target_compile_options(argonc_lexer PRIVATE -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)
    target_compile_options(argonc_parser PRIVATE -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)

    add_executable(argonc_lexer_fuzz tests/lexer_fuzz.cpp)
    target_link_libraries(argonc_lexer_fuzz PRIVATE argonc_lexer)
    target_compile_options(argonc_lexer_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
        -fno-omit-frame-pointer
        -Wall -Wextra -Wpedantic
    )
    target_link_options(argonc_lexer_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
    )

    add_executable(argonc_parser_fuzz tests/parser_fuzz.cpp)
    target_link_libraries(argonc_parser_fuzz PRIVATE argonc_parser argonc_lexer)
    target_compile_options(argonc_parser_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
        -fno-omit-frame-pointer
        -Wall -Wextra -Wpedantic
    )
    target_link_options(argonc_parser_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined
    )
endif()

install(TARGETS argon_ui_runtime argonc_lexer argon_macro_expansion argonc_parser argonc_semantic argonc_ir argonc_optimizer argonc_codegen argonc_compiler argon_runtime argon-lex argonc
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY runtime/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY stdlib/ DESTINATION ${CMAKE_INSTALL_DATADIR}/argon/stdlib)

# SIL optimizer is independently buildable and testable.
add_library(argon_sil_optimizer
    src/SIL.cpp
    src/PipelineStage.cpp
)
target_include_directories(argon_sil_optimizer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(argon_sil_optimizer PRIVATE -Wall -Wextra -Wpedantic)

# Modular compiler pipeline stages. Each input-bearing API performs the corresponding
# lowering, analysis, verification, optimization, or backend operation.
add_library(argon_compiler_pipeline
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
target_include_directories(argon_compiler_pipeline PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(argon_compiler_pipeline SYSTEM PUBLIC ${LLVM_INCLUDE_DIRS})
target_compile_options(argon_compiler_pipeline PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(argon_compiler_pipeline PRIVATE ARGON_HAS_LLVM=1)
target_link_libraries(argon_compiler_pipeline PUBLIC ${ARGON_LLVM_LIBS} argon_sil_optimizer argonc_ir)
target_link_libraries(argonc_compiler PUBLIC argon_compiler_pipeline)

add_executable(argon_llvm_ir_tests tests/llvm_ir_tests.cpp)
target_link_libraries(argon_llvm_ir_tests PRIVATE argon_compiler_pipeline)
target_compile_options(argon_llvm_ir_tests PRIVATE -UNDEBUG)
add_test(NAME argon_llvm_ir_tests COMMAND argon_llvm_ir_tests)


add_executable(argon_macro_expansion_tests tests/macro_expansion_tests.cpp)
target_link_libraries(argon_macro_expansion_tests PRIVATE argon_macro_expansion argonc_parser)
target_compile_options(argon_macro_expansion_tests PRIVATE -UNDEBUG)
add_test(NAME argon_macro_expansion_tests COMMAND argon_macro_expansion_tests)

add_executable(argon_source_manager_tests tests/source_manager_tests.cpp)
target_link_libraries(argon_source_manager_tests PRIVATE argon_compiler_pipeline)
target_compile_options(argon_source_manager_tests PRIVATE -UNDEBUG)
add_test(NAME argon_source_manager_tests COMMAND argon_source_manager_tests)

add_executable(argon_module_resolver_tests tests/module_resolver_tests.cpp)
target_link_libraries(argon_module_resolver_tests PRIVATE argon_compiler_pipeline)
target_compile_options(argon_module_resolver_tests PRIVATE -UNDEBUG)
add_test(NAME argon_module_resolver_tests COMMAND argon_module_resolver_tests)

add_executable(argon_monomorphization_tests tests/monomorphization_tests.cpp)
target_link_libraries(argon_monomorphization_tests PRIVATE argon_compiler_pipeline)
target_compile_options(argon_monomorphization_tests PRIVATE -UNDEBUG)
add_test(NAME argon_monomorphization_tests COMMAND argon_monomorphization_tests)

add_executable(argon_sil_optimizer_tests tests/sil_optimizer_tests.cpp)
target_link_libraries(argon_sil_optimizer_tests PRIVATE argon_sil_optimizer)
target_compile_options(argon_sil_optimizer_tests PRIVATE -UNDEBUG)
add_test(NAME argon_sil_optimizer_tests COMMAND argon_sil_optimizer_tests)

add_executable(argon_mir_tests tests/mir_tests.cpp)
target_link_libraries(argon_mir_tests PRIVATE argon_compiler_pipeline)
target_compile_options(argon_mir_tests PRIVATE -UNDEBUG)
add_test(NAME argon_mir_tests COMMAND argon_mir_tests)

add_executable(argon_compiler_pipeline_tests tests/pipeline_skeleton_tests.cpp)
target_link_libraries(argon_compiler_pipeline_tests PRIVATE argon_compiler_pipeline argonc_semantic)
target_compile_options(argon_compiler_pipeline_tests PRIVATE -UNDEBUG)
add_test(NAME argon_compiler_pipeline_tests COMMAND argon_compiler_pipeline_tests)

install(TARGETS argon_sil_optimizer argon_compiler_pipeline
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)


option(ARGON_ENABLE_RUNTIME_SANITIZERS
    "Build the Argon runtime and its tests with AddressSanitizer and UndefinedBehaviorSanitizer"
    OFF
)
if(ARGON_ENABLE_RUNTIME_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(FATAL_ERROR "Runtime sanitizers require Clang or GCC.")
    endif()
    foreach(target argon_runtime argon_runtime_memory_tests argon_runtime_api_tests argon_ui_runtime argon_ui_runtime_tests argon_ui_animation_tests)
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
        )
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()
