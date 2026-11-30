# Basic-C

Basic-C is a small, indentation-based programming language with a deliberately
simple, colon-oriented syntax. Source files use the `.bac` extension.

## Project status

The C++ lexer, recursive-descent parser, semantic analyzer, Basic-C IR, end-to-end compiler orchestration, IR verifier, and conservative IR optimizer are implemented and covered by automated tests. The repository provides token inspection and full frontend-to-optimized-IR validation. Native code generation, complete static type inference, ABI/runtime support, module linking, and the standard library remain planned; this is not yet a native executable compiler.

## Compiler architecture

```text
.bac source
    -> Basic-C lexer (C++)
    -> Basic-C parser (C++)
    -> semantic analysis                 (scopes, symbols, calls, control flow)
    -> Basic-C IR                         (implemented)
    -> IR verification                    (implemented)
    -> IR optimization                    (implemented)
    -> C/LLVM code generation             [planned]
    -> Clang
    -> native executable
```

Basic-C is designed to use Clang as its native compilation backend rather than
implementing a machine-code generator of its own. The C/LLVM emission stage is
not implemented yet.

## Language preview

```basic
let: age = 13

if: age < 13
    log: You are not allowed in this app!
else:
    log: Welcome!
```

Function and command calls use a colon after the callee. For example,
`log: Hello, World!`. Parenthesized calls are also supported, for example
`print(message)`.

## Requirements

- CMake 3.16 or newer
- Clang and clang++ with C++17 support
- Git

## Build and test

```sh
git clone https://github.com/lstudiolab/basic-c.git
cd basic-c

cmake -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The CMake project intentionally rejects non-Clang C and C++ compilers.
Release-mode test targets explicitly keep assertions enabled.

## Command-line tools

### Check source syntax

```sh
./build/bac-check examples/hello.bac
./build/bac-check examples/hello.bac another-file.bac
./build/bac-check --help
./build/bac-check --version
```

The checker runs the complete implemented pipeline: lexer, parser, semantic analyzer, IR generation, IR verification, and IR optimization. It can validate multiple files in one
invocation and reports source-positioned diagnostics. Exit codes are:

- `0` when every file passes lexing, parsing, semantic analysis, IR generation, IR verification, and optimization.
- `1` when at least one source contains a lexical, parser, semantic, IR generation, IR verification, or optimization error.
- `2` for invalid command usage or a file I/O error.

### Inspect tokens

```sh
./build/bac-lex examples/hello.bac
./build/bac-lex --help
./build/bac-lex --version
```

The lexer tool prints each token's line, column, kind, and lexeme.

## Install

To install the command-line tools, libraries, and public headers:

```sh
cmake --install build --prefix ~/.local
```

Ensure `~/.local/bin` is on your `PATH`.

## Repository layout

```text
include/basicc/       Public compiler, lexer, parser, semantic, IR, and optimizer headers
src/                  Compiler orchestration, lexer, parser, semantic, IR, and optimizer implementation
tools/                bac-lex and bac-check command-line tools
tests/                Lexer, parser, semantic, IR, and CLI integration tests
examples/             Basic-C example programs
```

## Compiler documentation

- [Basic-C Intermediate Representation](docs/IR.md)
- [End-to-end compiler pipeline and optimization](docs/COMPILER_PIPELINE.md)

## Frontend documentation

- [Lexer contract and token reference](LEXER.md)
- [Parser grammar, AST, and integration API](PARSER.md)
- [Semantic analysis and Basic IR handoff](SEMANTIC.md)

## Continuous integration

GitHub Actions configures the project with Clang in Release mode, builds every
target, and runs lexer, parser, and command-line integration tests.
