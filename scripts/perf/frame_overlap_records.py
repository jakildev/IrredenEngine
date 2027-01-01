#!/usr/bin/env python3
"""Summarize the per-frame overlap records of profile reports.

Reads the `--- Frame overlap records ---` section that a profile report
carries when frame timing was on, and prints one row per report: how the
steady frames started (joined / unpaced / short / long lead), the share whose
CPU work started on an efficiency core, and the predictor's CPU sample against
the main thread's on-CPU time, split by the core class each frame started on
and by the bytes it staged. Three columns read the GPU side: the time from the
predecessor's GPU end to this frame's submission (a queued frame counts as
zero), to its GPU begin, and the predecessor's submit-to-end minus the estimate
this frame's start read. The last four read input latency: the p99 over every
steady frame, the mean and p99 over the steady frames that ran an update tick,
and the number of steady frames that ran none. A frame without a tick keeps the
previous frame's input poll, so it reads one frame older.

The report supplies the validated host-specific efficiency-core set. An
explicit --efficiency-cores overrides it for older reports. A report whose
records sample no core (OpenGL) needs neither. `--json` writes the summaries
for a record.
"""

import argparse
import json
import re
import statistics
import sys
from pathlib import Path

from repeat_profile import percentile

SECTION = "--- Frame overlap records (per frame, in order; - = absent) ---"
TIMED_FRAMES = re.compile(r"^=== PROFILE REPORT \((\d+) frames\) ===$", re.M)
WARMUP_DIVISOR = 4
INTEGER_COLUMNS = {
    "frame", "updates", "staged_bytes", "in_flight_at_start", "start_wait_completed",
    "input_waits", "start_core", "cpu_bound", "left_in_flight", "present_core",
    "gpu_sample_limited",
}
TEXT_COLUMNS = {"start"}
START_MODES = ("joined", "unpaced", "short", "long")
PACED_STARTS = ("short", "long")
REPORTED_EFFICIENCY_CORES = re.compile(
    r"^Steady efficiency-core starts: \d+/\d+ \([\d.]+%\) cores=(\S+)$", re.M
)


def parse_cores(text: str) -> frozenset[int]:
    cores: set[int] = set()
    for part in text.split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            first, last = part.split("-", 1)
            cores.update(range(int(first), int(last) + 1))
        else:
            cores.add(int(part))
    return frozenset(cores)


def reported_efficiency_cores(text: str) -> frozenset[int] | None:
    matched = REPORTED_EFFICIENCY_CORES.search(text)
    return parse_cores(matched.group(1)) if matched else None


def parse_value(column: str, token: str):
    if token == "-":
        return None
    if column in TEXT_COLUMNS:
        return token
    if column in INTEGER_COLUMNS:
        return int(token)
    return float(token)


def parse_rows(text: str) -> list[dict]:
    """The section's rows as dicts keyed by its header; absent fields are None.

    A report without the section yields no rows. A row whose field count
    differs from the header's is a malformed report, not a short frame.
    """
    lines = text.splitlines()
    try:
        start = lines.index(SECTION)
    except ValueError:
        return []
    header = lines[start + 1].split()
    records = []
    for line in lines[start + 2:]:
        if not line.strip():
            break
        tokens = line.split()
        if len(tokens) != len(header):
            raise ValueError(
                f"frame overlap row has {len(tokens)} fields, header has {len(header)}: {line}"
            )
        records.append({column: parse_value(column, token)
                        for column, token in zip(header, tokens)})
    return records


def parse_records(text: str) -> list[dict]:
    """parse_rows(), refusing rows that cannot be joined to the timed frames.

    Every timed frame has a row, so fewer rows than the report's timed frames
    means the latency series started a frame late and each row carries the
    preceding frame's frame_ms, updates and staged_bytes.
    """
    records = parse_rows(text)
    timed = TIMED_FRAMES.search(text)
    if records and timed and len(records) < int(timed.group(1)):
        raise ValueError(
            f"{len(records)} frame overlap rows for {timed.group(1)} timed frames: "
            "the rows do not start on the first timed frame"
        )
    return records


def mean(values: list[float]) -> float | None:
    return statistics.fmean(values) if values else None


def p99(values: list[float]) -> float | None:
    return percentile(values, 99) if values else None


def share(count: int, total: int) -> float | None:
    return count / total if total else None


