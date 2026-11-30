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

The preferred entry point is `analyze(const parser::ParseResult&)`. It
propagates parser diagnostics and refuses to analyze an invalid parse result.
The AST overload is for callers that already own a valid program.

## Symbol and scope analysis

The analyzer builds lexical scopes and predeclares functions, types, imports,
aggregate fields, and enum variants before analyzing each scope. It supports
forward references to declarations in the same scope, nested scopes, duplicate
declaration diagnostics, identifier resolution, callability checks, and
function arity validation.

Bindings retain their source declaration kind:

- `let`: immutable.
- `var`: mutable.
- `const`: immutable.

The analyzer rejects assignment to immutable local bindings. It resolves
function parameter and return annotations, validates named types, and follows
type aliases while checking compatibility. Built-in runtime functions and
primitive types are configurable through `AnalysisOptions`.

## Type analysis

The analyzer infers types for integer, floating-point, string, Boolean, and null
literals; identifiers; grouping; unary expressions; supported binary
expressions; assignments; and direct function calls. The resulting expression
types are exposed through `SemanticModel::typeOf(const ast::Expr&)`.

It checks:

- Explicit variable and field initializer compatibility.
- Inferred variable binding types.
- Function argument types and arity for direct calls.
- Function return expression compatibility.
- Missing return paths for non-void functions where the current control-flow
  analysis can prove a path is not covered.
- Boolean types for `if`, `guard`, and `while` conditions.
- Basic numeric, logical, and string-concatenation operator constraints.
- Assignment target validity and immutable binding writes.
- Function-only `return` and loop-only `break` / `continue`.

Numeric widening from integer to floating point is accepted. Type aliases are
resolved when comparing types. A function is considered definitely returning
when a return is reached in sequence, or when both branches of an if/guard
return. Loops and match exhaustiveness are not yet proven.

## Semantic model contract for IR

A successful result includes a `SemanticModel`:

- `symbols`: stable IDs and metadata for declarations and builtins.
- `declarations`: AST declaration to symbol ID mappings.
- `resolvedReferences`: identifier and direct call-callee resolution.
- `functionParameters`: ordered parameter symbol IDs.
- `aggregateMembers`: ordered field and variant symbol IDs.
- `expressionTypes`: inferred source-level type for analyzed expressions.

AST pointer keys are non-owning. Keep the associated `ast::Program` alive while
consuming the model. IR lowering should use resolved symbol IDs rather than
repeating name lookup.

## Known limitations

Semantic analysis is materially stronger but is not a complete static type
system yet. Remaining work includes full member and index type resolution,
aggregate construction and field access checking, array/collection element
types, optional/nullability rules, overload resolution, generic constraints,
ownership and lifetime analysis, exhaustive match checking, complete definite
assignment analysis, and complete return-path analysis for loops and complex
branching.

Some reserved language constructs do not yet have complete AST or IR support;
semantic analysis cannot validate semantics that the frontend does not
represent.

## Build integration

CMake links `basicc_semantic` publicly against `basicc_parser`. The
`bac-check` executable exercises the frontend and IR pipeline.
