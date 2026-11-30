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
- Indented `if`, `else`, `else if`, `while`, `loop`, `for name in expression`, and explicit `block` statements.
- `return`, `break`, and `continue`.
- Named `import`, `export`, `type`, `struct`, and `enum` declarations.
- Assignment, logical, equality, comparison, arithmetic, unary, call, member-access, and index expressions.
- Colon command calls such as `log: Hello, World!`; the rest of that logical line becomes one string argument. Parenthesized calls use regular expression arguments, such as `print(message)`.

## AST and diagnostics

The public AST is in `include/basicc/parser/AST.hpp`. Expression and statement nodes own their children with `std::unique_ptr`; each node stores its source location. ParseResult::ok() is true only when no parser diagnostics were generated. Diagnostics include a message and source location, and the parser attempts line-boundary synchronization after errors.

The lexer reserves additional keywords including `guard`, `match`, `from`, and `upto`. Their full grammar has not yet been specified, so they are not silently interpreted as ordinary identifiers; define their syntax before adding AST semantics.
