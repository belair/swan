# Compiler pipeline scaffold

The modular pipeline keeps each subsystem in a separate C++ implementation file
directly under `src/`, with public contracts under `include/basicc/`.
Implemented passes are connected incrementally; placeholders remain explicitly
marked as scaffolded and fail closed in the pass manager.

## Layout

```text
include/basicc/
  pipeline/           Shared stage state and result contracts
  frontend/           Source manager and module resolver
  hir/                AST-to-HIR lowering and structural verifier
  thir/               Semantic annotation of HIR and typed-node verifier
  sil/                SIL generation, demand analysis, optimization, verifier
  mir/                MIR lowering, construction, dataflow, optimization
  cmm/                Analysis, storage planning, internal operations, verifier
  monomorphization/   Generic instance collection and specialization
  llvm/               LLVM IR generation, optimization, target codegen
  linker/             Runtime resolution and LLD interface
  emitter/            Artifact emission
  driver/             Pass manager

src/
  SourceManagerAndModuleResolver.cpp
  HIR.cpp / THIR.cpp / SIL.cpp / MIR.cpp
  CMMAnalysis.cpp / CMMStoragePlanner.cpp / CMMOperations.cpp / CMMVerifier.cpp
  Monomorphization.cpp / LLVMIR.cpp / LLVMBackend.cpp
  Linker.cpp / Emitter.cpp / PassManager.cpp / PipelineStage.cpp
  Compiler.cpp / Lexer.cpp / Parser.cpp / SemanticAnalyzer.cpp
  IR.cpp / Optimizer.cpp / CodeGenerator.cpp
```

## HIR implementation

`hir::Lowering::run(const ast::Program&)` creates an arena-backed HIR module.
It preserves source locations, expression operand roles, call arguments,
statement conditions/patterns/bodies/alternatives, parameter defaults,
generic parameter constraints, declaration modifiers, binding kind,
visibility, async/extern/thread/operator flags, and optional member access.
Typed edge aliases are verified against the module's owning child edges.

`hir::Verifier::verify(const Module&)` validates the program root, arena IDs,
child and alias references, unique reachability, and absence of unreachable
nodes. The production `Compiler::compile` path now lowers and verifies HIR
immediately after parsing, exposes the result as `CompilationResult::hirModule`,
and reports HIR-specific diagnostics and node counts. The current legacy IR
backend remains active after semantic analysis. THIR consumes the parsed AST
and completed semantic model, rebuilding its HIR source and attaching resolved
symbol IDs, function parameter symbol IDs, and expression/declaration type
facts to corresponding stable node IDs. THIR verification checks source-HIR
structure, node identity/count, semantic symbol references, and parameter
references. The compiler exposes this typed module as
`CompilationResult::thirModule`. THIR executes in production, but SIL/MIR do
not yet consume HIR or THIR; the legacy IR backend remains the active
downstream path.

## Remaining scaffold

The pass manager still stops at the first stage that is not marked
`Implemented`. SIL, MIR, CMM, LLVM, linking, and artifact emission
remain scaffolded until their real input/output contracts and production
integration are complete.

CMM is separated into analysis (ownership, lifetime, borrow, escape and
initialization), storage planning (register, stack, static, async, aggregate
and ABI layout), internal compiler operations (initialization, destruction,
lifetime boundaries and storage release), and verification.

CMM operations are private compiler IR concepts, never Swan source keywords.
No scaffold introduces user-managed heap allocation or garbage collection.
