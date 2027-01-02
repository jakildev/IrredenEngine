#!/usr/bin/env python3
"""build_time.py — how long the engine takes to build, scenario by scenario.

Builds a scratch worktree of one commit, never the caller's tree, and times
named scenarios. Each guarded scenario runs inside its own benchmark hold; an
unguarded one holds only the CPU slots of its `--jobs`.

Usage:
    scripts/perf/build_time.py --label <name> --output <dir> --quiet-guard
        [--scenario <name>]... [--rounds <n>] [--ref <commit>]
        [--preset <preset>] [--cmake-arg <arg>]... [--jobs <n>]
    scripts/perf/build_time.py --ranking --label <name> --output <dir>
    scripts/perf/build_time.py --table <label-dir> [<label-dir>]

Scenarios, always run in this order within a round:
    configure  cmake on an empty tree, dependency fetch included
    full       every object of IrredenEngineTest, after configure
    noop       nothing changed
    relink     the executable removed
    leaf       a code edit to one test source
    header     a code edit to one widely included header
A scenario named without the ones before it gets the tree it needs from an
untimed build.

`--cmake-arg` adds an argument to the configure, so a variant is measured
without editing this file: `--cmake-arg=-DCMAKE_CXX_COMPILER_LAUNCHER=ccache`.

Output: `<dir>/<host-slug>/<label>/manifest.json`, one entry in `runs` per
counted run, and each run's guard report under `quiet/`. A later call with the
same label adds rounds. A hold that ran but was not quiet is listed in
`set_aside` and timed again. Without `--quiet-guard` the directory is marked
DIAGNOSTIC, even if the call then fails, and never counts as evidence.
`--ranking` builds once with clang's time trace on and writes the slowest
sources and headers, also DIAGNOSTIC.

`--table` with two directories adds a verdict column. It refuses them unless
every run on both sides is guarded and has the same host and `-j`.

`wall_seconds` covers the cmake call alone. `cpu_seconds` is user plus system
time of every process it waited for, and `peak_process_rss_bytes` is the
largest single process, not the sum of those running together.
The ccache counters cover only the timed command. Set CCACHE_DIR to an empty
directory for a cold run and reuse that directory for the warm run.

A refused hold (ir-acquire exit 75) is a wait: the call tries again until
`--wait-limit` seconds have gone by.

Exit: 0 complete; 1 a failed build, an unguarded hold under `--quiet-guard`, or
a run that rebuilt the wrong number of objects; 2 usage; 75 the wait limit
passed; 76 every attempt at a scenario was breached.

Test seam: `IR_ACQUIRE` names the ir-acquire executable.
"""

from __future__ import annotations

import argparse
import collections
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List, Optional

SCRIPT_PATH = Path(__file__).resolve()
TOOL_ROOT = SCRIPT_PATH.parent.parent.parent
sys.path.insert(0, str(SCRIPT_PATH.parent))
from quiet_guard import QUIET_GUARD_FLAG, add_quiet_guard_argument  # noqa: E402

TARGET = "IrredenEngineTest"
SCENARIOS = ("configure", "full", "noop", "relink", "leaf", "header")
LEAF_SOURCE = "test/render/utf8_test.cpp"
WIDE_HEADER = "engine/math/include/irreden/ir_math.hpp"
# Fewest and most objects a scenario may rebuild and still be that scenario.
# The header floor sits under the count of test objects that include WIDE_HEADER.
OBJECT_BOUNDS = {"noop": (0, 0), "relink": (0, 0), "leaf": (1, 1), "header": (395, None)}

EXIT_FAILED = 1
EXIT_USAGE = 2
EXIT_REFUSED = 75
EXIT_BREACH = 76

RANKING_ROWS = 40
# Dispatch budget a hold spends besides the build: the drain before, the linger after.
HOLD_OVERHEAD_SECONDS = 180
# Build seconds assumed for a scenario the record holds no reading of.
UNMEASURED_SECONDS = {"full": 400, "header": 300}
UNMEASURED_DEFAULT_SECONDS = 30
# Longest wait for other builds to end by themselves. Past it the hold is asked
# for anyway: an open request stops new builds from starting.
SLOT_PATIENCE_SECONDS = 600


