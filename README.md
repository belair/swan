# Basic-C

Basic-C is a small, indentation-based programming language with a deliberately
simple, colon-oriented syntax. Source files use the `.bac` extension.

## Project status

The C++ lexer and recursive-descent parser are implemented and covered by
automated tests. Semantic analysis, type checking, code generation, and the
standard library are still planned work; this repository is not yet a complete
compiler.

## Compiler architecture

The planned compiler pipeline is:

```text
.bac source
    -> Basic-C lexer (C++)
    -> Basic-C parser (C++)
    -> semantic analysis
    -> C/C++ code generation
    -> Clang
    -> native executable
```

Basic-C uses Clang as its native compilation backend. It does not implement a
machine-code generator of its own.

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
- Git (to clone the repository)

## Build

```sh
git clone https://github.com/lstudiolab/basic-c.git
cd basic-c

cmake -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The CMake project intentionally rejects non-Clang C and C++ compilers.

## Command-line tools

### Check Basic-C syntax

```sh
./build/bac-check examples/hello.bac
```

The checker runs the lexer and parser, prints source-positioned diagnostics,
and exits with status code `0` only when both stages succeed.

### Inspect lexer tokens

```sh
./build/bac-lex examples/hello.bac
```

## Frontend documentation

- [Lexer contract and token reference](LEXER.md)
- [Parser grammar, AST, and integration API](PARSER.md)

## Initial language keywords

`fn`, `fn-thread`, `import`, `struct`, `enum`, `type`, `export`,
`let`, `var`, `const`, `extern`, `if`, `else`, `while`, `for`,
`in`, `loop`, `block`, `guard`, `match`, `return`, `break`,
`continue`, `null`, `self`, `true`, `false`, `from`, and `upto`.

## Continuous integration

GitHub Actions configures the project with Clang, builds all targets, and runs
the lexer and parser test suites. Test assertions are explicitly kept enabled,
including in Release configurations.
