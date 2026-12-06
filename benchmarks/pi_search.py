#!/usr/bin/env python3
"""Generate and run a native Swan search over the first 1,000,000 decimal digits of pi."""
from __future__ import annotations

import argparse
import json
import statistics
import subprocess
import tempfile
import time
from pathlib import Path

import mpmath as mp

PATTERN = "8258901"
DIGIT_COUNT = 1_000_000
CHUNK_WIDTH = 16


def make_source(digits: str, expected: int) -> str:
    chunks = [str(int("1" + digits[i:i + CHUNK_WIDTH])) for i in range(0, len(digits), CHUNK_WIDTH)]
    # The decimal digit count is divisible by 16; retain this guard for future scale changes.
    if len(digits) % CHUNK_WIDTH:
        chunks[-1] = str(int(digits[-(len(digits) % CHUNK_WIDTH):]))
    count = len(chunks)
    lines = [
        "fn main()",
        "    let chunks = [" + ", ".join(chunks) + "]",
        "    var found int = -1",
        "    var i int = 0",
        f"    while i < {count} && found == -1",
        f"        let current int = chunks[i] - {10 ** CHUNK_WIDTH}",
        "        var next int = 0",
        f"        if i < {count - 1}",
        f"            next = chunks[i + 1] - {10 ** CHUNK_WIDTH}",
    ]
    for offset in range(10):
        divisor = 10 ** (CHUNK_WIDTH - 1 - offset)
        lines += [
            "        if found == -1",
            f"            if (current / {divisor}) % 10000000 == {int(PATTERN)}",
            f"                found = i * {CHUNK_WIDTH} + {offset}",
        ]
    for offset in range(10, 16):
        suffix = CHUNK_WIDTH - offset
        prefix = 7 - suffix
        suffix_mod = 10 ** suffix
        prefix_mul = 10 ** prefix
        next_divisor = 10 ** (CHUNK_WIDTH - prefix)
        lines += [
            f"        if i < {count - 1} && found == -1",
            f"            if ((current % {suffix_mod}) * {prefix_mul} + (next / {next_divisor})) == {int(PATTERN)}",
            f"                found = i * {CHUNK_WIDTH} + {offset}",
        ]
    lines += [
        "        i += 1",
        f"    if found == {expected}",
        '        print("PASS")',
        "    else",
        '        print("FAIL")',
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--runs", type=int, default=5)
    args = parser.parse_args()

    mp.mp.dps = DIGIT_COUNT + 20
    pi_text = mp.nstr(mp.pi, n=DIGIT_COUNT + 1)
    digits = pi_text.split(".", 1)[1][:DIGIT_COUNT]
    if len(digits) != DIGIT_COUNT:
        raise RuntimeError(f"Expected {DIGIT_COUNT} pi digits, generated {len(digits)}")
    expected = digits.find(PATTERN)

    output_dir = Path(args.output)
    output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="swan-pi-search-") as temp:
        source = Path(temp) / "pi_search.swan"
        executable = Path(temp) / "pi_search"
        source.write_text(make_source(digits, expected), encoding="utf-8")

        compile_start = time.perf_counter()
        compiled = subprocess.run(
            [args.compiler, "-O2", str(source), "-o", str(executable)],
            text=True, capture_output=True, check=False,
        )
        compile_seconds = time.perf_counter() - compile_start
        if compiled.returncode:
            raise RuntimeError(
                "Swan compilation failed:\n" + compiled.stdout + compiled.stderr
            )

        runtime_seconds = []
        outputs = []
        for _ in range(args.runs):
            start = time.perf_counter()
            run = subprocess.run([str(executable)], text=True, capture_output=True, check=False)
            elapsed = time.perf_counter() - start
            if run.returncode:
                raise RuntimeError("Swan program failed:\n" + run.stdout + run.stderr)
            output = run.stdout.strip()
            if output != "PASS":
                raise RuntimeError(f"Swan search validation failed: {output!r}; expected index {expected}")
            runtime_seconds.append(elapsed)
            outputs.append(output)

    result = {
        "workload": "Pi decimal digit pattern search",
        "pattern": PATTERN,
        "digits_searched": DIGIT_COUNT,
        "indexing": "zero-based within digits after the decimal point",
        "match_index": expected,
        "match_found": expected >= 0,
        "compiler_optimization": "-O2",
        "compile_seconds": round(compile_seconds, 6),
        "runtime_runs_seconds": [round(x, 6) for x in runtime_seconds],
        "runtime_median_seconds": round(statistics.median(runtime_seconds), 6),
        "runtime_min_seconds": round(min(runtime_seconds), 6),
        "runtime_max_seconds": round(max(runtime_seconds), 6),
        "validation": "PASS",
    }
    (output_dir / "pi-search-results.json").write_text(
        json.dumps(result, indent=2) + "\n", encoding="utf-8"
    )
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
