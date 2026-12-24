#!/usr/bin/env python3
"""Tables for the presented-correction record.

Usage: analyze.py [--details] [--json <summary.json>]

Reads raw/<batch>/r<round>/<scene>-<arm>/{run-1.txt,manifest.json} beside this
file and host-state.txt, refuses a run that is not the binary, scene and
command its folder names, and prints the README's tables. --details adds one
row per run; --json writes every per-run reading and paired delta.

A fresh-input frame ran at least one fixed update, so it presents its own
poll; a stale frame ran none and presents an earlier update's poll.
"""

import argparse
import json
import re
import statistics as st
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[3] / "scripts/perf"))
from compare_perf_runs import parse_report  # noqa: E402
from frame_overlap_records import parse_records, steady, summarize  # noqa: E402

# Apple M4 Max, 10 performance and 4 efficiency cores.
EFFICIENCY_CORES = frozenset({0, 1, 2, 3})
SLOW_SHARE = 0.05

SCENE_ENTITY_COUNT = {"million": 1000000, "cpu": 262144}
BINARIES = {
    "parent": ("fcfed9d0f", "ced1dc5636b3"),
    "head": ("31c462422", "a06b1eabb1a5"),
}
BATCH_RUNS = {
    "phase0": 24,
    "presented-million": 180,
    "presented-cpu": 30,
    "offscreen-0": 60,
    "offscreen-45": 60,
    "offscreen-cpu": 10,
}
# The committed input-latency noise bounds, in ms.
BOUNDS = {
    "million": {"mean": 0.118, "p99": 0.361, "frame": 0.160},
    "cpu": {"mean": 0.140, "p99": 2.119, "frame": 0.370},
}


