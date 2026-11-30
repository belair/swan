# Basic-C semantic analysis

The semantic phase consumes the parser's AST. It does not tokenize source or
construct a second syntax tree.

## Frontend integration

The supported pipeline is:

```text
source.bac
  -> Lexer::tokenize()
  -> parser::Parser::parse()
  -> SemanticAnalyzer::analyze(ParseResult)
  -> AnalysisResult + SemanticModel
  -> Basic IR lowering
```

Example:

```cpp
basicc::Lexer lexer(source, filename);
auto lexed = lexer.tokenize();
if (!lexed.ok()) {
    // Report lexer diagnostics; do not continue.
    return;
}

basicc::parser::Parser parser(std::move(lexed.tokens));
auto parsed = parser.parse();

basicc::semantic::SemanticAnalyzer analyzer;
auto analyzed = analyzer.analyze(parsed);
if (!analyzed.ok()) {
    // Report parser diagnostics forwarded by sema, or semantic diagnostics.
    return;
}
```

`analyze(const parser::ParseResult&)` is the preferred entry point. It
propagates parser diagnostics and does not perform semantic analysis when the
parse result is invalid. The lower-level
`analyze(const ast::Program&)` overload remains available for callers that
already have a valid AST.

## Semantic model contract for Basic IR

A successful `AnalysisResult` contains a `SemanticModel`:

- `symbols`: stable `SymbolId` values and symbol metadata (kind, source name,
  declared type, function return type and arity, declaration location, and extern status).
  Struct fields and enum variants are represented as symbols too.
- `declarations`: maps AST statement nodes that declare symbols to their
  `SymbolId`.
- `resolvedReferences`: maps identifier-expression nodes and direct call
  callee nodes to their resolved `SymbolId`.
- `functionParameters`: maps each function declaration to its ordered parameter
  `SymbolId` list.
- `aggregateMembers`: maps each struct or enum declaration to its ordered
  field or variant `SymbolId` list.

The Basic IR builder should accept both the parsed AST and semantic model,
conceptually:

```cpp
BasicIR BasicIRBuilder::lower(
    const basicc::ast::Program& program,
    const basicc::semantic::SemanticModel& semantics);
```

For each AST declaration/reference, the builder should consult the model
instead of repeating name lookup. Symbol IDs are dense indices into
`SemanticModel::symbols` for this analysis result. Built-in runtime functions
are represented as `SymbolKind::Builtin` entries.

The model contains non-owning AST-node keys. Keep the corresponding
`ast::Program` alive for as long as the model is used; do not cache the model
after destroying or replacing that AST.

This is the handoff boundary for the Basic IR implementation. The semantic
phase deliberately does not include or depend on a Basic IR header, avoiding a
circular dependency. The Basic IR implementation is not yet present on `main`;
when its builder lands, it should include `SemanticModel.hpp` and consume the
AST plus this model directly.

## Current semantic checks

- Per-scope function, type, import, field, and variant predeclaration, including
  forward references and nested function declarations.
- Built-in type-name recognition and validation of explicit variable, parameter,
  return, and field type annotations.
- Lexical scopes and symbol resolution.
- Duplicate declarations.
- Undeclared identifiers and function calls.
- Calling non-functions and function argument-count mismatches.
- Function-only `return` and loop-only `break` / `continue` checks.
- Assignment-target shape validation.

Static type inference, type compatibility, member/type resolution, generic
constraints, and full control-flow analysis remain future work. A successful
semantic result means the implemented checks passed; it is not yet a guarantee
that every expression is fully type-checked.

## Build integration

CMake links `basicc_semantic` publicly against `basicc_parser`, so consumers
of the semantic library receive the parser and AST interfaces transitively.
The `bac-check` executable exercises lexer -> parser -> semantic analysis.
