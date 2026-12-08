# Swan performance benchmarks

The repository contains two distinct benchmark tracks:

1. A frontend compilation suite for measuring compiler throughput.
2. A native Swan runtime workload for measuring execution time separately from compilation.

## Frontend compilation workloads

The workload categories are inspired by the public
[Goose benchmark suite](https://github.com/aardappel/goose), especially its
`calc`, `respond`, `sum`, `push`, `strlist`, and `graph` programs.
Swan fixtures are independently written; they are not copied or translated
Goose programs. Each fixture uses constructs supported by Swan's current
frontend:

| Workload | Frontend pressure |
| --- | --- |
| `calc` | Arithmetic expression parsing, type checking, and IR generation |
| `respond` | Struct declarations, fields, constructor checking, and function signatures |
| `sum` | Loop parsing, range checking, mutable locals, and control-flow IR |
| `push` | Fixed array construction, indexing, and aggregate type checking |
| `strlist` | String literals, arrays, iteration, and member access |
| `graph` | Typed array parameters, iteration, branches, and accumulation |

The default scales are 24, 96, and 384 generated functions/records per
workload. The generated source files are compiled through the public
`swanc` command, so the measurement includes lexing, parsing, semantic
analysis, IR generation, IR verification, optimization, process startup, and
source-file I/O.

## Native runtime workload: pi digit search

The executable workload is [`benchmarks/pi_search.swan`](benchmarks/pi_search.swan).
It searches for the seven-digit pattern `8258901` in the first 1,000,000
decimal digits of pi. The search itself is implemented in Swan: it reads the
digit stream from standard input and maintains a rolling seven-digit integer
window. The loop uses integer arithmetic and does not rely on floating-point
division or Python-generated Swan source.

The GitHub Actions workflow
[`.github/workflows/pi-search-benchmark.yml`](.github/workflows/pi-search-benchmark.yml)
performs these steps:

1. Build `swanc` and the Swan runtime.
2. Generate the one-million-digit input file. Python/mpmath is used only to
   prepare the input data; it does not search the digits or execute the
   workload.
3. Compile the committed `.swan` source directly with
   `swanc -O2 benchmarks/pi_search.swan -o build/pi_search`.
4. Run the generated native executable five times with the digit file on stdin.
5. Verify the program's reported match index and upload JSON timing results.

The input-generation step is outside both measured intervals. Compilation
time includes the `swanc` process and native link. Runtime includes executable
startup, reading the digit stream, and the Swan search. Both are reported in
seconds; runtime reports all five runs plus median, minimum, and maximum.
Results are uploaded as the `swan-pi-pattern-search` Actions artifact.

The expected result for this exact pattern and input range is no match
(`match_index = -1`). The executable validates that result and exits
unsuccessfully if it finds a match, so a passing benchmark also validates the
search result.

### Reference result

<sub>GitHub Actions run 13 · 2026-12-06 · ubuntu-26.04 · Swan `-O2`</sub>

| Measurement | Result |
| --- | ---: |
| Compilation and native link | 0.080982 s |
| Runtime run 1 | 0.012941 s |
| Runtime run 2 | 0.011838 s |
| Runtime run 3 | 0.011726 s |
| Runtime run 4 | 0.013379 s |
| Runtime run 5 | 0.011703 s |
| Runtime median | 0.011838 s |
| Runtime minimum | 0.011703 s |
| Runtime maximum | 0.013379 s |

Validation passed in all five runs; each reported `match_index=-1`.
These numbers are a reference for this runner image, not a cross-machine
performance guarantee. The JSON result is attached to the
[`swan-pi-pattern-search` workflow artifact](https://github.com/lstudiolab/swan/actions/runs/47644390682).

## Cross-language runtime and compilation comparison

The cross-language benchmark uses four independently written native source
files with the same algorithm and C standard-library input/output path:

- [Swan](benchmarks/pi_search.swan)
- [Rust](benchmarks/pi_search.rs)
- [C](benchmarks/pi_search.c)
- [C++](benchmarks/pi_search.cpp)

All four read the exact same generated one-million-digit pi file from stdin,
search for `8258901` with the same integer rolling-window recurrence, and
print the zero-based match index. The benchmark compiles Swan with
`swanc -O2`, Rust with `rustc -C opt-level=2`, C with `clang -O2`, and
C++ with `clang++ -O2`. Each executable is run five times. Every run must
report `match_index=-1` or the workflow fails.

### Verified result

<sub>GitHub Actions run 14 · 2026-12-06 · Ubuntu 26.04 · LLVM/Clang 21 · Rust stable</sub>

| Language | Compile + link (s) | Runtime median (s) | Runtime min (s) | Runtime max (s) |
| --- | ---: | ---: | ---: | ---: |
| **Swan** | **0.074230** | **0.010907** | 0.010748 | 0.016693 |
| Rust | 0.852363 | 0.010106 | 0.010008 | 0.010218 |
| C | 0.063146 | **0.010012** | **0.009898** | 0.010109 |
| C++ | 0.135438 | 0.010562 | 0.010512 | 0.010640 |

Individual runtime measurements (seconds):

| Language | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Swan | 0.016693 | 0.010907 | 0.010910 | 0.010760 | 0.010748 |
| Rust | 0.010018 | 0.010008 | 0.010218 | 0.010129 | 0.010106 |
| C | 0.009987 | 0.009898 | 0.010109 | 0.010051 | 0.010012 |
| C++ | 0.010562 | 0.010640 | 0.010579 | 0.010512 | 0.010530 |

All 20 executions passed result validation. On this runner, Swan's median
runtime was approximately 8.9% slower than C, 7.9% slower than Rust, and
3.3% slower than C++. The absolute differences are small (less than one
millisecond). The first Swan run was an outlier, so the median is the more
useful central estimate.

Compilation and linking took 0.074230 seconds for Swan: about 17.6% longer
than C, but substantially shorter than this single-file Rust and C++
invocation. Compile-time comparisons are compiler-invocation measurements,
not a language-independent measure of compiler throughput; toolchain startup,
standard-library linking, and compiler implementation differ.

The [comparison workflow](.github/workflows/pi-search-benchmark.yml) uploads
the JSON and Markdown reports as the
[`swan-rust-c-cpp-pi-comparison` artifact](https://github.com/lstudiolab/swan/actions/runs/47645089663).
The input generation and report formatting are outside the measured compile
and runtime intervals.

## Measurement method and interpretation

- Keep frontend compilation and native runtime measurements separate.
- Runtime uses five measured whole-process executions after input generation.
- Compilation and each runtime execution are timed with nanosecond wall-clock
  timestamps and serialized as seconds with six decimal places.
- Compare results only across runs using comparable GitHub runner images;
  shared-runner noise makes small differences inconclusive.
- The native runtime result measures the Swan-generated executable, not a
  C++ or Python surrogate.

## Compiler hot-path optimization comparison

A before/after CI comparison measured the lexer and semantic-analysis hot-path
changes on the same GitHub Actions runner platform (Linux x86-64, four reported
CPUs). Each workload/scale pair used one warmup and five measured whole-process
compilations.

- Baseline: main commit `a6e20b442fa87f97c6f173090a64af9438690e24`,
  [CI run 47995946723](https://github.com/belair/swan/actions/runs/47995946723).
- Candidate: commit `7a54e6be0dde9c7a529ec3d38c9f6f3020682abe`,
  [CI run 48004190893](https://github.com/belair/swan/actions/runs/48004190893).
- Both runs uploaded the `swan-benchmark-results` artifact. The candidate
  includes allocation-free keyword hash dispatch, the ASCII identifier fast
  path, allocation-free type-alias canonicalization, and scalar type-check
  fast paths. The later trait-discovery traversal optimization is not included
  in these measurements.

Across all 18 workload/scale pairs, the arithmetic mean of median compile
time fell from **112.829 ms** to **96.192 ms** (**14.7% lower**), corresponding
to a **1.166x geometric mean speedup**. The scale-384 results were:

| Workload | Baseline median (ms) | Candidate median (ms) | Reduction |
| --- | ---: | ---: | ---: |
| calc | 386.090 | 344.586 | 10.75% |
| graph | 453.878 | 403.575 | 11.08% |
| push | 293.294 | 259.833 | 11.41% |
| respond | 203.829 | 155.293 | 23.81% |
| strlist | 259.283 | 206.753 | 20.26% |
| sum | 173.880 | 134.695 | 22.54% |

This is a single before/after CI comparison, not a controlled multi-run
statistical study. Treat the percentages as an initial measured result and
repeat the comparison on additional runs before making fine-grained claims.
