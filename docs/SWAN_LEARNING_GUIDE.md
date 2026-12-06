# Swan Language Learning Guide

> **Repository guide for the language and compiler as implemented in this repository.**
> This document distinguishes syntax accepted by the lexer/parser from features that
> are semantically checked, lowered, or executable. A parsed construct is not
> automatically a fully implemented runtime feature.

## 1. What Swan is

Swan is a statically typed, indentation-based programming language. Source files use
the `.swan` extension. Indentation delimits blocks; Swan does not use braces, colon
block markers, or `end` terminators.

The compiler is implemented in C++17. Its frontend and middle-end are Swan-specific.
The native backend uses LLVM APIs for LLVM IR construction, optimization, and target
code generation, with a linker/runtime integration for native output.

### Design characteristics

- **Indentation-based syntax:** indentation is structural, not decorative.
- **Static types:** declarations may state a type or infer it from an initializer.
- **Explicit binding mutability:** `let`, `var`, and `const` have different rules.
- **Structured control flow:** functions, branches, loops, matches, and returns.
- **Generic functions and declarations:** generic parameters can carry trait constraints.
- **Compiler-managed memory:** CMM plans storage and lifetime operations; user code is
  not intended to manually allocate or free memory.
- **LLVM native compilation:** Swan source is not intended to be translated to C and
  compiled by a C compiler.

## 2. First program

Create `hello.swan`:

```swan
fn main()
    let message str = "Hello, Swan!"
    print(message)
```

Compile/check it with the compiler:

```sh
swanc hello.swan
```

With no output option, `swanc` validates the compilation pipeline. To request a
native executable:

```sh
swanc hello.swan -o hello
./hello
```

The executable output path activates native output mode. The exact availability of
native output depends on the backend, target toolchain, and runtime being built and
installed correctly.

## 3. Formatting and lexical rules

### Indentation

- Use consistent indentation. Four spaces per level is a practical convention.
- A nested block is indented beneath its owning declaration or control statement.
- The lexer emits `Indent` and `Dedent` tokens to represent block boundaries.
- Mixed tabs and spaces on a non-blank line are diagnosed.
- Blank lines and comment-only lines do not create blocks.
- Newlines inside parentheses and square brackets may be continued without ending
  the surrounding expression.

Correct:

```swan
fn greet(name str)
    if name != ""
        print("Hello, " + name)
    else
        print("Hello")
```

Incorrect Swan-style block syntax:

```text
fn greet(name: str) {
    print(name)
}
```

Swan does not use C/Java-style braces or colon-separated type annotations.

### Comments

The lexer supports line comments beginning with `#` or `//`, and nested block
comments using `/* ... */`.

```swan
# A line comment
// Also a line comment

/*
   A block comment.
   Block comments may nest.
*/
fn main()
    pass
```

A hash followed by a quote can begin a raw string, so not every `#` is a comment
marker.

### Identifiers and source text

Identifiers may contain Unicode characters. The lexer validates UTF-8 and records
source locations. Token offsets are zero-based UTF-8 byte offsets; line and column
numbers are one-based.

## 4. Keywords and reserved words

The lexer recognizes the following vocabulary. Recognition by the lexer does not
guarantee that every word has complete semantic or backend support.

### Core declarations and functions

| Keyword | Purpose |
|---|---|
| `fn` | Function declaration |
| `fn-thread`, `thread_fn` | Thread-function spelling |
| `let` | Immutable binding |
| `var` | Mutable binding |
| `const` | Compile-time constant binding |
| `extern` | External function declaration |
| `struct` | Structure declaration |
| `enum` | Enumeration declaration |
| `type` | Type alias declaration |
| `trait`, `impl` | Trait and implementation vocabulary |
| `operator` | Operator declaration |
| `namespace` | Namespace declaration |
| `export` | Export declaration |
| `import` | Module import |
| `public`, `internal`, `protected`, `private` | Visibility modifiers |

