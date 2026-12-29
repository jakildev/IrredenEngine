"""render-verify's stale-build refusal and its passing-but-different summary.

Drives ``main()`` over a synthetic source tree and build tree. The launch is
replaced by a stub that writes the screenshots, so nothing is built or run.
"""

import functools
import importlib.machinery
import importlib.util
import io
import itertools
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

from build_tree_fixture import NEWER_NS, OLDER_NS, START_NS, BuildTree  # noqa: E402

_loader = importlib.machinery.SourceFileLoader(
    "render_verify_fresh_subject", str(_SCRIPTS / "render-verify.py"))
_spec = importlib.util.spec_from_loader(_loader.name, _loader)
_rv = importlib.util.module_from_spec(_spec)
sys.modules[_loader.name] = _rv
_loader.exec_module(_rv)
record_module = _rv.verify_common.ir_build_record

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
        self.head = Path(self.temp.name).resolve() / "head"
        self.commands = []
        self.compared = []
        self.on_launch = lambda index: None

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

    def drive(self, *argv, results=None, frames=1, no_build=True):
        def fake_pass(command, **_kwargs):
            self.commands.append(command)
            build = Path(command[command.index("--build-dir") + 1])
            target = next(t for t in (MAIN, EXTRA, "IRFakeOther") if t in command)
            exe = next(p for p in build.rglob(target) if p.is_file())
            shots = exe.parent / "save_files/screenshots"
            for index in range(frames):
                (shots / f"screenshot_{index:06d}.png").write_bytes(b"capture")
            (shots / "screenshot_000001_a__crop_eye.png").write_bytes(b"crop")
            self.on_launch(len(self.commands) - 1)
            if "--fail" in command:
                return 1, f"refused\nir-run: RESULT=CRASH exe={target} exit=3 signal=none\n", False
            return 0, f"ir-run: RESULT=CLEAN exe={target} exit=0\n", False

        def compare(_actual, reference, _thresholds, _diff):
            self.compared.append(reference.stem)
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
            rc = _rv.main([*["--no-build"] * no_build, *argv])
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
        parent = self.head.with_name("parent")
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
        parent = self.head.with_name("parent")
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
        self.assert_refused("--target", MAIN, mentions=(str(scene),))
        tree.write("elsewhere/deep/scene.txt")
        os.utime(staged / "linked", ns=(NEWER_NS, NEWER_NS), follow_symlinks=False)
        self.assert_refused("--target", MAIN, mentions=(str(staged / "linked"),))

    def test_every_step_from_a_staged_path_to_its_file_counts(self):
        """Sweeps where the link sits, where each step lives, and which step changes.

        A copy opens first -> second -> the file. A changed step outside the
        build tree is refused; one inside it is build output and is not.
        """
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake"})
        rules = next(tree.build.rglob("build.make"))
        listing = tree.build / "CMakeFiles" / "TargetDirectories.txt"
        unstaged = rules.read_text(), listing.read_text()

        def link(path, to):
            path.unlink(missing_ok=True)
            path.symlink_to(to, target_is_directory=to.is_dir())
            os.utime(path, ns=(OLDER_NS, OLDER_NS), follow_symlinks=False)

        def is_current():
            try:
                _rv.verify_common.require_fresh_builds(tree.build.resolve(), [MAIN])
            except SystemExit:
                return False
            return True

        try:
            link(self.head / "probe", self.head)
        except (OSError, NotImplementedError) as error:
            self.skipTest(f"no dated links on this host: {error}")

        places = {"source": self.head / "elsewhere", "build": tree.build / "generated"}
        shapes = ("linked file", "linked directory", "under a linked directory",
                  "file link inside", "directory link inside")
        cases = itertools.product(shapes, places, places, places,
                                  ("first", "second", "file"))
        for number, (shape, second_in, file_in, other_in, change) in enumerate(cases):
            with self.subTest(shape=shape, second=second_in, file=file_in,
                              other=other_in, change=change):
                case = f"case{number}"
                ends = [places[file_in] / case / "one", places[other_in] / case / "two"]
                for end in ends:
                    end.mkdir(parents=True)
                    (end / "scene.txt").write_text(end.name)
                    os.utime(end / "scene.txt", ns=(OLDER_NS, OLDER_NS))
                scene = ends[0] / "scene.txt"
                to_file = shape in ("linked file", "file link inside")
                one, two = (end / "scene.txt" if to_file else end for end in ends)
                second = places[second_in] / case / "second"
                second.parent.mkdir(parents=True, exist_ok=True)
                link(second, one)
                pack = self.head / "assets" / case
                pack.mkdir(parents=True)
                first = pack / "first"
                link(first, second)
                rules.write_text(unstaged[0])
                listing.write_text(unstaged[1])
                tree.stage(MAIN, {"linked file": first, "linked directory": first,
                                  "under a linked directory": first / "scene.txt"}.get(shape, pack))
                self.assertTrue(is_current())

                changed = {"first": first, "second": second, "file": scene}[change]
                if change != "file":
                    link(changed, two)
                    opened = first if to_file else first / "scene.txt"
                    self.assertEqual(opened.read_text(), "two")
                os.utime(changed, ns=(NEWER_NS, NEWER_NS), follow_symlinks=False)
                self.assertEqual(is_current(), changed.is_relative_to(tree.build))

    def test_a_link_that_leads_nowhere_is_still_an_input(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        staged = tree.write("assets/pack/a.txt").parent
        tree.stage(MAIN, staged)
        for name, to in (("missing", "nowhere"), ("itself", "itself")):
            with self.subTest(name):
                path = staged / name
                try:
                    path.symlink_to(to)
                    os.utime(path, ns=(OLDER_NS, OLDER_NS), follow_symlinks=False)
                except (OSError, NotImplementedError) as error:
                    self.skipTest(f"no dated links on this host: {error}")
                self.assertEqual(self.drive("--target", MAIN)[0], 0)
                self.commands.clear()
                os.utime(path, ns=(NEWER_NS, NEWER_NS), follow_symlinks=False)
                self.assert_refused("--target", MAIN, mentions=(str(path),))
                path.unlink()

    def test_a_file_only_a_dependency_line_names_is_an_input(self):
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake", EXTRA: "creations/other"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        embedded = tree.write("creations/demos/fake/Info 1.plist")
        elsewhere = tree.write("creations/other/Info.plist")
        tree.depend(MAIN, embedded)
        tree.depend(EXTRA, elsewhere)

        os.utime(elsewhere, ns=(NEWER_NS, NEWER_NS))
        self.assertEqual(self.drive("--target", MAIN)[0], 0)
        self.commands.clear()
        os.utime(embedded, ns=(NEWER_NS, NEWER_NS))
        self.assert_refused("--target", MAIN, mentions=(str(embedded),))
        tree.complete_build(MAIN, start_ns=NEWER_NS + 1)
        self.assertEqual(self.drive("--target", MAIN)[0], 0)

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
        self.assert_refused(*update, mentions=(
            EXTRA, "did not name the target", f"--target {MAIN} {EXTRA}"))
        self.assertEqual({p.read_bytes() for p in refs.rglob("*.png")}, {b"reference"})

        tree.complete_build(MAIN, EXTRA)
        self.assertEqual(self.drive(*update)[0], 0)
        self.assertEqual({p.read_bytes() for p in refs.rglob("*.png")}, {b"capture"})

    def test_one_build_names_every_target_of_the_run(self):
        """A second build would drop the record that the first one wrote."""
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake",
                                     EXTRA: "creations/demos/fake"})
        self.demo("fake", MAIN, shots=["a"], references=["a", f"{EXTRA}/b"],
                  extra_runs=[{"name": "extra", "target": EXTRA, "demo_args": [],
                               "shots": ["b"]}])
        shutil.rmtree(tree.build / ".ir-build")
        builds = []

        def build(command, **_kwargs):
            builds.append(command[1:])
            tree.complete_build(*command[2:])

        with patch.object(_rv.verify_common, "run", side_effect=build):
            self.assertEqual(self.drive("--target", MAIN, no_build=False)[0], 0)
        self.assertEqual(builds, [["--target", MAIN, EXTRA]])

    def test_files_cmake_read_to_generate_the_tree_are_inputs(self):
        """The rest of another creation is not."""
        tree = BuildTree(self.head, {MAIN: "creations/demos/fake", EXTRA: "creations/other"})
        self.demo("fake", MAIN, shots=["a"], references=["a"])
        counts = {"assets/options.cmake": True, "assets/version.txt": True,
                  "creations/other/shared.cmake": True, "creations/demos/fake/CMakeLists.txt": True,
                  "creations/other/CMakeLists.txt": True, "creations/other/main.cpp": False}
        listed = [tree.write(name) for name, is_input in counts.items() if is_input]
        tree.configured_from(*listed, tree.build / "generated.cmake")
        (tree.build / "generated.cmake").write_text("newer than every record\n")
        self.assertEqual(self.drive("--target", MAIN)[0], 0)
        for name, is_input in counts.items():
            with self.subTest(changed=name):
                self.commands.clear()
                changed = tree.write(name, NEWER_NS)
                if is_input:
                    self.assert_refused("--target", MAIN, mentions=(str(changed),))
                else:
                    self.assertEqual(self.drive("--target", MAIN)[0], 0)
                tree.write(name)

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