class Failure(Exception):
    def __init__(self, message: str, code: int = EXIT_FAILED):
        super().__init__(message)
        self.code = code


def say(message: str) -> None:
    print(f"build-time: {message}", flush=True)


def utc_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")


def capture(argv: List[str], accepted: tuple = (0,)) -> str:
    result = subprocess.run(argv, capture_output=True, text=True)
    if result.returncode not in accepted:
        raise Failure(f"{argv[0]} exited {result.returncode}: {result.stderr.strip()}")
    return result.stdout.strip()


def acquire_tool() -> str:
    return os.environ.get("IR_ACQUIRE") or str(TOOL_ROOT / "engine/tools/bin/ir-acquire")


def host_slug() -> str:
    return capture([str(TOOL_ROOT / "engine/tools/bin/ir-host-probe"), "--slug"])


def hold_slots() -> int:
    """The CPU slots a benchmark hold takes: the host's budget less one."""
    helpers = TOOL_ROOT / "engine/tools/lib/concurrency_helpers.sh"
    budget = capture(["bash", "-c", 'source "$1" && ir_cpu_budget', "bash", str(helpers)])
    return max(int(budget) - 1, 1)


# --- The timed half: runs inside the hold ----------------------------------


def object_times(build_dir: Path) -> Dict[str, int]:
    times = {}
    for directory, _, names in os.walk(build_dir):
        for name in names:
            if name.endswith((".o", ".obj")):
                path = os.path.join(directory, name)
                times[path] = os.stat(path).st_mtime_ns
    return times


def insert_code(path: Path, text: str) -> None:
    """Add `text` at file scope: before a header's closing guard, else at the end."""
    source = path.read_text()
    guard = source.rstrip().rfind("\n#endif") if path.suffix == ".hpp" else -1
    if guard < 0:
        path.write_text(source + text)
    else:
        path.write_text(source[:guard] + "\n" + text + source[guard:])


def measure(spec_path: Path) -> int:
    spec = json.loads(spec_path.read_text())
    result_path = Path(spec["result"])
    result_path.write_text(json.dumps({"started": True}))
    build_dir = Path(spec["build_dir"])
    for path in spec["remove"]:
        Path(path).unlink()
    if spec["edit"]:
        # GNU make 3.81 compares whole seconds, so an edit in the same second
        # as the last object write would read as already built.
        time.sleep(1.1)
        insert_code(Path(spec["edit"]["path"]), spec["edit"]["text"])
    before = object_times(build_dir)
    # Shared cache counters also count other worktrees and untimed preparation.
    stats_log = spec_path.with_suffix(".ccache")
    stats_log.write_text("")
    with open(spec["log"], "wb") as log:
        launched_utc = utc_now()
        started = time.monotonic()
        child = subprocess.Popen(
            spec["command"], cwd=spec["cwd"], stdout=log, stderr=subprocess.STDOUT,
            env={**os.environ, "CCACHE_STATSLOG": str(stats_log)},
        )
        _, status, usage = os.wait4(child.pid, 0)
        wall = time.monotonic() - started
        finished_utc = utc_now()
    child.returncode = os.waitstatus_to_exitcode(status)
    counters = collections.Counter(stats_log.read_text().splitlines())
    after = object_times(build_dir)
    rss_unit = 1 if sys.platform == "darwin" else 1024
    result_path.write_text(json.dumps({
        "started": True,
        "exit_status": child.returncode,
        "launched_utc": launched_utc,
        "finished_utc": finished_utc,
        "wall_seconds": round(wall, 2),
        "cpu_seconds": round(usage.ru_utime + usage.ru_stime, 2),
        "peak_process_rss_bytes": usage.ru_maxrss * rss_unit,
        "objects_rebuilt": sum(1 for path, stamp in after.items() if before.get(path) != stamp),
        "objects_total": len(after),
        "ccache": {key: counters[key] for key in (
            "direct_cache_hit", "preprocessed_cache_hit", "cache_miss",
            "could_not_use_precompiled_header",
        )} if counters else None,
    }))
    return 1 if child.returncode else 0


# --- The scratch worktree --------------------------------------------------


