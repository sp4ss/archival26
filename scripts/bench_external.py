#!/usr/bin/env python3
"""Measure external baseline executables with an explicit process-level label."""

import argparse
import json
import pathlib
import statistics
import subprocess
import time


def measure(name: str, executable: str, input_path: str, runs: int) -> dict:
    observations = []
    parsed = None
    for _ in range(3):
        subprocess.run([executable, input_path], check=True, capture_output=True, text=True)
    for _ in range(runs):
        start = time.perf_counter_ns()
        result = subprocess.run([executable, input_path], check=True, capture_output=True, text=True)
        observations.append(time.perf_counter_ns() - start)
        parsed = json.loads(result.stdout)
    observations.sort()
    index = lambda fraction: observations[int(fraction * (len(observations) - 1))]
    return {
        "name": name,
        "median_ns": index(0.50),
        "p05_ns": index(0.05),
        "p95_ns": index(0.95),
        "mean_ns": statistics.mean(observations),
        "work": parsed.get("tokens", 0),
        "allocations": None,
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runs", type=int, default=30)
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--flex-bison", required=True)
    parser.add_argument("--rust", required=True)
    args = parser.parse_args()
    result = {
        "schema": 1,
        "label": "T1-mac-process",
        "runs": args.runs,
        "bytes": pathlib.Path(args.input).stat().st_size,
        "samples": [
            measure("flex_bison_process", args.flex_bison, args.input, args.runs),
            measure("rust_std_process", args.rust, args.input, args.runs),
        ],
    }
    pathlib.Path(args.output).write_text(json.dumps(result, separators=(",", ":")) + "\n")
    for sample in result["samples"]:
        print(f'{sample["name"]} median_ns={sample["median_ns"]} tokens={sample["work"]}')


if __name__ == "__main__":
    main()
