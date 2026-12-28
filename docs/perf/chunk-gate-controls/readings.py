#!/usr/bin/env python3
"""Print the chunk-gate readings of README.md from the reports on record.

Usage: python3 readings.py            print summary.md's text
       python3 readings.py --write    rewrite summary.md and cases.json
       python3 readings.py --check    fail when either file is stale

Every run is checked before a value is read: a million entities, a chunk-gate
witness on every recorded frame, no dropped overflow entry, a clean manifest
where one exists, and the control script's own matrix checks where the set is a
whole matrix. A reading that changes its ruling makes the script exit 1.
"""

import json
import re
import statistics
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
PERF = HERE.parent
sys.path.insert(0, str(HERE.parents[2] / "scripts" / "perf"))

import chunk_gate_controls  # noqa: E402
from compare_perf_runs import parse_report  # noqa: E402

GATE_SCOPE = "vs1_chunk_gate"
REFRESH_SCOPE = "BuildLightOcclusionGrid::Refresh"
COMPACT_STAGE = "voxelCompact"
SURFACE_STAGE = "perAxisSurfaceFb"
CARDINAL_STAGE = "voxelStage1"
HIERARCHY_FLOOR_MS = 0.3
STORAGE_ORDER_FLOOR_MS = 0.5
STORAGE_ORDER_BYTE_RATIO = 2.0
DISPATCH_FLOOR_MS = 0.3
HOST_EVENT_BAND = 0.15
SCOPE_RE = re.compile(r"^(\S+)\s+([\d.]+)\s+([\d.]+)\s+(\d+)$", re.MULTILINE)

MILLION = "../million-moving-attribution/raw"
ORDER = "../surface-draw-allocation-order"
HAND = "raw/unmanifested"
GATE_CASES = {
    "grid-z4-frozen": "release-profiling-on-grid-zoom4-frozen",
    "scattered-z4-frozen": "release-profiling-on-scattered-zoom4-frozen",
    "grid-z16-frozen": "release-profiling-on-grid-zoom16-frozen",
    "scattered-z16-frozen": "release-profiling-on-scattered-zoom16-frozen",
    "grid-z16-moving": "release-profiling-on-grid-zoom16-moving",
    "scattered-z16-moving": "release-profiling-on-scattered-zoom16-moving",
}
MILLION_CASES = {
    "million-45-frozen": "release-profiling-on-yaw45",
    "million-sweep-frozen": "release-profiling-on-yawsweep",
    "million-45-moving": "release-profiling-on-yaw45-moving",
    "million-sweep-moving": "release-profiling-on-yawsweep-moving",
}
ARM_LABELS = {
    "million-45-frozen": "million control, 45°, frozen",
    "million-sweep-frozen": "million control, sweep, frozen",
    "grid-z4-frozen": "grid order, zoom 4, frozen",
    "grid-z16-frozen": "grid order, zoom 16, frozen",
    "scattered-z4-frozen": "scattered order, zoom 4, frozen",
    "scattered-z16-frozen": "scattered order, zoom 16, frozen",
    "grid-z16-moving": "grid order, zoom 16, moving",
    "scattered-z16-moving": "scattered order, zoom 16, moving",
    "million-45-moving": "million control, 45°, moving",
    "million-sweep-moving": "million control, sweep, moving",
}
HIERARCHY_ARMS = ("million-45-frozen", "million-sweep-frozen", "grid-z4-frozen", "grid-z16-frozen")
SWEEP_ARM = "million-sweep-frozen"
PAIRS = (
    ("zoom 16, moving", "grid-z16-moving", "scattered-z16-moving"),
    ("zoom 16, frozen", "grid-z16-frozen", "scattered-z16-frozen"),
    ("zoom 4, frozen", "grid-z4-frozen", "scattered-z4-frozen"),
)
MOVING_PAIR = PAIRS[0]


@dataclass(frozen=True)
class RunSet:
    """One tree's runs. `matrix` marks a whole six-case chunk-gate matrix."""

    key: str
    tree: str
    tool: str
    pool: str
    root: str
    cases: dict
    rounds: tuple = (1,)
    manifest: bool = True
    matrix: bool = False
    off_twin: bool = False


