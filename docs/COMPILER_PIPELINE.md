# Compiler pipeline

Swan is transitioning from its current language-specific IR pipeline to a
native LLVM backend. The target architecture is documented in
[LLVM backend design](LLVM_BACKEND_DESIGN.md).

## Target pipeline

The compiler's required execution order is:

```text
CMM (pre-lexer)
  1. operation planning
  2. lifetime analysis
  3. internal keyword insertion
  4. CMM lowering
  5. CMM optimization (15 passes)
Lexer
Macro expansion
Parser
Module resolution
HIR lowering and verification
HIR optimization (25 passes)
Semantic analysis
THIR lowering and verification
THIR optimization (35 passes)
Monomorphization
SIL generation
SIL verification
SIL demand analysis
SIL optimization (40 passes)
IR generation
IR optimization (90 passes)
MIR construction and verification
MIR optimization (65 passes)
LLVM backend and machine-code generation
LLVM optimization (100 passes)
Linker
Emitter
```

The machine-readable canonical stage manifest is
`include/basicc/pipeline/PipelinePlan.hpp`. It fixes all 27 stage positions
and uses compile-time assertions to prevent accidental changes to the 370-pass
budget. The manifest defines the target contract; it does not silently reorder
or pretend to implement compiler stages.

The optimization budget is exactly **370 passes**: CMM 15 + HIR 25 + THIR
35 + SIL 40 + IR 90 + MIR 65 + LLVM 100. These are planned budgets, not a
claim that 370 optimizer passes currently exist or execute. A pass is counted
only when it has a concrete implementation, is registered in its stage's pass
manager, and is exercised by tests.

CMM is a compile-time source transformation and analysis phase. It must finish
before the normal Swan lexer runs. Its scanner/parser must understand source
structure; it must not infer lifetimes with regular expressions or unsafe text
substitution. CMM-generated internal keywords are then consumed by the normal
lexer. The programmer-facing language remains free of manual ownership,
retain/release, allocation, and deallocation annotations.

The native backend is the final sequence: LLVM lowering, LLVM verification and
optimization, target machine-code generation, linking, and emission. The
compiler must not insert C compilation as an intermediate stage. The Swan
compiler itself remains a C++ program and therefore still needs a host C++
toolchain to build.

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

The current `swanc` driver still uses the legacy Swan IR as the bridge into
the existing SIL and MIR implementations. HIR and THIR are verified
source/typed representations. SIL generation currently consumes the legacy IR
(as well as accepting THIR as validation input), so it is not yet independent
of IR generation and therefore does not yet satisfy the final target ordering.
SIL verification/optimization and MIR construction/verification/optimization
are called by the compiler. CMM is invoked before lexing. Its new source
pipeline now performs a structural scan with source spans, nested block-comment
handling, string-literal handling, delimiter validation, and newline
preservation. It still preserves source unchanged: operation planning, lifetime
analysis, internal-keyword insertion, lowering, and its 15 optimization passes
are not implemented in that path. The LLVM backend, linker, and emitter APIs
exist, but are not yet connected to the production `swanc` compile path. The
legacy C backend is transitional and will be removed after the LLVM backend
reaches feature parity.

## Implementation status

`Finished (S)` means the file contains a substantial implementation used by
the current compiler path. It does not mean that the file already implements
the target optimizer pass budget or that the entire target pipeline is
production-complete.

| File/component | Status | Notes |
|---|---|---|
| `src/Lexer.cpp` | Finished (S) | Production lexer used by `swanc`. |
| `src/MacroExpansion.cpp` | Finished (S) | Token-tree macro expansion with diagnostics and limits; hygiene is not implemented. |
| `src/Parser.cpp` | Finished (S) | Production parser used by `swanc`. |
| `src/SourceManagerAndModuleResolver.cpp` | Finished (S) | Source identity and dependency resolution are implemented and tested. |
| `src/HIR.cpp` | Finished (S) | AST-to-HIR lowering and structural verification. |
| `src/SemanticAnalyzer.cpp` | Finished (S) | Production semantic analysis; see the limitations below. |
| `src/THIR.cpp` | Finished (S) | Typed HIR representation and verification. |
| `src/Monomorphization.cpp` | Finished (S) | Generic specialization currently consumes the legacy IR representation. |
| `src/IR.cpp`, `src/Optimizer.cpp` | Finished (S) | Current production IR generation and optimization path. |
| `src/SIL.cpp` | Finished (S) | Substantial SIL generation, verification, and optimization; generation still depends on legacy IR input. |
| `src/MIR.cpp` | Finished (S) | MIR construction, verification, dataflow, and optimization are implemented. |
| `src/CMMAnalysis.cpp`, `src/CMMStoragePlanner.cpp`, `src/CMMOperations.cpp`, `src/CMMVerifier.cpp` | Legacy implementation | Substantial MIR-based CMM work exists, but it is not the required pre-lexer CMM implementation and is disconnected from the current compile path. |
| `src/CMMSourcePipeline.cpp` | In progress | Structural pre-lexer scanner and diagnostics are implemented; no ownership planning or source rewriting yet. |
| `include/basicc/pipeline/PipelinePlan.hpp` | Unfinished | Canonical target order and compile-time 370-pass budget contract; no stage execution. |
| `src/LLVMIR.cpp`, `src/LLVMBackend.cpp` | Unfinished integration | Backend components exist, but the production compiler does not yet lower the current compile result through LLVM. |
| `src/Linker.cpp`, `src/Emitter.cpp` | Unfinished integration | Components exist, but are not connected to the production compile path. |

No unfinished stage is marked `Finished (S)`. The current compiler path is
not yet the target pipeline: notably, CMM is a no-op before lexing, SIL
generation still consumes legacy IR, the 25/35/40/90/65/100 optimizer budgets
are not implemented as the specified stage pass managers, and LLVM/linker/
emitter are not wired into `swanc`.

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