class ScratchTree:
    """A detached worktree of one commit, and how far its build has got."""

    def __init__(self, options: argparse.Namespace, commit: str):
        self.options = options
        self.commit = commit
        self.home = Path(tempfile.mkdtemp(prefix="ir-build-time-")).resolve()
        self.source = self.home / "tree"
        self.build_dir = self.source / "build"
        self.log = self.home / "build.log"
        self.state = "empty"

    def __enter__(self) -> "ScratchTree":
        try:
            capture(["git", "-C", str(TOOL_ROOT), "worktree", "add", "--detach",
                     str(self.source), self.commit])
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_: object) -> None:
        if self.source.exists():
            subprocess.run(["git", "-C", str(TOOL_ROOT), "worktree", "remove", "--force",
                            str(self.source)], check=False)
        shutil.rmtree(self.home, ignore_errors=True)

    def command(self, scenario: str, jobs: int) -> List[str]:
        if scenario == "configure":
            return ["cmake", "--preset", self.options.preset, "-S", str(self.source),
                    "-B", str(self.build_dir), *self.options.cmake_arg]
        return ["cmake", "--build", str(self.build_dir), f"-j{jobs}", "--target", TARGET]

    def prepare(self, scenario: str) -> None:
        """Bring the tree to the state `scenario` starts from, untimed."""
        needed = {"configure": "empty", "full": "configured"}.get(scenario, "built")
        if self.state == needed:
            return
        if self.state == "unknown" or needed != "built":
            shutil.rmtree(self.build_dir, ignore_errors=True)
            self.state = "empty"
        if needed == "empty":
            return
        if self.state == "empty":
            self.run_untimed("configure")
            self.state = "configured"
        if needed == "built":
            self.run_untimed("full")
            self.state = "built"

    def run_untimed(self, scenario: str) -> None:
        jobs = self.options.prepare_jobs
        say(f"preparing the tree, untimed: {scenario} (-j{jobs})")
        command = [acquire_tool(), "--timeout", str(self.options.wait_limit), "cpu", str(jobs),
                   "--", *self.command(scenario, jobs)]
        with open(self.log, "wb") as log:
            status = subprocess.run(
                command, cwd=self.source, stdout=log, stderr=subprocess.STDOUT
            ).returncode
        if status:
            raise Failure(f"untimed {scenario} exited {status}\n{self.log_tail()}")

    def log_tail(self) -> str:
        if not self.log.is_file():
            return "(no build log)"
        return "\n".join(self.log.read_text(errors="replace").splitlines()[-40:])

    def executable(self) -> Path:
        found = [path for name in (TARGET, f"{TARGET}.exe")
                 for path in self.build_dir.rglob(name) if path.is_file()]
        if len(found) != 1:
            raise Failure(f"expected one {TARGET} under the build tree, found {len(found)}")
        return found[0]

    def mutation(self, scenario: str) -> dict:
        edited = {"leaf": LEAF_SOURCE, "header": WIDE_HEADER}.get(scenario)
        edit = None
        if edited:
            # A fresh name each time, so no compiler cache can answer the edit.
            name = f"buildTimeProbe_{uuid.uuid4().hex}"
            edit = {"path": str(self.source / edited),
                    "text": f"\ninline int {name}() {{\n    return 1;\n}}\n"}
        remove = [str(self.executable())] if scenario == "relink" else []
        return {"edit": edit, "remove": remove}

    def facts(self) -> dict:
        cache = {}
        for line in (self.build_dir / "CMakeCache.txt").read_text().splitlines():
            match = re.match(r"([A-Za-z0-9_.-]+):[A-Z]+=(.*)$", line)
            if match:
                cache[match.group(1)] = match.group(2)
        compiler = cache.get("CMAKE_CXX_COMPILER", "")
        launcher = cache.get("IRREDEN_CCACHE", "")
        if not launcher or launcher.endswith("-NOTFOUND"):
            launcher = cache.get("CMAKE_CXX_COMPILER_LAUNCHER", "").split(";")[0]
        return {
            "commit": self.commit,
            "preset": self.options.preset,
            "cmake_args": self.options.cmake_arg,
            "generator": cache.get("CMAKE_GENERATOR", ""),
            "cmake": capture(["cmake", "--version"]).splitlines()[0],
            "compiler": capture([compiler, "--version"]).splitlines()[0] if compiler else "",
            "compiler_launcher": Path(launcher).name if launcher else "none",
            "debug_info": cache.get("IRREDEN_DEBUG_INFO", ""),
        }


