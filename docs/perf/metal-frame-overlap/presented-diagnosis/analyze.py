#!/usr/bin/env python3
"""Tables for the presented overlap diagnosis record.

Usage: analyze.py [<raw-root> <followup-root> <summary.json>]
Defaults to this record's raw/, followup/ and summary.json. Each root holds
r<round>/<arm>/run-1.txt and manifest.json, one retained run each (every one QUIET=guarded, RESULT=CLEAN). Prints the markdown tables the
README carries and writes every per-run reading to <summary.json>.
"""

import json
import re
import statistics as st
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts/perf"))
from compare_perf_runs import parse_report  # noqa: E402
from frame_overlap_records import TIMED_FRAMES, parse_rows, steady, summarize  # noqa: E402

EFFICIENCY_CORES = frozenset({0, 1, 2, 3})
SLOW_SHARE = 0.05
MILLION_ARMS = ("blocking", "overlap", "spin", "lead-short", "lead-long")
GRADED_ROUNDS = range(1, 6)


def series(text, title, kind):
    lines = text.splitlines()
    start = lines.index(title) + 1
    values = []
    for line in lines[start:]:
        if not line.strip() or line.startswith("---"):
            break
        values += [kind(token) for token in line.split()]
    return values


def records_of(text):
    """The run's overlap rows, each beside its own frame's frame_ms, updates
    and staged_bytes.

    PerfGrid opened its profile window from a RENDER system, so the frame
    that opened it was timed but kept no latency record, and the report wrote
    each row beside the preceding frame's series (one row fewer than the
    timed frames). Such a run is re-paired here from the report's frame-time
    and update-tick series and the next row's staged bytes; the last frame's
    staged bytes were never written. A run whose rows cover every timed frame
    is already aligned.
    """
    rows = parse_rows(text)
    timed = int(TIMED_FRAMES.search(text).group(1))
    if len(rows) == timed:
        return rows
    if len(rows) != timed - 1:
        raise SystemExit(f"{len(rows)} overlap rows for {timed} timed frames")
    frame_ms = series(text, "--- Frame times (ms, in order) ---", float)
    updates = series(text, "--- Update ticks (per frame, in order) ---", int)
    if len(frame_ms) != timed or len(updates) != timed:
        raise SystemExit(f"{len(frame_ms)} frame times, {len(updates)} update ticks")
    for i, row in enumerate(rows):
        if abs(row["frame_ms"] - frame_ms[i]) > 0.0006 or row["updates"] != updates[i]:
            raise SystemExit(f"row {i} is not beside timed frame {i}")
        row["frame"] = i + 1
        row["frame_ms"] = frame_ms[i + 1]
        row["updates"] = updates[i + 1]
        row["staged_bytes"] = rows[i + 1]["staged_bytes"] if i + 1 < len(rows) else None
    return rows


def counter(text, name):
    m = re.search(rf"^{name}\s+(\d+)", text, re.M)
    return int(m.group(1)) if m else None


SCENE_ENTITY_COUNT = {"million": 1000000, "cpu": 262144}


def run_reading(report_path):
    text = report_path.read_text()
    # A --config-preset the build never staged falls back to config.lua's
    # scene and still exits clean, so the scene is checked per run.
    scene = report_path.parent.name.split("-")[0]
    count = int(re.search(r"^Workload: .*\bentity_count=(\d+)", text, re.M).group(1))
    if count != SCENE_ENTITY_COUNT[scene]:
        raise SystemExit(f"{report_path}: entity_count={count}, not the {scene} scene")
    report = parse_report(report_path, report_path.parent.name)
    latency = report.input_latency
    records = records_of(text)
    frames = steady(records)
    starts = re.search(r"Steady frames starting with GPU work in flight: (\d+)/(\d+)", text)
    manifest = json.loads((report_path.parent / "manifest.json").read_text())
    return {
        "latency_mean": latency.metrics["input_to_present"].mean,
        "latency_p99": latency.metrics["input_to_present"].p99,
        "start_to_submit_mean": latency.metrics["frame_start_to_submit"].mean,
        "steady_frame_mean": report.steady_frame.avg if report.steady_frame else None,
        # The report's own counter is rounded to one decimal; the records are not.
        "updates_per_frame": st.fmean(r["updates"] for r in frames),
        "gpu_work_in_flight_starts": [int(starts.group(1)), int(starts.group(2))],
        "max_frames_in_flight": latency.max_frames_in_flight,
        "mid_frame_drains": int(re.search(r"Mid-frame GPU drains: (\d+)", text).group(1)),
        "skipped_frames": counter(text, "skippedFrames"),
        "command_buffer_errors": counter(text, "commandBufferErrors"),
        "work_less_input_hold_ms": st.fmean(
            r["cpu_sample_ms"] - r["input_wait_ms"]
            for r in frames
            if r["cpu_sample_ms"] is not None
        ),
        "cadence": cadence(frames),
        "window_start": window_start(records),
        "binary_sha256": manifest["binary_sha256"],
        "shader_sha256": manifest["shader_sha256"],
        "runtime_scripts_sha256": manifest["runtime_scripts_sha256"],
        "build_type": manifest["build_type"],
        "command": manifest["command"],
        "records": summarize(records, EFFICIENCY_CORES),
    }


