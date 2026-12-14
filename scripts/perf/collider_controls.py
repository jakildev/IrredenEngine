#!/usr/bin/env python3
"""Collider scaling controls: master's two collision scans across the scale scene.

Runs a named subset of IRCollisionOverlapDemo's scale-scene grid through
repeat_profile.py, one run per cell per round, forward on odd rounds and reverse
on even rounds. Each run is a release `--auto-profile` window under the benchmark
lease; the scene runs one UPDATE per rendered frame. Run it bare, not
inside an outer `ir-acquire benchmark` hold, so every run takes its own guarded
quiet window.

A cell counts only when its counted system's row reaches MIN_CALLS calls and
the log carries the scene's SCALE_STRESS line. A cell whose line carries the
over-cap marker is recorded once, with its `pairs=`, and not repeated. A cell
with no report, no marker and too few calls is an error. Each system row gets
the mean, min and max of `Avg(ms)` over the runs and its one-sided 95% upper
bound (`upper_bound_95`); `Entities` is a run total, read over `Calls`.

The design is docs/design/collision-broad-phase.md, "The measurement slice".
"""

import argparse
import json
import re
import shutil
import statistics
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path

from compare_perf_runs import parse_report
from repeat_profile import upper_bound_95

TARGET = "IRCollisionOverlapDemo"
PROFILE_FRAMES = 600
MIN_CALLS = 300
SYSTEMS = (
    "Velocity3D", "PropagateTransform", "CollisionNotePlatform", "DispatchLuaOverlap",
    "CollisionResponse",
)
MODES = ("events-all", "events-movers", "response")
COLLIDERS = (1_000, 10_000, 100_000, 300_000)
# Moving share in percent; 300,000 colliders also take 10,000 movers (3.3%).
SHARES = (0, 1, 10, 100)
EXTRA_MOVERS = {300_000: (10_000,)}
WORKERS = {"w0": "0", "wauto": "-1"}
# ir-run verdicts of a busy host, not of the run: the round is retried.
RETRY_RESULTS = ("HOST-NOT-QUIET", "LOCK-FAILED", "CONTAMINATED")
RETRIES = 6
RETRY_WAIT_SECONDS = 60

LINE_RE = re.compile(
    r"SCALE_STRESS colliders=(?P<colliders>\d+) movers=(?P<movers>\d+) "
    r"touching=(?P<touching>\d+) resting=(?P<resting>\d+) hash=(?P<hash>[0-9a-f]+)"
    r"(?P<counters>(?: \w+\.(?:rows|pairs)=\d+)*)"
    r"(?: over_cap ms=(?P<over_cap_ms>[0-9.]+))?"
)
COUNTER_RE = re.compile(r"(\w+)\.(rows|pairs)=(\d+)")


@dataclass(frozen=True)
class Cell:
    mode: str
    colliders: int
    movers: int
    declared: bool
    workers: str

    @property
    def name(self) -> str:
        static = "static" if self.declared else "dynamic"
        return f"{self.mode}-n{self.colliders}-m{self.movers}-{static}-{self.workers}"

    @property
    def base(self) -> str:
        """The name without its worker setting."""
        return self.name.rsplit("-", 1)[0]

    @property
    def counted_system(self) -> str:
        return "CollisionResponse" if self.mode == "response" else "CollisionNotePlatform"

    def demo_args(self) -> list[str]:
        return [
            "--scale-stress", "--scale-mode", self.mode,
            "--scale-colliders", str(self.colliders), "--scale-movers", str(self.movers),
            *(["--scale-static"] if self.declared else []),
            "--worker-threads", WORKERS[self.workers],
            "--auto-profile", str(PROFILE_FRAMES),
        ]


def parse_cell(name: str) -> Cell:
    match = re.fullmatch(
        r"(?P<mode>[a-z-]+)-n(?P<n>\d+)-m(?P<m>\d+)-(?P<static>static|dynamic)-(?P<w>w0|wauto)",
        name,
    )
    if match is None or match["mode"] not in MODES:
        raise ValueError(f"not a cell name: {name}")
    cell = Cell(match["mode"], int(match["n"]), int(match["m"]), match["static"] == "static",
                match["w"])
    if cell.movers > cell.colliders:
        raise ValueError(f"{name}: more movers than colliders")
    return cell


