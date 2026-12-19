#!/usr/bin/env python3
"""Regenerate the main-thread core-placement record tables."""

import argparse
import json
import re
import statistics
from collections import Counter
from pathlib import Path

EXPECTED = {
    "probe": {"one-sleep": 10, "slice-1ms": 10},
    "offscreen": {"one-sleep": 30, "slice-1ms": 30},
    "presented": {"one-sleep": 30},
    "pins": {
        "short-one-sleep": 12,
        "long-one-sleep": 12,
        "short-slice-1ms": 12,
        "long-slice-1ms": 12,
    },
}
EXPECTED_HEAD = "afaa71044adf4977dd0da3fe597acd6934e47b17"
EXPECTED_BINARY = "4555ab89115ec52d9bea54bb753072dcd41b767570d3e8fe83e80ee0b22de1c1"
EXPECTED_WORKLOAD = "entity_count=1000000"
SLOW_SHARE = 5.0

EFFICIENCY_RE = re.compile(
    r"^Steady efficiency-core starts: (\d+)/(\d+) \(([0-9.]+)%\) cores=0-3$",
    re.MULTILINE,
)
CORES_RE = re.compile(r"^Steady frame start cores: (.+) of (\d+)$", re.MULTILINE)
FRAME_RE = re.compile(r"^Steady frame time .*?avg=([0-9.]+)ms", re.MULTILINE)
STARTS_RE = re.compile(
    r"^Steady frame overlap starts: joined=(\d+) unpaced=(\d+) "
    r"short=(\d+) long=(\d+) of (\d+)$",
    re.MULTILINE,
)


def read_run(report_path):
    text = report_path.read_text()
    manifest = json.loads((report_path.parent / "manifest.json").read_text())
    efficiency = EFFICIENCY_RE.search(text)
    cores = CORES_RE.search(text)
    frame = FRAME_RE.search(text)
    starts = STARTS_RE.search(text)
    if not all((efficiency, cores, frame, starts)):
        raise SystemExit(f"missing placement reading: {report_path}")
    if EXPECTED_WORKLOAD not in text.splitlines()[1]:
        raise SystemExit(f"wrong workload: {report_path}")
    if manifest["head"] != EXPECTED_HEAD or manifest["binary_sha256"] != EXPECTED_BINARY:
        raise SystemExit(f"unexpected binary: {report_path}")
    run = manifest["runs"][0]
    if not run["clean"] or run["exit_code"] != 0:
        raise SystemExit(f"unclean run: {report_path}")
    samples = int(efficiency.group(2))
    if samples != 225 or int(cores.group(2)) != samples or int(starts.group(5)) != samples:
        raise SystemExit(f"unexpected steady sample count: {report_path}")
    return {
        "share": 100.0 * int(efficiency.group(1)) / samples,
        "histogram": cores.group(1),
        "frame_mean": float(frame.group(1)),
        "starts": tuple(int(starts.group(index)) for index in range(1, 5)),
        "quiet": run["quiet"],
    }


def load(record_root):
    rows = {}
    for batch, arms in EXPECTED.items():
        for arm, expected_count in arms.items():
            reports = sorted(
                (record_root / "raw" / batch).glob(f"r*/{arm}/run-1.txt"),
                key=lambda path: int(path.parts[-3][1:]),
            )
            if len(reports) != expected_count:
                raise SystemExit(
                    f"{batch}/{arm}: found {len(reports)} reports, expected {expected_count}"
                )
            rows[(batch, arm)] = [
                (int(path.parts[-3][1:]), read_run(path)) for path in reports
            ]
    return rows


def print_summary(rows):
    print(
        "| Batch | Arm | Runs | Slow runs (>5%) | Over 10% | Median share | "
        "Highest share | Mean frame avg |"
    )
    print("|---|---|---:|---:|---:|---:|---:|---:|")
    for (batch, arm), runs in rows.items():
        shares = [run["share"] for _, run in runs]
        frames = [run["frame_mean"] for _, run in runs]
        print(
            f"| {batch} | {arm} | {len(runs)} | "
            f"{sum(share > SLOW_SHARE for share in shares)} | "
            f"{sum(share > 10.0 for share in shares)} | "
            f"{statistics.median(shares):.2f}% | {max(shares):.2f}% | "
            f"{statistics.fmean(frames):.3f} ms |"
        )


def print_details(rows):
    print(
        "\n| Batch | Round | Arm | E-core share | "
        "Starts joined/unpaced/short/long | Core histogram |"
    )
    print("|---|---:|---|---:|---|---|")
    for (batch, arm), runs in rows.items():
        for round_number, run in runs:
            starts = "/".join(str(value) for value in run["starts"])
            print(
                f"| {batch} | {round_number} | {arm} | {run['share']:.2f}% | "
                f"{starts} | {run['histogram']} |"
            )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--details", action="store_true")
    args = parser.parse_args()
    record_root = Path(__file__).resolve().parent
    rows = load(record_root)
    print_summary(rows)
    if args.details:
        print_details(rows)
    quiet_values = Counter(
        run["quiet"] for runs in rows.values() for _, run in runs
    )
    run_count = sum(EXPECTED[batch][arm] for batch, arm in rows)
    print(f"\nValidated {run_count} runs; quiet={dict(quiet_values)}")


if __name__ == "__main__":
    main()
