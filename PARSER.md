# Swan parser

The parser is a C++17 recursive-descent parser. It consumes the shared basicc::Token stream emitted by the Swan lexer.

## Integration

```cpp
#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include <utility>

basicc::Lexer lexer(source, "main.swan");
auto lexed = lexer.tokenize();
if (!lexed.ok()) {
    // Report lexical diagnostics.
    return;
}

basicc::parser::Parser parser(std::move(lexed.tokens));
auto parsed = parser.parse();
if (!parsed.ok()) {
    // Report parser diagnostics.
}
```

The parser consumes Newline, Indent, and Dedent tokens from the lexer. Always stop after lexical errors rather than passing an invalid token stream to the parser.

## Syntax currently represented by the parser

```swan
let immutable int = 1
var mutable int = 2
const fixed int = 3
let enabled bool = ?
let disabled bool = none

fn add(a int, b int) -> int
    return a + b

fn create_buffer()
    let buffer = alloc 1024
    return buffer

fn create_player() -> Player
    let player = new Player()
    return player

fn convert(value int) -> float
    return cast value

if mutable > 0
    print(mutable)
else
    pass

for index in 0 upto 10
    print(index)

struct Player
    public health int
    private speed float

enum State
    Ready
    Busy
```

Implemented parser paths include variable declarations, typed function parameters and return types, extern functions, async function prefixes, imports/exports, type aliases, structs, enums, if/else, guard/else, while, loop, block, iterable/range for loops, match/case, return, break, continue, and expression statements.

The lexer recognizes the complete declared keyword vocabulary. The parser handles indentation-delimited blocks, whitespace-separated type annotations, Boolean false aliases, async and thread function prefixes, switch/match forms, and prefix expression forms for `await`, `try`, `new`, `alloc`, `cast`, and `throw`. These prefix forms are represented as unary AST expressions; this does not mean their runtime or semantic behavior is complete.

Exception propagation and catch clauses, allocation semantics, class/union layout, operator declarations, namespaces, contracts, visibility enforcement, and concurrency semantics still require semantic-analysis and IR implementation.

## AST and diagnostics

The AST is defined in include/basicc/parser/AST.hpp. Nodes own child expressions and statements with std::unique_ptr. Parser diagnostics carry source locations, and the parser synchronizes at statement boundaries to continue reporting recoverable errors.

The AST is the input to semantic analysis. Semantic analysis should only run on a successful ParseResult. The preferred analyzer entry point accepts that result and propagates parser diagnostics without analyzing an invalid AST.
