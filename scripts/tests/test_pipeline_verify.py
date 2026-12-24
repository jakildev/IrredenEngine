"""Tests for pipeline-verify.py's listing parser and comparator.

The fixtures plant the three regressions the validator exists to catch: a
swapped pair and a dropped stage (both FAIL), and a moved create rank
(CREATE-ORDER, with the move printed). An id shift that moves no rank must
stay IDENTICAL. No build, no launch: ``--compare`` and the pure functions are
the whole surface under test.

Positive control: with ``compare_listings`` reduced to comparing the name
lists only, the CREATE-ORDER tests fail; with it comparing raw ids instead of
ranks, the id-shift test fails.
"""
import importlib.machinery
import importlib.util
import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(_SCRIPTS))


def _load(mod_name: str, file_name: str):
    loader = importlib.machinery.SourceFileLoader(mod_name, str(_SCRIPTS / file_name))
    spec = importlib.util.spec_from_loader(mod_name, loader)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[mod_name] = mod
    loader.exec_module(mod)
    return mod


_pv = _load("pipeline_verify_subject", "pipeline-verify.py")

RECORDED = """\
[12:00:00.001] [IrredenEngine] [info] Created SystemManager
[12:00:01.002] [IrredenEngine] [info] PIPELINE INPUT: InputKeyMouse#5
[12:00:01.003] [IrredenEngine] [info] PIPELINE UPDATE: LodUpdate#0 PropagateTransform#1 \
UpdateVoxelSetChildren#2 RebuildGridVoxels#3 RebuildGridVoxelsImplicit#4
[12:00:01.004] [IrredenEngine] [info] PIPELINE RENDER: CameraControl#6 LightingToTrixel#7 \
TrixelToFramebuffer#8 FramebufferToScreen#9 GuiCanvasToScreen#10
"""


def _listing(text: str):
    return _pv.parse_listing(text)


def _by_event(results):
    return {r.event: r for r in results}


class ParseListingTest(unittest.TestCase):
    def test_reads_every_event_in_pipeline_order(self):
        listing = _listing(RECORDED)
        self.assertEqual(list(listing), ["INPUT", "UPDATE", "RENDER"])
        self.assertEqual(listing["UPDATE"][0], ("LodUpdate", 0))
        self.assertEqual(listing["RENDER"][-1], ("GuiCanvasToScreen", 10))

    def test_strips_ansi_colour(self):
        listing = _listing("\x1b[32m[info] PIPELINE INPUT: InputKeyMouse#5\x1b[0m\n")
        self.assertEqual(listing, {"INPUT": [("InputKeyMouse", 5)]})

    def test_first_line_per_event_wins(self):
        text = "PIPELINE INPUT: A#1\nPIPELINE INPUT: B#2\n"
        self.assertEqual(_listing(text), {"INPUT": [("A", 1)]})

    def test_empty_pipeline_is_an_event_with_no_stages(self):
        self.assertEqual(_listing("PIPELINE UPDATE:\n"), {"UPDATE": []})

    def test_stored_form_round_trips(self):
        listing = _listing(RECORDED)
        self.assertEqual(_pv.parse_listing(_pv.format_listing(listing)), listing)

    def test_create_rank_is_the_ordinal_not_the_id(self):
        ranks = _pv.create_ranks({"A": [("X", 40), ("Y", 7)], "B": [("Z", 19)]})
        self.assertEqual(ranks, {7: 0, 19: 1, 40: 2})


