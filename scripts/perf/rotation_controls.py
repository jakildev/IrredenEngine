#!/usr/bin/env python3
"""Profile fixed and moving yaw, density, projected extent and culling controls.

Runs alternate forward/reverse case order to reduce ordering bias. Each run
uses repeat_profile.py for native execution, freshness checks and provenance.
No build or renderer configuration mutation is performed.
"""

import argparse
import json
import math
import statistics
from pathlib import Path

from compare_perf_runs import parse_report
from profile_matrix import run_rounds, summarize, verify_artifacts, write_cases
from quiet_guard import add_quiet_guard_argument, quiet_guard_options


def projected_lattice_area(edge: int, yaw: float) -> float:
    """Return the isometric area of the cube enclosing an undisplaced lattice."""
    points = []
    cosine, sine = math.cos(yaw), math.sin(yaw)
    for x in (0, edge):
        for y in (0, edge):
            for z in (0, edge):
                view_x = cosine * x + sine * y
                view_y = -sine * x + cosine * y
                points.append((-view_x + view_y, -view_x - view_y + 2 * z))
    ordered = sorted(set(points))

    def cross(origin, first, second):
        return ((first[0] - origin[0]) * (second[1] - origin[1])
                - (first[1] - origin[1]) * (second[0] - origin[0]))

    def half(sequence):
        hull = []
        for point in sequence:
            while len(hull) >= 2 and cross(hull[-2], hull[-1], point) <= 0:
                hull.pop()
            hull.append(point)
        return hull[:-1]

    hull = half(ordered) + half(reversed(ordered))
    return abs(sum(x * next_y - y * next_x
                   for (x, y), (next_x, next_y) in zip(hull, hull[1:] + hull[:1]))) / 2


def parity_areas(selected: dict[str, list[str]]) -> dict[str, float]:
    """Calculate the projected area for every arm in the parity suite."""
    areas = {}
    for name, arguments in selected.items():
        if not name.startswith("parity-"):
            continue
        edge = int(arguments[arguments.index("--grid-size") + 1])
        yaw = float(arguments[arguments.index("--yaw") + 1])
        areas[name] = projected_lattice_area(edge, yaw)
    return areas


