"""render-verify's stale-build refusal and its passing-but-different summary.

Drives ``main()`` over a synthetic source tree and build tree. The launch is
replaced by a stub that writes the screenshots, so nothing is built or run.
"""

import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(_SCRIPTS), str(_SCRIPTS / "tests")]

from build_tree_fixture import NEWER_NS, OLDER_NS, BuildTree  # noqa: E402

_loader = importlib.machinery.SourceFileLoader(
    "render_verify_fresh_subject", str(_SCRIPTS / "render-verify.py"))
_spec = importlib.util.spec_from_loader(_loader.name, _loader)
_rv = importlib.util.module_from_spec(_spec)
sys.modules[_loader.name] = _rv
_loader.exec_module(_rv)

BACKEND = "macos-debug"
MAIN, EXTRA = "IRFakeMain", "IRFakeExtra"
IDENTICAL = {"pass": True, "match_pct": 100.0, "max_delta": 0, "psnr_db": "inf"}
WITHIN = {"pass": True, "match_pct": 100.0, "max_delta": 1, "psnr_db": 90.0}
FAILED = {"pass": False, "match_pct": 90.0, "max_delta": 9, "psnr_db": 20.0,
          "reason": "mismatch"}


class RenderFixture(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.head = Path(self.temp.name) / "head"
        self.commands = []

    def demo(self, name, target, *, shots, references=(), **manifest):
        refs = self.head / "creations/demos" / name / "test/references"
        (refs / BACKEND).mkdir(parents=True)
        (refs / "manifest.json").write_text(json.dumps(
            {"demo": name, "target": target, "shots": shots, **manifest}))
        for reference in references:
            path = refs / BACKEND / f"{reference}.png"
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(b"reference")
        return refs / BACKEND

    def drive(self, *argv, results=None, frames=1):
        def fake_pass(command, **_kwargs):
            self.commands.append(command)
            build = Path(command[command.index("--build-dir") + 1])
            target = next(t for t in (MAIN, EXTRA, "IRFakeOther") if t in command)
            exe = next(p for p in build.rglob(target) if p.is_file())
            shots = exe.parent / "save_files/screenshots"
            for index in range(frames):
                (shots / f"screenshot_{index:06d}.png").write_bytes(b"capture")
            (shots / "screenshot_000001_a__crop_eye.png").write_bytes(b"crop")
            return 0, f"ir-run: RESULT=CLEAN exe={target} exit=0\n", False

        def compare(_actual, reference, _thresholds, _diff):
            return dict((results or {}).get(reference.stem, IDENTICAL))

        out, err = io.StringIO(), io.StringIO()
        environ = {k: v for k, v in os.environ.items() if k != "IRREDEN_BUILD_DIR"}
        with patch.dict(os.environ, environ, clear=True), \
                patch.object(_rv, "_run_pass_process", side_effect=fake_pass), \
                patch.object(_rv, "_compare_shot", side_effect=compare), \
                patch.object(_rv, "_export_queue_bound", return_value=1), \
                patch.object(_rv.verify_common, "platform_launch_argv", new=lambda cmd: cmd), \
                patch.object(_rv.verify_common, "detect_worktree_root",
                             return_value=self.head), \
                patch.object(_rv.verify_common, "detect_backend", return_value=BACKEND), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                redirect_stdout(out), redirect_stderr(err):
            rc = _rv.main(["--no-build", *argv])
        return rc, out.getvalue()


class StaleBuildTest(RenderFixture):
    def assert_refused(self, *argv, mentions):
        with self.assertRaises(SystemExit) as raised:
            self.drive(*argv)
        message = str(raised.exception.code)
        self.assertIn("STALE-BUILD", message)
        for text in mentions:
            self.assertIn(text, message)
        self.assertEqual(self.commands, [])

    def test_parent_build_is_checked_against_the_parent_tree(self):
        parent = Path(self.temp.name) / "parent"
        tree = BuildTree(parent, {MAIN: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        newer = self.head / "engine/render/newer.cpp"
        newer.parent.mkdir(parents=True)
        newer.write_text("head\n")
        os.utime(newer, ns=(NEWER_NS, NEWER_NS))
        argv = ("--target", MAIN, "--build-dir", str(tree.build))

        self.assertEqual(self.drive(*argv)[0], 0)
        self.commands.clear()
        tree.write("engine/render/newer.cpp", NEWER_NS)
        self.assert_refused(*argv, mentions=(
            str(parent / "engine/render/newer.cpp"),
            f"IRREDEN_BUILD_DIR={tree.build.resolve()} "))

    def test_parent_build_is_checked_for_assets_staged_from_outside_the_creation(self):
        parent = Path(self.temp.name) / "parent"
        tree = BuildTree(parent, {MAIN: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        asset = tree.write("assets/demos/fake/sprite.png")
        tree.stage(MAIN, asset.parent)
        argv = ("--target", MAIN, "--build-dir", str(tree.build))

        self.assertEqual(self.drive(*argv)[0], 0)
        self.commands.clear()
        tree.write("assets/demos/fake/sprite.png", NEWER_NS)
        self.assert_refused(*argv, mentions=(str(asset),))

    def test_links_in_a_staged_directory_are_followed_once(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        staged = tree.write("assets/pack/a.txt").parent
        scene = tree.write("elsewhere/deep/scene.txt")
        output = tree.build / "generated"
        output.mkdir()
        (output / "new.txt").write_text("built\n")
        links = {"linked": scene.parent.parent, "loop": staged,
                 "output": output, "output.txt": output / "new.txt"}
        try:
            for name, to in links.items():
                (staged / name).symlink_to(to, target_is_directory=to.is_dir())
                os.utime(staged / name, ns=(OLDER_NS, OLDER_NS), follow_symlinks=False)
        except (OSError, NotImplementedError) as error:
            self.skipTest(f"no dated links on this host: {error}")
        for directory in (staged, scene.parent.parent, scene.parent):
            os.utime(directory, ns=(OLDER_NS, OLDER_NS))
        tree.stage(MAIN, staged)

        self.assertEqual(self.drive("--target", MAIN)[0], 0)
        self.commands.clear()
        tree.write("elsewhere/deep/scene.txt", NEWER_NS)
        self.assert_refused("--target", MAIN, mentions=(
            str(staged / "linked/deep/scene.txt"),))
        tree.write("elsewhere/deep/scene.txt")
        os.utime(staged / "linked", ns=(NEWER_NS, NEWER_NS), follow_symlinks=False)
        self.assert_refused("--target", MAIN, mentions=(str(staged / "linked"),))

    def test_build_tree_that_does_not_say_what_it_stages_is_refused(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        (tree.build / "CMakeFiles" / "TargetDirectories.txt").unlink()
        self.assert_refused("--target", MAIN, mentions=("names the files it stages",))

    def test_stale_extra_target_blocks_every_reference_write(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake",
                                     EXTRA: "creations/demos/fake"})
        refs = self.demo("fake", MAIN, shots=["a"], references=["a", f"{EXTRA}/b"],
                         extra_runs=[{"name": "extra", "target": EXTRA, "demo_args": [],
                                      "shots": ["b"]}])
        update = ("--target", MAIN, "--update-references", "--force")
        tree.record(EXTRA).unlink()
        self.assert_refused(*update, mentions=(EXTRA, "no completed build"))
        self.assertEqual({p.read_bytes() for p in refs.rglob("*.png")}, {b"reference"})

        tree.complete_build(EXTRA)
        self.assertEqual(self.drive(*update)[0], 0)
        self.assertEqual({p.read_bytes() for p in refs.rglob("*.png")}, {b"capture"})

    def test_only_the_selected_extra_target_must_be_current(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake",
                                     EXTRA: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a", f"{EXTRA}/b"],
                  extra_runs=[{"name": "extra", "target": EXTRA, "demo_args": [],
                               "shots": ["b"]}])
        tree.record(MAIN).unlink()
        self.assertEqual(self.drive("--target", MAIN, "--extra-run", "extra")[0], 0)

    def test_packaged_copy_is_not_the_graded_executable(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake"})
        packaged = tree.build / "package" / MAIN / MAIN
        packaged.parent.mkdir(parents=True)
        shutil.copy2(tree.exe(MAIN), packaged)
        self.assertEqual(_rv.verify_common.find_exe(tree.build, MAIN, "absent"),
                         tree.exe(MAIN))


class DifferenceSummaryTest(RenderFixture):
    SHOTS = ["same", "a", "bad", "oracle"]

    def setUp(self):
        super().setUp()
        BuildTree(self.head, {MAIN: "creations/demos/fake", EXTRA: "creations/demos/fake",
                              "IRFakeOther": "creations/demos/other"})
        self.demo("fake", MAIN, shots=self.SHOTS,
                  references=["same", "a", "bad", "a__crop_eye", f"{EXTRA}/b"],
                  crops={"a": ["eye"]}, structural_only=["oracle"],
                  structural={"oracle": [{"metric": "hole_ratio"}]},
                  extra_runs=[{"name": "extra", "demo_args": [], "shots": ["pending"]},
                              {"name": "again", "demo_args": [], "shots": ["same", "new"]},
                              {"name": "alternate", "target": EXTRA, "demo_args": [],
                               "shots": ["b"]}])
        self.demo("other", "IRFakeOther", shots=["only"], references=["only"])

    def drive(self, *argv, **options):
        gate = {"pass": True, "metric": "hole_ratio", "max_delta": 5, "reason": "ok"}
        with patch.object(_rv, "_run_structural_metric", return_value=gate):
            return super().drive(*argv, frames=len(self.SHOTS), **options)

    @staticmethod
    def listed(out):
        return [line.strip() for line in out.splitlines() if line.startswith("  ~ ")]

    def test_one_differing_pass_is_counted_and_named_on_request(self):
        results = {"a": WITHIN, "bad": FAILED}
        rc, out = self.drive("--target", MAIN, results=results)
        self.assertEqual(rc, 1)
        self.assertIn("1 passing image comparison(s) differ", out)
        self.assertEqual(self.listed(out), [])
        rc, out = self.drive("--target", MAIN, "--list-differences", results=results)
        self.assertEqual(rc, 1)
        self.assertEqual(self.listed(out), [f"~ {MAIN} default:a: match=100.0% max_delta=1"])

    def test_crops_and_extra_passes_are_named_with_their_pass(self):
        rc, out = self.drive("--target", MAIN, "--list-differences",
                             results={"a__crop_eye": WITHIN, "same": WITHIN, "b": WITHIN})
        self.assertEqual(rc, 0)
        self.assertEqual([line.split(": match")[0] for line in self.listed(out)],
                         [f"~ {MAIN} default:same", f"~ {MAIN} default:a:eye",
                          f"~ {MAIN} again:same", f"~ {EXTRA} alternate:b"])

    def test_sweep_totals_the_differing_passes_of_every_demo(self):
        self.head.joinpath("creations/demos/other/test/references", BACKEND,
                           "only.png").write_bytes(b"reference")
        with patch.object(_rv, "_slice_capture", side_effect=lambda shots, _o, n, _l: shots[:n]), \
                patch.object(_rv, "_collect_shots", side_effect=lambda d, n: sorted(
                    p for p in d.glob("screenshot_*.png") if "crop" not in p.name)[:n]):
            rc, out = self.drive("--all", results={"a": WITHIN, "only": WITHIN})
        self.assertEqual(rc, 0, out)
        self.assertRegex(out, r"total: .*, 2 passing but not identical")


if __name__ == "__main__":
    unittest.main()
