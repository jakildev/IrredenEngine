#!/usr/bin/env python3
"""Tables for the shared-policy record, read with ../presented-correction/analyze.py.

Usage: analyze.py [--details]

Exits 1 when a graded row is over its rule, and refuses a run that is not
the binary, scene and command its folder names.
"""

import argparse
import importlib.util
import statistics as st
from itertools import combinations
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
        grade = ("over" if failed else "met") if graded else "context"
        print(f"| {label} | {bound:.3f} | {delta['mean']:+.3f} ± {delta['se']:.3f} | {grade} |")
    return over if graded else 0


def mean_over_top(head, parent):
    """The rule: the head's reading is the mean of its runs, against the parent's highest run."""
    return st.fmean(head) > max(parent)


def runs_above_top(head, parent):
    return sum(value > max(parent) for value in head)


def spread_rows(runs):
    """The head's mean against the top of the parent's runs; the number over."""
    print("\n| Reading | Parent runs | Parent top | Head runs | Head mean | Grade | "
          "Head runs above (context) |")
    print("|---|---|---:|---|---:|---|---:|")
    over = 0
    for label, _, read in READINGS:
        parent, head = values(runs, PARENT, read), values(runs, HEAD, read)
        failed = mean_over_top(head, parent)
        over += failed
        print(
            f"| {label} | {', '.join(f'{v:.3f}' for v in parent)} | {max(parent):.3f} | "
            f"{', '.join(f'{v:.3f}' for v in head)} | {st.fmean(head):.3f} | "
            f"{'over' if failed else 'met'} | {runs_above_top(head, parent)} |"
        )
    return over


def relabelled(runs):
    """How often each test finds a reading over when the arm labels carry nothing."""
    pool = list(runs.values())
    splits = [
        ([pool[i] for i in chosen], [run for i, run in enumerate(pool) if i not in chosen])
        for chosen in combinations(range(len(pool)), len(pool) // 2)
    ]
    print("\nEvery way to relabel these runs, share with any reading over:")
    for label, test in (("the rule, head mean", mean_over_top),
                        ("the count, any single head run", runs_above_top)):
        failed = sum(
            any(test([read(r) for r in head], [read(r) for r in parent])
                for _, _, read in READINGS)
            for head, parent in splits
        )
        print(f"- {label}: {failed} of {len(splits)} ({failed / len(splits):.1%})")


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