# --- Holds -----------------------------------------------------------------


def slots_used() -> int:
    used = re.search(r"\((\d+) in use", capture([acquire_tool(), "--info"]))
    return int(used.group(1)) if used else 0


def window_blocker(status: dict, needed: float, patient: bool = True) -> str:
    """Why a hold asked for now would be refused or would spend budget queueing."""
    # A lingering window has let go of its hold, and dispatch is still closed:
    # the cheapest moment to ask.
    if status.get("state") not in ("off", "linger"):
        return f"another quiet window is {status.get('state')}"
    left = status.get("budget_left_seconds", 0)
    if left < min(needed, status.get("budget_seconds", needed)):
        return f"quiet budget has {left:.0f} s left and this hold may take {needed:.0f} s"
    if not patient:
        return ""
    # Asked last: this read costs enough CPU to show in another session's hold.
    used = slots_used()
    return f"{used} CPU slots are in use" if used > 1 else ""


def wait_for_window(needed: float, poll: float, deadline: float) -> None:
    shown = ""
    slots_since = None
    while True:
        # The status call exits 1 when no window is open.
        status = json.loads(capture([acquire_tool(), "--quiet-status", "--json"], (0, 1)))
        now = time.monotonic()
        patient = slots_since is None or now - slots_since < SLOT_PATIENCE_SECONDS
        blocker = window_blocker(status, needed, patient)
        if not blocker:
            return
        if blocker.endswith("CPU slots are in use"):
            slots_since = slots_since or now
        kind = re.sub(r"\d+", "", blocker)
        if kind != shown:
            say(f"WAIT: {blocker}")
            shown = kind
        if time.monotonic() >= deadline:
            raise Failure(f"wait limit passed: {blocker}", EXIT_REFUSED)
        time.sleep(poll)


def read_report(path: Path) -> List[str]:
    return path.read_text().splitlines() if path.is_file() else []


def hold(tree: ScratchTree, scenario: str) -> tuple:
    """Run one scenario in one hold: (measurement or None, report lines)."""
    options = tree.options
    result = tree.home / "result.json"
    report = tree.home / "quiet.report"
    for stale in (result, report):
        stale.unlink(missing_ok=True)
    spec = {
        "command": tree.command(scenario, options.jobs),
        "cwd": str(tree.source),
        "build_dir": str(tree.build_dir),
        "log": str(tree.log),
        "result": str(result),
        **tree.mutation(scenario),
    }
    spec_path = tree.home / "spec.json"
    spec_path.write_text(json.dumps(spec))
    command = [acquire_tool(), "--timeout", str(options.wait_limit)]
    if options.quiet_guard:
        command += [QUIET_GUARD_FLAG, "--quiet-report", str(report), "benchmark"]
    else:
        # No verdict to earn, so the other builds and the GPU stay free to run.
        command += ["cpu", str(options.jobs)]
        report.write_text("UNGUARDED\n")
    command += ["--", sys.executable, str(SCRIPT_PATH), "--measure", str(spec_path)]
    tree_before = tree.state
    tree.state = "unknown"
    status = subprocess.run(command).returncode
    if not result.is_file():
        tree.state = tree_before
        if status != EXIT_REFUSED:
            raise Failure(f"the hold for {scenario} exited {status} before the build began")
        return None, read_report(report)
    measured = json.loads(result.read_text())
    if measured.get("exit_status") != 0:
        raise Failure(f"{scenario} did not build (ir-acquire exit {status})\n{tree.log_tail()}")
    tree.state = "configured" if scenario == "configure" else "built"
    return measured, read_report(report)


