# Swan

Swan is an indentation-based programming language with a compact, typed syntax. Blocks are defined by indentation. Swan does not use braces, colons, or end markers to delimit blocks. Source files currently use the .bac extension during the transition.

## Project status

The repository contains a C++17 lexer, recursive-descent parser, semantic analyzer, Swan IR, IR verifier, optimizer, and end-to-end compiler orchestration. The implemented pipeline validates source and produces optimized IR. Native code generation, complete static type inference, ABI/runtime support, module linking, and a complete standard library are not implemented. Swan is not yet a native executable compiler.

## Compiler pipeline

```text
.bac source
    -> Swan lexer
    -> Swan parser
    -> semantic analysis
    -> Swan IR
    -> IR verification
    -> IR optimization
    -> native code generation [planned]
```

## Language preview

```swan
import std

fn main()
    let age int = 13

    if age < 13
        print("Too young")
    else
        print("Welcome")
```

Typed declarations use whitespace between the name and type. Functions use typed parameters and an arrow for the return type:

```swan
fn add(a int, b int) -> int
    return a + b

var total int = add(20, 22)
```

Ranges use upto:

```swan
for index in 0 upto 10
    print(index)
```

The literals false, none, and ? all represent Boolean false. null is a separate null literal.

## Requirements

- CMake 3.16 or newer
- Clang and clang++ with C++17 support
- Git

## Build and test

```sh
git clone https://github.com/lstudiolab/swan.git
cd swan

cmake -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The CMake project requires Clang for both C and C++.

## Command-line tools

```sh
./build/bac-check examples/hello.bac
./build/bac-lex examples/hello.bac
```

bac-check runs lexing, parsing, semantic analysis, IR generation, verification, and optimization. bac-lex prints token positions, kinds, and lexemes.

## Documentation

- [Lexer](LEXER.md)
- [Parser](PARSER.md)
- [Semantic analysis](SEMANTIC.md)
- [Compiler pipeline](docs/COMPILER_PIPELINE.md)
- [Intermediate representation](docs/IR.md)
