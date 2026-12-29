"""Tests for render-verify.py — the ROI-crop + structural-metric gate (T-2)
and the manifest-driven demo resolution.

Proves the gate wiring without a GL/Metal build:

  * full-frame pixel-diff still passes/fails as before (backward compat);
  * a manifest-declared ROI crop is compared against a committed reference
    crop and FAILS on a seeded regression;
  * a manifest-declared structural gate runs render-shadow-metric.py and
    FAILS when the shadow exceeds its hole_ratio threshold (seeded
    swiss-cheese);
  * misconfigurations (unknown shot, missing reference, un-captured crop,
    unimplemented metric, threshold-less gate) are surfaced loudly.

Plus the resolution + sweep layer:

  * a target is resolved from the manifest that *declares* it, so a demo
    whose directory name doesn't match its target stays reachable;
  * the committed tree round-trips — every manifest resolves back to its own
    directory, so no demo can silently drop out of an --all sweep;
  * a demo that produces no checks reads as ERROR in the sweep summary
    rather than as a quietly smaller total.

Synthetic PNGs only — no engine, no committed references. Import the
dashed-name scripts via importlib, matching test_render_shadow_metric.py.
"""
import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
# render-verify.py does a bare `import verify_common`, which resolves
# only if scripts/ is on sys.path. Without this the suite dies at import when
# run on its own, and passes only when an alphabetically-earlier sibling in
# this directory happens to insert the path first.
sys.path.insert(0, str(_SCRIPTS))


def _load(mod_name: str, file_name: str):
    loader = importlib.machinery.SourceFileLoader(
        mod_name, str(_SCRIPTS / file_name))
    spec = importlib.util.spec_from_loader(mod_name, loader)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[mod_name] = mod
    loader.exec_module(mod)
    return mod


_rv = _load("render_verify", "render-verify.py")
_cmp = _load("render_compare", "render-compare.py")
write_png = _cmp.write_png

evaluate_shots = _rv.evaluate_shots
_run_structural_metric = _rv._run_structural_metric
_crop_capture_path = _rv._crop_capture_path
_parse_extra_runs = _rv._parse_extra_runs
_slice_capture = _rv._slice_capture
# _validate_structural_only is deliberately NOT bound here: a module-scope
# binding of a symbol a render-verify.py without the shared validator lacks
# makes the whole suite unimportable under a swap-in-that-file positive
# control, collapsing a per-test result into one ImportError. Resolved per
# call site instead, so that control reports which arms actually discriminate.
_declared_targets = _rv._declared_targets
_resolve_demo_dir = _rv._resolve_demo_dir
_target_to_demo_name = _rv._target_to_demo_name
_print_sweep_summary = _rv._print_sweep_summary

# The subject's own notion of the repo root, so a mis-rooted harness fails the
# tree-level guard below rather than being papered over by a local re-derivation.
REPO_ROOT = _rv.REPO_ROOT

MAGENTA = (255, 0, 255)
BLACK = (0, 0, 0)
WHITE = (255, 255, 255)


def _write(path: Path, w: int, h: int, fn) -> None:
    """fn(x, y) -> (r, g, b); written as an 8-bit RGB PNG."""
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            r, g, b = fn(x, y)
            o = (y * w + x) * 3
            buf[o], buf[o + 1], buf[o + 2] = r, g, b
    write_png(str(path), w, h, bytes(buf), 3)