### Control flow

| Keyword | Purpose |
|---|---|
| `if`, `else` | Conditional branching |
| `guard` | Guard with an exit/else block |
| `while` | Conditional loop |
| `for`, `in` | Collection/range iteration |
| `upto` | Upper-bound range iteration |
| `loop` | Unconditional loop |
| `match`, `case` | Pattern matching |
| `switch` | Match-style alias in the parser |
| `return` | Return from a function |
| `break`, `continue` | Loop control |
| `block` | Explicit nested block |
| `pass` | Empty statement |
| `try`, `catch` | Exception-handling syntax |
| `throw`, `rethrow` | Exception propagation vocabulary |

### Values, types, and modifiers

| Keyword | Purpose |
|---|---|
| `true`, `false` | Boolean literals |
| `none`, `?` | Lexically map to the false Boolean token |
| `null` | Distinct null literal |
| `self` | Receiver/self reference |
| `from` | Declaration/import grammar vocabulary |
| `as`, `is` | Cast/type-constraint vocabulary |
| `async`, `await` | Asynchronous function vocabulary |
| `static`, `inline`, `final` | Declaration modifiers |
| `pre`, `post` | Pre/post modifier vocabulary |
| `init`, `then` | Reserved grammar vocabulary |
| `root`, `class`, `union` | Aggregate/type vocabulary |
| `bool`, `int`, `float` | Built-in type spellings |
| `not` | Logical negation spelling |

The lexer also reserves `await`, `async`, `root`, `class`, `case`, `as`,
`is`, `pass`, `try`, `trait`, `impl`, `init`, `throw`, `rethrow`,
`catch`, `then`, visibility words, primitive type words, and several modifier
words as reserved tokens. Some are parsed and represented in the AST while their
full semantic or backend behavior remains incomplete.

**Not keywords:** `alloc`, `new`, `deinit`, and similar allocator/lifetime names
are ordinary identifiers at the lexical level. The semantic phase explicitly
rejects prohibited manual allocation/deallocation and lifetime-hook operations.

## 5. Variables, constants, and types

### Bindings

```swan
let language str = "Swan"  # immutable
var count int = 0          # mutable
const max_items int = 100  # compile-time constant
```

Rules:

- A binding requires an initializer.
- `let` cannot be reassigned.
- `var` can be reassigned.
- `const` is immutable and must satisfy compile-time constant restrictions.
- An omitted type annotation is inferred from the initializer when supported.

```swan
let inferred = 42
var total int = inferred
total += 8
```

### Built-in type spellings

The semantic and IR layers normalize aliases. Common spellings include:

| Concept | Accepted spellings / aliases |
|---|---|
| Integer | `int`, `Int`, `Integer`, `i64` |
| Floating point | `float`, `Float`, `Double`, `f64` |
| Boolean | `bool`, `Bool`, `Boolean` |
| String | `str`, `Str`, `string`, `String` |
| No return value | `void`, `Void` |
| Null | `null`, `Null` |

The current IR maps the common integer type to a 64-bit integer and floating point
to a 64-bit floating-point value. Do not assume that every width-like spelling
accepted by an intermediate type parser is supported uniformly across all
language operations and targets.

### Arrays, tuples, tasks, and function types

The parser supports array and tuple literals, array type suffixes, nested generic
type syntax, and function/lambda syntax. The IR recognizes forms such as
`Array<T>`, `Task<T>`, and `Function<...>`.

```swan
let values Array<Int> = [2, 4, 6]
let pair = (10, "ten")
```

Type syntax is whitespace-separated in declarations:

```swan
let score int = 99
fn square(value int) -> int
    return value * value
```

There is no colon between a variable name and its type.

## 6. Functions and calls

```swan
fn add(left int, right int) -> int
    return left + right

fn main()
    let result = add(20, 22)
    print(result)
```

Rules and supported syntax:

