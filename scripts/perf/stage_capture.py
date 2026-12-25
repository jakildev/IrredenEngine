#!/usr/bin/env python3
"""stage_capture.py — interleaved base and head capture, read per GPU stage.

Runs `perf_grid_matrix.sh --quick` against two built checkouts, alternating
the side that goes first each round, over named configurations, inside one
`ir-acquire benchmark` hold. Then it reads every cell's GPU stage table and
writes a report that can be posted on a PR as it stands.

Usage:
    scripts/perf/stage_capture.py --base <checkout> --head <checkout>
        --config <name> [--target <exe>] [--stage <row>]...
        [--demo-arg <v>]... [--render-env NAME=VALUE]...
        [--config <name> ...]
        [--rounds 4] [--frames 600] [--rerun <name>=<rounds>] [--out <dir>]
        [--quiet-guard]

A `--demo-arg` or `--render-env` belongs to the `--config` before it.
`--demo-arg` takes the next token verbatim, so `--demo-arg --yaw` works.
`--rerun <name>=<rounds>`, added to the same command, runs only that
configuration at that round count, as a capture of its own.

Each checkout's build dir is `<checkout>/build`. Both runs of a pair use this
checkout's driver; the run fails when a cell log's `ir-run: running` line names
another build dir. The tool refuses to start when the base, the head or its own
checkout has a tracked file marked assume-unchanged or skip-worktree.

`--quiet-guard` raises the benchmark quiet window for the capture's hold; a
hold that then reads UNGUARDED is a failed capture. Without the flag the hold
inherits whatever setting the `ir-acquire benchmark` call would get. No pair
starts that is expected to end past the hold's deadline: the held record's
`barrier_at + max_seconds`, or the end of its dispatch budget when that is
earlier, when the hold is guarded, else `max_seconds` from the first run, less
a margin.

Output: `save_files/perf/stage-capture/<stamp>[-rerun-<name>]/` (or `--out`)
with `report.md`, `report.json`, `runs.jsonl` and every run's manifest, cell
reports and logs under `runs/<config>/r<k>-<side>/`.

Exit: 0 complete; 1 a failed run, a missing or failed cell report (a cell
whose fleet-run exited nonzero is not read), a budget stop or an unguarded hold
under `--quiet-guard`;
2 usage; 3 a hidden tracked edit; 75 the hold was refused (nothing ran);
76 the hold was breached (the report is still written).

Test seams: `IR_ACQUIRE` names the ir-acquire executable, and
`IR_STAGE_CAPTURE_CLOCK_FILE` names a file whose float content is the clock.
"""

from __future__ import annotations

import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import time
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

SCRIPT_PATH = Path(__file__).resolve()
TOOL_ROOT = SCRIPT_PATH.parent.parent.parent
sys.path.insert(0, str(SCRIPT_PATH.parent.parent))
sys.path.insert(0, str(SCRIPT_PATH.parent))
from compare_perf_runs import GPU_STAGE_FORMAT_EXCLUSIVE, CellReport, parse_report  # noqa: E402
from quiet_guard import QUIET_GUARD_FLAG, quiet_guard_options  # noqa: E402
from repeat_profile import RENDER_EXPERIMENT_ENV  # noqa: E402
from verify_common import platform_launch_argv  # noqa: E402

DRIVER = SCRIPT_PATH.parent / "perf_grid_matrix.sh"
EXIT_INCOMPLETE = 1
EXIT_USAGE = 2
EXIT_HIDDEN_EDIT = 3
EXIT_REFUSED = 75
EXIT_BREACH = 76
DEFAULT_ROUNDS = 4
DEFAULT_FRAMES = 600
# Below this many rounds a side, one direction separates by chance often
# enough that a stage table of ~19 rows reads a mover in most captures.
MIN_VERDICT_ROUNDS = 4
# Room for the inner command to exit and ir-acquire's finish to run before
# the record's cap.
DEADLINE_MARGIN_SECONDS = 20.0
CLOCK_FILE_ENV = "IR_STAGE_CAPTURE_CLOCK_FILE"
CONFIG_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]*$")
DRIVER_OUT_RE = re.compile(r"^perf_grid_matrix: .* out=(.+)$", re.MULTILINE)
IR_RUN_TREE_RE = re.compile(r"^ir-run: running \S+ tree (.+?)\s*$", re.MULTILINE)
SIDES = ("base", "head")


def now() -> float:
    clock_file = os.environ.get(CLOCK_FILE_ENV)
    if clock_file:
        return float(Path(clock_file).read_text().strip())
    return time.time()


def acquire_tool() -> str:
    return os.environ.get("IR_ACQUIRE") or (TOOL_ROOT / "engine/tools/bin/ir-acquire").as_posix()


