"""Exercise grid and scattered chunk allocation without collecting timing claims."""

import argparse
import json
import os
from pathlib import Path

from compare_perf_runs import parse_report
from profile_matrix import run_rounds, write_cases

PRESETS = {
    "grid": {"on": "configs/perf/million.lua", "off": "configs/perf/million-profiling-off.lua"},
    "scattered": {
        "on": "configs/perf/million-scattered.lua",
        "off": "configs/perf/million-scattered-profiling-off.lua",
    },
}
COMMON = ["--no-overlay", "--pivot-origin", "--yaw", "0.785398163"]


def cases() -> dict[str, list[str]]:
    selected = {}
    for profiling in ("on", "off"):
        for order, presets in PRESETS.items():
            for zoom, motion in ((4, "frozen"), (16, "frozen"), (16, "moving")):
                freeze = ["--wave-freeze"] if motion == "frozen" else []
                selected[f"profiling-{profiling}-{order}-zoom{zoom}-{motion}"] = [
                    "--config-preset", presets[profiling], "--zoom", str(zoom), *freeze
                ]
    return selected


def survivors(report) -> float:
    return report.cull.avg_visible + report.cull.avg_feeder


def verify_reports(reports: dict[str, object]) -> None:
    for name, report in reports.items():
        order = "scattered" if "-scattered-" in name else "grid"
        if report.entity_count < 1_000_000:
            raise ValueError(f"{name}: expected million-entity scene")
        if report.workload is None or f"spawn_order={order}" not in report.workload:
            raise ValueError(f"{name}: workload does not name spawn_order={order}")
        if report.witness.chunk_gate is None or report.witness.chunk_gate.frames == 0:
            raise ValueError(f"{name}: missing chunk-gate witness")
    for profiling in ("on", "off"):
        for zoom in (4, 16):
            grid = reports[f"profiling-{profiling}-grid-zoom{zoom}-frozen"]
            scattered = reports[f"profiling-{profiling}-scattered-zoom{zoom}-frozen"]
            if survivors(grid) != survivors(scattered):
                raise ValueError(f"zoom{zoom}: spawn orders changed Visible + Feeder")
            gate = scattered.witness.chunk_gate
            if gate.admitted < gate.total * 0.95:
                raise ValueError(f"zoom{zoom}: scattered arm admitted under 95% of chunks")
        grid = reports[f"profiling-{profiling}-grid-zoom16-frozen"].witness.chunk_gate
        scattered = reports[f"profiling-{profiling}-scattered-zoom16-frozen"].witness.chunk_gate
        if grid.admitted >= grid.total or grid.admitted >= scattered.admitted:
            raise ValueError("zoom16: grid arm did not cull below total and scattered")
        grid_bytes = reports[f"profiling-{profiling}-grid-zoom16-moving"].static_residents
        grid_bytes = grid_bytes.position_bytes
        scattered_bytes = reports[
            f"profiling-{profiling}-scattered-zoom16-moving"
        ].static_residents.position_bytes
        if grid_bytes is None or scattered_bytes is None or scattered_bytes <= grid_bytes:
            raise ValueError("moving zoom16: scattered arm did not upload more position bytes")


def load_reports(output: Path, selected: dict[str, list[str]]) -> dict[str, object]:
    reports = {}
    for name in selected:
        paths = sorted((output / name).glob("round-*/run-1.txt"))
        if not paths:
            raise ValueError(f"{name}: missing report")
        reports[name] = parse_report(paths[-1], name)
    return reports


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=1)
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if args.rounds < 1 or args.frames < 1:
        parser.error("rounds and frames must be positive")
    selected = cases()
    common = [*COMMON, "--auto-profile", str(args.frames)]
    if args.dry_run:
        print(json.dumps({name: common + flags for name, flags in selected.items()}, indent=2))
        return 0
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    write_cases(output, args.rounds, common, selected)

    def after_round():
        reports = load_reports(output, selected)
        verify_reports(reports)
        rows = [
            "| Case | Visible + Feeder | Admitted / total | Position bytes |",
            "|---|---:|---:|---:|",
        ]
        for name, report in reports.items():
            gate = report.witness.chunk_gate
            rows.append(
                f"| {name} | {survivors(report):.1f} | {gate.admitted} / {gate.total} | "
                f"{report.static_residents.position_bytes} |"
            )
        (output / "summary.md").write_text("\n".join(rows) + "\n")

    root = Path(__file__).resolve().parents[2]
    environments = {
        name: {**os.environ, "IRREDEN_BUILD_DIR": str(root / "build")} for name in selected
    }
    run_rounds(output, selected, common, args.rounds, after_round, environments)
    print(output / "summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