- Parameters use `name Type`.
- Return types follow `-> Type`.
- Functions without an explicit return annotation use the parser's inferred/default
  function return handling; use explicit return types for public interfaces.
- Default parameter expressions are parsed and checked. Required parameters cannot
  follow defaulted parameters.
- Trailing commas are accepted in parameter and call lists.
- `extern fn` declarations are parsed for external functions.
- Operator declarations have dedicated parser syntax.
- `async fn` and thread-function modifiers are represented in function metadata;
  runtime completeness depends on later compiler stages.

Example with a default argument:

```swan
fn greet(name str, punctuation str = "!")
    print("Hello, " + name + punctuation)
```

## 7. Branches, loops, and ranges

### Conditional branches

```swan
if score >= 90
    print("excellent")
else if score >= 60
    print("pass")
else
    print("retry")
```

Conditions for `if`, `while`, and `guard` are checked as Boolean expressions.

### Guard

```swan
fn require_name(name str) -> bool
    guard name != ""
        else
            return false
    return true
```

The supported semantic analysis requires a guard else block that exits the current
path (currently modeled through return in the guard analysis).

### Loops

```swan
fn sum_to(limit int) -> int
    var total int = 0
    for index in 0 upto limit
        total += index

    var n int = 0
    while n < limit
        n += 1

    return total
```

The parser supports `for ... in ...`, `for ... upto ...`, `while`, and
unconditional `loop`. `break` and `continue` are validated against loop context.
String iteration is represented in the current semantic element-type model; support
for other iterable types depends on the implementation of the relevant lowering path.

## 8. Structures, enums, aliases, and patterns

### Structures

```swan
struct Point
    x int
    y int

fn origin() -> Point
    return Point(0, 0)
```

The semantic analyzer records aggregate fields and validates positional construction
and field access for supported cases.

### Enums

```swan
enum Direction
    North
    South
    East
    West
```

Enum variants may also declare payloads in parser syntax. Payload and aggregate
lowering must be checked against the current backend support before relying on a
particular representation.

### Type aliases

```swan
type UserId = int
```

Aliases are resolved during semantic compatibility checks. Cyclic aliases are
diagnosed.

### Match

```swan
fn describe(enabled bool)
    match enabled
        case true
            print("enabled")
        case false
            print("disabled")
```

The parser supports guarded match arms and wildcard patterns (`_`). Semantic
analysis checks Boolean and enum exhaustiveness, duplicate/unreachable arms, and
pattern compatibility for implemented cases. `switch` is parsed as a match alias.

## 9. Generics and traits

Generic function, struct, and enum declarations are represented in the AST.
Generic parameters may carry one or more constraints joined with `&`.

```swan
fn identity<T>(value T) -> T
    return value

fn compare<T is Comparable & Equatable>(left T, right T) -> bool
    return left == right
```

The parser preserves generic constraints. The compiler performs generic function
type inference/specialization and trait-constraint validation for supported
conformances.

**Current boundary:** trait resolution implements built-in primitive/composite
conformances and basic user-defined trait/implementation contract validation.
Required method names, arity, parameter and return type spellings, duplicate
implementations, and unknown targets are checked. Trait method dispatch, associated
types, default methods, generic/blanket implementations, and full orphan/coherence
rules are not implemented. Generic type declaration instantiation is more limited
than generic function specialization.

## 10. Modules, imports, namespaces, and exports

Imports use dotted module names or path-like module names:

```swan
import std
import math
```

The compiler searches the source file's directory, configured module search paths,
and configured standard-library locations. For a module name such as `math`, it
looks for `math.swan`, `math/mod.swan`, or `math/main.swan` under those roots.
Dotted names map to directory separators.

The compiler resolves the dependency graph and combines imported declarations under
namespace nodes. Namespace declarations and qualified references are represented
in semantic analysis. Cross-file module loading exists in the compiler driver, but
all import/export and namespace code-generation cases should still be validated
against the target being used.

