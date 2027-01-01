#!/usr/bin/env python3
"""instruction_count.py — retired instructions of fixed-work CPU executables.

Runs each subject repeatedly under macOS `/usr/bin/time -l` and records
instructions retired, cycles elapsed and wall time per run.

Usage:
    scripts/perf/instruction_count.py --build-dir <dir> --output <dir>
        [--runs <n>] [--load]
    scripts/perf/instruction_count.py --check <records> <doc>

The first form measures one arm into `<output>/manifest.json`. Build the
subjects first. Runs are interleaved: every subject once, then every subject
again. `--load` keeps one busy process per logical CPU running beside the
subjects and marks the directory DIAGNOSTIC.

`--check` reads `<records>/quiet` and `<records>/loaded`, prints the results
table and recomputes the decision:
    steady     for every fixed-work subject, the instruction spread of the
               loaded arm is smaller than the wall-time spread of the quiet arm
    sensitive  in the loaded arm, every count with one percent more work is
               above every count without it
`adopt` needs both. Spread is (max - min) / min, and the first run of each
subject is left out of every comparison.

`wall_seconds` is taken around the whole `/usr/bin/time` call, because the time
that tool prints has a resolution of only 10 ms.

Exit: 0 complete, or the doc agrees; 1 a subject failed, or the doc's
`Decision:` line disagrees; 2 usage, no instruction count, or an unreadable
record. Nothing is written unless every run succeeded.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
import platform
import re
import signal
import subprocess
import sys
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from repeat_profile import cmake_build_type  # noqa: E402

TIME_COMMAND = ["/usr/bin/time", "-l"]
RULE_RUNS = 20

EXIT_FAILED = 1
EXIT_UNREADABLE = 2

# The parent check ends a busy process whose measuring parent was killed
# before it could stop it.
BUSY_LOOP = """
import os
parent = os.getppid()
while os.getppid() == parent:
    for _ in range(1000000):
        pass
"""


@dataclass(frozen=True)
class Subject:
    name: str
    binary: str
    arguments: tuple[str, ...]
    # Output that proves the intended work ran: a test filter that matches
    # nothing, or an iteration count that fails to parse, still exits 0.
    proof: str
    fixed_work: bool = True

    @property
    def argv(self) -> list[str]:
        return [self.binary, *self.arguments]


DEFAULT_WORK = "ir_ref_bench"
PLANTED_WORK = "ir_ref_bench 101000"
GTEST_PROOF = r"\[  PASSED  \] [1-9]\d* tests?\."
SUBJECTS = (
    Subject(DEFAULT_WORK, "ir_ref_bench", (), r'"iters": 100000,'),
    Subject(PLANTED_WORK, "ir_ref_bench", ("101000",), r'"iters": 101000,'),
    Subject("IREntityTest", "IrredenEngineTest", ("--gtest_filter=IREntityTest.*",), GTEST_PROOF),
    Subject("StaticWorld", "IrredenEngineTest", ("--gtest_filter=StaticWorld.*",), GTEST_PROOF),
    Subject(
        "IrredenMathBench",
        "IrredenMathBench",
        ("trixel origin offsets", "--benchmark-samples", "10",
         "--benchmark-warmup-time", "0", "--benchmark-no-analysis"),
        r"trixel origin offsets",
        fixed_work=False,
    ),
)


class Failure(Exception):
    def __init__(self, message: str, code: int):
        super().__init__(message)
        self.code = code


def utc_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")


def read_or_unknown(argv: list[str]) -> str:
    try:
        result = subprocess.run(argv, cwd=REPO_ROOT, capture_output=True, text=True)
    except OSError:
        return "unknown"
    return result.stdout.strip() if result.returncode == 0 else "unknown"


# --- Measuring --------------------------------------------------------------


def parse_counters(stderr: str) -> dict[str, int]:
    """Read the block `/usr/bin/time -l` appends after the subject's own stderr."""
    starts = list(re.finditer(r"^\s*[\d.,]+ real\s", stderr, re.MULTILINE))
    block = stderr[starts[-1].start():] if starts else ""
    counters = {}
    for key, label in (("instructions", "instructions retired"), ("cycles", "cycles elapsed")):
        found = re.search(rf"^\s*(\d+)\s+{label}\s*$", block, re.MULTILINE)
        if not found:
            raise Failure(
                f"no '{label}' line from {' '.join(TIME_COMMAND)}; it needs macOS and a "
                f"session that may read the counters\n{stderr[-2000:]}",
                EXIT_UNREADABLE,
            )
        counters[key] = int(found.group(1))
    return counters


