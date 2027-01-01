#!/usr/bin/env python3
"""Delete the prefab-header baseline lines the hosted job reported as stale.

Only GCC can tell which baselined headers still fail, so the list comes from
the log of the newest `prefab-header-compile` job that succeeded on master,
never from a compile here. The job is graded, not its run: the next push to
master cancels most runs after this job has finished.

A report that cannot be read whole leaves the baseline alone and exits 0, so
the other ratchets still tighten.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "fleet"))
import fleet_github  # noqa: E402

DEFAULT_ROOT = HERE.parent
BASELINE = "cmake/prefab_header_compile_baseline.txt"
REPO = "jakildev/IrredenEngine"
WORKFLOW = "engine-tests.yml"
JOB = "prefab-header-compile"
RUNS_READ = 30
API_TIMEOUT_SECONDS = 60

# The lines cmake/report_prefab_header_compile.cmake prints.
_TIMESTAMP_RE = re.compile(r"^\ufeff?\d{4}-\d\d-\d\dT[\d:.]+Z ")
_ENTRY_RE = re.compile(
    r"Stale prefab baseline entry: (.+) \((?:compiles|not a tracked prefab header)\)"
)
_TOTALS_RE = re.compile(
    r"Prefab header compile checked \d+ header\(s\): "
    r"\d+ compiled, \d+ GNU-baselined, (\d+) stale\."
)


class Unreadable(RuntimeError):
    pass


def gh_api(path: str) -> str:
    try:
        proc = fleet_github.run(
            ["api", f"repos/{REPO}/{path}"],
            capture_output=True,
            encoding="utf-8",
            errors="replace",
            timeout=API_TIMEOUT_SECONDS,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise Unreadable(f"{path}: {exc}") from exc
    if proc.returncode:
        raise Unreadable(f"{path}: {proc.stderr.strip() or 'gh failed'}")
    return proc.stdout


def gh_rows(path: str, key: str) -> list[dict]:
    """The response's list of objects, each with an integer id."""
    try:
        rows = json.loads(gh_api(path))[key]
    except (ValueError, KeyError, TypeError) as exc:
        raise Unreadable(f"{path}: unexpected response") from exc
    if not isinstance(rows, list) or not all(
        isinstance(row, dict) and isinstance(row.get("id"), int) for row in rows
    ):
        raise Unreadable(f"{path}: unexpected response")
    return rows


def newest_green_job(name: str = JOB) -> int:
    runs = gh_rows(
        f"actions/workflows/{WORKFLOW}/runs?branch=master&event=push&per_page={RUNS_READ}",
        "workflow_runs",
    )
    for run in runs:
        for job in gh_rows(f"actions/runs/{run['id']}/jobs?per_page=100", "jobs"):
            if job.get("name") == name and job.get("conclusion") == "success":
                return job["id"]
    raise Unreadable(f"no green {name} job in the newest {len(runs)} master run(s)")


def stale_entries(log: str) -> set[str]:
    entries = set()
    totals = []
    for raw in log.splitlines():
        line = _TIMESTAMP_RE.sub("", raw).rstrip()
        if match := _ENTRY_RE.fullmatch(line):
            entries.add(match[1])
        elif match := _TOTALS_RE.fullmatch(line):
            totals.append(int(match[1]))
    if len(totals) != 1:
        raise Unreadable(f"the job log has {len(totals)} closing line(s), expected 1")
    if totals[0] != len(entries):
        raise Unreadable(f"the job log counts {totals[0]} stale and names {len(entries)}")
    return entries


def without_entries(text: str, stale: set[str]) -> str:
    return "".join(
        line for line in text.splitlines(keepends=True) if line.strip() not in stale
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=DEFAULT_ROOT)
    args = parser.parse_args(argv)
    baseline = args.root / BASELINE
    before = baseline.read_bytes().decode("utf-8")
    try:
        stale = stale_entries(gh_api(f"actions/jobs/{newest_green_job()}/logs"))
    except Unreadable as exc:
        print(f"prefab-header baseline left as it is: {exc}", file=sys.stderr)
        return 0
    after = without_entries(before, stale)
    if after != before:
        baseline.write_bytes(after.encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