class Record:
    """`<output>/<host>/<label>/manifest.json`, rewritten after every run."""

    def __init__(self, options: argparse.Namespace, host: str):
        self.directory = options.output / host / options.label
        self.path = self.directory / "manifest.json"
        self.guarded = options.quiet_guard
        self.document = {"tool": "build_time.py", "label": options.label, "host": host,
                         "runs": [], "set_aside": []}
        marker = self.directory / "DIAGNOSTIC"
        diagnostic = marker.is_file()
        # A failed unguarded call can leave the marker with no manifest beside it.
        other_kind = diagnostic if self.guarded else self.path.is_file() and not diagnostic
        if other_kind:
            raise Failure("guarded and unguarded runs cannot share a label; "
                          f"{self.directory} holds the other kind", EXIT_USAGE)
        if self.path.is_file():
            self.document = json.loads(self.path.read_text())
        (self.directory / "quiet").mkdir(parents=True, exist_ok=True)
        if not self.guarded:
            marker.write_text("unguarded build timing, for sizing only\n")

    def next_round(self, scenario: str) -> int:
        return 1 + sum(run["scenario"] == scenario for run in self.document["runs"])

    def last_seconds(self, scenario: str) -> float:
        seconds = [run["wall_seconds"] for run in self.document["runs"]
                   if run["scenario"] == scenario]
        if seconds:
            return seconds[-1]
        return UNMEASURED_SECONDS.get(scenario, UNMEASURED_DEFAULT_SECONDS)

    def add(self, kind: str, run: dict, report: List[str]) -> None:
        self.document[kind].append(run)
        name = f"r{run['round']}-{run['scenario']}"
        if kind == "set_aside":
            name += f".set-aside-{len(self.document[kind])}"
        (self.directory / "quiet" / f"{name}.report").write_text("\n".join(report) + "\n")
        self.path.write_text(json.dumps(self.document, indent=2) + "\n")


def object_fault(scenario: str, rebuilt: int) -> str:
    low, high = OBJECT_BOUNDS.get(scenario, (0, None))
    if rebuilt >= low and (high is None or rebuilt <= high):
        return ""
    wanted = str(low) if low == high else f"at least {low}"
    return f"{scenario} rebuilt {rebuilt} objects, expected {wanted}"


def run_scenario(tree: ScratchTree, record: Record, scenario: str, host: str) -> None:
    options = tree.options
    deadline = time.monotonic() + options.wait_limit
    breaches = 0
    while True:
        tree.prepare(scenario)
        if options.quiet_guard:
            needed = record.last_seconds(scenario) + HOLD_OVERHEAD_SECONDS
            wait_for_window(needed, options.poll, deadline)
        say(f"{scenario}: asking for a hold")
        measured, report = hold(tree, scenario)
        verdict = report[0].strip() if report else "missing"
        if measured is None:
            say(f"WAIT: {scenario} was refused ({', '.join(report) or 'no report'}); "
                f"trying again in {options.retry_after:.0f} s")
            if time.monotonic() + options.retry_after >= deadline:
                raise Failure(f"wait limit passed: {scenario} was refused", EXIT_REFUSED)
            time.sleep(options.retry_after)
            continue
        del measured["started"]
        run = {"scenario": scenario, "round": record.next_round(scenario),
               "quiet": verdict.lower(), "jobs": options.jobs, "host": host,
               **measured, **tree.facts()}
        if options.quiet_guard and verdict == "BREACH":
            breaches += 1
            record.add("set_aside", run, report)
            say(f"{scenario}: {run['wall_seconds']} s set aside, hold breached "
                f"({', '.join(report[1:])})")
            if breaches >= options.attempts:
                raise Failure(f"{scenario} was breached {breaches} times", EXIT_BREACH)
            continue
        if options.quiet_guard and verdict != "GUARDED":
            raise Failure(f"{scenario} ran under --quiet-guard but its hold reads {verdict}; "
                          "not recorded")
        fault = object_fault(scenario, run["objects_rebuilt"])
        if fault:
            raise Failure(f"{fault}; not recorded\n{tree.log_tail()}")
        record.add("runs", run, report)
        say(f"{scenario} round {run['round']}: {run['wall_seconds']} s wall, "
            f"{run['cpu_seconds']} s CPU, {run['objects_rebuilt']} objects, {verdict}")
        return


def time_rounds(options: argparse.Namespace, commit: str) -> None:
    host = host_slug()
    record = Record(options, host)
    chosen = [name for name in SCENARIOS if name in (options.scenario or SCENARIOS)]
    for _ in range(options.rounds):
        # A new tree each round: the edits of one round never reach the next.
        with ScratchTree(options, commit) as tree:
            for scenario in chosen:
                run_scenario(tree, record, scenario, host)
    say(f"wrote {record.path}")


# --- Per-file ranking ------------------------------------------------------


