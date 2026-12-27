"""Host pressure, sampled once per dispatcher tick. Readers never advance the gate."""

import ctypes
import json
import math
import os
import statistics
import sys
import time
from dataclasses import dataclass
from pathlib import Path

from fleet_runtime import atomic_json


@dataclass
class Reading:
    at: int
    awake: float
    load: float | None
    cores: int | None
    offered: int | None
    bound: float
    high_since: int | None = None
    pressure_since: int | None = None
    closed_since: int | None = None

    def follows(self, prev):
        # CLOCK_MONOTONIC excludes suspend on Linux and mach_absolute_time
        # excludes sleep on macOS. Allow for whole-second wall timestamps.
        return (prev is not None and self.at >= prev.at and self.awake >= prev.awake
                and abs((self.at - prev.at) - (self.awake - prev.awake)) <= 2)


def offered_cores():
    if "FLEET_LOAD_OFFERED" in os.environ:
        return int(os.environ["FLEET_LOAD_OFFERED"])
    if sys.platform != "darwin":
        return None
    mask = ctypes.c_uint64()
    size = ctypes.c_size_t(ctypes.sizeof(mask))
    if ctypes.CDLL(None).sysctlbyname(b"kern.sched_recommended_cores", ctypes.byref(mask),
                                      ctypes.byref(size), None, 0) == 0:
        return mask.value.bit_count()
    return None


def current():
    value = os.environ.get("FLEET_LOAD_AVG")
    try:
        load = os.getloadavg()[0] if value is None else float(value)
    except (AttributeError, OSError, ValueError):
        load = None
    cores = int(os.environ.get("FLEET_LOAD_CORES", "0")) or os.cpu_count()
    return load if load is not None and math.isfinite(load) else None, cores, offered_cores()


def history(state, now):
    try:
        rows = json.loads((state / "host-load.json").read_text())
        readings = [Reading(**row) for row in rows]
        for r in readings:
            if not all(isinstance(x, (int, float)) and math.isfinite(x)
                       for x in (r.at, r.awake, r.bound, r.load, r.cores, r.offered,
                                 r.high_since, r.pressure_since, r.closed_since) if x is not None):
                return []
            if None in (r.at, r.awake, r.bound):
                return []
        return [r for r in readings if now - 3600 <= r.at <= now]
    except (OSError, ValueError, TypeError, OverflowError):
        return []


def advance(row, prev, delay):
    if row.load is None or row.bound <= 0:
        return
    if not row.follows(prev) or row.bound != prev.bound:
        prev = None
    if row.load >= row.bound:
        row.high_since = prev.high_since if prev and prev.high_since is not None else row.at
        if row.at - row.high_since >= delay:
            row.pressure_since = row.at
    if prev and prev.pressure_since is not None and row.load >= row.bound * 0.75:
        row.pressure_since = prev.pressure_since


def update(state, now, *, launched=False):
    rows = history(state, now)
    prev = rows[-1] if rows else None
    if launched:
        # A launch reached the floor during fan-out. Amend this tick in place.
        if not prev or prev.pressure_since is None:
            return "open"
        row = prev
    else:
        load, cores, offered = current()
        ratio = float(os.environ.get("FLEET_LOAD_RATIO", "2"))
        awake = float(os.environ.get("FLEET_LOAD_AWAKE", time.monotonic()))
        row = Reading(now, awake, load, cores, offered, ratio * (cores or 0))
        advance(row, prev, int(os.environ.get("FLEET_LOAD_SECONDS", "60")))
        rows.append(row)
    floor = int(os.environ.get("FLEET_LOAD_FLOOR", "2"))
    remaining = floor - sum(1 for p in (state / "dispatch").glob("*.json") if p.is_file())
    if row.pressure_since is not None and remaining <= 0:
        row.closed_since = (prev.closed_since if row.follows(prev) and prev.closed_since is not None
                            else row.at)
    atomic_json(state / "host-load.json", [vars(r) for r in rows])
    if row.pressure_since is None:
        return "open"
    age = row.at - row.pressure_since
    return f"floor:{remaining}:{age}" if remaining > 0 else f"closed:{age}"


def report(state, now):
    rows = history(state, now)
    load, cores, offered = current()
    recent = [r for r in rows if r.at > now - 600 and r.offered is not None and r.cores]
    loads = [r.load for r in rows if r.load is not None]
    high = sum(r.high_since is not None for r in rows)
    closed = longest = 0
    start = prev = None
    for r in rows:
        if not r.follows(prev):
            start = None
        elif prev.closed_since is not None:
            closed += r.at - prev.at
        if r.high_since is not None and r.cores and r.offered == r.cores:
            if start is None:
                start = r.at
            longest = max(longest, r.at - start)
        else:
            start = None
        prev = r
    return {
        "load": load, "cores": cores, "offered": offered,
        "gate": "closed" if rows and rows[-1].closed_since is not None else "open",
        "withheld": sum(r.offered < r.cores for r in recent) > len(recent) / 2,
        "hour": {
            "samples": len(loads), "median": statistics.median(loads) if loads else None,
            "maximum": max(loads, default=None),
            "high_share": high / len(loads) if loads else None,
            "closed_seconds": closed, "longest_high_all_offered_seconds": longest,
            "readings": [vars(r) for r in rows],
        },
    }


def describe(data):
    def show(x):
        return "unavailable" if x is None else str(x)
    return (f"Host load (1m): {show(data['load'])} cores={show(data['cores'])} "
            f"offered={show(data['offered'])} gate={data['gate']}")


if __name__ == "__main__":
    state = Path(os.environ["FLEET_STATE_DIR"])
    now = int(sys.argv[2])
    if sys.argv[1] == "status":
        rows = history(state, now)
        print("closed:host load" if rows and rows[-1].closed_since is not None else "open")
    else:
        try:
            print(update(state, now, launched=sys.argv[1] == "launched"))
        except (OSError, ValueError, OverflowError):
            print("open")
