#!/usr/bin/env python3
"""Profile the million control across build tree, stage profiling, present mode and pose.

Every case runs once per round, forward then reverse, so host drift lands on
every case instead of on the last group. The summary prints each case's
per-round means so the drift stays visible. Each run
goes through repeat_profile.py for freshness, fingerprints and the pose and
overflow-drop checks, which read each report's run witness, so a Release run
vouches for itself. No build is performed: build IRPerfGrid in every tree named
with --tree first.
"""

import argparse
import hashlib
import itertools
import json
import os
import re
import statistics
import sys
from collections.abc import Iterable
from datetime import datetime, timezone
from pathlib import Path
from uuid import uuid4

from compare_perf_runs import parse_report
from profile_matrix import matrix_recipe, run_rounds, write_cases, write_gpu_summary
from quiet_guard import add_quiet_guard_argument, quiet_guard_options
from repeat_profile import (
    cmake_build_type,
    demo_binary,
    overflow_failure,
    percentile,
    pivot_mismatch,
    runtime_identity,
    yaw_pose_mismatch,
)

PRESETS = {
    "on": "configs/perf/million.lua",
    "off": "configs/perf/million-profiling-off.lua",
}
# The stage-profiling-off scene with Metal's blocking present, frozen only. The
# key it sets is read by the Metal device alone, so on another backend the arm
# would repeat "off" under a name that claims a different present mode.
BLOCKING_ARM = "off-blocking"
BLOCKING_PRESET = "configs/perf/million-profiling-off-blocking.lua"
METAL_HOST = sys.platform == "darwin"
# The sweep advances 1.2 degrees a frame from a cardinal, a full turn at the
# default 300 frames, because a real turn crosses the cardinals and the
# crossing frames are its tail (docs/perf/continuous-yaw-sweep.md).
POSES = {
    "0": ["--yaw", "0"],
    "45": ["--yaw", "0.785398163"],
    "sweep": ["--yaw", "0", "--yaw-step", "0.020943951"],
}
# --pivot-origin makes the view a function of the yaw alone. With the default
# pivot the part of the world a yaw shows depends on how the run began, so a
# static arm and a swept arm would not frame the same scene.
COMMON = ["--no-overlay", "--pivot-origin"]
ROUND_RE = re.compile(r"round-(\d+)")
MILLION_ENTITIES = 1_000_000
MILLION_ZOOM = 4.0


def cases(builds: list[str], motion: str = "frozen") -> dict[str, list[str]]:
    """Case name -> demo arguments, named <build>-profiling-<arm>-yaw<pose>[-moving]."""
    motions = ("frozen", "moving") if motion == "all" else (motion,)
    arms = [(arm, preset, motions) for arm, preset in PRESETS.items()]
    if METAL_HOST and "frozen" in motions:
        arms.append((BLOCKING_ARM, BLOCKING_PRESET, ("frozen",)))
    return {
        f"{build}-profiling-{arm}-yaw{pose}"
        f"{'-moving' if current_motion == 'moving' else ''}": [
            "--config-preset", preset,
            *pose_args,
        ]
        for build in builds
        for arm, preset, arm_motions in arms
        for pose, pose_args in POSES.items()
        for current_motion in arm_motions
    }


def moving_case(name: str) -> bool:
    return name.endswith("-moving")


def blocking_case(name: str) -> bool:
    return f"-profiling-{BLOCKING_ARM}-" in name


def frames_in_flight(report) -> int | None:
    """Most submitted frames unfinished at a frame's start; None when not measured."""
    return None if report.input_latency is None else report.input_latency.max_frames_in_flight


def pose_for(name: str) -> str:
    return name.removesuffix("-moving").rsplit("-yaw", 1)[1]


def common_for(name: str, frames: int) -> list[str]:
    return [
        *([] if moving_case(name) else ["--wave-freeze"]),
        *COMMON,
        "--auto-profile",
        str(frames),
    ]


def span(values: list[float], digits: int = 2) -> str:
    return (
        f"{statistics.mean(values):.{digits}f} "
        f"({min(values):.{digits}f}–{max(values):.{digits}f})"
    )


def load(output: Path, name: str):
    """(manifest, report) per completed round of one case, in round order."""
    rounds = []
    found = [(ROUND_RE.fullmatch(d.name), d) for d in (output / name).glob("round-*")]
    for _, directory in sorted((int(m.group(1)), d) for m, d in found if m):
        report = directory / "run-1.txt"
        if report.exists():
            manifest = json.loads((directory / "manifest.json").read_text())
            rounds.append((manifest, parse_report(report, name)))
    return rounds