def grid() -> list[Cell]:
    """Every cell of the design's grid."""
    cells = []
    for colliders in COLLIDERS:
        movers = [colliders * share // 100 for share in SHARES]
        movers += list(EXTRA_MOVERS.get(colliders, ()))
        for count in movers:
            for declared in (False, True):
                for mode in MODES:
                    for workers in WORKERS:
                        cells.append(Cell(mode, colliders, count, declared, workers))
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
    "table": both_workers(
        "response-n10000-m1000-dynamic",
        "response-n100000-m10000-static",
        "response-n100000-m10000-dynamic",
        "response-n300000-m10000-static",
        "events-all-n1000-m1000-dynamic",
        "events-movers-n100000-m10000-static",
        "events-movers-n300000-m10000-static",
        "events-all-n100000-m10000-static",
    ),
    "control": both_workers("response-n10000-m1000-dynamic"),
}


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
    return line


def classify_run(cell: Cell, log_text: str, report_path: Path | None) -> dict:
    """A run's verdict: measured, over-cap, or a ValueError."""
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
    systems = {}
    for name in SYSTEMS:
        system = report.system_by_name(name)
        if system is not None:
            systems[name] = {"avg_ms": system.avg_ms, "max_ms": system.max_ms,
                             "calls": system.calls, "entities": system.entities}
    return {"kind": "measured", "line": line, "systems": systems}


def run_result(log_text: str) -> str | None:
    match = re.findall(r"ir-run: RESULT=([A-Z-]+)", log_text)
    return match[-1] if match else None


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
        if completed.returncode == 0:
            return classify_run(cell, log_text, report_path)
        line = scale_line(log_text)
        if line is not None and line["over_cap_ms"] is not None:
            return classify_run(cell, log_text, None)
        rejected = directory.with_name(f"{directory.name}.rejected-{attempt + 1}")
        retry = run_result(log_text) in RETRY_RESULTS
        if (not allow_unsupported and report_path.exists()
                and parse_report(report_path, cell.name).gpu_frame.supported is False):
            allow_unsupported = True
            retry = True
        if not retry or attempt == RETRIES:
            raise ValueError(f"{cell.name}: repeat_profile.py failed; inspect {log_path}")
        shutil.move(str(directory), str(rejected))
        print(f"{cell.name}: retrying after {run_result(log_text) or 'GPU coverage'}",
              flush=True)
        if run_result(log_text) in RETRY_RESULTS:
            time.sleep(RETRY_WAIT_SECONDS)
    raise AssertionError("unreachable")


def summarize_cell(cell: Cell, runs: list[dict]) -> dict:
    over_cap = [run for run in runs if run["kind"] == "over-cap"]
    if over_cap:
        line = over_cap[0]["line"]
        return {"cell": cell.name, "kind": "over-cap", "line": line["text"],
                "over_cap_ms": line["over_cap_ms"], "counters": line["counters"]}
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
        }
    return {"cell": cell.name, "kind": "measured", "runs": len(runs), "lines": lines,
            "counters": runs[0]["line"]["counters"], "touching": runs[0]["line"]["touching"],
            "systems": systems}


def rule1_verdict(cell: Cell, summary: dict) -> str:
    """Keep rule 1 read on one cell: rows at most the movers plus the listeners
    touched, and pairs at most 64 times the movers (the design's placeholder)."""
    counters = summary["counters"]
    rows = counters.get(f"{cell.counted_system}.rows")
    pairs = counters.get(f"{cell.counted_system}.pairs")
    if rows is None or pairs is None:
        return "no counters"
    touched = summary.get("touching", 0) if cell.mode != "response" else 0
    row_bound = cell.movers + touched
    pair_bound = 64 * cell.movers
    fails = []
    if rows > row_bound:
        fails.append(f"rows={rows} > {row_bound}")
    if pairs > pair_bound:
        fails.append(f"pairs={pairs} > {pair_bound}")
    return "fails: " + ", ".join(fails) if fails else "passes"


