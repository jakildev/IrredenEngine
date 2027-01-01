"""Compare six alternating pairs under one outer benchmark guard.

Native-Windows variant of the macOS driver. The fixture, pairing, checks and
pass rule are the same; only the compiler path, the executable suffix and the
way fleet-run is launched differ. Run it from the PR checkout.
"""

import argparse
import hashlib
import json
import os
import platform
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path.cwd() / "scripts"))
from verify_common import platform_launch_argv, resolve_fleet_run  # noqa: E402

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
    "compiler": read("C:/msys64/mingw64/bin/c++.exe", "--version").splitlines()[0],
    "base": read("git", "merge-base", "HEAD", "origin/master"),
    "head": read("git", "rev-parse", "HEAD"),
    "workers": 10,
    "columns": ["children_ns", "fog_ns", "writes", "evaluated", "restamped"],
    "runs": runs,
}
fleet_run = resolve_fleet_run()
passed = True
for pair in range(1, 7):
    times = {}
    for arm in ["base", "head"] if pair % 2 else ["head", "base"]:
        tree = getattr(args, arm).resolve()
        result = read(
            *platform_launch_argv(
                [fleet_run, "--build-dir", tree.as_posix(), "Rows"]
            )
        )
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
                binary=hashlib.sha256((tree / "Rows.exe").read_bytes()).hexdigest(),
                minima_ns=times[arm],
                passes=rows,
            )
        )
        (args.output / "manifest.json").write_text(json.dumps(record, indent=2) + "\n")
    print(pair, times, flush=True)
    passed &= all(h <= b for b, h in zip(times["base"], times["head"]))
if not passed:
    raise SystemExit("slower pair")
