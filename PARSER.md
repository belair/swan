# Basic-C parser

The parser is a C++17 recursive-descent parser that consumes the lexer-owned
`basicc::Token` stream directly. It does not tokenize source text and does not
define a parallel token type.

## Integration

```cpp
#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <utility>

basicc::Lexer lexer(source, "main.bac");
auto lexed = lexer.tokenize();

if (!lexed.ok()) {
    // Report lexed.errors with source locations.
    return;
}

basicc::parser::Parser parser(std::move(lexed.tokens));
auto parsed = parser.parse();

if (!parsed.ok()) {
    // Report parsed.diagnostics with source locations.
}
```

The parser accepts the lexer's `Newline`, `Indent`, `Dedent`, and
`EndOfFile` layout tokens. Check `LexResult` before parsing; lexical and
parser diagnostics are separate.

## Command-line syntax checking

After building, validate a source file with:

```sh
./build/bac-check path/to/file.bac
```

The command runs the lexer, parser, and semantic analyzer. Parser diagnostics are
forwarded through the semantic-analysis entry point. Diagnostics include the
source filename, one-based line, and one-based column. Exit codes are:

- `0`: lexing, parsing, and implemented semantic checks succeeded.
- `1`: source contains a lexical, parser, or semantic error.
- `2`: command usage or file I/O error.

## Grammar currently implemented

- Variable declarations: `let: name = expression`,
  `var: name: Type = expression`, and `const: ...`.
- Functions: `fn: name(parameters) -> ReturnType`, optional parameter type
  annotations, and `extern fn: ...` declarations without bodies.
- Indented `if` / chained `else if` / `else`, `guard` / optional `else`,
  `while`, `loop`, `for name in expression`,
  `for name from start upto end`, and explicit `block` statements.
- `match: expression` with indented `pattern:` arms. Each arm owns an
  indented statement block. `_` is currently parsed as an identifier pattern;
  wildcard semantics belong to a later semantic-analysis stage.
- `return`, `break`, and `continue`.
- `import: name from module`, `export: name`, `type: Alias = ExistingType`,
  and indented `struct` / `enum` declarations. Struct members use
  `field: Type` (optionally initialized); enum bodies contain variant names.
- Assignment, logical, equality, comparison, arithmetic, unary, call,
  member-access, and index expressions.
- Colon command calls such as `log: Hello, World!`; the rest of that logical
  line becomes one string argument. Parenthesized calls use regular expression
  arguments, such as `print(message)`.

## AST and diagnostics

The public AST is in `include/basicc/parser/AST.hpp`. Expression and statement
nodes own their children with `std::unique_ptr`; each node stores its source
location. `ParseResult::ok()` is true only when no parser diagnostics were
generated.

Diagnostics contain a message and source location. The parser attempts
line-boundary synchronization after errors so it can report more than one
problem in a source file.

The AST currently represents:

- Struct fields as `Field` nodes and enum members as `Variant` nodes.
- Range-loop lower and upper bounds in `Stmt::expression` and
  `Stmt::condition`, with `Stmt::annotation == "range"`.
- Iterable loops with `Stmt::annotation == "in"`.
- Match subjects in `Stmt::expression`; each arm is a `MatchArm` child in
  `Stmt::body`, and its pattern is stored in `Stmt::pattern`.

## Tests

The parser smoke test passes source through the repository lexer and directly
into the parser. CI keeps C++ assertions enabled in test targets even when the
overall build type is Release.
