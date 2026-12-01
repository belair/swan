# Compiler pipeline scaffold

This scaffold keeps each proposed pipeline implementation as a separate C++ file directly under `src/`, with shared public declarations under `include/basicc/`. It does not claim the new stages are complete. It does not claim the new stages are complete.

## Layout

```text
include/basicc/
  pipeline/           Shared stage state and result contracts
  frontend/           Source manager and module resolver
  hir/                AST-to-HIR lowering and verifier
  thir/               Typed HIR lowering and verifier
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

Existing lexer, parser, semantic analyzer and Swan IR stay in their current
locations during migration. They will be moved only with their implementation
and tests, not as a blind file shuffle.

## Scaffold contract

New stage entry points currently return `StageState::Scaffolded` with an
explicit diagnostic. The pass manager stops at the first stage that is not
marked `Implemented`. This fail-closed behavior prevents placeholders from
being treated as functioning compiler passes.

CMM is separated into:
- analysis: ownership, lifetime, borrow, escape and initialization;
- storage planning: register, stack, static, async, aggregate and ABI layout;
- internal operations: compiler-generated initialization, destruction,
  lifetime boundaries and storage release;
- verification: enforce CMM invariants.

CMM operations are private compiler IR concepts, never Swan source keywords.
No scaffold introduces heap allocation or garbage collection.

## Current status

The existing `swanc` driver still runs the existing lexer, parser, semantic
analyzer and Swan IR pipeline. The new APIs are not connected to that driver.
LLVM is not linked, native object emission is not implemented, and these
stubs do not compile or execute Swan programs. Implement each subsystem,
add focused tests, and connect it only after its input/output contract works.
