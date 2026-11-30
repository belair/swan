# Swan Code Generation

Swan currently uses a portable C11 backend as its native-code bridge. The frontend
and Swan IR remain independent of the target machine. Clang compiles emitted C into
target-specific machine code and performs instruction selection, register allocation,
ABI lowering, object emission, and linking.

## Backend contract

- Input is a verified, optimized `basicc::ir::Module`.
- Output is C11 source plus structured diagnostics.
- Every SSA IR value is represented by a typed C temporary.
- IR basic blocks are emitted as labels and explicit `goto` control flow.
- Swan local `Allocate` instructions are represented by C automatic-storage
  variables. They do not call malloc or any other heap allocator.
- Unsupported IR operations fail with diagnostics; the backend never silently
  emits placeholder behavior.

## Current supported subset

- Integer, floating-point, boolean, string and null constants.
- Symbol-backed local stack slots and loads/stores.
- Unary and binary scalar operators.
- Direct calls to emitted Swan functions.
- The one-argument `print`, `println`, and `log` runtime intrinsics.
- Branches, conditional branches, returns and unreachable terminators.
- A generated C `main` wrapper for Swan `main()`.

Aggregate field access, collections/iterators, function values, indirect calls,
async lowering, and aggregate ABI rules remain explicit backend gaps. These must
be lowered or implemented before programs using those features can be compiled.
This backend is a code-generation milestone, not a claim that the complete Swan
language or end-to-end compiler is finished.