`export` declarations identify module-level exports. Aliases on imports are
represented in the AST.

## 11. Macros

Swan has a token-based function-like macro expander. Definitions are collected at
module scope and removed before parsing. Parameters use a dollar prefix and
invocations use `name!(...)`.

```swan
macro twice($value)
    $value + $value

fn main()
    let answer = twice!(21)
    print(answer)
```

Macro arguments are collected as balanced token trees and substituted into the
macro body. Expansion has recursion/output limits and source-located diagnostics.
This is token substitution, **not hygienic macro expansion**: generated identifiers
are not automatically renamed to avoid capture. Avoid macros that depend on
accidental caller-scope name interactions.

## 12. Operators and expression precedence

The lexer recognizes arithmetic, assignment, comparison, logical, bitwise, shift,
range, member, optional-access, and custom-operator tokens. The parser's precedence
layers, from lowest to highest, are:

1. Assignment (right associative)
2. Null coalescing (right associative)
3. Logical OR
4. Logical XOR
5. Logical AND
6. Bitwise OR
7. Bitwise XOR
8. Bitwise AND
9. Equality (`==`, `!=`)
10. Comparison, membership, ranges, and type tests/casts
11. Shifts
12. Addition and subtraction
13. Multiplication, division, remainder, and integer division
14. Prefix unary operators
15. Exponentiation (right associative)
16. Calls, member access, indexing, and postfix operators

Exponentiation binds more tightly than a leading unary sign:
`-2 ** 3` is parsed as `-(2 ** 3)`.

Common examples:

```swan
let arithmetic = 2 + 3 * 4
let power = 2 ** 8
let is_valid = arithmetic >= 10 && power == 256
var count = 5
count += 1
```

The parser also recognizes optional member access (`?.`), optional indexing
(`?[...]`), null-coalescing (`??`), ranges, and compound assignment forms.
Some optional/nullability operations are explicitly rejected by semantic analysis
because payload-aware optional types and null-flow analysis are not complete.
Likewise, parsing an operator is not proof that every operator has valid lowering
for every operand type.

## 13. Memory model: CMM

CMM means **Compiler Memory Management**. The language design does not expose
manual allocator/deallocator operations such as `new`, `malloc`, `free`, or
`delete`. The compiler analyzes value use, escape behavior, storage duration,
and lifetime requirements, then creates a storage plan and inserts internal
lifetime operations where needed.

The current CMM pipeline has analysis, storage planning, verification, and MIR
lowering/insertion of internal operations. Its data includes stack and async-frame
sizes and retain/release/destroy operations. The runtime contains support routines
for managed arrays, iterators, tasks, enums, and allocation headers.

Do not interpret the language-level prohibition on manual memory management as a
claim that the implementation never allocates memory internally. Compiler/runtime
implementation allocations are distinct from source-level allocator APIs. The
backend must preserve the compiler's CMM lifetime plan and must not silently invent
an unsafe storage lifetime.

## 14. Compiler architecture and pipeline

### High-level flow

```text
.swan source
  -> Lexer
  -> Macro expansion
  -> Parser / AST
  -> Module resolution
  -> HIR lowering + verification
  -> Semantic analysis / symbol and type model
  -> Trait resolution
  -> THIR lowering + verification
  -> Swan IR generation
  -> Generic function monomorphization
  -> SIL generation + verification + optimization
  -> Swan IR verification + optimization
  -> MIR construction + verification + optimization
  -> CMM analysis / storage planning / verification / lowering
  -> LLVM IR lowering + verification
  -> LLVM optimization + target code generation
  -> object emission
  -> linker + Swan runtime
  -> final executable
```

### What each layer does