def conditions(output: Path, selected: dict[str, list[str]]) -> list[str]:
    """What the table was taken under: power source, head and one binary per build."""
    manifests = [manifest for name in selected for manifest, _ in load(output, name)]
    if not manifests:
        return []
    power = sorted({manifest["host_power"] or "unknown" for manifest in manifests})
    charge = [
        run["host_battery_percent"]
        for manifest in manifests
        for run in manifest["runs"]
        if run.get("host_battery_percent") is not None
    ]
    battery = f" (battery {max(charge)}% to {min(charge)}%)" if charge else ""
    loads = [
        run["host_load_1m"]
        for manifest in manifests
        for run in manifest["runs"]
        if run.get("host_load_1m") is not None
    ]
    load_text = (
        f" Host load as each run ended {min(loads):.1f} to {max(loads):.1f} "
        f"on {manifests[0].get('host_cpus')} CPUs."
        if loads
        else ""
    )
    quiet = [
        run.get("quiet", "unknown")
        for manifest in manifests
        for run in manifest["runs"]
    ]
    quiet_counts = ", ".join(
        f"{state} {quiet.count(state)}/{len(quiet)}" for state in sorted(set(quiet))
    )
    heads = sorted({manifest["head"][:9] for manifest in manifests})
    binaries = sorted(
        {(manifest["build_type"], manifest["binary_sha256"][:16]) for manifest in manifests}
    )
    return [
        f"Power source: {', '.join(power)}{battery}.{load_text} Quiet: {quiet_counts}. "
        f"Head: {', '.join(heads)}. "
        f"Shaders `{manifests[0]['shader_sha256'][:16]}`, "
        f"runtime scripts `{manifests[0]['runtime_scripts_sha256'][:16]}`. "
        + " ".join(f"{build} binary `{digest}`." for build, digest in binaries),
        "",
    ]


def pooled_steady(reports) -> list[float]:
    """Every report's steady frames; empty unless each report states its warm-up."""
    series = [report.steady_frame_times_ms() for report in reports]
    return [ms for frames in series for ms in frames] if all(series) else []


def case_row(name: str, reports) -> str:
    frames = [report.frame.avg for report in reports]
    envelopes = [
        metric.avg_ms
        for report in reports
        for metric in report.gpu_frame.metrics
        if metric.name == "envelope"
    ]
    ticks = [report.update_ticks_avg for report in reports]
    steady = pooled_steady(reports)
    steady_text = (
        f"{statistics.mean(steady):.2f} / {percentile(steady, 95):.2f} / "
        f"{percentile(steady, 99):.2f} ({len(steady)})"
        if steady
        else "—"
    )
    witnesses = [report.witness for report in reports]
    if any(w.yaw_first_deg is None or w.overflow_max_dropped is None for w in witnesses):
        yaw_text = overflow_text = "unwitnessed"
    else:
        yaw_text = "/".join(
            sorted(
                {
                    f"{w.yaw_first_deg:.3f}"
                    + (f" +{w.yaw_travel_deg:.1f}" if w.yaw_travel_deg else "")
                    for w in witnesses
                }
            )
        )
        overflow_text = (
            f"{max(w.overflow_max_entries for w in witnesses)} / "
            f"{max(w.overflow_max_dropped for w in witnesses)}"
        )
    in_flight = [frames_in_flight(report) for report in reports]
    in_flight_text = "not measured" if None in in_flight else str(max(in_flight))
    return (
        f"| {name} | {span(frames)} | {' / '.join(f'{value:.2f}' for value in frames)} "
        f"| {steady_text} "
        f"| {min(r.frame.p99 for r in reports):.2f}–{max(r.frame.p99 for r in reports):.2f} "
        f"| {span(envelopes) if len(envelopes) == len(reports) else '—'} "
        f"| {span(ticks, 1) if all(t is not None for t in ticks) else '—'} "
        f"| {yaw_text} | {overflow_text} | {in_flight_text} |"
    )