class RenderVerifyHarness(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        root = Path(self._tmp.name)
        self.caps = root / "caps"            # captured screenshots
        self.refs = root / "refs"            # committed references (backend dir)
        self.diffs = root / "diffs"
        self.caps.mkdir()
        self.refs.mkdir()
        # One full frame per label, in manifest order: screenshot_<idx>.png.
        self.labels = ["shotA", "shotB"]
        self.frames = []
        for i, _label in enumerate(self.labels):
            p = self.caps / f"screenshot_{i:06d}.png"
            _write(p, 16, 16, lambda x, y: BLACK)
            self.frames.append(p)

    def tearDown(self):
        self._tmp.cleanup()

    def _ref(self, name: str, fn=lambda x, y: BLACK, w=16, h=16):
        _write(self.refs / name, w, h, fn)

    def _eval(self, crops=None, structural=None):
        return evaluate_shots(
            captured=self.frames,
            shot_labels=self.labels,
            ref_dir=self.refs,
            diff_dir=self.diffs,
            thresholds={},
            crops=crops,
            structural=structural,
        )

    def _row(self, rows, label):
        matches = [r for r in rows if r["label"] == label]
        self.assertEqual(len(matches), 1, f"expected exactly one row for {label}")
        return matches[0]

    # ── full-frame (backward compat) ─────────────────────────────────────
    def test_clean_frame_passes(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        rows = self._eval()
        self.assertEqual([r["kind"] for r in rows], ["frame", "frame"])
        self.assertTrue(all(r["pass"] for r in rows))

    def test_regressed_frame_fails(self):
        self._ref("shotA.png")
        self._ref("shotB.png", fn=lambda x, y: WHITE)  # ref differs from capture
        rows = self._eval()
        self.assertTrue(self._row(rows, "shotA")["pass"])
        self.assertFalse(self._row(rows, "shotB")["pass"])

    def test_missing_frame_reference_fails(self):
        self._ref("shotA.png")  # shotB.png absent
        rows = self._eval()
        b = self._row(rows, "shotB")
        self.assertFalse(b["pass"])
        self.assertIn("no reference", b["reason"])

    def test_backward_compat_no_gate_blocks(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        rows = self._eval(crops=None, structural=None)
        self.assertTrue(all(r["kind"] == "frame" for r in rows))
        self.assertEqual(len(rows), 2)

    # ── ROI crops ────────────────────────────────────────────────────────
    def _write_crop_capture(self, label, crop_label, fn):
        idx = self.labels.index(label)
        path = _crop_capture_path(self.frames[idx], label, crop_label)
        _write(path, 8, 8, fn)
        return path

    def test_clean_crop_passes(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        self._write_crop_capture("shotA", "center", lambda x, y: MAGENTA)
        self._ref("shotA__crop_center.png", fn=lambda x, y: MAGENTA, w=8, h=8)
        rows = self._eval(crops={"shotA": ["center"]})
        self.assertTrue(self._row(rows, "shotA:center")["pass"])

    def test_regressed_crop_fails(self):
        # Seeded regression: the captured crop diverges from its reference.
        self._ref("shotA.png")
        self._ref("shotB.png")
        self._write_crop_capture("shotA", "center", lambda x, y: WHITE)
        self._ref("shotA__crop_center.png", fn=lambda x, y: MAGENTA, w=8, h=8)
        rows = self._eval(crops={"shotA": ["center"]})
        crop = self._row(rows, "shotA:center")
        self.assertEqual(crop["kind"], "crop")
        self.assertFalse(crop["pass"])

    def test_missing_crop_reference_fails(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        self._write_crop_capture("shotA", "center", lambda x, y: MAGENTA)
        # no shotA__crop_center.png reference committed
        rows = self._eval(crops={"shotA": ["center"]})
        crop = self._row(rows, "shotA:center")
        self.assertFalse(crop["pass"])
        self.assertIn("no reference", crop["reason"])

    def test_uncaptured_crop_fails(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        self._ref("shotA__crop_center.png", fn=lambda x, y: MAGENTA, w=8, h=8)
        # the crop PNG was never emitted by the demo
        rows = self._eval(crops={"shotA": ["center"]})
        crop = self._row(rows, "shotA:center")
        self.assertFalse(crop["pass"])
        self.assertIn("not captured", crop["reason"])

    def test_unknown_shot_in_crops_raises(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        with self.assertRaises(SystemExit):
            self._eval(crops={"nonexistent": ["center"]})

    # ── structural-metric gates ──────────────────────────────────────────
    def test_structural_shadow_clean_passes(self):
        # A solid magenta SHADOW overlay reads 0 holes -> within threshold.
        self._ref("shotA.png")
        self._ref("shotB.png")
        _write(self.frames[0], 32, 32, lambda x, y: MAGENTA)
        rows = self._eval(structural={
            "shotA": [{"metric": "shadow", "max_hole_ratio": 0.05}]})
        struct = self._row(rows, "shotA:shadow")
        self.assertEqual(struct["kind"], "struct")
        self.assertTrue(struct["pass"])

    def test_structural_shadow_swiss_cheese_fails(self):
        # Seeded regression: a checkerboard SHADOW overlay (~50% holes,
        # exploded component count) exceeds the gate.
        self._ref("shotA.png")
        self._ref("shotB.png")
        _write(self.frames[0], 32, 32,
               lambda x, y: MAGENTA if (x + y) % 2 == 0 else BLACK)
        rows = self._eval(structural={
            "shotA": [{"metric": "shadow",
                       "max_hole_ratio": 0.05, "max_components": 8}]})
        struct = self._row(rows, "shotA:shadow")
        self.assertFalse(struct["pass"])
        self.assertTrue(struct.get("reason"))

    def test_structural_roi_forwarded(self):
        # Left half shadow, right half lit; an ROI over the lit half is all
        # holes and fails, proving --roi is forwarded to the metric.
        self._ref("shotA.png")
        self._ref("shotB.png")
        _write(self.frames[0], 32, 32, lambda x, y: MAGENTA if x < 16 else BLACK)
        rows = self._eval(structural={
            "shotA": [{"metric": "shadow", "roi": [16, 0, 16, 32],
                       "max_hole_ratio": 0.05}]})
        self.assertFalse(self._row(rows, "shotA:shadow")["pass"])

    def test_structural_roi_at_scales_oversized_reference_roi_into_bounds(self):
        # `roi` was calibrated against a 64x64 reference capture (`roi_at`);
        # this capture is only 32x32 (e.g. a 1x backend vs. the 2x HiDPI
        # reference). Applied literally, roi=(48,0,16,64) sits partly outside
        # a 32x32 frame and render-shadow-metric.py would raise without this
        # scaling; proportional scaling to (24,0,8,32) brings it back in
        # bounds. That scaled region falls entirely in the BLACK (hole) right
        # half, so the gate still fires, proving the scaled roi is what
        # actually got measured rather than a silently-clamped or ignored one.
        self._ref("shotA.png")
        self._ref("shotB.png")
        _write(self.frames[0], 32, 32, lambda x, y: MAGENTA if x < 16 else BLACK)
        rows = self._eval(structural={
            "shotA": [{"metric": "shadow", "roi": [48, 0, 16, 64],
                       "roi_at": [64, 64], "max_hole_ratio": 0.05}]})
        struct = self._row(rows, "shotA:shadow")
        self.assertEqual(struct["kind"], "struct")
        self.assertFalse(struct["pass"])

    def test_structural_metric_exit2_surfaces_stdout_reason(self):
        # render-shadow-metric.py reports an out-of-bounds roi as JSON on
        # stdout (exit 2) with stderr empty; the abort must not drop it.
        self._ref("shotA.png")
        self._ref("shotB.png")
        with self.assertRaises(SystemExit) as cm:
            _run_structural_metric(
                self.frames[0],
                {"metric": "shadow", "roi": [0, 0, 32, 32],
                 "max_hole_ratio": 0.05},
                "shotA")
        self.assertIn("out of bounds for 16x16 image", str(cm.exception))

    def test_structural_unimplemented_metric_raises(self):
        # shadow/coverage/silhouette/clip are implemented; an unknown metric
        # name must still fail loudly (no render-<metric>-metric.py script).
        with self.assertRaises(SystemExit) as cm:
            _run_structural_metric(self.frames[0],
                                   {"metric": "nonexistent", "max_hole_ratio": 0.9},
                                   "shotA")
        self.assertIn("not", str(cm.exception).lower())

    def test_structural_no_thresholds_raises(self):
        with self.assertRaises(SystemExit):
            _run_structural_metric(self.frames[0], {"metric": "shadow"}, "shotA")

    def test_structural_missing_metric_key_raises(self):
        with self.assertRaises(SystemExit):
            _run_structural_metric(self.frames[0], {"max_hole_ratio": 0.05}, "shotA")

    def test_unknown_shot_in_structural_raises(self):
        self._ref("shotA.png")
        self._ref("shotB.png")
        with self.assertRaises(SystemExit):
            self._eval(structural={"nope": [{"metric": "shadow",
                                             "max_hole_ratio": 0.05}]})

    # ── structural-only shots (analytic oracle, no reference PNG) ─────────
    def _eval_so(self, structural, structural_only):
        return evaluate_shots(
            captured=self.frames,
            shot_labels=self.labels,
            ref_dir=self.refs,
            diff_dir=self.diffs,
            thresholds={},
            structural=structural,
            structural_only=structural_only,
        )

    def test_structural_only_skips_frame_diff_and_needs_no_reference(self):
        # shotA is structural_only: a clean magenta SHADOW capture with NO
        # committed reference. It produces no frame row (the pixel-diff is
        # skipped) but its structural gate still runs and passes. shotB keeps
        # its normal full-frame pixel-diff.
        self._ref("shotB.png")  # only shotB has a reference
        _write(self.frames[0], 32, 32, lambda x, y: MAGENTA)
        rows = self._eval_so(
            structural={"shotA": [{"metric": "shadow",
                                   "min_largest_frac": 0.8, "max_components": 6}]},
            structural_only={"shotA"},
        )
        frame_labels = [r["label"] for r in rows if r["kind"] == "frame"]
        self.assertNotIn("shotA", frame_labels)  # no pixel-diff, no ref needed
        self.assertIn("shotB", frame_labels)
        struct = self._row(rows, "shotA:shadow")
        self.assertEqual(struct["kind"], "struct")
        self.assertTrue(struct["pass"])

    def test_structural_only_gate_still_fails_on_regression(self):
        # The structural gate must still bite for a structural_only shot — a
        # swiss-cheese capture fails even though it's exempt from pixel-diff.
        self._ref("shotB.png")
        _write(self.frames[0], 32, 32,
               lambda x, y: MAGENTA if (x + y) % 2 == 0 else BLACK)
        rows = self._eval_so(
            structural={"shotA": [{"metric": "shadow",
                                   "min_largest_frac": 0.8, "max_components": 6}]},
            structural_only={"shotA"},
        )
        self.assertFalse(self._row(rows, "shotA:shadow")["pass"])

    # ── crop-path derivation ─────────────────────────────────────────────
    def test_crop_capture_path_pairs_with_frame_index(self):
        frame = Path("/x/save/screenshot_000007.png")
        got = _crop_capture_path(frame, "shotA", "center_cube_top")
        self.assertEqual(
            got.name, "screenshot_000007_shotA__crop_center_cube_top.png")
        self.assertEqual(got.parent, frame.parent)

    # ── extra-run missing-reference skip (cross-host handoff) ────────────
    def test_missing_ref_is_skip_yields_nonfatal_skip(self):
        # An extra_runs pass whose backend reference isn't committed yet must
        # SKIP (pass=True, kind=skip) instead of failing — the reference is
        # blessed per-host, so a host that hasn't captured it should not fail.
        rows = evaluate_shots(
            captured=self.frames, shot_labels=self.labels, ref_dir=self.refs,
            diff_dir=self.diffs, thresholds={},
            missing_ref_is_skip=True, backend="macos-debug")
        self.assertEqual([r["kind"] for r in rows], ["skip", "skip"])
        self.assertTrue(all(r["pass"] for r in rows))
        self.assertIn("macos-debug", self._row(rows, "shotA")["reason"])

    def test_missing_ref_is_skip_still_gates_present_reference(self):
        # When the reference IS present the skip flag is inert — a real
        # regression still fails even in extra-run mode.
        self._ref("shotA.png")                         # matches capture -> pass
        self._ref("shotB.png", fn=lambda x, y: WHITE)  # diverges -> fail
        rows = evaluate_shots(
            captured=self.frames, shot_labels=self.labels, ref_dir=self.refs,
            diff_dir=self.diffs, thresholds={},
            missing_ref_is_skip=True, backend="macos-debug")
        self.assertEqual(self._row(rows, "shotA")["kind"], "frame")
        self.assertTrue(self._row(rows, "shotA")["pass"])
        self.assertFalse(self._row(rows, "shotB")["pass"])  # diverged -> fail


class SliceCapture(unittest.TestCase):
    def _caps(self, n):
        return [Path(f"screenshot_{i:06d}.png") for i in range(n)]

    def test_positive_offset(self):
        caps = self._caps(15)
        got = _slice_capture(caps, 12, 2, "compare")
        self.assertEqual([p.name for p in got],
                         ["screenshot_000012.png", "screenshot_000013.png"])

    def test_negative_offset_indexes_from_tail(self):
        # -3 with 2 shots over 15 captures -> indices 12,13 (skips the last,
        # e.g. an ungated compare_detached). Robust to leading-shot growth.
        caps = self._caps(15)
        got = _slice_capture(caps, -3, 2, "compare")
        self.assertEqual([p.name for p in got],
                         ["screenshot_000012.png", "screenshot_000013.png"])
        # Same -3 still lands the tail block after a leading shot is added.
        caps2 = self._caps(16)
        got2 = _slice_capture(caps2, -3, 2, "compare")
        self.assertEqual([p.name for p in got2],
                         ["screenshot_000013.png", "screenshot_000014.png"])

    def test_offset_out_of_range_raises(self):
        with self.assertRaises(SystemExit):
            _slice_capture(self._caps(3), 12, 2, "compare")
        with self.assertRaises(SystemExit):
            _slice_capture(self._caps(2), -3, 2, "compare")


class ParseExtraRuns(unittest.TestCase):
    def test_absent_block_is_empty(self):
        self.assertEqual(_parse_extra_runs({}), [])

    def test_valid_entry_normalizes_defaults(self):
        runs = _parse_extra_runs({"extra_runs": [{
            "name": "compare",
            "demo_args": ["--only", "compare"],
            "shots": ["compare_yaw0", "compare_yaw_q"],
            "capture_offset": -3,
        }]})
        self.assertEqual(len(runs), 1)
        r = runs[0]
        self.assertEqual(r["name"], "compare")
        self.assertEqual(r["demo_args"], ["--only", "compare"])
        self.assertEqual(r["shots"], ["compare_yaw0", "compare_yaw_q"])
        self.assertEqual(r["capture_offset"], -3)
        self.assertIsNone(r["warmup"])          # inherits top-level
        self.assertIsNone(r["thresholds"])      # inherits top-level
        self.assertEqual(r["crops"], {})
        self.assertEqual(r["structural_only"], set())

    def test_default_offset_is_zero(self):
        runs = _parse_extra_runs({"extra_runs": [{
            "name": "x", "demo_args": ["--flag"], "shots": ["s"]}]})
        self.assertEqual(runs[0]["capture_offset"], 0)

    def test_plain_launch_and_per_pass_target_are_preserved(self):
        (run,) = _parse_extra_runs({"extra_runs": [{
            "name": "plain", "demo_args": [], "target": "IRSecond", "shots": ["s"],
        }]})
        self.assertEqual(run["demo_args"], [])
        self.assertEqual(run["target"], "IRSecond")

    def test_plain_launch_still_requires_an_explicit_demo_args_key(self):
        with self.assertRaises(SystemExit):
            _parse_extra_runs({"extra_runs": [{"name": "plain", "shots": ["s"]}]})

    def test_rejects_bad_entries(self):
        bad = [
            {"demo_args": ["--x"], "shots": ["s"]},                    # no name
            {"name": "", "demo_args": ["--x"], "shots": ["s"]},        # empty name
            {"name": "x", "shots": ["s"]},                            # no demo_args
            {"name": "x", "demo_args": "--x", "shots": ["s"]},        # demo_args not list
            {"name": "x", "demo_args": ["--x"]},                      # no shots
            {"name": "x", "demo_args": ["--x"], "shots": []},          # empty shots
            {"name": "x", "demo_args": ["--x"], "shots": ["s"],
             "capture_offset": "tail"},                               # offset not int
        ]
        for entry in bad:
            with self.assertRaises(SystemExit):
                _parse_extra_runs({"extra_runs": [entry]})

    def test_rejects_duplicate_names(self):
        with self.assertRaises(SystemExit):
            _parse_extra_runs({"extra_runs": [
                {"name": "dup", "demo_args": ["--a"], "shots": ["s"]},
                {"name": "dup", "demo_args": ["--b"], "shots": ["t"]},
            ]})

    def test_rejects_non_list_block(self):
        with self.assertRaises(SystemExit):
            _parse_extra_runs({"extra_runs": {"name": "x"}})

    # ── per-pass structural_only guard ─────────────────────────────────
    # Mirrors the top-level 'structural_only' guard: a label with no
    # matching 'structural' entry for the same pass would be captured,
    # never pixel-diffed, and never structurally gated either.
    def test_structural_only_with_matching_structural_entry_parses(self):
        runs = _parse_extra_runs({"extra_runs": [{
            "name": "compare",
            "demo_args": ["--only", "compare"],
            "shots": ["shotA"],
            "structural": {"shotA": [{"metric": "shadow",
                                      "min_largest_frac": 0.8}]},
            "structural_only": ["shotA"],
        }]})
        self.assertEqual(runs[0]["structural_only"], {"shotA"})

    def test_structural_only_with_no_structural_entry_raises(self):
        # Same shape as the compliant case, minus the 'structural' entry.
        # A silent parse (0 rows, PASS) is the failure mode this pins.
        with self.assertRaises(SystemExit) as cm:
            _parse_extra_runs({"extra_runs": [{
                "name": "compare",
                "demo_args": ["--only", "compare"],
                "shots": ["shotA"],
                "structural_only": ["shotA"],
            }]})
        self.assertIn("compare", str(cm.exception))

    def test_structural_only_unknown_shot_raises(self):
        with self.assertRaises(SystemExit):
            _parse_extra_runs({"extra_runs": [{
                "name": "compare",
                "demo_args": ["--only", "compare"],
                "shots": ["shotA"],
                "structural_only": ["nope"],
            }]})

    def test_structural_only_does_not_inherit_top_level_structural(self):
        # 'structural' is a per-pass override that defaults to empty, not
        # to the top-level manifest value — a top-level entry for the same
        # label must not satisfy the per-pass guard.
        with self.assertRaises(SystemExit):
            _parse_extra_runs({
                "structural": {"shotA": [{"metric": "shadow",
                                          "min_largest_frac": 0.8}]},
                "extra_runs": [{
                    "name": "compare",
                    "demo_args": ["--only", "compare"],
                    "shots": ["shotA"],
                    "structural_only": ["shotA"],
                }],
            })

    def test_extra_runs_delegates_to_the_shared_validator(self):
        # Every resolved pass must call the one shared validator, not a
        # per-lane copy. An inline copy in _parse_extra_runs would keep every
        # behavioural test above green while letting the two lanes drift, so
        # assert the delegation itself. The manifest below is the *violating*
        # shape: with the stub in place it must parse (proving the raise came
        # from the patched-out helper), and an inline copy would raise here.
        with patch.object(_rv, "_validate_structural_only") as spy:
            _parse_extra_runs({"extra_runs": [{
                "name": "compare",
                "demo_args": ["--only", "compare"],
                "shots": ["shotA"],
                "structural_only": ["shotA"],
            }]})
        spy.assert_called_once()
        self.assertEqual(spy.call_args.kwargs, {"pass_name": "compare"})
        self.assertEqual(spy.call_args.args[0], {"shotA"})


class ValidateStructuralOnly(unittest.TestCase):
    """The shared two-arm guard, driven on its top-level lane.

    ``main()`` is the other caller, and its lane is otherwise reachable only
    through a full CLI run against a demo dir — these arms cover it directly.
    The per-pass lane's arms live in ParseExtraRuns above.
    """

    def test_top_level_compliant_shape_passes(self):
        _rv._validate_structural_only({"shotA"}, ["shotA", "shotB"],
                                  {"shotA": [{"metric": "shadow"}]})

    def test_top_level_unknown_shot_raises(self):
        with self.assertRaises(SystemExit) as cm:
            _rv._validate_structural_only({"nope"}, ["shotA"], {})
        # Manifest-scoped wording: no pass name, since the top level is not
        # an extra run. Unchanged from before the helper extraction.
        self.assertEqual(
            str(cm.exception),
            "manifest 'structural_only' references unknown shot 'nope' "
            "(not in 'shots')")

    def test_top_level_missing_structural_entry_raises(self):
        with self.assertRaises(SystemExit) as cm:
            _rv._validate_structural_only({"shotA"}, ["shotA"], {})
        self.assertEqual(
            str(cm.exception),
            "shot 'shotA' is 'structural_only' but has no 'structural' gate "
            "— it would be captured but never checked. Add a structural "
            "entry or drop it from structural_only.")

    def test_per_pass_lane_names_the_pass(self):
        # Same violating shape, other lane: the message must name the pass
        # (AC 1) and scope 'shots' / the gate to it.
        with self.assertRaises(SystemExit) as cm:
            _rv._validate_structural_only({"shotA"}, ["shotA"], {},
                                      pass_name="compare")
        self.assertEqual(
            str(cm.exception),
            "extra run 'compare': shot 'shotA' is 'structural_only' but has "
            "no 'structural' gate for this pass — it would be captured but "
            "never checked. Add a structural entry or drop it from "
            "structural_only.")

    def test_empty_block_is_a_no_op(self):
        _rv._validate_structural_only(set(), [], {})
        _rv._validate_structural_only(set(), [], {}, pass_name="compare")


class DemoResolution(unittest.TestCase):
    """Manifest-declared target -> demo dir.

    Inferring the directory from the target name is
    wrong for any demo whose directory doesn't echo its target. These build a
    synthetic demo tree so the cases are exercised without the real manifests.
    """

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.worktree = Path(self._tmp.name)
        self.demos = self.worktree / "creations" / "demos"
        self.editors = self.worktree / "creations" / "editors"

    def tearDown(self):
        self._tmp.cleanup()

    def _demo(self, name: str, target: str | None, *, raw: str | None = None):
        d = self.demos / name
        refs = d / "test" / "references"
        refs.mkdir(parents=True, exist_ok=True)
        body = raw if raw is not None else json.dumps(
            {"demo": name, "target": target, "shots": ["s0"]})
        (refs / "manifest.json").write_text(body)
        return d

    def _editor(self, name: str, target: str):
        d = self.editors / name
        refs = d / "test" / "references"
        refs.mkdir(parents=True, exist_ok=True)
        (refs / "manifest.json").write_text(json.dumps(
            {"demo": name, "target": target, "shots": ["s0"]}))
        return d

    # ── _declared_targets ────────────────────────────────────────────────
    def test_maps_every_declaring_manifest(self):
        self._demo("shape_debug", "IRShapeDebug")
        self._demo("lighting", "IRLightingSdfBlocker")
        self.assertEqual(_declared_targets(self.worktree),
                         {"IRLightingSdfBlocker": "demos/lighting",
                          "IRShapeDebug": "demos/shape_debug"})

    def test_declared_targets_include_editors_root(self):
        editor = self._editor("voxel_editor", "IRVoxelEditor")
        self.assertEqual(_declared_targets(self.worktree),
                         {"IRVoxelEditor": "editors/voxel_editor"})
        self.assertEqual(
            _resolve_demo_dir(self.worktree, "IRVoxelEditor", None),
            editor)

    def test_declared_targets_include_standalone_creations(self):
        refs = self.worktree / "creations" / "launcher" / "test" / "references"
        refs.mkdir(parents=True)
        (refs / "manifest.json").write_text(json.dumps(
            {"demo": "launcher", "target": "IRLauncher", "shots": ["s0"]}))
        private = self.worktree / "creations" / "private_game" / "test" / "references"
        private.mkdir(parents=True)
        (private / "manifest.json").write_text(json.dumps(
            {"demo": "private_game", "target": "IRPrivate", "shots": ["s0"]}))
        self.assertEqual(_declared_targets(self.worktree), {"IRLauncher": "launcher"})
        self.assertEqual(
            _resolve_demo_dir(self.worktree, "IRLauncher", None),
            self.worktree / "creations" / "launcher")

    def test_manifest_without_target_is_ignored_not_fatal(self):
        self._demo("legacy", None)          # "target": null
        self._demo("lighting", "IRLightingSdfBlocker")
        self.assertEqual(_declared_targets(self.worktree),
                         {"IRLightingSdfBlocker": "demos/lighting"})

    def test_unreadable_manifest_is_skipped_with_a_warning(self):
        # One malformed manifest must not make every OTHER target
        # unresolvable — the sibling still resolves, and the skip is announced.
        self._demo("broken", None, raw="{not json")
        self._demo("lighting", "IRLightingSdfBlocker")
        err = io.StringIO()
        with redirect_stderr(err):
            got = _declared_targets(self.worktree)
        self.assertEqual(got, {"IRLightingSdfBlocker": "demos/lighting"})
        self.assertIn("broken", err.getvalue())

    def test_two_manifests_declaring_one_target_raises(self):
        self._demo("a", "IRDup")
        self._demo("b", "IRDup")
        with self.assertRaises(SystemExit) as cm:
            _declared_targets(self.worktree)
        self.assertIn("IRDup", str(cm.exception))

    # ── _resolve_demo_dir ────────────────────────────────────────────────
    def test_declaration_beats_name_inference(self):
        # IRLightingSdfBlocker infers `lighting_sdf_blocker`, which does not
        # exist; the manifest says `lighting`, and the manifest wins.
        self._demo("lighting", "IRLightingSdfBlocker")
        self.assertEqual(_target_to_demo_name("IRLightingSdfBlocker"),
                         "lighting_sdf_blocker")   # the inference is still wrong
        got = _resolve_demo_dir(self.worktree, "IRLightingSdfBlocker", None)
        self.assertEqual(got, self.demos / "lighting")

    def test_matching_demo_is_unchanged(self):
        self._demo("shape_debug", "IRShapeDebug")
        got = _resolve_demo_dir(self.worktree, "IRShapeDebug", None)
        self.assertEqual(got, self.demos / "shape_debug")

    def test_explicit_demo_overrides_the_declaration(self):
        self._demo("lighting", "IRLightingSdfBlocker")
        self._demo("other", "IROther")
        got = _resolve_demo_dir(self.worktree, "IRLightingSdfBlocker", "other")
        self.assertEqual(got, self.demos / "other")

    def test_explicit_editor_path_resolves(self):
        editor = self._editor("voxel_editor", "IRVoxelEditor")
        got = _resolve_demo_dir(self.worktree, "IRVoxelEditor", "editors/voxel_editor")
        self.assertEqual(got, editor)

    def test_explicit_demo_that_does_not_exist_raises(self):
        self._demo("lighting", "IRLightingSdfBlocker")
        with self.assertRaises(SystemExit) as cm:
            _resolve_demo_dir(self.worktree, "IRLightingSdfBlocker", "nope")
        self.assertIn("demo dir not found", str(cm.exception))

    def test_falls_back_to_inference_when_nothing_declares_the_target(self):
        # A demo dir that exists but whose manifest names no target still
        # resolves by name inference, so an undeclared demo keeps working.
        self._demo("fog_demo", None)
        got = _resolve_demo_dir(self.worktree, "IRFogDemo", None)
        self.assertEqual(got, self.demos / "fog_demo")

    def test_unknown_target_names_both_attempts(self):
        self._demo("lighting", "IRLightingSdfBlocker")
        with self.assertRaises(SystemExit) as cm:
            _resolve_demo_dir(self.worktree, "IRNoSuchThing", None)
        msg = str(cm.exception)
        self.assertIn("manifest.json", msg)      # where it looked for a decl
        self.assertIn("no_such_thing", msg)      # what it inferred
        self.assertIn("--demo", msg)             # how to fix it


class CommittedManifestsResolve(unittest.TestCase):
    """Coverage guard against the real tree — no build, no demo run.

    A demo must not silently drop out of a multi-target sweep.
    The property that prevents it is that every committed manifest is
    reachable from its own declared target with no `--demo` override, so this
    asserts the round-trip over whatever manifests the tree currently ships
    rather than pinning a demo list that would need editing on every addition.
    """

    def _manifests(self):
        return _rv._manifest_paths(REPO_ROOT)

    def test_every_committed_manifest_declares_a_target(self):
        missing = [str(p.relative_to(REPO_ROOT)) for p in self._manifests()
                   if not json.loads(p.read_text()).get("target")]
        self.assertEqual(missing, [], "manifests with no 'target' are "
                                      "unreachable from --all")

    def test_every_committed_manifest_round_trips(self):
        declared = _declared_targets(REPO_ROOT)
        self.assertEqual(len(declared), len(self._manifests()),
                         "a committed manifest dropped out of --all's demo set")
        for target, creation in declared.items():
            with self.subTest(target=target):
                self.assertEqual(
                    _resolve_demo_dir(REPO_ROOT, target, None),
                    REPO_ROOT / "creations" / creation)
        for path in self._manifests():
            with self.subTest(manifest=str(path.relative_to(REPO_ROOT))):
                manifest = json.loads(path.read_text())
                _rv._parse_demo_args(manifest)
                _parse_extra_runs(manifest)

    def test_the_tree_still_contains_a_demo_inference_gets_wrong(self):
        # If this ever fails because every demo dir matches its target, the
        # inference fallback is no longer load-bearing — but the failure must
        # be read, not silenced: it means the fixture for this bug is gone.
        declared = _declared_targets(REPO_ROOT)
        mismatched = {t: d for t, d in declared.items()
                      if _target_to_demo_name(t) != Path(d).name}
        self.assertIn("IRLightingSdfBlocker", mismatched)
        self.assertEqual(mismatched["IRLightingSdfBlocker"], "demos/lighting")

    # Which presets each committed reference set gates under --all. A preset
    # listed here without a committed set (perf_grid on linux-debug) is a
    # known coverage hole that must keep failing that host's sweep.
    EXPECTED_SWEEP_SCOPE = {
        "demos/analytic_oracle": {"macos-debug", "windows-debug", "linux-debug"},
        "demos/canvas_stress": {"macos-debug", "windows-debug", "linux-debug"},
        "demos/perf_grid": {"macos-debug", "windows-debug", "linux-debug"},
        "demos/fog_demo": {"macos-debug", "windows-debug"},
        "demos/lighting": {"macos-debug", "windows-debug"},
        "demos/shape_debug": {"macos-debug", "windows-debug"},
        "demos/lua_pipeline_demo": {"macos-debug"},
        "demos/ui_widgets": {"macos-debug"},
        "demos/metal_clear_test": {"macos-debug"},
        "editors/font_maker": {"macos-debug"},
        "editors/voxel_editor": {"macos-debug"},
        "launcher": {"macos-debug"},
    }

    def _scopes(self):
        """creation -> (declared scope or None, committed preset dirs).

        Preset dirs come from each creation's own references dir, so test
        fixtures nested deeper in a creation never count as its coverage.
        """
        creations = REPO_ROOT / "creations"
        scopes = {}
        for path in self._manifests():
            creation = path.parents[2].relative_to(creations).as_posix()
            scope = _rv._parse_sweep_backends(json.loads(path.read_text()))
            committed = {d.name for d in path.parent.iterdir()
                         if d.is_dir() and any(d.glob("*.png"))}
            scopes[creation] = (scope, committed)
        return scopes

    def test_committed_scope_matches_the_coverage_matrix(self):
        scopes = self._scopes()
        for creation, expected in self.EXPECTED_SWEEP_SCOPE.items():
            with self.subTest(creation=creation):
                self.assertIn(creation, scopes)
                self.assertEqual(set(scopes[creation][0] or ()), expected)

    def test_every_committed_reference_set_is_in_its_sweep_scope(self):
        # A committed set the scope omits would gate nothing under --all.
        for creation, (scope, committed) in self._scopes().items():
            with self.subTest(creation=creation):
                self.assertLessEqual(committed, set(_rv.verify_common.KNOWN_PRESETS))
                if scope is not None:
                    self.assertLessEqual(committed, set(scope))


class RunResultToken(unittest.TestCase):
    """verify_common.run_result reads ir-run's verdict token."""

    def test_reads_each_verdict(self):
        vc = _rv.verify_common
        self.assertEqual(vc.run_result("ir-run: RESULT=CLEAN exe=X exit=0"), "CLEAN")
        self.assertEqual(vc.run_result(
            "noise\nir-run: RESULT=HOST-CLOSED exe=X exit=127 "
            "event=Application-Hang/1002 at=2026-09-25T12:00:10Z\n"), vc.HOST_CLOSED)
        self.assertEqual(vc.run_result(
            "ir-run: RESULT=CRASH exe=X exit=139 signal=SIGSEGV"), "CRASH")

    def test_no_token_is_none(self):
        self.assertIsNone(_rv.verify_common.run_result("demo log only\n"))


class HostClosedRetry(unittest.TestCase):
    """A capture pass that ir-run reports HOST-CLOSED is re-run exactly once.

    ``_run_pass_process`` is stubbed for the ``fleet-run`` launch only
    (render-compare still runs for real): each scripted attempt writes its
    screenshots into the demo's shots dir and returns the ``RESULT=`` line
    ir-run would print.
    """

    HOST_CLOSED_OUT = ("ir-run: RESULT=HOST-CLOSED exe=IRFake exit=127 "
                       "event=Application-Hang/1002 at=2026-09-25T12:00:10Z\n")
    CRASH_OUT = "ir-run: RESULT=CRASH exe=IRFake exit=139 signal=SIGSEGV\n"
    CLEAN_OUT = "ir-run: RESULT=CLEAN exe=IRFake exit=0\n"
    TIMEOUT_OUT = "ir-run: RESULT=ALIVE-TIMEOUT exe=IRFake exit=0\n"
    TERM_IGNORED_OUT = "ir-run: RESULT=TERM-IGNORED exe=IRFake exit=1\n"
    LOCK_FAILED_OUT = ("ir-acquire: timeout waiting for lock lock (gpu, 3s)\n"
                       "ir-run: RESULT=LOCK-FAILED exe=IRFake exit=1\n")

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        root = Path(self._tmp.name)
        self.worktree = root
        self.demo_dir = root / "creations" / "demos" / "fake"
        self.refs = self.demo_dir / "test" / "references" / "linux-debug"
        self.refs.mkdir(parents=True)
        _write(self.refs / "a.png", 16, 16, lambda x, y: BLACK)
        self.exe = root / "build" / "fake" / "IRFake"
        self.exe.parent.mkdir(parents=True)
        self.exe.touch()
        self.shots_dir = self.exe.parent / "save_files" / "screenshots"
        self.manifest = {"target": "IRFake", "shots": ["a"]}
        self.calls: list[list[str]] = []

    def tearDown(self):
        self._tmp.cleanup()

    def _manifest(self, **extra):
        path = self.demo_dir / "test" / "references" / "manifest.json"
        path.write_text(json.dumps({**self.manifest, **extra}))

    def _run(self, attempts, update_references=False, extra_run=None, warmup=None):
        """Run ``_verify_one`` with each fleet-run call taking the next
        ``(rc, output, colour)`` of ``attempts``; returns (tally, stdout, stderr)."""
        script = list(attempts)

        def fake_pass(cmd, **_kw):
            self.calls.append(cmd)
            rc, output, colour = script.pop(0)
            if colour is not None:
                n = len(_rv.verify_common.collect_full_frames(self.shots_dir))
                _write(self.shots_dir / f"screenshot_{n:06d}.png", 16, 16,
                       lambda x, y: colour)
            return rc, output, False

        args = _rv.argparse.Namespace(
            no_build=True, warmup=warmup, timeout=60, demo_arg=[],
            update_references=update_references, force=True,
            extra_run=extra_run)
        out, err = io.StringIO(), io.StringIO()
        with patch.object(_rv, "_run_pass_process", side_effect=fake_pass), \
                patch.object(_rv.verify_common, "platform_launch_argv", new=lambda cmd: cmd), \
                patch.object(_rv.verify_common, "find_exe", return_value=self.exe), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                patch.object(_rv.verify_common, "require_fresh_builds"), \
                redirect_stdout(out), redirect_stderr(err):
            tally = _rv._verify_one(
                args=args, worktree=self.worktree, build_dir=self.worktree / "build",
                backend="linux-debug", target="IRFake", demo_dir=self.demo_dir)
        self.assertEqual(script, [], "every scripted fleet-run attempt was consumed")
        return tally, out.getvalue(), err.getvalue()

    def test_host_closed_then_clean_grades_only_the_retry(self):
        # The first attempt's capture would FAIL the diff; only the retry's
        # (matching) capture may be graded.
        self._manifest()
        tally, out, err = self._run([(1, self.HOST_CLOSED_OUT, MAGENTA),
                                     (0, self.CLEAN_OUT, BLACK)])
        self.assertEqual(len(self.calls), 2)
        self.assertEqual(tally["rc"], 0)
        self.assertEqual((tally["checked"], tally["failed"], tally["host_closed"]), (1, 0, 0))
        self.assertIn("re-running the pass once", err)
        self.assertNotIn("crashed at shutdown", err)

    def test_host_closed_token_retries_even_with_zero_wrapper_exit(self):
        self._manifest()
        tally, _, _ = self._run([(0, self.HOST_CLOSED_OUT, MAGENTA),
                                 (0, self.CLEAN_OUT, BLACK)])
        self.assertEqual((tally["rc"], len(self.calls)), (0, 2))

    def test_host_closed_twice_is_no_verdict_not_a_crash(self):
        self._manifest()
        tally, out, err = self._run([(1, self.HOST_CLOSED_OUT, BLACK),
                                     (1, self.HOST_CLOSED_OUT, BLACK)])
        self.assertEqual(len(self.calls), 2, "retried once, never twice")
        self.assertEqual(tally["rc"], 1)
        self.assertEqual((tally["checked"], tally["failed"], tally["host_closed"]), (0, 0, 1))
        self.assertRegex(out, r"default\s+HOST-CLOSED")
        self.assertIn("RESULT=HOST-CLOSED", err)
        self.assertNotIn("crashed at shutdown", err)

    def test_crash_is_not_retried(self):
        self._manifest()
        tally, out, err = self._run([(139, self.CRASH_OUT, BLACK)])
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(tally["rc"], 1)
        self.assertEqual(tally["host_closed"], 0)
        self.assertIn("crashed at shutdown (fleet-run exit=139)", err)

    def test_nonzero_without_host_closed_token_is_a_crash(self):
        # The verdict comes from ir-run's token, not the exit status: a
        # HOST-CLOSED-shaped rc (127) with no token stays a crash.
        self._manifest()
        tally, _, err = self._run([(127, "demo died\n", BLACK)])
        self.assertEqual(len(self.calls), 1)
        self.assertIn("crashed at shutdown (fleet-run exit=127)", err)

    def test_zero_exit_watchdog_is_a_timeout_row_even_when_every_image_matches(self):
        self._manifest()
        tally, out, err = self._run([(0, self.TIMEOUT_OUT, BLACK)])
        self.assertEqual(len(self.calls), 1)
        self.assertEqual((tally["rc"], tally["checked"], tally["timed_out"]), (1, 0, 1))
        self.assertFalse(tally["recordable"])
        self.assertEqual([(r["label"], r["kind"]) for r in tally["rows"]],
                         [("default", "timeout")])
        self.assertRegex(
            out, r"default\s+TIMEOUT\s+pass timed out: ir-run watchdog at --timeout 60s")
        self.assertNotIn("checks PASS", out)
        self.assertIn("RESULT=ALIVE-TIMEOUT", err)
        self.assertIn("TIMED OUT: default", err)

    def test_term_ignored_is_a_timeout_row(self):
        self._manifest()
        tally, out, _ = self._run([(1, self.TERM_IGNORED_OUT, BLACK)])
        self.assertEqual((tally["rc"], tally["timed_out"]), (1, 1))
        self.assertFalse(tally["recordable"])
        self.assertRegex(out, r"default\s+TIMEOUT\s+.*RESULT=TERM-IGNORED")

    def test_zero_exit_without_completion_token_fails(self):
        self._manifest()
        tally, _, err = self._run([(0, "demo output only\n", BLACK)])
        self.assertEqual(tally["rc"], 1)
        self.assertIn("RESULT=MISSING", err)

    def test_clean_token_does_not_override_nonzero_exit(self):
        self._manifest()
        tally, _, _ = self._run([(1, self.CLEAN_OUT, BLACK)])
        self.assertEqual(tally["rc"], 1)

    def test_empty_capture_fails_even_after_clean_completion(self):
        self._manifest()
        with self.assertRaisesRegex(SystemExit, "expected 1 screenshots.*got 0"):
            self._run([(0, self.CLEAN_OUT, None)])

    def test_watchdog_without_images_is_a_timeout_row_not_an_abort(self):
        # A timed-out pass is never compared, so a short capture cannot raise
        # the shot-count SystemExit that would read as ERROR in a sweep.
        self._manifest()
        tally, _, _ = self._run([(0, self.TIMEOUT_OUT, None)])
        self.assertEqual((tally["rc"], tally["checked"], tally["timed_out"]), (1, 0, 1))

    def test_lock_failure_is_a_lock_failed_row_not_a_crash(self):
        self._manifest()
        with patch.dict(os.environ, {"IR_QUEUE_TIMEOUT": "3"}):
            tally, out, err = self._run([(1, self.LOCK_FAILED_OUT, None)])
        self.assertEqual(len(self.calls), 1, "a lock failure is not retried")
        self.assertEqual((tally["rc"], tally["checked"], tally["lock_failed"],
                          tally["timed_out"]), (1, 0, 1, 0))
        self.assertFalse(tally["recordable"])
        self.assertEqual([(r["label"], r["kind"]) for r in tally["rows"]],
                         [("default", "lock-failed")])
        self.assertRegex(out, r"default\s+LOCK-FAILED\s+gpu lock not granted within "
                              r"the 3s queue bound")
        self.assertIn("LOCK-FAILED: default", err)
        self.assertNotIn("crashed at shutdown", err)
        self.assertNotIn("TIMED OUT", err)

    def test_extra_pass_lock_failure_is_a_named_row(self):
        self._extra_manifest()
        tally, out, _ = self._run([(0, self.CLEAN_OUT, BLACK),
                                   (1, self.LOCK_FAILED_OUT, None)])
        self.assertEqual((tally["rc"], tally["checked"], tally["lock_failed"]), (1, 1, 1))
        self.assertFalse(tally["recordable"])
        self.assertRegex(out, r"compare\s+LOCK-FAILED")

    def _extra_manifest(self):
        _write(self.refs / "b.png", 16, 16, lambda x, y: BLACK)
        self._manifest(extra_runs=[{"name": "compare", "demo_args": ["--only", "compare"],
                                    "shots": ["b"]}])

    def test_named_screenshot_pass_skips_default_and_siblings(self):
        _write(self.refs / "b.png", 16, 16, lambda x, y: BLACK)
        _write(self.refs / "c.png", 16, 16, lambda x, y: BLACK)
        self._manifest(extra_runs=[
            {"name": "compare", "demo_args": ["--only", "compare"], "shots": ["b"]},
            {"name": "sibling", "demo_args": ["--only", "sibling"], "shots": ["c"]},
        ])
        tally, _, _ = self._run(
            [(0, self.CLEAN_OUT, BLACK)], extra_run="sibling")
        self.assertEqual([row["label"] for row in tally["rows"]], ["sibling:c"])
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(self.calls[0][-2:], ["--only", "sibling"])

    def test_unknown_named_pass_fails_before_launch_and_lists_choices(self):
        self._extra_manifest()
        with self.assertRaisesRegex(
                SystemExit, "unknown --extra-run 'missing'.*compare"):
            self._run([], extra_run="missing")
        self.assertEqual(self.calls, [])

    def test_extra_pass_shares_the_one_retry_cap(self):
        self._extra_manifest()
        tally, out, err = self._run([(0, self.CLEAN_OUT, BLACK),
                                     (1, self.HOST_CLOSED_OUT, MAGENTA),
                                     (1, self.HOST_CLOSED_OUT, MAGENTA)])
        self.assertEqual(len(self.calls), 3)
        self.assertEqual(tally["rc"], 1)
        self.assertEqual((tally["checked"], tally["failed"], tally["host_closed"]), (1, 0, 1))
        self.assertRegex(out, r"compare\s+HOST-CLOSED")
        self.assertNotIn("crashed at shutdown", err)

    def test_extra_pass_retry_clean_passes(self):
        self._extra_manifest()
        tally, _, _ = self._run([(0, self.CLEAN_OUT, BLACK),
                                 (1, self.HOST_CLOSED_OUT, MAGENTA),
                                 (0, self.CLEAN_OUT, BLACK)])
        self.assertEqual(len(self.calls), 3)
        self.assertEqual(tally["rc"], 0)

    def test_extra_pass_watchdog_is_a_named_timeout_row(self):
        self._extra_manifest()
        tally, out, _ = self._run([(0, self.CLEAN_OUT, BLACK),
                                  (0, self.TIMEOUT_OUT, BLACK)])
        self.assertEqual((tally["rc"], tally["checked"], tally["timed_out"]), (1, 1, 1))
        self.assertFalse(tally["recordable"])
        self.assertIn(("compare", "timeout"),
                      [(r["label"], r["kind"]) for r in tally["rows"]])
        self.assertRegex(out, r"compare\s+TIMEOUT")
        self.assertNotIn("checks PASS", out)

    def test_update_references_blesses_only_the_retry(self):
        self._manifest()
        tally, _, _ = self._run([(1, self.HOST_CLOSED_OUT, MAGENTA),
                                 (0, self.CLEAN_OUT, WHITE)], update_references=True)
        self.assertEqual(len(self.calls), 2)
        self.assertEqual(tally["rc"], 0)
        _write(self.worktree / "white.png", 16, 16, lambda x, y: WHITE)
        self.assertEqual((self.refs / "a.png").read_bytes(),
                         (self.worktree / "white.png").read_bytes(),
                         "the reference is the retry's capture")

    def test_update_references_host_closed_twice_writes_nothing(self):
        self._manifest()
        before = (self.refs / "a.png").read_bytes()
        tally, _, err = self._run([(1, self.HOST_CLOSED_OUT, WHITE),
                                   (1, self.HOST_CLOSED_OUT, WHITE)], update_references=True)
        self.assertEqual(len(self.calls), 2)
        self.assertEqual((tally["rc"], tally["host_closed"]), (1, 1))
        self.assertEqual((self.refs / "a.png").read_bytes(), before)
        self.assertIn("references not updated", err)

    def test_update_references_watchdog_writes_nothing(self):
        self._manifest()
        before = (self.refs / "a.png").read_bytes()
        tally, _, err = self._run([(0, self.TIMEOUT_OUT, WHITE)], update_references=True)
        self.assertEqual(tally["rc"], 1)
        self.assertEqual((self.refs / "a.png").read_bytes(), before)
        self.assertIn("references not updated", err)


# Extra pass whose launch never exits: ignores TERM, and leaves a grandchild
# holding the output pipe. Each records its pid so the test can check both
# are gone.
_HANG_PASS = """
import os, signal, subprocess, sys, time
signal.signal(signal.SIGTERM, signal.SIG_IGN)
child = subprocess.Popen(["sleep", "300"])
open(sys.argv[1], "w").write(f"{os.getpid()} {child.pid}")
print("ir-run: run clock started", flush=True)
print("demo log line", flush=True)
while True:
    time.sleep(1)
"""
# Default pass: copies one matching frame into the shots dir, says it is
# queued on the lock, then completes cleanly.
_CLEAN_PASS = """
import shutil, sys
shutil.copy(sys.argv[1], sys.argv[2])
print("ir-run: queued on the gpu lock for 1s; the 60s run clock has not started", flush=True)
print("ir-run: gpu lock granted after 1s; run clock started", flush=True)
print("ir-run: RESULT=CLEAN exe=IRFake exit=0", flush=True)
"""


class ExpectedExitPass(unittest.TestCase):
    """An ``expected_exit`` extra run passes only on a proved exit and output.

    Reuses ``HostClosedRetry``'s stubbed ``_run_pass_process``: the default
    pass captures one matching frame, and the expected-failure pass captures
    nothing.
    """

    setUp = HostClosedRetry.setUp
    tearDown = HostClosedRetry.tearDown
    _manifest = HostClosedRetry._manifest
    _run = HostClosedRetry._run

    DIAGNOSTIC = "more than one scene flag: --a, --b"
    EXIT_2 = f"{DIAGNOSTIC}\nir-run: RESULT=CRASH exe=IRFake exit=2 signal=none\n"
    ENTRY = {"name": "conflict", "demo_args": ["--a", "--b"],
             "expected_exit": 2, "expect_output": DIAGNOSTIC}

    def _conflict_manifest(self, **overrides):
        self._manifest(extra_runs=[{**self.ENTRY, **overrides}])

    def _conflict_row(self, tally):
        rows = [r for r in tally["rows"] if r["label"] == "conflict"]
        self.assertEqual(len(rows), 1)
        return rows[0]

    def test_parse_normalizes_an_expected_exit_entry(self):
        (run,) = _parse_extra_runs({"extra_runs": [{**self.ENTRY, "target": "IRSecond"}]})
        self.assertEqual(run, {"name": "conflict", "demo_args": ["--a", "--b"],
                               "target": "IRSecond",
                               "expected_exit": 2, "expect_output": self.DIAGNOSTIC,
                               "warmup": None})

    def test_parse_accepts_the_bounds_of_the_matchable_exit_ranges(self):
        for code in (1, 128, 193, 255):
            with self.subTest(code=code):
                (run,) = _parse_extra_runs(
                    {"extra_runs": [{**self.ENTRY, "expected_exit": code}]})
                self.assertEqual(run["expected_exit"], code)

    def test_parse_rejects_bad_expected_exit_entries(self):
        bad = [
            {"expected_exit": 0},
            {"expected_exit": -2},
            {"expected_exit": 129},
            {"expected_exit": 192},
            {"expected_exit": 256},
            {"expected_exit": True},
            {"expected_exit": "2"},
            {"expect_output": ""},
            {"expect_output": None},
            {"shots": ["s"]},
            {"capture_offset": 0},
            {"crops": {"s": ["c"]}},
            {"thresholds": {"max_delta": 0}},
            {"structural": {"s": []}},
            {"structural_only": ["s"]},
        ]
        for override in bad:
            with self.subTest(override=override), self.assertRaises(SystemExit):
                _parse_extra_runs({"extra_runs": [{**self.ENTRY, **override}]})

    def test_proved_exit_with_the_diagnostic_passes(self):
        self._conflict_manifest()
        tally, out, err = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                     (1, self.EXIT_2, None)])
        self.assertEqual(self.calls[1][-4:], ["--auto-screenshot", "10", "--a", "--b"])
        self.assertEqual((tally["rc"], tally["checked"], tally["failed"]), (0, 2, 0))
        row = self._conflict_row(tally)
        self.assertEqual((row["kind"], row["pass"]), ("exit", True))
        self.assertEqual(row["result"], {"observed_exit": 2, "output_match": True})
        self.assertRegex(out, r"conflict\s+PASS\s+exit 2, expected exit 2")
        self.assertNotIn("crashed at shutdown", err)

    def test_named_expected_exit_pass_skips_default(self):
        self._conflict_manifest()
        (self.refs / "a.png").unlink()
        tally, _, _ = self._run(
            [(1, self.EXIT_2, None)], extra_run="conflict")
        self.assertEqual([row["label"] for row in tally["rows"]], ["conflict"])
        self.assertEqual((tally["rc"], tally["checked"], len(self.calls)), (0, 1, 1))
        self.assertEqual(self.calls[0][-4:], ["--auto-screenshot", "10", "--a", "--b"])

    def test_mutated_exit_fails(self):
        self._conflict_manifest()
        tally, out, err = self._run([
            (0, HostClosedRetry.CLEAN_OUT, BLACK),
            (1, self.EXIT_2.replace("exit=2", "exit=1"), None)])
        row = self._conflict_row(tally)
        self.assertEqual((tally["rc"], row["pass"]), (1, False))
        self.assertIn("exit 1, expected exit 2", row["reason"])
        self.assertRegex(out, r"conflict\s+FAIL")

    def test_mutated_output_fails(self):
        self._conflict_manifest(expect_output="more than one scene flag: --b")
        tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                 (1, self.EXIT_2, None)])
        row = self._conflict_row(tally)
        self.assertEqual((tally["rc"], row["pass"]), (1, False))
        self.assertEqual(row["result"], {"observed_exit": 2, "output_match": False})
        self.assertIn("output lacks", row["reason"])

    def test_a_signal_is_not_an_exit(self):
        self._conflict_manifest()
        tally, _, _ = self._run([
            (0, HostClosedRetry.CLEAN_OUT, BLACK),
            (1, f"{self.DIAGNOSTIC}\n"
                  "ir-run: RESULT=CRASH exe=IRFake exit=134 signal=SIGABRT\n", None)])
        row = self._conflict_row(tally)
        self.assertEqual((row["pass"], row["result"]["observed_exit"]), (False, None))
        self.assertIn("killed by SIGABRT", row["reason"])

    def test_only_the_terminal_result_line_is_graded(self):
        earlier = "ir-run: RESULT=CRASH exe=IRNested exit={} signal=none\n"
        cases = [
            (earlier.format(2), "exit=3 signal=none", False, 3, "exit 3, expected exit 2"),
            (earlier.format(2), "exit=134 signal=SIGABRT", False, None, "killed by SIGABRT"),
            (earlier.format(3), "exit=2 signal=none", True, 2, "exit 2, expected exit 2"),
        ]
        for prefix, terminal, passed, observed, reason in cases:
            with self.subTest(terminal=terminal):
                self.calls = []
                self._conflict_manifest()
                tally, _, _ = self._run([
                    (0, HostClosedRetry.CLEAN_OUT, BLACK),
                    (1, f"{prefix}{self.DIAGNOSTIC}\n"
                          f"ir-run: RESULT=CRASH exe=IRFake {terminal}\n", None)])
                row = self._conflict_row(tally)
                self.assertEqual((row["pass"], row["result"]["observed_exit"]),
                                 (passed, observed))
                self.assertIn(reason, row["reason"])

    def test_clean_or_unreported_runs_fail(self):
        for rc, output in ((0, f"{self.DIAGNOSTIC}\n{HostClosedRetry.CLEAN_OUT}"),
                           (1, f"{self.DIAGNOSTIC}\n")):
            with self.subTest(output=output):
                self.calls = []
                self._conflict_manifest()
                tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                         (rc, output, None)])
                row = self._conflict_row(tally)
                self.assertEqual((tally["rc"], row["kind"], row["pass"]), (1, "exit", False))

    def test_infrastructure_outcomes_keep_their_no_verdict_rows(self):
        cases = [
            (0, HostClosedRetry.TIMEOUT_OUT, "timeout", "timed_out"),
            (1, HostClosedRetry.LOCK_FAILED_OUT, "lock-failed", "lock_failed"),
        ]
        for rc, output, kind, counter in cases:
            with self.subTest(kind=kind):
                self.calls = []
                self._conflict_manifest()
                tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                         (rc, output, None)])
                self.assertEqual(self._conflict_row(tally)["kind"], kind)
                self.assertEqual((tally["rc"], tally[counter]), (1, 1))
                self.assertFalse(tally["recordable"])

    def test_host_closed_is_retried_once(self):
        self._conflict_manifest()
        tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                 (1, HostClosedRetry.HOST_CLOSED_OUT, None),
                                 (1, self.EXIT_2, None)])
        self.assertEqual((len(self.calls), tally["rc"]), (3, 0))
        tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                 (1, HostClosedRetry.HOST_CLOSED_OUT, None),
                                 (1, HostClosedRetry.HOST_CLOSED_OUT, None)])
        self.assertEqual((self._conflict_row(tally)["kind"], tally["host_closed"]),
                         ("host-closed", 1))

    def test_screenshot_extra_runs_grade_beside_it(self):
        _write(self.refs / "b.png", 16, 16, lambda x, y: BLACK)
        self._manifest(extra_runs=[
            {"name": "compare", "demo_args": ["--only", "compare"], "shots": ["b"]},
            self.ENTRY])
        tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                 (0, HostClosedRetry.CLEAN_OUT, MAGENTA),
                                 (1, self.EXIT_2, None)])
        verdicts = {r["label"]: r["pass"] for r in tally["rows"]}
        self.assertEqual(verdicts, {"a": True, "compare:b": False, "conflict": True})
        self.assertEqual(tally["rc"], 1)

    def test_update_references_runs_it_and_blesses_nothing_for_it(self):
        self._conflict_manifest()
        before = sorted(p.name for p in self.refs.iterdir())
        tally, _, _ = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                 (1, self.EXIT_2, None)], update_references=True)
        self.assertEqual((tally["rc"], len(self.calls)), (0, 2))
        self.assertEqual(sorted(p.name for p in self.refs.iterdir()), before)

    def test_extra_pass_warmup_precedence(self):
        _write(self.refs / "b.png", 16, 16, lambda x, y: BLACK)
        self._manifest(warmup=40, extra_runs=[
            {"name": "compare", "demo_args": [], "shots": ["b"], "warmup": 600},
            {**self.ENTRY, "warmup": 600},
        ])
        for update_references in (False, True):
            for warmup, expected in ((None, ["40", "600", "600"]),
                                     (10, ["10", "10", "10"]),
                                     (0, ["0", "0", "0"])):
                with self.subTest(update_references=update_references, warmup=warmup):
                    self.calls.clear()
                    tally, _, _ = self._run([
                        (0, HostClosedRetry.CLEAN_OUT, BLACK),
                        (0, HostClosedRetry.CLEAN_OUT, BLACK),
                        (1, self.EXIT_2, None),
                    ], update_references=update_references, warmup=warmup)
                    self.assertEqual(tally["rc"], 0)
                    self.assertEqual(
                        [cmd[cmd.index("--auto-screenshot") + 1] for cmd in self.calls],
                        expected,
                    )

    def test_update_references_fails_when_it_does_not_hold(self):
        self._conflict_manifest()
        tally, _, err = self._run([(0, HostClosedRetry.CLEAN_OUT, BLACK),
                                   (0, HostClosedRetry.CLEAN_OUT, None)],
                                  update_references=True)
        self.assertEqual(tally["rc"], 1)
        self.assertIn("expected-failure pass 'conflict' did not hold", err)


