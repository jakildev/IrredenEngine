"""Lower warning counts from the newest successful master linux-build job."""

import argparse
import json
import re
import sys
from pathlib import Path

from check_compiler_warnings import REPORT, TOTALS
from tighten_prefab_header_baseline import (
    DEFAULT_ROOT,
    Unreadable,
    gh_api,
    gh_rows,
    newest_green_job,
)

BASELINE = "scripts/compiler_warnings_baseline.json"
JOB = "linux-build"


def read_report(log):
    lines = [re.sub(r"^\ufeff?\d{4}-\d\d-\d\dT[\d:.]+Z ", "", line)
             for line in log.splitlines()]
    reports = [line[len(REPORT):] for line in lines if line.startswith(REPORT)]
    totals = [line for line in lines if line.startswith(TOTALS)]
    if len(reports) != 1 or len(totals) != 1:
        raise Unreadable("expected one report and one closing line")
    counts = json.loads(reports[0])
    if not isinstance(counts, dict) or not all(
        path and isinstance(flags, dict) and flags and all(
            flag.startswith("-W") and type(n) is int and n > 0 for flag, n in flags.items()
        ) for path, flags in counts.items()
    ):
        raise Unreadable("invalid warning counts")
    total = sum(sum(flags.values()) for flags in counts.values())
    if not re.fullmatch(rf"{TOTALS}{total} graded, \d+ ungraded, \d+ raised counts, "
                        r"\d+ new file/flag pairs", totals[0]):
        raise Unreadable("invalid or inconsistent warning totals")
    return counts


def seed_job(run):
    jobs = gh_rows(f"actions/runs/{run}/jobs?per_page=100", "jobs")
    for job in jobs:
        if job.get("name") == JOB:
            return job["id"]
    raise Unreadable(f"run {run} has no {JOB} job")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=DEFAULT_ROOT)
    parser.add_argument("--seed-run", type=int, help="initialize an empty baseline from a PR run")
    args = parser.parse_args(argv)
    baseline = args.root / BASELINE
    before = json.loads(baseline.read_text())
    seed = args.seed_run is not None
    if seed and before:
        parser.error("seeding requires an empty baseline")
    try:
        job = seed_job(args.seed_run) if seed else newest_green_job(JOB)
        measured = read_report(gh_api(f"actions/jobs/{job}/logs"))
    except (Unreadable, ValueError) as exc:
        print(f"compiler warning baseline unchanged: {exc}", file=sys.stderr)
        return int(seed)
    after = {}
    for path, flags in measured.items():
        for flag, count in flags.items():
            limit = before.get(path, {}).get(flag, 0)
            if seed or limit:
                after.setdefault(path, {})[flag] = count if seed else min(limit, count)
    if after != before:
        baseline.write_text(json.dumps(after, indent=2, sort_keys=True) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
