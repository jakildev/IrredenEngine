#!/usr/bin/env python3
"""Tables for the gpu-spike record; exits 1 when a graded reading fails.

Usage: analyze.py [<raw directory>]

Reads <raw>/<arm>/{run-1.txt,manifest.json} and refuses a run whose binary is
not the one its folder names. An injected frame is one the preset names, and
its reading must show the delay.
"""

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[3] / "scripts/perf"))
from frame_overlap_records import PACED_STARTS, parse_records, steady  # noqa: E402

BINARIES = json.loads((HERE / "binaries.json").read_text())
INJECTED = (100, 180, 260)
WINDOW = 80
STALL_MS = 10.0
BOUND_MS = 0.5
SPIKED = ("control-overlap", "head-overlap-1", "head-overlap-2", "head-overlap-3",
          "control-blocking", "head-blocking")
STEADY = ("head-steady-1", "head-steady-2")


def load(raw: Path, arm: str) -> list[dict]:
    manifest = json.loads((raw / arm / "manifest.json").read_text())
    build = arm.split("-")[0]
    if manifest["binary_sha256"] != BINARIES[build]["binary_sha256"]:
        raise SystemExit(f"{arm}: binary is not the {build} build")
    if manifest["build_type"] != "Release":
        raise SystemExit(f"{arm}: not a Release build")
    return parse_records((raw / arm / "run-1.txt").read_text())


def late_starts(records: list[dict]) -> list[float]:
    return [max(0.0, r["start_after_gpu_end_ms"]) for r in records
            if r["start"] in PACED_STARTS and r["start_after_gpu_end_ms"] is not None]


def spike_row(records: list[dict], injected: int) -> dict:
    """The frames after one injected frame, up to the next injection.

    The frame right after it starts while the long frame still executes and
    joins it, so the estimate's effect begins one frame later.
    """
    if records[injected]["input_to_present_ms"] < 150.0:
        raise SystemExit(f"frame {injected} shows no injected delay")
    late = late_starts(records[injected + 1:injected + WINDOW])
    return {
        "estimate": records[injected + 2]["gpu_est_ms"],
        "worst": max(late, default=None),
        "total": sum(value for value in late if value > 0.1) if late else None,
        "over": sum(value > BOUND_MS for value in late) if late else None,
        "limited": records[injected + 1]["gpu_sample_limited"],
        # The injected frame's own wall time and the join that follows it.
        "spike_frames": records[injected]["frame_ms"] + records[injected + 1]["frame_ms"],
        "next_ten": sum(r["frame_ms"] for r in records[injected + 2:injected + 12]),
    }


def cell(value) -> str:
    if value is None:
        return "-"
    return f"{value:.2f}" if isinstance(value, float) else str(value)


def main() -> int:
    raw = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "raw"
    failures = []
    print("| Arm | Injected frame | Estimate two frames later (ms) | Worst late start (ms) "
          "| Late total over 0.1 ms (ms) | Starts over 0.5 ms late | Sample limited "
          "| Injected frame and its join (ms) | Next ten frames (ms) |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for arm in SPIKED:
        records = load(raw, arm)
        rows = [spike_row(records, injected) for injected in INJECTED]
        for injected, row in zip(INJECTED, rows):
            print(f"| {arm} | {injected} | " + " | ".join(cell(v) for v in row.values()) + " |")
        if arm.endswith("-blocking"):
            continue
        worst = max(row["worst"] for row in rows)
        if arm == "control-overlap":
            if worst <= STALL_MS:
                failures.append(f"{arm}: no start more than {STALL_MS} ms late")
            continue
        if worst > BOUND_MS:
            failures.append(f"{arm}: a start {worst:.2f} ms late, over {BOUND_MS} ms")
        if any(row["limited"] != 1 for row in rows):
            failures.append(f"{arm}: an injected sample was not limited")
    print()
    print("| Arm | Steady frames | Limited samples | Worst late start (ms) |")
    print("|---|---:|---:|---:|")
    for arm in STEADY:
        frames = steady(load(raw, arm))
        limited = sum(r["gpu_sample_limited"] or 0 for r in frames)
        print(f"| {arm} | {len(frames)} | {limited} "
              f"| {cell(max(late_starts(frames), default=None))} |")
        if limited:
            failures.append(f"{arm}: {limited} limited steady samples")
    for failure in failures:
        print(f"FAIL {failure}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