# --- Command line ---------------------------------------------------------


@dataclass
class Config:
    name: str
    target: str = "IRPerfGrid"
    stages: List[str] = field(default_factory=list)
    demo_args: List[str] = field(default_factory=list)
    render_env: Dict[str, str] = field(default_factory=dict)


@dataclass
class Options:
    base: Optional[Path] = None
    head: Optional[Path] = None
    configs: List[Config] = field(default_factory=list)
    rounds: int = DEFAULT_ROUNDS
    frames: int = DEFAULT_FRAMES
    rerun: Optional[Tuple[str, int]] = None
    out: Optional[Path] = None
    quiet_guard: bool = False


class UsageError(Exception):
    pass


class HelpRequested(Exception):
    pass


def positive_int(flag: str, text: str) -> int:
    try:
        value = int(text)
    except ValueError:
        raise UsageError(f"{flag} needs a whole number, got {text!r}") from None
    if value < 1:
        raise UsageError(f"{flag} must be at least 1")
    return value


def parse_args(argv: Sequence[str]) -> Options:
    """Hand-rolled because a `--demo-arg` value may itself start with `--`."""
    opts = Options()
    value_flags = {"--base", "--head", "--config", "--target", "--stage",
                   "--demo-arg", "--render-env",
                   "--rounds", "--frames", "--rerun", "--out"}
    i = 0
    while i < len(argv):
        token = argv[i]
        if token in ("-h", "--help"):
            raise HelpRequested()
        if token == QUIET_GUARD_FLAG:
            opts.quiet_guard = True
            i += 1
            continue
        flag, separator, inline = token.partition("=")
        if flag not in value_flags:
            raise UsageError(f"unknown argument {token!r}")
        if separator:
            value = inline
            i += 1
        else:
            if i + 1 >= len(argv):
                raise UsageError(f"{flag} needs a value")
            value = argv[i + 1]
            i += 2
        if flag == "--base":
            opts.base = Path(value)
        elif flag == "--head":
            opts.head = Path(value)
        elif flag == "--config":
            if not CONFIG_NAME_RE.match(value):
                raise UsageError(
                    f"configuration name {value!r} must match {CONFIG_NAME_RE.pattern}")
            if any(config.name == value for config in opts.configs):
                raise UsageError(f"configuration {value!r} is given twice")
            opts.configs.append(Config(value))
        elif flag in ("--target", "--stage", "--demo-arg", "--render-env"):
            if not opts.configs:
                raise UsageError(f"{flag} must follow the --config it belongs to")
            config = opts.configs[-1]
            if flag == "--target":
                if not re.fullmatch(r"IR[A-Za-z0-9]+", value):
                    raise UsageError(f"target {value!r} must be an IR executable name")
                config.target = value
            elif flag == "--stage":
                if not CONFIG_NAME_RE.match(value):
                    raise UsageError(f"stage name {value!r} must match {CONFIG_NAME_RE.pattern}")
                if value in config.stages:
                    raise UsageError(f"stage {value!r} is given twice in {config.name!r}")
                config.stages.append(value)
            elif flag == "--demo-arg":
                config.demo_args.append(value)
            else:
                name, has_value, setting = value.partition("=")
                if not has_value or name not in RENDER_EXPERIMENT_ENV:
                    known = ", ".join(RENDER_EXPERIMENT_ENV)
                    raise UsageError(f"--render-env needs NAME=VALUE with NAME one of {known}")
                config.render_env[name] = setting
        elif flag == "--rounds":
            opts.rounds = positive_int(flag, value)
        elif flag == "--frames":
            opts.frames = positive_int(flag, value)
        elif flag == "--rerun":
            name, has_rounds, rounds = value.partition("=")
            if not has_rounds:
                raise UsageError("--rerun needs <name>=<rounds>")
            opts.rerun = (name, positive_int("--rerun", rounds))
        elif flag == "--out":
            opts.out = Path(value)
    if opts.base is None or opts.head is None:
        raise UsageError("--base and --head are both required")
    if not opts.configs:
        raise UsageError("at least one --config is required")
    if opts.rerun and not any(config.name == opts.rerun[0] for config in opts.configs):
        raise UsageError(f"--rerun names {opts.rerun[0]!r}, which no --config defines")
    return opts


# --- Checkouts ------------------------------------------------------------


def git(checkout: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(checkout), *args], check=True,
                          capture_output=True, text=True).stdout


def checkout_root(path: Path) -> Path:
    resolved = path.resolve()
    try:
        top = Path(git(resolved, "rev-parse", "--show-toplevel").strip()).resolve()
    except (subprocess.CalledProcessError, FileNotFoundError):
        raise UsageError(f"{path} is not a git checkout") from None
    if top != resolved:
        raise UsageError(f"{path} is inside the checkout {top}; name the checkout itself")
    return resolved


