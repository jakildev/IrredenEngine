#!/usr/bin/env python3
"""Profile analytic-box extent, coincident and oblique casters in CanvasStress."""

import argparse
from pathlib import Path

from profile_matrix import run_rounds, summarize, verify_artifacts, write_cases
from quiet_guard import add_quiet_guard_argument, quiet_guard_options


def cases(suite="span"):
    if suite == "oblique":
        return {
            f"count{count}-yaw{label}": [
                "--analytic-box-count", str(count), "--analytic-box-yaw", str(yaw),
                "--analytic-box-step", "0.03125", "0", "0",
                "--analytic-box-yaw-step", "0.001",
                "--sun-direction", "0", "0", "-1",
            ]
            for count, label, yaw in ((1, 0, 0), (1, 45, 0.785398163),
                                      (64, 45, 0.785398163), (128, 45, 0.785398163))
        }
    return {
        f"span{span}-count{count}": [
            "--analytic-box-span", str(span), "--analytic-box-count", str(count),
        ]
        for span, count in ((18, 1), (128, 1), (512, 1), (18, 65))
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    add_quiet_guard_argument(parser)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--suite", choices=["span", "oblique"], default="span")
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("rounds must be positive")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    selected = cases(args.suite)
    common = [
        "--only", "shadowbox,floor", "--probe-analytic-box", "--no-spin",
        "--no-auto-rotate", "--pivot-origin", "--zoom", "1", "--subdivisions", "1",
        "--auto-profile", "--auto-screenshot", "30", "--sweep-frames", "2", "120",
    ]
    write_cases(output, args.rounds, common, selected)

    def after_round():
        verify_artifacts(output)
        summarize(output, selected)

    run_rounds(output, selected, common, args.rounds, after_round,
               runner_options=["--target", "IRCanvasStress",
                               *quiet_guard_options(args.quiet_guard)])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
