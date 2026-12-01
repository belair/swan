# Basic-C Intermediate Representation

The Basic-C IR is the compiler-owned boundary between semantic analysis and
target-specific code generation. It is a separate C++17 library and consumes
the semantic model produced by the existing semantic analyzer.

## Pipeline

```text
.bac source
    -> Lexer
    -> Parser
    -> AST
    -> SemanticAnalyzer
    -> SemanticModel
    -> IRGenerator
    -> Monomorphization
    -> IRVerifier
    -> Basic-C IR
    -> future C emitter
    -> Clang
```

## Semantic handoff

The public API accepts the exact result produced by semantic analysis:

```cpp
basicc::ir::IRGenerator generator;

basicc::ir::GenerationResult result =
    generator.generate(parsed.program, semanticResult);
```

Generation is rejected when semantic diagnostics contain errors. The module
retains the semantic symbol table. Variable references, declarations,
parameters, and aggregate members use the stable SymbolId values from
SemanticModel instead of resolving source names a second time.

The AST must remain alive during analysis and IR generation because semantic
model maps use non-owning AST pointer keys. Generated IR owns its data and can
outlive the AST and semantic result.

## Architecture

- A module owns semantic symbols, aggregate type declarations, imports,
  exports, and functions.
- Functions own typed parameters and ordered basic blocks.
- Basic blocks own instructions and one explicit terminator.
- Instructions use function-local value IDs and carry type information,
  operands, source locations, and optional semantic symbol IDs.
- Control flow is explicit through branch, conditional-branch, and return
  terminators.
- Local variables and parameters use allocation, load, and store operations.
  Symbol IDs preserve correct binding when names are shadowed.
- Array literals use an explicit array-construction instruction and typed element metadata. Array indexing and mutation use bounds-checked index operations.
- Iterable loops use explicit iterator operations whose state is compiler-owned and whose lifetime is bounded by the containing function invocation.

## Lowering coverage

The IR generator lowers scalar literals, identifiers, unary and binary
expressions, direct and indirect calls, assignments, member access, indexed
reads and writes, local declarations, parameters, conditionals, guard
statements, while loops, infinite loops, range loops, iterable loops, break,
continue, return, match arms, structs, enums, type aliases, imports, exports,
and top-level executable statements.

Top-level executable statements are placed in a generated
`__basic_module_init` function. External functions are emitted as declarations
without basic blocks. Nested function declarations are collected and emitted
as independent functions.

## Structural verification

The IR verifier checks that defined functions have entry blocks, external
functions have no executable blocks, block IDs are unique, parameter and
instruction result IDs are unique, every block has a terminator, and every
branch target belongs to the same function. It also validates value references
used by instructions and terminators, rejects invalid value IDs, and checks
the operand arity of each opcode, enforces whether each opcode must define a
result, and rejects malformed terminator field combinations. It also builds
the function control-flow graph, computes reachability and dominator sets,
rejects same-block
use-before-definition, and verifies that cross-block definitions dominate
their uses. Function parameters are treated as entry-independent definitions
that are available throughout the function. Unreachable blocks are checked
for local instruction ordering; cross-block dominance is evaluated for
reachable code.

Type consistency, call-signature validation, and ABI validation remain
separate milestones. They require a finalized semantic type model and target
calling-convention contract; the verifier does not fabricate those guarantees.

## Type-system boundary

The current frontend does not yet provide complete static type inference,
mutability metadata, or ABI details. The IR therefore preserves unknown types
as `unknown` instead of inventing type guarantees.

## Optimization

The optimizer verifies the module before and after transformation. Its basic
pipeline removes unreachable blocks and dead instructions only when removing
them cannot change observable behavior. At present, only unused constants and
function references qualify for dead-instruction elimination. Arithmetic,
loads, member/index reads, calls, allocations, stores, and iterator operations
are retained because their semantics may trap, access mutable state, allocate,
or produce observable effects. Optimization statistics report visited
functions, removed blocks, removed instructions, and executed passes.

The integrated `basicc::Compiler` pipeline runs lexing, parsing, semantic
analysis, IR generation, generic function collection and specialization,
verification, and optimization in order. Generic call sites carry inferred
type substitutions into IR. Monomorphization clones each referenced generic
function once per unique substitution set, substitutes return/parameter/local
and instruction types, remaps local symbol IDs so specializations do not share
storage identities, and rewrites direct calls to the concrete function symbol.
Generic templates remain available in the IR for analysis but are excluded from
legacy C declarations and function bodies. Generic external functions are
rejected until a generic external ABI is defined. Trait constraints are retained
by semantic analysis; conformance checking belongs to the separate trait
resolution stage. Each
diagnostic records the stage and source location; compilation stops at the
first failing stage.

The next compiler milestone is to extend semantic type checking and then add a
C emitter that maps these operations to C constructs before invoking Clang.