def steady(records: list[dict]) -> list[dict]:
    return records[len(records) // WARMUP_DIVISOR:]


def core_class(record: dict, efficiency_cores: frozenset[int]) -> str | None:
    core = record["start_core"]
    if core is None:
        return None
    return "efficiency" if core in efficiency_cores else "performance"


def presented_values(records: list[dict], column: str) -> list[float]:
    return [r[column] for r in records if r[column] is not None]


def gpu_values(records: list[dict], column: str) -> list[float]:
    """presented_values() for a column that older reports do not carry."""
    return [r[column] for r in records if r.get(column) is not None]


def worst_late_start(records: list[dict]) -> float | None:
    """The latest paced start against the end of the GPU frame it waited on;
    zero when every such start was early. None when no paced start has a reading:
    a report written before the column, or a run with overlap off."""
    readings = [r["start_after_gpu_end_ms"] for r in records
                if r["start"] in PACED_STARTS and r.get("start_after_gpu_end_ms") is not None]
    return max(0.0, *readings) if readings else None


def limited_samples(records: list[dict]) -> int | None:
    readings = gpu_values(records, "gpu_sample_limited")
    return sum(readings) if readings else None


def summarize(records: list[dict], efficiency_cores: frozenset[int]) -> dict:
    """Steady-frame summary of one run's records.

    Frames without an overlap record (start None) count toward the frames but
    toward no mode; frames without a core sample count toward no core class.
    """
    frames = steady(records)
    recorded = [r for r in frames if r["start"] is not None]
    modes = {mode: sum(r["start"] == mode for r in recorded) for mode in START_MODES}
    cored = [r for r in recorded if r["start_core"] is not None]
    by_class: dict[str, dict] = {}
    for label in ("performance", "efficiency"):
        group = [r for r in cored if core_class(r, efficiency_cores) == label]
        by_class[label] = {
            "frames": len(group),
            "cpu_sample_ms": mean(presented_values(group, "cpu_sample_ms")),
            "on_cpu_ms": mean(presented_values(group, "on_cpu_ms")),
            "staged_bytes": mean([r["staged_bytes"] for r in group
                                  if r["staged_bytes"] is not None]),
            "input_to_present_ms": mean(presented_values(group, "input_to_present_ms")),
        }
    staged = sorted(r["staged_bytes"] for r in cored if r["staged_bytes"] is not None)
    median_staged = staged[len(staged) // 2] if staged else None
    by_staging: dict[str, dict] = {}
    if median_staged is not None:
        for label in ("performance", "efficiency"):
            for half, keep in (("low", lambda b: b < median_staged),
                               ("high", lambda b: b >= median_staged)):
                group = [r for r in cored
                         if core_class(r, efficiency_cores) == label
                         and r["staged_bytes"] is not None and keep(r["staged_bytes"])]
                by_staging[f"{label}/{half}"] = {
                    "frames": len(group),
                    "on_cpu_ms": mean(presented_values(group, "on_cpu_ms")),
                    "staged_bytes": mean([r["staged_bytes"] for r in group]),
                }
    predicted = [
        prior["submit_to_end_ms"] - current["gpu_est_ms"]
        for prior, current in zip(records, records[1:])
        if current["frame"] >= frames[0]["frame"]
        and prior.get("submit_to_end_ms") is not None and current["gpu_est_ms"] is not None
    ]
    latencies = presented_values(frames, "input_to_present_ms")
    updated_latencies = presented_values(
        [r for r in frames if r["updates"]], "input_to_present_ms")
    efficiency_starts = sum(core_class(r, efficiency_cores) == "efficiency" for r in cored)
    return {
        "steady_frames": len(frames),
        "recorded_frames": len(recorded),
        "start_modes": modes,
        "long_lead_share": share(modes["long"], len(recorded)),
        "efficiency_start_share": share(efficiency_starts, len(cored)),
        "efficiency_present_share": share(
            sum(r["present_core"] is not None and r["present_core"] in efficiency_cores
                for r in recorded),
            sum(r["present_core"] is not None for r in recorded),
        ),
        "frame_ms": mean(presented_values(frames, "frame_ms")),
        "submit_to_end_ms": mean(gpu_values(frames, "submit_to_end_ms")),
        "submit_gap_ms": mean([max(v, 0.0) for v in
                               gpu_values(frames, "submit_after_prior_end_ms")]),
        "gpu_idle_ms": mean([max(v, 0.0) for v in
                             gpu_values(frames, "begin_after_prior_end_ms")]),
        "gpu_prediction_error_ms": mean(predicted),
        "start_wait_completed": sum(r["start_wait_completed"] == 1 for r in recorded),
        "cpu_sample_ms": mean(presented_values(recorded, "cpu_sample_ms")),
        "cpu_estimate_ms": mean(presented_values(recorded, "cpu_est_after_ms")),
        "on_cpu_ms": mean(presented_values(recorded, "on_cpu_ms")),
        "start_wait_ms": mean(presented_values(recorded, "start_wait_ms")),
        "input_wait_ms": mean(presented_values(recorded, "input_wait_ms")),
        "submit_join_ms": mean(presented_values(recorded, "submit_join_ms")),
        "serialize_join_ms": mean(presented_values(recorded, "serialize_join_ms")),
        "drawable_wait_ms": mean(presented_values(frames, "drawable_wait_ms")),
        "staged_bytes": mean([r["staged_bytes"] for r in frames
                              if r["staged_bytes"] is not None]),
        "in_flight_starts": sum((r["in_flight_at_start"] or 0) > 0 for r in frames),
        "left_in_flight": sum(r["left_in_flight"] == 1 for r in recorded),
        "input_to_present_ms": mean(latencies),
        "input_to_present_p99_ms": p99(latencies),
        "updated_input_to_present_ms": mean(updated_latencies),
        "updated_input_to_present_p99_ms": p99(updated_latencies),
        "frames_without_update": sum(r["updates"] == 0 for r in frames),
        "worst_late_start_ms": worst_late_start(frames),
        "gpu_samples_limited": limited_samples(frames),
        "median_staged_bytes": median_staged,
        "by_core_class": by_class,
        "by_core_class_and_staging": by_staging,
    }


def fmt(value, digits: int = 3) -> str:
    if value is None:
        return "-"
    if isinstance(value, float):
        return f"{value:.{digits}f}"
    return str(value)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("reports", nargs="+", type=Path)
    parser.add_argument("--efficiency-cores", type=parse_cores,
                        help="override the report's validated efficiency-core ids")
    parser.add_argument("--json", type=Path, help="write the summaries here")
    args = parser.parse_args(argv)

    summaries = {}
    print("report steady modes(j/u/s/l) e_start p_cpu_sample p_on_cpu e_on_cpu "
          "on_cpu staged_kb in_flight latency submit_gap gpu_idle gpu_error "
          "latency_p99 updated_latency updated_latency_p99 no_update")
    for path in args.reports:
        text = path.read_text()
        records = parse_records(text)
        if not records:
            print(f"{path}: no frame overlap records", file=sys.stderr)
            return 2
        efficiency_cores = args.efficiency_cores or reported_efficiency_cores(text)
        if efficiency_cores is None and all(r["start_core"] is None for r in records):
            efficiency_cores = frozenset()
        if efficiency_cores is None:
            print(f"{path}: no validated efficiency-core ids", file=sys.stderr)
            return 2
        summary = summarize(records, efficiency_cores)
        summaries[str(path)] = summary
        modes = summary["start_modes"]
        classes = summary["by_core_class"]
        print(" ".join([
            str(path),
            str(summary["steady_frames"]),
            "/".join(str(modes[m]) for m in START_MODES),
            fmt(summary["efficiency_start_share"]),
            fmt(classes["performance"]["cpu_sample_ms"]),
            fmt(classes["performance"]["on_cpu_ms"]),
            fmt(classes["efficiency"]["on_cpu_ms"]),
            fmt(summary["on_cpu_ms"]),
            fmt(summary["staged_bytes"] / 1024 if summary["staged_bytes"] is not None else None, 1),
            str(summary["in_flight_starts"]),
            fmt(summary["input_to_present_ms"]),
            fmt(summary["submit_gap_ms"]),
            fmt(summary["gpu_idle_ms"]),
            fmt(summary["gpu_prediction_error_ms"]),
            fmt(summary["input_to_present_p99_ms"]),
            fmt(summary["updated_input_to_present_ms"]),
            fmt(summary["updated_input_to_present_p99_ms"]),
            str(summary["frames_without_update"]),
        ]))
    if args.json:
        args.json.write_text(json.dumps(summaries, indent=2, sort_keys=True) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