def run_once(subject: Subject, build_dir: Path, index: int) -> dict:
    command = [*TIME_COMMAND, str(build_dir / subject.binary), *subject.arguments]
    launched_utc = utc_now()
    started = time.perf_counter()
    try:
        result = subprocess.run(
            command, cwd=build_dir, capture_output=True, text=True, errors="replace"
        )
    except OSError as error:
        raise Failure(f"cannot run {TIME_COMMAND[0]}: {error}", EXIT_UNREADABLE) from error
    wall_seconds = time.perf_counter() - started
    finished_utc = utc_now()
    counters = parse_counters(result.stderr)
    if result.returncode:
        raise Failure(
            f"{subject.name} exited {result.returncode}\n{result.stdout[-2000:]}", EXIT_FAILED
        )
    if not re.search(subject.proof, result.stdout):
        raise Failure(
            f"{subject.name} did not print {subject.proof!r}\n{result.stdout[-2000:]}",
            EXIT_FAILED,
        )
    return {
        "subject": subject.name,
        "index": index,
        "argv": subject.argv,
        **counters,
        "wall_seconds": round(wall_seconds, 6),
        "exit_code": result.returncode,
        "quiet": "unknown",
        "launched_utc": launched_utc,
        "finished_utc": finished_utc,
    }


@contextlib.contextmanager
def busy_processes(count: int):
    processes: list[subprocess.Popen] = []
    try:
        for _ in range(count):
            processes.append(subprocess.Popen([sys.executable, "-c", BUSY_LOOP]))
        yield processes
        if any(process.poll() is not None for process in processes):
            raise Failure("a busy process ended before the last run", EXIT_FAILED)
    finally:
        for process in processes:
            process.kill()
        for process in processes:
            process.wait()


def load_average() -> list[float]:
    return [round(value, 2) for value in os.getloadavg()] if hasattr(os, "getloadavg") else []


def binary_digests(build_dir: Path) -> dict[str, str]:
    digests = {}
    for name in sorted({subject.binary for subject in SUBJECTS}):
        try:
            digests[name] = hashlib.sha256((build_dir / name).read_bytes()).hexdigest()
        except OSError as error:
            raise Failure(f"build {name} first: {error}", EXIT_UNREADABLE) from error
    return digests


def measure(build_dir: Path, output: Path, run_count: int, loaded: bool) -> int:
    build_dir = build_dir.resolve()
    manifest_path = output / "manifest.json"
    if manifest_path.exists():
        raise Failure(f"{manifest_path} already exists", EXIT_UNREADABLE)
    digests = binary_digests(build_dir)
    busy_count = (os.cpu_count() or 1) if loaded else 0
    runs = []
    load_before = load_average()
    with busy_processes(busy_count):
        for index in range(1, run_count + 1):
            for subject in SUBJECTS:
                runs.append(run_once(subject, build_dir, index))
        load_after = load_average()
    document = {
        "arm": "loaded" if loaded else "quiet",
        "host": {
            "model": read_or_unknown(["sysctl", "-n", "hw.model"]),
            "logical_cpus": os.cpu_count(),
            "os": platform.platform(),
        },
        "build_type": cmake_build_type(build_dir),
        "commit": read_or_unknown(["git", "rev-parse", "HEAD"]),
        "modified_files": read_or_unknown(
            ["git", "status", "--porcelain", "--untracked-files=no"]
        ).splitlines(),
        "binary_sha256": digests,
        "busy_processes": busy_count,
        "load_average_before": load_before,
        "load_average_after": load_after,
        "runs": runs,
    }
    output.mkdir(parents=True, exist_ok=True)
    if loaded:
        (output / "DIAGNOSTIC").write_text(
            f"measured beside {busy_count} busy processes; not timing evidence\n"
        )
    manifest_path.write_text(json.dumps(document, indent=2) + "\n")
    print(f"instruction-count: {len(runs)} runs in {manifest_path}")
    return 0


# --- Checking ---------------------------------------------------------------