def case_table(output: Path, names: list[str]) -> list[str]:
    """One row per case that completed a round, under the shared header."""
    lines = [
        "| Case | Frame mean ms (round range) | Per-round means ms "
        "| Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms "
        "| GPU frame envelope ms | Updates / frame | Yaw deg "
        "| Overflow max entries / dropped | Max frames in flight |",
        "|---|---:|---|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for name in names:
        reports = [report for _, report in load(output, name)]
        if reports:
            lines.append(case_row(name, reports))
    return lines


def moving_delta_rows(output: Path, moving: list[str]) -> list[str]:
    """Steady-frame cost of motion for each moving case whose frozen twin also ran."""
    rows = []
    for name in moving:
        arms = [
            [report for _, report in load(output, arm)]
            for arm in (name, name.removesuffix("-moving"))
        ]
        if not all(arms):
            continue
        moving_steady, frozen_steady = map(pooled_steady, arms)
        delta = (
            f"{statistics.mean(moving_steady) - statistics.mean(frozen_steady):+.2f}"
            if moving_steady and frozen_steady
            else "—"
        )
        rows.append(f"| {name} | {delta} |")
    return rows


def summarize(output: Path, selected: dict[str, list[str]]) -> None:
    frozen = [name for name in selected if not moving_case(name)]
    moving = [name for name in selected if moving_case(name)]
    lines = conditions(output, selected) + case_table(output, frozen)
    if moving:
        lines += ["", "## Moving population", "", *case_table(output, moving)]
        deltas = moving_delta_rows(output, moving)
        if deltas:
            lines += [
                "",
                "### Moving minus frozen",
                "",
                "| Case | Steady mean delta ms |",
                "|---|---:|",
                *deltas,
            ]

    history = output / "resumes.txt"
    if history.exists():
        lines = ["Resumed at " + ", ".join(history.read_text().splitlines())
                 + ". Drift across the break may affect cases unequally.", "", *lines]
    (output / "summary.md").write_text("\n".join(lines) + "\n")

    write_gpu_summary(
        output / "gpu-summary.md",
        {name: [report for _, report in load(output, name)] for name in selected},
        "Sampled GPU invocation means from the stage-profiling-on cases; "
        "rows are not full-frame totals.",
    )


def verify_artifacts(output: Path, builds: list[str]) -> None:
    """One binary per build tree; one shader set, script set and power source overall."""
    binaries: dict[str, set[str]] = {build: set() for build in builds}
    shared = set()
    for path in output.glob("*/round-*/manifest.json"):
        manifest = json.loads(path.read_text())
        build = path.parts[-3].split("-profiling-")[0]
        binaries[build].add(manifest["binary_sha256"])
        shared.add(
            (
                manifest["shader_sha256"],
                manifest["runtime_scripts_sha256"],
                manifest["host_power"],
            )
        )
    if any(len(found) > 1 for found in binaries.values()):
        raise ValueError("A build tree's binary changed during the matrix")
    if len(shared) > 1:
        raise ValueError("Shaders, runtime scripts or the power source changed during the matrix")
    verify_cases(output.glob("*/round-*/manifest.json"))
    verify_poses(output)


def verify_cases(manifests: Iterable[Path]) -> None:
    """Each run is the million scene, on the arm its name says, from the build it says.

    A preset that failed to load is non-fatal and leaves the default 64³ scene
    with profiling on, and a Release build would not log it. The pose and the
    overflow loss come from the report's run witness, whatever the build logs.
    """
    for path in manifests:
        name = path.parts[-3]
        manifest = json.loads(path.read_text())
        report = parse_report(path.with_name("run-1.txt"), name)
        if report.entity_count < MILLION_ENTITIES:
            raise ValueError(f"{name}: {report.entity_count} entities; the preset did not load")
        profiled = "-profiling-on-" in name
        if bool(report.gpu_stages) != profiled:
            raise ValueError(f"{name}: GPU stage rows {'missing' if profiled else 'present'}")
        in_flight = frames_in_flight(report)
        if blocking_case(name) and in_flight != 0:
            raise ValueError(
                f"{name}: max frames in flight "
                f"{'not measured' if in_flight is None else in_flight}, "
                "not the blocking present's 0"
            )
        logged = manifest["runs"][0]["engine_logged"]
        if logged == (manifest["build_type"] == "Release"):
            raise ValueError(f"{name}: a {manifest['build_type']} build logged={logged}")
        pose = POSES[pose_for(name)]
        for fault in (
            yaw_pose_mismatch("IRPerfGrid", pose, report.witness),
            pivot_mismatch("IRPerfGrid", [*COMMON, *pose], report.witness),
            overflow_failure("IRPerfGrid", pose, report.witness),
        ):
            if fault is not None:
                raise ValueError(f"{name}: {fault}")
        if report.witness.zoom_first != MILLION_ZOOM:
            raise ValueError(f"{name}: zoom {report.witness.zoom_first}, not {MILLION_ZOOM}")
        residents = report.static_residents
        if moving_case(name):
            if residents.static != 0:
                raise ValueError(f"{name}: static population {residents.static}, not 0")
            if (
                residents.position_upload_frames != residents.pool_frames
                or not residents.pool_frames
            ):
                raise ValueError(f"{name}: position uploads did not cover every pool frame")
        elif residents.static is None or residents.static < MILLION_ENTITIES:
            raise ValueError(
                f"{name}: static population {residents.static}, not {MILLION_ENTITIES}"
            )


def same_culled_counts(pose: str, first, second) -> bool:
    """Whether two reports' mean culled counts can come from one scene.

    A fixed pose repeats one count, so the means must be equal. A sweep culls a
    different count each frame, so each sample the shorter report lacks can move
    its mean by at most the fuller report's peak over the fuller sample count.
    The shorter report's own peak is no bound: a subset cannot peak higher.
    """
    short, full = sorted((first, second), key=lambda cull: cull.samples)
    lacking = full.samples - short.samples if pose == "sweep" else 0
    return all(
        abs(mean - other) <= lacking * peak / full.samples
        for mean, other, peak in (
            (full.avg_visible, short.avg_visible, full.max_visible),
            (full.avg_axis_entries, short.avg_axis_entries, full.max_axis_entries),
        )
    )


def verify_poses(output: Path) -> None:
    """Every build's stage-profiling-on case at one pose must cull to the same counts.

    With the wave frozen the visible and per-axis counts are a fingerprint of the
    scene at a pose, so two trees that disagree were not built from one source.
    """
    fingerprints: dict[str, list] = {}
    for report_path in output.glob("*-profiling-on-yaw*/round-*/run-1.txt"):
        name = report_path.parts[-3]
        if moving_case(name):
            continue
        pose = pose_for(name)
        cull = parse_report(report_path, pose).cull
        if cull.samples:
            fingerprints.setdefault(pose, []).append(cull)
    for pose, found in fingerprints.items():
        pairs = itertools.combinations(found, 2)
        if not all(same_culled_counts(pose, first, second) for first, second in pairs):
            counts = sorted({(cull.avg_visible, cull.avg_axis_entries) for cull in found})
            raise ValueError(f"yaw{pose}: builds disagree on the culled counts {counts}")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    destination = parser.add_mutually_exclusive_group(required=True)
    destination.add_argument("--output", type=Path)
    destination.add_argument("--resume", type=Path, help="finish a matrix with the same arguments")
    add_quiet_guard_argument(parser)
    parser.add_argument(
        "--tree",
        action="append",
        type=Path,
        required=True,
        help="configured build tree, repeatable; named by its CMAKE_BUILD_TYPE",
    )
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--frames", type=int, default=300)
    parser.add_argument("--motion", choices=("frozen", "moving", "all"), default="frozen")
    parser.add_argument(
        "--timeout",
        type=int,
        default=900,
        help="seconds per run, counted from the benchmark lock's acquisition",
    )
    parser.add_argument("--dry-run", action="store_true")
    return parser


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """The arguments alone: the capture lane calls this before the trees they name exist."""
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.rounds < 1 or args.frames < 1 or args.timeout < 1:
        parser.error("rounds, frames and timeout must be positive")
    return args


def configured_trees(paths: list[Path]) -> dict[str, Path]:
    """Lowercase build type -> resolved tree."""
    trees = {}
    for tree in paths:
        build_type = cmake_build_type(tree.resolve())
        if build_type is None:
            raise ValueError(f"{tree} is not a configured tree with a CMAKE_BUILD_TYPE")
        if build_type.lower() in trees:
            raise ValueError(f"two trees are both {build_type}")
        trees[build_type.lower()] = tree.resolve()
    return trees


def accepted_manifest(directory: Path) -> dict | None:
    """The manifest of a run the runner accepted, whatever became of its report."""
    try:
        manifest = json.loads((directory / "manifest.json").read_text())
        run, = manifest["runs"]
        return manifest if run["clean"] is True and run["accepted"] is True else None
    except (FileNotFoundError, KeyError, TypeError, ValueError):
        return None


def verify_saved_run(directory: Path, manifest: dict) -> None:
    """The report is the one the runner accepted, and the scene and arm its case names."""
    report = directory / "run-1.txt"
    digest = hashlib.sha256(report.read_bytes()).hexdigest() if report.exists() else None
    if digest is None or digest != manifest["runs"][0].get("report_sha256"):
        raise ValueError(f"{directory.parent.name}: the accepted report is missing or changed")
    verify_cases([directory / "manifest.json"])


def prepare_resume(output: Path, trees: dict[str, Path], recipe: dict) -> set[Path]:
    recorded = json.loads((output / "cases.json").read_text())
    if recorded != recipe or list(recorded["cases"]) != list(recipe["cases"]):
        raise ValueError("Resume arguments or case order differ from cases.json")
    current = {build: runtime_identity(demo_binary(tree, "IRPerfGrid"))
               for build, tree in trees.items()}
    for key in ("shader_sha256", "runtime_scripts_sha256", "host_power"):
        if len({identity[key] for identity in current.values()}) != 1:
            raise ValueError(f"Build trees disagree on {key} before resume")
    # Every accepted run witnesses what the matrix measured, even one that is run
    # again or was set aside by an earlier resume. Judge no run before this check.
    accepted = {}
    for directory in output.glob("*/*round-*"):
        manifest = accepted_manifest(directory)
        if manifest is None:
            continue
        build = directory.parent.name.split("-profiling-")[0]
        for key, value in current[build].items():
            if key not in manifest or manifest[key] != value:
                raise ValueError(f"{directory}: {key} changed before resume")
        accepted[directory] = manifest

    completed = set()
    partial = []
    for directory in output.glob("*/round-*"):
        try:
            if directory not in accepted:
                raise ValueError(f"{directory.parent.name}: no accepted run")
            verify_saved_run(directory, accepted[directory])
        except ValueError as error:
            print(f"running {directory.name} again: {error}", file=sys.stderr)
            partial.append(directory)
        else:
            completed.add(directory)

    # Even a partial in the last round would be read by the first round's
    # verifier. Move all of them only after the entire preflight succeeds.
    for directory in partial:
        directory.rename(directory.with_name(f"partial-{directory.name}-{uuid4().hex}"))
    verify_artifacts(output, list(trees))
    with (output / "resumes.txt").open("a") as history:
        print(datetime.now(timezone.utc).isoformat(timespec="seconds"), file=history)
    return completed


def main() -> int:
    args = parse_args()
    root = Path(__file__).resolve().parents[2]
    try:
        trees = configured_trees(args.tree)
    except ValueError as error:
        build_parser().error(str(error))
    if not METAL_HOST and args.motion != "moving":
        print(
            f"leaving out the {BLOCKING_ARM} cases: only the Metal device has a blocking present",
            file=sys.stderr,
        )
    selected = cases(list(trees), args.motion)
    common = {name: common_for(name, args.frames) for name in selected}
    if args.dry_run:
        print(
            json.dumps({name: common[name] + extra for name, extra in selected.items()}, indent=2)
        )
        return 0
    if args.motion == "frozen":
        common = common_for(next(iter(selected)), args.frames)
    output = (args.resume or args.output).resolve()
    options = dict(
        trees={build: os.path.relpath(tree, root) for build, tree in trees.items()},
        timeout=args.timeout,
        quiet_guard=args.quiet_guard,
        motion=args.motion,
    )
    completed = set()
    if args.resume:
        recipe = matrix_recipe(args.rounds, common, selected, **options)
        completed = prepare_resume(output, trees, recipe)
    else:
        output.mkdir(parents=True, exist_ok=False)
        write_cases(output, args.rounds, common, selected, **options)
    environment = os.environ.copy()
    if not args.quiet_guard and environment.get("IR_QUIET_GUARD") != "on":
        environment.setdefault("IR_QUEUE_TIMEOUT", "3600")
    environments = {
        name: {**environment, "IRREDEN_BUILD_DIR": str(trees[name.split("-profiling-")[0]])}
        for name in selected
    }

    def after_round():
        # Verify first: a summary of a contaminated round must say so.
        try:
            verify_artifacts(output, list(trees))
        except ValueError as error:
            summarize(output, selected)
            summary = output / "summary.md"
            summary.write_text(f"**ABORTED: {error}**\n\n" + summary.read_text())
            raise
        summarize(output, selected)

    run_rounds(
        output,
        selected,
        common,
        args.rounds,
        after_round,
        environments,
        ["--timeout", str(args.timeout), *quiet_guard_options(args.quiet_guard)],
        completed=completed,
    )
    print(output / "summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