_STREAMING_CHILD = r"""
import argparse
import importlib.machinery
import importlib.util
import shutil
import sys
import time
from pathlib import Path

scripts, root, marker, frame = map(Path, sys.argv[1:])
sys.path.insert(0, str(scripts))
loader = importlib.machinery.SourceFileLoader(
    "streaming_render_verify", str(scripts / "render-verify.py"))
spec = importlib.util.spec_from_loader(loader.name, loader)
rv = importlib.util.module_from_spec(spec)
sys.modules[loader.name] = rv
loader.exec_module(rv)
demo_dir = root / "creations" / "demos" / "fake"
exe = root / "build" / "fake" / "IRFake"

def capture_pass(*, shots_dir, pass_label, **_kwargs):
    if pass_label == "default":
        shots_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(frame, shots_dir / "screenshot_000000.png")
        return None
    marker.write_text("started")
    while True:
        time.sleep(1)

rv._capture_pass = capture_pass
rv.verify_common.find_exe = lambda *_args: exe
rv.verify_common.display_preflight = lambda _prefix: None
rv.verify_common.require_fresh_builds = lambda *_args: None
args = argparse.Namespace(no_build=True, warmup=None, timeout=60, demo_arg=[],
                          update_references=False, force=True, extra_run=None)
rv._verify_one(args=args, worktree=root, build_dir=root / "build",
               backend="linux-debug", target="IRFake", demo_dir=demo_dir)
"""


