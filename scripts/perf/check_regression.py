#!/usr/bin/env python3
"""check_regression.py — fingerprint-aware regression gate over compare_perf_runs.

Loads the head run, resolves the matching fingerprinted baseline under the
provided baseline-root, prints the full compare_perf_runs markdown table
(with host-calibration block), then exits according to the gate decision
tree:

    Same fingerprint, lock uncontested → check raw deltas, fail on regression.
    Same fingerprint, lock contended   → check normalized deltas instead, the
                                         head rescaled onto the baseline run's
                                         own ref_ms (same SKU, so the ratio is
                                         load and nothing else).
    Different fingerprint              → informational only, pass.
    Different manifest `demo_args`     → informational only, pass.
    No baseline at all                 → informational only, pass (seed-new).

With --baseline-history (CI always passes it) the baseline is not the branch
tip but the most recent capture of the head's slug whose ref_ms sits inside
the LOAD_FACTOR_TRUST_NORMALIZED band of the head's:

    Class-matched capture found        → check raw deltas, except measured
                                         host classes whose slow heads use
                                         calibration-scaled frame averages.
    No capture in the head's class     → informational only, pass, no table.

On a host class in LOAD_GATE_THRESHOLDS, a cell whose `load_ref_ms.before`
reading marks it as run under load, in either manifest, is reported as
informational and left out of grading. On those same classes a regressed cell
in LOCKSTEP_CELLS is reported the same way when its listed UPDATE systems all
slowed together, that slowdown accounts for the frame's, and the pull
request's diff (--attribution-base to HEAD) touches nothing the systems are
built from; without a readable diff the cell stays graded. --strict-load turns
any load-flagged cell into a measurement error instead (the seed self-check
uses it).

--attribution-base and --attribution-trunk (CI passes both on the PR path)
credit an improvement against a class-matched capture to the PR only when the
capture history shows no master improvement between the capture's master and
the merge base; otherwise the improved-cells file is written empty. The host
note says which (`- attribution:`). That decision changes no grade or exit code.

Usage:
    scripts/perf/check_regression.py <baseline_root> <head_dir>
        [--baseline-history DIR] [--strict-load]
        [--attribution-base COMMIT --attribution-trunk REF]
        [--regress-pct N] [--improve-pct N] [--gpu-only] [--cpu-only]

Exit codes:
    0   No graded cell regressed above threshold (pass — may still show
        improvements and load-flagged cells)
    1   One or more graded cells regressed by more than --regress-pct (fail)
    2   Usage or measurement error, including a load-flagged cell under
        --strict-load
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import Sequence

_SCRIPTS_PERF = Path(__file__).resolve().parent
sys.path.insert(0, str(_SCRIPTS_PERF))
from compare_perf_runs import (  # noqa: E402
    CLASS_MATCH_MAX_AGE_DAYS,
    LOAD_FACTOR_TRUST_NORMALIZED,
    ClassMatch,
    LoadFlag,
    LockstepFlag,
    build_host_note,
    calibration_ref_ms,
    changed_demo_args,
    changed_workload_cells,
    class_match_head_scale,
    frame_avg_improved,
    host_slug,
    load_factor,
    load_flagged_cells,
    load_manifest,
    load_run,
    lockstep_flagged_cells,
    normalize_ms,
    pct_delta,
    pull_request_paths,
    render_markdown,
    resolve_attribution,
    resolve_baseline,
    resolve_class_matched_baseline,
    unmeasured_cell_ids,
)


def _regressed_cells(base, head, regress_pct: float, *,
                     head_scale: float, ungraded: set[str]) -> list[str]:
    out = []
    for cell_id in sorted((set(base) & set(head)) - ungraded):
        avg_b = base[cell_id].frame.avg
        avg_h = head[cell_id].frame.avg
        if avg_b <= 0.0:
            continue
        # Normalization is one-sided — only the head measurement is rescaled,
        # onto the machine-state the baseline was captured under. The
        # reference is the baseline's own ref_ms from the same SKU; scaling
        # against the fixed 50 ms target instead would divide out how slow the
        # SKU is, which no regression can change.
        avg_h *= head_scale
        if pct_delta(avg_b, avg_h) >= regress_pct:
            out.append(cell_id)
    return out


def _write_cells(path: str | None, cells: Sequence[str]) -> None:
    if path is not None:
        Path(path).write_text("".join(f"{cell_id}\n" for cell_id in cells))


def _write_graded_cells(args: argparse.Namespace, *, improved: Sequence[str] = (),
                        regressed: Sequence[str] = ()) -> None:
    _write_cells(args.improved_cells_out, improved)
    _write_cells(args.regressed_cells_out, regressed)


def _no_class_match_body(slug: str, head_ref_ms: float, match: ClassMatch) -> str:
    """The informational comment body. It carries no comparison table: a
    cross-class reading is meaningless, and a `↓` in it would earn the PR
    perf:improved."""
    lines = [
        "# Perf gate — no class-matched baseline",
        "",
        f"No capture of `{slug}` on the baseline branch is in this head's "
        f"calibration class (head ref_ms {head_ref_ms:.2f}; a capture qualifies "
        f"within {LOAD_FACTOR_TRUST_NORMALIZED:.2f}× of it, finished at most "
        f"{CLASS_MATCH_MAX_AGE_DAYS} days before this head started, same matrix, "
        "frame count and demo arguments, every cell measured). The next master push "
        "that lands on this runner class files one. Gate is informational this PR.",
    ]
    if match.captures:
        lines += ["", "Captures considered:", ""]
        lines += [f"- `{c.path.name}` ref_ms {c.ref_ms:.2f} — {c.rejected}"
                  for c in match.captures]
    return "\n".join(lines) + "\n"


def _describe_flags(flags: Sequence[LoadFlag | LockstepFlag]) -> str:
    return ", ".join(f.describe() for f in flags)


def _refuse_loaded(flags: Sequence[LoadFlag | LockstepFlag]) -> int:
    print(f"check_regression: LOAD-FLAGGED — {len(flags)} cell(s) ran under load "
          f"(--strict-load): {_describe_flags(flags)}", file=sys.stderr)
    return 2


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("baseline", help="baseline root (docs/perf/baseline_latest/) — "
                                    "must contain <host-slug>/manifest.json for the head's slug")
    p.add_argument("head", help="head run directory")
    p.add_argument("--baseline-history", metavar="DIR",
                   help="per-capture history root (<slug>/<commit>/) — gate "
                        "against the class-matched capture instead of the tip")
    p.add_argument("--regress-pct", type=float, default=10.0,
                   help=">= this %% on mean frame avg counts as regression (default 10)")
    p.add_argument("--improve-pct", type=float, default=5.0,
                   help="<= negative this %% marks improvement in the table (default 5)")
    p.add_argument("--improved-cells-out",
                   help="write graded frame-average improvement cell ids")
    p.add_argument("--regressed-cells-out",
                   help="write the cell ids that make this comparison exit 1")
    p.add_argument("--strict-load", action="store_true",
                   help="exit 2 when any cell is load-flagged, "
                        "instead of reporting it as informational")
    p.add_argument("--attribution-base", metavar="COMMIT",
                   help="the PR merge commit's first parent; empty when HEAD "
                        "is not a two-parent merge (withholds the improvement "
                        "and the lockstep load signal)")
    p.add_argument("--attribution-trunk", metavar="REF",
                   help="the default branch ref the merge base must be on")
    p.add_argument("--gpu-only", action="store_true")
    p.add_argument("--cpu-only", action="store_true")
    args = p.parse_args()

    if args.gpu_only and args.cpu_only:
        p.error("--gpu-only and --cpu-only are mutually exclusive")
    if (args.attribution_base is None) != (args.attribution_trunk is None):
        p.error("--attribution-base and --attribution-trunk go together")

    baseline_arg = Path(args.baseline).resolve()
    head_dir = Path(args.head).resolve()

    if not baseline_arg.is_dir():
        print(f"check_regression: baseline root not found: {baseline_arg}", file=sys.stderr)
        return 2
    if not head_dir.is_dir():
        print(f"check_regression: head dir not found: {head_dir}", file=sys.stderr)
        return 2
    history_root = None
    if args.baseline_history:
        history_root = Path(args.baseline_history).resolve()
        if not history_root.is_dir():
            print(f"check_regression: baseline history not found: {history_root}",
                  file=sys.stderr)
            return 2

    head_manifest = load_manifest(head_dir)
    head = load_run(head_dir)
    if not head:
        print(f"check_regression: no cells in head {head_dir}", file=sys.stderr)
        return 2
    unmeasured_head = unmeasured_cell_ids(head)
    if unmeasured_head:
        print(
            "check_regression: unmeasured cells in head: "
            + ", ".join(unmeasured_head),
            file=sys.stderr,
        )
        return 2
    head_flags = load_flagged_cells(head_manifest, "head")
    if args.strict_load and head_flags:
        return _refuse_loaded(head_flags)

    # No-baseline path → informational seed-new, pass.
    base_dir = resolve_baseline(baseline_arg, head_manifest)
    if base_dir is None:
        head_slug_str = host_slug(head_manifest) or "(none)"
        print(
            f"# Perf gate — seeding new baseline\n\n"
            f"No baseline at `{baseline_arg}/{head_slug_str}/`. The next master "
            f"push from this host will seed one. Gate is informational this PR.",
            end="",
        )
        print(
            f"check_regression: NO BASELINE — pass (informational, seed-new "
            f"path for slug {head_slug_str})",
            file=sys.stderr,
        )
        _write_graded_cells(args)
        return 0

    capture = None
    capture_is_tip = False
    if history_root is not None:
        match = resolve_class_matched_baseline(history_root, head_manifest)
        if match.selected is None:
            head_slug_str = host_slug(head_manifest) or "(none)"
            head_ref_ms = calibration_ref_ms(head_manifest)
            print(_no_class_match_body(head_slug_str, head_ref_ms, match), end="")
            print(
                f"check_regression: NO CLASS-MATCHED BASELINE — pass "
                f"(informational, slug {head_slug_str}, head ref_ms "
                f"{head_ref_ms:.2f}, {len(match.captures)} capture(s) considered)",
                file=sys.stderr,
            )
            _write_graded_cells(args)
            return 0
        capture = match.selected
        capture_is_tip = capture.manifest == load_manifest(base_dir)
        base_dir = capture.path

    base = load_run(base_dir)
    if not base:
        print(f"check_regression: no cells in baseline {base_dir}", file=sys.stderr)
        return 2
    unmeasured_base = unmeasured_cell_ids(base)
    if unmeasured_base:
        print(
            "check_regression: unmeasured cells in baseline: "
            + ", ".join(unmeasured_base),
            file=sys.stderr,
        )
        return 2

    base_manifest = load_manifest(base_dir)
    load_flags = load_flagged_cells(base_manifest, "baseline") + head_flags
    if args.strict_load and load_flags:
        return _refuse_loaded(load_flags)
    host_note = build_host_note(base_manifest, head_manifest,
                                capture=capture, capture_is_tip=capture_is_tip)

    # Decide whether to gate.
    base_slug = host_slug(base_manifest)
    head_slug_str = host_slug(head_manifest)
    same_host = (
        base_slug
        and head_slug_str
        and base_slug == head_slug_str
    )
    demo_args_change = changed_demo_args(base_manifest, head_manifest)
    if not same_host or demo_args_change:
        print(render_markdown(
            base_dir, head_dir, base, head,
            args.regress_pct, args.improve_pct,
            args.gpu_only, args.cpu_only,
            host_note=host_note, load_flags=load_flags,
            demo_args_change=demo_args_change,
        ), end="")
        if load_flags:
            print(f"check_regression: {len(load_flags)} load-flagged cell(s) informational, "
                  f"not graded: {_describe_flags(load_flags)}", file=sys.stderr)
        reason = (
            f"demo_args mismatch — informational only (baseline {demo_args_change[0]}, "
            f"head {demo_args_change[1]})"
            if same_host else
            f"host mismatch — informational only (baseline slug '{base_slug}', "
            f"head slug '{head_slug_str}')"
        )
        print(f"check_regression: {reason}; no gate fired.", file=sys.stderr)
        _write_graded_cells(args)
        return 0

    attribution = None
    if capture is not None and args.attribution_trunk is not None:
        attribution = resolve_attribution(history_root, capture,
                                          args.attribution_base,
                                          args.attribution_trunk,
                                          args.improve_pct)
        host_note += "\n" + attribution.note_line()

    head_cal = head_manifest.get("calibration") or {}
    base_cal = base_manifest.get("calibration") or {}
    head_ref_ms = float(head_cal.get("ref_ms", 0.0))
    # A baseline with no ref_ms (legacy manifest) leaves load_factor at 1.0,
    # so the gate reads raw deltas rather than rescaling against a reference
    # it does not have.
    base_ref_ms = float(base_cal.get("ref_ms", 0.0))
    lf = load_factor(head_ref_ms, base_ref_ms)
    improvement_scale = normalize_ms(1.0, head_ref_ms, base_ref_ms)
    # A class-matched capture is in band by construction; normalizing across
    # a class split under-corrects it, so history mode never does.
    use_normalized = capture is None and lf >= LOAD_FACTOR_TRUST_NORMALIZED
    head_scale = (
        class_match_head_scale(head_slug_str, head_ref_ms, base_ref_ms)
        if capture is not None else
        normalize_ms(1.0, head_ref_ms, base_ref_ms) if use_normalized else 1.0
    )

    changed_workloads = changed_workload_cells(base, head)
    ungraded = {f.cell_id for f in load_flags} | set(changed_workloads)
    regressed = _regressed_cells(
        base, head, args.regress_pct,
        head_scale=head_scale,
        ungraded=ungraded,
    )
    lockstep_matches = lockstep_flagged_cells(
        head_slug_str, base, head, regressed, args.regress_pct, head_scale,
        pull_request_paths(args.attribution_base),
    ) if regressed else []
    lockstep_flags = [f for f in lockstep_matches if not f.withheld]
    lockstep_withheld = [f for f in lockstep_matches if f.withheld]
    if args.strict_load and lockstep_flags:
        return _refuse_loaded(lockstep_flags)
    excused = {f.cell_id for f in lockstep_flags}
    ungraded |= excused
    regressed = [cell_id for cell_id in regressed if cell_id not in excused]
    for f in lockstep_withheld:
        host_note += "\n" + f.withheld_line()

    md = render_markdown(
        base_dir, head_dir, base, head,
        args.regress_pct, args.improve_pct,
        args.gpu_only, args.cpu_only,
        host_note=host_note, load_flags=load_flags,
        frame_avg_head_scale=head_scale if capture is not None else 1.0,
        frame_avg_improvement_scale=improvement_scale,
        lockstep_flags=lockstep_flags,
    )
    print(md, end="")
    all_flags = [*load_flags, *lockstep_flags]
    if all_flags:
        print(f"check_regression: {len(all_flags)} load-flagged cell(s) informational, "
              f"not graded: {_describe_flags(all_flags)}", file=sys.stderr)
    for f in lockstep_withheld:
        print(f"check_regression: {f.withheld_line()[2:]}", file=sys.stderr)
    if changed_workloads:
        print(
            "check_regression: "
            f"{len(changed_workloads)} changed-workload cell(s) informational, not graded: "
            f"{', '.join(changed_workloads)}",
            file=sys.stderr,
        )
    improved = [
        cell_id
        for cell_id in sorted((set(base) & set(head)) - ungraded)
        if base[cell_id].frame.avg > 0.0
        and frame_avg_improved(
            base[cell_id].frame.avg,
            head[cell_id].frame.avg,
            improvement_scale,
            args.improve_pct,
        )
    ]
    if attribution is not None and attribution.withheld:
        if improved:
            print(f"check_regression: improvement withheld ({attribution.reason}) "
                  f"on {', '.join(improved)}", file=sys.stderr)
        improved = []
    if regressed:
        weighting = (
            "calibration-scaled" if capture is not None and head_scale != 1.0
            else "normalized" if use_normalized else "raw"
        )
        print(
            f"check_regression: FAIL — {len(regressed)} cell(s) regressed "
            f">{args.regress_pct:.0f}% on {weighting} mean frame avg: "
            f"{', '.join(regressed)}",
            file=sys.stderr,
        )
        _write_graded_cells(args, improved=improved, regressed=regressed)
        return 1

    weighting = (
        "calibration-scaled" if capture is not None and head_scale != 1.0
        else "normalized" if use_normalized else "raw"
    )
    print(
        "check_regression: PASS — no cells regressed "
        f"({weighting}, "
        f"load_factor {lf:.2f}×).",
        file=sys.stderr,
    )
    _write_graded_cells(args, improved=improved)
    return 0


if __name__ == "__main__":
    sys.exit(main())
