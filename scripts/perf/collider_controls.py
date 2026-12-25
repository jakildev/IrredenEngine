#!/usr/bin/env python3
"""Collider scaling controls: the collision scans and the index build across the scale scene.

Runs a named subset of IRCollisionOverlapDemo's scale-scene grid through
repeat_profile.py, one run per cell per round, forward on odd rounds and reverse
on even rounds. Each run is a release `--auto-profile` window under the benchmark
lease; the scene runs one UPDATE per rendered frame. Run it bare, not
inside an outer `ir-acquire benchmark` hold. Under `IR_QUIET_GUARD=on` every run
takes its own guarded quiet window; under the default guard (off) every run is
unguarded.

A cell counts only when its counted system's row reaches MIN_CALLS calls and
the log carries the scene's SCALE_STRESS line. A cell whose line carries the
over-cap marker is recorded once, with its `pairs=`, and not repeated. A cell
with no report, no marker and too few calls is an error. Only a run ir-run
reports RESULT=CLEAN counts, over-cap or not. HOST-NOT-QUIET, LOCK-FAILED or
CONTAMINATED sets the round aside and runs it again; any other result, or none,
is an error. Each system row gets the mean, min and max of `Avg(ms)` over the
runs and its one-sided 95% upper bound (`upper_bound_95`); `Entities` is a run
total, read over `Calls`.

The `BuildColliderIndex` row is the index build's. Its keep rules compare the
`SCALE_STRESS` line with the measurement slice's recorded lines (`--baseline`),
which carry no build counters, and record the update at which the burst of
colliders declared static at the scene's start finished settling.

A system split into cadence classes reports class 0 under its own name and class
c as `Name[c]`. Its cost is the sum of those rows over the run's updates, which is
what a `-cadence4` cell compares with its cadence-1 twin.

The designs are docs/design/collision-broad-phase.md, "The measurement slice", and
docs/design/cadence-classes.md, "Slice 10b".
"""

import argparse
import json
import re
import shutil
import statistics
import subprocess
import sys
import time
from dataclasses import dataclass, replace
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from compare_perf_runs import parse_report
from quiet_guard import BUDGET_MARK, add_quiet_guard_argument, quiet_guard_options
from repeat_profile import upper_bound_95
from verify_common import platform_launch_argv  # noqa: E402

TARGET = "IRCollisionOverlapDemo"
PROFILE_FRAMES = 600
MIN_CALLS = 300
BUILD_SYSTEM = "BuildColliderIndex"
RESPONSE_SYSTEM = "CollisionResponse"
DETECTION_SYSTEM = "CollisionNotePlatform"
DISPATCH_SYSTEM = "DispatchLuaOverlap"
SYSTEMS = (
    "Velocity3D", "PropagateTransform", BUILD_SYSTEM, DETECTION_SYSTEM,
    DISPATCH_SYSTEM, RESPONSE_SYSTEM,
)
# The scene's slow class runs every fourth update; a cell in a mode with this
# suffix has every mover in it.
CADENCE_SUFFIX = "-cadence4"
CADENCE = 4
CHUNK_CHANGE_MODE = "events-movers-chunk-change"
GRID_MODES = ("events-all", "events-movers", "response")
MODES = (*GRID_MODES, "response-sleep", "response-bodies",
         *(mode + CADENCE_SUFFIX for mode in GRID_MODES), CHUNK_CHANGE_MODE)
RESPONSE_MODES = ("response", "response-sleep", "response-bodies")
COLLIDERS = (1_000, 10_000, 100_000, 300_000)
# Moving share in percent; 300,000 colliders also take 10,000 movers (3.3%).
SHARES = (0, 1, 10, 100)
EXTRA_MOVERS = {300_000: (10_000,)}
# The demo's `response-packed` mode: movers this many lattice positions apart,
# closer than colliders / movers.
PACKED_STRIDE = 10
# Response cells read in that mode: (N, M).
PACKED = ((300_000, 10_000),)
WORKERS = {"w0": "0", "wauto": "-1"}
# ir-run verdicts of a busy host, not of the run: the round is retried.
RETRY_RESULTS = ("HOST-NOT-QUIET", "LOCK-FAILED", "CONTAMINATED")
RETRIES = 6
RETRY_WAIT_SECONDS = 60
RULE4_ROUNDS = 40
RULE4_MAX_RATIO = 1.10

LINE_RE = re.compile(
    r"SCALE_STRESS colliders=(?P<colliders>\d+) movers=(?P<movers>\d+) "
    r"touching=(?P<touching>\d+) resting=(?P<resting>\d+) hash=(?P<hash>[0-9a-f]+)"
    r"(?P<counters>(?: \w+\.(?:rows|pairs)=\d+)*)"
    r"(?: over_cap ms=(?P<over_cap_ms>[0-9.]+))?"
)
COUNTER_RE = re.compile(r"(\w+)\.(rows|pairs)=(\d+)")
SETTLED_RE = re.compile(r"SCALE_STRESS_SETTLED updates=(\d+)")
SLEEP_BEFORE_RE = re.compile(
    r"SCALE_STRESS_SLEEP_BEFORE CollisionResponse.rows=(\d+) BuildColliderIndex.rows=(\d+)"
)
TOTALS_RE = re.compile(r"SCALE_STRESS_TOTALS updates=(\d+)((?: \w+\.(?:rows|pairs)=\d+)+)")
CHUNK_CHANGE_RE = re.compile(
    r"SCALE_STRESS_CHUNK_CHANGE update=(\d+) rows=(\d+) ms=([0-9.]+) quiet_ms=([0-9.]+)")
CLASS_ROW_RE = re.compile(r"(?P<name>.+)\[(?P<class>[1-3])\]")
BODIES_RE = re.compile(
    r"SCALE_STRESS_BODIES rows=(\d+) pairs=(\d+) hits=(\d+) repairs=(\d+)"
)
MAINTENANCE_DESTROY_RE = re.compile(
    r"COLLIDER_MAINTENANCE_DESTROY count=(?P<count>\d+) ms=(?P<ms>[0-9.]+) "
    r"compactions=(?P<compactions>\d+) records=(?P<records>\d+) remaining=(?P<remaining>\d+)"
)
MAINTENANCE_CANDIDATES_RE = re.compile(
    r"COLLIDER_MAINTENANCE_CANDIDATES solids=(?P<solids>\d+) workers=(?P<workers>-?\d+) "
    r"slots=(?P<slots>\d+) candidate_size=(?P<candidate_size>\d+) "
    r"aggregate_bytes=(?P<aggregate_bytes>\d+) capacities=(?P<capacities>[0-9,]+)"
)
BASELINE_RE = re.compile(r"^\| (?P<cell>[a-z0-9-]+) \| `(?P<line>SCALE_STRESS [^`]+)` \|$")