def read_arm(records: Path, arm: str) -> tuple[dict, dict[str, list[dict]]]:
    """The manifest of one arm, and its compared runs by subject."""
    path = records / arm / "manifest.json"
    try:
        document = json.loads(path.read_text())
        if document["arm"] != arm:
            raise ValueError(f"records the {document['arm']} arm")
        compared = {}
        for subject in SUBJECTS:
            runs = [run for run in document["runs"] if run["subject"] == subject.name]
            if sorted(run["index"] for run in runs) != list(range(1, RULE_RUNS + 1)):
                raise ValueError(f"{subject.name} does not have runs 1 to {RULE_RUNS}")
            for run in runs:
                if run["argv"] != subject.argv or run["exit_code"] != 0:
                    raise ValueError(
                        f"{subject.name} run {run['index']} records {run['argv']} with exit "
                        f"{run['exit_code']}, not {subject.argv} with exit 0"
                    )
                if min(run["instructions"], run["cycles"], run["wall_seconds"]) <= 0:
                    raise ValueError(f"{subject.name} run {run['index']} has an empty reading")
            compared[subject.name] = [run for run in runs if run["index"] > 1]
        document["binary_sha256"].items()
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        raise Failure(f"{path}: {type(error).__name__}: {error}", EXIT_UNREADABLE) from error
    return document, compared


def spread(runs: list[dict], key: str) -> float:
    values = [run[key] for run in runs]
    return (max(values) - min(values)) / min(values)


def decide(quiet: dict[str, list[dict]], loaded: dict[str, list[dict]]) -> tuple[str, list[str]]:
    """The decision, and the lines of the results table behind it."""
    lines = [
        "| Subject | Instructions, loaded | Wall time, quiet | Steady "
        "| Instructions, quiet | Wall time, loaded |",
        "|---|---|---|---|---|---|",
    ]
    steady = True
    for subject in SUBJECTS:
        name = subject.name
        count_spread = spread(loaded[name], "instructions")
        wall_spread = spread(quiet[name], "wall_seconds")
        holds = count_spread < wall_spread
        if subject.fixed_work:
            steady = steady and holds
        verdict = ("yes" if holds else "no") if subject.fixed_work else "control"
        lines.append(
            f"| `{name}` | {count_spread:.2%} | {wall_spread:.2%} | {verdict} "
            f"| {spread(quiet[name], 'instructions'):.2%} "
            f"| {spread(loaded[name], 'wall_seconds'):.2%} |"
        )
    highest_default = max(run["instructions"] for run in loaded[DEFAULT_WORK])
    lowest_planted = min(run["instructions"] for run in loaded[PLANTED_WORK])
    sensitive = lowest_planted > highest_default
    lines += [
        "",
        f"Steady: {'yes' if steady else 'no'}",
        f"Sensitive: {'yes' if sensitive else 'no'} (loaded arm: lowest count with 1% more "
        f"work {lowest_planted:,}, highest without {highest_default:,})",
    ]
    return ("adopt" if steady and sensitive else "reject"), lines


def check(records: Path, doc: Path) -> int:
    quiet_document, quiet = read_arm(records, "quiet")
    loaded_document, loaded = read_arm(records, "loaded")
    if quiet_document["binary_sha256"] != loaded_document["binary_sha256"]:
        raise Failure("the two arms measured different executables", EXIT_UNREADABLE)
    try:
        text = doc.read_text()
    except OSError as error:
        raise Failure(f"cannot read the doc: {error}", EXIT_UNREADABLE) from error
    decision, lines = decide(quiet, loaded)
    print("\n".join(lines))
    print(f"Decision: {decision}")
    stated = re.findall(r"^Decision:\s*(.*?)\s*$", text, re.MULTILINE)
    if stated != [decision]:
        print(
            f"instruction-count: {doc} states {stated or 'no decision'}, "
            f"the records give '{decision}'",
            file=sys.stderr,
        )
        return EXIT_FAILED
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--check", nargs=2, type=Path, metavar=("RECORDS", "DOC"))
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--runs", type=int, default=RULE_RUNS)
    parser.add_argument("--load", action="store_true")
    options = parser.parse_args(argv)
    try:
        if options.check:
            return check(*options.check)
        if not options.build_dir or not options.output:
            parser.error("measuring needs --build-dir and --output")
        if options.runs < 1:
            parser.error("--runs must be at least 1")
        return measure(options.build_dir, options.output, options.runs, options.load)
    except Failure as error:
        print(f"instruction-count: {error}", file=sys.stderr)
        return error.code


if __name__ == "__main__":
    # A default SIGTERM would skip the cleanup that stops the busy processes.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(128 + signal.SIGTERM))
    raise SystemExit(main())