def hidden_tracked_files(checkout: Path) -> List[str]:
    """Tracked files whose edits `git diff` and `git status` cannot see."""
    hidden = []
    for line in git(checkout, "ls-files", "-v").splitlines():
        tag, _, name = line.partition(" ")
        if tag == "S" or tag.islower():
            hidden.append(name)
    return hidden


def checkout_state(checkout: Path) -> Dict[str, object]:
    return {
        "path": str(checkout),
        "commit": git(checkout, "rev-parse", "HEAD").strip(),
        "dirty": bool(git(checkout, "status", "--porcelain", "--untracked-files=no").strip()),
    }


def quiet_max_seconds() -> float:
    """`max_seconds` through the chain ir-acquire uses: env, host.toml, concurrency.toml."""
    from_env = os.environ.get("IR_QUIET_MAX")
    if from_env:
        return float(from_env)
    helpers = (TOOL_ROOT / "engine/tools/lib/concurrency_helpers.sh").as_posix()
    result = subprocess.run(
        platform_launch_argv(["bash", "-c", 'source "$1" && ir_quiet_max', "_", helpers]),
        capture_output=True, text=True, check=True)
    return float(result.stdout.strip())


# --- Inside the hold ------------------------------------------------------


def held_record(holder_pid: str) -> Optional[dict]:
    result = subprocess.run(platform_launch_argv([acquire_tool(), "--quiet-status", "--json"]),
                            capture_output=True, text=True)
    try:
        payload = json.loads(result.stdout)
    except json.JSONDecodeError:
        return None
    for record in payload.get("records") or []:
        if str(record.get("pid")) == holder_pid and record.get("barrier_at") is not None:
            return record
    return None


def record_deadline(record: dict) -> Tuple[float, str]:
    """When a held record stops being in force: at its cap or its budget's end."""
    cap = float(record["barrier_at"]) + float(record["max_seconds"])
    budget_end = record.get("budget_ends_at")
    if budget_end is not None and float(budget_end) < cap:
        return float(budget_end), "the held quiet record's budget_ends_at"
    return cap, "the held quiet record's barrier_at + max_seconds"


def run_environment(checkout: Path, config: Config) -> Dict[str, str]:
    env = {name: value for name, value in os.environ.items()
           if name not in RENDER_EXPERIMENT_ENV and name != "IRREDEN_BUILD_DIR"}
    env.update(config.render_env)
    env["IRREDEN_BUILD_DIR"] = str(checkout / "build")
    return env


def build_dir_failure(run_dir: Path, build_dir: Path) -> Optional[str]:
    for log in sorted(run_dir.glob("*.log")):
        if log.name == "driver.log":
            continue
        trees = IR_RUN_TREE_RE.findall(log.read_text(errors="replace"))
        if not trees:
            return f"{log.name} has no `ir-run: running` line"
        for tree in trees:
            if Path(tree).resolve() != build_dir.resolve():
                return f"{log.name} ran the build dir {tree}, not {build_dir}"
    return None


def target_demo_dir(checkout: Path, target: str) -> Path:
    matches = []
    for manifest_path in (checkout / "creations" / "demos").glob(
        "*/test/references/manifest.json"
    ):
        try:
            manifest = json.loads(manifest_path.read_text())
        except (json.JSONDecodeError, OSError):
            continue
        if manifest.get("target") == target:
            matches.append(manifest_path.parents[2].name)
    if len(matches) != 1:
        raise UsageError(
            f"target {target!r} needs exactly one demo manifest, found {len(matches)}"
        )
    return checkout / "build" / "creations" / "demos" / matches[0]


def targeted_demo_argv(
    checkout: Path, config: Config, frames: int, run_dir: Path
) -> Tuple[List[str], Path]:
    demo_dir = target_demo_dir(checkout, config.target)
    args = list(config.demo_args)
    preset_value = None
    for index, value in enumerate(args):
        if value == "--config-preset":
            if index + 1 >= len(args):
                raise UsageError("--config-preset in demo args needs a value")
            if preset_value is not None:
                raise UsageError("demo args name --config-preset more than once")
            preset_value = args[index + 1]
        elif value.startswith("--config-preset="):
            if preset_value is not None:
                raise UsageError("demo args name --config-preset more than once")
            preset_value = value.partition("=")[2]
    if preset_value is not None:
        cleaned = []
        skip = False
        for value in args:
            if skip:
                skip = False
                continue
            if value == "--config-preset":
                skip = True
                continue
            if value.startswith("--config-preset="):
                continue
            cleaned.append(value)
        args = cleaned
    preset = run_dir / "gpu-stage-timing.lua"
    lines = []
    if preset_value is not None:
        source = Path(preset_value)
        if not source.is_absolute():
            source = demo_dir / source
        if not source.is_file():
            raise UsageError(f"config preset {preset_value!r} does not exist for {config.target}")
        lines.append(f"dofile({json.dumps(str(source.resolve()))})")
    lines += ["config = config or {}", "config.gpu_stage_timing = true",
              "config.gpu_stage_timing_legacy = false"]
    preset.write_text("\n".join(lines) + "\n")
    argv = ["fleet-run", config.target, "--auto-profile", str(frames),
            "--config-preset", str(preset), *args]
    return argv, demo_dir / "save_files" / "profile_report.txt"