@dataclass(frozen=True)
class Cell:
    mode: str
    colliders: int
    movers: int
    declared: bool
    workers: str
    # Lattice positions from one mover to the next: PACKED_STRIDE, or 0 to
    # spread the movers evenly, colliders / movers apart.
    stride: int = 0

    @property
    def name(self) -> str:
        static = "static" if self.declared else "dynamic"
        packed = f"-s{self.stride}" if self.stride else ""
        return f"{self.mode}-n{self.colliders}-m{self.movers}-{static}{packed}-{self.workers}"

    @property
    def base(self) -> str:
        """The name without its worker setting."""
        return self.name.rsplit("-", 1)[0]

    @property
    def scene(self) -> str:
        """The mode without its cadence class."""
        return self.mode.removesuffix(CADENCE_SUFFIX)

    @property
    def twin(self) -> "Cell | None":
        """The cell a cadence-4 cell is read beside: the same movers, unclassed."""
        return None if self.scene == self.mode else replace(self, mode=self.scene)

    @property
    def counted_system(self) -> str:
        return (
            RESPONSE_SYSTEM
            if self.scene in RESPONSE_MODES
            else DETECTION_SYSTEM
        )

    def demo_args(self) -> list[str]:
        return [
            "--scale-stress", "--scale-mode", f"{self.mode}-packed" if self.stride else self.mode,
            "--scale-colliders", str(self.colliders), "--scale-movers", str(self.movers),
            *(["--scale-static"] if self.declared else []),
            "--worker-threads", WORKERS[self.workers],
            "--auto-profile", str(PROFILE_FRAMES),
        ]


def parse_cell(name: str) -> Cell:
    match = re.fullmatch(
        r"(?P<mode>[a-z0-9-]+)-n(?P<n>\d+)-m(?P<m>\d+)-(?P<static>static|dynamic)"
        r"(?:-s(?P<s>[1-9]\d*))?-(?P<w>w0|wauto)",
        name,
    )
    if match is None or match["mode"] not in MODES:
        raise ValueError(f"not a cell name: {name}")
    cell = Cell(match["mode"], int(match["n"]), int(match["m"]), match["static"] == "static",
                match["w"], int(match["s"] or 0))
    if cell.mode == "response-bodies" and cell.declared:
        raise ValueError(f"{name}: every collider of a bodies cell is a body, none is static")
    if cell.movers > cell.colliders:
        raise ValueError(f"{name}: more movers than colliders")
    if cell.stride and (cell.mode != "response" or cell.stride != PACKED_STRIDE):
        raise ValueError(f"{name}: only response cells pack, at a stride of {PACKED_STRIDE}")
    if cell.stride and cell.stride * (cell.movers - 1) >= cell.colliders:
        raise ValueError(f"{name}: the stride places movers past the last collider")
    return cell


# The cadence-4 cells, each the twin of a cell a keep rule reads, and the cell
# whose first chunk changes class.
CADENCE_CELLS = (
    "events-all-cadence4-n1000-m1000-dynamic",
    "events-movers-cadence4-n100000-m10000-static",
    "response-cadence4-n100000-m10000-static",
)
CHUNK_CHANGE_CELL = f"{CHUNK_CHANGE_MODE}-n100000-m10000-static"


