"""Exercise grid and scattered chunk allocation without collecting timing claims."""

import argparse
import json
import os
import re
from pathlib import Path

from compare_perf_runs import parse_report
from profile_matrix import run_rounds, write_cases
from quiet_guard import add_quiet_guard_argument, quiet_guard_options
from repeat_profile import cmake_build_type

PRESETS = {
    "grid": {"on": "configs/perf/million.lua", "off": "configs/perf/million-profiling-off.lua"},
    "scattered": {
        "on": "configs/perf/million-scattered.lua",
        "off": "configs/perf/million-scattered-profiling-off.lua",
    },
}
COMMON = ["--no-overlay", "--pivot-origin", "--yaw", "0.785398163"]
EXPECTED_YAW_DEGREES = 45.0
ROUND_RE = re.compile(r"round-(\d+)")
# kSourceFaceHierarchyLeafSize and kSourceFaceCapacityDispatchLimit in sun_face_query_layout.hpp.
SUN_RECORD_CAPACITY_MIN = 8
SUN_RECORD_CAPACITY_MAX = 16_777_216


def cases(builds: list[str], profiling: str = "both") -> dict[str, list[str]]:
    selected = {}
    profiles = ("on", "off") if profiling == "both" else (profiling,)
    for build in builds:
        for profile in profiles:
            for order, presets in PRESETS.items():
                for zoom, motion in ((4, "frozen"), (16, "frozen"), (16, "moving")):
                    freeze = ["--wave-freeze"] if motion == "frozen" else []
                    selected[f"{build}-profiling-{profile}-{order}-zoom{zoom}-{motion}"] = [
                        "--config-preset", presets[profile], "--zoom", str(zoom), *freeze
                    ]
    return selected


def sun_record_capacity(text: str) -> int:
    """A pool size the demo accepts; a Release demo runs at its default size on any other."""
    capacity = int(text)
    in_range = SUN_RECORD_CAPACITY_MIN <= capacity <= SUN_RECORD_CAPACITY_MAX
    if not in_range or capacity & (capacity - 1):
        raise argparse.ArgumentTypeError(
            f"{text} is not a power of two from {SUN_RECORD_CAPACITY_MIN} "
            f"to {SUN_RECORD_CAPACITY_MAX}"
        )
    return capacity


def sun_record_flags(capacity: int | None) -> list[str]:
    """Demo flags that hold the sun record pool at one size, with no growth."""
    if capacity is None:
        return []
    return ["--sun-record-capacity", str(capacity), "--sun-record-ceiling", str(capacity)]


def case_prefix(name: str) -> tuple[str, str]:
    build, remainder = name.split("-profiling-", 1)
    return build, remainder.split("-", 1)[0]


def paired_name(name: str, order: str) -> str:
    return name.replace("-grid-", f"-{order}-")


def expected_zoom(name: str) -> float:
    return 16.0 if "-zoom16-" in name else 4.0


def survivors(report) -> float:
    return report.cull.avg_visible + report.cull.avg_feeder


def position_bytes_per_frame(report) -> float | None:
    residents = report.static_residents
    if residents.position_bytes is None or not residents.position_upload_frames:
        return None
    return residents.position_bytes / residents.position_upload_frames


def verify_case(name: str, report) -> None:
    order = "scattered" if "-scattered-" in name else "grid"
    if report.entity_count < 1_000_000:
        raise ValueError(f"{name}: expected million-entity scene")
    if report.workload is None or f"spawn_order={order}" not in report.workload:
        raise ValueError(f"{name}: workload does not name spawn_order={order}")
    gate = report.witness.chunk_gate
    if gate is None or gate.frames == 0:
        raise ValueError(f"{name}: missing chunk-gate witness")
    yaw = report.witness.yaw_first_deg
    if yaw is None or abs(yaw - EXPECTED_YAW_DEGREES) > 0.01:
        raise ValueError(f"{name}: yaw {yaw}, not {EXPECTED_YAW_DEGREES}")
    zoom = report.witness.zoom_first
    if zoom is None or abs(zoom - expected_zoom(name)) > 0.01:
        raise ValueError(f"{name}: zoom {zoom}, not {expected_zoom(name)}")
    dropped = report.witness.overflow_max_dropped
    if dropped is None:
        raise ValueError(f"{name}: missing overflow witness")
    if dropped:
        raise ValueError(f"{name}: dropped {dropped} overflow entries")