SETS = (
    RunSet(
        "P", "f766c6241", "IRPerfGrid through `fleet-run --counts-only`", "default",
        f"{HAND}/f766c6241",
        {
            "grid-z4-frozen": GATE_CASES["grid-z4-frozen"],
            "grid-z16-frozen": GATE_CASES["grid-z16-frozen"],
            "grid-z16-moving": GATE_CASES["grid-z16-moving"],
            "million-sweep-frozen": "release-profiling-on-grid-zoom4-sweep-frozen",
        },
        manifest=False,
    ),
    RunSet(
        "M", "2b913c23a", "`million_controls.py --motion all --rounds 2`", "default",
        MILLION, MILLION_CASES, rounds=(1, 2), off_twin=True,
    ),
    RunSet(
        "S1", "4b43fe292", "IRPerfGrid launched directly", "default",
        f"{HAND}/4b43fe292-1", GATE_CASES, manifest=False, matrix=True,
    ),
    RunSet(
        "S2", "4b43fe292", "IRPerfGrid launched directly", "default",
        f"{HAND}/4b43fe292-2", GATE_CASES, manifest=False, matrix=True,
    ),
    RunSet(
        "D", "647f5adac", "`chunk_gate_controls.py --profiling on`", "default",
        f"{ORDER}/release-default", GATE_CASES, matrix=True,
    ),
    RunSet(
        "C8", "647f5adac", "`chunk_gate_controls.py --profiling on`", "8",
        f"{ORDER}/release-pool-8", GATE_CASES, matrix=True,
    ),
    RunSet(
        "C4M", "647f5adac", "`chunk_gate_controls.py --profiling on`", "4,194,304",
        f"{ORDER}/release-pool-4194304", GATE_CASES, matrix=True,
    ),
)


@dataclass
class Run:
    key: str
    arm: str
    run_set: RunSet
    path: Path
    report: object
    manifest: dict | None
    off: object = None
    off_path: Path | None = None

    @property
    def frames(self):
        return self.report.recorded_frames

    def scope(self, name, report=None):
        """(ms per recorded frame, longest call in ms); the report prints ms per call."""
        report = report or self.report
        section = report.raw.split("--- CPU phase timing ---")[1].split("\n---")[0]
        for row, avg, longest, samples in SCOPE_RE.findall(section):
            if row == name:
                return float(avg) * int(samples) / report.recorded_frames, float(longest)
        raise SystemExit(f"{self.key} {self.arm}: no {name} scope row")

    def stage(self, name):
        stage = self.report.gpu_by_name(name)
        return None if stage is None else stage.avg_ms

    @property
    def steady_ms(self):
        return statistics.mean(self.report.steady_frame_times_ms())

    @property
    def envelope_ms(self):
        return next(m.avg_ms for m in self.report.gpu_frame.metrics if m.name == "envelope")

    @property
    def updates(self):
        return sum(self.report.frame_update_ticks) / self.frames

    @property
    def position_bytes(self):
        return (self.report.static_residents.position_bytes or 0) / self.frames

    @property
    def cull_slots(self):
        return (self.report.static_residents.cull_slots or 0) / self.frames


def rel(path):
    return path.relative_to(PERF).as_posix()


def verify(report, manifest, where):
    gate = report.witness.chunk_gate
    if report.entity_count < 1_000_000:
        raise SystemExit(f"{where}: not a million-entity scene")
    if gate is None or gate.frames != report.recorded_frames:
        raise SystemExit(f"{where}: chunk-gate witness does not cover every frame")
    if report.witness.overflow_max_dropped != 0:
        raise SystemExit(f"{where}: overflow entries dropped or not witnessed")
    if not report.steady_frame_times_ms():
        raise SystemExit(f"{where}: no steady frame series")
    if manifest is not None:
        record = manifest["runs"][0]
        if manifest["build_type"] != "Release" or not record["clean"] or record["exit_code"]:
            raise SystemExit(f"{where}: manifest is not a clean Release run")


def load_verified_report(path, where, with_manifest):
    report = parse_report(path, path.parent.parent.name)
    manifest = json.loads(path.with_name("manifest.json").read_text()) if with_manifest else None
    verify(report, manifest, where)
    return report, manifest