def derived_readings(cells: list[Cell], summaries: dict[str, dict]) -> list[str]:
    """The design's three "reading on master" rows and the worker comparison."""
    lines = ["| Reading | Cell | Value |", "|---|---|---|"]
    by_name = {cell.name: cell for cell in cells}
    for cell in cells:
        if cell.workers != "w0":
            continue
        serial = summaries.get(cell.name)
        parallel = summaries.get(f"{cell.base}-wauto")
        if not serial or not parallel or "measured" not in (serial["kind"], parallel["kind"]):
            continue
        if serial["kind"] == parallel["kind"] == "measured":
            for system in ("CollisionResponse", "Velocity3D"):
                if system in serial["systems"] and system in parallel["systems"]:
                    ratio = (serial["systems"][system]["mean_ms"]
                             / parallel["systems"][system]["mean_ms"])
                    lines.append(f"| Speedup S, {system} Avg(ms) w0 / wauto | {cell.base} "
                                 f"| {ratio:.2f} |")
            same = serial["lines"] == parallel["lines"]
            lines.append(f"| SCALE_STRESS line, w0 against wauto | {cell.base} "
                         f"| {'identical' if same else 'DIFFERS'} |")
    for name, summary in summaries.items():
        cell = by_name[name]
        if summary["kind"] != "measured" or cell.workers != "wauto":
            continue
        velocity = summary["systems"].get("Velocity3D")
        if velocity and velocity["entities_per_call"] > 0 and cell.movers >= 1000:
            per_row = velocity["mean_ms"] / velocity["entities_per_call"] * 1e6
            lines.append(f"| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | {cell.base} "
                         f"| {per_row:.2f} ns a row |")
        if cell.declared and velocity:
            lines.append(f"| Velocity3D Entities / Calls against the movers ({cell.movers}) "
                         f"| {cell.base} | {velocity['entities_per_call']:.1f} |")
            propagate = summary["systems"].get("PropagateTransform")
            if propagate:
                lines.append(f"| PropagateTransform Entities / Calls | {cell.base} "
                             f"| {propagate['entities_per_call']:.1f} |")
        lines.append(f"| Keep rule 1 on master | {cell.base} | {rule1_verdict(cell, summary)} |")
    return lines


def write_summary(output: Path, cells: list[Cell], summaries: dict[str, dict],
                  header: dict) -> None:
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
    lines += ["", *derived_readings(cells, summaries)]
    (output / "summary.md").write_text("\n".join(lines) + "\n")
    (output / "summary.json").write_text(
        json.dumps({"header": header, "cells": summaries}, indent=2) + "\n")


def host_slug() -> str:
    completed = subprocess.run(["ir-host-probe", "--slug"], capture_output=True, text=True)
    return completed.stdout.strip() or "unknown"


def selected_cells(subset: str, names: list[str]) -> list[Cell]:
    if names:
        return [parse_cell(name) for name in names]
    return list(SUBSETS[subset])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    build = parser.add_mutually_exclusive_group(required=True)
    build.add_argument("--release", action="store_true", help="the worktree's build-release")
    build.add_argument("--build-dir", type=Path, help="an explicit release tree")
    parser.add_argument("--subset", choices=SUBSETS, default="table")
    parser.add_argument("--cell", action="append", default=[],
                        help="a cell name, repeatable; replaces --subset")
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--timeout", type=int, default=600, help="fleet-run seconds per run")
    parser.add_argument("--list", action="store_true", help="print the full grid and exit")
    args = parser.parse_args()
    if args.list:
        print("\n".join(cell.name for cell in grid()))
        return 0
    if args.repeats < 2:
        parser.error("the upper bound needs at least two repeats")
    try:
        cells = selected_cells(args.subset, args.cell)
    except ValueError as error:
        parser.error(str(error))
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    runner_options = ["--timeout", str(args.timeout),
                      *(["--release"] if args.release else []),
                      *(["--build-dir", str(args.build_dir.resolve())] if args.build_dir else [])]
    root = Path(__file__).resolve().parents[2]
    header = {"host": host_slug(), "build_type": None,
              "commit": subprocess.check_output(
                  ["git", "rev-parse", "--short=9", "HEAD"], cwd=root, text=True).strip()}
    (output / "cells.json").write_text(json.dumps(
        {"cells": [cell.name for cell in cells], "repeats": args.repeats,
         "order": "forward on odd rounds; reverse on even rounds"}, indent=2) + "\n")
    runs: dict[str, list[dict]] = {cell.name: [] for cell in cells}
    for round_index in range(1, args.repeats + 1):
        order = cells if round_index % 2 else list(reversed(cells))
        for cell in order:
            if any(run["kind"] == "over-cap" for run in runs[cell.name]):
                continue
            print(f"round {round_index}/{args.repeats}: {cell.name}", flush=True)
            directory = output / cell.name / f"round-{round_index}"
            runs[cell.name].append(run_cell(cell, directory, runner_options))
            manifest = json.loads((directory / "manifest.json").read_text())
            if manifest["build_type"] != "Release":
                raise ValueError(f"{cell.name}: not a Release tree")
            header["build_type"] = manifest["build_type"]
        summaries = {cell.name: summarize_cell(cell, runs[cell.name]) for cell in cells
                     if runs[cell.name]}
        write_summary(output, cells, summaries, header)
    print(output / "summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
