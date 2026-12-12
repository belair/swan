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
  5. CMM optimization (10 passes)
Lexer
Macro expansion
Parser
Module resolution
HIR lowering and verification
HIR optimization (20 passes)
Semantic analysis
THIR lowering and verification
THIR optimization (25 passes)
Monomorphization
SIL generation
SIL verification
SIL demand analysis
SIL optimization (30 passes)
IR generation
IR optimization (55 passes)
MIR construction and verification
MIR optimization (40 passes)
LLVM backend and machine-code generation
LLVM optimization (70 passes)
Linker
Emitter
```

The machine-readable canonical stage manifest is
`include/basicc/pipeline/PipelinePlan.hpp`. It fixes all 27 stage positions
and uses compile-time assertions to prevent accidental changes to the 250-pass
budget. The manifest defines the target contract; it does not silently reorder
or pretend to implement compiler stages.

The optimization budget is exactly **250 passes**: CMM 10 + HIR 20 + THIR
25 + SIL 30 + IR 55 + MIR 40 + LLVM 70. These are planned budgets, not a
claim that 250 optimizer passes currently exist or execute. A pass is counted
only when it has a concrete implementation, is registered in its stage's pass
manager, and is exercised by tests.

Stage allocations are flexible, not hard ceilings. No existing optimization may
be deleted or disabled merely to fit its stage's allocation. When a stage exceeds
its allocation, compatible passes are carried into the next suitable IR stage,
and later allocations are adjusted to keep the 250-pass aggregate budget. A pass
may move only when its input representation and semantic preconditions remain
valid there. If no later stage can host it without changing semantics, it stays
in its original stage and the aggregate budget is revised; correctness takes
priority over an arbitrary count.

CMM begins with a pre-lexer source scanner and lifetime planner. It records
lexical declarations, reads/writes, aggregate and alias dependencies, escapes,
and stack/heap/async-frame decisions without rewriting source bytes. Its
keyword-insertion substage now emits one typed compiler-owned storage annotation
per planned binding; these annotations are metadata, not lexer-visible source
tokens. After parsing and type analysis, the MIR CMM pipeline performs the
control-flow-aware ownership/lifetime analyses, verifies storage decisions,
and lowers required runtime allocation, retain/release, initialization, and
destruction operations into executable IR. This split keeps syntax independent
of compiler-internal storage choices. The programmer-facing language remains
free of manual ownership, retain/release, allocation, and deallocation
annotations.

The native backend is the final sequence: LLVM lowering, LLVM verification and
optimization, target machine-code generation, linking, and emission. The
compiler must not insert C compilation as an intermediate stage. The Swan
compiler itself remains a C++ program and therefore still needs a host C++
toolchain to build.

## Current implementation boundary

The production `swanc` path includes the lexer, macro expander, parser,
module resolver, AST-to-HIR lowering and verification, HIR group-expression
elimination, semantic analysis, trait resolution, THIR lowering and
verification, generic specialization, legacy IR generation/optimization,
SIL generation/verification/optimization, and MIR construction/verification/
optimization. The CLI's native-output path then invokes LLVM IR generation,
LLVM verification and optimization, target machine-code generation, artifact
emission, and linking for executable output.

The current IR optimizer performs safe integer identity simplification (e.g. `x + 0`, `x * 1`, `x / 1`), checked signed-64-bit constant folding for unary negation and integer +, -, *, /, and % (preserving divide-by-zero and overflow cases), plus integer comparisons, constant-boolean branch folding, unreachable-block elimination, and dead pure-instruction elimination. The compiler still uses legacy IR as the bridge into SIL and MIR. SIL accepts
THIR as validation input but currently derives its instructions from legacy IR,
so it is not independent of IR generation and does not yet satisfy the target
ordering. CMM runs before lexing and performs structural scanning with source
spans, nested comments, string-literal handling, delimiter validation, and
newline preservation. It also records conservative indentation- and brace-scoped local binding declarations, uses,
last-use offsets, scope ends, and escape candidates for grouped returns,
unknown call arguments, and closure captures. It distinguishes mutable-binding
writes from value reads, tracks local alias and aggregate containment edges, and
propagates escape requirements through nested alias/aggregate chains. It
recognizes expression-, indentation-block-, and brace-block-bodied closures,
excludes shadowing lambda parameters, and selects async-frame storage for
locals live across `await`. A source-plan verifier checks binding indices, operation counts, source
ranges, lifetime boundaries, and escape/storage consistency before lexing
proceeds. Its keyword-insertion substage emits typed stack/heap/async-frame
annotations for every binding without modifying source text. The later MIR
analysis uses CFG liveness and propagates array and pointer parameter escapes
through synchronous direct/function-reference calls to a fixed point; pointer
borrows are rejected on return, escaping stores, and unknown calls. Destruction
planning places cleanup on single-predecessor successor blocks when a value is
live out of a predecessor but dead on that successor. At multi-predecessor
joins it records predecessor-edge cleanup instead of inserting an unconditional
release in the join. CMM lowering splits the corresponding IR edge, emits the
release in a dedicated cleanup block, and retargets only that predecessor's
branch; other incoming paths remain unchanged. Unreachable blocks are excluded
from ownership, lifetime, escape, and borrow facts. This remains conservative
rather than a complete language-wide borrow checker: ownership transfer/move
semantics, all aggregate/heap alias forms, precise branch-sensitive escape
proofs, executable cleanup edge cases, and the 10 CMM optimization passes
remain incomplete. LLVM, linker, and emitter are wired through the CLI, but their
target 70-pass LLVM optimization budget is not implemented as a 70-pass
compiler pass manager. The legacy C code-generation
library remains transitional.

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
| `src/HIR.cpp` | In progress | AST-to-HIR lowering, structural verification, and three tested passes (group-expression elimination, checked signed-64-bit integer folding for unary negation and +, -, *, /, and % (with overload, overflow, and divide-by-zero guards), and constant-boolean branch elimination) execute in the compiler; the 20-pass target manager is not complete. |
| `src/SemanticAnalyzer.cpp` | Finished (S) | Production semantic analysis; see the limitations below. |
| `src/THIR.cpp`, `src/THIROptimizer.cpp` | In progress | Typed HIR representation/verification, twenty-five checked typed optimization passes consumed before IR generation, including checked integer/boolean/floating folding, signed-zero-safe floating identities, overload-preserving boolean rewrites, constant branch/loop analysis, string literal discovery, built-in string concatenation/equality folding, and immutable string propagation; THIR generic-instantiation collection/validation is implemented, while THIR-native body specialization remains incomplete. |
| `src/Monomorphization.cpp` | Finished (S) | Generic specialization currently consumes the legacy IR representation. |
| `src/IR.cpp`, `src/Optimizer.cpp` | In progress | Production IR generation; five conservative optimizer passes (checked integer constant folding, safe integer identity simplification, constant-boolean branch folding, unreachable-block elimination, dead pure-instruction elimination) execute per function. The 55-pass target manager is not complete. |
| `src/SIL.cpp` | Finished (S) | Substantial SIL generation, verification, and optimization; generation still depends on legacy IR input. |
| `src/MIR.cpp` | Finished (S) | MIR construction, verification, dataflow, and optimization are implemented. |
| `src/CMMAnalysis.cpp`, `src/CMMStoragePlanner.cpp`, `src/CMMOperations.cpp`, `src/CMMVerifier.cpp` | In progress | Integrated verified MIR-based CMM materialization: CFG lifetime/escape/borrow/initialization analysis, array and pointer call-graph escape propagation, aggregate layout, storage/frame selection, ownership/cleanup planning, plan verification, and runtime allocation/retain/release lowering into IR. Move semantics, all alias forms, cleanup edge cases, and end-to-end runtime coverage remain incomplete. |
| `src/CMMSourcePipeline.cpp` | In progress | Structural pre-lexer scanner preserving SwanUI hash attributes; indentation- and brace-scoped binding/use analysis for return/call/closure escapes, lambda shadowing, reads/writes, alias/aggregate dependencies, field/index stores, stack/heap/async-frame planning, typed internal storage-keyword annotations, and source-plan invariant verification. It does not rewrite source text or perform typed ownership lowering. |
| `include/basicc/pipeline/PipelinePlan.hpp` | In progress | Canonical target order and compile-time 250-pass budget contract; not yet a complete stage orchestrator. |
| `src/LLVMIR.cpp`, `src/LLVMBackend.cpp` | In progress | Wired into native-output CLI; the exact 70-pass LLVM optimization budget and final pipeline orchestration are not implemented. |
| `src/Linker.cpp`, `src/Emitter.cpp` | Finished (S) | Wired into native executable/object/LLVM-IR output paths; platform-specific packaging remains. |

No unfinished stage is marked `Finished (S)`. The current compiler path is
not yet the target pipeline: notably, CMM performs only conservative source-level lifetime planning before lexing, SIL
generation still consumes legacy IR, the 10/20/25/30/55/40/70 optimizer budgets
are not all populated (THIR now has 25 implemented typed passes; CMM, HIR, SIL, IR, MIR, and LLVM still need their full planned pass registrations). LLVM lowering,
verification/optimization, machine-code generation, linking, and emission are
wired into the CLI native-output path, but the LLVM 70-pass budget is not
implemented.

## Target stage contracts

- **Lexer.cpp:** source text to located tokens.
- **MacroExpansion.cpp:** collects function-like token macros, substitutes balanced token-tree arguments, recursively expands invocations with recursion/output limits, and reports source-located errors. Syntax uses Swan indentation blocks: `macro name($parameter, ...)` followed by an indented token body, and invocations use `name!(...)`. Macro definitions are removed before parsing; macro expansion is deliberately token-based and does not claim hygienic identifier rewriting.\n- **Parser.cpp:** expanded tokens to AST.
- **HIR.cpp:** lossless AST-to-HIR lowering and structural verification. The
  current implementation preserves expression roles, statement structure,
  generic constraints, defaults, declaration metadata, and source locations.
- **Sema.cpp:** AST to typed semantic model, ABI facts, and CMM storage/lifetime plans. The implementation resolves lexical names and scopes, validates declarations and access, infers and checks expression types, checks calls/default arguments and generic substitutions (including tuple, array, function, task, and iterator types), validates aggregates/enums and exhaustive matches, checks return/control-flow rules, and creates tuple/array destructuring bindings, typed lambda scopes/signatures, and basic try/catch semantics with typed catch bindings and non-returning throw flow. Unary/binary operator declarations are signature-checked and operand types are resolved to a unique overload in the semantic model; generic operator overloads remain explicitly rejected, and backend lowering consumes the recorded operator resolution later. Trait conformance is delegated to TraitResolution.cpp.
- **TraitResolution.cpp:** validates each inferred generic substitution against its declared trait constraints before IR generation; rejects unknown traits and unsupported conformances. Built-in primitive/composite conformances and basic user-defined trait/`impl` contract validation are implemented. The current implementation checks required method names, arity, parameter and return type spellings, duplicate implementations, and unknown targets. Trait method dispatch, associated types, default methods, generic implementations, blanket implementations, and orphan/coherence rules are not implemented yet.
- **Monomorphization.cpp:** collect concrete generic call-site substitutions, create one specialized function per unique type-argument set, remap cloned local symbols, and rewrite calls before backend lowering. Trait-conformance validation remains the responsibility of trait resolution.
- **THIR.cpp:** attaches semantic expression types, declaration symbols, resolved references, and function parameter symbol IDs to HIR nodes. The THIR module and verifier run in the production compiler. SIL and MIR have substantial verified implementations; CMM ownership materialization remains in progress.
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


## Optimization pass scheduling

`driver::OptimizationPassManager` now provides a concrete preservation scheduler.
Each registered optimization declares its preferred stage, a callable (which can capture its typed module/context), and an explicit compatibility mask covering every IR representation on which it is valid.
The planner retains every valid registered pass, fills the preferred stage
within its budget, and carries overflow to the earliest later compatible stage
with capacity. If no later compatible stage has capacity, it keeps the pass
at its preferred stage and increases the revised aggregate budget. Invalid
registrations (missing implementation, empty name, invalid stage, or a
preferred stage absent from the compatibility mask) are reported rather than
silently dropped.

This scheduler is now implemented and regression-tested. Its executor runs scheduled callbacks in stage order and stops on the first scaffolded or failed pass result. It is not yet wired into the existing HIR/SIL/IR/MIR optimizer implementations, but it does not yet establish the 250 concrete pass registrations or their end-to-end execution order.


### THIR optimizer implementation boundary

The THIR optimizer preserves the one-to-one mapping between typed nodes and
their source HIR nodes. It records typed integer, boolean, floating-point, and string literal facts; propagates immutable scalar and string bindings by resolved symbol ID; performs checked integer and floating-point folding; folds built-in string concatenation/equality; applies type-safe integer, floating, and boolean identities; and identifies constant branches and false loops. It refuses to fold resolved operator overloads, division/remainder by zero, signed overflow, non-finite floating results, signed-zero-unsafe identities, and strings containing embedded NUL bytes where the runtime C-string representation would change semantics. Immutable propagation iterates through declaration chains to a fixed point and excludes mutable bindings and assignment targets. Twenty-five executable passes are registered with the THIR stage scheduler. Their typed constant, identity, branch, and loop facts are applied to the still-owned AST before IR generation. THIR-native function-body specialization and code generation remain incomplete.


### CMM closure-capture analysis boundary

The pre-lexer lifetime planner now recognizes the Swan `fn(...)` lambda
syntax. References to an outer local inside a lambda body produce an explicit
`CaptureBinding` operation and conservatively mark the binding as escaping.
Lambda parameters shadow same-named outer locals and are not counted as uses
or captures of those outer bindings. This is intentionally conservative:
without typed closure escape/noescape contracts, every detected capture is
treated as requiring a lifetime that outlives the current lexical activation.
This still does not model arbitrary nested aggregate propagation, full
control-flow liveness, escaping closures passed through typed noescape APIs,
or sound storage lowering.


### CMM storage-class planning

The source-level lifetime plan now assigns a conservative storage class to
each local binding. Bindings that escape through returns, unknown calls, or
closure captures are assigned `Heap`; non-escaping locals default to
`Stack`; and a non-escaping local used after an `await` in an enclosing
`async fn` is assigned `AsyncFrame`. A `SelectStorage` operation records
the decision in the CMM operation plan. These decisions are planning metadata
only: source rewriting, frame layout, allocation/lifetime cleanup lowering,
and sound branch-sensitive liveness are still required before these choices
can drive code generation.


### THIR generic-instantiation planning

THIR lowering now preserves the semantic model's per-call generic substitutions
on typed call nodes. Before IR generation, the THIR monomorphization planner
collects generic function symbols, validates call-site type arguments against
the declaration's generic parameters, and deduplicates specialization keys.
This makes generic-instantiation discovery a typed-stage operation and reports
unresolved/mismatched instantiations before backend lowering. The existing
specializer still clones function bodies and remaps symbols in legacy IR after
IR generation; the planner does not claim that body specialization has already
moved to THIR.
