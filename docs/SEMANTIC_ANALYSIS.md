# Semantic analysis

The semantic analyzer is a distinct frontend pass. It consumes the parser-owned
AST and never re-lexes or reparses source text.

## Current responsibilities

- A global declaration pass enables forward references to top-level functions
  and types.
- Nested lexical scopes model function bodies, blocks, branches, loops, and
  match arms.
- Symbol records distinguish functions, variables, parameters, types, modules,
  and loop variables.
- Identifier references are resolved against the active scope chain.
- Calls are checked for callable symbols and known function arity.
- Duplicate declarations, invalid assignment targets, and unresolved names
  produce source-positioned diagnostics.
- return, break, and continue are validated against function and loop context.
- Runtime intrinsics (log and print) are installed as variadic built-ins.

## Pipeline contract

SemanticAnalyzer::analyze accepts const ast::Program& and returns an
AnalysisResult. The AST remains owned by the caller. Diagnostics preserve
SourceLocation, allowing command-line tools and future IDE integrations to
render consistent diagnostics without coupling semantic analysis to terminal
output.

## Deliberate boundaries

The current AST does not preserve enough information for reliable static type
checking, mutability enforcement, overload resolution, or definite-assignment
analysis. Those features should be introduced alongside explicit type and
declaration metadata in the AST, rather than guessed from source spelling.
