#!/usr/bin/env python3
"""Print the moving-minus-frozen tables of README.md from the raw reports.

Usage: python3 breakdown.py [<matrix directory>]   (default: raw/ beside this file)

The first table of each pose comes from the stage-profiling-off reports and its
rows add up to the frame mean. The GPU stage table comes from the profiling-on
reports, whose rows are sampled and, where stages share the GPU, overlap.
"""

import re
import statistics
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "scripts" / "perf"))

from compare_perf_runs import parse_report  # noqa: E402

POSES = ("0", "sweep")
ARMS = ("", "-moving")
HOST_EVENT_BAND = 0.15
TOP_SYSTEMS = 5
MIN_STAGE_DELTA_MS = 0.02
VOXEL_SYSTEM = "SingleVoxelToCanvasFirst"
OCCLUSION_SYSTEM = "BuildLightOcclusionGrid"
REFRESH_SCOPE = f"{OCCLUSION_SYSTEM}::Refresh"
SETS_SYSTEM = "UpdateVoxelSetChildren"
OUTSIDE_SYSTEMS = "`update` outside its systems (start-up)"
SCOPE_RE = re.compile(r"^(\S+)\s+([\d.]+)\s+([\d.]+)\s+(\d+)$", re.MULTILINE)


def scope_rows(report):
    """CPU scope name -> (average ms per call, longest call in ms, calls)."""
    section = report.raw.split("--- CPU phase timing ---")[1].split("\n---")[0]
    return {
        name: (float(avg), float(longest), int(samples))
        for name, avg, longest, samples in SCOPE_RE.findall(section)
    }


def scopes_ms_per_frame(report):
    """CPU scope name -> ms per recorded frame (the report prints ms per call)."""
    return {
        name: avg * samples / report.recorded_frames
        for name, (avg, _, samples) in scope_rows(report).items()
    }


def terms(report):
    """Ordered term -> ms per frame. The unindented rows add up to `Frame`.

    The `update` scope encloses the update systems, so the scope less those
    systems shares no time with another CPU row.
    """
    frames = report.recorded_frames
    split = report.frame_split.ms
    scopes = scopes_ms_per_frame(report)
    systems = {(s.pipeline, s.name): s.total_ms / frames for s in report.systems}
    voxel = systems["RENDER", VOXEL_SYSTEM]
    occlusion = systems["RENDER", OCCLUSION_SYSTEM]
    sets = systems["RENDER", SETS_SYSTEM]
    outside_systems = scopes["update"] - split["UPDATE"]
    row = {"UPDATE systems": split["UPDATE"]}
    for (pipeline, name), ms in systems.items():
        if pipeline == "UPDATE":
            row[f"- {name}"] = ms
    row[OUTSIDE_SYSTEMS] = outside_systems
    row["RENDER systems"] = split["RENDER"]
    row["- `vs1_chunk_gate`"] = scopes["vs1_chunk_gate"]
    row["- `vs1_pos`"] = scopes["vs1_pos"]
    row[f"- rest of {VOXEL_SYSTEM}"] = voxel - scopes["vs1_chunk_gate"] - scopes["vs1_pos"]
    row[f"- `{REFRESH_SCOPE}`"] = scopes[REFRESH_SCOPE]
    row[f"- rest of {OCCLUSION_SYSTEM}"] = occlusion - scopes[REFRESH_SCOPE]
    row[f"- {SETS_SYSTEM}"] = sets
    row["- other render systems"] = split["RENDER"] - voxel - occlusion - sets
    row["INPUT systems"] = split["INPUT"]
    row["GPU (`commandBufferSpans`)"] = split["GPU"]
    row["Pacing"] = split["Pacing"]
    row["Remainder"] = split["Remainder"] - outside_systems
    row["Frame"] = split["Frame"]
    return row


def counters(report):
    frames = report.recorded_frames
    residents = report.static_residents
    update_calls = max(s.calls for s in report.systems if s.pipeline == "UPDATE")
    update_ms = report.frame_split.ms["UPDATE"] * frames
    steady = report.steady_frame_times_ms()
    steady_mean = statistics.mean(steady)
    ticks = report.frame_update_ticks
    copies = residents.position_copies
    longest_update = scope_rows(report)["update"][1]
    longest_systems = sum(s.max_ms for s in report.systems if s.pipeline == "UPDATE")
    return {
        "Fixed updates per frame, all frames": sum(ticks) / frames,
        "Fixed updates per frame, steady frames": statistics.mean(ticks[-len(steady) :]),
        "UPDATE systems, ms per update": update_ms / update_calls,
        "Position upload, MB per frame": residents.position_bytes / frames / 1e6,
        "Position copies per frame": 0.0 if copies is None else copies / frames,
        "Cull bound slots rebuilt per frame": residents.cull_slots / frames,
        "Cull write notifications per frame": residents.cull_write_notifications / frames,
        "Most frames in flight at a frame's start": report.input_latency.max_frames_in_flight,
        "Steady frame mean, ms": steady_mean,
        "First frame, all of it, ms per frame": report.frame_times_ms[0] / frames,
        "Longest `update` call less every system's longest call, ms per frame": max(
            0.0, longest_update - longest_systems
        )
        / frames,
        "Warm-up after the first frame, above the steady mean, ms per frame": sum(
            ms - steady_mean for ms in report.frame_times_ms[1 : report.warmup_frames]
        )
        / frames,
    }