def run_targeted_side(
    plan: dict, config: Config, round_index: int, side: str, run_dir: Path
) -> Tuple[int, str, Optional[str]]:
    checkout = Path(plan["sides"][side])
    try:
        argv, report = targeted_demo_argv(checkout, config, plan["frames"], run_dir)
    except UsageError as error:
        return EXIT_USAGE, str(error), str(error)
    report.unlink(missing_ok=True)
    started_ns = time.time_ns()
    result = subprocess.run(
        platform_launch_argv(argv),
        cwd=checkout,
        env=run_environment(checkout, config),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    log = result.stdout
    (run_dir / "target.log").write_text(log)
    fresh = report.is_file() and report.stat().st_mtime_ns >= started_ns
    cell_id = f"target={config.target},args={' '.join(config.demo_args) or '(none)'}"
    cell_report = "target.txt"
    status = "ok" if result.returncode == 0 and fresh else "failed"
    if fresh:
        shutil.copy2(report, run_dir / cell_report)
    manifest = {"cells": [{"id": cell_id, "status": status,
                            "exit_status": result.returncode, "report": cell_report}]}
    (run_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    failure = None
    if result.returncode != 0:
        failure = f"fleet-run exited {result.returncode}"
    elif not fresh:
        failure = "fleet-run wrote no fresh profile report"
    return result.returncode, log, failure


def run_side(plan: dict, config: Config, round_index: int, side: str) -> dict:
    checkout = Path(plan["sides"][side])
    label = f"sc{plan['capture_id']}-{config.name}-r{round_index}-{side}"
    started = now()
    run_rel = Path("runs") / config.name / f"r{round_index}-{side}"
    run_dir = Path(plan["capture_dir"]) / run_rel
    run_dir.mkdir(parents=True, exist_ok=True)
    if config.target == "IRPerfGrid":
        argv = [DRIVER.as_posix(), "--quick", "--frames", str(plan["frames"]),
                "--label", label]
        for value in config.demo_args:
            argv += ["--demo-arg", value]
        result = subprocess.run(platform_launch_argv(argv), cwd=checkout,
                                env=run_environment(checkout, config),
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        result_code, output, targeted_failure = result.returncode, result.stdout, None
    else:
        result_code, output, targeted_failure = run_targeted_side(
            plan, config, round_index, side, run_dir
        )
    ended = now()
    failure = None
    if config.target == "IRPerfGrid":
        match = DRIVER_OUT_RE.search(output)
        driver_out = Path(match.group(1).strip()) if match else None
        if driver_out is None or not driver_out.is_dir():
            failure = "the driver reported no output dir"
        elif checkout / "save_files" / "perf" not in driver_out.resolve().parents:
            failure = f"the driver wrote {driver_out}, outside the side's checkout"
        if driver_out is not None and driver_out.is_dir():
            shutil.rmtree(run_dir)
            shutil.move(str(driver_out), str(run_dir))
    else:
        failure = targeted_failure
    (run_dir / "driver.log").write_text(output)
    if failure is None:
        failure = build_dir_failure(run_dir, checkout / "build")
    print(f"stage_capture: {config.name} round {round_index} {side}: "
          f"driver exit {result_code}{'; FAILED: ' + failure if failure else ''}", flush=True)
    return {"config": config.name, "round": round_index, "side": side,
            "run_dir": run_rel.as_posix(), "driver_exit": result_code,
            "started": started, "ended": ended, "failure": failure}


def pair_order(round_index: int) -> Tuple[str, str]:
    return SIDES if round_index % 2 == 1 else SIDES[::-1]


def keep_display_awake() -> None:
    if platform.system() == "Darwin" and shutil.which("caffeinate"):
        subprocess.Popen(["caffeinate", "-d", "-i", "-w", str(os.getpid())])


def inner_main(plan_path: Path) -> int:
    plan = json.loads(plan_path.read_text())
    capture_dir = Path(plan["capture_dir"])
    configs = [Config(**config) for config in plan["configs"]]
    keep_display_awake()
    holder = os.environ.get("IR_ACQUIRE_HOLDER_PID", "")
    record = held_record(holder) if holder else None
    deadline: Optional[float] = None
    if record is not None:
        record_end, deadline_source = record_deadline(record)
        deadline = record_end - DEADLINE_MARGIN_SECONDS
    else:
        deadline_source = "max_seconds from the first run (no held quiet record)"
    completed = {config.name: 0 for config in configs}
    pair_estimate = 0.0
    stop = None
    with (capture_dir / "runs.jsonl").open("a") as runs_log:
        for round_index in range(1, plan["rounds"] + 1):
            for config in configs:
                start = now()
                if deadline is None:
                    deadline = start + float(plan["quiet_max_seconds"]) - DEADLINE_MARGIN_SECONDS
                if start + pair_estimate > deadline:
                    stop = {"round": round_index, "config": config.name, "at": start,
                            "pair_estimate_seconds": pair_estimate}
                    break
                for side in pair_order(round_index):
                    runs_log.write(json.dumps(run_side(plan, config, round_index, side)) + "\n")
                    runs_log.flush()
                pair_estimate = max(pair_estimate, now() - start)
                completed[config.name] += 1
            if stop:
                break
    state = {"deadline": deadline, "deadline_source": deadline_source,
             "budget_stop": stop, "completed_rounds": completed}
    (capture_dir / "state.json").write_text(json.dumps(state, indent=2) + "\n")
    if stop:
        print(f"stage_capture: budget stop before round {stop['round']} of {stop['config']}",
              flush=True)
    return 0


# --- Reading --------------------------------------------------------------


def median(values: Sequence[float]) -> Optional[float]:
    return statistics.median(values) if values else None


def command_buffer_span(report: CellReport) -> Optional[float]:
    for metric in report.gpu_frame.metrics:
        if metric.name == "commandBufferSpans":
            return metric.avg_ms
    return None


def load_side(capture_dir: Path, runs: List[dict]) -> Tuple[Dict[str, List[CellReport]], List[str]]:
    """Cell reports by cell id over the side's usable runs, and the missing ones."""
    reports: Dict[str, List[CellReport]] = {}
    missing = []
    for run in runs:
        if run["failure"]:
            continue
        run_dir = capture_dir / run["run_dir"]
        where = f"{run['config']} round {run['round']} {run['side']}"
        manifest_path = run_dir / "manifest.json"
        if not manifest_path.exists():
            missing.append(f"{where}: no manifest (driver exit {run['driver_exit']})")
            continue
        try:
            manifest = json.loads(manifest_path.read_text())
        except json.JSONDecodeError:
            missing.append(f"{where}: unreadable manifest (driver exit {run['driver_exit']})")
            continue
        run_reports = []
        run_missing = []
        for cell in manifest.get("cells", []):
            cell_id = cell["id"]
            report_path = run_dir / cell.get("report", f"{cell_id}.txt")
            if cell.get("status") != "ok" or not report_path.exists():
                run_missing.append(f"{where}: `{cell_id}` has no cell report")
            elif cell.get("exit_status", 0) != 0:
                # The driver keeps a report a failed fleet-run wrote and still exits 0.
                run_missing.append(f"{where}: `{cell_id}` fleet-run exited "
                                   f"{cell['exit_status']}; its report is not read")
            else:
                run_reports.append((cell_id, report_path))
        if run["driver_exit"] != 0 and not run_missing:
            run_missing.append(f"{where}: driver exit {run['driver_exit']} with every cell ok; "
                               "no report of the run is read")
            run_reports = []
        missing += run_missing
        for cell_id, report_path in run_reports:
            reports.setdefault(cell_id, []).append(parse_report(report_path, cell_id))
    return reports, missing


def cell_direction(base: Sequence[float], head: Sequence[float]) -> str:
    if len(base) < MIN_VERDICT_ROUNDS or len(head) < MIN_VERDICT_ROUNDS:
        return "too few rounds"
    if min(head) > max(base):
        return "slower"
    if max(head) < min(base):
        return "faster"
    return "overlap"


def read_cell(base: List[CellReport], head: List[CellReport]) -> dict:
    def steady(reports):
        return median([r.steady_frame.avg for r in reports if r.steady_frame is not None])

    def span(reports):
        return median([s for s in map(command_buffer_span, reports) if s is not None])

    cell = {"rounds": {"base": len(base), "head": len(head)},
            "steady_frame_ms": {"base": steady(base), "head": steady(head)},
            "command_buffer_span_ms": {"base": span(base), "head": span(head)},
            "no_verdict": None, "stages": [], "one_side_only": []}
    base_workloads = {r.workload for r in base if r.workload is not None}
    head_workloads = {r.workload for r in head if r.workload is not None}
    formats = {side: {r.gpu_stage_format for r in reports}
               for side, reports in (("base", base), ("head", head))}
    if base_workloads != head_workloads:
        cell["no_verdict"] = "the two sides' `Workload:` lines differ"
    elif formats["base"] != formats["head"]:
        cell["no_verdict"] = "the two sides' stage formats differ"
    elif formats["base"] != {GPU_STAGE_FORMAT_EXCLUSIVE}:
        cell["no_verdict"] = f"no {GPU_STAGE_FORMAT_EXCLUSIVE} stage table"
    if cell["no_verdict"] or not base or not head:
        return cell
    names: List[str] = []
    for report in base + head:
        names += [s.name for s in report.gpu_stages if s.name not in names]
    for name in names:
        base_values = [s.avg_ms for s in (r.gpu_by_name(name) for r in base) if s is not None]
        head_values = [s.avg_ms for s in (r.gpu_by_name(name) for r in head) if s is not None]
        if not base_values or not head_values:
            cell["one_side_only"].append(
                {"stage": name, "side": "base" if base_values else "head"})
            continue
        base_median, head_median = median(base_values), median(head_values)
        cell["stages"].append({
            "stage": name,
            "base_ms": base_values, "head_ms": head_values,
            "base_median_ms": base_median, "head_median_ms": head_median,
            "change_pct": (head_median / base_median - 1.0) * 100.0 if base_median else None,
            "base_spread_ms": [min(base_values), max(base_values)],
            "direction": cell_direction(base_values, head_values),
        })
    return cell


def stage_verdicts(cells: Dict[str, dict]) -> Dict[str, dict]:
    by_stage: Dict[str, List[str]] = {}
    for cell in cells.values():
        for row in cell["stages"]:
            by_stage.setdefault(row["stage"], []).append(row["direction"])
    verdicts = {}
    for stage, directions in by_stage.items():
        if "too few rounds" in directions:
            verdict = "too few rounds"
        elif all(d == "slower" for d in directions):
            verdict = "moved slower"
        elif all(d == "faster" for d in directions):
            verdict = "moved faster"
        else:
            verdict = "not moved"
        verdicts[stage] = {"verdict": verdict, "cells": len(directions)}
    return verdicts


def read_capture(capture_dir: Path, runs: List[dict], configs: List[Config]) -> dict:
    reading = {}
    missing_all = []
    for config in configs:
        sides = {}
        for side in SIDES:
            side_runs = [r for r in runs if r["config"] == config.name and r["side"] == side]
            sides[side], missing = load_side(capture_dir, side_runs)
            missing_all += missing
        for stage in config.stages:
            absent = []
            for side in SIDES:
                reports = [report for cell_reports in sides[side].values()
                           for report in cell_reports]
                if not reports or any(report.gpu_by_name(stage) is None for report in reports):
                    absent.append(side)
            if absent:
                missing_all.append(
                    f"{config.name}: named stage `{stage}` is missing on "
                    + ("both sides" if len(absent) == 2 else f"the {absent[0]} side")
                )
        cells = {cell_id: read_cell(sides["base"].get(cell_id, []), sides["head"].get(cell_id, []))
                 for cell_id in sorted(set(sides["base"]) | set(sides["head"]))}
        verdicts = stage_verdicts(cells)
        if config.stages:
            verdicts = {stage: verdicts[stage] for stage in config.stages if stage in verdicts}
        reading[config.name] = {"cells": cells, "verdicts": verdicts}
    return {"configs": reading, "missing_reports": missing_all}


# --- Report ---------------------------------------------------------------


def fmt_ms(value: Optional[float]) -> str:
    return "unavailable" if value is None else f"{value:.3f}"


def fmt_pct(value: Optional[float]) -> str:
    return "-" if value is None else f"{value:+.1f}%"


def guard_outcome(report_file: Path) -> Tuple[str, List[str]]:
    if not report_file.exists() or not report_file.read_text().strip():
        return "unknown (ir-acquire wrote no quiet report)", []
    lines = report_file.read_text().strip().splitlines()
    return lines[0].strip(), [line.strip() for line in lines[1:] if line.strip()]


STAGE_TABLE_HEADER = ("| Stage | Base median (ms) | Head median (ms) | Change "
                      "| Base spread (ms) | Cell |")


def render_markdown(data: dict) -> str:
    title = "# Stage capture"
    if data["rerun"]:
        title += f": rerun of `{data['rerun']['config']}` at {data['rerun']['rounds']} rounds"
    lines = [title, "", "| Checkout | Path | Commit | Dirty |", "|---|---|---|---|"]
    for role in ("tool", "base", "head"):
        c = data["checkouts"][role]
        dirty = "yes" if c["dirty"] else "no"
        lines.append(f"| {role} | `{c['path']}` | `{c['commit']}` | {dirty} |")
    lines.append("")
    if data["checkouts"]["base"]["path"] == data["checkouts"]["head"]["path"]:
        lines += ["A/A control: base and head are the same checkout.", ""]
    guard = data["guard"]["outcome"]
    causes = data["guard"]["causes"]
    lines.append(f"- Guard: {guard}" + (f" ({'; '.join(causes)})" if causes else ""))
    targets = {config["target"] for config in data["configurations"]}
    matrix = "`perf_grid_matrix.sh --quick`" if targets == {"IRPerfGrid"} else "configured targets"
    lines.append(f"- Runs: {matrix}, {data['frames']} frames a cell")
    completed = ", ".join(f"`{name}` {count}" for name, count in data["completed_rounds"].items())
    lines.append(f"- Rounds: {data['rounds']} requested; completed: {completed}")
    stop = data["budget_stop"]
    lines.append(f"- Deadline: {data['deadline_source']}; budget stop: "
                 + (f"before round {stop['round']} of `{stop['config']}`" if stop else "none"))
    minutes, seconds = divmod(round(data["wall_seconds"]), 60)
    lines.append(f"- Wall time: {minutes} min {seconds} s")
    lines.append("- Configurations:")
    for config in data["configurations"]:
        args = " ".join(config["demo_args"]) or "(none)"
        env = ", ".join(f"{k}={v}" for k, v in config["render_env"].items()) or "none"
        stages = ", ".join(f"`{stage}`" for stage in config["stages"]) or "all rows"
        lines.append(f"  - `{config['name']}`: target `{config['target']}`; stages {stages}; "
                     f"demo args `{args}`; render variables {env}")
    failed = [r for r in data["runs"] if r["failure"]]
    lines.append("- Failed runs: " + ("none" if not failed else ""))
    lines += [f"  - {r['config']} round {r['round']} {r['side']}: {r['failure']}" for r in failed]
    missing = data["reading"]["missing_reports"]
    lines.append("- Missing cell reports: " + ("none" if not missing else ""))
    lines += [f"  - {m}" for m in missing]
    lines += ["", "## Summary", ""]
    moved = [(name, stage, v) for name, config in data["reading"]["configs"].items()
             for stage, v in config["verdicts"].items() if v["verdict"].startswith("moved")]
    if moved:
        for name, stage, v in moved:
            cells = f"{v['cells']} cell" + ("s" if v["cells"] != 1 else "")
            lines.append(f"- `{name}`: `{stage}` {v['verdict']} ({cells})")
    else:
        lines.append("No stage moved in any configuration.")
    lines.append("")
    lines.append(f"A stage moved only when every head round lies outside every base round, in one "
                 f"direction, in every cell where both sides have its row; a verdict needs "
                 f"{MIN_VERDICT_ROUNDS} rounds a side in each such cell.")
    for name, config in data["reading"]["configs"].items():
        lines += ["", f"## `{name}`"]
        for cell_id, cell in config["cells"].items():
            rounds = cell["rounds"]
            steady, span = cell["steady_frame_ms"], cell["command_buffer_span_ms"]
            lines += ["", f"### `{cell_id}`", "",
                      f"Rounds with a report: base {rounds['base']}, head {rounds['head']}. "
                      f"Steady frame (ms): base {fmt_ms(steady['base'])}, "
                      f"head {fmt_ms(steady['head'])}. "
                      f"commandBufferSpans (ms): base {fmt_ms(span['base'])}, "
                      f"head {fmt_ms(span['head'])}."]
            if cell["no_verdict"]:
                lines += ["", f"No verdict: {cell['no_verdict']}."]
            if cell["stages"]:
                lines += ["", STAGE_TABLE_HEADER, "|---|---:|---:|---:|---|---|"]
                for row in cell["stages"]:
                    low, high = row["base_spread_ms"]
                    lines.append(f"| {row['stage']} | {fmt_ms(row['base_median_ms'])} | "
                                 f"{fmt_ms(row['head_median_ms'])} | "
                                 f"{fmt_pct(row['change_pct'])} | "
                                 f"{low:.3f}–{high:.3f} | {row['direction']} |")
            for entry in cell["one_side_only"]:
                lines.append(f"- No verdict: `{entry['stage']}` has a row on the "
                             f"{entry['side']} side only.")
        if config["verdicts"]:
            lines += ["", "| Stage | Verdict | Cells |", "|---|---|---:|"]
            lines += [f"| {stage} | {v['verdict']} | {v['cells']} |"
                      for stage, v in config["verdicts"].items()]
    return "\n".join(lines) + "\n"


# --- Outer ----------------------------------------------------------------


def main(argv: Sequence[str]) -> int:
    try:
        opts = parse_args(argv)
        base, head = checkout_root(opts.base), checkout_root(opts.head)
        for checkout in (base, head):
            if not (checkout / "build").is_dir():
                raise UsageError(f"{checkout} has no build dir at {checkout / 'build'}")
    except HelpRequested:
        print(__doc__.strip())
        return 0
    except UsageError as error:
        print(f"stage_capture: {error}", file=sys.stderr)
        return EXIT_USAGE
    hidden = {checkout: hidden_tracked_files(checkout)
              for checkout in dict.fromkeys((TOOL_ROOT, base, head))}
    if any(hidden.values()):
        for checkout, names in hidden.items():
            for name in names:
                print(f"stage_capture: {checkout}: {name} is marked assume-unchanged or "
                      f"skip-worktree; clear it (git update-index --no-assume-unchanged "
                      f"--no-skip-worktree) before a capture", file=sys.stderr)
        return EXIT_HIDDEN_EDIT

    configs = opts.configs
    rounds = opts.rounds
    if opts.rerun:
        configs = [c for c in configs if c.name == opts.rerun[0]]
        rounds = opts.rerun[1]
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    name = stamp + (f"-rerun-{opts.rerun[0]}" if opts.rerun else "")
    capture_dir = (opts.out or TOOL_ROOT / "save_files" / "perf" / "stage-capture" / name).resolve()
    capture_dir.mkdir(parents=True, exist_ok=False)
    checkouts = {"tool": checkout_state(TOOL_ROOT), "base": checkout_state(base),
                 "head": checkout_state(head)}
    plan = {"capture_id": stamp, "capture_dir": str(capture_dir), "frames": opts.frames,
            "rounds": rounds, "sides": {"base": str(base), "head": str(head)},
            "configs": [vars(c) for c in configs], "quiet_max_seconds": quiet_max_seconds()}
    plan_path = capture_dir / "plan.json"
    plan_path.write_text(json.dumps(plan, indent=2) + "\n")

    quiet_report = capture_dir / "quiet.report"
    env = {**os.environ, "IR_QUIET_REPORT_FILE": str(quiet_report),
           "IR_QUIET_MEASURE_ROOT": str(os.getpid())}
    command = [acquire_tool(), *quiet_guard_options(opts.quiet_guard), "benchmark", "--",
               Path(sys.executable).as_posix(), SCRIPT_PATH.as_posix(), "--inner",
               plan_path.as_posix()]
    started = now()
    status = subprocess.run(platform_launch_argv(command), env=env).returncode
    wall = now() - started
    if status == EXIT_REFUSED:
        print("stage_capture: the host did not reach the guarded quiet state; nothing ran",
              file=sys.stderr)
        return EXIT_REFUSED

    runs_path = capture_dir / "runs.jsonl"
    runs = ([json.loads(line) for line in runs_path.read_text().splitlines()]
            if runs_path.exists() else [])
    state_path = capture_dir / "state.json"
    state = json.loads(state_path.read_text()) if state_path.exists() else {
        "deadline_source": "unknown (the capture did not finish)", "budget_stop": None,
        "completed_rounds": {c.name: 0 for c in configs}}
    outcome, causes = guard_outcome(quiet_report)
    data = {
        "rerun": {"config": opts.rerun[0], "rounds": opts.rerun[1]} if opts.rerun else None,
        "checkouts": checkouts, "guard": {"outcome": outcome, "causes": causes},
        "frames": opts.frames, "rounds": rounds,
        "completed_rounds": state["completed_rounds"], "budget_stop": state["budget_stop"],
        "deadline_source": state["deadline_source"], "wall_seconds": wall,
        "configurations": [vars(c) for c in configs], "runs": runs,
        "reading": read_capture(capture_dir, runs, configs), "acquire_exit": status,
    }
    (capture_dir / "report.json").write_text(json.dumps(data, indent=2) + "\n")
    (capture_dir / "report.md").write_text(render_markdown(data))
    print(f"stage_capture: report at {capture_dir / 'report.md'}")
    if status == EXIT_BREACH:
        return EXIT_BREACH
    unguarded = opts.quiet_guard and outcome == "UNGUARDED"
    if unguarded:
        print("stage_capture: the quiet guard was asked for and the hold was unguarded",
              file=sys.stderr)
    incomplete = (status != 0 or unguarded or not state_path.exists() or state["budget_stop"]
                  or any(r["failure"] for r in runs) or data["reading"]["missing_reports"])
    return EXIT_INCOMPLETE if incomplete else 0


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--inner":
        sys.exit(inner_main(Path(sys.argv[2])))
    sys.exit(main(sys.argv[1:]))
