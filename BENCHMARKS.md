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

## Measurement method and interpretation

- Keep frontend compilation and native runtime measurements separate.
- Runtime uses five measured whole-process executions after input generation.
- Compilation and each runtime execution are timed with nanosecond wall-clock
  timestamps and serialized as seconds with six decimal places.
- Compare results only across runs using comparable GitHub runner images;
  shared-runner noise makes small differences inconclusive.
- The native runtime result measures the Swan-generated executable, not a
  C++ or Python surrogate.