def summarize_parity(output: Path, projected_areas: dict[str, float]) -> None:
    """Append area-aware 45-degree frame-time and GPU ratios to the matrix summary."""
    lines = [
        "", "## Projected-area parity", "",
        "| Wave | Arm | Projected area | Frame mean ms | Raw 45°/0° | "
        "Area-normalised 45°/0° | GPU envelope mean ms | GPU raw 45°/0° | "
        "GPU area-normalised 45°/0° | Drawable wait mean ms |",
        "|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for wave in (0, 5):
        names = {
            "cardinal-grid64": f"parity-wave{wave}-cardinal-grid64",
            "diagonal-grid64": f"parity-wave{wave}-diagonal-grid64",
            "diagonal-grid71": f"parity-wave{wave}-diagonal-grid71",
        }
        reports = {
            arm: [
                parse_report(path, name)
                for path in sorted((output / name).glob("round-*/run-1.txt"))
            ]
            for arm, name in names.items()
        }
        means = {
            arm: statistics.mean(report.frame.avg for report in arm_reports)
            for arm, arm_reports in reports.items()
        }
        gpu_means = {
            arm: optional_metric_mean(
                arm_reports,
                lambda report: next(
                    (metric.avg_ms for metric in report.gpu_frame.metrics
                     if metric.name == "envelope"),
                    None,
                ),
            )
            for arm, arm_reports in reports.items()
        }
        drawable_wait_means = {
            arm: optional_metric_mean(
                arm_reports,
                lambda report: (
                    None if report.input_latency is None
                    else getattr(
                        report.input_latency.metrics.get("presented_drawable_wait"),
                        "mean",
                        None,
                    )
                ),
            )
            for arm, arm_reports in reports.items()
        }
        cardinal_area = projected_areas[names["cardinal-grid64"]]
        cardinal_mean = means["cardinal-grid64"]
        for arm, name in names.items():
            if arm == "cardinal-grid64":
                raw_ratio = normalised_ratio = "—"
                gpu_raw_ratio = gpu_normalised_ratio = "—"
            else:
                raw = means[arm] / cardinal_mean
                normalised = raw * cardinal_area / projected_areas[name]
                raw_ratio = f"{raw:.3f}x"
                normalised_ratio = f"{normalised:.3f}x"
                cardinal_gpu_mean = gpu_means["cardinal-grid64"]
                if cardinal_gpu_mean is None or gpu_means[arm] is None:
                    gpu_raw_ratio = gpu_normalised_ratio = "—"
                else:
                    gpu_raw = gpu_means[arm] / cardinal_gpu_mean
                    gpu_normalised = gpu_raw * cardinal_area / projected_areas[name]
                    gpu_raw_ratio = f"{gpu_raw:.3f}x"
                    gpu_normalised_ratio = f"{gpu_normalised:.3f}x"
            gpu_mean = "—" if gpu_means[arm] is None else f"{gpu_means[arm]:.3f}"
            drawable_wait_mean = (
                "—" if drawable_wait_means[arm] is None
                else f"{drawable_wait_means[arm]:.3f}"
            )
            lines.append(
                f"| {wave} | {arm} | {projected_areas[name]:.3f} | {means[arm]:.3f} | "
                f"{raw_ratio} | {normalised_ratio} | {gpu_mean} | {gpu_raw_ratio} | "
                f"{gpu_normalised_ratio} | {drawable_wait_mean} |"
            )
    summary = output / "summary.md"
    summary.write_text(summary.read_text() + "\n".join(lines) + "\n")


def optional_metric_mean(reports, metric):
    """Return a metric mean only when every report provides that metric."""
    values = [metric(report) for report in reports]
    return (
        statistics.mean(values)
        if values and all(value is not None for value in values)
        else None
    )


def cases(suite: str, frames: int = 300) -> dict[str, list[str]]:
    result = {}
    if suite in ("all", "motion"):
        for wave in (0, 5):
            for zoom, base in ((1, 1), (1, 4), (4, 4)):
                for pose in ("cardinal", "diagonal", "sweep"):
                    result[f"motion-wave{wave}-zoom{zoom}-base{base}-{pose}"] = [
                        "--grid-size", "64", "--zoom", str(zoom),
                        "--subdivision-mode", "full", "--base-subdivisions", str(base),
                        "--wave-amplitude", str(wave), "--pivot-origin", "--no-overlay",
                        "--yaw", "0.785398163" if pose == "diagonal" else "0",
                        *(["--yaw-step", str(math.tau / frames)] if pose == "sweep" else []),
                    ]
    if suite in ("all", "parity"):
        for wave in (0, 5):
            for pose, edge, yaw in (("cardinal", 64, "0"),
                                    ("diagonal", 64, "0.785398163"),
                                    ("diagonal", 71, "0.785398163")):
                result[f"parity-wave{wave}-{pose}-grid{edge}"] = [
                    "--config-preset", "configs/perf/million.lua",
                    "--grid-size", str(edge), "--zoom", "1",
                    "--subdivision-mode", "full", "--base-subdivisions", "4",
                    "--wave-amplitude", str(wave), "--pivot-origin", "--no-overlay",
                    "--yaw", yaw,
                ]
    if suite in ("all", "density"):
        for yaw, angle in (("cardinal", "0"), ("near", "0.017453293"), ("rotated", "0.785398163")):
            for base in (1, 4):
                result[f"density-{yaw}-base{base}"] = [
                    "--grid-size",
                    "32",
                    "--zoom",
                    "1",
                    "--yaw",
                    angle,
                    "--subdivision-mode",
                    "full",
                    "--base-subdivisions",
                    str(base),
                ]
    if suite in ("all", "zoom"):
        for yaw, angle in (("cardinal", "0"), ("rotated", "0.785398163")):
            for zoom in (1, 4):
                for mode in ("none", "full"):
                    result[f"zoom-{yaw}-zoom{zoom}-{mode}"] = [
                        "--grid-size", "32", "--zoom", str(zoom), "--yaw", angle,
                        "--subdivision-mode", mode, "--base-subdivisions", "1",
                        "--pivot-origin", "--wave-amplitude", "0", "--no-overlay",
                    ]
    if suite in ("all", "extent"):
        for yaw, angle in (("cardinal", "0"), ("rotated", "0.785398163")):
            for edge, zoom in ((16, 4), (32, 2), (64, 1)):
                result[f"extent-{yaw}-grid{edge}"] = [
                    "--grid-size",
                    str(edge),
                    "--zoom",
                    str(zoom),
                    "--yaw",
                    angle,
                    "--subdivision-mode",
                    "none",
                    "--base-subdivisions",
                    "1",
                    "--wave-amplitude",
                    "0",
                ]
    if suite in ("all", "culling"):
        for yaw, angle in (("cardinal", "0"), ("rotated", "0.785398163")):
            for cull in (False, True):
                result[f"culling-{yaw}-{'on' if cull else 'off'}"] = [
                    "--grid-size",
                    "64",
                    "--zoom",
                    "2",
                    "--yaw",
                    angle,
                    "--subdivision-mode",
                    "none",
                    "--base-subdivisions",
                    "1",
                    "--no-sun-shadows",
                    *(["--occlusion-cull"] if cull else []),
                ]
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    add_quiet_guard_argument(parser)
    parser.add_argument(
        "--suite",
        choices=("all", "motion", "parity", "density", "zoom", "extent", "culling"),
        default="all",
    )
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--frames", type=int, default=300)
    parser.add_argument("--release", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if args.rounds < 1 or args.frames < 1:
        parser.error("rounds and frames must be positive")
    if args.suite in ("all", "motion") and args.frames < 2:
        parser.error("moving-camera controls need at least two frames")
    selected = cases(args.suite, args.frames)
    common = ["--mode", "voxel_set", "--wave-freeze", "--auto-profile", str(args.frames)]
    if args.dry_run:
        print(json.dumps({name: common + extra for name, extra in selected.items()}, indent=2))
        return 0
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    projected_areas = parity_areas(selected) if args.suite in ("all", "parity") else None
    write_cases(
        output,
        args.rounds,
        common,
        selected,
        **({"projected_areas": projected_areas} if projected_areas is not None else {}),
    )
    def after_round():
        verify_artifacts(output)
        summarize(output, selected)
        if projected_areas is not None:
            summarize_parity(output, projected_areas)

    run_rounds(
        output,
        selected,
        common,
        args.rounds,
        after_round,
        runner_options=[
            *(["--release"] if args.release else []),
            *quiet_guard_options(args.quiet_guard),
        ],
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
