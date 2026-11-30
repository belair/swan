# Compiler pipeline

The public end-to-end C++ API is `basicc::Compiler` in
`include/basicc/Compiler.hpp`. It owns the orchestration contract and runs
lexing, parsing, semantic analysis, IR generation, IR verification, and IR
optimization in a fixed order.

## Pipeline guarantees

1. Lexical errors stop compilation before parsing.
2. Parser errors stop compilation before semantic analysis.
3. Semantic errors stop compilation before IR generation.
4. IR generation errors stop compilation before optimization.
5. Generated IR is verified before optimization when verification is enabled.
6. Input IR is verified once: by the compiler before optimization when
   `verifyIR` is enabled, or by the optimizer when that compiler check is
   disabled. The optimizer always verifies its output when optimization runs.
7. Diagnostics retain their compiler stage, filename, and source location.
8. AST and semantic-model pointer lifetimes are contained inside the compile
   operation; the returned IR owns its data.

## Optimization levels

- `None`: do not run optimization passes.
- `Basic`: remove unreachable basic blocks and unused pure instructions.
- `Aggressive`: currently uses the same proven-safe passes as Basic. It is a
  reserved level until additional semantics-preserving passes are implemented.

## Performance characteristics

- IR builder block lookup is constant-time because builder-owned block IDs are
  dense and monotonic; invalid IDs are still checked before indexing.
- Dead pure instruction elimination builds definition/use information once and
  uses a worklist instead of repeatedly rescanning the function.
- The compiler reuses its pre-optimization verification result rather than
  running the optimizer's input verifier a second time.
- Potentially trapping arithmetic and memory operations remain non-removable.

The initial optimizer is deliberately conservative. It never removes stores,
loads, allocations, calls, iterator state operations, or aggregate writes.
This avoids changing observable behavior while the language's complete type,
memory, and effect systems are still being developed.

## Memory-management contract

Basic-C does not target a tracing garbage collector. The compiler is responsible
for determining storage duration and emitting deterministic storage operations.

The intended generated-program contract is:

- Scalar locals and temporaries use registers or statically planned stack slots.
- Fixed-size aggregates use stack or static storage when their lifetime and size
  are known at compile time.
- No implicit per-object runtime heap allocation is permitted.
- No tracing or stop-the-world garbage collector is part of the runtime.
- Programs that require dynamically sized storage must use an explicit,
  caller-provided storage region or an explicitly selected allocator API.
- The compiler must prove object lifetimes do not outlive their storage. If it
  cannot prove a safe placement, compilation must diagnose the program rather
  than silently insert an unbounded allocation.

This is a language/runtime contract, not a claim that the current compiler
implementation is already allocation-free. The compiler itself processes
arbitrary-sized source files and therefore still needs backing storage. Its
frontend currently contains individually allocated AST nodes
(`std::unique_ptr`) and dynamically growing standard containers. Replacing
those with compilation-lifetime arenas and contiguous node storage is a
separate implementation task. Such arenas are bulk-reclaimed; they are not a
garbage collector and do not manage objects in generated programs.

The IR optimizer's normal dense-`ValueId` dead-code-elimination path now uses
a contiguous value-state table and a vector worklist. Sparse externally-authored
IR retains a guarded associative fallback so an unusual ID cannot force a
huge dense allocation.

## API example

```cpp
#include "basicc/Compiler.hpp"

basicc::Compiler compiler;
basicc::CompilationResult result =
    compiler.compile(sourceText, "main.bac");

if (!result.ok()) {
    for (const auto& diagnostic : result.diagnostics) {
        // Report diagnostic.stage, diagnostic.filename,
        // diagnostic.location, and diagnostic.message.
    }
}

// result.module contains verified, optimized Basic-C IR.
```

## Current boundary

This pipeline currently produces optimized Basic-C IR. It does not yet emit
native machine code or C source. The C/LLVM backend, complete static type
checking, ABI definition, runtime, module linker, and executable driver remain
separate implementation milestones. The pipeline does not claim a native
executable was produced.