class StreamingRows(unittest.TestCase):
    def test_result_row_printer_emits_one_header(self):
        out = io.StringIO()
        with redirect_stdout(out):
            header = _rv._print_result_rows(
                [{"label": "first", "kind": "exit", "pass": True,
                  "reason": "expected exit"}], header=False)
            _rv._print_result_rows(
                [{"label": "second", "kind": "skip", "pass": True,
                  "reason": "pending"}], header=header)
        self.assertEqual(out.getvalue().count("shot"), 1)
        self.assertRegex(out.getvalue(), r"(?m)^first\s+PASS")
        self.assertRegex(out.getvalue(), r"(?m)^second\s+SKIP")

    def test_completed_pass_row_survives_interruption_of_next_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            refs = root / "creations" / "demos" / "fake" / "test" / "references"
            backend_refs = refs / "linux-debug"
            backend_refs.mkdir(parents=True)
            frame = root / "frame.png"
            _write(frame, 16, 16, lambda x, y: BLACK)
            shutil.copy2(frame, backend_refs / "a.png")
            shutil.copy2(frame, backend_refs / "b.png")
            (refs / "manifest.json").write_text(json.dumps({
                "target": "IRFake",
                "shots": ["a"],
                "extra_runs": [
                    {"name": "slow", "demo_args": ["--slow"], "shots": ["b"]},
                ],
            }))
            exe = root / "build" / "fake" / "IRFake"
            exe.parent.mkdir(parents=True)
            exe.touch()
            marker = root / "slow.started"
            log_path = root / "verify.log"
            with log_path.open("w") as log:
                proc = subprocess.Popen(
                    [sys.executable, "-c", _STREAMING_CHILD, str(_SCRIPTS),
                     str(root), str(marker), str(frame)],
                    stdout=log, stderr=subprocess.STDOUT,
                )
                deadline = time.monotonic() + 15
                while not marker.exists() and proc.poll() is None \
                        and time.monotonic() < deadline:
                    time.sleep(0.05)
                try:
                    self.assertTrue(marker.exists(), log_path.read_text())
                finally:
                    if proc.poll() is None:
                        proc.terminate()
                    proc.wait(timeout=10)
            output = log_path.read_text()
            self.assertRegex(output, r"(?m)^a\s+PASS")
            self.assertNotRegex(output, r"(?m)^slow:b\s+")