def trace_costs(trace: dict) -> tuple:
    """(seconds to compile the unit, {header: seconds parsing it and its includes})."""
    total = 0.0
    headers: Dict[str, float] = collections.defaultdict(float)
    open_sources: List[tuple] = []
    for event in trace["traceEvents"]:
        if event.get("name") == "ExecuteCompiler":
            total = event["dur"] / 1e6
        elif event.get("name") != "Source":
            continue
        elif event["ph"] == "X":
            headers[event["args"]["detail"]] += event["dur"] / 1e6
        elif event["ph"] == "b":
            open_sources.append((event["args"]["detail"], event["ts"]))
        elif event["ph"] == "e":
            detail, started = open_sources.pop()
            headers[detail] += (event["ts"] - started) / 1e6
    return total, headers


def portable(path: str, tree: Path) -> str:
    resolved = os.path.normpath(path)
    try:
        return Path(resolved).relative_to(tree).as_posix()
    except ValueError:
        return re.sub(r"^.*?/(?=(usr/)?(include|lib)/)", "<toolchain>/", resolved, count=1)


def rank(build_dir: Path, source: Path) -> dict:
    units: Dict[str, float] = {}
    headers: Dict[str, List[float]] = {}
    for path in build_dir.rglob("*.json"):
        if not path.with_suffix(".o").is_file() and not path.with_suffix(".obj").is_file():
            continue
        trace = json.loads(path.read_text())
        if not isinstance(trace, dict) or "traceEvents" not in trace:
            continue
        seconds, included = trace_costs(trace)
        unit = re.sub(r"CMakeFiles/[^/]+\.dir/", "", portable(str(path.with_suffix("")), source))
        unit = re.sub(r"^build/(?!_deps/)", "", unit)
        units[unit] = seconds
        for header, cost in included.items():
            row = headers.setdefault(portable(header, source), [0.0, 0])
            row[0] += cost
            row[1] += 1
    if not units:
        raise Failure("the build wrote no time trace; --ranking needs clang")
    by_cost = sorted(headers.items(), key=lambda item: -item[1][0])
    return {
        "units_traced": len(units),
        "unit_seconds_total": round(sum(units.values()), 1),
        "units": [{"path": path, "seconds": round(seconds, 2)}
                  for path, seconds in sorted(units.items(), key=lambda item: -item[1])
                  ][:RANKING_ROWS],
        "headers": [{"path": path, "seconds": round(seconds, 1), "units": count}
                    for path, (seconds, count) in by_cost[:RANKING_ROWS]],
    }


def run_ranking(options: argparse.Namespace, commit: str) -> None:
    host = host_slug()
    directory = options.output / host / options.label
    if (directory / "manifest.json").is_file():
        raise Failure(f"{directory} already holds a record", EXIT_USAGE)
    options.cmake_arg = [*options.cmake_arg, "-DCMAKE_CXX_FLAGS=-ftime-trace"]
    with ScratchTree(options, commit) as tree:
        tree.prepare("noop")
        document = {"tool": "build_time.py --ranking", "label": options.label, "host": host,
                    "jobs": options.prepare_jobs, **tree.facts(),
                    **rank(tree.build_dir, tree.source)}
    document["runs"] = [{"scenario": "ranking", "quiet": "unguarded", "finished_utc": utc_now()}]
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "DIAGNOSTIC").write_text("unguarded per-file ranking, not a timing\n")
    (directory / "manifest.json").write_text(json.dumps(document, indent=2) + "\n")
    say(f"wrote {directory / 'manifest.json'}")


# --- Reading records -------------------------------------------------------


def wall_verdict(base: List[float], head: List[float]) -> str:
    if len(base) < 2 or len(head) < 2:
        return "needs two runs each"
    return "improved" if max(head) < min(base) else "not improved"


def comparison_fault(directories: List[Path], documents: List[dict]) -> str:
    """Why these records cannot be compared, or nothing."""
    for directory, document in zip(directories, documents):
        if (directory / "DIAGNOSTIC").is_file():
            return f"{directory} is marked DIAGNOSTIC"
        if any(run.get("quiet") != "guarded" for run in document["runs"]):
            return f"{directory} holds a run that was not guarded"
    for field in ("host", "jobs"):
        values = {run.get(field) for document in documents for run in document["runs"]}
        if len(values) > 1:
            return f"the runs differ in {field}: {', '.join(sorted(map(str, values)))}"
    return ""