def stage_means(reports):
    """GPU stage -> (exclusive ms pooled over every sample, samples)."""
    pooled = {}
    for report in reports:
        for stage in report.gpu_stages:
            total, samples = pooled.get(stage.name, (0.0, 0))
            pooled[stage.name] = (
                total + stage.avg_ms * stage.samples,
                samples + stage.samples,
            )
    return {name: (total / n, n) for name, (total, n) in pooled.items() if n}


def print_stages(frozen, moving):
    """Cost per sampled frame, as the report prints it: a frame that skips a stage is not a zero."""
    print("| GPU stage, exclusive ms (samples) | Frozen | Moving | Difference |")
    print("|---|---:|---:|---:|")
    for name in dict.fromkeys([*frozen, *moving]):
        a, b = frozen.get(name), moving.get(name)
        if a and b and abs(b[0] - a[0]) < MIN_STAGE_DELTA_MS:
            continue
        cells = [f"{x[0]:.3f} ({x[1]})" if x else "not run" for x in (a, b)]
        delta = f"{b[0] - a[0]:+.3f}" if a and b else "—"
        print(f"| {name} | {cells[0]} | {cells[1]} | {delta} |")
    print()


def mean_of(rows):
    keys = dict.fromkeys(key for row in rows for key in row)
    return {key: statistics.mean(row.get(key, 0.0) for row in rows) for key in keys}


def load(root, profiling, pose, arm):
    name = f"release-profiling-{profiling}-yaw{pose}{arm}"
    paths = sorted((root / name).glob("round-*/run-1.txt"))
    if not paths:
        raise SystemExit(f"no reports for {name} under {root}")
    return [parse_report(path, name) for path in paths]


def print_table(header, frozen, moving, digits=2):
    print(f"| {header} | Frozen | Moving | Difference |\n|---|---:|---:|---:|")
    for key in dict.fromkeys([*frozen, *moving]):
        a, b = frozen.get(key, 0.0), moving.get(key, 0.0)
        label = f"&nbsp;&nbsp;{key[2:]}" if key.startswith("- ") else key
        print(f"| {label} | {a:,.{digits}f} | {b:,.{digits}f} | {b - a:+,.{digits}f} |")
    print()


def print_pose(root, pose):
    off = [load(root, "off", pose, arm) for arm in ARMS]
    on = [load(root, "on", pose, arm) for arm in ARMS]
    print(f"### yaw {pose}\n")
    for profiling, pair in (("off", off), ("on", on)):
        for arm, reports in zip(("frozen", "moving"), pair):
            means = [report.frame.avg for report in reports]
            middle = statistics.median(means)
            event = any(abs(ms / middle - 1) > HOST_EVENT_BAND for ms in means)
            print(
                f"- profiling {profiling}, {arm}: round means "
                f"{' / '.join(f'{ms:.2f}' for ms in means)} ms"
                f"{' **HOST EVENT**' if event else ''}"
            )
    print()

    frozen, moving = (mean_of([terms(report) for report in reports]) for reports in off)
    updates = [f"- {s.name}" for s in off[1][0].systems if s.pipeline == "UPDATE"]
    by_delta = sorted(updates, key=lambda k: frozen.get(k, 0.0) - moving[k])
    top = set(by_delta[:TOP_SYSTEMS])
    rest = "- other update systems"
    for row in (frozen, moving):
        row[rest] = sum(row.pop(k, 0.0) for k in by_delta[TOP_SYSTEMS:])
    order = [
        "UPDATE systems",
        *[k for k in by_delta if k in top],
        rest,
        *[k for k in moving if k not in updates and k not in ("UPDATE systems", rest)],
    ]
    frozen = {k: frozen.get(k, 0.0) for k in order}
    moving = {k: moving[k] for k in order}
    for row in (frozen, moving):
        total = sum(v for k, v in row.items() if not k.startswith("- ") and k != "Frame")
        if abs(total - row["Frame"]) > 0.01:
            raise SystemExit(f"yaw {pose}: rows add to {total:.3f}, frame is {row['Frame']:.3f}")
    print_table("Term, ms per frame", frozen, moving)

    print_table("Counter", *(mean_of([counters(r) for r in reports]) for reports in off))

    print_stages(*(stage_means(reports) for reports in on))
    for arm, reports in zip(("frozen", "moving"), on):
        sums = [r.gpu_exclusive_sum_ms for r in reports]
        spans = [r.frame_split.ms["GPU"] for r in reports]
        print(
            f"- profiling on, {arm}: exclusive sum {statistics.mean(sums):.2f} ms, "
            f"`commandBufferSpans` {statistics.mean(spans):.2f} ms"
        )
    print()


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "raw"
    for pose in POSES:
        print_pose(root, pose)


if __name__ == "__main__":
    main()
