cmake_minimum_required(VERSION 3.16)
project(Swan VERSION 0.1.0 LANGUAGES C CXX)

# Swan's frontend is C++; Clang is the required native compiler backend.
# Configure with -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++.
if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Swan requires Clang for C output. Configure with -DCMAKE_C_COMPILER=clang.")
endif()
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Swan requires clang++ for its C++ frontend. Configure with -DCMAKE_CXX_COMPILER=clang++.")
endif()

message(STATUS "Swan version: ${PROJECT_VERSION}")
message(STATUS "Swan C compiler: ${CMAKE_C_COMPILER}")
message(STATUS "Swan C++ compiler: ${CMAKE_CXX_COMPILER}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)

enable_testing()

add_library(basicc_lexer
    src/Lexer.cpp
)
target_include_directories(basicc_lexer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(basicc_lexer PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_parser src/parser/Parser.cpp)
target_include_directories(basicc_parser PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_parser PUBLIC basicc_lexer)
target_compile_options(basicc_parser PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_semantic src/semantic/SemanticAnalyzer.cpp)
target_include_directories(basicc_semantic PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_semantic PUBLIC basicc_parser)
target_compile_options(basicc_semantic PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_ir
    src/ir/IR.cpp
)

target_include_directories(basicc_ir PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(basicc_ir PUBLIC basicc_semantic)

target_compile_options(basicc_ir PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_optimizer src/ir/Optimizer.cpp)
target_include_directories(basicc_optimizer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basicc_optimizer PUBLIC basicc_ir)
target_compile_options(basicc_optimizer PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_codegen src/codegen/CodeGenerator.cpp)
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
target_link_libraries(basicc_compiler PUBLIC basicc_optimizer)
target_compile_options(basicc_compiler PRIVATE -Wall -Wextra -Wpedantic)

add_executable(swan-lex tools/swan-lex.cpp)
target_link_libraries(swan-lex PRIVATE basicc_lexer)
target_compile_definitions(swan-lex PRIVATE SWAN_VERSION="${PROJECT_VERSION}")

add_executable(swanc tools/swanc.cpp)
target_link_libraries(swanc PRIVATE basicc_compiler)
target_compile_definitions(swanc PRIVATE SWAN_VERSION="${PROJECT_VERSION}")

add_executable(basicc_compiler_tests tests/compiler_tests.cpp)
target_link_libraries(basicc_compiler_tests PRIVATE basicc_compiler)
target_compile_options(basicc_compiler_tests PRIVATE -UNDEBUG)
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
    COMMAND swanc ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.bac
)
add_test(NAME swanc_multiple_sources
    COMMAND swanc
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.bac
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.bac
)
add_test(NAME swanc_invalid_source
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/invalid.bac
        -DEXPECTED_EXIT=1
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake
)
add_test(NAME swanc_missing_file
    COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:swanc>
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/does-not-exist.bac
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


option(BASIC_C_ENABLE_FUZZING "Build the libFuzzer lexer target" OFF)
if(BASIC_C_ENABLE_FUZZING)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "BASIC_C_ENABLE_FUZZING requires Clang with libFuzzer support.")
    endif()

    target_compile_options(basicc_lexer PRIVATE -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)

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
endif()

install(TARGETS basicc_lexer basicc_parser basicc_semantic basicc_ir basicc_optimizer basicc_codegen basicc_compiler swan-lex swanc
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