def p99(values):
    """The profile report's percentile: the sorted value at n * 99 / 100."""
    ordered = sorted(values)
    return ordered[min(len(ordered) * 99 // 100, len(ordered) - 1)]


def latency_rows(frames):
    """All, fresh and stale steady-frame input_to_present means and p99s."""
    groups = {
        "all": frames,
        "fresh": [r for r in frames if r["updates"] > 0],
        "stale": [r for r in frames if r["updates"] == 0],
    }
    rows = {}
    for name, group in groups.items():
        values = [r["input_to_present_ms"] for r in group if r["input_to_present_ms"] is not None]
        rows[name] = {
            "frames": len(values),
            "mean": st.fmean(values) if values else None,
            "p99": p99(values) if values else None,
        }
    return rows


def check_manifest(path, manifest, batch, arm):
    """The run is clean and is the binary and command its folder names."""
    binary, mode = arm.split("-")
    commit, sha = BINARIES[binary]
    run = manifest["runs"][0]
    command = manifest["command"]
    problems = []
    if not run["clean"] or run["exit_code"] != 0:
        problems.append("not a clean exit")
    if run["quiet"] not in ("unknown", "guarded"):
        problems.append(f"quiet={run['quiet']}")
    if manifest["changes"]:
        problems.append("built from a dirty tree")
    if not manifest["head"].startswith(commit) or not manifest["binary_sha256"].startswith(sha):
        problems.append(f"not the {binary} binary")
    if ("background" in command) == batch.startswith("offscreen"):
        problems.append("window mode does not match the batch")
    # --yaw takes radians: the batch's 45 is a 58.31 degree pose.
    if run["yaw_first_deg"] != (58.31 if batch == "offscreen-45" else 0.0):
        problems.append("yaw does not match the batch")
    if command[-1].endswith("-blocking.lua") != (mode == "blocking"):
        problems.append("config preset does not match the arm")
    if problems:
        raise SystemExit(f"{path}: {'; '.join(problems)}")


def run_reading(report_path):
    text = report_path.read_text()
    batch = report_path.parents[2].name
    scene, arm = report_path.parent.name.split("-", 1)
    manifest = json.loads((report_path.parent / "manifest.json").read_text())
    check_manifest(report_path, manifest, batch, arm)
    count = int(re.search(r"^Workload: .*\bentity_count=(\d+)", text, re.M).group(1))
    if count != SCENE_ENTITY_COUNT[scene]:
        raise SystemExit(f"{report_path}: entity_count={count}, not the {scene} scene")

    report = parse_report(report_path, report_path.parent.name)
    records = parse_records(text)
    timed = int(re.search(r"^=== PROFILE REPORT \((\d+) frames\) ===$", text, re.M).group(1))
    if len(records) != timed:
        raise SystemExit(f"{report_path}: {len(records)} overlap rows for {timed} timed frames")
    frames = steady(records)
    rows = latency_rows(frames)
    # The records and the report's own row must be the same population.
    reported = report.input_latency.metrics["input_to_present"]
    for stat, value in (("mean", reported.mean), ("p99", reported.p99)):
        if abs(rows["all"][stat] - value) > 0.0015:
            raise SystemExit(f"{report_path}: record {stat} {rows['all'][stat]:.4f}, report {value:.4f}")

    starts = re.search(r"Steady frames starting with GPU work in flight: (\d+)/(\d+)", text)
    first_short = next((r["frame"] for r in records if r["start"] == "short"), None)
    skipped = re.search(r"^skippedFrames\s+(\d+)", text, re.M)
    summary = summarize(records, EFFICIENCY_CORES)
    return {
        "latency": rows,
        "steady_frame_mean": report.steady_frame.avg,
        "update_share": rows["fresh"]["frames"] / rows["all"]["frames"],
        "gpu_work_in_flight_starts": [int(starts.group(1)), int(starts.group(2))],
        "max_frames_in_flight": report.input_latency.max_frames_in_flight,
        "mid_frame_drains": int(re.search(r"Mid-frame GPU drains: (\d+)", text).group(1)),
        "skipped_frames": int(skipped.group(1)) if skipped else None,
        "has_drawable_wait": "presented_drawable_wait_ms" in text,
        "first_cpu_estimate_ms": records[0]["cpu_est_ms"],
        "first_short_frame": first_short,
        "start_modes": summary["start_modes"],
        "efficiency_start_share": summary["efficiency_start_share"],
        "cpu_sample_ms": summary["cpu_sample_ms"],
        "cpu_estimate_ms": summary["cpu_estimate_ms"],
        "quiet": manifest["runs"][0]["quiet"],
    }


def slow(run):
    return run["efficiency_start_share"] > SLOW_SHARE


def load(batch):
    runs = {}
    for report in sorted((HERE / "raw" / batch).glob("r*/*/run-1.txt")):
        rnd = int(report.parents[1].name[1:])
        runs[rnd, report.parent.name.split("-", 1)[1]] = run_reading(report)
    if len(runs) != BATCH_RUNS[batch]:
        raise SystemExit(f"{batch}: {len(runs)} runs, expected {BATCH_RUNS[batch]}")
    return runs


def arm_runs(runs, arm):
    return {rnd: r for (rnd, name), r in sorted(runs.items()) if name == arm}


def fmt(value, digits=3):
    return "-" if value is None else f"{value:.{digits}f}"


def arm_table(runs, arms):
    print(
        "| Arm | Runs | Slow runs | Steady frames in long lead | Latency mean | p99 | Fresh mean | "
        "Fresh p99 | Stale mean | Update share | Steady frame mean | GPU-work starts | "
        "Max in flight | Drains | Skipped |"
    )
    print("|---|" + "---:|" * 14)
    for arm in arms:
        rows = list(arm_runs(runs, arm).values())
        starts = [sum(r["gpu_work_in_flight_starts"][i] for r in rows) for i in (0, 1)]
        skipped = [r["skipped_frames"] for r in rows if r["skipped_frames"] is not None]

        def latency(population, stat):
            return fmt(st.fmean(r["latency"][population][stat] for r in rows))

        print(
            f"| {arm} | {len(rows)} | {sum(map(slow, rows))} | "
            f"{sum(r['start_modes']['long'] for r in rows)} | {latency('all', 'mean')} | "
            f"{latency('all', 'p99')} | {latency('fresh', 'mean')} | {latency('fresh', 'p99')} | "
            f"{latency('stale', 'mean')} | {st.fmean(r['update_share'] for r in rows):.4f} | "
            f"{fmt(st.fmean(r['steady_frame_mean'] for r in rows))} | "
            f"{starts[0]}/{starts[1]} ({100 * starts[0] / starts[1]:.2f}%) | "
            f"{max(r['max_frames_in_flight'] for r in rows)} | "
            f"{sum(r['mid_frame_drains'] for r in rows)} | {sum(skipped) if skipped else '-'} |"
        )


READINGS = (
    ("all frames, latency mean", "mean", lambda r: r["latency"]["all"]["mean"]),
    ("all frames, latency p99", "p99", lambda r: r["latency"]["all"]["p99"]),
    ("fresh-input frames, latency mean", "mean", lambda r: r["latency"]["fresh"]["mean"]),
    ("fresh-input frames, latency p99", "p99", lambda r: r["latency"]["fresh"]["p99"]),
    ("steady frame mean", "frame", lambda r: r["steady_frame_mean"]),
)


def paired(runs, arm, against, read, rounds=None):
    """Mean and standard error of the per-round (arm - against) deltas."""
    a, b = arm_runs(runs, arm), arm_runs(runs, against)
    deltas = [read(a[rnd]) - read(b[rnd]) for rnd in a if rounds is None or rnd in rounds]
    return {
        "rounds": len(deltas),
        "mean": st.fmean(deltas),
        "se": st.stdev(deltas) / len(deltas) ** 0.5,
    }


def paired_table(runs, scene, arm, against, windows, graded=True):
    print(f"\n{arm} minus {against}, paired by round, in ms:\n")
    names = [name for name, _ in windows]
    print(f"| Reading | Bound | {' | '.join(names)} |" + (" Grade |" if graded else ""))
    print("|---|---:|" + "---:|" * len(names) + ("---|" if graded else ""))
    out = {}
    for label, bound_key, read in READINGS:
        cells = [paired(runs, arm, against, read, rounds) for _, rounds in windows]
        bound = BOUNDS[scene][bound_key]
        out[label] = dict(zip(names, cells))
        row = " | ".join(f"{c['mean']:+.3f} ± {c['se']:.3f}" for c in cells)
        grade = ""
        if graded:
            over = cells[0]["mean"] - bound
            grade = f" over by {over:.3f} |" if over > 0 else " within |"
        print(f"| {label} | {bound:.3f} | {row} |{grade}")
    return out


def slow_table(runs, arms, against=None):
    print("| Arm | Round | Efficiency-core starts | Steady frames in long lead | First short-lead frame | "
          "Latency mean |" + (f" Minus the round's {against} |" if against else ""))
    print("|---|---:|---:|---:|---:|---:|" + ("---:|" if against else ""))
    reference = arm_runs(runs, against) if against else {}
    for arm in arms:
        for rnd, r in arm_runs(runs, arm).items():
            if not slow(r):
                continue
            mean = r["latency"]["all"]["mean"]
            delta = f" {mean - reference[rnd]['latency']['all']['mean']:+.3f} |" if against else ""
            print(
                f"| {arm} | {rnd} | {100 * r['efficiency_start_share']:.0f}% | "
                f"{r['start_modes']['long']}/{sum(r['start_modes'].values())} | "
                f"{'none' if r['first_short_frame'] is None else r['first_short_frame']} | {mean:.3f} |{delta}"
            )


def details_table(runs):
    print("| Round | Arm | Latency mean | p99 | Fresh mean | Fresh p99 | Steady frame | Update share | "
          "GPU-work starts | Efficiency-core share | Opening estimate | First short | Steady starts j/u/s/l | "
          "CPU sample | CPU estimate |")
    print("|---:|---|" + "---:|" * 13)
    for (rnd, arm), r in sorted(runs.items()):
        starts, modes = r["gpu_work_in_flight_starts"], r["start_modes"]
        print(
            f"| {rnd} | {arm} | {fmt(r['latency']['all']['mean'])} | {fmt(r['latency']['all']['p99'])} | "
            f"{fmt(r['latency']['fresh']['mean'])} | {fmt(r['latency']['fresh']['p99'])} | "
            f"{fmt(r['steady_frame_mean'], 2)} | {r['update_share']:.4f} | {starts[0]}/{starts[1]} | "
            f"{r['efficiency_start_share']:.2f} | {fmt(r['first_cpu_estimate_ms'])} | "
            f"{'-' if r['first_short_frame'] is None else r['first_short_frame']} | "
            f"{modes['joined']}/{modes['unpaced']}/{modes['short']}/{modes['long']} | "
            f"{fmt(r['cpu_sample_ms'])} | {fmt(r['cpu_estimate_ms'])} |"
        )


HOST_RUN = re.compile(r"^RUN (\S+) r(\d+) (\S+) rc=0 .* ([\d.]+)% idle \] agents=(\d+) RESULT=CLEAN$")


def host_state_table():
    batches = {}
    for line in (HERE / "host-state.txt").read_text().splitlines():
        kind, batch, *rest = line.split()
        if kind == "BATCH-START":
            batches[batch] = {"start": rest[0], "idle": [], "agents": []}
        elif kind == "BATCH-END":
            batches[batch]["end"] = rest[0]
        else:
            found = HOST_RUN.match(line)
            if not found:
                raise SystemExit(f"host-state.txt: unreadable or unclean run: {line}")
            batches[batch]["idle"].append(float(found.group(4)))
            batches[batch]["agents"].append(int(found.group(5)))
    if sum(len(b["idle"]) for b in batches.values()) != sum(BATCH_RUNS.values()):
        raise SystemExit("host-state.txt does not cover every run")
    print("| Batch | Start to end (UTC) | Runs | CPU idle before a run | Runs ending with a fleet agent up |")
    print("|---|---|---:|---:|---:|")
    for name, b in batches.items():
        print(f"| {name} | {b['start']} to {b['end'][11:]} | {len(b['idle'])} | "
              f"{min(b['idle']):.1f}–{max(b['idle']):.1f}% | {sum(a > 0 for a in b['agents'])} |")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--details", action="store_true", help="print one row per run")
    parser.add_argument("--json", type=Path, help="write every reading here")
    args = parser.parse_args()

    corpus = {batch: load(batch) for batch in BATCH_RUNS}
    quiet = sorted({r["quiet"] for runs in corpus.values() for r in runs.values()})
    print(f"{sum(map(len, corpus.values()))} runs, all clean, quiet verdicts: {', '.join(quiet)}\n")
    print("## Host state\n")
    host_state_table()
    summary = {"runs": {}, "paired": {}}
    overlap = ("parent-overlap", "head-overlap")

    for batch, runs in corpus.items():
        scene = "cpu" if batch.endswith("cpu") else "million"
        presented = not batch.startswith("offscreen")
        arms = overlap + (("head-blocking",) if (1, "head-blocking") in runs else ())
        print(f"\n## {batch}\n")
        arm_table(runs, arms)
        waits = sum(r["has_drawable_wait"] for r in runs.values())
        print(f"\nReports with a drawable-wait row: {waits} of {len(runs)}.")
        if waits != (len(runs) if presented else 0):
            raise SystemExit(f"{batch}: drawable-wait rows do not match the window mode")

        first = max(rnd for rnd, _ in runs)
        windows = [(f"rounds 1–{first}", None)]
        deltas = summary["paired"][batch] = {}
        if batch == "presented-million":
            windows += [("rounds 1–30", range(1, 31)), ("rounds 31–60", range(31, 61)),
                        ("outside 10–17", set(range(1, 61)) - set(range(10, 18)))]
            deltas["head-overlap - head-blocking"] = paired_table(
                runs, scene, "head-overlap", "head-blocking", windows)
            deltas["parent-overlap - head-blocking"] = paired_table(
                runs, scene, "parent-overlap", "head-blocking", windows)
            deltas["head-overlap - parent-overlap"] = paired_table(
                runs, scene, "head-overlap", "parent-overlap", windows, graded=False)
        else:
            deltas["head-overlap - parent-overlap"] = paired_table(
                runs, scene, "head-overlap", "parent-overlap", windows)
            if "head-blocking" in arms:
                deltas["head-overlap - head-blocking"] = paired_table(
                    runs, scene, "head-overlap", "head-blocking", windows, graded=False)
        if any(map(slow, runs.values())):
            print("\nSlow runs (more than 5% of steady frames start on an efficiency core):\n")
            slow_table(runs, arms, "head-blocking" if "head-blocking" in arms else None)
        if args.details:
            print("\nEvery run:\n")
            details_table(runs)
        summary["runs"][batch] = {f"r{rnd:02d}/{arm}": r for (rnd, arm), r in sorted(runs.items())}

    if args.json:
        args.json.write_text(json.dumps(summary, indent=1, sort_keys=True) + "\n")


if __name__ == "__main__":
    main()
