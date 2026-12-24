"""Run one fleet-run invocation and append its host/dispatch witness atomically."""

from __future__ import annotations

import fcntl
import json
import os
import platform
import re
import subprocess
import sys
import time
from pathlib import Path

from fleet_perf_capture import live_dispatches, utc_now


def cpu_sample() -> dict[str, float | str]:
    if platform.system() != "Darwin":
        return {"source": "unavailable", "busy_percent": -1.0, "idle_percent": -1.0}
    result = subprocess.run(
        ["/usr/bin/top", "-l", "2", "-s", "1", "-n", "0"],
        check=True,
        capture_output=True,
        text=True,
        timeout=5,
    )
    rows = re.findall(r"CPU usage: .*?([0-9.]+)% idle", result.stdout)
    if not rows:
        raise RuntimeError("top did not emit a CPU usage row")
    idle = float(rows[-1])
    return {"source": "top-1s", "busy_percent": round(100.0 - idle, 2), "idle_percent": idle}


def append_row(path: Path, row: dict[str, object]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a") as output:
        fcntl.flock(output, fcntl.LOCK_EX)
        output.write(json.dumps(row, sort_keys=True) + "\n")
        output.flush()
        os.fsync(output.fileno())
        fcntl.flock(output, fcntl.LOCK_UN)


def main(argv: list[str]) -> int:
    if not argv or argv[0] != "--" or len(argv) < 2:
        print("usage: fleet_perf_witness.py -- <ir-run> [args...]", file=sys.stderr)
        return 2
    output = os.environ.get("FLEET_PERF_WITNESS_FILE")
    run_prefix = os.environ.get("FLEET_PERF_RUN_ID")
    dispatch_dir = os.environ.get("FLEET_DISPATCH_DIR")
    if not output or not run_prefix or not dispatch_dir:
        print("fleet_perf_witness: witness environment is incomplete", file=sys.stderr)
        return 2
    before = live_dispatches(Path(dispatch_dir))
    observed = set(before)
    sample = cpu_sample()
    started_at = utc_now()
    started = time.monotonic()
    process = subprocess.Popen(argv[1:])
    while process.poll() is None:
        observed.update(live_dispatches(Path(dispatch_dir)))
        time.sleep(0.25)
    status = process.returncode
    after = live_dispatches(Path(dispatch_dir))
    observed.update(after)
    run_id = f"{run_prefix}-{time.time_ns()}"
    append_row(
        Path(output),
        {
            "run_id": run_id,
            "argv": [Path(argv[1]).name, *argv[2:]],
            "started_at": started_at,
            "duration_seconds": round(time.monotonic() - started, 3),
            "cpu": sample,
            "dispatch_before": before,
            "dispatch_after": after,
            "overlap": sorted(observed),
            "exit_code": status,
        },
    )
    return status


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
