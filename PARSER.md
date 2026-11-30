# Basic-C parser

The parser is a C++17 recursive-descent parser that consumes the lexer-owned `basicc::Token` stream directly. It does not tokenize source text and does not define a parallel token type.

## Integration

```cpp
#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

basicc::Lexer lexer(source, "main.bac");
auto lexed = lexer.tokenize();
if (!lexed.ok()) { /* Report lexed.errors with source locations. */ }
basicc::parser::Parser parser(std::move(lexed.tokens));
auto parsed = parser.parse();
if (!parsed.ok()) { /* Report parsed.diagnostics with source locations. */ }
```

The parser accepts the lexer's Newline, Indent, Dedent, and EndOfFile layout tokens. Check LexResult first; lexical and parser diagnostics remain separate.

## Grammar currently implemented

- Variable declarations: `let: name = expression`, `var: name: Type = expression`, and `const: ...`.
- Functions: `fn: name(parameters) -> ReturnType`, optional parameter type annotations, and `extern fn: ...` declarations without bodies.
- Indented `if` / chained `else if` / `else`, `guard` / optional `else`, `while`, `loop`, `for name in expression`, `for name from start upto end`, and explicit `block` statements.
- `match: expression` with indented `pattern:` arms; each arm owns an indented statement block. `_` is currently parsed as an identifier pattern for a future wildcard semantic pass.
- `return`, `break`, and `continue`.
- `import: name from module`, `export: name`, `type: Alias = ExistingType`, and indented `struct` / `enum` declarations. Struct members use `field: Type` (optionally initialized); enum bodies contain variant identifiers.
- Assignment, logical, equality, comparison, arithmetic, unary, call, member-access, and index expressions.
- Colon command calls such as `log: Hello, World!`; the rest of that logical line becomes one string argument. Parenthesized calls use regular expression arguments, such as `print(message)`.

## AST and diagnostics

The public AST is in `include/basicc/parser/AST.hpp`. Expression and statement nodes own their children with `std::unique_ptr`; each node stores its source location. ParseResult::ok() is true only when no parser diagnostics were generated. Diagnostics include a message and source location, and the parser attempts line-boundary synchronization after errors.

`guard`, `match`, `from`, and `upto` are parsed. Struct fields are emitted as `Field` nodes and enum members as `Variant` nodes. Range loops store the lower bound in `Stmt::expression`, the upper bound in `Stmt::condition`, and set `Stmt::annotation` to `range`. Iterable loops set the annotation to `in`. Match statements store their subject in `Stmt::expression` and each arm as a `MatchArm` child in `Stmt::body`; the arm pattern is in `Stmt::pattern`.
