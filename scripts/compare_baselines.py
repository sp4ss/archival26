#!/usr/bin/env python3
"""Compare acceptance and token counts from two baseline executables."""

import json
import subprocess
import sys


def run(executable: str, input_path: str) -> dict:
    result = subprocess.run([executable, input_path], check=False, capture_output=True, text=True)
    output = json.loads(result.stdout)
    output["exit_code"] = result.returncode
    return output


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: compare_baselines.py FLEX_BISON RUST FILE")
    first = run(sys.argv[1], sys.argv[3])
    second = run(sys.argv[2], sys.argv[3])
    if first.get("ok") != second.get("ok"):
        raise SystemExit(f"acceptance mismatch: {first} != {second}")
    if first.get("ok") and first.get("tokens") != second.get("tokens"):
        raise SystemExit(f"token mismatch: {first} != {second}")
    print(json.dumps({"ok": True, "first": first, "second": second}, separators=(",", ":")))


if __name__ == "__main__":
    main()
