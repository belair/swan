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
- Unary and binary scalar operators, including floating division, integer division,
  logical XOR, three-way comparison, unsigned right shift, string comparison, and
  stack-backed string concatenation.
- Direct calls to emitted Swan functions and statically resolved function references.
- Indirect calls when the function-reference target and signature are statically known.
- Struct declarations, positional struct construction, and local struct field reads/writes.
- Payload-free enums use integer discriminants. Payload-bearing enums use tagged C structs with typed variant unions, positional payload construction, and tag-based equality/matching.
- The one-argument `print`, `println`, and `log` runtime intrinsics.
- String concatenation and single-byte string indexing using compiler-managed
  stack storage (no heap allocator), with runtime bounds checks.
- Branches, conditional branches, returns and unreachable terminators.
- A generated C `main` wrapper for Swan `main()`.

Array literals lower to runtime-length slice descriptors with compiler-owned
backing storage in the containing function scope. Array indexing and mutation
perform runtime bounds checks. String and array iteration lower to explicit
iterator state. These operations do not call a heap allocator. Array literals
currently have fixed length after construction; capacity growth and append/remove
operations are not part of this slice contract.

Nested functions use closure conversion with typed environment records. Captures are passed by reference through stack-resident environment descriptors, so captured mutation is shared and no heap allocation is emitted. Function values use explicit `Function<Return, Arguments...>` signatures and a uniform closure record. Calls dispatch through a signature-specific function-pointer cast and pass the environment only for internal functions. Closure values are non-escaping: they must not outlive the activation that owns their captures. Async/await currently uses eager task lowering: async function bodies execute synchronously and return a completed, typed task value; `await` checks completion and extracts the result. This does not yet provide suspension, scheduling, or concurrent execution. Enum payload variants are
not supported; enums currently lower as compiler-assigned integer discriminants. Aggregate values
currently use C's target ABI and require layout-compatible field types; recursive
by-value aggregate layouts and cross-module aggregate ABI are not yet validated.
This backend is a code-generation milestone, not a claim that the complete Swan
language or end-to-end compiler is finished.


### C backend hardening

The backend sanitizes C reserved words and reserved leading-underscore identifiers
when emitting source-level type and member names. String literals use fixed-width
octal escapes for non-printable and non-ASCII bytes so a following hexadecimal
character cannot be consumed as part of a C hexadecimal escape. The print/log
intrinsic accepts only the scalar types for which the backend emits a matching
format string; unsupported aggregate, pointer, null, and iterator values produce
a diagnostic instead of malformed C.


## String representation limits

The current IR represents strings as NUL-terminated byte strings in the C backend.
String indexing is byte-oriented, not Unicode-scalar-oriented. Embedded NUL bytes
are therefore not preserved by string length, comparison, concatenation, or print
operations. A length-carrying string representation is required before those
semantics can be implemented correctly.


## Runtime memory diagnostics and hardening

The reference-counted runtime tracks live allocation bytes/objects, peak bytes/objects,
allocation failures, invalid retain/release attempts, and reference-count saturation.
The C ABI exposes snapshots through `__swan_memory_stats` and resets peak counters
to the current live baseline through `__swan_memory_stats_reset_peak`. These counters
are intended for diagnostics, stress tests, and runtime monitoring; they do not replace
a process-wide allocator profiler.

The allocation registry uses shared locking for concurrent retain lookups and exclusive
locking for allocation/final release. Reference-count saturation is fail-safe: a
saturated object is never decremented or freed, avoiding premature destruction at the
cost of a detectable leak. AddressSanitizer and UndefinedBehaviorSanitizer can be
enabled for the runtime test target with `-DSWAN_ENABLE_RUNTIME_SANITIZERS=ON`.

## Whole-project object output

The source passed to `swanc` is the project entry module. Its import graph is resolved,
dependency-ordered, combined into one compiler module, and passed through one LLVM
module/code-generation invocation. Therefore `swanc -c -O2 -o project.o src/main.swan`
emits one object containing the entry module and all supported imported Swan modules.
This is ahead-of-time object generation, not JIT execution. The object can be linked with
the Swan runtime when producing an executable.
