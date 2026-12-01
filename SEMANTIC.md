# Swan semantic analysis

The semantic phase consumes the parser AST and produces diagnostics plus a
semantic model for IR lowering. It does not tokenize source or construct a
second syntax tree.

## Frontend integration

```text
source
  -> Lexer::tokenize()
  -> Parser::parse()
  -> SemanticAnalyzer::analyze(ParseResult)
  -> AnalysisResult + SemanticModel
  -> IR lowering
```

The preferred entry point is `analyze(const parser::ParseResult&)`. Parser
diagnostics are propagated and invalid parse results are not semantically
analyzed. The AST overload is for callers that already own a valid program.

## Declarations, scopes, and symbols

The analyzer creates lexical scopes and predeclares functions, types, imports,
aggregate fields, and enum variants. Module-level exports resolve to stable symbol
IDs; missing, duplicate, and nested exports are diagnosed. It supports same-scope forward references
for those declarations, nested lexical scopes, duplicate declaration
diagnostics, identifier resolution, callability checks, and function arity
validation.

Bindings preserve declaration semantics:

- `let`: immutable.
- `var`: mutable.
- `const`: immutable and restricted to compile-time constant expressions.
- Function parameters and loop variables are immutable.

Variable declarations require an initializer in the current grammar. Explicit
annotations are validated; unannotated bindings infer their type from the
initializer. Assignment to immutable bindings and assignment to non-binding
symbols are rejected.

## Type system

Primitive aliases are normalized (`Int`/`int`, `Float`/`float`,
`String`/`string`/`Str`/`str`, `Bool`/`bool`, and `Void`/`void`). User-defined
type aliases are followed during compatibility checks and cyclic aliases are
diagnosed. Integer-to-float widening is accepted.

Expression types are recorded in `SemanticModel::expressionTypes` and queried
through `SemanticModel::typeOf(const ast::Expr&)`. The analyzer handles:

- Integer, floating-point, string, Boolean, and null literals.
- Identifier references, grouping, unary expressions, and assignments.
- Numeric arithmetic, string concatenation, comparison, logical, bitwise,
  shift, remainder, and integer-division operators.
- Direct calls and calls to methods declared in aggregates.
- Positional struct construction, checked against field order and field types.
- Struct field access and enum variant access through member expressions.
- String indexing with integer indices.

Invalid operand combinations, assignment mismatches, invalid indices, unknown
members, and non-callable expressions produce diagnostics. Builtin functions
are supplied by `AnalysisOptions`.

## Functions and control flow

Function symbols retain parameter and return types plus their async/thread modifiers.
Direct and aggregate method calls are checked for arity and argument compatibility.
Async calls have the semantic type `Task<T>`; `await` is restricted to async
functions and unwraps the task result type. Return statements are
checked against the enclosing function's return type. Non-void functions must
return on every statically proven path. The control-flow analysis understands
sequential returns, both branches of an if/else, and exhaustive matches whose
arms all return.

Conditions for `if`, `guard`, and `while` must be Boolean. A guard requires
an else block, and the else block must exit via a return in the currently
supported control-flow analysis. `break` and `continue` are restricted to
loops. Numeric range bounds are checked and range loop variables receive the
appropriate numeric type. String iteration is supported by the current
element-type model.

## Aggregates and pattern matching

Struct and enum declarations publish aggregate metadata to the semantic model.
Member metadata includes field types, method signatures, and enum variants.
Member expressions resolve to stable symbol IDs. Struct field initializers are
checked against declared field types.

Match analysis resolves enum variant patterns, checks pattern compatibility,
rejects duplicate and unreachable arms, and verifies exhaustiveness for Boolean
and enum subjects. Other subject types require a wildcard pattern. The wildcard
pattern is `_`.

## Semantic model contract for IR

A successful result includes a `SemanticModel`:

- `symbols`: stable IDs, declaration metadata, callable signatures, async/thread
  modifiers, and binding mutability/constant facts.
- `declarations`: AST declaration to symbol ID mappings.
- `resolvedReferences`: identifier, member, enum variant, and direct call
  callee resolution.
- `functionParameters`: ordered parameter symbol IDs.
- `aggregateMembers`: ordered field, method, and variant symbol IDs.
- `aggregates`: member-name lookup and aggregate kind by type symbol.
- `typeSymbols`: type-name to type-symbol lookup.
- `exports`: resolved module-level export symbol IDs.
- `expressionTypes`: inferred source-level types.
- `exhaustiveMatches`: match statements proven exhaustive.

AST pointer keys are non-owning. Keep the associated `ast::Program` alive
while consuming the model. IR lowering should use resolved symbol IDs rather
than repeating name lookup.

## Explicit limitations

The semantic analyzer validates the constructs represented by the current AST.
Swan uses CMM (Compiler Memory Management): the language exposes no explicit
heap allocation, deallocation, ownership, borrowing, retain/release, or
destructor-control operations. Allocator calls such as `alloc`, `new`,
`malloc`, `calloc`, `realloc`, `free`, and `delete` are rejected by
semantic analysis, including calls to user-declared functions with those names.
The CMM validation walk covers nested lambda bodies and parameter default
expressions as well as ordinary statement expressions. Explicit lifetime hooks
such as `deinit`, `destroy`, `dispose`, `drop`, and `finalize` are rejected
as declarations or calls. The lexer treats `alloc`, `new`, and `deinit` as
ordinary identifiers, not language keywords.

The current type model does not yet represent payload-aware optional values.
The `??` annotation therefore accepts only `null`; optional member (`?.`)
and index (`?[...]`) access are parsed but explicitly rejected by semantic
analysis rather than being assigned unsafe non-optional result types.
Nullability flow analysis and null-coalescing assignment remain unimplemented.
The analyzer does support array and tuple literal inference, generic function
inference, lambda signatures, and tuple/array destructuring. Closure
capture/escape analysis remains a separate limitation because CMM must prove
the lifetime of captured storage. Exception semantics currently use the built-in `Error` type as the only
throwable/catchable type: `throw` requires an `Error` value, typed catches must
name `Error`, and catch bindings have type `Error`. A `try` statement requires
at least one handler. `rethrow` is valid only inside a catch handler, cannot
supply a replacement value, and terminates the current control-flow path.
Nested functions and lambdas do not inherit the enclosing catch context.
User-defined exception hierarchies, typed exception subtyping, and checked
exception effect propagation are not implemented. The parser also recognizes
`cast`, which currently receives a deliberately restricted semantic model.

Namespace declarations create isolated lexical scopes and predeclare their
members. Qualified references such as `Graphics.draw()` resolve through the
namespace symbol and are recorded in `SemanticModel::resolvedReferences`.
Private and protected declarations are restricted to their owning lexical scope
and descendants; public and internal declarations are accessible throughout the
current compilation module. Protected access currently has the same boundary as
private because the AST does not yet model inheritance. Cross-file module
loading and import resolution remain the responsibility of the module resolver. Match exhaustiveness is proven for Boolean and enum subjects; arbitrary
user-defined algebraic data types are not represented. Definite assignment beyond declaration initialization and
simple lexical scope rules is not yet a separate data-flow pass.

## Build integration

CMake links `basicc_semantic` publicly against `basicc_parser`. The
`bac-check` executable exercises the frontend and IR pipeline.