def load_runs():
    runs = []
    for run_set in SETS:
        root = (HERE / run_set.root).resolve()
        manifests = []
        for arm, case in run_set.cases.items():
            for round_ in run_set.rounds:
                key = f"{run_set.key}{round_}" if len(run_set.rounds) > 1 else run_set.key
                where = f"{key} {arm}"
                path = root / case / f"round-{round_}" / "run-1.txt"
                report, manifest = load_verified_report(path, where, run_set.manifest)
                run = Run(key, arm, run_set, path, report, manifest)
                if manifest is not None:
                    manifests.append(manifest)
                if run_set.off_twin:
                    run.off_path = (
                        root / case.replace("-on-", "-off-") / f"round-{round_}" / "run-1.txt"
                    )
                    run.off, off_manifest = load_verified_report(
                        run.off_path, f"{where} (profiling off)", with_manifest=True
                    )
                    manifests.append(off_manifest)
                runs.append(run)
        if run_set.matrix:
            selected = chunk_gate_controls.cases(["release"], "on")
            chunk_gate_controls.verify_reports(chunk_gate_controls.load_reports(root, selected))
        if run_set.manifest:
            for field in ("binary_sha256", "shader_sha256", "runtime_scripts_sha256"):
                found = {manifest[field] for manifest in manifests}
                if len(found) != 1:
                    raise SystemExit(f"{run_set.key}: {len(found)} values of {field}")
    return runs


def by_arm(runs, arm):
    return [run for run in runs if run.arm == arm]


def paired(runs, grid_arm, scattered_arm):
    scattered = {run.key: run for run in by_arm(runs, scattered_arm)}
    return [(run, scattered[run.key]) for run in by_arm(runs, grid_arm) if run.key in scattered]


def spread(values, digits):
    if len(values) == 1:
        return f"{values[0]:,.{digits}f}"
    middle, low, high = statistics.median(values), min(values), max(values)
    if f"{low:,.{digits}f}" == f"{high:,.{digits}f}":
        return f"{middle:,.{digits}f}"
    return f"{middle:,.{digits}f} ({low:,.{digits}f} to {high:,.{digits}f})"


def cell(value, digits=3):
    return "—" if value is None else f"{value:,.{digits}f}"


def set_table(runs):
    out = [
        "| Runs | Tree | Launched by | Sun record pool | Frames | Manifest | Quiet guard "
        "| One-minute load | Reports |",
        "|---|---|---|---|---:|---|---|---|---|",
    ]
    for run_set in SETS:
        mine = [run for run in runs if run.run_set is run_set]
        keys = sorted({run.key for run in mine}, key=[r.key for r in mine].index)
        frames = sorted({run.frames for run in mine})
        if run_set.manifest:
            records = [run.manifest["runs"][0] for run in mine]
            quiet = ", ".join(sorted({record["quiet"] for record in records}))
            loads = [record["host_load_1m"] for record in records]
            load = f"{min(loads):.1f} to {max(loads):.1f}"
            manifest = "yes"
        else:
            quiet, load, manifest = "none raised", "not recorded", "no"
        out.append(
            f"| {', '.join(keys)} | `{run_set.tree}` | {run_set.tool} | {run_set.pool} "
            f"| {' and '.join(str(f) for f in frames)} | {manifest} | {quiet} | {load} "
            f"| `{run_set.root}` |"
        )
    return out


def hierarchy_table(runs):
    out = [
        f"| Arm | Run | `{GATE_SCOPE}` ms per frame | Longest call ms | Frames "
        "| Same scope, stage profiling off |",
        "|---|---|---:|---:|---:|---:|",
    ]
    build = False
    for arm in (*HIERARCHY_ARMS, "scattered-z4-frozen", "scattered-z16-frozen"):
        values = []
        for run in by_arm(runs, arm):
            ms, longest = run.scope(GATE_SCOPE)
            values.append(ms)
            off = cell(run.scope(GATE_SCOPE, run.off)[0]) if run.off else "—"
            out.append(
                f"| {ARM_LABELS[arm]} | {run.key} | {ms:.3f} | {longest:.3f} "
                f"| {run.frames} | {off} |"
            )
        if arm in HIERARCHY_ARMS and all(ms >= HIERARCHY_FLOOR_MS for ms in values):
            build = True
    return out, build


