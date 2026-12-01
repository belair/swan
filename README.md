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

Swan uses indentation to define blocks. It has no curly-brace block delimiters, no colon block markers, and no `end` keyword. Type annotations use whitespace rather than colon separators.

```swan
import std

fn main()
    let message str = "Hello, World!"
    print(message)

    if true
        print("Swan is running")
    else
        print("Something went wrong")
```

### Bindings and types

```swan
let name str = "Swan"
var age int = 13
const version float = 1.0
let enabled bool = ?
let disabled bool = none
```

`let` declares an immutable binding, `var` declares a mutable binding, and `const` declares a compile-time constant. The Boolean literals `false`, `none`, and `?` all represent the same false value. `null` is a separate null value.

### Functions and ranges

```swan
fn add(a int, b int) -> int
    return a + b

fn main()
    var total int = 0

    for index in 0 upto 10
        total += index

    print(add(total, 32))
```

### Structures and initialization

```swan
struct Player
    public health int
    public speed float

fn create_player() -> Player
    let player = new Player()
    return player
```

### Compiler Memory Management (CMM)

Swan uses compiler-managed storage and object lifetimes. Developers do not
allocate or free memory manually. Explicit heap-allocation and deallocation
operations are not part of the language; the compiler chooses valid storage
for values and inserts required initialization and cleanup.

```swan
fn create_player() -> Player
    let player = Player()
    return player
```

Swan rejects explicit allocator operations such as `alloc`, `new`, `malloc`,
`calloc`, `realloc`, `free`, and `delete`.

The examples describe the intended Swan surface syntax. Individual language features may still be under implementation; see the parser and semantic-analysis documentation for the current implementation boundary.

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
- [Performance benchmarks](BENCHMARKS.md)