class BuildDuringTheRunTest(RenderFixture):
    """A build that starts after the check ends the run, whenever it starts."""

    # The third pass is an expected failure: it has a verdict but no image.
    SHOTS = ("a", "b", None, "c")
    MODES = {"compare": (), "write": ("--update-references", "--force"),
             "archive": ("--capture-dir",)}

    def setUp(self):
        super().setUp()
        self.tree = BuildTree(self.head, {MAIN: "creations/demos/fake",
                                          EXTRA: "creations/demos/fake"})
        self.references = {"a": "a", "b": f"{EXTRA}/b", "c": "c"}
        self.refs = self.demo(
            "fake", MAIN, shots=["a"],
            extra_runs=[{"name": "extra", "target": EXTRA, "demo_args": [], "shots": ["b"]},
                        {"name": "refused", "demo_args": ["--fail"], "expected_exit": 3,
                         "expect_output": "refused"},
                        {"name": "last", "demo_args": [], "shots": ["c"]}])
        self.builds = {"failed": self.tree.start_build,
                       "succeeded": lambda: self.tree.complete_build(EXTRA)}

    def prepare(self, mode):
        for name in self.references.values():
            path = self.refs / f"{name}.png"
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(b"reference")
        self.tree.complete_build(MAIN, EXTRA)
        self.commands.clear()
        self.compared.clear()
        archive = self.head.with_name("archive")
        shutil.rmtree(archive, ignore_errors=True)
        return ["--target", MAIN, *self.MODES[mode], *[str(archive)] * (mode == "archive")]

    def effects(self, mode):
        """The shots whose capture was graded, written or archived."""
        if mode == "compare":
            return set(self.compared)
        if mode == "write":
            return {shot for shot, name in self.references.items()
                    if (self.refs / f"{name}.png").read_bytes() == b"capture"}
        names = {"default": "a", "extra": "b", "last": "c"}
        return {names[path.name] for path in (self.head.with_name("archive") / MAIN).iterdir()}

    def test_the_run_stops_before_it_uses_the_pass_that_overlapped_a_build(self):
        for mode, outcome, during in itertools.product(
                self.MODES, self.builds, range(len(self.SHOTS))):
            with self.subTest(mode=mode, build=outcome, during=during):
                argv = self.prepare(mode)
                self.on_launch = lambda index, during=during, outcome=outcome: (
                    self.builds[outcome]() if index == during else None)
                with self.assertRaises(SystemExit) as raised:
                    self.drive(*argv)
                self.assertIn("another build of the directory started", str(raised.exception))
                self.assertEqual(len(self.commands), during + 1)
                self.assertEqual(self.effects(mode), {*self.SHOTS[:during]} - {None})
        for mode in self.MODES:
            with self.subTest(mode=mode, build="none"):
                self.on_launch = lambda index: None
                self.assertEqual(self.drive(*self.prepare(mode))[0], 0)
                self.assertEqual(self.effects(mode), {"a", "b", "c"})

    def test_a_build_that_starts_during_the_check_is_refused(self):
        newest = record_module._newest
        for outcome, during in itertools.product(self.builds, (0, 1)):
            with self.subTest(build=outcome, during=during):
                argv = self.prepare("write")
                scans = itertools.count()

                def scan(paths, during=during, outcome=outcome, scans=scans):
                    result = newest(paths)
                    if next(scans) == during:
                        self.builds[outcome]()
                    return result

                with patch.object(record_module, "_newest", side_effect=scan), \
                        self.assertRaises(SystemExit) as raised:
                    self.drive(*argv)
                self.assertIn("STALE-BUILD", str(raised.exception))
                self.assertEqual(self.commands, [])
                self.assertEqual(self.effects("write"), set())

    def test_a_change_that_names_no_build_is_refused_whenever_it_comes(self):
        """A raw ``cmake --build`` relinks without a new generation.

        It comes during the scan of either target, or during any launch. What
        the check read before must be what the tree holds afterwards.
        """
        second = self.tree.build / "bin" / EXTRA

        def second_copy():
            second.parent.mkdir(exist_ok=True)
            shutil.copy2(self.tree.exe(EXTRA), second)

        changes = {
            "relinked main": lambda: self.tree.relink(MAIN, NEWER_NS),
            "relinked extra": lambda: self.tree.relink(EXTRA, NEWER_NS),
            "removed executable": lambda: self.tree.exe(EXTRA).unlink(),
            "second executable": second_copy,
            "record of another start": lambda: self.tree.record(MAIN).write_text(
                self.tree.record(MAIN).read_text().replace(str(START_NS), str(NEWER_NS))),
            "removed record": lambda: self.tree.record(MAIN).unlink(),
        }
        newest = record_module._newest
        moments = [("scan", 0), ("scan", 1),
                   *(("launch", index) for index in range(len(self.SHOTS)))]
        for (name, change), (moment, during) in itertools.product(changes.items(), moments):
            with self.subTest(change=name, moment=moment, during=during):
                second.unlink(missing_ok=True)
                self.tree.relink(MAIN)
                self.tree.relink(EXTRA)
                argv = self.prepare("write")
                scans = itertools.count()

                def scan(paths, scans=scans, moment=moment, during=during, change=change):
                    result = newest(paths)
                    if (moment, during) == ("scan", next(scans)):
                        change()
                    return result

                self.on_launch = lambda index, moment=moment, during=during, change=change: (
                    change() if (moment, during) == ("launch", index) else None)
                with patch.object(record_module, "_newest", side_effect=scan), \
                        self.assertRaises(SystemExit) as raised:
                    self.drive(*argv)
                self.assertIn("STALE-BUILD", str(raised.exception))
                launched = during + 1 if moment == "launch" else 0
                self.assertEqual(len(self.commands), launched)
                self.assertEqual(self.effects("write"),
                                 {*self.SHOTS[:max(launched - 1, 0)]} - {None})

    def test_no_step_of_a_starting_build_leaves_a_proof_that_holds(self):
        """Every interleaving of begin's three changes with the four reads of a proof."""
        build = self.tree.build
        changes = {"replace": os.replace, "rmtree": shutil.rmtree}
        generation = record_module._generation
        recorded = record_module._recorded_build
        # How many of begin's changes are done before each of the proof's reads.
        for before in itertools.combinations_with_replacement(range(4), 4):
            with self.subTest(done_before_each_read=before):
                self.prepare("compare")
                writes = []

                def later(name, writes=writes):
                    return lambda *args: writes.append(
                        functools.partial(changes[name], *args))

                with patch.object(record_module.os, "replace", side_effect=later("replace")), \
                        patch.object(record_module.shutil, "rmtree", side_effect=later("rmtree")):
                    record_module.begin(build)
                self.assertEqual([write.func for write in writes],
                                 [shutil.rmtree, os.replace, os.replace])
                reads = iter(before)
                done = 0

                def catch_up(writes=writes, reads=reads):
                    nonlocal done
                    for write in writes[done:(done := next(reads))]:
                        write()

                def read_generation(*args, catch_up=catch_up):
                    catch_up()
                    return generation(*args)

                def read_build(*args, catch_up=catch_up):
                    catch_up()
                    return recorded(*args)

                proof = None
                with patch.object(record_module, "_generation", side_effect=read_generation), \
                        patch.object(record_module, "_recorded_build", side_effect=read_build):
                    try:
                        proof = record_module.prove(build, [MAIN])
                    except record_module.StaleBuild:
                        pass
                for write in writes[done:]:
                    write()
                if before == (0, 0, 0, 0):
                    self.assertIsNotNone(proof)
                if proof is not None:
                    with self.assertRaises(record_module.StaleBuild):
                        proof.confirm()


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