def print_table(directories: List[Path]) -> None:
    documents = [json.loads((path / "manifest.json").read_text()) for path in directories]
    columns = [f"`{document['label']}` {part}" for document in documents
               for part in ("wall s", "CPU s")]
    compared = len(documents) == 2
    fault = comparison_fault(directories, documents) if compared else ""
    if fault:
        raise Failure(f"no comparison: {fault}", EXIT_USAGE)
    heading = ["Scenario", *columns, *(["Wall verdict"] if compared else [])]
    print("| " + " | ".join(heading) + " |")
    print("|---" * len(heading) + "|")
    for scenario in SCENARIOS:
        cells = [f"`{scenario}`"]
        walls = []
        for document in documents:
            runs = [run for run in document["runs"] if run["scenario"] == scenario]
            walls.append([run["wall_seconds"] for run in runs])
            for key in ("wall_seconds", "cpu_seconds"):
                cells.append(" / ".join(f"{run[key]:.1f}" for run in runs) or "—")
        if compared:
            cells.append(wall_verdict(*walls))
        print("| " + " | ".join(cells) + " |")


# --- Command line ----------------------------------------------------------


def default_preset() -> str:
    return "macos-debug" if sys.platform == "darwin" else "linux-debug"


def parse_options(argv: Optional[List[str]]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--label", help="the record's name under <output>/<host-slug>/")
    parser.add_argument("--output", type=Path, help="root the records are written under")
    parser.add_argument("--scenario", action="append", choices=SCENARIOS,
                        help="repeatable; default all")
    parser.add_argument("--rounds", type=int, default=1)
    parser.add_argument("--ref", default="HEAD", help="the commit to build")
    parser.add_argument("--preset", default=default_preset())
    parser.add_argument("--cmake-arg", action="append", default=[], metavar="ARG")
    parser.add_argument("--jobs", type=int, help="default: the CPU slots a hold takes")
    parser.add_argument("--prepare-jobs", type=int, default=6, help="-j of untimed builds")
    parser.add_argument("--attempts", type=int, default=3, help="breached holds per scenario")
    parser.add_argument("--wait-limit", type=int, default=14400, metavar="SECONDS",
                        help="longest wait for one scenario's hold")
    parser.add_argument("--retry-after", type=float, default=900, metavar="SECONDS",
                        help="pause after a refused hold")
    parser.add_argument("--poll", type=float, default=10, help=argparse.SUPPRESS)
    parser.add_argument("--ranking", action="store_true")
    parser.add_argument("--table", type=Path, nargs="+", metavar="LABEL_DIR")
    parser.add_argument("--measure", type=Path, help=argparse.SUPPRESS)
    add_quiet_guard_argument(parser)
    options = parser.parse_args(argv)
    if options.measure or options.table:
        if options.table and len(options.table) > 2:
            parser.error("--table takes one or two label directories")
        return options
    if not options.label or not options.output:
        parser.error("--label and --output are required")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", options.label):
        parser.error("--label takes letters, digits, '.', '_' and '-'")
    if options.ranking and (options.quiet_guard or options.scenario):
        parser.error("--ranking is an unguarded diagnostic and takes no scenario")
    if options.rounds < 1:
        parser.error("--rounds must be at least 1")
    if not hasattr(os, "wait4"):
        parser.error("this host cannot report a child's CPU time (no os.wait4)")
    options.output = options.output.resolve()
    return options


def main(argv: Optional[List[str]] = None) -> int:
    options = parse_options(argv)
    if options.measure:
        return measure(options.measure)
    # Cleanup of the scratch worktree runs on SystemExit, not on a raw signal.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    os.environ["IRREDEN_DEBUG_INFO"] = "LINES"
    try:
        if options.table:
            print_table(options.table)
            return 0
        options.jobs = options.jobs or hold_slots()
        commit = capture(["git", "-C", str(TOOL_ROOT), "rev-parse", "--verify",
                          f"{options.ref}^{{commit}}"])
        if options.ranking:
            run_ranking(options, commit)
        else:
            time_rounds(options, commit)
    except Failure as failure:
        print(f"build-time: {failure}", file=sys.stderr)
        return failure.code
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
