# Compiler pipeline

Swan is transitioning from its current language-specific IR pipeline to a
native LLVM backend. The target architecture is documented in
[LLVM backend design](LLVM_BACKEND_DESIGN.md).

## Target pipeline

```text
Source.swan
    -> Lexer.cpp
    -> MacroExpansion.cpp\n    -> Parser.cpp
    -> HIR.cpp
    -> Sema.cpp
    -> TraitResolution.cpp
    -> THIR.cpp
    -> Monomorphization.cpp
    -> THIR.cpp
    -> SIL.cpp
    -> MIR.cpp
    -> CMM
    -> LLVMIR.cpp
    -> LLVM.cpp
    -> Linker.cpp
    -> Emitter.cpp
    -> Native executable
```

The source-level stages remain independent of LLVM. Semantic analysis produces
the typed representation and CMM storage/lifetime plan. LLVM IR lowering
translates that representation to LLVM IR. LLVM's optimizer and TargetMachine
produce native object code. LLD links the objects and runtime. The emitter
writes the requested final artifact.

The project will not generate C as an intermediate language and will not invoke
Clang, GCC, or another compiler to compile Swan source files. The Swan compiler
itself remains a C++ program and therefore still needs a host C++ toolchain to
build. LLD is a linker, not a compiler.

## Current implementation boundary

The current `swanc` driver has:

1. Lexer and recursive-descent parser.
2. Arena-backed AST-to-HIR lowering and structural verification, executed for
   every successfully parsed source file and exposed in the compilation result.
3. Semantic analyzer.
4. Built-in trait-constraint resolution and basic user-defined trait/implementation validation.
5. THIR semantic annotation and verification, integrated into the production compiler.
6. Generic function collection and specialization, integrated into the current IR pipeline.
6. Swan-specific IR generation, verification, and optimization.
7. A legacy C code-generation library.

The current `swanc` driver still uses the legacy Swan IR after semantic
analysis. HIR and THIR are verified source/typed side representations; THIR
attaches semantic expression types and resolved symbol identities to HIR nodes.
SIL, MIR,
CMM, LLVM lowering, native object emission, linking, and executable emission
are not yet integrated. The legacy C backend is transitional and will be
removed after the LLVM backend reaches feature parity.

## Target stage contracts

- **Lexer.cpp:** source text to located tokens.
- **MacroExpansion.cpp:** collects function-like token macros, substitutes balanced token-tree arguments, recursively expands invocations with recursion/output limits, and reports source-located errors. Syntax uses Swan indentation blocks: `macro name($parameter, ...)` followed by an indented token body, and invocations use `name!(...)`. Macro definitions are removed before parsing; macro expansion is deliberately token-based and does not claim hygienic identifier rewriting.\n- **Parser.cpp:** expanded tokens to AST.
- **HIR.cpp:** lossless AST-to-HIR lowering and structural verification. The
  current implementation preserves expression roles, statement structure,
  generic constraints, defaults, declaration metadata, and source locations.
- **Sema.cpp:** AST to typed semantic model, ABI facts, and CMM storage/lifetime plans. The implementation resolves lexical names and scopes, validates declarations and access, infers and checks expression types, checks calls/default arguments and generic substitutions (including tuple, array, function, task, and iterator types), validates aggregates/enums and exhaustive matches, checks return/control-flow rules, and creates tuple/array destructuring bindings, typed lambda scopes/signatures, and basic try/catch semantics with typed catch bindings and non-returning throw flow. Unary/binary operator declarations are signature-checked and operand types are resolved to a unique overload in the semantic model; generic operator overloads remain explicitly rejected, and backend lowering consumes the recorded operator resolution later. Trait conformance is delegated to TraitResolution.cpp.
- **TraitResolution.cpp:** validates each inferred generic substitution against its declared trait constraints before IR generation; rejects unknown traits and unsupported conformances. Built-in primitive/composite conformances and basic user-defined trait/`impl` contract validation are implemented. The current implementation checks required method names, arity, parameter and return type spellings, duplicate implementations, and unknown targets. Trait method dispatch, associated types, default methods, generic implementations, blanket implementations, and orphan/coherence rules are not implemented yet.
- **Monomorphization.cpp:** collect concrete generic call-site substitutions, create one specialized function per unique type-argument set, remap cloned local symbols, and rewrite calls before backend lowering. Trait-conformance validation remains the responsibility of trait resolution.
- **THIR.cpp:** attaches semantic expression types, declaration symbols, resolved references, and function parameter symbol IDs to HIR nodes. The THIR module and verifier run in the production compiler. SIL, MIR, and CMM remain under implementation.
- **LLVMIR.cpp:** typed semantic model to verified LLVM module.
- **LLVM.cpp:** LLVM optimization and target-specific object/assembly emission.
- **Linker.cpp:** LLD-based linking of object files, Swan runtime, and platform
  libraries.
- **Emitter.cpp:** output selection, atomic artifact writing, temporary-file
  cleanup, and diagnostics.

See [LLVM_BACKEND_DESIGN.md](LLVM_BACKEND_DESIGN.md) for the detailed contracts,
dependency policy, CMM invariants, and validation milestones.

## CMM memory-management contract

Swan does not use a tracing garbage collector. The compiler determines storage
duration and emits deterministic storage and cleanup operations. The LLVM
backend must not silently insert general-purpose heap allocations. Fixed-size
locals and aggregates use registers, stack slots, or static storage according
to semantic lifetime analysis. Values that cannot be placed safely must be
rejected or represented through a statically bounded/caller-provided storage
region.

This is the language/runtime contract; it is not a claim that every current
frontend implementation detail is allocation-free.