def sweep_table(runs):
    """The sweep's reading with its cardinal frames taken out, as a bracket.

    A cardinal frame rebuilds every chunk from its voxels inside the gate scope.
    The report has no per-frame scope series, so the other frames' mean is
    bounded: lowest when each cardinal frame cost the scope's longest call,
    highest when the cardinal frames cost nothing.
    """
    out = [
        "| Run | Frames | Cardinal frames | All frames | Longest call "
        "| Other frames, at least | Other frames, at most |",
        "|---|---:|---:|---:|---:|---:|---:|",
    ]
    for run in by_arm(runs, SWEEP_ARM):
        ms, longest = run.scope(GATE_SCOPE)
        cardinal = run.report.gpu_by_name(CARDINAL_STAGE).samples
        rest = run.frames - cardinal
        low = (ms * run.frames - cardinal * longest) / rest
        high = ms * run.frames / rest
        if high >= HIERARCHY_FLOOR_MS:
            raise SystemExit(f"{run.key}: sweep without cardinal frames reaches the floor")
        out.append(
            f"| {run.key} | {run.frames} | {cardinal} | {ms:.3f} | {longest:.3f} "
            f"| {low:.3f} | {high:.3f} |"
        )
    return out


def storage_table(runs):
    _, grid_arm, scattered_arm = MOVING_PAIR
    out = [
        f"| Run | Grid `{REFRESH_SCOPE}` | Scattered | Difference | Grid slots rebuilt per frame "
        "| Scattered | Grid ns per slot | Scattered ns per slot |",
        "|---|---:|---:|---:|---:|---:|---:|---:|",
    ]
    differences = []
    for grid, scattered in paired(runs, grid_arm, scattered_arm):
        a, b = grid.scope(REFRESH_SCOPE)[0], scattered.scope(REFRESH_SCOPE)[0]
        differences.append(b - a)
        out.append(
            f"| {grid.key} | {a:.3f} | {b:.3f} | {b - a:+.3f} | {grid.cull_slots:,.0f} "
            f"| {scattered.cull_slots:,.0f} | {a * 1e6 / grid.cull_slots:.2f} "
            f"| {b * 1e6 / scattered.cull_slots:.2f} |"
        )
    return out, differences


def bytes_table(runs):
    _, grid_arm, scattered_arm = MOVING_PAIR
    out = [
        "| Run | Grid position bytes per frame | Scattered | Ratio |",
        "|---|---:|---:|---:|",
    ]
    ratios = []
    for grid, scattered in paired(runs, grid_arm, scattered_arm):
        ratios.append(scattered.position_bytes / grid.position_bytes)
        out.append(
            f"| {grid.key} | {grid.position_bytes:,.0f} | {scattered.position_bytes:,.0f} "
            f"| {ratios[-1]:.2f} |"
        )
    return out, ratios