class PassBackstopBound(unittest.TestCase):
    """The post-grant backstop stays past ir-run's timeout and kill stages."""

    def test_defaults_cover_three_kill_graces(self):
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop("IR_RUN_KILL_GRACE", None)
            self.assertGreater(_rv._pass_backstop_seconds(60), 60 + 3 * 5)

    def test_overrides_move_the_bound(self):
        with patch.dict(os.environ, {"IR_QUEUE_TIMEOUT": "30", "IR_RUN_KILL_GRACE": "2"}):
            self.assertGreater(_rv._pass_backstop_seconds(10), 10 + 3 * 2)
            self.assertLess(_rv._pass_backstop_seconds(10), 100)

    def test_malformed_values_fall_back_to_ir_runs_defaults(self):
        with patch.dict(os.environ, {"IR_QUEUE_TIMEOUT": "soon", "IR_RUN_KILL_GRACE": "-1"}):
            self.assertGreater(_rv._pass_backstop_seconds(60), 60 + 3 * 5)


class QueueBoundResolution(unittest.TestCase):
    """The sweep resolves the queue bound once through ir-acquire's own
    resolver, derives the backstop from it, and hands it to every pass."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.host_toml = Path(self._tmp.name) / "host.toml"
        self.host_toml.write_text("[concurrency]\nqueue_timeout_seconds = 7\n")

    def tearDown(self):
        self._tmp.cleanup()

    def test_host_toml_bound_feeds_the_backstop_and_the_pass_environment(self):
        with patch.dict(os.environ, {"IR_HOST_TOML": str(self.host_toml),
                                     "IR_RUN_KILL_GRACE": "1"}):
            os.environ.pop("IR_QUEUE_TIMEOUT", None)
            self.assertEqual(_rv._export_queue_bound(), 7)
            self.assertEqual(os.environ["IR_QUEUE_TIMEOUT"], "7")
            self.assertEqual(_rv._pass_backstop_seconds(10),
                             10 + 3 * 1 + _rv.PASS_BACKSTOP_SLACK)
            with redirect_stdout(io.StringIO()):
                _, output, fired = _rv._run_pass_process(
                    [sys.executable, "-c",
                     "import os; print('pass bound', os.environ['IR_QUEUE_TIMEOUT'])"],
                    cwd=Path(self._tmp.name), backstop=30, pass_label="default")
        self.assertFalse(fired)
        self.assertIn("pass bound 7", output)

    def test_env_bound_wins_over_host_toml(self):
        with patch.dict(os.environ, {"IR_HOST_TOML": str(self.host_toml),
                                     "IR_QUEUE_TIMEOUT": "4"}):
            self.assertEqual(_rv._export_queue_bound(), 4)

    def test_unresolvable_bound_falls_back_with_a_warning(self):
        err = io.StringIO()
        with patch.dict(os.environ, {"IR_QUEUE_TIMEOUT": "5"}), \
                patch.object(_rv, "IR_ACQUIRE", Path(self._tmp.name) / "missing"), \
                redirect_stderr(err):
            self.assertEqual(_rv._export_queue_bound(), 5)
        self.assertIn("could not resolve the queue bound", err.getvalue())


@unittest.skipIf(os.name == "nt", "process-group check is POSIX")
class LockFailedThroughRealIrRun(unittest.TestCase):
    """Real ir-run and ir-acquire against a held gpu lock: a small queue
    bound ends the pass as LOCK-FAILED long before the derived backstop, and
    the pass leaves no process behind."""

    BOUND = 2

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.build = self.root / "build"
        self.build.mkdir()
        exe = self.build / "IRFake"
        exe.write_text("#!/usr/bin/env bash\nexit 0\n")
        exe.chmod(0o755)
        self.env = patch.dict(os.environ, {
            "IR_LOCK_ROOT": str(self.root / "locks"),
            "IR_QUEUE_TIMEOUT": str(self.BOUND), "IR_RUN_KILL_GRACE": "1",
            "FLEET_DISPLAY_PLATFORM": "linux"})
        self.env.start()
        acquire = _SCRIPTS.parent / "engine" / "tools" / "bin" / "ir-acquire"
        self.holder = _rv.subprocess.Popen(
            ["bash", str(acquire), "--timeout", "5", "gpu", "--", "sleep", "60"],
            start_new_session=True, stdout=_rv.subprocess.DEVNULL,
            stderr=_rv.subprocess.DEVNULL)
        owner = self.root / "locks" / "gpu" / "lock" / "owner"
        deadline = time.monotonic() + 10
        while not owner.exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertTrue(owner.exists(), "test setup: the holder took the gpu lock")

    def tearDown(self):
        try:
            os.killpg(self.holder.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        self.holder.wait(timeout=10)
        self.env.stop()
        self._tmp.cleanup()

    def test_lock_failure_arrives_before_the_backstop_and_leaves_no_tree(self):
        ir_run = _SCRIPTS.parent / "engine" / "tools" / "bin" / "ir-run"
        launched = []
        real_popen = _rv.subprocess.Popen

        def launch_argv(cmd):
            return ["bash", str(ir_run), "--build-dir", str(self.build), *cmd[1:]]

        def recording_popen(*args, **kwargs):
            proc = real_popen(*args, **kwargs)
            launched.append(proc)
            return proc

        out, err = io.StringIO(), io.StringIO()
        start = time.monotonic()
        with patch.object(_rv.verify_common, "platform_launch_argv", side_effect=launch_argv), \
                patch.object(_rv.subprocess, "Popen", side_effect=recording_popen), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                patch.object(_rv.verify_common, "require_fresh_builds"), \
                redirect_stdout(out), redirect_stderr(err):
            outcome = _rv._run_capture(
                worktree=self.root, target="IRFake", shots_dir=self.root / "shots",
                warmup=1, timeout=30, demo_args=[], pass_label="default",
                confirm_builds=lambda: None)
        elapsed = time.monotonic() - start

        self.assertIsNotNone(outcome)
        self.assertEqual(outcome[2], _rv.verify_common.LOCK_FAILED, err.getvalue())
        self.assertLess(elapsed, self.BOUND + 10)
        self.assertLess(elapsed, _rv._pass_backstop_seconds(30))
        self.assertNotIn("backstop", err.getvalue())
        self.assertIn(
            f"(eligible contention bound IR_QUEUE_TIMEOUT={self.BOUND}s; "
            "quiet deferral excluded)", out.getvalue())
        self.assertEqual(len(launched), 1)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            try:
                os.killpg(launched[0].pid, 0)
            except ProcessLookupError:
                break
            time.sleep(0.1)
        with self.assertRaises(ProcessLookupError, msg="the pass's process group is gone"):
            os.killpg(launched[0].pid, 0)


@unittest.skipIf(os.name == "nt", "process-group backstop is POSIX; Windows uses taskkill /T")
class PassBackstop(unittest.TestCase):
    """A pass whose launch never terminates is stopped by the harness's own
    backstop: real processes, not a mocked return."""

    BACKSTOP = 2
    BOUND = 20

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        root = Path(self._tmp.name)
        self.worktree = root
        self.demo_dir = root / "creations" / "demos" / "fake"
        self.refs = self.demo_dir / "test" / "references" / "linux-debug"
        self.refs.mkdir(parents=True)
        _write(self.refs / "a.png", 16, 16, lambda x, y: BLACK)
        _write(self.refs / "b.png", 16, 16, lambda x, y: BLACK)
        self.frame = root / "frame.png"
        _write(self.frame, 16, 16, lambda x, y: BLACK)
        self.exe = root / "build" / "fake" / "IRFake"
        self.exe.parent.mkdir(parents=True)
        self.exe.touch()
        self.shots_dir = self.exe.parent / "save_files" / "screenshots"
        self.pids = root / "hang.pids"
        (self.demo_dir / "test" / "references" / "manifest.json").write_text(json.dumps({
            "target": "IRFake", "shots": ["a"],
            "extra_runs": [{"name": "glitch_standard_off",
                            "demo_args": ["--glitch-test", "standard-off"],
                            "shots": ["b"]}]}))

    def tearDown(self):
        for pid in self._recorded_pids():
            try:
                os.kill(pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        self._tmp.cleanup()

    def _recorded_pids(self):
        if not self.pids.exists():
            return []
        return [int(p) for p in self.pids.read_text().split()]

    def _launch_argv(self, cmd):
        if "--glitch-test" in cmd:
            return [sys.executable, "-c", _HANG_PASS, str(self.pids)]
        return [sys.executable, "-c", _CLEAN_PASS, str(self.frame),
                str(self.shots_dir / "screenshot_000000.png")]

    def _alive(self, pid):
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return False
        return True

    def test_hanging_extra_pass_is_a_named_timeout_row_and_its_tree_is_gone(self):
        args = _rv.argparse.Namespace(
            no_build=True, warmup=None, timeout=60, demo_arg=[],
            update_references=False, force=True)
        out, err = io.StringIO(), io.StringIO()
        start = time.monotonic()
        with patch.object(_rv.verify_common, "platform_launch_argv",
                          side_effect=self._launch_argv), \
                patch.object(_rv, "_pass_backstop_seconds", return_value=self.BACKSTOP), \
                patch.dict(os.environ, {"IR_RUN_KILL_GRACE": "1"}), \
                patch.object(_rv.verify_common, "find_exe", return_value=self.exe), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                patch.object(_rv.verify_common, "require_fresh_builds"), \
                redirect_stdout(out), redirect_stderr(err):
            tally = _rv._verify_one(
                args=args, worktree=self.worktree, build_dir=self.worktree / "build",
                backend="linux-debug", target="IRFake", demo_dir=self.demo_dir)
        elapsed = time.monotonic() - start

        self.assertLess(elapsed, self.BOUND)
        rows = {r["label"]: r for r in tally["rows"]}
        self.assertEqual(rows["glitch_standard_off"]["kind"], "timeout")
        self.assertIn("render-verify backstop", rows["glitch_standard_off"]["reason"])
        self.assertNotEqual(tally["rc"], 0)
        self.assertFalse(tally["recordable"])
        self.assertEqual((tally["checked"], tally["timed_out"]), (1, 1))
        self.assertIn("outlived its 2s post-grant backstop", err.getvalue())
        self.assertIn("(default) ir-run: queued on the gpu lock", out.getvalue(),
                      "a lock wait is visible while the pass runs")
        self.assertNotIn("demo log line", out.getvalue(),
                         "the demo's own log stays captured")

        pids = self._recorded_pids()
        self.assertEqual(len(pids), 2, "the hanging pass recorded itself and its child")
        deadline = time.monotonic() + 5
        while any(self._alive(p) for p in pids) and time.monotonic() < deadline:
            time.sleep(0.1)
        self.assertEqual([p for p in pids if self._alive(p)], [],
                         "the pass's whole process tree is gone, grandchild included")


@unittest.skipIf(os.name == "nt", "process-group backstop is POSIX; Windows uses taskkill /T")
class GrantAnchoredBackstop(unittest.TestCase):
    """A legitimate pre-grant wait does not spend the executable backstop."""

    def test_wait_beyond_backstop_then_grant_still_arms_and_kills(self):
        script = """