STALE_POLL_MS = 18.0


def cadence(frames):
    """Steady frames split by input age. A frame rendered without a fresh
    update poll reports the preceding poll, one frame older (about 23 ms here
    against about 11.5 ms), so the mean moves with the share of such frames."""
    ended = [r["input_to_present_ms"] for r in frames if r["input_to_present_ms"] is not None]
    fresh = [v for v in ended if v < STALE_POLL_MS]
    stale = [v for v in ended if v >= STALE_POLL_MS]
    return {
        "stale_share": len(stale) / len(ended),
        "fresh_latency_mean": st.fmean(fresh) if fresh else None,
        "stale_latency_mean": st.fmean(stale) if stale else None,
    }


def window_start(records):
    """The mode the profile window opened in and how long it kept a long lead."""
    first_short = next((r["frame"] for r in records if r["start"] == "short"), None)
    return {
        "first_mode": records[0]["start"],
        "first_cpu_estimate_ms": records[0]["cpu_est_ms"],
        "first_short_frame": first_short,
    }


def fmt(x, d=3):
    return "-" if x is None else f"{x:.{d}f}"


def followup_table(root):
    """Forced long lead with the pacing sleep against the same lead with a
    spin-only start wait, paired by round."""
    runs = {}
    for report in sorted(root.glob("r*/*/run-1.txt")):
        runs[(int(report.parent.parent.name[1:]), report.parent.name)] = run_reading(report)
    rounds = sorted({r for r, _ in runs})
    arms = ("lead-long", "lead-long-spin")
    print("\n## Follow-up: forced long lead, sleeping against spinning start wait\n")
    print(
        "| Arm | Runs | Slow runs (E-core starts > 5%) | Mean E-core share | Latency mean | "
        "Paired Δ vs lead-long | p99 | On-CPU, P-core frames | Start wait |"
    )
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    table = {}
    for arm in arms:
        rows = [(rnd, runs[(rnd, f"million-{arm}")]) for rnd in rounds]
        deltas = [
            r["latency_mean"] - runs[(rnd, "million-lead-long")]["latency_mean"] for rnd, r in rows
        ]
        shares = [r["records"]["efficiency_start_share"] for _, r in rows]
        p_core = [r["records"]["by_core_class"]["performance"] for _, r in rows]
        table[arm] = {
            "runs": len(rows),
            "slow_runs": sum(x > SLOW_SHARE for x in shares),
            "efficiency_share": st.fmean(shares),
            "latency_mean": st.fmean(r["latency_mean"] for _, r in rows),
            "paired_delta_mean": st.fmean(deltas),
            "paired_delta_se": st.stdev(deltas) / len(deltas) ** 0.5,
            "latency_p99": st.fmean(r["latency_p99"] for _, r in rows),
            "p_core_on_cpu_ms": st.fmean(c["on_cpu_ms"] for c in p_core),
            "start_wait_ms": st.fmean(r["records"]["start_wait_ms"] for _, r in rows),
        }
        t = table[arm]
        print(
            f"| {arm} | {t['runs']} | {t['slow_runs']} | {t['efficiency_share']:.3f} | "
            f"{t['latency_mean']:.3f} | {t['paired_delta_mean']:+.3f} ± {t['paired_delta_se']:.3f} | "
            f"{t['latency_p99']:.3f} | {t['p_core_on_cpu_ms']:.3f} | {t['start_wait_ms']:.3f} |"
        )
    print("\nEvery follow-up run, in order:\n")
    print("| Round | Arm | E-core share | Latency mean |")
    print("|---|---|---:|---:|")
    for (rnd, arm), r in sorted(runs.items()):
        print(
            f"| {rnd} | {arm} | {r['records']['efficiency_start_share']:.2f} | {r['latency_mean']:.3f} |"
        )
    return {
        "runs": {f"r{rnd:02d}/{arm}": r for (rnd, arm), r in sorted(runs.items())},
        "arms": table,
    }


