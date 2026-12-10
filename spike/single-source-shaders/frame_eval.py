#!/usr/bin/env python3
"""frame_eval.py <base> <base-repeat> <variant> [--bound PCT] [--stage NAME]

Reads three perf_grid_matrix run directories through scripts/perf/compare_perf_runs.py and
applies the capture's three-run rule to frame `avg`: the reading counts only when every cell
of the repeat sits inside the bound, and then holds when every cell of the variant does too.
--stage adds the GPU stage row of that name (avg ms per sampled invocation), which the bound
does not cover and which is printed for information only.
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True).strip()
COMPARE = os.path.join(ROOT, "scripts/perf/compare_perf_runs.py")


def compare(a, b):
    return subprocess.run([sys.executable, COMPARE, a, b], capture_output=True, text=True).stdout


def section(text, title):
    lines, on = [], False
    for line in text.splitlines():
        if line.startswith("## "):
            on = line.startswith("## " + title)
            continue
        if on:
            lines.append(line)
    return lines


def frame_avg(text):
    rows = {}
    for line in section(text, "frame timing"):
        m = re.match(r"\| `([^`]+)` \| ([\d.]+) → ([\d.]+) \(([+-][\d.]+)%\)", line)
        if m:
            rows[m.group(1)] = (float(m.group(2)), float(m.group(3)))
    return rows


def stage_row(text, stage):
    lines = section(text, "GPU stage timing")
    header = next((l for l in lines if l.startswith("| cell")), None)
    if header is None:
        return {}
    columns = [c.strip() for c in header.strip("|").split("|")]
    if stage not in columns:
        return {}
    index = columns.index(stage)
    rows = {}
    for line in lines:
        m = re.match(r"\| `([^`]+)` \|", line)
        if not m:
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        v = re.match(r"([\d.]+)→([\d.]+)", cells[index])
        if v:
            rows[m.group(1)] = (float(v.group(1)), float(v.group(2)))
    return rows


def pct(a, b):
    return (b - a) / a * 100.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("base")
    ap.add_argument("repeat")
    ap.add_argument("variant")
    ap.add_argument("--bound", type=float, default=4.0)
    ap.add_argument("--stage")
    args = ap.parse_args()

    rep_text = compare(args.base, args.repeat)
    var_text = compare(args.base, args.variant)
    rep, var = frame_avg(rep_text), frame_avg(var_text)
    if not rep or set(rep) != set(var):
        sys.exit("frame_eval: the three runs do not hold the same cells")
    rep_stage = stage_row(rep_text, args.stage) if args.stage else {}
    var_stage = stage_row(var_text, args.stage) if args.stage else {}

    print(f"runs: base={os.path.basename(args.base.rstrip('/'))} repeat={os.path.basename(args.repeat.rstrip('/'))} "
          f"variant={os.path.basename(args.variant.rstrip('/'))} bound={args.bound:g}%")
    head = "| cell | frame avg base / repeat / variant (ms) | repeat | variant |"
    if args.stage:
        head += f" {args.stage} base / repeat / variant (ms) |"
    print(head)
    print("|" + "---|" * (head.count("|") - 1))
    worst_rep = worst_var = 0.0
    for cell in sorted(rep):
        b, r = rep[cell]
        _, v = var[cell]
        dr, dv = pct(b, r), pct(b, v)
        worst_rep = max(worst_rep, abs(dr))
        worst_var = max(worst_var, abs(dv))
        short = cell.replace("target=IRPerfGrid,", "").replace(",sub_base=1", "")
        row = f"| `{short}` | {b:.2f} / {r:.2f} / {v:.2f} | {dr:+.1f}% | {dv:+.1f}% |"
        if args.stage:
            if cell in rep_stage and cell in var_stage:
                row += f" {rep_stage[cell][0]:.2f} / {rep_stage[cell][1]:.2f} / {var_stage[cell][1]:.2f} |"
            else:
                row += " n/a |"
        print(row)
    counted = worst_rep <= args.bound
    print(f"repeat worst |delta| {worst_rep:.2f}% -> reading {'COUNTS' if counted else 'NOT MEASURED (repeat outside the bound)'}")
    if counted:
        print(f"variant worst |delta| {worst_var:.2f}% -> {'INSIDE' if worst_var <= args.bound else 'OUTSIDE'} the bound")
    else:
        print(f"variant worst |delta| {worst_var:.2f}% (not graded)")


if __name__ == "__main__":
    main()
