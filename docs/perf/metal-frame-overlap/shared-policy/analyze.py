#!/usr/bin/env python3
"""Tables for the shared-policy record, read with ../presented-correction/analyze.py.

Usage: analyze.py [--details]

Exits 1 when a graded row is over its rule, and refuses a run that is not
the binary, scene and command its folder names.
"""

import argparse
import importlib.util
import random
import statistics as st
from pathlib import Path

HERE = Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location(
    "overlap_analyze", HERE.parent / "presented-correction/analyze.py"
)
base = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(base)

BINARIES = {
    "parent": ("b8614d919", "286ceeadc4a0"),
    "head": ("830997163", "f2dfd41fe515"),
}
PARENT, HEAD = "parent-overlap", "head-overlap"
READINGS = (
    ("steady frame mean", "frame", lambda r: r["steady_frame_mean"]),
    ("latency mean", "mean", lambda r: r["latency"]["all"]["mean"]),
    ("latency p99", "p99", lambda r: r["latency"]["all"]["p99"]),
)
TRIALS = 20000


def values(runs, arm, read):
    return [read(r) for r in base.arm_runs(runs, arm).values()]


def paired_rows(runs, scene, graded):
    """Head minus parent against the committed bounds; the number over."""
    print("\n| Reading | Bound | Head minus parent | Grade |\n|---|---:|---:|---|")
    over = 0
    for label, key, read in READINGS:
        delta, bound = base.paired(runs, HEAD, PARENT, read), base.BOUNDS[scene][key]
        failed = delta["mean"] > bound
        over += failed
        grade = ("over" if failed else "met") if graded else "not the rule"
        print(f"| {label} | {bound:.3f} | {delta['mean']:+.3f} ± {delta['se']:.3f} | {grade} |")
    return over if graded else 0


def above_top(head, parent):
    return sum(value > max(parent) for value in head)


def spread_rows(runs):
    """Every head run against the top of the parent's runs; the number over."""
    print("\n| Reading | Parent runs | Parent top | Head runs | Head runs above | Grade |")
    print("|---|---|---:|---|---:|---|")
    over = 0
    for label, _, read in READINGS:
        parent, head = values(runs, PARENT, read), values(runs, HEAD, read)
        count = above_top(head, parent)
        over += count > 0
        print(
            f"| {label} | {', '.join(f'{v:.3f}' for v in parent)} | {max(parent):.3f} | "
            f"{', '.join(f'{v:.3f}' for v in head)} | {count} | {'over' if count else 'met'} |"
        )
    return over


def relabelled(runs):
    """How often the spread rule fails when the arm labels carry nothing."""
    shuffle = random.Random(0).shuffle
    pool, rows, anywhere = list(runs.values()), [0] * len(READINGS), 0
    half = len(pool) // 2
    for _ in range(TRIALS):
        shuffle(pool)
        failed = [
            above_top([read(r) for r in pool[:half]], [read(r) for r in pool[half:]]) > 0
            for _, _, read in READINGS
        ]
        rows = [total + one for total, one in zip(rows, failed)]
        anywhere += any(failed)
    shares = ", ".join(f"{label} {n / TRIALS:.1%}" for (label, _, _), n in zip(READINGS, rows))
    print(f"\nSpread rule with the arm labels shuffled, share of trials over: {shares}, "
          f"any row {anywhere / TRIALS:.1%}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--details", action="store_true", help="print one row per run")
    args = parser.parse_args()

    base.HERE, base.BINARIES = HERE, BINARIES
    over = 0
    for batch in ("offscreen-0", "offscreen-45", "offscreen-cpu"):
        runs = base.load(batch)
        verdict = (HERE / "raw" / batch / "quiet.report").read_text().split("\n", 1)[0]
        print(f"\n## {batch}: {len(runs)} runs, hold {verdict}\n")
        base.arm_table(runs, (PARENT, HEAD))
        if batch == "offscreen-cpu":
            over += spread_rows(runs)
            relabelled(runs)
            paired_rows(runs, "cpu", graded=False)
        else:
            over += paired_rows(runs, "million", graded=True)
        print("\n| Arm | Latency mean: mean | median | minimum | maximum | "
              "Lowest GPU-work start share |")
        print("|---|---:|---:|---:|---:|---:|")
        for arm in (PARENT, HEAD):
            means = values(runs, arm, READINGS[1][2])
            starts = values(runs, arm, lambda r: r["gpu_work_in_flight_starts"])
            share = min(a / b for a, b in starts)
            print(f"| {arm} | {st.fmean(means):.3f} | {st.median(means):.3f} | {min(means):.3f} | "
                  f"{max(means):.3f} | {share:.2%} |")
        if args.details:
            print()
            base.details_table(runs)
    return 1 if over else 0


if __name__ == "__main__":
    raise SystemExit(main())