class CompareListingsTest(unittest.TestCase):
    def test_identical_run_is_identical(self):
        results = _pv.compare_listings(_listing(RECORDED), _listing(RECORDED))
        self.assertEqual({r.verdict for r in results}, {_pv.IDENTICAL})
        self.assertEqual(_pv.overall_verdict(results), _pv.IDENTICAL)

    def test_id_shift_that_moves_no_rank_is_identical(self):
        shifted = "\n".join(
            line.replace("#", "#1") for line in RECORDED.splitlines()
            if "PIPELINE" in line
        )
        results = _pv.compare_listings(_listing(RECORDED), _listing(shifted))
        self.assertEqual(_pv.overall_verdict(results), _pv.IDENTICAL)

    def test_swapped_pair_fails(self):
        swapped = RECORDED.replace(
            "TrixelToFramebuffer#8 FramebufferToScreen#9",
            "FramebufferToScreen#9 TrixelToFramebuffer#8",
        )
        render = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(swapped)))["RENDER"]
        self.assertEqual(render.verdict, _pv.FAIL)
        self.assertIn(
            "first difference at position 2: recorded TrixelToFramebuffer, "
            "current FramebufferToScreen",
            render.details,
        )

    def test_dropped_stage_fails(self):
        dropped = RECORDED.replace(" RebuildGridVoxelsImplicit#4", "")
        update = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(dropped)))["UPDATE"]
        self.assertEqual(update.verdict, _pv.FAIL)
        self.assertIn("dropped: RebuildGridVoxelsImplicit", update.details)
        self.assertIn("length 5 -> 4", update.details)

    def test_added_stage_fails(self):
        added = RECORDED.replace(
            "LightingToTrixel#7", "LightingToTrixel#7 FogToTrixel#11")
        render = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(added)))["RENDER"]
        self.assertEqual(render.verdict, _pv.FAIL)
        self.assertIn("added: FogToTrixel", render.details)

    def test_moved_rank_reports_create_order(self):
        # Same pipeline order, but TrixelToFramebuffer is now created before
        # LightingToTrixel: ids 7 and 8 trade owners.
        moved = RECORDED.replace("LightingToTrixel#7", "LightingToTrixel#X").replace(
            "TrixelToFramebuffer#8", "TrixelToFramebuffer#7").replace(
            "LightingToTrixel#X", "LightingToTrixel#8")
        results = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(moved)))
        render = results["RENDER"]
        self.assertEqual(render.verdict, _pv.CREATE_ORDER)
        self.assertEqual(render.details, [
            "RENDER[1] LightingToTrixel: create rank 7 -> 8",
            "RENDER[2] TrixelToFramebuffer: create rank 8 -> 7",
        ])
        self.assertEqual(results["UPDATE"].verdict, _pv.IDENTICAL)
        self.assertEqual(_pv.overall_verdict(list(results.values())), _pv.CREATE_ORDER)

    def test_vanished_event_fails(self):
        no_input = "\n".join(line for line in RECORDED.splitlines()
                             if "PIPELINE INPUT" not in line)
        results = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(no_input)))
        self.assertEqual(results["INPUT"].verdict, _pv.FAIL)
        self.assertEqual(results["INPUT"].details, ["pipeline absent from the current run"])

    def test_appeared_event_fails(self):
        extra = RECORDED + "PIPELINE START: Boot#11\n"
        results = _by_event(_pv.compare_listings(_listing(RECORDED), _listing(extra)))
        self.assertEqual(results["START"].verdict, _pv.FAIL)

    def test_fail_outranks_create_order(self):
        results = [_pv.EventResult("A", _pv.CREATE_ORDER), _pv.EventResult("B", _pv.FAIL)]
        self.assertEqual(_pv.overall_verdict(results), _pv.FAIL)


class LitCanvasCountTest(unittest.TestCase):
    def test_counts_warning_lines(self):
        text = ("[warning] LIT-CANVAS: LightingToTrixel matched no canvas\n"
                "PIPELINE INPUT: A#1\n")
        self.assertEqual(_pv.lit_canvas_warning_count(text), 1)
        self.assertEqual(_pv.lit_canvas_warning_count(RECORDED), 0)


class LaunchArgvTest(unittest.TestCase):
    def test_build_dir_is_forwarded_only_when_selected(self):
        worktree = Path("/tmp/worktree")
        build_dir = worktree / "second-build"
        for selected, expected in (
            (None, []),
            (build_dir, ["--build-dir", str(build_dir.resolve())]),
        ):
            with self.subTest(selected=selected), patch.object(
                _pv.verify_common, "run_capture", return_value=(0, RECORDED)
            ) as run:
                _pv.run_target(
                    fleet_run="fleet-run",
                    target="IRPipelineDebug",
                    config="interactive",
                    timeout=1,
                    demo_args=[],
                    worktree=worktree,
                    build_dir=selected,
                )
            cmd = run.call_args.args[0]
            self.assertEqual(cmd[1:3] if selected else [], expected)
            if selected is None:
                self.assertNotIn("--build-dir", cmd)


class CompareCliTest(unittest.TestCase):
    def _run(self, recorded: str, current: str) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as td:
            a, b = Path(td) / "recorded.txt", Path(td) / "current.log"
            a.write_text(recorded)
            b.write_text(current)
            out, err = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                rc = _pv.main(["--compare", str(a), str(b)])
        return rc, out.getvalue() + err.getvalue()

    def test_identical_exits_zero(self):
        rc, out = self._run(RECORDED, RECORDED)
        self.assertEqual(rc, 0)
        self.assertIn("IDENTICAL", out)

    def test_fail_exits_one(self):
        rc, out = self._run(RECORDED, RECORDED.replace(" LodUpdate#0", ""))
        self.assertEqual(rc, 1)
        self.assertIn("FAIL", out)

    def test_create_order_exits_three(self):
        moved = RECORDED.replace("LodUpdate#0", "LodUpdate#99")
        rc, out = self._run(RECORDED, moved)
        self.assertEqual(rc, 3)
        self.assertIn("UPDATE[0] LodUpdate: create rank 0 -> 10", out)

    def test_file_without_listing_is_a_usage_error(self):
        rc, out = self._run(RECORDED, "no pipeline here\n")
        self.assertEqual(rc, 2)
        self.assertIn("no PIPELINE lines", out)

    def test_missing_target_is_a_usage_error(self):
        err = io.StringIO()
        with redirect_stderr(err):
            rc = _pv.main([])
        self.assertEqual(rc, 2)
        self.assertIn("--target is required", err.getvalue())


if __name__ == "__main__":
    unittest.main()
