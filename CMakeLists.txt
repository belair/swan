cmake_minimum_required(VERSION 3.16)
project(BasicC LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(basicc_lexer src/Token.cpp src/Lexer.cpp)
target_include_directories(basicc_lexer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(basicc_lexer PRIVATE -Wall -Wextra -Wpedantic)

add_library(basicc_parser src/parser/Parser.cpp)
target_include_directories(basicc_parser PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(basicc_parser PUBLIC basicc_lexer)
target_compile_options(basicc_parser PRIVATE -Wall -Wextra -Wpedantic)

add_executable(bac-lex tools/bac-lex.cpp)
target_link_libraries(bac-lex PRIVATE basicc_lexer)

enable_testing()
add_executable(basicc_parser_smoke tests/parser_smoke.cpp)
target_link_libraries(basicc_parser_smoke PRIVATE basicc_parser)
add_test(NAME basicc_parser_smoke COMMAND basicc_parser_smoke)
