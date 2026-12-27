"""Tests for pipeline-verify.py's listing parser and comparator.

The fixtures plant the three regressions the validator exists to catch: a
swapped pair and a dropped stage (both FAIL), and a moved create rank
(CREATE-ORDER, with the move printed). An id shift that moves no rank must
stay IDENTICAL. ``RecordedListingTest`` drives ``--record`` and a graded run
with the launch replaced. No build, no launch.

Positive control: with ``compare_listings`` reduced to comparing the name
lists only, the CREATE-ORDER tests fail; with it comparing raw ids instead of
ranks, the id-shift test fails.
"""
import importlib.machinery
import importlib.util
import io
import itertools
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(_SCRIPTS), str(_SCRIPTS / "tests")]

from build_tree_fixture import NEWER_NS, BuildTree  # noqa: E402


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


class RecordedListingTest(unittest.TestCase):
    TARGET = "IRPipelineDebug"
    OTHER = RECORDED.replace(" LodUpdate#0", "")

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.tree = self.build_tree()

    def build_tree(self, build=None):
        return BuildTree(self.root, {self.TARGET: "creations/demos/pipeline_debug"}, build)

    def drive(self, *argv, output=RECORDED, env=None, no_build=True, on_launch=None):
        def launch(*_args, **_kwargs):
            if on_launch:
                on_launch(self.launcher.call_count - 1)
            return 0, output

        out = io.StringIO()
        environ = {k: v for k, v in os.environ.items() if k != "IRREDEN_BUILD_DIR"}
        with patch.dict(os.environ, environ | (env or {}), clear=True), \
                patch.object(_pv.verify_common, "detect_worktree_root",
                             return_value=self.root), \
                patch.object(_pv.verify_common, "run") as self.builder, \
                patch.object(_pv.verify_common, "run_capture",
                             side_effect=launch) as self.launcher, \
                redirect_stdout(out), redirect_stderr(out):
            rc = _pv.main(["--target", self.TARGET, *["--no-build"] * no_build, *argv])
        return rc, out.getvalue()

    @staticmethod
    def demo_args(*values):
        return [f"--demo-arg={value}" for value in values]

    def test_each_demo_arg_sequence_has_its_own_recording(self):
        for config in ("capture", "interactive"):
            with self.subTest(config=config):
                select = ("--config", config)
                a = (*select, *self.demo_args("--a"))
                b = (*select, *self.demo_args("--b"))
                self.assertEqual(self.drive("--record", *a)[0], 0)
                rc, out = self.drive(*b)
                self.assertEqual(rc, 2, out)
                self.assertIn("no recorded listing", out)
                self.assertEqual(self.launcher.call_count, 0)
                self.assertEqual(self.drive("--record", *b, output=self.OTHER)[0], 0)
                self.assertEqual(self.drive(*a)[0], 0)
                self.assertEqual(self.drive(*b, output=self.OTHER)[0], 0)
                self.assertEqual(self.drive(*a, output=self.OTHER)[0], 1)

    def test_order_repeats_and_boundaries_select_different_recordings(self):
        sequences = [("--a", "--b"), ("--b", "--a"), ("--a", "--a", "--b"), ("--a --b",),
                     ("--a", "", "--b"), ("--a",), ()]
        paths = {_pv.listing_path(self.root, self.TARGET, config, list(sequence))
                 for sequence in sequences for config in _pv.CONFIGS}
        self.assertEqual(len(paths), len(sequences) * len(_pv.CONFIGS))
        for path in paths:
            self.assertRegex(path.name, r"\A[a-z0-9.-]+\Z")

    def test_run_without_demo_args_uses_the_bare_configuration_name(self):
        self.assertEqual(self.drive("--record")[0], 0)
        listings = self.tree.build / "pipeline-listings" / self.TARGET
        self.assertEqual(sorted(p.name for p in listings.iterdir()),
                         ["capture.txt", "interactive.txt"])
        self.assertEqual(self.drive()[0], 0)
        self.assertEqual(self.drive(*self.demo_args("--a"))[0], 2)

    def test_stale_build_is_neither_recorded_nor_graded(self):
        self.drive("--record")
        listings = self.tree.build / "pipeline-listings" / self.TARGET
        before = {p.name: p.read_text() for p in listings.iterdir()}
        self.tree.write("engine/system/changed.cpp", NEWER_NS)
        for argv in (("--record",), ()):
            with self.subTest(argv=argv):
                rc, out = self.drive(*argv, output=self.OTHER)
                self.assertEqual(rc, 2)
                self.assertIn("STALE-BUILD", out)
                self.assertIn("engine/system/changed.cpp", out)
                self.assertEqual(self.launcher.call_count, 0)
        self.assertEqual({p.name: p.read_text() for p in listings.iterdir()}, before)

    def test_a_build_during_the_run_is_neither_recorded_nor_graded(self):
        self.assertEqual(self.drive("--record")[0], 0)
        listings = self.tree.build / "pipeline-listings" / self.TARGET
        recorded = {name: (listings / f"{name}.txt").read_text() for name in _pv.CONFIGS}
        builds = {"failed": self.tree.start_build,
                  "succeeded": lambda: self.tree.complete_build(self.TARGET)}
        for argv, outcome, during in itertools.product(
                ((), ("--record",)), builds, range(len(_pv.CONFIGS))):
            with self.subTest(argv=argv, build=outcome, during=during):
                for name, text in recorded.items():
                    (listings / f"{name}.txt").write_text(text)
                self.tree.complete_build(self.TARGET)
                rc, out = self.drive(
                    *argv, output=self.OTHER,
                    on_launch=lambda index, during=during, outcome=outcome: (
                        builds[outcome]() if index == during else None))
                self.assertEqual(rc, 2, out)
                self.assertIn("another build of the directory started", out)
                self.assertEqual(self.launcher.call_count, during + 1)
                self.assertNotIn("VERDICT", out)
                rewritten = [name for name, text in recorded.items()
                             if (listings / f"{name}.txt").read_text() != text]
                self.assertEqual(rewritten, list(_pv.CONFIGS)[:during] if argv else [])

    def test_an_executable_replaced_during_the_check_is_never_launched(self):
        self.assertEqual(self.drive("--record")[0], 0)
        listings = self.tree.build / "pipeline-listings" / self.TARGET
        before = {p.name: p.read_text() for p in listings.iterdir()}
        record_module = _pv.verify_common.ir_build_record
        newest = record_module._newest

        def scan_then_relink(paths):
            result = newest(paths)
            self.tree.relink(self.TARGET, NEWER_NS)
            return result

        for argv in (("--record",), ()):
            with self.subTest(argv=argv):
                self.tree.relink(self.TARGET)
                with patch.object(record_module, "_newest", side_effect=scan_then_relink):
                    rc, out = self.drive(*argv, output=self.OTHER)
                self.assertEqual(rc, 2, out)
                self.assertIn("executable was replaced", out)
                self.assertEqual(self.launcher.call_count, 0)
        self.assertEqual({p.name: p.read_text() for p in listings.iterdir()}, before)

    def test_build_and_launch_are_pinned_to_the_selected_directory(self):
        second = self.root / "second-build"
        self.build_tree(second)
        for name, build, argv, env in (
            ("default", self.tree.build, (), None),
            ("option", second, ("--build-dir", str(second)), None),
            ("environment", second, (), {"IRREDEN_BUILD_DIR": str(second)}),
        ):
            with self.subTest(source=name):
                self.assertEqual(
                    self.drive("--record", *argv, env=env, no_build=False)[0], 0)
                pinned = str(build.resolve())
                self.assertEqual(self.builder.call_args.kwargs["env"]["IRREDEN_BUILD_DIR"],
                                 pinned)
                self.assertEqual(self.builder.call_args.args[0][0],
                                 (_SCRIPTS / "fleet/fleet-build").as_posix())
                for call in self.launcher.call_args_list:
                    self.assertEqual(call.args[0][1:3], ["--build-dir", pinned])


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