def grid() -> list[Cell]:
    """Every cell of the design's grid."""
    cells = []
    for colliders in COLLIDERS:
        movers = [colliders * share // 100 for share in SHARES]
        movers += list(EXTRA_MOVERS.get(colliders, ()))
        for count in movers:
            for declared in (False, True):
                for mode in GRID_MODES:
                    for workers in WORKERS:
                        cells.append(Cell(mode, colliders, count, declared, workers))
    for colliders, movers in PACKED:
        for workers in WORKERS:
            cells.append(Cell("response", colliders, movers, True, workers, PACKED_STRIDE))
    cells.extend(both_workers("response-sleep-n10000-m10000-dynamic",
                              "response-bodies-n10000-m1000-dynamic", *CADENCE_CELLS,
                              CHUNK_CHANGE_CELL))
    return cells


def both_workers(*bases: str) -> list[Cell]:
    return [parse_cell(f"{base}-{workers}") for base in bases for workers in WORKERS]


# The cells docs/perf/collider-scaling.md records. Keep rule 1's control is the
# response at 10,000 colliders with 10% moving; its cell is 100,000 with 10%
# moving, non-movers declared; rule 3's is 300,000 with 10,000 moving; rule 4's
# event cell is 1,000 colliders, all moving and listening. 10,000 colliders all
# listening scans the same L(L-1) pairs as 100,000 with only movers listening,
# so the table times the second.
SUBSETS = {
    "maintenance": [],
    "table": both_workers(
        "response-n10000-m1000-dynamic",
        "response-n100000-m10000-static",
        "response-n100000-m10000-dynamic",
        "response-n300000-m10000-static",
        "response-n300000-m10000-static-s10",
        "events-all-n1000-m1000-dynamic",
        "events-movers-n100000-m10000-static",
        "events-movers-n300000-m10000-static",
        "events-all-n100000-m10000-static",
    ),
    "control": both_workers("response-n10000-m1000-dynamic"),
    # The cells around the 1.0 ms soft target, for the largest awake-mover
    # count that reads under it.
    # The index build's keep rules 1 and 3 (the scans' own rows are master's
    # until a consumer converts).
    "build": both_workers(
        "events-movers-n100000-m10000-static",
        "events-movers-n300000-m10000-static",
    ),
    # Rule 3's cells, and beside them the same movers packed ten lattice
    # positions apart into the first third of the chunks (recorded, not a gate).
    "response-index": both_workers(
        "response-n100000-m10000-static",
        "response-n300000-m10000-static",
        "response-n300000-m10000-static-s10",
    ),
    # The detection's keep rules: rules 1 to 3 on the two movers-only cells,
    # and rule 5's all-listening cells.
    "detection-index": both_workers(
        "events-movers-n100000-m10000-static",
        "events-movers-n300000-m10000-static",
        "events-all-n1000-m1000-dynamic",
        "events-all-n100000-m10000-static",
    ),
    # Every collider declared static at once and nothing moving: the build
    # row reads the settling tier draining.
    "burst": both_workers(
        "events-movers-n100000-m0-static",
        "events-movers-n300000-m0-static",
    ),
    "supported": both_workers(
        "response-n100000-m0-static",
        "response-n100000-m1000-static",
        "response-n10000-m100-static",
        "events-movers-n100000-m1000-static",
        "events-movers-n10000-m100-static",
    ),
    "sleep": both_workers("response-sleep-n10000-m10000-dynamic"),
    # Each cadence-4 cell beside its twin, and the chunk that changes class.
    "cadence": both_workers(
        *(name for cell in CADENCE_CELLS for name in (cell.replace(CADENCE_SUFFIX, ""), cell)),
        CHUNK_CHANGE_CELL,
    ),
    # Every collider an opted-in body, beside the same count with no opt-in.
    "bodies": both_workers(
        "response-bodies-n10000-m1000-dynamic",
        "response-n10000-m1000-dynamic",
    ),
}


def parse_maintenance(log_text: str) -> dict:
    destroys = {}
    for match in MAINTENANCE_DESTROY_RE.finditer(log_text):
        count = int(match["count"])
        destroys[count] = {
            "ms": float(match["ms"]),
            "compactions": int(match["compactions"]),
            "records": int(match["records"]),
            "remaining": int(match["remaining"]),
        }
    candidate_matches = list(MAINTENANCE_CANDIDATES_RE.finditer(log_text))
    if sorted(destroys) != [400, 4000, 32000] or not candidate_matches:
        raise ValueError("maintenance probe is missing a destroy or candidate result line")
    match = candidate_matches[-1]
    capacities = [int(value) for value in match["capacities"].split(",")]
    candidates = {
        key: int(match[key])
        for key in ("solids", "workers", "slots", "candidate_size", "aggregate_bytes")
    }
    candidates["capacities"] = capacities
    if len(capacities) != candidates["slots"]:
        raise ValueError("maintenance candidate capacity count differs from slots")
    return {"destroy": destroys, "candidates": candidates}


def run_maintenance(
    output: Path, release: bool, build_dir: Path | None, repeats: int, timeout: int
) -> int:
    output.mkdir(parents=True, exist_ok=False)
    runs = []
    for round_index in range(1, repeats + 1):
        for worker_name, workers in WORKERS.items():
            command = [
                "fleet-run",
                *(["--release"] if release else ["--build-dir", str(build_dir)]),
                TARGET,
                "--scale-mode",
                "maintenance",
                "--worker-threads",
                workers,
            ]
            log_path = output / f"round-{round_index}-{worker_name}.log"
            try:
                with log_path.open("w") as log:
                    completed = subprocess.run(
                        platform_launch_argv(command),
                        stdout=log,
                        stderr=subprocess.STDOUT,
                        text=True,
                        timeout=timeout,
                    )
            except subprocess.TimeoutExpired as error:
                raise ValueError(f"maintenance probe timed out; inspect {log_path}") from error
            log_text = log_path.read_text()
            if completed.returncode != 0:
                raise ValueError(f"maintenance probe failed; inspect {log_path}")
            runs.append({
                "round": round_index,
                "workers": worker_name,
                **parse_maintenance(log_text),
            })
    revision = subprocess.run(
        ["git", "rev-parse", "--short=9", "HEAD"], capture_output=True, text=True, check=True
    ).stdout.strip()
    dirty = subprocess.run(
        ["git", "status", "--porcelain"], capture_output=True, text=True, check=True
    ).stdout.strip()
    payload = {
        "host": host_slug(),
        "build_type": "Release" if release else "Debug",
        "commit": revision + (" (dirty)" if dirty else ""),
        "runs": runs,
    }
    (output / "maintenance.json").write_text(json.dumps(payload, indent=2) + "\n")
    lines = [
        f"- Host: `{payload['host']}`",
        f"- Build type: {payload['build_type']}",
        f"- Commit: `{payload['commit']}`",
        "",
        "| Round | Workers | Count | ms | Compactions | Records | Remaining |",
        "|---:|---|---:|---:|---:|---:|---:|",
    ]
    for run in runs:
        for count, reading in run["destroy"].items():
            lines.append(
                f"| {run['round']} | {run['workers']} | {count} | {reading['ms']:.4f} | "
                f"{reading['compactions']} | {reading['records']} | {reading['remaining']} |"
            )
    lines += [
        "",
        "| Round | Workers | Slots | Candidate bytes | Aggregate bytes | Capacities |",
        "|---:|---|---:|---:|---:|---|",
    ]
    for run in runs:
        candidates = run["candidates"]
        lines.append(
            f"| {run['round']} | {run['workers']} | {candidates['slots']} | "
            f"{candidates['candidate_size']} | {candidates['aggregate_bytes']} | "
            f"{','.join(str(value) for value in candidates['capacities'])} |"
        )
    (output / "maintenance.md").write_text("\n".join(lines) + "\n")
    print(output / "maintenance.md")
    return 0


def scale_line(log_text: str) -> dict | None:
    """The last SCALE_STRESS line of a run log, parsed."""
    matches = list(LINE_RE.finditer(log_text))
    if not matches:
        return None
    match = matches[-1]
    line = {key: int(match[key]) for key in ("colliders", "movers", "touching", "resting")}
    line["hash"] = match["hash"]
    line["counters"] = {
        f"{system}.{kind}": int(value) for system, kind, value in COUNTER_RE.findall(
            match["counters"])
    }
    line["over_cap_ms"] = float(match["over_cap_ms"]) if match["over_cap_ms"] else None
    line["text"] = match[0]
    settled = SETTLED_RE.findall(log_text)
    line["settled_updates"] = int(settled[-1]) if settled else None
    totals = TOTALS_RE.findall(log_text)
    line["totals"] = None if not totals else {
        "updates": int(totals[-1][0]),
        **{f"{system}.{kind}": int(value)
           for system, kind, value in COUNTER_RE.findall(totals[-1][1])}}
    change = CHUNK_CHANGE_RE.findall(log_text)
    line["chunk_change"] = None if not change else {
        "update": int(change[-1][0]), "rows": int(change[-1][1]),
        "ms": float(change[-1][2]), "quiet_ms": float(change[-1][3])}
    bodies = BODIES_RE.findall(log_text)
    line["bodies"] = (
        dict(zip(("rows", "pairs", "hits", "repairs"), map(int, bodies[-1]))) if bodies else None
    )
    return line


def system_reading(report, name: str) -> dict | None:
    """One system's cost over a run: its own row and its `Name[c]` class rows
    summed, per dispatch of its own row, which runs every update. `worst` is the
    largest single dispatch. `class_calls` holds each class row's calls."""
    base = report.system_by_name(name)
    if base is None:
        return None
    classes = [(int(match["class"]), row) for row in report.systems
               if (match := CLASS_ROW_RE.fullmatch(row.name)) and match["name"] == name]
    if not classes or not base.calls:
        return {"avg_ms": base.avg_ms, "max_ms": base.max_ms, "calls": base.calls,
                "entities": base.entities, "class_calls": {}}
    rows = [base, *(row for _, row in classes)]
    return {"avg_ms": sum(row.total_ms for row in rows) / base.calls,
            "max_ms": max(row.max_ms for row in rows), "calls": base.calls,
            "entities": sum(row.entities for row in rows),
            "class_calls": {str(cls): row.calls for cls, row in classes}}


def without_system(text: str, system: str) -> str:
    """A SCALE_STRESS line with one system's counters taken out."""
    return re.sub(rf" {system}\.(?:rows|pairs)=\d+", "", text)


def read_baseline(paths: list[Path]) -> dict[str, list[str]]:
    """The recorded SCALE_STRESS lines of one or more summary tables, by cell."""
    lines: dict[str, list[str]] = {}
    for path in paths:
        for row in path.read_text().splitlines():
            match = BASELINE_RE.match(row)
            if match:
                lines.setdefault(match["cell"], []).append(match["line"])
    return lines


def classify_run(cell: Cell, log_text: str, report_path: Path | None) -> dict:
    """A run's verdict: measured, over-cap, or a ValueError."""
    result = run_result(log_text)
    if result != "CLEAN":
        raise ValueError(f"{cell.name}: ir-run reported RESULT={result or '(none)'}")
    line = scale_line(log_text)
    if line is not None and line["over_cap_ms"] is not None:
        return {"kind": "over-cap", "line": line}
    if report_path is None or not report_path.exists():
        raise ValueError(f"{cell.name}: no profile report and no over-cap marker")
    report = parse_report(report_path, cell.name)
    row = report.system_by_name(cell.counted_system)
    calls = row.calls if row is not None else 0
    if calls < MIN_CALLS:
        raise ValueError(
            f"{cell.name}: {cell.counted_system} ran {calls} calls (< {MIN_CALLS}) "
            "and the log has no over-cap marker")
    if line is None:
        raise ValueError(f"{cell.name}: the log has no SCALE_STRESS line")
    if line["colliders"] != cell.colliders or line["movers"] != cell.movers:
        raise ValueError(f"{cell.name}: the scene built {line['colliders']} colliders and "
                         f"{line['movers']} movers")
    if cell.mode == "response-sleep":
        before = SLEEP_BEFORE_RE.findall(log_text)
        if not before or int(before[-1][0]) == 0 or int(before[-1][1]) == 0:
            raise ValueError(f"{cell.name}: sleep control has no nonzero before row")
        response_rows = line["counters"].get("CollisionResponse.rows")
        build_rows = line["counters"].get("BuildColliderIndex.rows")
        if response_rows != 0 or build_rows != 0 or line["resting"] != cell.colliders:
            raise ValueError(
                f"{cell.name}: sleepers stayed in the awake tier "
                f"(response={response_rows}, build={build_rows}, resting={line['resting']})"
            )
    if cell.mode == "response-bodies":
        bodies = line["bodies"]
        if bodies is None or bodies["rows"] != cell.colliders or not (
            bodies["pairs"] and bodies["hits"]
        ):
            raise ValueError(f"{cell.name}: the bodies did not meet each other ({bodies})")
    elif line["bodies"] is not None and any(line["bodies"].values()):
        raise ValueError(
            f"{cell.name}: body contact work with no body opted in ({line['bodies']})")
    systems = {}
    for name in SYSTEMS:
        reading = system_reading(report, name)
        if reading is not None:
            systems[name] = reading
    if cell.twin is not None and not systems[cell.counted_system]["class_calls"]:
        raise ValueError(f"{cell.name}: no class ran: {cell.counted_system} has no class row")
    if cell.mode == CHUNK_CHANGE_MODE and line["chunk_change"] is None:
        raise ValueError(f"{cell.name}: the log has no SCALE_STRESS_CHUNK_CHANGE line")
    return {"kind": "measured", "line": line, "systems": systems}


def run_result(log_text: str) -> str | None:
    match = re.findall(r"ir-run: RESULT=([A-Z-]+)", log_text)
    return match[-1] if match else None


def refuse_spent_budget(name: str, log_text: str) -> None:
    """A spent dispatch budget frees over a budget period, which no retry waits out."""
    for line in log_text.splitlines():
        if BUDGET_MARK in line:
            raise ValueError(f"{name}: not retried, the host's quiet budget is spent: {line}")


def set_aside(directory: Path) -> None:
    """Keep a round that did not count beside the rounds that did, as `.rejected-<n>`."""
    index = 1
    while directory.with_name(f"{directory.name}.rejected-{index}").exists():
        index += 1
    shutil.move(str(directory), str(directory.with_name(f"{directory.name}.rejected-{index}")))


def run_cell(cell: Cell, directory: Path, runner_options: list[str]) -> dict:
    """One run of a cell through repeat_profile.py, retried on a busy host."""
    runner = Path(__file__).with_name("repeat_profile.py")
    allow_unsupported = False
    for attempt in range(RETRIES + 1):
        command = [sys.executable, str(runner), "--target", TARGET, "--repeats", "1",
                   "--output", str(directory), *runner_options,
                   *(["--allow-unsupported-gpu-frame"] if allow_unsupported else []),
                   "--", *cell.demo_args()]
        completed = subprocess.run(command)
        log_path = directory / "run-1.log"
        log_text = log_path.read_text() if log_path.exists() else ""
        report_path = directory / "run-1.txt"
        refuse_spent_budget(cell.name, log_text)
        retry = run_result(log_text) in RETRY_RESULTS
        if not retry:
            if completed.returncode == 0:
                return classify_run(cell, log_text, report_path)
            line = scale_line(log_text)
            if line is not None and line["over_cap_ms"] is not None:
                return classify_run(cell, log_text, None)
        if (not allow_unsupported and report_path.exists()
                and parse_report(report_path, cell.name).gpu_frame.supported is False):
            allow_unsupported = True
            retry = True
        if not retry or attempt == RETRIES:
            raise ValueError(f"{cell.name}: repeat_profile.py failed; inspect {log_path}")
        set_aside(directory)
        print(f"{cell.name}: retrying after {run_result(log_text) or 'GPU coverage'}",
              flush=True)
        if run_result(log_text) in RETRY_RESULTS:
            time.sleep(RETRY_WAIT_SECONDS)
    raise AssertionError("unreachable")


@dataclass(frozen=True)
class Rule4Cell:
    """A keep rule 4 cell: the row it reads, its demo arguments and its arms."""
    system: str
    demo_args: tuple[str, ...]
    arms: tuple[str, ...]


# The detection cell reads master twice, so its own noise stands beside the
# slice's ratio.
RULE4_CELLS = {
    "response": Rule4Cell(
        RESPONSE_SYSTEM,
        ("--response-stress", "--worker-threads", "-1", "--auto-profile", str(PROFILE_FRAMES)),
        ("master", "slice")),
    "detection": Rule4Cell(
        DETECTION_SYSTEM,
        tuple(parse_cell("events-all-n1000-m1000-dynamic-wauto").demo_args()),
        ("master", "slice", "master-2")),
}


def rule4_reading(values: list[float]) -> dict:
    """One arm of keep rule 4: every run's `Min(ms)` of the cell's row."""
    return {"runs": len(values), "mean_ms": statistics.mean(values)}


def rule4_verdict(master_values: list[float], slice_values: list[float]) -> dict:
    """The slice passes when its mean over master's is at or under RULE4_MAX_RATIO."""
    master = rule4_reading(master_values)
    slice_reading = rule4_reading(slice_values)
    ratio = slice_reading["mean_ms"] / master["mean_ms"]
    return {"master": master, "slice": slice_reading, "ratio": ratio,
            "passed": ratio <= RULE4_MAX_RATIO}


def run_rule4_arm(cell: Rule4Cell, name: str, build_dir: Path, directory: Path,
                  timeout: int, quiet_guard: bool = False) -> dict:
    """One run of a keep rule 4 cell from one arm's Release tree."""
    runner = Path(__file__).with_name("repeat_profile.py")
    for attempt in range(RETRIES + 1):
        command = [
            sys.executable, str(runner), "--target", TARGET, "--repeats", "1",
            "--output", str(directory), "--timeout", str(timeout),
            "--build-dir", str(build_dir), "--allow-unsupported-gpu-frame",
            *quiet_guard_options(quiet_guard), "--",
            *cell.demo_args,
        ]
        completed = subprocess.run(command)
        log_path = directory / "run-1.log"
        log_text = log_path.read_text() if log_path.exists() else ""
        refuse_spent_budget(f"rule4-{name}", log_text)
        result = run_result(log_text)
        if completed.returncode == 0 and result == "CLEAN":
            report = parse_report(directory / "run-1.txt", f"rule4-{name}")
            row = report.system_by_name(cell.system)
            build = report.system_by_name(BUILD_SYSTEM)
            if row is None or row.calls == 0:
                raise ValueError(f"rule4-{name}: {cell.system} row has no calls")
            if name == "slice" and (build is None or build.calls == 0):
                raise ValueError("rule4-slice: build row has no calls")
            manifest = json.loads((directory / "manifest.json").read_text())
            if manifest["build_type"] != "Release":
                raise ValueError(f"rule4-{name}: not a Release tree")
            return {
                "min_ms": row.min_ms,
                "total_per_call_ms": row.total_ms / row.calls,
                "build_ms": None if build is None else build.total_ms / build.calls,
                "binary_sha256": manifest["binary_sha256"],
                "commit": manifest["head"],
            }
        if result not in RETRY_RESULTS or attempt == RETRIES:
            raise ValueError(f"rule4-{name}: repeat_profile.py failed; inspect {log_path}")
        set_aside(directory)
        time.sleep(RETRY_WAIT_SECONDS)
    raise AssertionError("unreachable")


def write_rule4_summary(output: Path, host: str, cell: Rule4Cell, runs: list[dict]) -> dict:
    values = {arm: [run[arm]["min_ms"] for run in runs] for arm in cell.arms}
    verdict = rule4_verdict(values["master"], values["slice"])
    lines = [f"- Host: `{host}`", f"- Demo arguments: `{' '.join(cell.demo_args)}`"]
    lines += [f"- {arm}: commit `{runs[0][arm]['commit'][:9]}`, binary SHA-256 "
              f"`{runs[0][arm]['binary_sha256']}`" for arm in cell.arms]
    lines += [
        f"- A run's value is the {cell.system} row's `Min(ms)`; `Total(ms) / Calls` beside it.",
        "",
        "| Round | First arm | " + " | ".join(
            f"{arm} Min(ms) | {arm} Total / Calls | {arm} build Total / Calls"
            for arm in cell.arms) + " |",
        "|---:|---|" + "---:|" * (3 * len(cell.arms)),
    ]
    for run in runs:
        readings = []
        for arm in cell.arms:
            build = run[arm]["build_ms"]
            readings += [f"{run[arm]['min_ms']:.6f}", f"{run[arm]['total_per_call_ms']:.6f}",
                         "—" if build is None else f"{build:.6f}"]
        lines.append(f"| {run['round']} | {run['first']} | " + " | ".join(readings) + " |")
    lines.append("")
    for arm in cell.arms:
        total = statistics.mean(run[arm]["total_per_call_ms"] for run in runs)
        lines.append(f"{arm}: mean Min(ms) `{statistics.mean(values[arm])}`, mean Total / Calls "
                     f"`{total}` over {len(runs)} runs")
    lines.append(f"slice mean / master mean: `{verdict['ratio']:.3f}` "
                 f"(limit {RULE4_MAX_RATIO:.2f})")
    if "master-2" in values:
        verdict["master_ratio"] = (statistics.mean(values["master-2"])
                                   / statistics.mean(values["master"]))
        lines.append(f"master-2 mean / master mean: `{verdict['master_ratio']:.3f}` (recorded)")
    lines.append(
        f"Verdict: `{'PASS' if verdict['passed'] else 'FAIL'}`"
        + ("" if len(runs) >= RULE4_ROUNDS else f" (partial: {len(runs)}/{RULE4_ROUNDS} rounds)"))
    (output / "rule4.md").write_text("\n".join(lines) + "\n")
    payload = {"host": host, "system": cell.system, "runs": runs, "verdict": verdict}
    (output / "rule4.json").write_text(json.dumps(payload, indent=2) + "\n")
    return verdict


def run_rule4(cell: Rule4Cell, output: Path, master_build: Path, slice_build: Path,
              timeout: int, quiet_guard: bool = False) -> int:
    output.mkdir(parents=True, exist_ok=False)
    host = host_slug()
    runs = []
    verdict = None
    for round_index in range(1, RULE4_ROUNDS + 1):
        order = cell.arms if round_index % 2 else cell.arms[::-1]
        result = {"round": round_index, "first": order[0]}
        for arm in order:
            build_dir = slice_build if arm == "slice" else master_build
            directory = output / f"round-{round_index}" / arm
            result[arm] = run_rule4_arm(cell, arm, build_dir, directory, timeout,
                                        quiet_guard)
        runs.append(result)
        verdict = write_rule4_summary(output, host, cell, runs)
    print(output / "rule4.md")
    return 0 if verdict["passed"] else 2


def summarize_cell(cell: Cell, runs: list[dict]) -> dict:
    over_cap = [run for run in runs if run["kind"] == "over-cap"]
    if over_cap:
        line = over_cap[0]["line"]
        return {"cell": cell.name, "kind": "over-cap", "line": line["text"],
                "over_cap_ms": line["over_cap_ms"], "counters": line["counters"],
                "touching": line["touching"]}
    lines = sorted({run["line"]["text"] for run in runs})
    systems = {}
    for name in SYSTEMS:
        rows = [run["systems"][name] for run in runs if name in run["systems"]]
        if len(rows) != len(runs):
            continue
        means = [row["avg_ms"] for row in rows]
        bound = upper_bound_95(means)
        systems[name] = {
            "mean_ms": statistics.mean(means), "min_ms": min(means), "max_ms": max(means),
            "upper_bound_95_ms": bound, "worst_dispatch_ms": max(row["max_ms"] for row in rows),
            "calls": statistics.mean(row["calls"] for row in rows),
            "entities_per_call": statistics.mean(
                row["entities"] / row["calls"] for row in rows),
            "class_calls": rows[0].get("class_calls", {}),
        }
    settled = [run["line"]["settled_updates"] for run in runs
               if run["line"]["settled_updates"] is not None]
    return {"cell": cell.name, "kind": "measured", "runs": len(runs), "lines": lines,
            "counters": runs[0]["line"]["counters"], "touching": runs[0]["line"]["touching"],
            "settled_updates": max(settled) if settled else None, "systems": systems,
            "totals": runs[0]["line"].get("totals"),
            "chunk_changes": [run["line"]["chunk_change"] for run in runs
                              if run["line"].get("chunk_change")]}


def rule1_verdict(cell: Cell, summary: dict) -> str:
    """Keep rule 1 read on one cell: rows at most the movers plus the listeners
    touched, and pairs at most 64 times the movers (the design's placeholder)."""
    counters = summary["counters"]
    rows = counters.get(f"{cell.counted_system}.rows")
    pairs = counters.get(f"{cell.counted_system}.pairs")
    if rows is None or pairs is None:
        return "no counters"
    touched = summary.get("touching", 0) if cell.scene != "response" else 0
    row_bound = cell.movers + touched
    pair_bound = 64 * cell.movers
    fails = []
    if rows > row_bound:
        fails.append(f"rows={rows} > {row_bound}")
    if pairs > pair_bound:
        fails.append(f"pairs={pairs} > {pair_bound}")
    return "fails: " + ", ".join(fails) if fails else "passes"


def build_rule1_verdict(cell: Cell, summary: dict) -> str:
    """Keep rule 1 for the index build: rows at most the movers plus the rows
    still settling at the summary tick (none once the line reports them
    settled), and pairs at most 64 times the movers."""
    counters = summary["counters"]
    rows = counters.get(f"{BUILD_SYSTEM}.rows")
    pairs = counters.get(f"{BUILD_SYSTEM}.pairs")
    if rows is None or pairs is None:
        return "no counters"
    settled = summary.get("settled_updates")
    if cell.declared and settled is None:
        return "no settled line: the settling rows at the summary tick are unknown"
    fails = []
    if rows > cell.movers:
        fails.append(f"rows={rows} > {cell.movers}")
    if pairs > 64 * cell.movers:
        fails.append(f"pairs={pairs} > {64 * cell.movers}")
    return "fails: " + ", ".join(fails) if fails else f"passes (rows={rows}, pairs={pairs})"


def build_rule3_verdicts(cells: list[Cell], summaries: dict[str, dict]) -> list[str]:
    """Keep rule 3 for the index build: at 300,000 colliders with 10,000
    moving, the wauto upper bound within 1.25 times rule 2's reading, the
    100,000-collider cell with 10,000 moving of the same mode, whatever that
    reading is. A cell with no movers times only the settling burst, which
    rule 3 does not judge."""
    lines = []
    for cell in cells:
        if cell.colliders != 300_000 or cell.movers != 10_000 or cell.workers != "wauto" \
                or not cell.declared:
            continue
        reference = Cell(cell.mode, 100_000, 10_000, True, "wauto")
        big = summaries.get(cell.name, {}).get("systems", {}).get(BUILD_SYSTEM)
        small = summaries.get(reference.name, {}).get("systems", {}).get(BUILD_SYSTEM)
        if not big or not small or big["upper_bound_95_ms"] is None \
                or small["upper_bound_95_ms"] is None:
            continue
        ratio = big["upper_bound_95_ms"] / small["upper_bound_95_ms"]
        verdict = "passes" if ratio <= 1.25 else "fails"
        lines.append(f"| Keep rule 3, {BUILD_SYSTEM} upper bound against {reference.base} "
                     f"| {cell.base} | {big['upper_bound_95_ms']:.4f} / "
                     f"{small['upper_bound_95_ms']:.4f} ms = {ratio:.2f}, {verdict} |")
    return lines


def response_rule3_verdicts(cells: list[Cell], summaries: dict[str, dict]) -> list[str]:
    """Keep rule 3 for the indexed response: 300,000 colliders with 10,000
    movers must stay within 1.25 times the 100,000-collider rule-2 reading."""
    lines = []
    for cell in cells:
        if cell.mode != "response" or cell.colliders != 300_000 \
                or cell.movers != 10_000 or cell.workers != "wauto" or not cell.declared:
            continue
        reference = Cell("response", 100_000, 10_000, True, "wauto")
        big = summaries.get(cell.name, {}).get("systems", {}).get(RESPONSE_SYSTEM)
        small = summaries.get(reference.name, {}).get("systems", {}).get(RESPONSE_SYSTEM)
        if not big or not small or big["upper_bound_95_ms"] is None \
                or small["upper_bound_95_ms"] is None:
            continue
        ratio = big["upper_bound_95_ms"] / small["upper_bound_95_ms"]
        if cell.stride:
            label = f"Packed cell (recorded, not a gate), {RESPONSE_SYSTEM} upper bound"
            verdict = "recorded"
        else:
            label = f"Keep rule 3, {RESPONSE_SYSTEM} upper bound"
            verdict = "passes" if ratio <= 1.25 else "fails"
        lines.append(f"| {label} against {reference.base} "
                     f"| {cell.base} | {big['upper_bound_95_ms']:.4f} / "
                     f"{small['upper_bound_95_ms']:.4f} ms = {ratio:.2f}, {verdict} |")
    return lines


def detection_rule3_verdicts(cells: list[Cell], summaries: dict[str, dict]) -> list[str]:
    """Keep rule 3 for the detection and the dispatch: their rows at 300,000
    colliders with 10,000 movers, only movers listening, within 1.25 times the
    100,000-collider rule-2 reading."""
    lines = []
    for cell in cells:
        if cell.mode != "events-movers" or cell.colliders != 300_000 \
                or cell.movers != 10_000 or cell.workers != "wauto" or not cell.declared:
            continue
        reference = Cell(cell.mode, 100_000, 10_000, True, "wauto")
        for system in (DETECTION_SYSTEM, DISPATCH_SYSTEM):
            big = summaries.get(cell.name, {}).get("systems", {}).get(system)
            small = summaries.get(reference.name, {}).get("systems", {}).get(system)
            if not big or not small or big["upper_bound_95_ms"] is None \
                    or not small["upper_bound_95_ms"]:
                continue
            ratio = big["upper_bound_95_ms"] / small["upper_bound_95_ms"]
            verdict = "passes" if ratio <= 1.25 else "fails"
            lines.append(f"| Keep rule 3, {system} upper bound against {reference.base} "
                         f"| {cell.base} | {big['upper_bound_95_ms']:.4f} / "
                         f"{small['upper_bound_95_ms']:.4f} ms = {ratio:.2f}, {verdict} |")
    return lines


def without_contacts(text: str) -> str:
    """A SCALE_STRESS line with its touching count and contact hash taken out."""
    return re.sub(r" (?:touching=\d+|hash=[0-9a-f]+)", "", text)


def baseline_verdicts(cells: list[Cell], summaries: dict[str, dict],
                      baseline: dict[str, list[str]]) -> list[str]:
    """Keep rule 5 against the previous slice: each line equal to the recorded
    one once the counters of the build and of the cell's converted system are
    taken out. Where only movers listen, `touching=` and `hash=` may move: a
    mover now meets colliders that do not listen."""
    lines = []
    for cell in cells:
        summary = summaries.get(cell.name)
        recorded = baseline.get(cell.name)
        if summary is None or recorded is None:
            continue
        texts = [summary["line"]] if summary["kind"] == "over-cap" else summary["lines"]
        ignored = (BUILD_SYSTEM, cell.counted_system)
        stripped = texts
        expected = recorded
        for system in ignored:
            stripped = [without_system(text, system) for text in stripped]
            expected = [without_system(text, system) for text in expected]
        stripped = {text.split(" over_cap")[0] for text in stripped}
        expected = {text.split(" over_cap")[0] for text in expected}
        if stripped == expected:
            value = "identical apart from converted counters"
        elif cell.mode == "events-movers" \
                and set(map(without_contacts, stripped)) == set(map(without_contacts, expected)):
            value = "only touching= and hash= moved, as rule 5 allows where only movers listen"
        else:
            value = "DIFFERS"
        lines.append(f"| SCALE_STRESS line against the baseline | {cell.name} | {value} |")
    return lines


def cadence_verdicts(cells: list[Cell], summaries: dict[str, dict]) -> list[str]:
    """A cadence-4 cell beside its twin: the calls of each class row and the
    summed counters, which are exact, and each system's mean cost an update.
    About a quarter is the target for the calls and the mover visits. The times
    are recorded with no pass mark; their noise is the table's run min-max."""
    lines = []
    for cell in cells:
        summary = summaries.get(cell.name)
        if summary is None or summary["kind"] != "measured":
            continue
        for change in summary.get("chunk_changes", ()):
            lines.append(f"| One chunk's class change, ASSIGN_CADENCE_CLASS and its flush "
                         f"| {cell.name} | {change['rows']} rows in update {change['update']}: "
                         f"{change['ms']:.4f} ms, {change['quiet_ms']:.4f} ms with no change |")
        if cell.twin is None:
            continue
        for name, row in summary["systems"].items():
            for cls, calls in sorted(row["class_calls"].items()):
                lines.append(f"| {name}[{cls}] calls against {CADENCE} updates a call "
                             f"| {cell.name} | {calls} of {row['calls']:.0f} |")
        twin = summaries.get(cell.twin.name)
        if twin is None or twin["kind"] != "measured":
            continue
        if summary["totals"] and twin["totals"]:
            for counter, value in summary["totals"].items():
                if counter != "updates":
                    lines.append(f"| {counter} over {summary['totals']['updates']} updates "
                                 f"against {cell.twin.name} | {cell.name} "
                                 f"| {value} / {twin['totals'][counter]} |")
        for name in (DETECTION_SYSTEM, RESPONSE_SYSTEM, BUILD_SYSTEM):
            slow, fast = summary["systems"].get(name), twin["systems"].get(name)
            if slow and fast and fast["mean_ms"]:
                lines.append(f"| {name} an update against {cell.twin.name} | {cell.name} "
                             f"| {slow['mean_ms']:.4f} / {fast['mean_ms']:.4f} ms = "
                             f"{slow['mean_ms'] / fast['mean_ms']:.3f} |")
    return lines


SOFT_TARGET_MS = 1.0


def derived_readings(cells: list[Cell], summaries: dict[str, dict],
                     baseline: dict[str, list[str]] | None = None) -> list[str]:
    """The design's "reading on master" rows, the worker comparison and the
    keep-rule readings."""
    lines = ["| Reading | Cell | Value |", "|---|---|---|"]
    by_name = {cell.name: cell for cell in cells}
    for cell in cells:
        if cell.workers != "w0":
            continue
        serial = summaries.get(cell.name)
        parallel = summaries.get(f"{cell.base}-wauto")
        if not serial or not parallel:
            continue
        if serial["kind"] == parallel["kind"] == "measured":
            for system in ("CollisionResponse", "Velocity3D"):
                if system in serial["systems"] and system in parallel["systems"]:
                    ratio = (serial["systems"][system]["mean_ms"]
                             / parallel["systems"][system]["mean_ms"])
                    lines.append(f"| Speedup S, {system} Avg(ms) w0 / wauto | {cell.base} "
                                 f"| {ratio:.2f} |")
            same = serial["lines"] == parallel["lines"]
            value = "identical" if same else "DIFFERS"
        elif serial["kind"] == parallel["kind"] == "over-cap":
            same = serial["line"].split(" over_cap")[0] == parallel["line"].split(" over_cap")[0]
            value = ("identical at the first update" if same
                     else "DIFFERS at the first update")
        else:
            over = serial if serial["kind"] == "over-cap" else parallel
            value = (f"not comparable: one setting is over the cap at its first update "
                     f"({over['over_cap_ms']} ms), the other prints at tick 100")
        lines.append(f"| SCALE_STRESS line, w0 against wauto | {cell.base} | {value} |")
    supported: dict[str, Cell] = {}
    for name, summary in summaries.items():
        cell = by_name[name]
        if summary["kind"] == "measured":
            velocity = summary["systems"].get("Velocity3D")
            if velocity and velocity["entities_per_call"] >= 1000:
                per_row = velocity["mean_ms"] / velocity["entities_per_call"] * 1e6
                lines.append(f"| Row floor, Velocity3D Avg(ms) / (Entities / Calls) "
                             f"| {cell.name} | {per_row:.2f} ns a row |")
            if cell.declared and velocity and cell.workers == "wauto":
                lines.append(f"| Velocity3D Entities / Calls against the movers ({cell.movers}) "
                             f"| {cell.base} | {velocity['entities_per_call']:.1f} |")
                propagate = summary["systems"].get("PropagateTransform")
                if propagate:
                    lines.append(f"| PropagateTransform Entities / Calls | {cell.base} "
                                 f"| {propagate['entities_per_call']:.1f} |")
            counted = summary["systems"].get(cell.counted_system)
            if counted and cell.workers == "wauto" and counted["upper_bound_95_ms"] is not None:
                bound = counted["upper_bound_95_ms"]
                side = "under" if bound <= SOFT_TARGET_MS else "over"
                lines.append(f"| {cell.counted_system} upper bound against the "
                             f"{SOFT_TARGET_MS} ms soft target | {cell.base} "
                             f"| {bound:.4f} ms, {side} |")
                best = supported.get(cell.mode)
                if bound <= SOFT_TARGET_MS and (best is None or cell.movers > best.movers):
                    supported[cell.mode] = cell
        if cell.workers == "wauto":
            lines.append(f"| Keep rule 1, {cell.counted_system} | {cell.base} "
                         f"| {rule1_verdict(cell, summary)} |")
            lines.append(f"| Keep rule 1, {BUILD_SYSTEM} | {cell.base} "
                         f"| {build_rule1_verdict(cell, summary)} |")
        build = summary.get("systems", {}).get(BUILD_SYSTEM) if summary["kind"] == "measured" \
            else None
        if build is not None:
            if build["upper_bound_95_ms"] is not None and cell.workers == "wauto":
                side = "under" if build["upper_bound_95_ms"] <= SOFT_TARGET_MS else "over"
                lines.append(f"| {BUILD_SYSTEM} upper bound against the {SOFT_TARGET_MS} ms "
                             f"soft target | {cell.base} | {build['upper_bound_95_ms']:.4f} ms, "
                             f"{side} |")
            if cell.declared:
                lines.append(f"| Burst: {BUILD_SYSTEM} worst dispatch, updates until no row "
                             f"settles | {cell.name} | {build['worst_dispatch_ms']:.3f} ms, "
                             f"{summary.get('settled_updates')} |")
    for mode, cell in sorted(supported.items()):
        lines.append(f"| Largest {mode} cell under {SOFT_TARGET_MS} ms | {cell.base} "
                     f"| {cell.movers} awake movers |")
    lines += build_rule3_verdicts(cells, summaries)
    lines += response_rule3_verdicts(cells, summaries)
    lines += detection_rule3_verdicts(cells, summaries)
    lines += cadence_verdicts(cells, summaries)
    if baseline:
        lines += baseline_verdicts(cells, summaries, baseline)
    return lines


def write_summary(output: Path, cells: list[Cell], summaries: dict[str, dict],
                  header: dict, baseline: dict[str, list[str]] | None = None) -> None:
    lines = [f"- Host: `{header['host']}`", f"- Build type: {header['build_type']}",
             f"- Commit: `{header['commit']}`", f"- Profile frames: {PROFILE_FRAMES}; "
             f"a cell counts at {MIN_CALLS} calls of its system", ""]
    lines += ["| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound "
              "| Worst dispatch ms | Calls | Entities / Calls |",
              "|---|---|---:|---:|---:|---:|---:|---:|---:|"]
    for cell in cells:
        summary = summaries.get(cell.name)
        if summary is None or summary["kind"] != "measured":
            continue
        for name, row in summary["systems"].items():
            bound = row["upper_bound_95_ms"]
            lines.append(
                f"| {cell.name} | {name} | {summary['runs']} | {row['mean_ms']:.4f} "
                f"| {row['min_ms']:.4f}–{row['max_ms']:.4f} "
                f"| {'n/a' if bound is None else f'{bound:.4f}'} | {row['worst_dispatch_ms']:.3f} "
                f"| {row['calls']:.0f} | {row['entities_per_call']:.1f} |")
    lines += ["", "| Cell | SCALE_STRESS line |", "|---|---|"]
    for cell in cells:
        summary = summaries.get(cell.name)
        if summary is None:
            continue
        texts = [summary["line"]] if summary["kind"] == "over-cap" else summary["lines"]
        for text in texts:
            lines.append(f"| {cell.name} | `{text}` |")
    lines += ["", *derived_readings(cells, summaries, baseline)]
    (output / "summary.md").write_text("\n".join(lines) + "\n")
    (output / "summary.json").write_text(
        json.dumps({"header": header, "cells": summaries}, indent=2) + "\n")


def host_slug() -> str:
    completed = subprocess.run(["ir-host-probe", "--slug"], capture_output=True, text=True)
    return completed.stdout.strip() or "unknown"


def resummarize(output: Path, baseline: dict[str, list[str]] | None = None) -> None:
    """Rebuild summary.md and summary.json from the runs an earlier pass kept."""
    cells = [parse_cell(name) for name in json.loads((output / "cells.json").read_text())["cells"]]
    header = json.loads((output / "summary.json").read_text())["header"]
    summaries = {}
    for cell in cells:
        rounds = sorted(
            (path for path in (output / cell.name).glob("round-*")
             if re.fullmatch(r"round-\d+", path.name)),
            key=lambda path: int(path.name.split("-")[1]))
        runs = [classify_run(cell, (path / "run-1.log").read_text(), path / "run-1.txt")
                for path in rounds]
        if runs:
            summaries[cell.name] = summarize_cell(cell, runs)
    write_summary(output, cells, summaries, header, baseline)


def record_build(header: dict, manifest: dict, name: str) -> None:
    """Every run measures one Release binary; the header names it and its commit."""
    if manifest["build_type"] != "Release":
        raise ValueError(f"{name}: not a Release tree")
    if header["binary_sha256"] not in (None, manifest["binary_sha256"]):
        raise ValueError(f"{name}: ran a different binary from the earlier runs")
    header["build_type"] = manifest["build_type"]
    header["binary_sha256"] = manifest["binary_sha256"]
    header["commit"] = manifest["head"][:9] + (" (dirty)" if manifest["changes"].strip() else "")


def resumed_cells(output: Path) -> list[Cell]:
    return [parse_cell(name) for name in json.loads((output / "cells.json").read_text())["cells"]]


def kept_run(cell: Cell, directory: Path) -> dict | None:
    """A round an earlier pass finished, or None after setting aside one it did not."""
    if not directory.exists():
        return None
    try:
        return classify_run(cell, (directory / "run-1.log").read_text(),
                            directory / "run-1.txt")
    except (OSError, ValueError):
        set_aside(directory)
        return None


def selected_cells(subset: str, names: list[str]) -> list[Cell]:
    if names:
        return [parse_cell(name) for name in names]
    return list(SUBSETS[subset])


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    add_quiet_guard_argument(parser)
    build = parser.add_mutually_exclusive_group()
    build.add_argument("--release", action="store_true", help="the worktree's build-release")
    build.add_argument("--build-dir", type=Path, help="an explicit release tree")
    parser.add_argument("--rule4-master-build-dir", type=Path,
                        help="run keep rule 4's alternating rounds against this master tree")
    parser.add_argument("--rule4-cell", choices=RULE4_CELLS, default="response",
                        help="the keep rule 4 cell --rule4-master-build-dir runs")
    parser.add_argument("--subset", choices=SUBSETS, default="table")
    parser.add_argument("--cell", action="append", default=[],
                        help="a cell name, repeatable; replaces --subset")
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--timeout", type=int, default=600, help="fleet-run seconds per run")
    parser.add_argument("--list", action="store_true", help="print the full grid and exit")
    parser.add_argument("--resume", action="store_true",
                        help="continue --output's cells, keeping every round it finished")
    parser.add_argument("--resummarize", action="store_true",
                        help="rebuild --output's summary from its kept runs; runs nothing")
    parser.add_argument("--baseline", type=Path, action="append", default=[],
                        help="a recorded summary table whose SCALE_STRESS lines rule 5 compares "
                             "against, apart from converted counters; repeatable")
    return parser


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.rule4_master_build_dir is not None and (args.build_dir is None or args.release):
        parser.error("--rule4-master-build-dir requires --build-dir for the slice tree")
    if not args.release and args.build_dir is None and not args.list and not args.resummarize:
        parser.error("one of --release or --build-dir is required")
    if args.repeats < 2:
        parser.error("the upper bound needs at least two repeats")
    if args.subset == "maintenance" and (args.cell or args.resume or args.resummarize):
        parser.error("the maintenance subset does not accept --cell, --resume, or --resummarize")
    return args


def main() -> int:
    parser = build_parser()
    args = parse_args()
    if args.rule4_master_build_dir is not None:
        return run_rule4(
            RULE4_CELLS[args.rule4_cell],
            args.output.resolve(),
            args.rule4_master_build_dir.resolve(),
            args.build_dir.resolve(),
            args.timeout,
            args.quiet_guard,
        )
    if args.subset == "maintenance":
        try:
            return run_maintenance(
                args.output.resolve(),
                args.release,
                None if args.build_dir is None else args.build_dir.resolve(),
                args.repeats,
                args.timeout,
            )
        except (OSError, ValueError) as error:
            parser.error(str(error))
    baseline = read_baseline(args.baseline) if args.baseline else None
    if args.list:
        print("\n".join(cell.name for cell in grid()))
        return 0
    if args.resummarize:
        resummarize(args.output.resolve(), baseline)
        print(args.output.resolve() / "summary.md")
        return 0
    output = args.output.resolve()
    try:
        cells = (resumed_cells(output) if args.resume
                 else selected_cells(args.subset, args.cell))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    output.mkdir(parents=True, exist_ok=args.resume)
    runner_options = ["--timeout", str(args.timeout),
                      *(["--release"] if args.release else []),
                      *(["--build-dir", str(args.build_dir.resolve())] if args.build_dir else []),
                      *quiet_guard_options(args.quiet_guard)]
    header = {"host": host_slug(), "build_type": None, "commit": None, "binary_sha256": None}
    (output / "cells.json").write_text(json.dumps(
        {"cells": [cell.name for cell in cells], "repeats": args.repeats,
         "order": "forward on odd rounds; reverse on even rounds"}, indent=2) + "\n")
    runs: dict[str, list[dict]] = {cell.name: [] for cell in cells}
    for round_index in range(1, args.repeats + 1):
        order = cells if round_index % 2 else list(reversed(cells))
        for cell in order:
            if any(run["kind"] == "over-cap" for run in runs[cell.name]):
                continue
            directory = output / cell.name / f"round-{round_index}"
            kept = kept_run(cell, directory) if args.resume else None
            if kept is None:
                print(f"round {round_index}/{args.repeats}: {cell.name}", flush=True)
                kept = run_cell(cell, directory, runner_options)
            runs[cell.name].append(kept)
            record_build(header, json.loads((directory / "manifest.json").read_text()),
                         cell.name)
        summaries = {cell.name: summarize_cell(cell, runs[cell.name]) for cell in cells
                     if runs[cell.name]}
        write_summary(output, cells, summaries, header, baseline)
    print(output / "summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
