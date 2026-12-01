# Swan performance benchmarks

The GitHub Actions pipeline runs a repeatable frontend compilation benchmark on
every push, pull request, and manual workflow dispatch.

## Workload design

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
`bac-check` command, so the measurement includes lexing, parsing, semantic
analysis, IR generation, IR verification, optimization, process startup, and
source-file I/O.

## Measurement method

- One warm-up compilation per fixture.
- Five measured whole-process runs per fixture.
- Median, minimum, and maximum wall-clock latency are recorded.
- Source size, token count, and source MiB/s are recorded alongside latency.
- JSON and CSV results are uploaded as the `swan-benchmark-results` GitHub
  Actions artifact.

The process-startup and file-I/O costs are intentionally included, matching
the whole-process style used by the Goose benchmark suite. Compare results
only across runs using comparable GitHub runner images; shared-runner noise
makes small differences inconclusive.

## Runtime status

Runtime benchmarks are deliberately marked unavailable. Swan currently
produces optimized IR; it does not yet emit a native executable or provide a
complete executable runtime. Timing a C++ surrogate or the compiler itself
would not be a Swan runtime measurement and would produce misleading results.
Once the native backend and runtime are operational, add execution benchmarks
using the same workload definitions and report compilation, startup, and
steady-state execution separately.
