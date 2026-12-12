#!/usr/bin/env python3
"""Measure whole-process Argon compilation latency for Goose-shaped workloads."""

from __future__ import annotations

import argparse
import csv
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import sys
import time


TOKEN_PATTERN = re.compile(r"\((\d+) tokens,")


def run_once(compiler: str, source: Path) -> tuple[float, int]:
    started = time.perf_counter()
    process = subprocess.run(
        [compiler, str(source)],
        check=False,
        capture_output=True,
        text=True,
    )
    elapsed_ms = (time.perf_counter() - started) * 1000.0

    if process.returncode != 0:
        sys.stderr.write(process.stdout)
        sys.stderr.write(process.stderr)
        raise RuntimeError(f"Compilation failed for {source}")

    output = process.stdout + process.stderr
    match = TOKEN_PATTERN.search(output)
    if match is None:
        raise RuntimeError(f"Could not read compiler statistics for {source}")

    return elapsed_ms, int(match.group(1))


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--workloads", default="build/bench-workloads")
    parser.add_argument("--output", default="build/benchmark-results")
    parser.add_argument("--repetitions", type=int, default=5)
    parser.add_argument("--warmups", type=int, default=1)
    args = parser.parse_args()

    compiler = str(Path(args.compiler).resolve())
    workloads_root = Path(args.workloads)
    output_root = Path(args.output)
    output_root.mkdir(parents=True, exist_ok=True)

    rows = []
    for source in sorted(workloads_root.glob("*/*.bac")):
        workload = source.parent.name
        size = int(source.stem)

        for _ in range(args.warmups):
            run_once(compiler, source)

        samples = []
        token_count = 0
        for _ in range(args.repetitions):
            elapsed_ms, token_count = run_once(compiler, source)
            samples.append(elapsed_ms)

        median_ms = statistics.median(samples)
        source_bytes = source.stat().st_size
        rows.append({
            "workload": workload,
            "scale": size,
            "source_bytes": source_bytes,
            "tokens": token_count,
            "median_compile_ms": round(median_ms, 3),
            "min_compile_ms": round(min(samples), 3),
            "max_compile_ms": round(max(samples), 3),
            "source_mb_per_second": round(
                (source_bytes / (1024.0 * 1024.0)) / (median_ms / 1000.0), 3
            ),
            "samples_ms": [round(sample, 3) for sample in samples],
        })

        print(
            f"{workload:8} scale={size:4} "
            f"bytes={source_bytes:8} tokens={token_count:7} "
            f"median={median_ms:9.3f} ms "
            f"source-throughput={rows[-1]['source_mb_per_second']:8.3f} MiB/s"
        )

    if not rows:
        raise RuntimeError(f"No workload fixtures found under {workloads_root}")

    report = {
        "benchmark": "Argon frontend compilation",
        "method": "whole-process argonc wall-clock; includes process startup and file I/O",
        "compiler": compiler,
        "platform": platform.platform(),
        "python": sys.version,
        "cpu_count": os.cpu_count(),
        "warmups": args.warmups,
        "repetitions": args.repetitions,
        "runtime": {
            "status": "not_measurable",
            "reason": "Argon currently emits optimized IR and has no executable backend/runtime",
        },
        "workload_origin": (
            "Workload categories are inspired by Goose's calc, respond, sum, "
            "push, strlist, and graph benchmarks. Argon fixtures are independently "
            "written and limited to constructs supported by the current frontend."
        ),
        "results": rows,
    }

    json_path = output_root / "results.json"
    csv_path = output_root / "results.csv"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    with csv_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(
            stream,
            fieldnames=[
                "workload",
                "scale",
                "source_bytes",
                "tokens",
                "median_compile_ms",
                "min_compile_ms",
                "max_compile_ms",
                "source_mb_per_second",
                "samples_ms",
            ],
        )
        writer.writeheader()
        for row in rows:
            writer.writerow({**row, "samples_ms": json.dumps(row["samples_ms"])})

    print(f"JSON report: {json_path}")
    print(f"CSV report:  {csv_path}")
    print("Runtime benchmark: skipped (no Argon executable backend/runtime)")


if __name__ == "__main__":
    main()
