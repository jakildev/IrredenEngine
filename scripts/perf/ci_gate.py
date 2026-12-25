#!/usr/bin/env python3
"""Run the build and matrix commands shared by the hosted perf gate."""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import subprocess
import tempfile
import time
from collections.abc import Iterable
from pathlib import Path

from slow_block_census import frame_series, lower_quartile

TARGET_BINARIES = {
    "IRPerfGrid": Path("build/creations/demos/perf_grid/IRPerfGrid"),
    "IRLuaPerfGrid": Path("build/creations/demos/lua_perf_grid/IRLuaPerfGrid"),
}
GATE_TARGET_BINARIES = {
    **TARGET_BINARIES,
    "IRLuaPerfGridEval": Path("build/creations/demos/lua_perf_grid/IRLuaPerfGridEval"),
}
BUILD_COMMAND = [
    "cmake", "--build", "build", "--target", *TARGET_BINARIES,
    "ir_ref_bench", "--parallel", "4",
]
GATE_BUILD_COMMAND = [
    "cmake", "--build", "build", "--target", *GATE_TARGET_BINARIES,
    "ir_ref_bench", "--parallel", "4",
]
MATRIX_COMMAND = [
    "ir-perf-grid", "--quick", "--frames", "60", "--timeout", "300",
    "--target", "both",
]
EVAL_MATRIX_COMMAND = [
    "ir-perf-grid", "--eval-comparison", "--frames", "60",
    "--eval-grid-64-frames", "14", "--timeout", "300",
]

# A hosted runner spends up to 23 s of one hardware thread on a freshly linked
# executable, counted from its first launch, so that launch has to outlast it.
SETTLE_SECONDS = 35.0
SETTLE_AIM_SECONDS = 36.0
SETTLE_ATTEMPTS = 3
SETTLE_ARGS = [
    "--zoom", "1", "--subdivision-mode", "full", "--base-subdivisions", "1",
    "--grid-size", "64",
]
# A low estimate of each binary's frame time in the settle scene, relative to
# IRPerfGrid's, over the runner classes in the baseline history. One that is too
# high for a runner costs a short launch and a second one sized from it.
SETTLE_FRAME_COST = {"IRPerfGrid": 1.0, "IRLuaPerfGrid": 0.9, "IRLuaPerfGridEval": 14.0}
# IRPerfGrid's frame time there per ir_ref_bench millisecond. The classes read
# 3.6 to 5; a launch on a cold shader cache is seconds longer than its frame
# count says, which covers the ones under this value.
COLD_FRAME_PER_REF = 4.5


def matrix_commands(label: str, include_eval: bool = True) -> list[list[str]]:
    commands = [[*MATRIX_COMMAND, "--label", label]]
    if include_eval:
        commands.append([*EVAL_MATRIX_COMMAND, "--label", f"{label}-eval"])
    return commands


def merge_eval_run(root: Path, label: str) -> Path:
    def newest_run(run_label: str) -> Path:
        matches = [
            path
            for path in (root / "save_files/perf").glob(f"*-{run_label}")
            if path.is_dir()
        ]
        if not matches:
            raise FileNotFoundError(f"no perf run found for label {run_label}")
        return max(matches, key=lambda path: path.stat().st_mtime_ns)

    primary = newest_run(label)
    supplemental = newest_run(f"{label}-eval")
    primary_manifest = json.loads((primary / "manifest.json").read_text())
    supplemental_manifest = json.loads((supplemental / "manifest.json").read_text())
    existing = {cell["id"] for cell in primary_manifest["cells"]}
    added = supplemental_manifest["cells"]
    duplicates = existing & {cell["id"] for cell in added}
    if duplicates:
        raise ValueError(f"supplemental matrix duplicates cells: {sorted(duplicates)}")
    for cell in added:
        for suffix in (".txt", ".log"):
            source = supplemental / f"{cell['id']}{suffix}"
            if source.exists():
                shutil.copy2(source, primary / source.name)
    primary_manifest["cells"].extend(added)
    primary_manifest["supplemental_frames"] = supplemental_manifest["frames"]
    primary_manifest["finished_at"] = supplemental_manifest["finished_at"]
    primary_manifest["supplemental_matrix"] = "eval_comparison"
    (primary / "manifest.json").write_text(
        json.dumps(primary_manifest, indent=2) + "\n"
    )
    shutil.rmtree(supplemental)
    return primary


def launch_frames(root: Path, target: str, frames: int,
                  environment: dict[str, str]) -> list[float]:
    """Run one binary for `frames` frames and return their times in ms."""
    report = root / GATE_TARGET_BINARIES[target].parent / "save_files/profile_report.txt"
    report.unlink(missing_ok=True)
    command = ["fleet-run", "--timeout", "300", target,
               "--auto-profile", str(frames), *SETTLE_ARGS]
    launch = subprocess.run(command, cwd=root, env={**os.environ, **environment},
                            text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if launch.returncode:
        print(launch.stdout, flush=True)
        launch.check_returncode()
    return frame_series(report.read_text())


def settle_binaries(root: Path, targets: Iterable[str], frame_ms: float,
                    environment: dict[str, str] | None = None) -> None:
    """Give each freshly linked binary an untimed launch of SETTLE_SECONDS or more.

    `frame_ms` estimates IRPerfGrid's frame time in the settle scene. The recorded
    frames alone have to reach the floor, so startup time is margin."""
    for target in targets:
        estimate = frame_ms * SETTLE_FRAME_COST[target]
        for _ in range(SETTLE_ATTEMPTS):
            frames = math.ceil(SETTLE_AIM_SECONDS * 1000 / estimate) + 1
            started = time.monotonic()
            series = launch_frames(root, target, frames, environment or {})
            seconds = sum(series) / 1000
            print(f"perf-gate: settled {target}: {frames} frames in {seconds:.1f} s, "
                  f"{time.monotonic() - started:.1f} s of wall time", flush=True)
            if not series:
                raise ValueError(f"the settle launch of {target} recorded no frames")
            estimate = lower_quartile(series)
            if seconds >= SETTLE_SECONDS:
                break
        else:
            raise ValueError(f"{target} did not reach a {SETTLE_SECONDS:.0f} s settle launch")
        if target == "IRPerfGrid":
            frame_ms = estimate


def settle_first_head(root: Path, targets: Iterable[str]) -> None:
    """Settle on a throwaway shader cache, so the first timed cell still pays the
    cold shader compile that every stored capture holds."""
    reading = subprocess.run(["ir-perf-grid", "ref"], cwd=root, check=True, text=True,
                             stdout=subprocess.PIPE).stdout
    frame_ms = COLD_FRAME_PER_REF * json.loads(reading)["ms"]
    with tempfile.TemporaryDirectory(prefix="settle-shader-cache-") as cache:
        settle_binaries(root, targets, frame_ms, {"MESA_SHADER_CACHE_DIR": cache})


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=("build", "matrix"))
    parser.add_argument("--label", default="ci")
    args = parser.parse_args()
    root = Path.cwd()
    include_eval = not os.environ.get("DIAGNOSTIC_BASE")
    if args.phase == "build":
        command = GATE_BUILD_COMMAND if include_eval else BUILD_COMMAND
        subprocess.run(command, cwd=root, check=True)
    else:
        settle_first_head(root, GATE_TARGET_BINARIES if include_eval else TARGET_BINARIES)
        for command in matrix_commands(args.label, include_eval=include_eval):
            subprocess.run(command, cwd=root, check=True)
        if include_eval:
            merge_eval_run(root, args.label)


if __name__ == "__main__":
    main()
