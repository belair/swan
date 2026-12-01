# Swan LLVM Native Compiler Architecture

## Status

This document defines the target native compiler architecture. It is an implementation
plan, not a claim that the LLVM backend, native linker, or executable emitter already
exists. The current compiler still stops after Swan IR generation and optimization.

## Goals

- Compile `.swan` source files directly to native object files and executables.
- Use LLVM libraries for IR construction, verification, optimization, and target
  machine-code generation.
- Use LLVM's LLD linker for final executable linking.
- Do not generate C as an intermediate representation.
- Do not invoke Clang, GCC, or another language compiler to compile Swan programs.
- Keep the lexer, parser, semantic analyzer, and language-specific diagnostics
  independent from LLVM.
- Preserve the Swan CMM contract: generated programs have no implicit general-purpose
  heap allocation and no tracing garbage collector.

The Swan compiler itself is still a C++ application and must be built with a host C++
toolchain. That bootstrap requirement is separate from compiling Swan programs:
the resulting `swanc` must not shell out to Clang or another compiler.

## Canonical pipeline

```text
Source.swan
    |
    v
Lexer.cpp
    |  Tokens + source locations
    v
Parser.cpp
    |  AST
    v
Sema.cpp
    |  Typed AST / semantic model / layout and lifetime facts
    v
LLVM IR.cpp
    |  LLVMContext + llvm::Module + IRBuilder
    |  Verify generated LLVM IR
    v
LLVM.cpp
    |  LLVM optimization pipeline
    |  TargetMachine: LLVM IR -> assembly or object file
    v
Linker.cpp
    |  LLD: object files + Swan runtime + platform libraries
    v
Emitter.cpp
       Final artifact writing, diagnostics, cleanup, and output selection
```

The names above are the logical stage names. Source files should use conventional
C++ filenames: `Lexer.cpp`, `Parser.cpp`, `Sema.cpp`, `LLVMIR.cpp`,
`LLVM.cpp`, `Linker.cpp`, and `Emitter.cpp`. The unusual filename
`LLVM IR.cpp` is avoided because spaces in source filenames complicate build
systems and tooling.

## Stage contracts

### 1. Lexer.cpp

Input: source buffer and source identity.

Output: token stream with byte offsets, line/column locations, and diagnostics.

The lexer remains independent of LLVM. Tokens must retain enough source mapping
information for LLVM debug metadata and native diagnostic locations later.

### 2. Parser.cpp

Input: tokens.

Output: Swan AST and parser diagnostics.

The parser remains independent of LLVM. It must not create LLVM values, types,
basic blocks, or modules.

### 3. Sema.cpp

Input: AST.

Output: typed semantic representation, symbol bindings, resolved overloads,
generic instantiations, type layouts, calling-convention decisions, and CMM
storage/lifetime plans.

Semantic analysis must reject invalid programs before LLVM lowering. LLVM must
not be used as a substitute for Swan type checking.

CMM decisions belong here. The semantic model must specify storage duration,
ownership/borrow relationships if applicable, initialization, destruction,
escape behavior, and whether each value can be stack/static/register resident.
The backend must not silently introduce heap allocation to make an invalid
lifetime valid.

### 4. LLVMIR.cpp

Input: typed semantic representation.

Output: an owned LLVM module.

Responsibilities:

- Map resolved Swan types to canonical LLVM types.
- Lower functions, control flow, calls, aggregates, enums, pattern matching,
  async state machines, and global storage.
- Emit explicit initialization and deterministic cleanup according to CMM plans.
- Use target-independent LLVM IR wherever possible.
- Attach source locations and debug metadata.
- Verify the module before handing it to the backend.

This stage owns the mapping from Swan semantics to LLVM IR. It does not select
machine instructions or invoke a linker.

### 5. LLVM.cpp

Input: verified LLVM module and target configuration.

Output: optimized LLVM module, assembly, or object file.

Responsibilities:

- Initialize only the required LLVM target registries.
- Resolve target triple, CPU, feature set, relocation model, and code model.
- Construct TargetMachine and target DataLayout.
- Run the LLVM new-pass-manager optimization pipeline according to `-O0`,
  `-O1`, `-O2`, `-O3`, `-Os`, or `-Oz`.
- Verify IR after transformations in validation/debug builds.
- Emit assembly or object code through LLVM's target code-generation APIs.

No subprocess call to `clang`, `clang++`, `gcc`, or another compiler is
permitted in this stage.

### 6. Linker.cpp

Input: object files, runtime archives/bitcode as appropriate, link options, and
target platform.

Output: linked executable or shared library.

Use LLD (the LLVM project's linker) through its supported library interfaces
where practical. If an in-process LLD library integration is not available for
a target, invoking the matching `ld.lld`, `lld-link`, or `wasm-ld`
linker executable is acceptable. Invoking a compiler driver is not.

The linker stage must handle platform startup objects, system libraries,
library search paths, symbol resolution, relocations, and target-specific
linker options. These platform dependencies are not language compilers.

### 7. Emitter.cpp

Input: requested output kind and the result from LLVM.cpp / Linker.cpp.

Output: the user-requested artifact at the requested path.

Supported output kinds:

- LLVM IR (`.ll` or bitcode `.bc`)
- Assembly (`.s`)
- Object file (`.o` / platform equivalent)
- Native executable (default)
- Shared library when the platform and ABI support it

Emitter owns output naming, temporary-file management, atomic final replacement,
cleanup on failure, and consistent diagnostics. It does not generate machine
instructions or perform symbol resolution itself.

## Build and dependency policy

- Require LLVM development packages and CMake's LLVM package configuration.
- Link Swan's backend against the smallest required LLVM components rather than
  depending on the entire LLVM installation.
- Use LLVM's C++ APIs directly for IR and target code generation.
- Use LLD for linking; LLD is a separate LLVM project and may be packaged
  separately from LLVM development libraries.
- Do not require Clang to compile Swan source programs.
- Building the `swanc` C++ executable still requires a host C++ compiler.
- CI must install pinned/supported LLVM and LLD packages and test a real native
  executable, not only successful IR generation.

The initial supported target should be the CI host triple. Cross-compilation is
added only after target-specific runtime, ABI, and linker tests exist.

## CMM backend invariants

- No implicit heap allocation may be introduced by lowering.
- No garbage collector is linked or required.
- Fixed-size local values use registers, stack slots, or static storage according
  to semantic lifetime analysis.
- Values returned from functions must use a valid ABI return strategy; stack
  addresses may never escape their owning frame.
- Dynamic-size values require a statically bounded representation or an explicit
  caller-provided storage region. The backend must diagnose unsupported cases.
- Async frames and closures must have explicit, statically understood storage
  plans. They must not silently fall back to heap allocation.
- Runtime helpers must preserve these invariants.

## Error handling and ownership

Each stage returns a structured result containing either its output or diagnostics.
No stage should terminate the process. The driver owns the compilation session;
the emitter owns temporary artifact cleanup.

LLVMContext, Module, TargetMachine, and pass-manager lifetimes must be explicit.
An LLVM module must not outlive its LLVMContext. Parallel compilation should use
independent per-compilation contexts unless an LLVM API explicitly documents safe
sharing.

## Validation milestones

1. Build and link against LLVM without changing Swan source semantics.
2. Lower integer literals, local bindings, arithmetic, and return statements.
3. Emit object files and link a minimal `main` executable with LLD.
4. Execute generated binaries in CI and validate exit codes/output.
5. Add branches, loops, calls, aggregates, enums, and globals.
6. Add ABI, debug info, optimization-level, and cross-target tests.
7. Port async and all CMM lifetime/storage features without heap fallbacks.
8. Remove the legacy C code-generation backend after feature parity and test
   coverage are established.

A stage is complete only when its output is consumed by the next stage and
integration tests validate the behavior. Merely compiling the stage's library
does not count as end-to-end compiler support.
