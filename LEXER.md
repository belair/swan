# Basic-C lexer

The lexer is a C++17 frontend component. It turns `.bac` source text into the shared
`basicc::Token` stream consumed directly by `basicc::parser::Parser`.

## Public API

```cpp
#include "basicc/Lexer.hpp"

basicc::Lexer lexer(sourceText, "main.bac");
basicc::LexResult result = lexer.tokenize();

for (const auto& error : result.errors) {
    // error.filename, error.location, and error.message
}

if (result.ok()) {
    basicc::parser::Parser parser(std::move(result.tokens));
    auto parsed = parser.parse();
}
```

The parser must receive the lexer's token vector. Do not create a second token
enum or translate token kinds between the lexer and parser.

## Token stream contract

- Every stream ends with exactly one `EndOfFile` token.
- LF, CRLF, and standalone CR line endings each produce one `Newline` token.
  A final non-empty source line without a line ending receives a synthetic
  `Newline`.
- Indented blocks are represented by `Indent` and `Dedent`.
- Blank and comment-only lines do not change indentation levels.
- Indentation uses spaces or tabs. A tab advances indentation to the next four-column boundary.
  Mixing spaces and tabs on a non-blank code line is diagnosed.
- Indentation must return to a previously seen level. Invalid dedents produce
  diagnostics.
- Token locations use one-based line and column values and a zero-based byte offset.
  Columns count source bytes, not Unicode code points; identifiers are ASCII-only.
- `String` token lexemes contain decoded string contents. Other token lexemes
  contain their source spelling.
- Lexical errors are available in `LexResult::errors`; malformed characters and
  unterminated strings also produce `Error` tokens so downstream tools can
  recover without silently losing the invalid source.

## Recognized lexical forms

### Keywords

`fn`, `fn-thread`, `import`, `struct`, `enum`, `type`, `export`,
`let`, `var`, `const`, `extern`, `if`, `else`, `while`, `for`,
`in`, `loop`, `block`, `guard`, `match`, `return`, `break`,
`continue`, `null`, `self`, `true`, `false`, `from`, and `upto`.

### Literals and identifiers

- Identifiers begin with an ASCII letter or underscore and continue with ASCII
  letters, digits, or underscores.
- Integer literals contain decimal digits.
- Floating-point literals contain digits, a decimal point, and at least one
  digit after the point.
- Single-quoted and double-quoted strings are supported.
- String escapes: `\n`, `\r`, `\t`, `\0`, `\\`, `\"`, and `\'`.
- `#` and `//` begin comments that continue to the end of the line.

### Operators and punctuation

`:`, `,`, `.`, `()`, `[]`, `{}`, `+`, `-`, `*`, `/`, `%`,
`=`, `==`, `!`, `!=`, `<`, `<=`, `>`, `>=`, `&&`, `||`, and `->`.

Function and command call syntax remains colon-based, for example
`log: Hello, World!`. The lexer emits the colon and the following source tokens;
the parser decides how the remainder of a command-call line is interpreted.

## Build and test

Clang is required by the repository CMake configuration:

```sh
cmake -S . -B build \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

The `basicc_lexer_tests` target covers reserved words, operators, indentation,
locations, comments, strings, malformed input, and EOF behavior. GitHub Actions
runs the same Clang build and test commands on pushes and pull requests.