| Layer | Responsibility |
|---|---|
| Lexer | Converts source characters into tokens with locations; handles indentation, literals, comments, and lexical diagnostics. |
| Macro expansion | Expands token macros before parsing. |
| Parser / AST | Builds structured declarations, statements, expressions, and source locations. |
| Module resolver | Loads imports, resolves module dependencies, and reports missing/cyclic or invalid module relationships. |
| HIR | Preserves source-oriented structure in a compiler-owned intermediate representation; verifies structural invariants. |
| Semantic analysis | Creates scopes and symbols, resolves names, checks types, calls, declarations, and control-flow rules. |
| Trait resolution | Checks generic substitutions against supported trait conformances and implementation contracts. |
| THIR | Attaches semantic types, resolved symbol identities, and function parameter symbol IDs to HIR nodes. |
| Swan IR | Represents functions, values, instructions, and control-flow blocks for compiler transformations. |
| Monomorphization | Clones generic functions for concrete type substitutions and rewrites generic calls. |
| SIL | A higher-level lowered IR with SSA-like values and explicit control flow; it has verification and optimization passes. |
| MIR | A lower-level representation with locals, basic blocks, statements, and terminators, suitable for storage analysis. |
| CMM | Computes storage/lifetime facts, builds and verifies plans, then lowers internal retain/release/destroy operations. |
| LLVM backend | Converts compiler IR/semantic information into verified LLVM IR, optimizes it, and emits target objects. |
| Linker/emitter | Produces the requested artifact, links runtime/platform dependencies, and owns final output handling. |

### Implemented integration versus target backend

The production `Compiler::compile` path currently invokes the frontend and middle-end
through CMM: lexing, macro expansion, parsing, module resolution, HIR, semantic
analysis, trait resolution, THIR, Swan IR, monomorphization, SIL, Swan IR
optimization, MIR, MIR optimization, and CMM planning/lowering.

The native LLVM/object/linker path is a separate backend boundary driven by
`swanc`. The repository contains LLVM IR/backend and linker implementation files,
but a stage should only be called production-complete when the driver consumes its
output and end-to-end tests validate generated artifacts. Check the current
`docs/COMPILER_PIPELINE.md`, backend tests, and CI before treating every backend
feature as complete. The older C code-generation library remains in the repository
as a transitional component; it is not the intended source compilation architecture.

## 15. Command-line reference

The current `swanc` driver accepts:

| Option | Meaning |
|---|---|
| `-h`, `--help` | Print help |
| `--version` | Print compiler version |
| `-O0` through `-O3` | Select optimization level |
| `-c`, `--emit-object` | Emit a native object file |
| `--emit-llvm` | Emit textual LLVM IR |
| `-o PATH` | Set output path; with no other output mode this requests an executable |
| `--target TRIPLE` | Select LLVM target triple |
| `--cpu NAME` | Select target CPU |
| `-I DIR` | Add a module search directory |
| `--module-path DIR` | Add a module search directory |

Examples:

```sh
# Validate the compilation pipeline
swanc main.swan

# Emit LLVM IR
swanc --emit-llvm main.swan -o main.ll

# Emit an object file
swanc -c main.swan -o main.o

# Build an executable with a chosen optimization level
swanc -O2 main.swan -o main

# Add a module search path
swanc -I ./src main.swan -o app
```

The CLI currently requires exactly one source file for native output modes. Multiple
source arguments are accepted in check/validation mode. The `-O0` to `-O3` values
are accepted by the driver; the Swan IR optimizer currently groups levels into
none/basic/aggressive behavior, while LLVM optimization policy is controlled in the
backend.

## 16. Building Swan from source

Typical CMake build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The repository requires a C++17 host compiler, CMake, LLVM development headers and
libraries, and the required linker/runtime dependencies. Exact LLVM package names
and supported versions vary by platform and CI image.

Useful targets include:

- `swanc`: Swan compiler driver.
- `swan-lex`: lexer command-line tool.
- `basicc_lexer_tests`, `basicc_parser_smoke`, `basicc_semantic_tests`,
  `basicc_compiler_tests`, and other CTest targets: component/integration tests.