def verify_frozen_pairs(reports: dict[str, object]) -> None:
    for grid_name, grid in reports.items():
        if "-grid-" not in grid_name or not grid_name.endswith("-frozen"):
            continue
        scattered_name = paired_name(grid_name, "scattered")
        scattered = reports[scattered_name]
        if "-profiling-on-" in grid_name:
            if grid.cull.samples == 0 or scattered.cull.samples == 0:
                raise ValueError(f"{grid_name}: profiling-on survivor counts are missing")
            if survivors(grid) != survivors(scattered):
                raise ValueError(f"{grid_name}: spawn orders changed Visible + Feeder")
        gate = scattered.witness.chunk_gate
        if gate.admitted < gate.total * 0.95:
            raise ValueError(f"{scattered_name}: admitted under 95% of chunks")
        if "-zoom16-" in grid_name:
            grid_gate = grid.witness.chunk_gate
            if grid_gate.admitted >= grid_gate.total or grid_gate.admitted >= gate.admitted:
                raise ValueError(f"{grid_name}: did not cull below total and scattered")


def verify_moving_pairs(reports: dict[str, object]) -> None:
    for grid_name, grid in reports.items():
        if "-grid-zoom16-moving" not in grid_name:
            continue
        scattered_name = paired_name(grid_name, "scattered")
        grid_bytes = position_bytes_per_frame(grid)
        scattered_bytes = position_bytes_per_frame(reports[scattered_name])
        if grid_bytes is None or scattered_bytes is None or scattered_bytes <= grid_bytes:
            raise ValueError(f"{grid_name}: scattered arm did not upload more position bytes")


def verify_reports(reports: dict[str, object]) -> None:
    for name, report in reports.items():
        verify_case(name, report)
    verify_frozen_pairs(reports)
    verify_moving_pairs(reports)


def load_reports(output: Path, selected: dict[str, list[str]]) -> dict[str, object]:
    reports = {}
    for name in selected:
        found = [
            (ROUND_RE.fullmatch(path.parent.name), path)
            for path in (output / name).glob("round-*/run-1.txt")
        ]
        paths = [
            path
            for _, path in sorted(
                (int(match.group(1)), path) for match, path in found if match
            )
        ]
        if not paths:
            raise ValueError(f"{name}: missing report")
        reports[name] = parse_report(paths[-1], name)
    return reports


def format_value(value: float | None, digits: int = 1) -> str:
    return "—" if value is None else f"{value:.{digits}f}"


def summarize(output: Path, reports: dict[str, object]) -> None:
    rows = [
        "| Case | Entities | Visible + Feeder | Admitted / total | Slots / survivor "
        "| Position bytes / frame |",
        "|---|---:|---:|---:|---:|---:|",
    ]
    for name, report in reports.items():
        gate = report.witness.chunk_gate
        retained = survivors(report) if report.cull.samples else None
        rows.append(
            f"| {name} | {report.entity_count} | {format_value(retained)} "
            f"| {gate.admitted} / {gate.total} | {format_value(report.slots_per_survivor(), 3)} "
            f"| {format_value(position_bytes_per_frame(report))} |"
        )
    (output / "summary.md").write_text("\n".join(rows) + "\n")


def configured_trees(paths: list[Path]) -> dict[str, Path]:
    trees = {}
    for tree in paths:
        build_type = cmake_build_type(tree.resolve())
        if build_type is None:
            raise ValueError(f"{tree} is not a configured tree with a CMAKE_BUILD_TYPE")
        key = build_type.lower()
        if key in trees:
            raise ValueError(f"two trees are both {build_type}")
        trees[key] = tree.resolve()
    return trees


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    add_quiet_guard_argument(parser)
    parser.add_argument(
        "--tree", action="append", type=Path, required=True,
        help="configured build tree, repeatable; named by its CMAKE_BUILD_TYPE",
    )
    parser.add_argument("--profiling", choices=("on", "off", "both"), default="both")
    parser.add_argument("--rounds", type=int, default=1)
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument(
        "--sun-record-capacity", type=sun_record_capacity, metavar="N",
        help="hold the sun shadow record pool at N records in every case (default: the demo's)",
    )
    parser.add_argument("--dry-run", action="store_true")
    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    if args.rounds < 1 or args.frames < 1:
        parser.error("rounds and frames must be positive")
    try:
        trees = configured_trees(args.tree)
    except ValueError as error:
        parser.error(str(error))
    selected = cases(list(trees), args.profiling)
    common = [
        *COMMON, "--auto-profile", str(args.frames), *sun_record_flags(args.sun_record_capacity)
    ]
    if args.dry_run:
        print(json.dumps({name: common + flags for name, flags in selected.items()}, indent=2))
        return 0
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    root = Path(__file__).resolve().parents[2]
    write_cases(
        output,
        args.rounds,
        common,
        selected,
        trees={build: os.path.relpath(tree, root) for build, tree in trees.items()},
    )
    environments = {
        name: {**os.environ, "IRREDEN_BUILD_DIR": str(trees[case_prefix(name)[0]])}
        for name in selected
    }

    def after_round():
        reports = load_reports(output, selected)
        verify_reports(reports)
        summarize(output, reports)

    run_rounds(output, selected, common, args.rounds, after_round, environments,
               quiet_guard_options(args.quiet_guard))
    print(output / "summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
