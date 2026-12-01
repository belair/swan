# Swan parser

The Swan parser is a C++17 recursive-descent parser. It consumes the shared `basicc::Token` stream emitted by the Swan lexer and produces the AST consumed by semantic analysis.

## Frontend integration

```cpp
#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <utility>

basicc::Lexer lexer(source, "main.swan");
auto lexed = lexer.tokenize();

if (!lexed.ok()) {
    // Report lexical diagnostics and stop.
    return;
}

basicc::parser::Parser parser(std::move(lexed.tokens));
auto parsed = parser.parse();

if (!parsed.ok()) {
    // Report parser diagnostics. Do not run semantic analysis.
}
```

The parser consumes `Newline`, `Indent`, and `Dedent` tokens. It guarantees forward progress during recovery, preserves enclosing `Dedent` tokens, and accumulates source-positioned diagnostics.

The parser has a libFuzzer harness in `tests/parser_fuzz.cpp`. With Clang, configure using `-DBASIC_C_ENABLE_FUZZING=ON` and build `basicc_parser_fuzz`. The CI smoke test seeds it with representative declarations, generics, destructuring, and trait/implementation syntax.

## Grammar surface

The parser handles the following syntax using indentation-delimited blocks and no braces or colon separators:

- `let`, `var`, and `const` declarations with inferred or explicit types and required initializers.
- Functions, typed parameters, return annotations, `extern`, `async`, and `thread_fn`; operator overload declarations using `operator <symbol>(...)`.
- Dotted imports with optional aliases, exports, type aliases (including nested generic RHS types), namespaces, structs, classes, unions, root aggregates, enums, and enum payload declarations.
- `public`, `internal`, `protected`, and `private` declaration modifiers are preserved as AST visibility metadata.
- `if` / `else if` / `else`, `guard` / `else`, `while`, `loop`, `for` / `in`, and `for` / `upto`.
- `match` / `case`, `switch` as a match alias, `try` / `catch` clauses (including typed bindings and catch-all clauses), return, break, continue, pass, and nested blocks.
- `static`, `inline`, `final`, `pre`, and `post` declaration modifiers are retained as AST metadata.
- Generic function, struct, and enum declarations; generic parameters may declare `is` constraints joined with `&`. Qualified and nested generic type annotations, explicit generic call arguments (including nested types), optional type suffixes, and array type suffixes.
- Trailing commas in call arguments, function parameters, enum payloads, and array literals.
- Default function parameter expressions (required parameters cannot follow defaults), duplicate-parameter diagnostics, and guarded `match` / `case` arms.
- Range expressions and range match patterns, plus preserved `class` and `union` aggregate tags.
- Tuple and array destructuring declarations and `for` loop bindings, expression-bodied `fn(...) => expression` and block-bodied `fn(...)` lambdas, array and tuple literals (including empty and singleton tuples), calls, member access, optional member access, indexing, optional indexing, grouping, unary and postfix operators, and assignment expressions.
- Logical, bitwise, equality, comparison, shift, arithmetic, integer-division, remainder, and exponentiation operators.

Example:

```swan
import std

const limit int = 10

struct Player
    health int
    speed float

enum State
    Ready
    Busy

async fn fetch_player(id int) -> Player
    return await load_player(id)

fn main()
    let values Array<Int> = [1, 2, 3]
    var total int = 0

    for value in values
        total += value

    if total > limit
        print(total)
    else
        pass

    match total
        case 0
            print("empty")
        case 6
            print("complete")
```

## Expression precedence

Expressions use a layered precedence parser. From lower to higher precedence:

1. Assignment (right associative).
2. Null coalescing (right associative).
3. Logical OR.
4. Logical XOR.
5. Logical AND.
6. Bitwise OR.
7. Bitwise XOR.
8. Bitwise AND.
9. Equality.
10. Comparison, membership, ranges, and type tests/casts.
11. Shifts.
12. Addition and subtraction.
13. Multiplication, division, remainder, and integer division.
14. Prefix unary operators.
15. Exponentiation (right associative).
16. Calls, member access, indexing, and postfix operators.

Exponentiation binds more tightly than a leading unary sign, so `-2 ** 3` parses as `-(2 ** 3)`.

## AST and diagnostics

The AST is defined in `include/basicc/parser/AST.hpp`. Expressions and statements own their children. The parser preserves optional postfix-access information in the AST instead of encoding it into member names.

Generic declaration parameters and their `is` constraints are retained in `Stmt::genericParameters`. For example, `fn compare<T is Comparable & Equatable>(left T, right T)` and `struct Box<T>` are represented without losing constraint metadata. Generic function parameters are bound during semantic analysis, call-site type arguments are inferred or accepted explicitly, trait constraints are resolved, and concrete generic functions are specialized before backend lowering. Generic type declaration instantiation remains limited.

The parser returns a `ParseResult` containing the program and diagnostics. Default parameter expressions are retained in the AST; semantic analysis checks their types and permits calls to omit trailing defaulted arguments. A failed parse may contain a partial AST for diagnostic tooling, but semantic analysis must only consume a successful result. The preferred semantic analyzer entry point accepts the `ParseResult` directly.

## Parsed features with downstream limitations

The parser preserves these constructs in the AST, but their full semantic or backend behavior is not yet complete:

- Closure capture analysis and lambda semantic/code-generation support are not implemented. Both expression-bodied and block-bodied lambda syntax are preserved in the parser AST. Tuple/array destructuring syntax is parsed, but destructuring semantic/code generation support remains incomplete.
- Exception-handler semantic analysis, exception propagation, and runtime lowering. `try` / `catch` syntax is represented in the AST.
- Member-level attributes and access-control enforcement. Visibility modifiers are parsed and retained, but semantic access checks are not implemented.
- Namespace code generation and module/import loading remain incomplete. Basic namespace declaration, qualified lookup, and visibility checks are handled by semantic analysis.
- Semantic meaning and enforcement for declaration modifiers, plus operator overload resolution and lowering. Operator declarations and the currently recognized modifiers are retained in the AST.

A successful parse guarantees syntactic recognition and AST preservation only. It does not imply that semantic analysis, IR lowering, runtime behavior, or code generation already implements every construct.
