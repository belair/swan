cmake_minimum_required(VERSION 3.16)
project(BasicC LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(basicc_lexer
    src/Token.cpp
    src/Lexer.cpp
)

target_include_directories(basicc_lexer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(basicc_lexer PRIVATE
    -Wall -Wextra -Wpedantic
)

add_executable(bac-lex tools/bac-lex.cpp)
target_link_libraries(bac-lex PRIVATE basicc_lexer)
