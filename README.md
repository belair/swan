# Basic-C

Basic-C is an indentation-based programming language using the `.bac` file extension.

## Compiler architecture

The compiler is written in C++. The Basic-C frontend translates `.bac` source into C or C++ source, then invokes **Clang** to produce native machine code. Clang is the backend compiler; Basic-C does not implement its own machine-code generator.

```text
.bac source
    -> Basic-C lexer (C++)
    -> Basic-C parser (C++)
    -> semantic analysis
    -> C/C++ code generation
    -> Clang
    -> native executable
```

## Lexer interface for parser integration

Parser implementations should include:

- `basicc/Token.hpp` for `TokenKind`, `Token`, and `SourceLocation`.
- `basicc/Lexer.hpp` for `Lexer`, `LexResult`, and `LexError`.

Minimal use:

```cpp
#include "basicc/Lexer.hpp"

basicc::Lexer lexer(sourceText, "main.bac");
basicc::LexResult result = lexer.tokenize();

if (!result.ok()) {
    // Report result.errors before parsing.
}
const std::vector<basicc::Token>& tokens = result.tokens;
```

Token streams include `Newline`, `Indent`, and `Dedent` so the parser can construct indentation-based blocks. Every token carries a 1-based line and column. The stream always ends with `EndOfFile`.

See [LEXER.md](LEXER.md) for the complete lexer token contract, diagnostics, and supported lexical forms.

## Parser tests

The parser integration test sends tokens produced by the repository lexer directly into the parser:

```sh
cmake --build build
ctest --test-dir build --output-on-failure
```

## Build with Clang

Requirements: CMake 3.16+, and Clang/LLVM with a C++17 standard library.

```sh
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang
cmake --build build
```

Run the lexer:

```sh
./build/bac-lex examples/hello.bac
```

## Initial language keywords

`fn`, `fn-thread`, `import`, `struct`, `enum`, `type`, `export`, `let`, `var`, `const`, `extern`, `if`, `else`, `while`, `for`, `in`, `loop`, `block`, `guard`, `match`, `return`, `break`, `continue`, `null`, `self`, `true`, `false`, `from`, and `upto`.

Colon-based function calls such as `log: Hello, World!` are part of the language syntax. The parser defines their grammatical interpretation.