import signal, time
signal.signal(signal.SIGTERM, signal.SIG_IGN)
print("ir-run: queued on the gpu lock", flush=True)
print("demo: run clock started", flush=True)
time.sleep(2)
print("ir-run: gpu lock granted after 2s; run clock started", flush=True)
while True:
    time.sleep(1)
"""
        started = time.monotonic()
        with patch.dict(os.environ, {"IR_RUN_KILL_GRACE": "1"}), \
                redirect_stdout(io.StringIO()):
            returncode, output, fired = _rv._run_pass_process(
                [sys.executable, "-c", script], cwd=Path.cwd(),
                backstop=1, pass_label="delayed-grant")
        elapsed = time.monotonic() - started
        self.assertTrue(fired)
        self.assertLess(returncode, 0)
        self.assertGreaterEqual(elapsed, 3)
        self.assertIn("lock granted after 2s; run clock started", output)

    def test_detached_descendant_holding_stdout_does_not_block_cleanup(self):
        with tempfile.TemporaryDirectory() as tmp:
            pid_path = Path(tmp) / "descendant.pid"
            script = """
import subprocess, sys
child = subprocess.Popen(
    [sys.executable, "-c", "import time; time.sleep(300)"],
    start_new_session=True)
open(sys.argv[1], "w").write(str(child.pid))
print("parent exited", flush=True)
"""
            started = time.monotonic()
            try:
                with patch.dict(os.environ, {"IR_RUN_KILL_GRACE": "1"}), \
                        redirect_stdout(io.StringIO()):
                    returncode, output, fired = _rv._run_pass_process(
                        [sys.executable, "-c", script, str(pid_path)],
                        cwd=Path(tmp), backstop=10, pass_label="held-pipe")
                elapsed = time.monotonic() - started
                self.assertFalse(fired)
                self.assertEqual(returncode, 0)
                self.assertIn("parent exited", output)
                self.assertLess(elapsed, 4)
            finally:
                if pid_path.exists():
                    try:
                        os.killpg(int(pid_path.read_text()), signal.SIGKILL)
                    except ProcessLookupError:
                        pass


class ExtraPassSkipPredicate(unittest.TestCase):
    """An extra pass with no backend pixel references still runs when a gated
    shot carries a ``structural`` entry; without one it is skipped
    wholesale, with no capture invoked."""

    setUp = HostClosedRetry.setUp
    tearDown = HostClosedRetry.tearDown
    _manifest = HostClosedRetry._manifest
    _run = HostClosedRetry._run
    CLEAN_OUT = HostClosedRetry.CLEAN_OUT

    GATE = {"metric": "shadow", "min_largest_frac": 0.8, "max_components": 6}

    def _extra_pass_manifest(self, *, structural):
        # `a` is the default pass (reference committed); both extra passes'
        # pixel shots have no linux-debug reference.
        extra = {"name": "gated", "demo_args": ["--only", "gated"],
                 "shots": ["g"]}
        if structural:
            extra["structural"] = {"g": [self.GATE]}
        self._manifest(extra_runs=[extra])

    def test_structural_gate_runs_pass_without_pixel_reference(self):
        self._extra_pass_manifest(structural=True)
        tally, out, _ = self._run([(0, self.CLEAN_OUT, BLACK),
                                   (0, self.CLEAN_OUT, MAGENTA)])
        self.assertEqual(len(self.calls), 2, "the extra pass ran its capture")
        self.assertRegex(out, r"gated:g\s+SKIP")
        self.assertRegex(out, r"gated:g:shadow\s+PASS")
        self.assertEqual(tally["rc"], 0)

    def test_pass_without_structural_entry_or_reference_is_skipped(self):
        self._extra_pass_manifest(structural=False)
        tally, out, _ = self._run([(0, self.CLEAN_OUT, BLACK)])
        self.assertEqual(len(self.calls), 1, "no capture for the skipped pass")
        self.assertIn("extra run 'gated' skipped", out)
        self.assertRegex(out, r"gated:g\s+SKIP")
        self.assertEqual(tally["rc"], 0)

    def test_selected_pass_without_reference_fails_before_capture(self):
        self._extra_pass_manifest(structural=False)
        tally, out, _ = self._run([], extra_run="gated")
        self.assertEqual(self.calls, [])
        self.assertIn("extra run 'gated' skipped", out)
        self.assertEqual((tally["rc"], tally["skipped"]), (2, 1))


class SweepSummary(unittest.TestCase):
    def _summary(self, results):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            _print_sweep_summary(results)
        return out.getvalue(), err.getvalue()

    def _row(self, target, demo, rc, checked, failed=0, skipped=0, error=None):
        r = {"target": target, "demo": demo, "rc": rc, "checked": checked,
             "failed": failed, "skipped": skipped}
        if error:
            r["error"] = error
        return r

    def test_total_sums_every_demo(self):
        out, err = self._summary([
            self._row("IRShapeDebug", "shape_debug", 0, 24),
            self._row("IRLightingSdfBlocker", "lighting", 1, 5, failed=4),
        ])
        self.assertIn("total: 29 checks across 2 demos, 4 FAIL", out)
        self.assertEqual(err, "")

    def test_a_demo_that_produced_no_checks_reads_as_error(self):
        # A demo contributing zero must not look like a demo that simply had
        # less to check. It is named on
        # stderr AND its row says ERROR, so a smaller total can't pass as a
        # complete sweep.
        out, err = self._summary([
            self._row("IRShapeDebug", "shape_debug", 0, 24),
            self._row("IRLightingSdfBlocker", "lighting", 1, 0,
                      error="demo dir not found"),
        ])
        self.assertIn("ERROR (demo dir not found)", out)
        self.assertIn("produced NO checks", err)
        self.assertIn("IRLightingSdfBlocker", err)

    def test_clean_sweep_says_nothing_on_stderr(self):
        out, err = self._summary([
            self._row("IRShapeDebug", "shape_debug", 0, 24),
            self._row("IRFogDemo", "fog_demo", 0, 15),
        ])
        self.assertIn("total: 39 checks across 2 demos, 0 FAIL", out)
        self.assertEqual(err, "")

    def test_timed_out_pass_is_named_and_counted_not_an_error(self):
        timed = self._row("IRShapeDebug", "shape_debug", 1, 23)
        timed["timed_out"] = 1
        out, err = self._summary([timed, self._row("IRFogDemo", "fog_demo", 0, 15)])
        self.assertRegex(out, r"IRShapeDebug .* TIMEOUT \(1 pass\(es\) timed out\)")
        self.assertIn("total: 38 checks across 2 demos, 0 FAIL, 0 skipped, "
                      "1 pass(es) TIMEOUT", out)
        self.assertIn("had a capture pass time out: IRShapeDebug", err)
        self.assertNotIn("produced NO checks", err)

    def test_lock_failed_pass_is_named_and_counted_not_an_error(self):
        locked = self._row("IRShapeDebug", "shape_debug", 1, 0)
        locked["lock_failed"] = 1
        with patch.dict(os.environ, {"IR_QUEUE_TIMEOUT": "600"}):
            out, err = self._summary([locked, self._row("IRFogDemo", "fog_demo", 0, 15)])
        self.assertRegex(out, r"IRShapeDebug .* LOCK-FAILED \(1 pass\(es\) never got "
                              r"the gpu lock\)")
        self.assertIn("total: 15 checks across 2 demos, 0 FAIL, 0 skipped, "
                      "1 pass(es) LOCK-FAILED", out)
        self.assertIn("within the 600s queue bound (RESULT=LOCK-FAILED): IRShapeDebug", err)
        self.assertNotIn("produced NO checks", err)

    def test_out_of_scope_row_is_its_own_verdict(self):
        oos = self._row("IRLauncher", "launcher", 0, 0)
        oos["out_of_scope"] = "windows-debug"
        out, err = self._summary([self._row("IRShapeDebug", "shape_debug", 0, 24), oos])
        self.assertRegex(out, r"IRLauncher .* OUT-OF-SCOPE \(windows-debug not declared\)")
        self.assertNotRegex(out, r"IRLauncher .* PASS")
        self.assertIn("total: 24 checks across 2 demos, 0 FAIL, 0 skipped, "
                      "1 out of scope", out)
        self.assertIn("1 demo(s) OUT-OF-SCOPE on windows-debug: IRLauncher", out)
        self.assertEqual(err, "")


class ParseSweepBackends(unittest.TestCase):
    def test_absent_key_is_none(self):
        self.assertIsNone(_rv._parse_sweep_backends({}))

    def test_valid_scope_round_trips(self):
        self.assertEqual(
            _rv._parse_sweep_backends({"sweep_backends": ["macos-debug", "windows-debug"]}),
            ("macos-debug", "windows-debug"))

    def test_rejects_malformed_scope(self):
        bad = [
            "macos-debug",                      # not a list
            [],                                 # empty: would opt out everywhere
            [None],                             # non-string entry
            ["macos-debug", "macos-debug"],     # duplicate
            ["macos"],                          # API family, not a preset
            ["freebsd-debug"],                  # unknown preset
        ]
        for value in bad:
            with self.subTest(value=value), self.assertRaises(SystemExit):
                _rv._parse_sweep_backends({"sweep_backends": value})

    def test_unknown_host_preset_excludes_nothing(self):
        manifest = {"sweep_backends": ["macos-debug"]}
        self.assertTrue(_rv._sweep_excludes(manifest, "windows-debug"))
        self.assertFalse(_rv._sweep_excludes(manifest, "macos-debug"))
        self.assertFalse(_rv._sweep_excludes(manifest, "freebsd-debug"))
        self.assertFalse(_rv._sweep_excludes({}, "windows-debug"))


class ExtraRunCli(unittest.TestCase):
    def test_incompatible_options_fail_before_worktree_detection(self):
        cases = (
            ["--all"],
            ["--demo-arg=--fixture"],
            ["--update-references"],
            ["--record-control"],
            ["--against-control"],
        )
        for option in cases:
            with self.subTest(option=option), self.assertRaisesRegex(
                    SystemExit, "--extra-run cannot be combined"):
                _rv.main(["--extra-run", "compare", *option])


class SweepScope(unittest.TestCase):
    """``main()`` end to end over a synthetic tree: real ``_verify_one``,
    real comparator, a fake ``fleet-run`` that writes one black frame."""

    CLEAN_OUT = "ir-run: RESULT=CLEAN exe=IRFake exit=0\n"

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.worktree = Path(self._tmp.name)
        self.exes: dict[str, Path] = {}
        self.run_targets: list[str] = []

    def tearDown(self):
        self._tmp.cleanup()

    def _demo(self, name, target, *, refs_for=(), **manifest):
        demo = self.worktree / "creations" / "demos" / name
        refs = demo / "test" / "references"
        refs.mkdir(parents=True)
        (refs / "manifest.json").write_text(json.dumps(
            {"demo": name, "target": target, "shots": ["a"], **manifest}))
        for preset in refs_for:
            (refs / preset).mkdir()
            _write(refs / preset / "a.png", 16, 16, lambda x, y: BLACK)
        exe = self.worktree / "build" / name / target
        exe.parent.mkdir(parents=True)
        exe.touch()
        self.exes[target] = exe
        return refs

    def _main(self, backend, *argv):
        def fake_pass(cmd, **_kw):
            joined = " ".join(cmd)
            target = next(t for t in self.exes if f" {t} " in joined)
            self.run_targets.append(target)
            shots = self.exes[target].parent / "save_files" / "screenshots"
            _write(shots / "screenshot_000000.png", 16, 16, lambda x, y: BLACK)
            return 0, self.CLEAN_OUT, False

        out, err = io.StringIO(), io.StringIO()
        with patch.object(_rv, "_run_pass_process", side_effect=fake_pass), \
                patch.object(_rv.verify_common, "detect_worktree_root",
                             return_value=self.worktree), \
                patch.object(_rv.verify_common, "detect_backend", return_value=backend), \
                patch.object(_rv.verify_common, "find_exe",
                             side_effect=lambda _b, target, _d: self.exes[target]), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                patch.object(_rv.verify_common, "require_fresh_builds"), \
                patch.object(_rv, "_verify_one", wraps=_rv._verify_one) as verify, \
                patch.object(_rv, "_compare_shot", wraps=_rv._compare_shot) as compare, \
                redirect_stdout(out), redirect_stderr(err):
            rc = _rv.main(["--no-build", *argv])
        self.verified = [c.kwargs["target"] for c in verify.call_args_list]
        self.compares = compare.call_count
        return rc, out.getvalue(), err.getvalue()

    def test_declared_preset_without_references_still_errors(self):
        self._demo("owned", "IROwned", refs_for=["windows-debug"],
                   sweep_backends=["windows-debug"])
        self._demo("missing", "IRMissing", refs_for=["macos-debug"],
                   sweep_backends=["macos-debug", "windows-debug"])
        rc, out, err = self._main("windows-debug", "--all")
        self.assertEqual(rc, 1)
        self.assertRegex(out, r"IRMissing .* ERROR \(exit 2\)")
        self.assertIn("produced NO checks: IRMissing", err)
        self.assertNotIn("OUT-OF-SCOPE", out)

    def test_omitted_scope_keeps_the_target_in_scope(self):
        self._demo("legacy", "IRLegacy", refs_for=["macos-debug"])
        rc, out, err = self._main("windows-debug", "--all")
        self.assertEqual(rc, 1)
        self.assertIn("produced NO checks: IRLegacy", err)

    def test_deleting_an_in_scope_reference_set_fails_the_sweep(self):
        refs = self._demo("owned", "IROwned", refs_for=["windows-debug"],
                          sweep_backends=["windows-debug"])
        rc, out, _ = self._main("windows-debug", "--all")
        self.assertEqual(rc, 0)
        self.assertIn("total: 1 checks across 1 demos, 0 FAIL", out)
        shutil.rmtree(refs / "windows-debug")
        rc, out, err = self._main("windows-debug", "--all")
        self.assertEqual(rc, 1)
        self.assertRegex(out, r"IROwned .* ERROR")
        self.assertIn("produced NO checks: IROwned", err)

    def test_excluded_target_is_out_of_scope_and_never_executes(self):
        self._demo("owned", "IROwned", refs_for=["windows-debug"],
                   sweep_backends=["macos-debug", "windows-debug"])
        self._demo("mac_only", "IRMacOnly", refs_for=["macos-debug"],
                   sweep_backends=["macos-debug"])
        rc, out, err = self._main("windows-debug", "--all")
        self.assertEqual(rc, 0)
        self.assertEqual(out.count("OUT-OF-SCOPE (windows-debug not declared)"), 1)
        self.assertRegex(out, r"IRMacOnly .* OUT-OF-SCOPE \(windows-debug not declared\)")
        self.assertIn("1 checks across 2 demos, 0 FAIL, 0 skipped, 1 out of scope", out)
        self.assertIn("OUT-OF-SCOPE on windows-debug: IRMacOnly", out)
        self.assertEqual(err, "")
        self.assertEqual(self.verified, ["IROwned"])
        self.assertEqual(self.run_targets, ["IROwned"])
        self.assertEqual(self.compares, 1, "only the in-scope target is compared")

    def test_sweep_update_references_never_blesses_an_excluded_target(self):
        refs = self._demo("mac_only", "IRMacOnly", refs_for=["macos-debug"],
                          sweep_backends=["macos-debug"])
        rc, _, _ = self._main("windows-debug", "--all", "--update-references", "--force")
        self.assertEqual(rc, 0)
        self.assertEqual((self.verified, self.run_targets), ([], []))
        self.assertFalse((refs / "windows-debug").exists())

    def test_unknown_host_preset_keeps_every_target_in_scope(self):
        self._demo("mac_only", "IRMacOnly", refs_for=["macos-debug"],
                   sweep_backends=["macos-debug"])
        rc, out, err = self._main("freebsd-debug", "--all")
        self.assertEqual(rc, 1)
        self.assertNotIn("OUT-OF-SCOPE", out)
        self.assertIn("produced NO checks: IRMacOnly", err)

    def test_malformed_scope_errors_instead_of_shrinking_coverage(self):
        self._demo("typo", "IRTypo", refs_for=["windows-debug"], sweep_backends=[])
        rc, out, err = self._main("windows-debug", "--all")
        self.assertEqual(rc, 1)
        self.assertRegex(out, r"IRTypo .* ERROR \(manifest 'sweep_backends'")
        self.assertEqual(self.run_targets, [])

    def test_direct_target_run_ignores_the_scope(self):
        refs = self._demo("mac_only", "IRMacOnly", refs_for=["macos-debug"],
                          sweep_backends=["macos-debug"])
        rc, _, err = self._main("windows-debug", "--target", "IRMacOnly")
        self.assertEqual(rc, 2)
        self.assertIn("no references found for backend 'windows-debug'", err)
        rc, _, _ = self._main("windows-debug", "--target", "IRMacOnly",
                              "--update-references", "--force")
        self.assertEqual(rc, 0)
        self.assertTrue((refs / "windows-debug" / "a.png").is_file())
        self.assertEqual(self.run_targets, ["IRMacOnly", "IRMacOnly"])


if __name__ == "__main__":
    unittest.main()
