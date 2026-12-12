#!/usr/bin/env python3
"""Generate Argon frontend workloads inspired by the Goose benchmark categories.

These are Argon-native source fixtures, not translations of Goose source. They
exercise only constructs currently accepted by Argon's frontend and IR pipeline.
"""

from pathlib import Path
import argparse


def calc(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"fn calc_{index}(a int, b int) -> int\n"
            f"    let x int = a + b * 3\n"
            f"    let y int = (a - b) * (a + 7)\n"
            f"    return x + y - (a * b)\n"
        )
    return "\n".join(parts)


def respond(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"struct Response_{index}\n"
            f"    status int\n"
            f"    body String\n"
            f"    count int\n"
            f"fn make_response_{index}(status int, body String) -> Response_{index}\n"
            f"    let response = Response_{index}(status, body, 3)\n"
            f"    return response\n"
        )
    return "\n".join(parts)


def sum_work(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"fn sum_{index}(limit int) -> int\n"
            f"    var total int = {index}\n"
            f"    for value in 0 upto limit\n"
            f"        total += value\n"
            f"    return total\n"
        )
    return "\n".join(parts)


def push_work(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"fn fixed_array_{index}() -> int\n"
            f"    let values = [{index}, {index + 1}, {index + 2}, {index + 3}]\n"
            f"    let first int = values[0]\n"
            f"    let last int = values[3]\n"
            f"    return first + last + values.length\n"
        )
    return "\n".join(parts)


def strlist(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"fn string_list_{index}() -> int\n"
            f"    let values = [\"alpha\", \"beta\", \"gamma\", \"delta\"]\n"
            f"    var count int = {index}\n"
            f"    for value in values\n"
            f"        count += 1\n"
            f"    return count\n"
        )
    return "\n".join(parts)


def graph(size: int) -> str:
    parts = []
    for index in range(size):
        parts.append(
            f"fn graph_walk_{index}() -> int\n"
            f"    let edges = [1, 2, 3, 4, 5, 6]\n"
            f"    var distance int = {index}\n"
            f"    for edge in edges\n"
            f"        if edge > 0\n"
            f"            distance += edge\n"
            f"    return distance\n"
        )
    return "\n".join(parts)


WORKLOADS = {
    "calc": calc,
    "respond": respond,
    "sum": sum_work,
    "push": push_work,
    "strlist": strlist,
    "graph": graph,
}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="build/bench-workloads")
    parser.add_argument("--sizes", default="24,96,384")
    args = parser.parse_args()

    output = Path(args.output)
    sizes = [int(value) for value in args.sizes.split(",")]

    for workload_name, build_source in WORKLOADS.items():
        for size in sizes:
            source = build_source(size)
            destination = output / workload_name / f"{size}.bac"
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(source, encoding="utf-8")
            print(f"{destination}: {len(source.encode('utf-8'))} bytes")


if __name__ == "__main__":
    main()
