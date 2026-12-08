# Swan

Swan is an indentation-based programming language with a compact, typed syntax.
Blocks are defined by indentation. Swan does not use braces, colons, or end
markers to delimit blocks. Source files use the `.swan` extension.

## Project status

The repository contains a C++ lexer, recursive-descent parser, semantic
analyzer, Swan-specific IR, IR verifier, optimizer, and a transitional C
code-generation backend. The `swanc` driver currently validates source and
produces optimized Swan IR. Native LLVM code generation, LLD linking, runtime
integration, and executable emission are the next compiler milestones.

## Target compiler pipeline

```text
.swan source
    -> Lexer.cpp
    -> Parser.cpp
    -> Sema.cpp
    -> LLVMIR.cpp
    -> LLVM.cpp
    -> Linker.cpp (LLD)
    -> Emitter.cpp
    -> Native executable
```

Swan will use LLVM libraries directly for LLVM IR construction, optimization,
and target machine-code generation. LLD will link native object files. Swan
source compilation will not invoke Clang, GCC, or another compiler driver.
Building the `swanc` C++ application still requires a host C++ toolchain.

See [the LLVM backend design](docs/LLVM_BACKEND_DESIGN.md) for the detailed
architecture and implementation milestones.

## Language preview

Swan uses indentation to define blocks. It has no curly-brace block delimiters,
no colon block markers, and no `end` keyword. Type annotations use whitespace
rather than colon separators.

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

`let` declares an immutable binding, `var` declares a mutable binding, and
`const` declares a compile-time constant. The Boolean literals `false`,
`none`, and `?` all represent the same false value. `null` is a separate
null value.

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
    let player = Player()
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

Swan rejects explicit allocator operations such as `alloc`, `new`,
`malloc`, `calloc`, `realloc`, `free`, and `delete`.

The examples describe the intended Swan surface syntax. Individual language
features may still be under implementation; see the parser and semantic-analysis
documentation for the current implementation boundary.

## Requirements

- CMake 3.16 or newer
- C++17-capable host toolchain to build the compiler
- LLVM development libraries and CMake package configuration
- LLD for native executable linking

Clang is not required as a compiler driver for Swan programs. It may be used
as one possible host C++ compiler when building the `swanc` application.

## Build and test

The LLVM backend integration is in progress. Build instructions will be
updated when the CMake project links the supported LLVM components.

## Command-line tools

```sh
./build/swanc examples/hello.swan
./build/swan-lex examples/hello.swan
```

## Documentation

- [Swan language learning guide](docs/SWAN_LEARNING_GUIDE.md)
- [Lexer](LEXER.md)
- [Parser](PARSER.md)
- [Semantic analysis](SEMANTIC.md)
- [Compiler pipeline](docs/COMPILER_PIPELINE.md)
- [LLVM backend architecture](docs/LLVM_BACKEND_DESIGN.md)
- [Intermediate representation](docs/IR.md)
- [Performance benchmarks](BENCHMARKS.md)
- [SwanUI declarative UI library](stdlib/SWANUI.md)
