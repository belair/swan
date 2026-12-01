# Compiler pipeline

Swan is transitioning from its current language-specific IR pipeline to a native
LLVM backend. The target architecture is documented in
[LLVM backend design](LLVM_BACKEND_DESIGN.md).

## Target pipeline

```text
Source.swan
    -> Lexer.cpp
    -> Parser.cpp
    -> Sema.cpp
    -> Monomorphization.cpp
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

The current implementation has:

1. Lexer and recursive-descent parser.
2. Semantic analyzer.
3. Built-in trait-constraint resolution and basic user-defined trait/implementation validation.
4. Generic function collection and specialization, integrated into the current IR pipeline.
5. Swan-specific IR generation, verification, and optimization.
6. A legacy C code-generation library.

The current `swanc` driver stops after optimized Swan IR. It does not yet
lower to LLVM IR, emit native object code, link an executable, or run a Swan
program. The legacy C backend is transitional and will be removed after the
LLVM backend reaches feature parity.

## Target stage contracts

- **Lexer.cpp:** source text to located tokens.
- **Parser.cpp:** tokens to AST.
- **Sema.cpp:** AST to typed semantic model, ABI facts, and CMM storage/lifetime
  plans.
- **TraitResolution.cpp:** validates each inferred generic substitution against its declared trait constraints before IR generation; rejects unknown traits and unsupported conformances. Built-in primitive/composite conformances and basic user-defined trait/`impl` contract validation are implemented. The current implementation checks required method names, arity, parameter and return type spellings, duplicate implementations, and unknown targets. Trait method dispatch, associated types, default methods, generic implementations, blanket implementations, and orphan/coherence rules are not implemented yet.
- **Monomorphization.cpp:** collect concrete generic call-site substitutions, create one specialized function per unique type-argument set, remap cloned local symbols, and rewrite calls before backend lowering. Trait-conformance validation remains the responsibility of trait resolution.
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
