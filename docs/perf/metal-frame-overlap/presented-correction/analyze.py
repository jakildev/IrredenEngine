#!/usr/bin/env python3
"""Tables for the presented-correction record.

Usage: analyze.py <raw-root> [<summary.json>]
<raw-root> holds r<round>/<scene>-<arm>/run-1.txt and manifest.json, one
retained run each. Prints the markdown tables the README carries and, given
<summary.json>, writes every per-run reading there.

A fresh-input frame ran at least one fixed update, so it presents its own
poll; a stale frame ran none and presents the preceding update's poll.
"""

import json
import re
import statistics as st
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts/perf"))
from compare_perf_runs import parse_report  # noqa: E402
from frame_overlap_records import parse_records, steady, summarize  # noqa: E402

EFFICIENCY_CORES = frozenset({0, 1, 2, 3})
SLOW_SHARE = 0.05
WARMUP_FRAMES = 75
SCENE_ENTITY_COUNT = {"million": 1000000, "cpu": 262144}


def p99(values):
    """The profile report's percentile: the sorted value at n * 99 / 100."""
    ordered = sorted(values)
    return ordered[min(len(ordered) * 99 // 100, len(ordered) - 1)]


def latency_rows(frames):
    """All, fresh and stale steady-frame input_to_present means and p99s."""
    rows = {}
    groups = {
        "all": [r for r in frames],
        "fresh": [r for r in frames if r["updates"] > 0],
        "stale": [r for r in frames if r["updates"] == 0],
    }
    for name, group in groups.items():
        values = [r["input_to_present_ms"] for r in group if r["input_to_present_ms"] is not None]
        rows[name] = {
            "frames": len(values),
            "mean": st.fmean(values) if values else None,
            "p99": p99(values) if values else None,
        }
    return rows


def run_reading(report_path):
    text = report_path.read_text()
    scene = report_path.parent.name.split("-")[0]
    count = int(re.search(r"^Workload: .*\bentity_count=(\d+)", text, re.M).group(1))
    if count != SCENE_ENTITY_COUNT[scene]:
        raise SystemExit(f"{report_path}: entity_count={count}, not the {scene} scene")
    report = parse_report(report_path, report_path.parent.name)
    latency = report.input_latency
    records = parse_records(text)
    timed = int(re.search(r"^=== PROFILE REPORT \((\d+) frames\) ===$", text, re.M).group(1))
    if len(records) != timed:
        raise SystemExit(f"{report_path}: {len(records)} overlap rows for {timed} timed frames")
    frames = steady(records)
    rows = latency_rows(frames)
    reported = latency.metrics["input_to_present"]
    # The records and the report's own row must be the same population.
    if abs(rows["all"]["mean"] - reported.mean) > 0.0015 or abs(rows["all"]["p99"] - reported.p99) > 0.0015:
        raise SystemExit(
            f"{report_path}: record latency {rows['all']['mean']:.4f}/{rows['all']['p99']:.4f} "
            f"is not the report's {reported.mean:.4f}/{reported.p99:.4f}"
        )
    starts = re.search(r"Steady frames starting with GPU work in flight: (\d+)/(\d+)", text)
    manifest = json.loads((report_path.parent / "manifest.json").read_text())
    first_short = next((r["frame"] for r in records if r["start"] == "short"), None)
    summary = summarize(records, EFFICIENCY_CORES)
    return {
        "latency": rows,
        "report_latency_mean": reported.mean,
        "report_latency_p99": reported.p99,
        "steady_frame_mean": report.steady_frame.avg if report.steady_frame else None,
        "update_share": rows["fresh"]["frames"] / rows["all"]["frames"],
        "gpu_work_in_flight_starts": [int(starts.group(1)), int(starts.group(2))],
        "max_frames_in_flight": latency.max_frames_in_flight,
        "mid_frame_drains": int(re.search(r"Mid-frame GPU drains: (\d+)", text).group(1)),
        "skipped_frames": int(m.group(1)) if (m := re.search(r"^skippedFrames\s+(\d+)", text, re.M)) else None,
        "first_mode": records[0]["start"],
        "first_cpu_estimate_ms": records[0]["cpu_est_ms"],
        "first_short_frame": first_short,
        "long_after_warmup": any(r["start"] == "long" for r in records[:WARMUP_FRAMES + 1])
        and (first_short is None or first_short > WARMUP_FRAMES),
        "steady_long_frames": summary["start_modes"]["long"],
        "efficiency_start_share": summary["efficiency_start_share"],
        "cpu_sample_ms": summary["cpu_sample_ms"],
        "cpu_estimate_ms": summary["cpu_estimate_ms"],
        "start_modes": summary["start_modes"],
        "binary_sha256": manifest["binary_sha256"],
        "head": manifest["head"],
        "changes": manifest["changes"],
        "command": manifest["command"],
        "quiet": manifest["runs"][0]["quiet"],
        "clean": manifest["runs"][0]["clean"],
    }


def slow(run):
    return run["efficiency_start_share"] > SLOW_SHARE


def persistent_long_slow(run):
    """Slow by efficiency-core share and still in long lead past warm-up,
    either never leaving it in the first 75 frames or starting a steady
    frame in it."""
    return slow(run) and (run["long_after_warmup"] or run["steady_long_frames"] > 0)


def fmt(x, d=3):
    return "-" if x is None else f"{x:.{d}f}"


def load(root):
    runs = {}
    for report in sorted(root.glob("r*/*/run-1.txt")):
        runs[(int(report.parent.parent.name[1:]), report.parent.name)] = run_reading(report)
    return runs


def per_run_table(runs):
    print(
        "| Round | Run | Binary | Latency mean | p99 | Fresh mean | Fresh p99 | Update share | "
        "GPU-work starts | Max in flight | E-core share | Opening est | First short | "
        "Steady starts j/u/s/l | CPU sample | CPU est |"
    )
    print("|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|---:|---:|")
    for (rnd, name), r in sorted(runs.items()):
        m = r["start_modes"]
        print(
            f"| {rnd} | {name} | {r['binary_sha256'][:8]} | {fmt(r['latency']['all']['mean'])} | "
            f"{fmt(r['latency']['all']['p99'])} | {fmt(r['latency']['fresh']['mean'])} | "
            f"{fmt(r['latency']['fresh']['p99'])} | {r['update_share']:.4f} | "
            f"{r['gpu_work_in_flight_starts'][0]}/{r['gpu_work_in_flight_starts'][1]} | "
            f"{r['max_frames_in_flight']} | {r['efficiency_start_share']:.2f} | "
            f"{fmt(r['first_cpu_estimate_ms'])} | {r['first_short_frame'] or '-'} | "
            f"{m['joined']}/{m['unpaced']}/{m['short']}/{m['long']} | "
            f"{fmt(r['cpu_sample_ms'])} | {fmt(r['cpu_estimate_ms'])} |"
        )


def arm_table(runs, scene, arms):
    print(
        "| Arm | Runs | Slow runs | Long after warm-up | Persistent long slow | Mean E-core share | "
        "Latency mean | p99 | Fresh mean | Fresh p99 | GPU-work starts | Max in flight | Drains | Skipped |"
    )
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    table = {}
    for arm in arms:
        rows = [r for (_, name), r in runs.items() if name == f"{scene}-{arm}"]
        if not rows:
            continue
        starts = [sum(r["gpu_work_in_flight_starts"][i] for r in rows) for i in (0, 1)]
        t = table[arm] = {
            "runs": len(rows),
            "slow_runs": sum(slow(r) for r in rows),
            "long_after_warmup": sum(r["long_after_warmup"] for r in rows),
            "persistent_long_slow": sum(persistent_long_slow(r) for r in rows),
            "efficiency_share": st.fmean(r["efficiency_start_share"] for r in rows),
            "latency_mean": st.fmean(r["latency"]["all"]["mean"] for r in rows),
            "latency_p99": st.fmean(r["latency"]["all"]["p99"] for r in rows),
            "fresh_mean": st.fmean(r["latency"]["fresh"]["mean"] for r in rows),
            "fresh_p99": st.fmean(r["latency"]["fresh"]["p99"] for r in rows),
            "gpu_work_starts": starts,
            "max_frames_in_flight": max(r["max_frames_in_flight"] for r in rows),
            "drains": sum(r["mid_frame_drains"] for r in rows),
            "skipped": sum(r["skipped_frames"] or 0 for r in rows),
        }
        print(
            f"| {arm} | {t['runs']} | {t['slow_runs']} | {t['long_after_warmup']} | "
            f"{t['persistent_long_slow']} | {t['efficiency_share']:.3f} | {t['latency_mean']:.3f} | "
            f"{t['latency_p99']:.3f} | {t['fresh_mean']:.3f} | {t['fresh_p99']:.3f} | "
            f"{starts[0]}/{starts[1]} | {t['max_frames_in_flight']} | {t['drains']} | {t['skipped']} |"
        )
    return table


def paired(runs, scene, arm, against, key):
    """Per-round (arm - against) deltas of one latency reading."""
    rounds = sorted({rnd for rnd, name in runs if name == f"{scene}-{arm}"})
    deltas = []
    for rnd in rounds:
        a, b = runs.get((rnd, f"{scene}-{arm}")), runs.get((rnd, f"{scene}-{against}"))
        if a and b:
            population, stat = key
            deltas.append(a["latency"][population][stat] - b["latency"][population][stat])
    if len(deltas) < 2:
        return None
    return {
        "rounds": len(deltas),
        "mean": st.fmean(deltas),
        "se": st.stdev(deltas) / len(deltas) ** 0.5,
    }


def paired_table(runs, scene, pairs):
    print("| Comparison | Population | Rounds | Δ mean ± se | Δ p99 ± se |")
    print("|---|---|---:|---:|---:|")
    out = {}
    for arm, against in pairs:
        for population in ("all", "fresh", "stale"):
            m = paired(runs, scene, arm, against, (population, "mean"))
            p = paired(runs, scene, arm, against, (population, "p99"))
            if m is None:
                continue
            out[f"{arm} - {against} / {population}"] = {"mean": m, "p99": p}
            print(
                f"| {arm} − {against} | {population} | {m['rounds']} | "
                f"{m['mean']:+.3f} ± {m['se']:.3f} | {p['mean']:+.3f} ± {p['se']:.3f} |"
            )
    return out


def main(argv):
    root = Path(argv[1])
    runs = load(root)
    not_clean = [k for k, r in runs.items() if r["quiet"] != "guarded" or not r["clean"]]
    if not_clean:
        raise SystemExit(f"runs not guarded and clean: {not_clean}")
    scenes = sorted({name.split("-")[0] for _, name in runs})
    summary = {"runs": {f"r{rnd:02d}/{name}": r for (rnd, name), r in sorted(runs.items())}}
    for scene in scenes:
        arms = sorted({name.split("-", 1)[1] for _, name in runs if name.startswith(scene + "-")})
        print(f"\n## {scene}: arms\n")
        summary[f"{scene}_arms"] = arm_table(runs, scene, arms)
        pairs = [(a, b) for a, b in (
            ("head-overlap", "parent-overlap"),
            ("head-overlap", "head-blocking"),
            ("parent-overlap", "head-blocking"),
        ) if a in arms and b in arms]
        if pairs:
            print(f"\n## {scene}: paired deltas\n")
            summary[f"{scene}_paired"] = paired_table(runs, scene, pairs)
        print(f"\n## {scene}: every run\n")
        per_run_table({k: v for k, v in runs.items() if k[1].startswith(scene + "-")})
    if len(argv) > 2:
        Path(argv[2]).write_text(json.dumps(summary, indent=1, sort_keys=True) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
