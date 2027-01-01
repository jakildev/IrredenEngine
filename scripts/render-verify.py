#!/usr/bin/env python3
"""Render-regression harness for Irreden Engine demos.

Drives the `--auto-screenshot` capture flow, then compares each shot against
a committed reference-image library under
``creations/demos/<demo>/test/references/<backend>/<label>.png``.

Workflow:
  1. Resolve the target's demo directory from the manifest that *declares*
     it (`"target": "IR<Demo>"`), then read that `manifest.json`.
  2. Detect the active CMake preset (linux-debug / macos-debug / windows-debug).
  3. Build the target via `fleet-build`.
  4. Clear the demo's `save_files/screenshots/` directory.
  5. Run the demo with `--auto-screenshot` via `fleet-run`. A pass ir-run
     reports ``RESULT=HOST-CLOSED`` (Windows hang handling closed the window)
     is discarded and re-run once; a second one leaves that pass with no
     verdict, reported apart from crashes and failures. A pass that times
     out — ``RESULT=ALIVE-TIMEOUT``, ``RESULT=TERM-IGNORED``, or the pass
     outliving this harness's own backstop — is a ``timeout`` row: never
     compared, never a pass, never recordable as a control. A pass whose gpu
     lock was never granted inside the queue bound (``RESULT=LOCK-FAILED``)
     is a ``lock-failed`` row, with the same consequences.
  6. For each shot (manifest order), map `screenshot_NNNNNN.png` → `<label>.png`
     and compare via `render-compare.py`.
  7. For each shot the manifest opts into a `crops` block, compare its ROI
     crops against committed reference crops (`<label>__crop_<crop>.png`).
  8. For each shot the manifest opts into a `structural` block, run the named
     `render-<metric>-metric.py` gate (e.g. shadow hole_ratio) on the capture.
  9. Print a pass/fail table and exit non-zero on any failure.

The `crops` and `structural` manifest blocks are both optional and additive:
a manifest without them runs exactly the original full-frame pixel-diff. See
``creations/demos/<demo>/test/references/manifest.json`` ``notes`` for the
per-shot schema. Structural gates are backend-agnostic (one threshold gates
both the macos-debug and linux-debug reference sets); ROI-crop pixel-diff is
per-backend like the full-frame path.

A shot listed in the optional `structural_only` block is still captured but
skips the full-frame pixel-diff and needs no committed reference PNG — it is
gated solely by its `structural` entries. This lets an analytic-oracle scene
gate the zoom regime that pixel-diff excludes as
non-deterministic: the structural metric is compared against a computed
expectation, not a jittery captured reference, so it is deterministic at zoom
and shared across backends. A manifest whose shots are *all* structural_only
commits no reference PNGs at all.

The optional top-level ``demo_args`` manifest key is the list of arguments the
*default* pass appends after ``--auto-screenshot N``, so a manifest can pin the
scene its references were blessed under (perf_grid's ``--mode voxel_set
--no-overlay …`` fixture) rather than relying on the CLI to supply it — a flag
that lives only on the command line gates nothing under ``--all``. CLI
``--demo-arg`` values append after the manifest's, and a manifest without the
key runs the demo bare, exactly as before. The per-pass ``demo_args`` inside
``extra_runs`` does not inherit it: a pass that wants the fixture restates it.

The optional ``extra_runs`` manifest block declares additional capture passes,
each with its own demo args, optional target override, and gated reference
subset. An explicit empty argument list requests a plain launch. This gates
shots the default scene *suppresses* — e.g. canvas_stress's
``compare_yaw0`` / ``compare_yaw_q``, which only spawn under ``--only compare``
(a flag that hides the default groups, so the two can't share one capture).
Each extra pass re-runs the demo, slices its gated shots out of the capture by
``capture_offset`` (negative = from the tail, for end-appended shots), and
pixel-diffs them against the same backend reference dir. Because an extra
pass's references are blessed per-host (a fresh shot is captured on macOS, then
on Linux), a backend that has not yet committed them *skips* that pass instead
of failing the run — the gate engages on a backend once its references exist.

`--update-references` copies the captured shots (and any manifest-declared ROI
crops) over the reference set for the current backend (after explicit
confirmation unless ``--force`` is given). It blesses the default pass and
every ``extra_runs`` pass, so a first run on a new host bootstraps all of them.

``--capture-dir PATH`` preserves every clean pass's captures, including crops,
under ``PATH/<target>/<pass>`` before the next pass clears the live screenshot
directory. The target archive must be new and outside that live directory;
the archive does not change reference comparisons or bless references.

``--no-build`` refuses an executable that is not a current build of the tree
its build directory was configured from (``verify_common.require_fresh_builds``).
Every target a demo's selected passes run is checked before the first capture
or reference write. A build of the same directory that starts later stops the
demo before the affected pass is graded, archived or written.

Each summary counts the frame and crop comparisons that passed inside the
thresholds without being identical; ``--list-differences`` names them.

``--all`` sweeps every demo whose manifest declares a ``target``, in one run
with one aggregate tally. That is the first-class spelling of "verify the whole
reference set": a hand-rolled shell loop over target names reports each demo
separately, so a demo that drops out of the sweep leaves no hole in any single
number. The ``--all`` summary lists one row per demo and counts a demo that
failed to run as ERROR rather than as zero checks.

The optional ``sweep_backends`` manifest key lists the presets whose committed
references gate the target under ``--all`` (a non-empty subset of
``verify_common.KNOWN_PRESETS``). On a known preset outside the list, ``--all``
— ``--update-references`` included — neither builds nor runs the target and
reports it as OUT-OF-SCOPE: named in the summary, never a failure, never a
pass. A declared preset whose reference set is missing still reads ERROR, so
coverage narrows only by declaration, never by a deleted directory. Omitting
the key keeps the target in scope everywhere, and on an unrecognized preset
every target is in scope. A direct ``--target`` run ignores the key: that is
how a host verifies or blesses a set before the manifest declares its preset.

Assumes this file lives at ``<repo>/scripts/render-verify.py``.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
from collections.abc import Callable
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

import verify_common

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
RENDER_COMPARE = SCRIPT_DIR / "render-compare.py"
IR_ACQUIRE = REPO_ROOT / "engine" / "tools" / "bin" / "ir-acquire"
CONTROL_CACHE_SUBDIR = "render-verify-controls"
CONTROL_CACHE_LIMIT = 30

# ir-run's watchdog stops plus this harness's own backstop; each becomes a
# `timeout` row.
BACKSTOP = "BACKSTOP"
TIMEOUT_VERDICTS = (*verify_common.WATCHDOG_STOPS, BACKSTOP)
# Lines from the wrapper chain shown live while a pass runs, so a pass queued
# on the gpu lock says so; the demo's own log stays captured.
LIVE_LINE_PREFIXES = ("ir-run: ", "ir-acquire: ")
# Margin past ir-run's own worst case: start-up, the Windows HOST-CLOSED
# identity lookup, and scheduling noise.
PASS_BACKSTOP_SLACK = 60


# One encoding of where a demo keeps its reference set. The per-demo path, the
# backend reference dir, and the tree-wide glob all derive from these, so a
# layout change can't leave the glob silently matching nothing.
REFERENCES_SUBDIR = Path("test") / "references"
MANIFEST_NAME = "manifest.json"
MANIFEST_GLOB = f"*/{(REFERENCES_SUBDIR / MANIFEST_NAME).as_posix()}"


def _demos_root(worktree: Path) -> Path:
    return worktree / "creations" / "demos"


def _manifest_roots(worktree: Path) -> list[Path]:
    creations = worktree / "creations"
    return [creations / "demos", creations / "editors"]


# Tracked creations that sit directly under creations/ rather than in a
# manifest root. Named one by one: a creations/* glob would reach the
# gitignored private creations beside them.
STANDALONE_CREATIONS = ("launcher",)


def _manifest_paths(worktree: Path) -> list[Path]:
    """Every reference manifest the tree ships, in a stable sorted order."""
    paths = [path for root in _manifest_roots(worktree)
             for path in root.glob(MANIFEST_GLOB)]
    paths += [manifest for name in STANDALONE_CREATIONS
              if (manifest := _manifest_path(worktree / "creations" / name)).is_file()]
    return sorted(paths)


def _manifest_path(demo_dir: Path) -> Path:
    return demo_dir / REFERENCES_SUBDIR / MANIFEST_NAME


def _git(worktree: Path, *args: str, check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", "-C", str(worktree), *args],
        capture_output=True,
        text=True,
        check=check,
    )


def _head_commit(worktree: Path) -> str:
    return _git(worktree, "rev-parse", "HEAD").stdout.strip()


def _merge_base(worktree: Path) -> str:
    proc = _git(worktree, "merge-base", "HEAD", "origin/master")
    commit = proc.stdout.strip()
    if not commit:
        raise SystemExit("git merge-base HEAD origin/master returned no commit")
    return commit


def _build_type(build_dir: Path) -> str:
    cache = build_dir / "CMakeCache.txt"
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("CMAKE_BUILD_TYPE:"):
            return line.partition("=")[2] or "unknown"
    return "unknown"


def _control_cache_root() -> Path:
    state_dir = Path(os.environ.get("FLEET_STATE_DIR", Path.home() / ".fleet" / "state"))
    return state_dir / CONTROL_CACHE_SUBDIR


def _control_path(preset: str, commit: str) -> Path:
    return _control_cache_root() / preset / f"{commit}.json"


def _write_json_temp(path: Path, record: dict[str, Any]) -> Path:
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", dir=path.parent,
            prefix=f".{path.name}.", suffix=".tmp", delete=False,
        ) as temp:
            temp_path = Path(temp.name)
            json.dump(record, temp, indent=2, sort_keys=True)
            temp.write("\n")
            temp.flush()
            os.fsync(temp.fileno())
        return temp_path
    except BaseException:
        if "temp_path" in locals():
            temp_path.unlink(missing_ok=True)
        raise


def _write_json_atomic(path: Path, record: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp_path = _write_json_temp(path, record)
    try:
        temp_path.replace(path)
    except BaseException:
        temp_path.unlink(missing_ok=True)
        raise


def _row_verdict(row: dict[str, Any]) -> str:
    return {"skip": "SKIP", "host-closed": "HOST-CLOSED",
            "timeout": "TIMEOUT", "lock-failed": "LOCK-FAILED"}.get(
                row["kind"], "PASS" if row["pass"] else "FAIL")


# Rows that carry no pixel verdict, so control grading never reads them.
NO_VERDICT_KINDS = {"skip", "host-closed", "timeout", "lock-failed"}


def _row_metrics(row: dict[str, Any]) -> dict[str, Any]:
    result = row.get("result") or {}
    return {key: value for key, value in result.items()
            if key not in {"pass", "reason", "diff_path", "metric"}}


def _result_record(*, results: list[dict[str, Any]], worktree: Path,
                   build_dir: Path, preset: str,
                   tracker: int | None) -> dict[str, Any] | None:
    if not results or any(not result.get("recordable") for result in results):
        return None
    rows = []
    for result in results:
        for row in result.get("rows", []):
            rows.append({
                "demo": result["demo"],
                "shot": row["label"],
                "kind": row["kind"],
                "verdict": _row_verdict(row),
                "metrics": _row_metrics(row),
            })
    record: dict[str, Any] = {
        "version": 1,
        "commit": _head_commit(worktree),
        "preset": preset,
        "build_type": _build_type(build_dir),
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "rows": rows,
    }
    if tracker is not None:
        record["tracker"] = tracker
    return record


def _validate_control_source(worktree: Path) -> None:
    dirty = _git(worktree, "status", "--porcelain", "--untracked-files=normal").stdout
    if dirty:
        raise SystemExit("--record-control requires a clean worktree")
    on_master = _git(
        worktree, "merge-base", "--is-ancestor", "HEAD", "origin/master",
        check=False,
    )
    if on_master.returncode != 0:
        raise SystemExit(
            "--record-control requires HEAD to be a commit on origin/master"
        )


def _prune_controls(preset_dir: Path) -> None:
    records = sorted(
        preset_dir.glob("*.json"),
        key=lambda path: path.stat().st_mtime_ns,
        reverse=True,
    )
    for stale in records[CONTROL_CACHE_LIMIT:]:
        stale.unlink()


def _store_control(record: dict[str, Any]) -> Path:
    path = _control_path(record["preset"], record["commit"])
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        print(f"[render-verify] control already exists; keeping {path}")
        return path
    temp_path = _write_json_temp(path, record)
    try:
        os.link(temp_path, path)
    except FileExistsError:
        print(f"[render-verify] control already exists; keeping {path}")
        return path
    finally:
        temp_path.unlink(missing_ok=True)
    _prune_controls(path.parent)
    print(f"[render-verify] recorded control {path}")
    return path


def _row_key(row: dict[str, Any]) -> tuple[str, str, str]:
    return row["demo"], row["shot"], row["kind"]


def _control_row_matches(control_rows: dict[tuple[str, str, str], dict[str, Any]],
                         result: dict[str, Any], row: dict[str, Any]) -> bool:
    control_row = control_rows.get((result["demo"], row["label"], row["kind"]))
    metrics = _row_metrics(row)
    return (control_row is not None
            and control_row.get("verdict") == "FAIL"
            and bool(metrics)
            and control_row.get("metrics") == metrics)


def _grade_against_control(*, results: list[dict[str, Any]], worktree: Path,
                           preset: str) -> None:
    base = _merge_base(worktree)
    path = _control_path(preset, base)
    control = None
    if path.exists():
        with path.open(encoding="utf-8") as stream:
            candidate = json.load(stream)
        if candidate.get("commit") == base and candidate.get("preset") == preset:
            control = candidate

    failures = [
        (result, row)
        for result in results
        for row in result.get("rows", [])
        if row["kind"] not in NO_VERDICT_KINDS and not row["pass"]
    ]
    if not failures:
        return

    if control is None:
        print(f"[render-verify] no control for merge base {base} ({preset})")
        print("[render-verify] record one with: "
              "python3 scripts/render-verify.py --all --record-control")
        for result, row in failures:
            print(f"  - {result['demo']}:{row['label']}: no control")
            result["rc"] = 1
        print(f"[render-verify] control grade: FAIL "
              f"({len(failures)} without a control)")
        return

    control_rows = {_row_key(row): row for row in control.get("rows", [])}
    tracker = control.get("tracker")
    inherited_count = 0
    moved_count = 0
    for result, row in failures:
        inherited = _control_row_matches(control_rows, result, row)
        if inherited:
            inherited_count += 1
            tracker_note = f" tracker=#{tracker}" if tracker is not None else ""
            print(f"  - {result['demo']}:{row['label']}: inherited{tracker_note}")
        else:
            moved_count += 1
            print(f"  - {result['demo']}:{row['label']}: moved")
            result["rc"] = 1

    for result in results:
        result_failures = [row for row in result.get("rows", [])
                           if row["kind"] not in NO_VERDICT_KINDS
                           and not row["pass"]]
        if (result_failures and result.get("recordable")
                and all(_control_row_matches(control_rows, result, row)
                        for row in result_failures)):
            result["rc"] = 0
    grade = "PASS" if moved_count == 0 and all(r["rc"] == 0 for r in results) else "FAIL"
    print(f"[render-verify] control grade: {grade} "
          f"({inherited_count} inherited, {moved_count} moved)")


def _declared_targets(worktree: Path) -> dict[str, str]:
    """Map each committed manifest's ``target`` to its creation-relative dir.

    The manifest is the authoritative statement of which CMake target a
    reference set gates; ``_target_to_demo_name`` is only an inference over the
    target *name*, and the tree has a demo where the two disagree
    (``IRLightingSdfBlocker`` lives in ``creations/demos/lighting``). Reading
    the declaration instead of re-deriving it is what keeps that demo reachable
    without out-of-band knowledge.

    Insertion order follows the glob's sort, so ``--all`` sweeps demos in a
    stable, filesystem-independent order.
    """
    creations_root = worktree / "creations"
    mapping: dict[str, str] = {}
    for path in _manifest_paths(worktree):
        creation_dir = path.parents[2]
        creation = creation_dir.relative_to(creations_root).as_posix()
        try:
            with path.open() as f:
                data = json.load(f)
        except (OSError, json.JSONDecodeError) as e:
            # One malformed manifest must not make every *other* target
            # unresolvable. If this is the manifest we actually needed,
            # _load_manifest re-reads it and fails loudly with the same error.
            print(f"[render-verify] warning: skipping unreadable manifest "
                  f"{path}: {e}", file=sys.stderr)
            continue
        target = data.get("target")
        if not isinstance(target, str) or not target:
            continue
        prev = mapping.get(target)
        if prev is not None and prev != creation:
            raise SystemExit(
                f"two manifests declare target '{target}': "
                f"creations/{prev} and creations/{creation} — a target "
                f"must name exactly one reference set"
            )
        mapping[target] = creation
    return mapping


def _resolve_demo_dir(worktree: Path, target: str,
                      explicit: str | None) -> Path:
    """Locate the demo directory whose reference set gates ``target``.

    Resolution order:
      1. ``--demo`` — an explicit override always wins.
      2. the manifest that declares ``"target": <target>`` (authoritative).
      3. ``_target_to_demo_name`` inference over the target name — the
         historical behavior, kept so a demo can still be run before its
         manifest declares a target.
    """
    creations_root = worktree / "creations"
    demos_root = _demos_root(worktree)
    if explicit:
        demo_dir = creations_root / explicit if "/" in explicit else demos_root / explicit
        if not demo_dir.exists():
            raise SystemExit(f"demo dir not found: {demo_dir}")
        return demo_dir

    declared = _declared_targets(worktree).get(target)
    if declared is not None:
        return creations_root / declared

    demo_dir = demos_root / _target_to_demo_name(target)
    if not demo_dir.exists():
        raise SystemExit(
            f"no demo found for target '{target}': no manifest matching "
            f"{', '.join(str(root / MANIFEST_GLOB) for root in _manifest_roots(worktree))} "
            f"declares it, and the name-inferred "
            f"fallback {demo_dir} does not exist. Pass --demo <dir> to name "
            f"the directory explicitly."
        )
    return demo_dir


def _load_manifest(demo_dir: Path) -> dict[str, Any]:
    path = _manifest_path(demo_dir)
    if not path.exists():
        raise SystemExit(f"manifest not found: {path}")
    try:
        with path.open() as f:
            data = json.load(f)
    except json.JSONDecodeError as e:
        raise SystemExit(f"manifest {path} is not valid JSON: {e}")
    shots = data.get("shots")
    if not isinstance(shots, list) or not shots:
        raise SystemExit(
            f"manifest {path} must contain a non-empty 'shots' array"
        )
    return data


# Crop-exclusion (the reason a bare ``screenshot_*.png`` glob is wrong) lives in
# verify_common.FULL_FRAME_RE / collect_full_frames — one definition for the
# whole harness family. Crops are still compared here, but via the
# manifest-driven ``crops`` gate (see ``evaluate_shots``), which *constructs*
# each crop filename from its full frame rather than globbing.


def _collect_all_shots(shots_dir: Path) -> list[Path]:
    """All full-frame captures in index order, with no count expectation.

    The default pass knows exactly how many shots it gates (``_collect_shots``
    asserts the count). An ``extra_runs`` pass instead gates a *slice* of a
    larger capture — e.g. canvas_stress ``--only compare`` still emits every
    default-scene shot (the leading frames render a near-empty scene) and
    appends the compare shots at the tail — so its mapping is positional into
    the full list, resolved by the pass's ``capture_offset``.
    """
    return verify_common.collect_full_frames(shots_dir)


def _collect_shots(shots_dir: Path, num_shots: int) -> list[Path]:
    shots = _collect_all_shots(shots_dir)
    if len(shots) < num_shots:
        raise SystemExit(
            f"expected {num_shots} screenshots in {shots_dir}, got {len(shots)}"
        )
    if len(shots) > num_shots:
        print(
            f"[render-verify] warning: captured {len(shots)} shots, "
            f"manifest expects {num_shots}; ignoring extras"
        )
    return shots[:num_shots]


def _slice_capture(all_shots: list[Path], offset: int, count: int,
                   pass_name: str) -> list[Path]:
    """Pick ``count`` captures starting at ``offset`` (Python-negative ok).

    A negative ``offset`` indexes from the end, so a tail-appended block (the
    compare shots) stays correctly mapped even as leading default shots are
    added or removed over time — the offset only couples to the block's own
    length, which is co-located in the demo's shot-list source.
    """
    start = offset if offset >= 0 else len(all_shots) + offset
    if start < 0 or start + count > len(all_shots):
        raise SystemExit(
            f"extra run '{pass_name}': capture_offset {offset} + {count} shots "
            f"is out of range for the {len(all_shots)} captured screenshots — "
            f"did the demo args emit a different shot count than expected?"
        )
    return all_shots[start:start + count]


def _compare_shot(actual: Path, reference: Path, thresholds: dict[str, Any],
                  diff_out: Path | None) -> dict[str, Any]:
    cmd = [
        sys.executable, str(RENDER_COMPARE),
        str(actual), str(reference),
        "--json",
        "--per-pixel-tol", str(thresholds.get("per_pixel_tol", 8)),
        "--threshold-match-pct", str(thresholds.get("match_pct", 99.9)),
        "--threshold-max-delta", str(thresholds.get("max_delta", 64)),
        "--threshold-psnr", str(thresholds.get("psnr_db", 35.0)),
    ]
    if diff_out:
        cmd.extend(["--diff-out", str(diff_out)])
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode == 2:
        raise SystemExit(f"render-compare errored: {proc.stderr}")
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as e:
        raise SystemExit(f"render-compare returned non-JSON: {proc.stdout!r} ({e})")


# ── ROI crops ────────────────────────────────────────────────────────────
# A shot's ROI crops are captured by VideoManager::writePendingRoiCrops as
# ``screenshot_<idx>_<shotLabel>__crop_<cropLabel>.png`` alongside the
# full-frame ``screenshot_<idx>.png``. The committed reference for a crop
# drops the per-run index prefix: ``<shotLabel>__crop_<cropLabel>.png``.
# Crops are compared only when the manifest's ``crops`` block opts the shot
# in — a demo may emit inspection-only crops that aren't part of the gate.

def _crop_capture_path(fullframe: Path, shot_label: str, crop_label: str) -> Path:
    """Captured-crop path for a full-frame, given its shot + crop labels.

    Reuses the full-frame's index (its ``stem``) so the crop and frame stay
    paired even across re-runs where the absolute index drifts.
    """
    return fullframe.with_name(f"{fullframe.stem}_{shot_label}__crop_{crop_label}.png")


def _crop_reference_name(shot_label: str, crop_label: str) -> str:
    return f"{shot_label}__crop_{crop_label}.png"


def _label_index(shot_labels: list[str]) -> dict[str, int]:
    return {label: i for i, label in enumerate(shot_labels)}


# ── Structural-metric gates ──────────────────────────────────────────────
# A structural gate asserts a backend-agnostic, zoom-stable property of one
# capture (e.g. shadow hole_ratio) instead of a pixel-diff against a per-
# backend reference. Each ``metric`` name maps to a sibling
# ``render-<metric>-metric.py`` script with a uniform CLI contract:
#   * positional ``image`` (the PNG to measure)
#   * ``--roi x,y,w,h`` (optional; default = whole image)
#   * one ``--<threshold-key>`` flag per manifest threshold key
#     (``max_hole_ratio`` -> ``--max-hole-ratio`` etc.)
#   * emits a JSON object on stdout; exit 0 = within thresholds, 1 = a
#     threshold was exceeded, 2 = I/O or format error.
# render-shadow-metric.py implements it; coverage / silhouette / clip metrics
# sit behind the same contract.

def _run_structural_metric(image: Path, entry: dict[str, Any],
                           shot_label: str) -> dict[str, Any]:
    metric = entry.get("metric")
    if not metric:
        raise SystemExit(
            f"structural entry for shot '{shot_label}' is missing a 'metric' key"
        )
    threshold_keys = [k for k in entry if k not in ("metric", "roi", "roi_at")]
    if not threshold_keys:
        raise SystemExit(
            f"structural '{metric}' gate on shot '{shot_label}' declares no "
            f"thresholds — the gate would always pass; add e.g. max_hole_ratio"
        )
    script = SCRIPT_DIR / f"render-{metric}-metric.py"
    if not script.exists():
        raise SystemExit(
            f"structural metric '{metric}' (shot '{shot_label}') is not "
            f"implemented: no {script.name}. See epic #1766 T-3."
        )

    cmd = [sys.executable, str(script), str(image)]
    roi = entry.get("roi")
    if roi is not None:
        roi_at = entry.get("roi_at")
        if roi_at is not None:
            # `roi` was measured against a capture of size `roi_at` (e.g. a
            # macOS HiDPI 2x framebuffer); scale it proportionally to this
            # capture's actual size so the gate stays backend-agnostic across
            # DPI scales (a 1x windows-debug/linux-debug capture is half the
            # pixel dimensions of the 2x macos-debug capture the ROI is
            # calibrated against).
            actual_w, actual_h = verify_common.png_dimensions(image)
            ref_w, ref_h = roi_at
            rx, ry, rw, rh = roi
            roi = (
                round(rx * actual_w / ref_w), round(ry * actual_h / ref_h),
                round(rw * actual_w / ref_w), round(rh * actual_h / ref_h),
            )
        cmd.extend(["--roi", ",".join(str(v) for v in roi)])
    for key in threshold_keys:
        cmd.extend([f"--{key.replace('_', '-')}", str(entry[key])])

    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode == 2:
        reason = (proc.stderr or proc.stdout).strip()
        raise SystemExit(
            f"render-{metric}-metric errored on '{image.name}': {reason}"
        )
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as e:
        raise SystemExit(
            f"render-{metric}-metric returned non-JSON: {proc.stdout!r} ({e})"
        )
    # The exit code is the authoritative pass/fail (0 within thresholds, 1
    # exceeded); the JSON carries the measured metrics + a human reason.
    data["pass"] = proc.returncode == 0
    data["metric"] = metric
    return data


def evaluate_shots(
    *,
    captured: list[Path],
    shot_labels: list[str],
    ref_dir: Path,
    diff_dir: Path,
    thresholds: dict[str, Any],
    crops: dict[str, list[str]] | None = None,
    structural: dict[str, list[dict[str, Any]]] | None = None,
    structural_only: set[str] | None = None,
    missing_ref_is_skip: bool = False,
    backend: str | None = None,
) -> list[dict[str, Any]]:
    """Compare captures and run structural gates; return one row per check.

    Each row is ``{label, kind, pass, ...}`` where ``kind`` is ``frame``
    (full-frame pixel-diff), ``crop`` (ROI-crop pixel-diff), ``struct``
    (structural-metric gate) or ``skip`` (a frame whose backend reference is
    not yet committed; non-fatal). Pure given its inputs — no build/run — so
    the gate logic is unit-testable against synthetic captures + references.

    ``structural_only`` shots are still captured (so the index→reference map
    stays aligned) but skip the full-frame pixel-diff and need no committed
    reference PNG — they're gated purely by their ``structural`` entries
    (an analytic oracle, deterministic at zoom where pixel-diff is excluded).

    ``missing_ref_is_skip`` flips a missing full-frame reference from a hard
    FAIL into a non-fatal ``skip`` row. The default-pass references are always
    committed for both backends, so a missing one there is a real failure; an
    ``extra_runs`` pass (e.g. canvas_stress ``--only compare``) blesses its
    references per-host, so a backend that hasn't captured them yet must skip
    rather than fail the whole run while the cross-host handoff is in flight.
    """
    rows: list[dict[str, Any]] = []
    crops = crops or {}
    structural = structural or {}
    structural_only = structural_only or set()
    label_index = _label_index(shot_labels)

    # 1. Full-frame pixel-diff (the original gate; unchanged behavior). A
    #    structural-only shot is captured but not pixel-diffed — it has no
    #    reference PNG and is gated solely by its structural entries (step 3).
    for actual, label in zip(captured, shot_labels):
        if label in structural_only:
            continue
        reference = ref_dir / f"{label}.png"
        if not reference.exists():
            if missing_ref_is_skip:
                rows.append({"label": label, "kind": "skip", "pass": True,
                             "reason": f"no {backend or ref_dir.name} reference "
                                       f"yet — bless with --update-references "
                                       f"on this host"})
                continue
            rows.append({"label": label, "kind": "frame", "pass": False,
                         "reason": f"no reference at {reference}"})
            continue
        result = _compare_shot(actual, reference, thresholds,
                               diff_dir / f"{label}.diff.png")
        rows.append({"label": label, "kind": "frame",
                     "pass": result["pass"], "result": result})

    # 2. ROI-crop pixel-diff (manifest-opted-in shots only).
    for label, crop_labels in crops.items():
        if label not in label_index:
            raise SystemExit(
                f"manifest 'crops' references unknown shot '{label}' "
                f"(not in 'shots')"
            )
        fullframe = captured[label_index[label]]
        for crop_label in crop_labels:
            disp = f"{label}:{crop_label}"
            actual_crop = _crop_capture_path(fullframe, label, crop_label)
            reference = ref_dir / _crop_reference_name(label, crop_label)
            if not actual_crop.exists():
                rows.append({"label": disp, "kind": "crop", "pass": False,
                             "reason": f"crop not captured ({actual_crop.name}) "
                                       f"— does the shot declare this RoiCrop?"})
                continue
            if not reference.exists():
                rows.append({"label": disp, "kind": "crop", "pass": False,
                             "reason": f"no reference at {reference}"})
                continue
            result = _compare_shot(actual_crop, reference, thresholds,
                                   diff_dir / f"{label}__crop_{crop_label}.diff.png")
            rows.append({"label": disp, "kind": "crop",
                         "pass": result["pass"], "result": result})

    # 3. Structural-metric gates (manifest-opted-in shots only).
    for label, entries in structural.items():
        if label not in label_index:
            raise SystemExit(
                f"manifest 'structural' references unknown shot '{label}' "
                f"(not in 'shots')"
            )
        fullframe = captured[label_index[label]]
        for entry in entries:
            result = _run_structural_metric(fullframe, entry, label)
            disp = f"{label}:{result['metric']}"
            rows.append({"label": disp, "kind": "struct",
                         "pass": result["pass"], "result": result,
                         "reason": result.get("reason")})

    return rows


def _validate_structural_only(structural_only: set[str], shots: list[str],
                              structural: dict[str, Any],
                              *, pass_name: str | None = None) -> None:
    """Reject a ``structural_only`` label that would be captured-but-ungated.

    A ``structural_only`` shot is captured (so the index→reference map stays
    aligned) but skipped by the pixel-diff, so its *only* gate is its
    ``structural`` entry. A label with no such entry produces zero result
    rows and the run reports PASS — captured, never checked.

    Called once per **resolved pass**, the top-level manifest counting as
    one: ``main()`` passes ``pass_name=None``, ``_parse_extra_runs`` passes
    the pass's name. Both lanes must route through here rather than inline
    a copy — a check written into one lane reaches only that lane, which is
    how ``extra_runs`` (where most ``structural_only`` shots live) went
    unguarded.
    """
    # Message shaping is the only thing the two lanes disagree on: a per-pass
    # failure has to name its pass and scope 'shots' / 'structural' to it.
    where = "" if pass_name is None else f"extra run '{pass_name}': "
    block = "manifest 'structural_only'" if pass_name is None else "'structural_only'"
    shots_ref = "'shots'" if pass_name is None else "this pass's 'shots'"
    gate_scope = "" if pass_name is None else " for this pass"
    # sorted(): a set's iteration order varies with PYTHONHASHSEED, so an
    # unsorted walk reports a different one of several bad labels per run.
    for label in sorted(structural_only):
        if label not in shots:
            raise SystemExit(
                f"{where}{block} references unknown shot '{label}' "
                f"(not in {shots_ref})"
            )
        if label not in structural:
            raise SystemExit(
                f"{where}shot '{label}' is 'structural_only' but has no "
                f"'structural' gate{gate_scope} — it would be captured but "
                f"never checked. Add a structural entry or drop it from "
                f"structural_only."
            )


def _parse_demo_args(manifest: dict[str, Any]) -> list[str]:
    """Validate the optional top-level ``demo_args`` key (default pass).

    A list of strings appended to the default pass's run command after
    ``--auto-screenshot N``; CLI ``--demo-arg`` values follow it. Absent (or
    empty) means the default pass runs the demo bare. Unlike an ``extra_runs``
    entry's ``demo_args`` this may be empty — the key is optional, so an empty
    list and a missing key mean the same thing.
    """
    raw = manifest.get("demo_args", [])
    if not isinstance(raw, list) or not all(isinstance(a, str) for a in raw):
        raise SystemExit(
            "manifest 'demo_args' must be a list of strings (the args the "
            "default pass appends after --auto-screenshot)"
        )
    return raw


def _parse_sweep_backends(manifest: dict[str, Any]) -> tuple[str, ...] | None:
    """Validate the optional ``sweep_backends`` key; ``None`` when absent.

    A malformed value is a manifest error, never an empty scope: a typo that
    parsed as "no presets" would silently drop the target from every sweep.
    """
    if "sweep_backends" not in manifest:
        return None
    raw = manifest["sweep_backends"]
    known = verify_common.KNOWN_PRESETS
    if not isinstance(raw, list) or not raw \
            or not all(isinstance(p, str) for p in raw):
        raise SystemExit(
            f"manifest 'sweep_backends' must be a non-empty list of preset "
            f"names ({', '.join(known)})"
        )
    unknown = [p for p in raw if p not in known]
    if unknown:
        raise SystemExit(
            f"manifest 'sweep_backends' names unknown preset(s) "
            f"{', '.join(unknown)}; known presets are {', '.join(known)}"
        )
    if len(set(raw)) != len(raw):
        raise SystemExit("manifest 'sweep_backends' lists a preset twice")
    return tuple(raw)


def _sweep_excludes(manifest: dict[str, Any], backend: str) -> bool:
    """Whether ``--all`` leaves this target out of the sweep on ``backend``.

    Only a known preset can be excluded. On an unrecognized host every target
    stays in scope, so its missing reference sets read ERROR rather than the
    whole sweep exiting 0 with no checks.
    """
    scope = _parse_sweep_backends(manifest)
    return (scope is not None and backend in verify_common.KNOWN_PRESETS
            and backend not in scope)


def _parse_extra_runs(manifest: dict[str, Any]) -> list[dict[str, Any]]:
    """Validate + normalize the optional ``extra_runs`` manifest block.

    Each entry declares a *second capture pass* with its own demo args and
    gated reference subset, so a manifest can gate
    shots that the default scene suppresses (e.g. canvas_stress
    ``compare_yaw0`` / ``compare_yaw_q``, which only spawn under
    ``--only compare`` — a flag that hides the default groups). Fields:

      * ``name`` (required)      — pass label for logs / diff filenames.
      * ``demo_args`` (required) — args appended after ``--auto-screenshot N``.
                                   An empty list requests a plain launch.
      * ``target``                — optional executable override for this pass.
      * ``shots`` (required)     — gated labels, positional into this pass's
                                   captures starting at ``capture_offset``.
      * ``capture_offset``       — index of the first gated shot in the pass's
                                   full capture list (default 0; negative =
                                   from the tail, for end-appended shots).
      * ``warmup`` — optional per-pass warmup. ``--warmup`` wins over both
        manifest values. Otherwise, use the pass value, the top-level value,
        or 10, in that order.
      * ``thresholds`` — optional per-pass override that falls back to the
        top-level manifest value when unset.
      * ``crops`` / ``structural`` / ``structural_only`` — optional
        per-pass overrides; each defaults to **empty**, not to the
        top-level manifest value — a pass that wants one of these gates
        must declare it itself. A per-pass ``structural_only`` label must
        have a matching per-pass ``structural`` entry — enforced by the
        same ``_validate_structural_only`` the top-level block runs.

    An *expected-failure* pass replaces ``shots`` with ``expected_exit`` (an
    exit status ``_is_matchable_exit`` admits) and ``expect_output`` (a
    substring the run must print): it proves the target rejects its
    ``demo_args``, captures nothing and blesses nothing, and takes none of
    the capture fields above.

    A manifest with no ``extra_runs`` behaves exactly as before.
    """
    raw = manifest.get("extra_runs", [])
    if not isinstance(raw, list):
        raise SystemExit("manifest 'extra_runs' must be a list")
    parsed: list[dict[str, Any]] = []
    seen: set[str] = set()
    for i, entry in enumerate(raw):
        if not isinstance(entry, dict):
            raise SystemExit(f"manifest 'extra_runs'[{i}] must be an object")
        name = entry.get("name")
        if not isinstance(name, str) or not name:
            raise SystemExit(f"manifest 'extra_runs'[{i}] needs a non-empty 'name'")
        if name in seen:
            raise SystemExit(f"manifest 'extra_runs' has a duplicate name '{name}'")
        seen.add(name)
        if "demo_args" not in entry:
            raise SystemExit(
                f"extra run '{name}': 'demo_args' must be an explicit list of "
                "strings (use [] for a plain launch)"
            )
        demo_args = entry["demo_args"]
        if not isinstance(demo_args, list) \
                or not all(isinstance(a, str) for a in demo_args):
            raise SystemExit(
                f"extra run '{name}': 'demo_args' must be a list of strings "
                f"(use [] for a plain launch)"
            )
        pass_target = entry.get("target")
        if pass_target is not None and (not isinstance(pass_target, str) or not pass_target):
            raise SystemExit(f"extra run '{name}': 'target' must be a non-empty string")
        if "expected_exit" in entry:
            parsed.append(_parse_expected_exit_run(name, demo_args, entry))
            continue
        shots = entry.get("shots")
        if not isinstance(shots, list) or not shots \
                or not all(isinstance(s, str) for s in shots):
            raise SystemExit(
                f"extra run '{name}': 'shots' must be a non-empty list of "
                f"reference labels to gate"
            )
        offset = entry.get("capture_offset", 0)
        if not isinstance(offset, int):
            raise SystemExit(
                f"extra run '{name}': 'capture_offset' must be an integer"
            )
        structural = entry.get("structural", {})
        structural_only = set(entry.get("structural_only", []))
        _validate_structural_only(structural_only, shots, structural,
                                  pass_name=name)
        parsed.append({
            "name": name,
            "demo_args": demo_args,
            **({"target": pass_target} if pass_target is not None else {}),
            "shots": shots,
            "capture_offset": offset,
            "warmup": entry.get("warmup"),
            "thresholds": entry.get("thresholds"),
            "crops": entry.get("crops", {}),
            "structural": structural,
            "structural_only": structural_only,
        })
    return parsed


EXPECTED_EXIT_FIELDS = {"name", "demo_args", "target", "expected_exit", "expect_output", "warmup"}


def _is_matchable_exit(code: int) -> bool:
    """True for a status ``_expected_exit_row`` can observe.

    A shell exit status is 0-255, and ir-run decodes 129-192 as a signal
    death (``128 + N``), so only 1-128 and 193-255 reach ``signal=none``.
    """
    return 1 <= code <= 128 or 193 <= code <= 255


def _parse_expected_exit_run(name: str, demo_args: list[str],
                             entry: dict[str, Any]) -> dict[str, Any]:
    expected = entry["expected_exit"]
    if not isinstance(expected, int) or isinstance(expected, bool) \
            or not _is_matchable_exit(expected):
        raise SystemExit(
            f"extra run '{name}': 'expected_exit' must be an exit status ir-run "
            f"reports with signal=none (1-128 or 193-255)"
        )
    expect_output = entry.get("expect_output")
    if not isinstance(expect_output, str) or not expect_output:
        raise SystemExit(
            f"extra run '{name}': an 'expected_exit' pass needs a non-empty "
            f"'expect_output' substring"
        )
    capture_fields = sorted(set(entry) - EXPECTED_EXIT_FIELDS)
    if capture_fields:
        raise SystemExit(
            f"extra run '{name}': an 'expected_exit' pass captures nothing, so "
            f"it takes no {', '.join(capture_fields)}"
        )
    return {
        "name": name,
        "demo_args": demo_args,
        **({"target": entry["target"]} if "target" in entry else {}),
        "expected_exit": expected,
        "expect_output": expect_output,
        "warmup": entry.get("warmup"),
    }


def _env_seconds(name: str, default: int) -> int:
    value = os.environ.get(name, "")
    return int(value) if value.isdigit() else default


def _export_queue_bound() -> int:
    """Resolve the gpu-lock queue bound once and export it to every pass.

    ``ir-acquire --queue-timeout`` reads the same env → host.toml →
    concurrency.toml layers the lock wait enforces, so each pass's ir-run sees
    the eligible-contention bound the queue actually enforces.
    """
    try:
        done = subprocess.run([verify_common.resolve_bash(), str(IR_ACQUIRE),
                               "--queue-timeout"], capture_output=True, text=True,
                              timeout=30, check=False)
        resolved = done.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        resolved = ""
    if not resolved.isdigit():
        resolved = str(_env_seconds("IR_QUEUE_TIMEOUT", 600))
        print(f"[render-verify] warning: could not resolve the queue bound "
              f"through {IR_ACQUIRE}; using {resolved}s", file=sys.stderr)
    os.environ["IR_QUEUE_TIMEOUT"] = resolved
    return int(resolved)


def _pass_backstop_seconds(timeout: int) -> int:
    """Post-grant bound on one capture pass, strictly past ir-run's own.

    ir-run returns within ``timeout`` of the run clock starting plus three
    ``IR_RUN_KILL_GRACE`` stages (TERM to SIGKILL, the launch's exit, the
    output drain). The backstop starts from ir-run's run-clock marker and must
    stay larger than that sum: its group TERM reaches ir-acquire, which
    releases the lock, so firing first could free the GPU under a still-running
    exe. Quiet-window deferral before the marker has no independent wall bound.
    """
    return (timeout + 3 * _env_seconds("IR_RUN_KILL_GRACE", 5)
            + PASS_BACKSTOP_SLACK)


def _stop_process_tree(proc: subprocess.Popen[str], grace: int) -> None:
    """TERM, then SIGKILL, the pass's whole process tree.

    The pass runs as a session leader, so its pid is the process group every
    descendant (bash, ir-run, ir-acquire, the exe) inherits; killing only the
    leader would orphan the exe.
    """
    if os.name == "nt":
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)],
                       capture_output=True, check=False)
    else:
        for sig in (signal.SIGTERM, signal.SIGKILL):
            try:
                os.killpg(proc.pid, sig)
            except ProcessLookupError:
                break
            try:
                proc.wait(timeout=grace)
            except subprocess.TimeoutExpired:
                pass
    try:
        proc.wait(timeout=grace)
    except subprocess.TimeoutExpired:
        pass


def _run_pass_process(argv: list[str], *, cwd: Path, backstop: int,
                      pass_label: str) -> tuple[int, str, bool]:
    """Run one pass until completion or ``backstop`` seconds after grant.

    Returns ``(returncode, output, backstop_fired)``; ``output`` interleaves
    stdout and stderr in arrival order. Wrapper status lines
    (``LIVE_LINE_PREFIXES``) print live as they arrive.
    """
    # The demo logs arbitrary OS-provided strings at startup — audio/MIDI
    # device names enumerate through here, and on some hosts those carry
    # non-UTF-8 bytes (e.g. a Mac-Roman curly apostrophe in "Robert's iPhone").
    # The captured output is only used for the crash tail and ir-run's RESULT
    # token, so decode tolerantly instead of letting a stray byte abort the
    # whole run.
    proc = subprocess.Popen(argv, cwd=str(cwd), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True,
                            errors="replace", start_new_session=os.name != "nt")
    lines: list[str] = []
    stream = proc.stdout
    run_clock_started = threading.Event()

    def pump() -> None:
        try:
            for line in stream or ():
                lines.append(line)
                if line.startswith("ir-run: ") and line.rstrip().endswith("run clock started"):
                    run_clock_started.set()
                if line.startswith(LIVE_LINE_PREFIXES):
                    print(f"    ({pass_label}) {line.rstrip()}", flush=True)
        finally:
            if stream is not None:
                stream.close()

    reader = threading.Thread(target=pump, daemon=True)
    reader.start()
    grace = _env_seconds("IR_RUN_KILL_GRACE", 5)
    fired = False
    try:
        while proc.poll() is None and not run_clock_started.wait(timeout=0.05):
            pass
        if proc.poll() is None:
            proc.wait(timeout=backstop)
    except subprocess.TimeoutExpired:
        fired = True
        _stop_process_tree(proc, grace)
    except BaseException:
        # Its own session puts the pass out of reach of a terminal Ctrl-C.
        _stop_process_tree(proc, grace)
        raise
    # A descendant outside the process tree can hold the pipe open forever.
    reader.join(timeout=grace)
    return (proc.returncode if proc.returncode is not None else -signal.SIGKILL,
            "".join(lines), fired)


def _fleet_run_cmd(*, build_dir: Path | None, timeout: int, target: str,
                   warmup: int, demo_args: list[str]) -> list[str]:
    """The ``fleet-run`` argv for one pass, pinned to ``build_dir`` when given."""
    run_cmd = [verify_common.resolve_fleet_run()]
    if build_dir is not None:
        run_cmd.extend(["--build-dir", str(build_dir.resolve())])
    run_cmd.extend(["--timeout", str(timeout), target, "--auto-screenshot", str(warmup)])
    run_cmd.extend(demo_args)
    return run_cmd


def _run_capture(*, worktree: Path, target: str, shots_dir: Path, warmup: int,
                 timeout: int, demo_args: list[str],
                 pass_label: str, confirm_builds: Callable[[], None],
                 build_dir: Path | None = None,
                 capture_dir: Path | None = None) -> tuple[int, str, str] | None:
    """Clear ``shots_dir`` and run one ``--auto-screenshot`` capture pass.

    Returns ``None`` only for exit 0 with ``RESULT=CLEAN``, else
    ``(returncode, tail, verdict)``: ``verdict`` is
    ``verify_common.HOST_CLOSED`` when ir-run proved Windows' hang handling
    closed the demo, ``verify_common.NO_DISPLAY`` for a host with no monitor,
    one of ``TIMEOUT_VERDICTS`` when the pass was stopped for running too
    long, ``verify_common.LOCK_FAILED`` when the gpu lock was never granted,
    else ``"CRASH"`` (failed or unproven completion). Each pass owns the
    whole ``shots_dir``, so the caller must collect this pass's screenshots
    before starting the next one. ``confirm_builds`` is what
    ``require_fresh_builds`` returned.
    """
    if shots_dir.exists():
        shutil.rmtree(shots_dir)
    shots_dir.mkdir(parents=True, exist_ok=True)

    run_cmd = _fleet_run_cmd(build_dir=build_dir, timeout=timeout, target=target,
                             warmup=warmup, demo_args=demo_args)
    print("+ " + " ".join(run_cmd), flush=True)
    backstop = _pass_backstop_seconds(timeout)
    returncode, output, fired = _run_pass_process(
        verify_common.platform_launch_argv(run_cmd), cwd=worktree,
        backstop=backstop, pass_label=pass_label)
    confirm_builds()
    result = BACKSTOP if fired else verify_common.run_result(output)
    if returncode != 0 or result != "CLEAN":
        if fired:
            print(f"[render-verify] ({pass_label}) pass outlived its {backstop}s "
                  f"post-grant backstop (--timeout {timeout}s + kill graces + "
                  f"slack); stopped its process tree.", file=sys.stderr)
        print(f"[render-verify] ({pass_label}) fleet-run exited "
              f"{returncode}, RESULT={result or 'MISSING'}; "
              f"tail of output follows:", file=sys.stderr)
        tail = output.splitlines()[-40:]
        for line in tail:
            print(f"    {line}", file=sys.stderr)
        verdict = (result if result in (verify_common.HOST_CLOSED, verify_common.NO_DISPLAY,
                                        verify_common.LOCK_FAILED, *TIMEOUT_VERDICTS)
                   else "CRASH")
        return (returncode, "\n".join(tail), verdict)
    if capture_dir is not None:
        # Preserve this clean pass before the next pass clears shots_dir.
        shutil.copytree(shots_dir, capture_dir / pass_label)
    return None


def _capture_pass(**kwargs: Any) -> tuple[int, str, str] | None:
    """``_run_capture``, re-run once when the host closed the demo.

    A HOST-CLOSED attempt says nothing about the demo, so its partial captures
    are discarded (the retry clears ``shots_dir``) and the identical pass runs
    once more. Only the retry's outcome is returned: a second HOST-CLOSED means
    this pass has no verdict. A CRASH is never retried.
    """
    outcome = _run_capture(**kwargs)
    if outcome is None or outcome[2] != verify_common.HOST_CLOSED:
        return outcome
    print(f"[render-verify] ({kwargs['pass_label']}) RESULT=HOST-CLOSED — "
          f"Windows hang handling closed the demo; host interference, not a "
          f"demo failure. Discarding this attempt and re-running the pass "
          f"once.", file=sys.stderr)
    return _run_capture(**kwargs)


def _host_closed_row(pass_label: str) -> dict[str, Any]:
    return {"label": pass_label, "kind": "host-closed", "pass": False,
            "reason": "closed twice by Windows hang handling (RESULT=HOST-CLOSED) "
                      "— no verdict; re-run"}


def _timeout_row(pass_label: str, verdict: str, timeout: int) -> dict[str, Any]:
    watchdog = f"ir-run watchdog at --timeout {timeout}s"
    bound = {
        verify_common.ALIVE_TIMEOUT: f"{watchdog} (RESULT=ALIVE-TIMEOUT)",
        verify_common.TERM_IGNORED: f"{watchdog}; TERM ignored, SIGKILLed "
                                    f"(RESULT=TERM-IGNORED)",
        BACKSTOP: f"render-verify backstop at {_pass_backstop_seconds(timeout)}s",
    }[verdict]
    return {"label": pass_label, "kind": "timeout", "pass": False,
            "reason": f"pass timed out: {bound} — captures not compared"}


def _lock_failed_row(pass_label: str) -> dict[str, Any]:
    bound = _env_seconds("IR_QUEUE_TIMEOUT", 600)
    return {"label": pass_label, "kind": "lock-failed", "pass": False,
            "reason": f"gpu lock not granted within the {bound}s queue bound "
                      f"(RESULT=LOCK-FAILED) — the demo never ran; re-run"}


def _outcome_row(pass_label: str, outcome: tuple[int, str, str] | None,
                 timeout: int) -> dict[str, Any] | None:
    """The no-verdict row a pass outcome stands for, else ``None``."""
    if outcome is None:
        return None
    if outcome[2] == verify_common.HOST_CLOSED:
        return _host_closed_row(pass_label)
    if outcome[2] == verify_common.LOCK_FAILED:
        return _lock_failed_row(pass_label)
    if outcome[2] in TIMEOUT_VERDICTS:
        return _timeout_row(pass_label, outcome[2], timeout)
    return None


CRASH_EXIT_RE = re.compile(r"ir-run: RESULT=CRASH exe=\S+ exit=(\d+) signal=(\S+)")


def _terminal_crash(output: str) -> re.Match[str] | None:
    """The exit/signal fields of the final ``ir-run: RESULT=`` line, or ``None``.

    Only the last ``RESULT`` line is ir-run's verdict on this run (the same
    line ``verify_common.run_result`` reads); an earlier one is child output
    or a nested run and proves nothing about this pass's exit.
    """
    results = list(verify_common.RUN_RESULT_RE.finditer(output))
    return CRASH_EXIT_RE.match(output, results[-1].start()) if results else None


def _expected_exit_row(*, worktree: Path, target: str, build_dir: Path, warmup: int,
                       timeout: int, extra: dict[str, Any],
                       confirm_builds: Callable[[], None]) -> dict[str, Any]:
    """Run an expected-failure pass and grade its exit status and output.

    Only an exit ir-run proved the program made itself (``RESULT=CRASH`` with
    ``signal=none``) can match ``expected_exit``; the wrapper's own status is
    1 for every failed run, so it carries no exit code. A timeout, lock
    failure or twice-closed window keeps its no-verdict row, and a signal, a
    clean exit or a missing ``RESULT`` line fails.
    """
    label = extra["name"]
    run_cmd = _fleet_run_cmd(build_dir=build_dir, timeout=timeout, target=target,
                             warmup=warmup, demo_args=extra["demo_args"])
    backstop = _pass_backstop_seconds(timeout)
    for attempt in range(2):
        print("+ " + " ".join(run_cmd), flush=True)
        returncode, output, fired = _run_pass_process(
            verify_common.platform_launch_argv(run_cmd), cwd=worktree,
            backstop=backstop, pass_label=label)
        confirm_builds()
        result = BACKSTOP if fired else verify_common.run_result(output)
        if result != verify_common.HOST_CLOSED or attempt == 1:
            break
        print(f"[render-verify] ({label}) RESULT=HOST-CLOSED — re-running the "
              f"expected-failure pass once.", file=sys.stderr)
    if result == verify_common.HOST_CLOSED:
        return _host_closed_row(label)
    if result == verify_common.LOCK_FAILED:
        return _lock_failed_row(label)
    if result in TIMEOUT_VERDICTS:
        return _timeout_row(label, result, timeout)
    expected = extra["expected_exit"]
    crash = _terminal_crash(output) if result == "CRASH" else None
    observed = int(crash.group(1)) if crash and crash.group(2) == "none" else None
    has_output = extra["expect_output"] in output
    passed = observed == expected and has_output
    if crash is not None and observed is None:
        status = f"killed by {crash.group(2)}"
    elif observed is not None:
        status = f"exit {observed}"
    else:
        status = f"RESULT={result or 'MISSING'} (fleet-run exit {returncode})"
    output_note = "contains" if has_output else "lacks"
    reason = (f"{status}, expected exit {expected}; output {output_note} "
              f"{extra['expect_output']!r}")
    if not passed:
        print(f"[render-verify] ({label}) expected-failure pass: {reason}; "
              f"tail of output follows:", file=sys.stderr)
        for line in output.splitlines()[-40:]:
            print(f"    {line}", file=sys.stderr)
    return {"label": label, "kind": "exit", "pass": passed, "reason": reason,
            "result": {"observed_exit": observed, "output_match": has_output}}


def _write_references(*, captured: list[Path], shot_labels: list[str],
                      ref_dir: Path, crops_block: dict[str, list[str]],
                      structural_only: set[str]) -> None:
    """Overwrite the backend reference set from one pass's captures.

    Frame references for every non-structural-only shot, plus any
    manifest-declared ROI crops. Structural gates are threshold-based (no
    reference PNG), so they need nothing here.
    """
    ref_dir.mkdir(parents=True, exist_ok=True)
    for actual, label in zip(captured, shot_labels):
        if label in structural_only:
            continue  # threshold-gated, no reference PNG to write
        dest = ref_dir / f"{label}.png"
        shutil.copy2(actual, dest)
        print(f"[render-verify] updated {dest}")
    label_index = _label_index(shot_labels)
    for label, crop_labels in crops_block.items():
        if label not in label_index:
            continue
        fullframe = captured[label_index[label]]
        for crop_label in crop_labels:
            src = _crop_capture_path(fullframe, label, crop_label)
            if not src.exists():
                print(f"[render-verify] warning: declared crop not captured, "
                      f"skipping ({src.name})")
                continue
            dest = ref_dir / _crop_reference_name(label, crop_label)
            shutil.copy2(src, dest)
            print(f"[render-verify] updated {dest}")


def _print_result_rows(rows: list[dict[str, Any]], *, header: bool) -> bool:
    if not rows:
        return header
    if not header:
        print()
        print(f"{'shot':40} {'result':8} {'match%':>8} {'max_d':>6} {'psnr':>8}")
        print("-" * 76)
        header = True
    for row in rows:
        verdict = _row_verdict(row)
        result = row.get("result")
        if row["kind"] in ("frame", "crop") and result and "match_pct" in result:
            print(f"{row['label']:40} {verdict:8} {result['match_pct']:>8} "
                  f"{result['max_delta']:>6} {result['psnr_db']:>8}")
        else:
            reason = row.get("reason") or (result.get("reason") if result else "") or ""
            print(f"{row['label']:40} {verdict:8} {reason}")
    sys.stdout.flush()
    return header


def _differing_passes(rows: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """The frame and crop rows that passed without matching exactly."""
    return [row for row in rows if row["kind"] in ("frame", "crop")
            and verify_common.differs_within_tolerance(row.get("result"))]


def _pass_warmup(cli_warmup: int | None, pass_warmup: int | None,
                 manifest_warmup: int) -> int:
    if cli_warmup is not None:
        return cli_warmup
    return manifest_warmup if pass_warmup is None else pass_warmup


def _verify_one(*, args: argparse.Namespace, worktree: Path, build_dir: Path,
                backend: str, target: str, demo_dir: Path) -> dict[str, Any]:
    """Build, capture, and gate one target; return its tally.

    ``{target, demo, rc, checked, failed, skipped, host_closed, timed_out,
    lock_failed, differing}``.
    ``rc`` is what a single-target run exits with (0 pass, 1 fail/crash/no
    verdict, 2 no references); the counts are what ``--all`` aggregates.
    ``host_closed`` counts capture passes the host closed on both attempts,
    ``timed_out`` passes stopped for running too long, and ``lock_failed``
    passes whose gpu lock was never granted — none has a verdict, so they are
    neither checks nor failures, and all fail the run. ``differing`` counts
    passing comparisons that are not identical. Everything a
    single-target run prints is printed here — ``main`` adds output only when
    it is sweeping.
    """
    demo_name = demo_dir.name
    manifest = _load_manifest(demo_dir)
    shot_labels: list[str] = manifest["shots"]
    thresholds = manifest.get("thresholds", {})
    # Optional, additive gate blocks (a manifest without them behaves exactly
    # as before — full-frame pixel-diff only).
    crops_block: dict[str, list[str]] = manifest.get("crops", {})
    structural_block: dict[str, list[dict[str, Any]]] = manifest.get("structural", {})
    # Shots gated purely by structural metrics: still captured (for the
    # index→reference alignment) but no full-frame pixel-diff and no committed
    # reference PNG. This is how an analytic-oracle scene gates the zoom regime
    # that pixel-diff excludes. Each must be a declared shot and must carry a
    # structural gate, else it would be captured-but-ungated — the same two arms
    # `_parse_extra_runs` applies to each extra pass.
    structural_only: set[str] = set(manifest.get("structural_only", []))
    _validate_structural_only(structural_only, shot_labels, structural_block)
    # The default pass's scene-selecting args, if the manifest pins any; CLI
    # --demo-arg values append after them.
    default_demo_args = _parse_demo_args(manifest) + args.demo_arg
    # Optional second/third capture passes with their own demo args + gated
    # reference subset (e.g. canvas_stress `--only compare`). Empty for a
    # single-pass manifest, so the default path is untouched.
    extra_runs = _parse_extra_runs(manifest)
    selected_extra = getattr(args, "extra_run", None)
    run_default = selected_extra is None
    if selected_extra is not None:
        matches = [run for run in extra_runs if run["name"] == selected_extra]
        if not matches:
            available = ", ".join(run["name"] for run in extra_runs) or "(none)"
            raise SystemExit(
                f"unknown --extra-run '{selected_extra}'; available extra runs: "
                f"{available}"
            )
        extra_runs = matches
    # Only --all consults the scope, but a malformed one fails every run.
    _parse_sweep_backends(manifest)
    screenshot_subdir = manifest.get("screenshot_subdir", "save_files/screenshots")
    manifest_warmup: int = manifest.get("warmup", 10)
    warmup = _pass_warmup(args.warmup, None, manifest_warmup)

    def tally(rc: int, checked: int = 0, failed: int = 0,
              skipped: int = 0, host_closed: int = 0, timed_out: int = 0,
              lock_failed: int = 0, rows: list[dict[str, Any]] | None = None,
              recordable: bool = False) -> dict[str, Any]:
        return {"target": target, "demo": demo_name, "rc": rc,
                "checked": checked, "failed": failed, "skipped": skipped,
                "host_closed": host_closed, "timed_out": timed_out,
                "lock_failed": lock_failed, "rows": rows or [],
                "differing": len(_differing_passes(rows or [])),
                "recordable": recordable}

    print(
        f"[render-verify] target={target} demo={demo_name} "
        f"backend={backend} warmup={warmup}"
    )
    if run_default:
        print(f"[render-verify] {len(shot_labels)} shots: {', '.join(shot_labels)}")
    if run_default and default_demo_args:
        print(f"[render-verify] default pass demo args: "
              f"{' '.join(default_demo_args)}")

    if extra_runs:
        print(f"[render-verify] {len(extra_runs)} extra run(s): "
              f"{', '.join(e['name'] for e in extra_runs)}")

    if verify_common.display_preflight("[render-verify] ") is not None:
        return tally(verify_common.EXIT_ENV_FAIL)

    launched = [e.get("target") or target for e in extra_runs]
    if not args.no_build:
        verify_common.build_targets([target, *launched], worktree, build_dir)
    if run_default:
        launched.insert(0, target)
    confirm_builds = verify_common.require_fresh_builds(build_dir, launched)

    exe = verify_common.find_exe(build_dir, target, demo_name)
    shots_dir = exe.parent / screenshot_subdir
    capture_dir = getattr(args, "capture_dir", None)
    if capture_dir is not None:
        capture_dir = (capture_dir / target).resolve()
        if capture_dir.is_relative_to(shots_dir.resolve()):
            raise SystemExit("--capture-dir must be outside the live screenshot directory")
        if capture_dir.exists():
            raise SystemExit(f"capture archive already exists: {capture_dir}")
        if any(Path(e["name"]).name != e["name"] or e["name"] in (".", "..")
               for e in extra_runs):
            raise SystemExit("capture archive pass names must be single path components")
        capture_dir.mkdir(parents=True)
    ref_dir = demo_dir / REFERENCES_SUBDIR / backend

    def extra_paths(extra: dict[str, Any]) -> tuple[str, Path, Path]:
        pass_target = extra.get("target") or target
        pass_exe = verify_common.find_exe(build_dir, pass_target, demo_name)
        pass_shots = pass_exe.parent / screenshot_subdir
        pass_refs = ref_dir / pass_target if extra.get("target") else ref_dir
        return pass_target, pass_shots, pass_refs
    # Single-pass runs keep diffs in shots_dir/diffs (the original location,
    # cleared along with shots_dir each run). With extra_runs, each pass
    # rmtrees shots_dir on entry, so a diff written there by an earlier pass's
    # evaluate would be wiped — route those to a sibling dir that survives the
    # later passes, cleared once up front so stale diffs don't linger.
    diff_dir = (shots_dir.parent / "render_verify_diffs") if extra_runs \
        else (shots_dir / "diffs")
    if extra_runs and diff_dir.exists():
        shutil.rmtree(diff_dir)

    if args.update_references and not args.force:
        reply = input(
            f"[render-verify] About to overwrite references in {ref_dir}. "
            f"Continue? [y/N] "
        )
        if reply.strip().lower() not in ("y", "yes"):
            print("[render-verify] aborted.")
            return tally(1)

    # ── Default pass ──────────────────────────────────────────────────────
    # Complete screenshots do not prove normal shutdown: a watchdog kill or
    # teardown crash must still block a passing verdict and reference updates.
    crashes: list[tuple[int, str]] = []
    main_outcome = None
    main_row = None
    main_closed = False
    captured = None
    if run_default:
        main_outcome = _capture_pass(
            worktree=worktree, target=target, shots_dir=shots_dir, build_dir=build_dir,
            confirm_builds=confirm_builds,
            warmup=warmup, timeout=args.timeout, demo_args=default_demo_args,
            pass_label="default", capture_dir=capture_dir)
        if main_outcome is not None and main_outcome[2] == verify_common.NO_DISPLAY:
            verify_common.report_no_display("[render-verify] ")
            return tally(verify_common.EXIT_ENV_FAIL)
        main_row = _outcome_row("default", main_outcome, args.timeout)
        main_closed = main_row is not None and main_row["kind"] == "host-closed"
        if main_outcome is not None and main_row is None:
            crashes.append(main_outcome[:2])
        captured = (None if main_row is not None
                    else _collect_shots(shots_dir, len(shot_labels)))

    if args.update_references:
        if main_outcome is not None and not main_closed:
            print("[render-verify] --update-references: the default pass did not "
                  "complete cleanly; references not updated.", file=sys.stderr)
            main_kind = main_row["kind"] if main_row is not None else ""
            return tally(1, timed_out=int(main_kind == "timeout"),
                         lock_failed=int(main_kind == "lock-failed"))
        if captured is None:
            print("[render-verify] --update-references: the default pass was "
                  "closed twice by Windows hang handling (RESULT=HOST-CLOSED); "
                  "references not updated — re-run.", file=sys.stderr)
            return tally(1, host_closed=1)
        _write_references(captured=captured, shot_labels=shot_labels,
                          ref_dir=ref_dir, crops_block=crops_block,
                          structural_only=structural_only)
        # Each extra pass must run even when its references don't exist yet —
        # this is exactly how those references get blessed for the first time.
        for extra in extra_runs:
            pass_target, pass_shots, pass_refs = extra_paths(extra)
            if "expected_exit" in extra:
                row = _expected_exit_row(
                    worktree=worktree, target=pass_target, build_dir=build_dir,
                    confirm_builds=confirm_builds,
                    warmup=_pass_warmup(args.warmup, extra["warmup"], manifest_warmup),
                    timeout=args.timeout, extra=extra)
                if not row["pass"]:
                    print(f"[render-verify] --update-references: expected-failure "
                          f"pass '{extra['name']}' did not hold ({row['reason']}); "
                          f"references not updated past it.", file=sys.stderr)
                    return tally(1, host_closed=int(row["kind"] == "host-closed"),
                                 timed_out=int(row["kind"] == "timeout"),
                                 lock_failed=int(row["kind"] == "lock-failed"))
                continue
            outcome = _capture_pass(
                worktree=worktree, target=pass_target, shots_dir=pass_shots, build_dir=build_dir,
                confirm_builds=confirm_builds,
                warmup=_pass_warmup(args.warmup, extra["warmup"], manifest_warmup),
                timeout=args.timeout, demo_args=extra["demo_args"],
                pass_label=extra["name"], capture_dir=capture_dir)
            if outcome is not None:
                closed = outcome[2] == verify_common.HOST_CLOSED
                timed_out = outcome[2] in TIMEOUT_VERDICTS
                lock_failed = outcome[2] == verify_common.LOCK_FAILED
                what = ("was closed twice by Windows hang handling "
                        "(RESULT=HOST-CLOSED)" if closed
                        else f"timed out (RESULT={outcome[2]})" if timed_out
                        else "never got the gpu lock (RESULT=LOCK-FAILED)"
                        if lock_failed
                        else f"did not complete cleanly (exit {outcome[0]})")
                print(
                    f"[render-verify] --update-references: extra run "
                    f"'{extra['name']}' {what}; references not updated for "
                    f"this pass.",
                    file=sys.stderr,
                )
                return tally(1, host_closed=int(closed), timed_out=int(timed_out),
                             lock_failed=int(lock_failed))
            all_caps = _collect_all_shots(pass_shots)
            sliced = _slice_capture(all_caps, extra["capture_offset"],
                                    len(extra["shots"]), extra["name"])
            _write_references(captured=sliced, shot_labels=extra["shots"],
                              ref_dir=pass_refs, crops_block=extra["crops"],
                              structural_only=extra["structural_only"])
        return tally(0)

    # A reference set is only required when at least one shot is pixel-diffed.
    # An all-structural-only manifest (a pure analytic oracle) is backend-
    # agnostic and commits no reference PNGs, so the missing-reference guard
    # must not fire for it.
    has_pixel_diff_shot = run_default and any(
        label not in structural_only for label in shot_labels
    )
    if has_pixel_diff_shot and (
        not ref_dir.exists() or not any(ref_dir.glob("*.png"))
    ):
        print(
            f"[render-verify] no references found for backend '{backend}' at "
            f"{ref_dir}. Run with --update-references to capture them.",
            file=sys.stderr,
        )
        return tally(2)

    rows: list[dict[str, Any]] = []
    header_printed = False
    if run_default:
        default_rows = [main_row] if main_row is not None else evaluate_shots(
            captured=captured,
            shot_labels=shot_labels,
            ref_dir=ref_dir,
            diff_dir=diff_dir / "default" if extra_runs else diff_dir,
            thresholds=thresholds,
            crops=crops_block,
            structural=structural_block,
            structural_only=structural_only,
        )
        for row in default_rows:
            row["comparison"] = f"{target} default:{row['label']}"
        rows.extend(default_rows)
        header_printed = _print_result_rows(default_rows, header=header_printed)

    # ── Extra passes ──────────────────────────────────────────────────────
    # Each is a separate capture with its own demo args (e.g. `--only compare`)
    # and gated reference subset. The default-pass captures are already
    # consumed (evaluated) above, so it is safe for the pass below to rmtree
    # shots_dir. A pass whose backend has not blessed ANY of its references and
    # carries no structural gate is skipped wholesale (no demo run) — the
    # cross-host reference handoff may still be in flight. A pass with a
    # structural entry always runs: those gates are reference-free, and a
    # per-shot missing pixel reference becomes a non-fatal `skip` row rather
    # than failing the run.
    for extra_index, extra in enumerate(extra_runs):
        pass_target, pass_shots, pass_refs = extra_paths(extra)
        if "expected_exit" in extra:
            print(f"[render-verify] extra run '{extra['name']}' (expects exit "
                  f"{extra['expected_exit']}): {' '.join(extra['demo_args'])}")
            extra_rows = [_expected_exit_row(
                worktree=worktree, target=pass_target, build_dir=build_dir,
                confirm_builds=confirm_builds,
                warmup=_pass_warmup(args.warmup, extra["warmup"], manifest_warmup),
                timeout=args.timeout, extra=extra)]
            rows.extend(extra_rows)
            header_printed = _print_result_rows(extra_rows, header=header_printed)
            continue
        gated = extra["shots"]
        pixel_shots = [s for s in gated if s not in extra["structural_only"]]
        has_structural_gate = any(extra["structural"].get(s) for s in gated)
        if (pixel_shots and not has_structural_gate
                and not any((pass_refs / f"{s}.png").exists()
                            for s in pixel_shots)):
            print(f"[render-verify] extra run '{extra['name']}' skipped — no "
                  f"{backend} references for {', '.join(pixel_shots)} yet "
                  f"(bless with --update-references on this host).")
            extra_rows = [
                {"label": f"{extra['name']}:{s}", "kind": "skip", "pass": True,
                 "reason": f"no {backend} reference yet"}
                for s in pixel_shots
            ]
            rows.extend(extra_rows)
            header_printed = _print_result_rows(extra_rows, header=header_printed)
            if selected_extra is not None:
                return tally(2, skipped=len(extra_rows), rows=rows)
            continue
        print(f"[render-verify] extra run '{extra['name']}': "
              f"{' '.join(extra['demo_args'])}")
        outcome = _capture_pass(
            worktree=worktree, target=pass_target, shots_dir=pass_shots, build_dir=build_dir,
            confirm_builds=confirm_builds,
            warmup=_pass_warmup(args.warmup, extra["warmup"], manifest_warmup),
            timeout=args.timeout, demo_args=extra["demo_args"],
            pass_label=extra["name"], capture_dir=capture_dir)
        extra_row = _outcome_row(extra["name"], outcome, args.timeout)
        if extra_row is not None:
            rows.append(extra_row)
            header_printed = _print_result_rows([extra_row], header=header_printed)
            continue
        if outcome is not None:
            crashes.append(outcome[:2])
        all_caps = _collect_all_shots(pass_shots)
        sliced = _slice_capture(all_caps, extra["capture_offset"],
                                len(gated), extra["name"])
        extra_rows = evaluate_shots(
            captured=sliced,
            shot_labels=gated,
            ref_dir=pass_refs,
            diff_dir=diff_dir / f"extra_{extra_index}",
            thresholds=extra["thresholds"] or thresholds,
            crops=extra["crops"],
            structural=extra["structural"],
            structural_only=extra["structural_only"],
            missing_ref_is_skip=True,
            backend=backend,
        )
        # Namespace each row under its pass so a label shared across passes
        # stays unambiguous in the report and its diff path.
        for r in extra_rows:
            r["label"] = f"{extra['name']}:{r['label']}"
            r["comparison"] = f"{pass_target} {r['label']}"
        rows.extend(extra_rows)
        header_printed = _print_result_rows(extra_rows, header=header_printed)

    # ── Report ────────────────────────────────────────────────────────────
    failures: list[dict[str, Any]] = []
    skipped: list[dict[str, Any]] = []
    host_closed: list[dict[str, Any]] = []
    timed_out: list[dict[str, Any]] = []
    lock_failed: list[dict[str, Any]] = []
    for row in rows:
        if row["kind"] == "skip":
            skipped.append(row)
        elif row["kind"] == "host-closed":
            host_closed.append(row)
        elif row["kind"] == "timeout":
            timed_out.append(row)
        elif row["kind"] == "lock-failed":
            lock_failed.append(row)
        elif not row["pass"]:
            failures.append(row)
    all_pass = not failures
    checked = (len(rows) - len(skipped) - len(host_closed) - len(timed_out)
               - len(lock_failed))
    no_verdict = bool(crashes or host_closed or timed_out or lock_failed)

    print()
    verify_common.report_differences(
        "[render-verify] ",
        [f"{row['comparison']}: match={row['result']['match_pct']}% "
         f"max_delta={row['result']['max_delta']}"
         for row in _differing_passes(rows)],
        getattr(args, "list_differences", False))
    skip_note = f" ({len(skipped)} skipped — references pending)" if skipped else ""
    if all_pass and not no_verdict:
        print(f"[render-verify] all {checked} checks PASS{skip_note}")
        return tally(0, checked=checked, skipped=len(skipped), rows=rows,
                     recordable=True)

    if not all_pass:
        print(f"[render-verify] {len(failures)} of {checked} checks FAIL{skip_note}")
        for row in failures:
            result = row.get("result") or {}
            reason = row.get("reason") or result.get("reason", "mismatch")
            diff = result.get("diff_path", "(no diff)")
            print(f"  - {row['label']}: {reason}  diff={diff}")

    for rc, _ in crashes:
        reason = (f"demo crashed at shutdown (fleet-run exit={rc})" if rc != 0
                  else "demo did not report clean completion (fleet-run exit=0)")
        print(f"[render-verify] {reason}; "
              f"failing the verify run even when shots match — see tail above.",
              file=sys.stderr)
    if host_closed:
        print(f"[render-verify] {len(host_closed)} capture pass(es) closed twice "
              f"by Windows hang handling (RESULT=HOST-CLOSED): "
              f"{', '.join(r['label'] for r in host_closed)} — host "
              f"interference, not a demo failure, but no verdict either; "
              f"re-run.", file=sys.stderr)
    if timed_out:
        print(f"[render-verify] {len(timed_out)} capture pass(es) TIMED OUT: "
              f"{', '.join(r['label'] for r in timed_out)} — stopped before "
              f"completing, so their captures were not compared; failing the "
              f"verify run.", file=sys.stderr)
    if lock_failed:
        print(f"[render-verify] {len(lock_failed)} capture pass(es) LOCK-FAILED: "
              f"{', '.join(r['label'] for r in lock_failed)} — the gpu lock was "
              f"not granted within the queue bound, so the demo never ran; "
              f"failing the verify run — re-run.", file=sys.stderr)
    return tally(1, checked=checked, failed=len(failures),
                 skipped=len(skipped), host_closed=len(host_closed),
                 timed_out=len(timed_out), lock_failed=len(lock_failed),
                 rows=rows, recordable=not no_verdict)


def _print_sweep_summary(results: list[dict[str, Any]]) -> None:
    """One row per demo plus a single aggregate tally.

    The row for a demo that never produced checks says ERROR, not ``0 checks``
    — the whole point of ``--all`` is that a demo dropping out of the sweep is
    visible in the number, which is what a per-target shell loop cannot do.
    An OUT-OF-SCOPE row is recognized only by its explicit
    ``out_of_scope`` marker, never inferred from rc 0 with zero checks.
    """
    print()
    print(f"[render-verify] --all summary over {len(results)} demo(s):")
    for r in results:
        closed = r.get("host_closed", 0)
        timed = r.get("timed_out", 0)
        locked = r.get("lock_failed", 0)
        if r.get("out_of_scope"):
            verdict = f"OUT-OF-SCOPE ({r['out_of_scope']} not declared)"
        elif r["rc"] == 0:
            verdict = "PASS"
        elif timed and not r["failed"]:
            verdict = f"TIMEOUT ({timed} pass(es) timed out)"
        elif locked and not r["failed"]:
            verdict = f"LOCK-FAILED ({locked} pass(es) never got the gpu lock)"
        elif closed and not r["failed"]:
            verdict = f"HOST-CLOSED ({closed} pass(es), no verdict — re-run)"
        elif r["checked"] == 0:
            verdict = f"ERROR ({r.get('error') or 'exit ' + str(r['rc'])})"
        else:
            verdict = f"FAIL ({r['failed']} of {r['checked']})"
        skip_note = f", {r['skipped']} skipped" if r["skipped"] else ""
        print(f"  {r['target']:24} {r['demo']:20} "
              f"{r['checked']:>3} checks{skip_note:16} {verdict}")
    total = sum(r["checked"] for r in results)
    failed = sum(r["failed"] for r in results)
    skipped = sum(r["skipped"] for r in results)
    closed = [r["target"] for r in results if r.get("host_closed", 0)]
    timed = [r["target"] for r in results if r.get("timed_out", 0)]
    locked = [r["target"] for r in results if r.get("lock_failed", 0)]
    errored = [r["target"] for r in results
               if r["rc"] != 0 and r["checked"] == 0
               and not r.get("host_closed", 0) and not r.get("timed_out", 0)
               and not r.get("lock_failed", 0)]
    out_of_scope = [r for r in results if r.get("out_of_scope")]
    closed_note = f", {len(closed)} HOST-CLOSED" if closed else ""
    timed_count = sum(r.get("timed_out", 0) for r in results)
    timed_note = f", {timed_count} pass(es) TIMEOUT" if timed else ""
    locked_count = sum(r.get("lock_failed", 0) for r in results)
    locked_note = f", {locked_count} pass(es) LOCK-FAILED" if locked else ""
    scope_note = f", {len(out_of_scope)} out of scope" if out_of_scope else ""
    print(f"[render-verify] total: {total} checks across {len(results)} demos, "
          f"{failed} FAIL, {skipped} skipped{closed_note}{timed_note}"
          f"{locked_note}{scope_note}, "
          f"{sum(r.get('differing', 0) for r in results)} passing but not identical")
    if timed:
        print(f"[render-verify] {len(timed)} demo(s) had a capture pass time "
              f"out: {', '.join(timed)} — stopped by the watchdog or the "
              f"backstop; no verdict, and the sweep fails.", file=sys.stderr)
    if locked:
        print(f"[render-verify] {len(locked)} demo(s) had a capture pass never "
              f"get the gpu lock within the {_env_seconds('IR_QUEUE_TIMEOUT', 600)}s "
              f"queue bound (RESULT=LOCK-FAILED): {', '.join(locked)} — no "
              f"verdict, and the sweep fails; re-run.", file=sys.stderr)
    if out_of_scope:
        print(f"[render-verify] {len(out_of_scope)} demo(s) OUT-OF-SCOPE on "
              f"{out_of_scope[0]['out_of_scope']}: "
              f"{', '.join(r['target'] for r in out_of_scope)} — their "
              f"manifests' sweep_backends do not declare this preset, so they "
              f"gate nothing here.")
    if closed:
        print(f"[render-verify] {len(closed)} demo(s) had a capture pass closed "
              f"twice by Windows hang handling (RESULT=HOST-CLOSED): "
              f"{', '.join(closed)} — not a regression, not a pass; re-run "
              f"them.", file=sys.stderr)
    if errored:
        print(f"[render-verify] {len(errored)} demo(s) produced NO checks: "
              f"{', '.join(errored)} — their coverage is missing from the "
              f"total above.", file=sys.stderr)


def argument_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--target", default="IRShapeDebug",
                    help="CMake target to build and run (default: IRShapeDebug).")
    ap.add_argument("--all", action="store_true",
                    help="Sweep every demo whose manifest declares a 'target', "
                         "in one run with one aggregate tally. Ignores --target; "
                         "incompatible with --demo.")
    ap.add_argument("--demo", default=None,
                    help="Demo directory name under creations/demos/ (default: "
                         "the demo whose manifest declares this --target; "
                         "falling back to the name inferred from the target by "
                         "stripping 'IR' and snake_casing, so IRShapeDebug → "
                         "shape_debug. Override when neither holds).")
    ap.add_argument("--extra-run", default=None, metavar="NAME",
                    help="Run exactly one named manifest extra_runs pass for a "
                         "single target; skips the default and sibling passes.")
    ap.add_argument("--build-dir", default=None,
                    help="CMake build dir (default: $IRREDEN_BUILD_DIR, else <repo>/build).")
    ap.add_argument("--warmup", type=int, default=None,
                    help="Warmup frames before the first shot (default: 10, or "
                         "manifest['warmup'] if set; CLI value always wins).")
    ap.add_argument("--timeout", type=int, default=60,
                    help="Per-run timeout in seconds (default: 60).")
    ap.add_argument("--update-references", action="store_true",
                    help="Overwrite the reference set with the captured shots.")
    ap.add_argument("--force", action="store_true",
                    help="Skip the --update-references confirmation prompt.")
    ap.add_argument("--no-build", action="store_true",
                    help="Skip `fleet-build`; refuse an executable that is not a "
                         "current build.")
    ap.add_argument("--list-differences", action="store_true",
                    help="Name each frame and crop that passed without being identical.")
    ap.add_argument("--json-out", type=Path, default=None, metavar="PATH",
                    help="Write the run's per-row result record as JSON.")
    ap.add_argument("--capture-dir", type=Path, default=None, metavar="PATH",
                    help="Archive each clean capture pass under PATH/target/pass. "
                         "The target archive must not already exist.")
    ap.add_argument("--record-control", action="store_true",
                    help="Cache this --all run as an origin/master control.")
    ap.add_argument("--against-control", action="store_true",
                    help="Grade failing rows against the exact merge-base control.")
    ap.add_argument("--tracker", type=int, default=None, metavar="ISSUE",
                    help="Optional tracker number stored in a control record.")
    ap.add_argument("--demo-arg", action="append", default=[], metavar="ARG",
                    help="Extra argument passed through to the DEFAULT pass's "
                         "demo run after --auto-screenshot and after any "
                         "manifest top-level 'demo_args' (repeatable; "
                         "manifest 'extra_runs' passes use their own declared "
                         "demo_args). Use to prove a feature flag is output-"
                         "neutral against the committed references — e.g. "
                         "`--demo-arg --occlusion-cull` checks the voxel "
                         "occlusion cull renders bit-identical to the cull-off "
                         "baseline (#1294 child 3/3).")
    return ap


def main(argv: list[str] | None = None) -> int:
    args = argument_parser().parse_args(argv)

    if args.extra_run is not None:
        incompatible = []
        for enabled, option in (
            (args.all, "--all"),
            (bool(args.demo_arg), "--demo-arg"),
            (args.update_references, "--update-references"),
            (args.record_control, "--record-control"),
            (args.against_control, "--against-control"),
        ):
            if enabled:
                incompatible.append(option)
        if incompatible:
            raise SystemExit(
                f"--extra-run cannot be combined with {', '.join(incompatible)}"
            )

    if args.all and args.demo:
        raise SystemExit(
            "--all sweeps every declaring manifest; --demo names one directory. "
            "Pass one or the other."
        )
    if args.record_control and not args.all:
        raise SystemExit("--record-control requires --all")
    if args.update_references and (
        args.json_out or args.record_control or args.against_control
    ):
        raise SystemExit(
            "result records and control grading cannot be combined with "
            "--update-references"
        )

    worktree = verify_common.detect_worktree_root(Path.cwd())
    build_dir = verify_common.resolve_build_dir(args.build_dir, worktree)
    backend = verify_common.detect_backend(build_dir)

    if args.record_control:
        _validate_control_source(worktree)
    _export_queue_bound()

    if not args.all:
        demo_dir = _resolve_demo_dir(worktree, args.target, args.demo)
        results = [_verify_one(args=args, worktree=worktree, build_dir=build_dir,
                               backend=backend, target=args.target,
                               demo_dir=demo_dir)]
        if args.json_out:
            record = _result_record(
                results=results, worktree=worktree, build_dir=build_dir,
                preset=backend, tracker=args.tracker,
            )
            if record is not None:
                _write_json_atomic(args.json_out, record)
                print(f"[render-verify] wrote result record {args.json_out}")
        if args.against_control:
            _grade_against_control(results=results, worktree=worktree,
                                   preset=backend)
        return results[0]["rc"]

    declared = _declared_targets(worktree)
    if not declared:
        raise SystemExit(
            f"--all found no manifest declaring a 'target' under "
            f"{', '.join(str(root / MANIFEST_GLOB) for root in _manifest_roots(worktree))}"
        )
    print(f"[render-verify] --all: {len(declared)} demo(s) — "
          f"{', '.join(declared)}")

    results: list[dict[str, Any]] = []
    for target, creation in declared.items():
        print()
        print("=" * 76)
        demo_dir = worktree / "creations" / creation
        # One broken demo must not truncate the sweep — that would silently
        # shrink coverage, the exact failure this flag exists to make visible.
        try:
            # Decided before _verify_one so an excluded target is never built,
            # captured, or blessed by a sweep on a host that does not own it.
            if _sweep_excludes(_load_manifest(demo_dir), backend):
                print(f"[render-verify] {target}: OUT-OF-SCOPE — its manifest's "
                      f"sweep_backends does not declare {backend}; not built, "
                      f"captured, or checked.")
                results.append({"target": target, "demo": demo_dir.name,
                                "rc": 0, "checked": 0, "failed": 0,
                                "skipped": 0, "host_closed": 0,
                                "out_of_scope": backend, "rows": [],
                                "recordable": True})
                continue
            results.append(_verify_one(
                args=args, worktree=worktree, build_dir=build_dir,
                backend=backend, target=target, demo_dir=demo_dir))
        except SystemExit as e:
            print(f"[render-verify] {target}: {e}", file=sys.stderr)
            results.append({"target": target, "demo": creation, "rc": 1,
                            "checked": 0, "failed": 0, "skipped": 0,
                            "error": str(e), "rows": [],
                            "recordable": False})

    # --update-references gates nothing, so it has no tally to summarize.
    if not args.update_references:
        _print_sweep_summary(results)
    if args.json_out or args.record_control:
        record = _result_record(
            results=results, worktree=worktree, build_dir=build_dir,
            preset=backend, tracker=args.tracker,
        )
        if args.json_out and record is not None:
            _write_json_atomic(args.json_out, record)
            print(f"[render-verify] wrote result record {args.json_out}")
        if args.record_control and record is not None:
            _store_control(record)
    if args.against_control:
        _grade_against_control(results=results, worktree=worktree,
                               preset=backend)
    return 0 if all(r["rc"] == 0 for r in results) else 1


def _target_to_demo_name(target: str) -> str:
    """Map a CMake target name to the on-disk demo directory name.

    Strips a leading ``IR`` prefix and splits CamelCase into snake_case.
    Limitation: consecutive uppercase letters are NOT split — an
    acronym-prefixed target like ``IRMIDIKeyboard`` becomes
    ``midikeyboard`` rather than ``midi_keyboard``. When the mapping is
    wrong, pass ``--demo <name>`` explicitly to override.
    """
    name = target[2:] if target.startswith("IR") else target
    out: list[str] = []
    for i, ch in enumerate(name):
        if ch.isupper() and i > 0 and not name[i - 1].isupper():
            out.append("_")
        out.append(ch.lower())
    return "".join(out)


if __name__ == "__main__":
    sys.exit(main())