def frame_pair_table(runs):
    out = [
        "| Pair | Run | Grid steady frame ms | Scattered | Difference | Grid GPU envelope "
        "| Scattered | Grid pacer sleep | Scattered | Grid fixed updates per frame | Scattered |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    fires = {}
    for label, grid_arm, scattered_arm in PAIRS:
        differences = []
        for grid, scattered in paired(runs, grid_arm, scattered_arm):
            differences.append(scattered.steady_ms - grid.steady_ms)
            out.append(
                f"| {label} | {grid.key} | {grid.steady_ms:.2f} | {scattered.steady_ms:.2f} "
                f"| {differences[-1]:+.2f} | {grid.envelope_ms:.2f} | {scattered.envelope_ms:.2f} "
                f"| {grid.report.frame_split.ms['Pacing']:.2f} "
                f"| {scattered.report.frame_split.ms['Pacing']:.2f} "
                f"| {grid.updates:.2f} | {scattered.updates:.2f} |"
            )
        fires[label] = all(d >= STORAGE_ORDER_FLOOR_MS for d in differences)
    return out, fires


def dispatch_table(runs):
    out = [
        f"| Run | Sun record pool | Frozen `{COMPACT_STAGE}` exclusive ms | Frozen GPU envelope "
        f"| Moving `{COMPACT_STAGE}` exclusive ms | Moving GPU envelope |",
        "|---|---|---:|---:|---:|---:|",
    ]
    moving = {run.key: run for run in by_arm(runs, "grid-z16-moving")}
    frozen_values, moving_values = [], []
    for run in by_arm(runs, "grid-z16-frozen"):
        other = moving[run.key]
        frozen_values.append(run.stage(COMPACT_STAGE))
        moving_values.append(other.stage(COMPACT_STAGE))
        out.append(
            f"| {run.key} | {run.run_set.pool} | {frozen_values[-1]:.3f} | {run.envelope_ms:.2f} "
            f"| {moving_values[-1]:.3f} | {other.envelope_ms:.2f} |"
        )
    return out, frozen_values, moving_values


def arm_tables(runs):
    """Per arm, over the default-pool runs: the middle value and the range."""
    timing = [
        "| Arm | Runs | Frame mean, profiling off | Frame p99, profiling off | Steady frame mean "
        "(this and the rest: profiling on) "
        "| First frame | Fixed updates per frame | GPU envelope | Pacer sleep "
        f"| `{GATE_SCOPE}` | `{REFRESH_SCOPE}` | `{COMPACT_STAGE}` | `{SURFACE_STAGE}` |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    counts = [
        "| Arm | Chunks admitted per frame | Tested | Total | Slots per survivor "
        "| Position bytes per frame | Cull slots rebuilt per frame |",
        "|---|---:|---:|---:|---:|---:|---:|",
    ]
    for arm, label in ARM_LABELS.items():
        mine = [run for run in by_arm(runs, arm) if run.run_set.pool == "default"]
        off = [run.off for run in mine if run.off]
        gates = [run.report.witness.chunk_gate for run in mine]
        surface = [run.stage(SURFACE_STAGE) for run in mine]
        survivors = [run.report.slots_per_survivor() for run in mine]
        timing.append(
            f"| {label} | {', '.join(run.key for run in mine)} "
            f"| {spread([r.frame.avg for r in off], 2) if off else 'not on record'} "
            f"| {spread([r.frame.p99 for r in off], 2) if off else 'not on record'} "
            f"| {spread([run.steady_ms for run in mine], 2)} "
            f"| {spread([run.report.frame_times_ms[0] for run in mine], 1)} "
            f"| {spread([run.updates for run in mine], 2)} "
            f"| {spread([run.envelope_ms for run in mine], 2)} "
            f"| {spread([run.report.frame_split.ms['Pacing'] for run in mine], 2)} "
            f"| {spread([run.scope(GATE_SCOPE)[0] for run in mine], 3)} "
            f"| {spread([run.scope(REFRESH_SCOPE)[0] for run in mine], 3)} "
            f"| {spread([run.stage(COMPACT_STAGE) for run in mine], 3)} "
            f"| {spread(surface, 3) if None not in surface else '—'} |"
        )
        counts.append(
            f"| {label} "
            f"| {spread([g.admitted / g.frames for g in gates], 0)} "
            f"| {spread([g.tested / g.frames for g in gates], 0)} "
            f"| {spread([g.total / g.frames for g in gates], 0)} "
            f"| {spread(survivors, 3) if None not in survivors else '—'} "
            f"| {spread([run.position_bytes for run in mine], 0)} "
            f"| {spread([run.cull_slots for run in mine], 0)} |"
        )
    return timing, counts


def host_event_table(runs):
    out = [
        "| Arm | Steady frame mean per run, ms | Furthest from the middle value |",
        "|---|---|---:|",
    ]
    for arm, label in ARM_LABELS.items():
        mine = [run for run in by_arm(runs, arm) if run.run_set.pool == "default"]
        means = [run.steady_ms for run in mine]
        middle = statistics.median(means)
        worst = max(abs(ms / middle - 1) for ms in means)
        flag = " **outside 15%**" if worst > HOST_EVENT_BAND else ""
        listed = ", ".join(f"{run.key} {ms:.2f}" for run, ms in zip(mine, means))
        out.append(f"| {label} | {listed} | {worst * 100:.0f}%{flag} |")
    return out


def summary(runs):
    hierarchy, build = hierarchy_table(runs)
    storage, differences = storage_table(runs)
    position, ratios = bytes_table(runs)
    frames, frame_fires = frame_pair_table(runs)
    dispatch, frozen_compact, moving_compact = dispatch_table(runs)
    timing, counts = arm_tables(runs)
    middle = statistics.median(differences)
    if build:
        raise SystemExit("reading 1 reaches the floor: the ruling in README.md no longer holds")
    if middle < STORAGE_ORDER_FLOOR_MS:
        raise SystemExit("reading 2 is under the floor: the ruling in README.md no longer holds")
    if max(frozen_compact) >= DISPATCH_FLOOR_MS:
        raise SystemExit("reading 3 reaches the floor: the ruling in README.md no longer holds")
    highest = max(run.scope(GATE_SCOPE)[0] for arm in HIERARCHY_ARMS for run in by_arm(runs, arm))
    lines = [
        "# Chunk-gate readings: generated tables",
        "",
        "Printed by `readings.py` from the reports [cases.json](cases.json) lists. Times are ms.",
        "",
        "## Runs",
        "",
        *set_table(runs),
        "",
        "## Reading 1: the hierarchy",
        "",
        *hierarchy,
        "",
        f"Highest deciding value: {highest:.3f} ms against a floor of {HIERARCHY_FLOOR_MS} ms. "
        "No arm reaches the floor in any run.",
        "",
        "The sweep without its cardinal frames:",
        "",
        *sweep_table(runs),
        "",
        "## Reading 2: storage order",
        "",
        *storage,
        "",
        f"Middle value of the differences: {middle:.3f} ms against a floor of "
        f"{STORAGE_ORDER_FLOOR_MS} ms. "
        f"At or above the floor in {sum(d >= STORAGE_ORDER_FLOOR_MS for d in differences)} "
        f"of {len(differences)} runs.",
        "",
        *position,
        "",
        f"Highest ratio: {max(ratios):.2f} against the {STORAGE_ORDER_BYTE_RATIO:.0f} the plan "
        "asked for.",
        "",
        *frames,
        "",
        *[
            f"- {label}: scattered is {STORAGE_ORDER_FLOOR_MS} ms or more above grid in every "
            f"run: {'yes' if fired else 'no'}."
            for label, fired in frame_fires.items()
        ],
        "",
        "## Reading 3: dispatch width",
        "",
        *dispatch,
        "",
        f"Frozen: {min(frozen_compact):.3f} to {max(frozen_compact):.3f} ms against a floor of "
        f"{DISPATCH_FLOOR_MS} ms. Moving: {min(moving_compact):.3f} to "
        f"{max(moving_compact):.3f} ms.",
        "",
        "## Per arm",
        "",
        "Runs at the default sun record pool only. A cell is the middle value, with the range "
        "when the runs differ.",
        "",
        *timing,
        "",
        *counts,
        "",
        "## Spread between runs",
        "",
        "Runs at the default sun record pool only; the other two pool sizes change the GPU's "
        "work on purpose.",
        "",
        *host_event_table(runs),
        "",
    ]
    return "\n".join(lines)


def cases(runs):
    sets = []
    for run_set in SETS:
        entry = {
            "runs": sorted({run.key for run in runs if run.run_set is run_set}),
            "tree": run_set.tree,
            "launched_by": run_set.tool.replace("`", ""),
            "sun_record_pool": run_set.pool,
            "root": run_set.root,
            "manifest": run_set.manifest,
            "matrix_checks": run_set.matrix,
        }
        if run_set.manifest:
            first = next(run.manifest for run in runs if run.run_set is run_set)
            for field in ("head", "changes", "host", "build_type", "binary_sha256",
                          "shader_sha256", "runtime_scripts_sha256"):
                entry[field] = first[field]
        sets.append(entry)
    listed = []
    for run in runs:
        record = run.manifest["runs"][0] if run.manifest else {}
        listed.append({
            "run": run.key,
            "arm": run.arm,
            "frames": run.frames,
            "report": rel(run.path),
            "profiling_off_report": rel(run.off_path) if run.off_path else None,
            "manifest": rel(run.path.with_name("manifest.json")) if run.manifest else None,
            "arguments": run.manifest["command"][3:] if run.manifest else None,
            "launched_utc": record.get("launched_utc"),
            "host_load_1m": record.get("host_load_1m"),
            "quiet": record.get("quiet"),
            "clean": record.get("clean"),
        })
    return json.dumps({"sets": sets, "runs": listed}, indent=2) + "\n"


def main():
    runs = load_runs()
    outputs = {HERE / "summary.md": summary(runs), HERE / "cases.json": cases(runs)}
    mode = sys.argv[1] if len(sys.argv) > 1 else ""
    if mode == "--write":
        for path, text in outputs.items():
            path.write_text(text)
    elif mode == "--check":
        stale = [path.name for path, text in outputs.items() if path.read_text() != text]
        if stale:
            raise SystemExit(f"stale: {', '.join(stale)}; run readings.py --write")
        print(f"{len(runs)} runs verified; summary.md and cases.json are current")
    else:
        print(outputs[HERE / "summary.md"], end="")


if __name__ == "__main__":
    main()
