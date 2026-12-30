"""Compare six alternating pairs under one outer benchmark guard."""

import argparse
import hashlib
import json
import os
import platform
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser()
for flag in ("base", "head", "output"):
    parser.add_argument("--" + flag, type=Path, required=True)
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
runs = []


def read(*cmd):
    return subprocess.check_output(cmd, text=True).strip()


record = {
    "cpu": os.environ["ROWS_CPU"],
    "host": platform.platform(),
    "compiler": read("/usr/bin/c++", "--version"),
    "base": read("git", "merge-base", "HEAD", "origin/master"),
    "head": read("git", "rev-parse", "HEAD"),
    "workers": 10,
    "columns": ["children_ns", "fog_ns", "writes", "evaluated", "restamped"],
    "runs": runs,
}
passed = True
for pair in range(1, 7):
    times = {}
    for arm in ["base", "head"] if pair % 2 else ["head", "base"]:
        tree = getattr(args, arm)
        result = read("fleet-run", "--build-dir", str(tree), "Rows")
        rows = [
            list(map(int, line.split()[1:]))
            for line in result.splitlines()
            if line.startswith("PASS ")
        ]
        size, total, warm = next(
            list(map(int, line.split()[1:]))
            for line in result.splitlines()
            if line.startswith("ROWS ")
        )
        if (
            size != {"base": 144, "head": 80}[arm]
            or total != 500000500000
            or warm != 1000000
            or len(rows) != 40
            or any(row[2:] != [1000000, 1000000, 0] for row in rows)
        ):
            raise RuntimeError("fixture failed")
        times[arm] = [min(row[i] for row in rows) for i in (0, 1)]
        runs.append(
            dict(
                pair=pair,
                arm=arm,
                quiet="unknown",
                size=size,
                position_sum=total,
                warm_body_carriers=warm,
                binary=hashlib.sha256((tree / "Rows").read_bytes()).hexdigest(),
                minima_ns=times[arm],
                passes=rows,
            )
        )
        (args.output / "manifest.json").write_text(json.dumps(record, indent=2) + "\n")
    print(pair, times, flush=True)
    passed &= all(h <= b for b, h in zip(times["base"], times["head"]))
if not passed:
    raise SystemExit("slower pair")