## 17. Diagnostics and debugging workflow

Compiler diagnostics include a stage name and source location, for example:

```text
main.swan:4:9: error: [semantic analysis]: ...
```

Debug in pipeline order:

1. If the token stream is wrong, isolate the lexer.
2. If indentation or grammar is rejected, isolate the parser.
3. If a name, type, call, or control-flow rule fails, inspect semantic analysis.
4. If generic constraints fail, inspect trait resolution and monomorphization.
5. If the frontend succeeds but an IR verifier fails, inspect the named IR stage.
6. If CMM rejects a program, inspect lifetime/escape facts and its storage plan.
7. If LLVM IR or native output fails, inspect backend lowering, target configuration,
   object emission, and linker diagnostics.

Do not work around a semantic or verifier error by skipping the pass. A verifier
failure indicates that the contract between compiler stages was violated.

## 18. Feature maturity and known boundaries

The repository is actively evolving. The following distinctions are important:

- **Parser support:** syntax is recognized and preserved in the AST.
- **Semantic support:** names, types, constraints, and control flow are validated.
- **IR support:** a construct is lowered into the relevant intermediate form.
- **Backend support:** it becomes valid LLVM IR and target code.
- **Runtime support:** generated code executes with the required ABI and runtime behavior.
- **Production support:** regression tests exercise the complete path and expected behavior.

Known boundaries documented in the repository include:

- Trait method dispatch, associated types, default methods, generic/blanket
  implementations, and full coherence/orphan checking.
- Generic aggregate/type instantiation beyond the implemented function specialization.
- Closure capture/escape analysis and complete lambda lowering.
- Full optional-value representation and null-flow analysis; optional access forms
  are parsed but rejected in semantic analysis.
- Complete exception semantics and exception ABI/runtime behavior.
- Some destructuring, modifier, visibility, namespace, and module code-generation paths.
- Backend parity across targets and all language constructs.

Consult `PARSER.md`, `SEMANTIC.md`, `docs/COMPILER_PIPELINE.md`, and
`docs/LLVM_BACKEND_DESIGN.md` for stage-specific implementation contracts. When
documentation and executable tests disagree, treat the current source and tests as
the authority and update this guide with the discovered behavior.

## 19. Suggested learning path

1. Write small functions and immutable/mutable bindings.
2. Practice explicit types, inferred types, arrays, tuples, and aggregate declarations.
3. Add branches, loops, returns, and exhaustive Boolean/enum matches.
4. Read the lexer and parser guides, then inspect the AST definitions.
5. Study semantic symbols, resolved references, and expression type records.
6. Trace one simple function through HIR, THIR, Swan IR, SIL, MIR, and CMM.
7. Read the LLVM backend design and follow an executable compilation test.
8. Add generics/macros/modules only after understanding the diagnostics and current
   implementation limits.

## 20. Source references

- [README](../README.md)
- [Lexer reference](../LEXER.md)
- [Parser reference](../PARSER.md)
- [Semantic analysis reference](../SEMANTIC.md)
- [Compiler pipeline](COMPILER_PIPELINE.md)
- [LLVM backend design](LLVM_BACKEND_DESIGN.md)
- [IR design](IR.md)
- [Lexer implementation](../src/Lexer.cpp)
- [Parser implementation](../src/Parser.cpp)
- [AST definitions](../include/basicc/parser/AST.hpp)
- [Compiler orchestration](../src/Compiler.cpp)
- [Swan IR](../src/IR.cpp)
- [SIL](../src/SIL.cpp)
- [MIR](../src/MIR.cpp)
- [CMM analysis](../src/CMMAnalysis.cpp)
- [CMM lowering](../src/CMMOperations.cpp)
- [LLVM IR lowering](../src/LLVMIR.cpp)
- [LLVM backend](../src/LLVMBackend.cpp)
- [Linker](../src/Linker.cpp)
- [Runtime](../runtime/Runtime.cpp)
