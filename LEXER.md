# Basic-C lexer

The lexer is a stateful C++17 frontend component. It turns `.bac` source text
into the shared `basicc::Token` stream consumed by
`basicc::parser::Parser`. Its design adopts Swift's incremental, stateful
lexer model while preserving Basic-C's indentation tokens and parser contract.

## Public API

```cpp
#include "basicc/Lexer.hpp"

basicc::Lexer lexer(sourceText, "main.bac");

// Incremental scanning and cached one-token lookahead.
const basicc::Token& next = lexer.peekNextToken();
basicc::LexerState checkpoint = lexer.saveState();
basicc::Token consumed = lexer.nextToken();

// Restore a speculative scan on this lexer instance.
lexer.restoreState(checkpoint);

// Batch adapter for the parser; always starts from the beginning.
basicc::LexResult result = lexer.tokenize();
if (result.ok()) {
    basicc::parser::Parser parser(std::move(result.tokens));
    auto parsed = parser.parse();
}
```

## Architecture

- **Stateful scanning:** the lexer owns its source position, indentation stack,
  pending tokens, diagnostics, and EOF state.
- **Incremental token production:** `nextToken()` scans only as far as needed
  to produce one token.
- **Cached lookahead:** `peekNextToken()` scans at most one token ahead and
  returns the same token until consumed.
- **Checkpointing:** `saveState()` captures the complete scanner state;
  `restoreState()` restores it for speculative parsing and editor tooling.
  Checkpoints are intended for the lexer instance and source that created them.
- **Trivia handling:** spaces, tabs, blank lines, and comments are consumed
  without becoming ordinary tokens. Physical line endings remain Newline
  tokens because Basic-C's parser uses them.
- **Batch compatibility:** `tokenize()` resets the scanner and drains the
  incremental interface through EndOfFile. Existing parser integration is
  unchanged.

The parser must receive the lexer's token vector. Do not create a second token
enum or translate token kinds between the lexer and parser.

## Token stream contract

- Every stream ends with exactly one `EndOfFile` token.
- LF, CRLF, and standalone CR line endings each produce one `Newline` token
  outside parentheses, brackets, and braces. Newlines and indentation inside
  grouped expressions/array literals are treated as continuation whitespace.
  A final non-empty source line without a line ending receives a synthetic
  `Newline`.
- Indented blocks are represented by `Indent` and `Dedent`.
- Blank and comment-only lines do not change indentation levels.
- Indentation uses spaces or tabs. A tab advances indentation to the next
  four-column boundary. Mixing spaces and tabs on a non-blank code line is
  diagnosed.
- Indentation must return to a previously seen level. Invalid dedents produce
  diagnostics.
- Parentheses, square brackets, and braces are tracked as nested delimiters.
  Unmatched closing delimiters and unclosed opening delimiters produce
  source-positioned diagnostics. This includes nested array and index forms.
- Tokens and diagnostics carry start and end source locations. Offsets are
  zero-based UTF-8 byte offsets; line and column values are one-based. Columns
  currently count UTF-8 bytes, not Unicode grapheme clusters.
- UTF-8 is validated while scanning non-ASCII identifiers. Identifiers support
  ASCII plus a broad set of Latin, Greek, Cyrillic, Hebrew, Arabic, Indic,
  Southeast Asian, Hangul, Japanese, and CJK letter ranges. Combining marks
  and several script-specific decimal digit ranges are allowed after the first
  character. This is a practical Unicode subset, not a generated, complete Unicode
  XID_Start/XID_Continue implementation.
- `String` token lexemes contain decoded string contents. Other token lexemes
  contain their source spelling.
- Lexical errors are available in `LexResult::errors`; malformed characters
  and unterminated strings also produce `Error` tokens.

## Recognized lexical forms

### Keywords

`fn`, `fn-thread`, `import`, `struct`, `enum`, `type`, `export`,
`let`, `var`, `const`, `extern`, `if`, `else`, `while`, `for`,
`in`, `loop`, `block`, `guard`, `match`, `return`, `break`,
`continue`, `null`, `self`, `true`, `false`, `from`, and `upto`.

### Literals and identifiers

- Identifiers begin with an ASCII letter or underscore, or a supported Unicode
  identifier-start scalar. Continuation characters include letters, digits,
  underscores, and selected combining marks. See the Unicode limitations above.
- Integer literals support decimal, hexadecimal (`0x`), binary (`0b`), and
  octal (`0o`) bases. Underscores may separate digits but cannot lead, trail,
  or repeat.
- Floating-point literals support decimal fractions (including `42.`), scientific
  exponents with signs, leading-dot forms such as `.5e-2`, and hexadecimal
  significands with binary exponents such as `0x1.fp3`.
- Malformed radix prefixes, digit separators, and exponents produce lexical
  diagnostics and `Error` tokens.
- Single-quoted and double-quoted strings are supported; triple-double-quoted
  strings may span multiple physical lines.
- Raw strings use Rust-style `r"..."` / `r#"..."#`, Swift-style `#"..."#` /
  `##"..."##` (including triple-quoted multiline forms), and C++-style
  `R"tag(...)tag"` delimiters. Raw strings preserve backslashes and newlines.
- Unicode escapes support Swift-style `\u{1F600}` and fixed-width C++-style
  `\u03A9` / `\U0001F600`; valid Unicode scalar values are encoded as UTF-8.
- String escapes: `\n`, `\r`, `\t`, `\0`, `\\`, `\"`, and `\'`.
- `#` and `//` begin line comments.
- `/* ... */` block comments may span lines and nest recursively.
- Unterminated block comments and string forms are diagnosed at their opening
  source location.

### Operators and punctuation

Square brackets are emitted as `LeftBracket` and `RightBracket`; commas remain
`Comma` tokens. Arrays are therefore represented naturally as nested token
sequences, for example `[1, 2, [3, 4]]`. The lexer validates balanced delimiters
but leaves array-literal grammar and type checking to the parser and semantic
analyzer.


`:`, `,`, `.`, `()`, `[]`, `{}`, `+`, `-`, `*`, `/`, `%`,
`=`, `==`, `!`, `!=`, `<`, `<=`, `>`, `>=`, `&&`, `||`, `->`, `=>`,
`+=`, `-=`, `*=`, `/=`, `%=`, `&`, `|`, `^`, `~`, `&=`, `|=`, `^=`,
`<<`, `>>`, `<<=`, `>>=`, `?`, `??`, `??=`, `?.`, `?[`, `::`, `;`, `..`,
`..<`, `..=`, `...`, `<=>`, `.*`, and `->*`. Swift-style custom operator
runs are emitted as `CustomOperator` when they are not a built-in token.

Function and command call syntax remains colon-based, for example
`log: Hello, World!`. The lexer emits the colon and following source tokens;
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

For Clang libFuzzer builds, enable the optional target:

```sh
cmake -S . -B build-fuzz \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DBASIC_C_ENABLE_FUZZING=ON
cmake --build build-fuzz --target basicc_lexer_fuzz
./build-fuzz/basicc_lexer_fuzz corpus/ -max_len=4096
```

The fuzz harness checks token ordering, source-range bounds, diagnostic-range
bounds, and the single-EOF stream invariant while AddressSanitizer and
UndefinedBehaviorSanitizer instrument the harness.