def main(raw_root, followup_root, out_path):
    runs = {}
    all_records = {}
    for report in sorted(raw_root.glob("r*/*/run-1.txt")):
        if ".rejected" in report.parent.name:
            continue
        rnd = int(report.parent.parent.name[1:])
        runs[(rnd, report.parent.name)] = run_reading(report)
        all_records[(rnd, report.parent.name)] = records_of(report.read_text())
    rounds = sorted({r for r, _ in runs})

    print("## Graded rounds\n")
    print(
        "| Round | Arm | Latency mean | p99 | `frame_start_to_submit` | Steady frame | "
        "GPU-work starts | Max in flight | Drains | Skipped | Updates/frame | E-core starts | "
        "Starts j/u/s/l |"
    )
    print("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|")
    for rnd in GRADED_ROUNDS:
        for arm in [f"million-{a}" for a in MILLION_ARMS] + ["cpu-blocking", "cpu-overlap"]:
            r = runs.get((rnd, arm))
            if r is None:
                continue
            rec = r["records"]
            modes = "/".join(str(v) for v in rec["start_modes"].values())
            print(
                f"| {rnd} | {arm} | {fmt(r['latency_mean'])} | {fmt(r['latency_p99'])} | "
                f"{fmt(r['start_to_submit_mean'])} | {fmt(r['steady_frame_mean'])} | "
                f"{r['gpu_work_in_flight_starts'][0]}/{r['gpu_work_in_flight_starts'][1]} | "
                f"{r['max_frames_in_flight']} | {r['mid_frame_drains']} | {r['skipped_frames']} | "
                f"{fmt(r['updates_per_frame'], 4)} | {fmt(rec['efficiency_start_share'], 2)} | {modes} |"
            )

    print("\n## Graded spreads\n")
    for scene, arms in (("million", ("blocking", "overlap")), ("cpu", ("blocking", "overlap"))):
        base = [runs[(r, f"{scene}-blocking")] for r in GRADED_ROUNDS]
        test = [runs[(r, f"{scene}-overlap")] for r in GRADED_ROUNDS]
        for metric in ("latency_mean", "latency_p99"):
            lo, hi = min(x[metric] for x in base), max(x[metric] for x in base)
            m = st.fmean(x[metric] for x in test)
            print(
                f"- {scene} {metric}: blocking {lo:.3f}–{hi:.3f}, overlap mean {m:.3f}: "
                f"{'inside' if lo <= m <= hi else 'OUTSIDE'}"
            )

    print("\n## All rounds, million arms\n")
    print(
        "| Arm | Runs | Slow runs (E-core starts > 5%) | Mean E-core share | Long-lead share | "
        "Latency mean | Paired Δ vs blocking (mean ± sd/√n) | p99 | Paired Δ p99 | "
        "Latency, P-core runs | Work less hold, P-core runs | Staged KB/frame, P-core runs |"
    )
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    table = {}
    for arm in MILLION_ARMS:
        rows = [
            (rnd, runs[(rnd, f"million-{arm}")])
            for rnd in rounds
            if (rnd, f"million-{arm}") in runs
        ]
        shares = [r["records"]["efficiency_start_share"] for _, r in rows]
        slow = [s > SLOW_SHARE for s in shares]
        fast = [r for (_, r), s in zip(rows, slow) if not s]
        deltas = {
            k: [
                r[k] - runs[(rnd, "million-blocking")][k]
                for rnd, r in rows
                if (rnd, "million-blocking") in runs
            ]
            for k in ("latency_mean", "latency_p99")
        }

        def pm(values):
            if len(values) < 2:
                return "-"
            return f"{st.fmean(values):+.3f} ± {st.stdev(values) / len(values) ** 0.5:.3f}"

        table[arm] = {
            "runs": len(rows),
            "slow_runs": sum(slow),
            "mean_efficiency_share": st.fmean(shares),
            "long_lead_share": st.fmean(r["records"]["long_lead_share"] or 0 for _, r in rows),
            "latency_mean": st.fmean(r["latency_mean"] for _, r in rows),
            "latency_p99": st.fmean(r["latency_p99"] for _, r in rows),
            "paired_delta_mean": deltas["latency_mean"],
            "paired_delta_p99": deltas["latency_p99"],
            "fast_latency_mean": st.fmean(r["latency_mean"] for r in fast) if fast else None,
            "fast_work_less_hold": st.fmean(r["work_less_input_hold_ms"] for r in fast)
            if fast
            else None,
            "fast_staged_kb": st.fmean(r["records"]["staged_bytes"] / 1024 for r in fast)
            if fast
            else None,
        }
        t = table[arm]
        print(
            f"| {arm} | {t['runs']} | {t['slow_runs']} | {t['mean_efficiency_share']:.3f} | "
            f"{t['long_lead_share']:.3f} | {t['latency_mean']:.3f} | {pm(deltas['latency_mean'])} | "
            f"{t['latency_p99']:.3f} | {pm(deltas['latency_p99'])} | {fmt(t['fast_latency_mean'])} | "
            f"{fmt(t['fast_work_less_hold'])} | {fmt(t['fast_staged_kb'], 0)} |"
        )

    print("\n## Cadence: fresh and stale input frames, all million runs\n")
    print(
        "| Arm | Runs | Updates / frame | Steady frame ms | Stale share | Fresh latency | "
        "Stale latency | Fresh latency, P-core runs | Stale share, P-core runs |"
    )
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for arm in MILLION_ARMS:
        rows = [runs[(rnd, f"million-{arm}")] for rnd in rounds if (rnd, f"million-{arm}") in runs]
        fast = [r for r in rows if r["records"]["efficiency_start_share"] <= SLOW_SHARE]

        def mean(xs, f):
            return st.fmean(f(x) for x in xs) if xs else None

        table[arm]["cadence"] = {
            "updates_per_frame": mean(rows, lambda r: r["updates_per_frame"]),
            "steady_frame_ms": mean(rows, lambda r: r["steady_frame_mean"]),
            "stale_share": mean(rows, lambda r: r["cadence"]["stale_share"]),
            "fresh_latency": mean(rows, lambda r: r["cadence"]["fresh_latency_mean"]),
            "stale_latency": mean(rows, lambda r: r["cadence"]["stale_latency_mean"]),
            "fast_fresh_latency": mean(fast, lambda r: r["cadence"]["fresh_latency_mean"]),
            "fast_stale_share": mean(fast, lambda r: r["cadence"]["stale_share"]),
        }
        c = table[arm]["cadence"]
        print(
            f"| {arm} | {len(rows)} | {fmt(c['updates_per_frame'], 4)} | {fmt(c['steady_frame_ms'])} | "
            f"{fmt(c['stale_share'], 4)} | {fmt(c['fresh_latency'])} | {fmt(c['stale_latency'])} | "
            f"{fmt(c['fast_fresh_latency'])} | {fmt(c['fast_stale_share'], 4)} |"
        )

    print("\n## Profile-window start, predictor arms\n")
    print(
        "| Arm | Runs opening in long lead | Opening CPU estimate, mean (min–max) ms | "
        "Runs still long after 75 warm-up frames | Slow runs among them |"
    )
    print("|---|---:|---|---:|---:|")
    for arm in ("overlap", "spin"):
        rows = [runs[(rnd, f"million-{arm}")] for rnd in rounds if (rnd, f"million-{arm}") in runs]
        opening = [r["window_start"]["first_cpu_estimate_ms"] for r in rows]
        late = [r for r in rows if (r["window_start"]["first_short_frame"] or 10**6) > 75]
        print(
            f"| {arm} | {sum(r['window_start']['first_mode'] == 'long' for r in rows)}/{len(rows)} | "
            f"{st.fmean(opening):.3f} ({min(opening):.3f}–{max(opening):.3f}) | {len(late)} | "
            f"{sum(r['records']['efficiency_start_share'] > SLOW_SHARE for r in late)} |"
        )

    print("\n## Slow runs, by the core each frame started on\n")
    print(
        "| Round | Arm | E-core share | Long-lead share | Latency mean | On-CPU P / E (ms) | "
        "Staged KB P / E | Latency P / E frames |"
    )
    print("|---|---|---:|---:|---:|---|---|---|")
    for (rnd, arm), r in sorted(runs.items()):
        rec = r["records"]
        if not arm.startswith("million") or (rec["efficiency_start_share"] or 0) <= SLOW_SHARE:
            continue
        p, e = rec["by_core_class"]["performance"], rec["by_core_class"]["efficiency"]
        print(
            f"| {rnd} | {arm} | {rec['efficiency_start_share']:.2f} | "
            f"{rec['long_lead_share'] or 0:.2f} | {r['latency_mean']:.3f} | "
            f"{fmt(p['on_cpu_ms'])} / {fmt(e['on_cpu_ms'])} | "
            f"{fmt(p['staged_bytes'] / 1024 if p['staged_bytes'] is not None else None, 0)} / "
            f"{fmt(e['staged_bytes'] / 1024 if e['staged_bytes'] is not None else None, 0)} | "
            f"{fmt(p['input_to_present_ms'])} / {fmt(e['input_to_present_ms'])} |"
        )

    print("\n## Waits and CPU time by start mode and core class, every recorded frame\n")
    print(
        "| Arm | Start mode | Core | Frames | Start wait | Input wait | Submit join | Drawable wait | "
        "Lead | CPU sample | On-CPU |"
    )
    print("|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for arm in MILLION_ARMS:
        groups = {}
        for rnd in rounds:
            for r in all_records.get((rnd, f"million-{arm}"), []):
                if r["start_core"] is None:
                    continue
                groups.setdefault((r["start"], r["start_core"] in EFFICIENCY_CORES), []).append(r)
        for (mode, eff), rows in sorted(groups.items()):

            def col(k, rows=rows):
                values = [r[k] for r in rows if r[k] is not None]
                return fmt(st.fmean(values) if values else None)

            print(
                f"| {arm} | {mode} | {'E' if eff else 'P'} | {len(rows)} | {col('start_wait_ms')} | "
                f"{col('input_wait_ms')} | {col('submit_join_ms')} | {col('drawable_wait_ms')} | "
                f"{col('lead_ms')} | {col('cpu_sample_ms')} | {col('on_cpu_ms')} |"
            )

    print("\n## Short-to-long entries after the window opened, predictor arms\n")
    print(
        "| Round | Arm | Frame | Estimate / GPU estimate | Peak sample in the 20 frames before | "
        "Its on-CPU | Its core | Its staged KB | E-core frames in those 20 |"
    )
    print("|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for rnd in rounds:
        for arm in ("overlap", "spin"):
            rec = all_records.get((rnd, f"million-{arm}"), [])
            for i in range(1, len(rec)):
                if rec[i - 1]["start"] != "short" or rec[i]["start"] != "long":
                    continue
                window = rec[max(0, i - 20) : i]
                peak = max(window, key=lambda r: r["cpu_sample_ms"] or 0)
                print(
                    f"| {rnd} | million-{arm} | {rec[i]['frame']} | "
                    f"{rec[i]['cpu_est_ms'] / rec[i]['gpu_est_ms']:.4f} | {fmt(peak['cpu_sample_ms'])} | "
                    f"{fmt(peak['on_cpu_ms'])} | {peak['start_core']} | "
                    f"{fmt(peak['staged_bytes'] / 1024 if peak['staged_bytes'] is not None else None, 0)} | "
                    f"{sum(r['start_core'] in EFFICIENCY_CORES for r in window)} |"
                )

    out = {
        "runs": {f"r{rnd:02d}/{arm}": r for (rnd, arm), r in sorted(runs.items())},
        "million_arms": table,
        "followup": followup_table(followup_root),
    }
    out_path.write_text(json.dumps(out, indent=1, sort_keys=True) + "\n")


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    args = sys.argv[1:] or [here / "raw", here / "followup", here / "summary.json"]
    main(Path(args[0]), Path(args[1]), Path(args[2]))
