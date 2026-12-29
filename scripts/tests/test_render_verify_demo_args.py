"""Tests for render-verify.py's top-level manifest ``demo_args`` key.

A demo whose reference set was blessed under a fixture (perf_grid's
``--mode voxel_set --no-overlay …``) must be able to pin that fixture in its
manifest, because a flag that lives only on the CLI gates nothing under
``--all`` (the sweep passes no ``--demo-arg``). These tests prove:

  * a manifest ``demo_args`` list reaches the DEFAULT pass's run command,
    directly after ``--auto-screenshot N``;
  * CLI ``--demo-arg`` values append AFTER the manifest's, so the CLI still
    layers a feature flag on top of the fixture;
  * a manifest without the key produces the pre-key command exactly, so every
    committed manifest that omits it is unaffected;
  * ``extra_runs`` passes keep their own declared ``demo_args`` and do NOT
    inherit the top-level list;
  * a selected build directory reaches the build and every pass (capture and
    expected-failure), including reference updates;
  * capture archives preserve each pass's full frames and crops outside the
    live screenshot directory;
  * a malformed key is rejected loudly rather than silently ignored.

No real build or demo launch: the build stub creates an executable in the
requested directory, and the ``_run_pass_process`` stub writes captures where
``fleet-run`` would. The real ``_run_capture`` composes the command, while
``evaluate_shots`` is stubbed so no comparator runs. Import the dashed-name
subject via importlib, matching test_render_verify.py.

Positive control: with the ``default_demo_args`` threading in
``_verify_one`` reverted to ``demo_args=args.demo_arg``, the manifest-key
tests here fail and the no-key test still passes.
"""
import argparse
import importlib.machinery
import importlib.util
import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(_SCRIPTS))


def _load(mod_name: str, file_name: str):
    loader = importlib.machinery.SourceFileLoader(
        mod_name, str(_SCRIPTS / file_name))
    spec = importlib.util.spec_from_loader(mod_name, loader)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[mod_name] = mod
    loader.exec_module(mod)
    return mod


_rv = _load("render_verify_demo_args_subject", "render-verify.py")

TARGET = "IRPerfGrid"
SHOTS = ["fit_grid", "zoom1_origin"]
FIXTURE = ["--mode", "voxel_set", "--no-overlay"]


CLEAN_OUT = "ir-run: RESULT=CLEAN exe=IRPerfGrid exit=0\n"
CONFLICT_DIAGNOSTIC = "more than one scene flag"
CONFLICT_RUN = {"name": "conflict", "demo_args": ["--a", "--b"], "expected_exit": 2,
                "expect_output": CONFLICT_DIAGNOSTIC}
CONFLICT_OUT = (f"{CONFLICT_DIAGNOSTIC}\n"
                "ir-run: RESULT=CRASH exe=IRPerfGrid exit=2 signal=none\n")


def _drive(manifest: dict, demo_arg: list[str], *, build_name: str = "build",
           no_build: bool = True, update_references: bool = False,
           archive: dict[str, bytes] | None = None,
           archive_name: str = "captures") -> list[list[str]]:
    """Run ``_verify_one`` against ``manifest``; return every fleet-run argv.

    The stub stands in for ``_run_pass_process``: it records the argv and writes
    the screenshot files the harness then collects, exactly as the demo would.
    A ``CONFLICT_RUN`` pass instead exits 2 with its diagnostic and captures
    nothing. Every ``--build-dir`` a pass receives must be the selected build.
    """
    commands: list[list[str]] = []

    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        demo_dir = root / "creations" / "demos" / "perf_grid"
        ref_dir = demo_dir / _rv.REFERENCES_SUBDIR / "test-debug"
        ref_dir.mkdir(parents=True)
        (ref_dir / "fit_grid.png").touch()  # satisfies the missing-reference guard
        (demo_dir / _rv.REFERENCES_SUBDIR / _rv.MANIFEST_NAME).write_text(
            json.dumps(manifest))
        build_dir = root / build_name
        exe = build_dir / "creations" / "demos" / "perf_grid" / TARGET
        if no_build:
            exe.parent.mkdir(parents=True)
            exe.touch()
            exe.chmod(0o755)

        def fake_build(argv, *, cwd, env=None):
            selected = Path(env["IRREDEN_BUILD_DIR"])
            built = selected / "creations" / "demos" / "perf_grid" / TARGET
            built.parent.mkdir(parents=True, exist_ok=True)
            built.touch()
            built.chmod(0o755)
            return 0

        def fake_run(argv, **kwargs):
            command = list(argv)
            selected = root / "build"
            if "--build-dir" in command:
                index = command.index("--build-dir") + 1
                selected = Path(command[index])
                assert selected == build_dir.resolve(), selected
                command[index] = "<build>"
            commands.append(command)
            if kwargs["pass_label"] == CONFLICT_RUN["name"]:
                return 1, CONFLICT_OUT, False
            shots_dir = (selected / "creations" / "demos" / "perf_grid"
                         / "save_files" / "screenshots")
            shots_dir.mkdir(parents=True, exist_ok=True)
            for i in range(1, len(SHOTS) + 1):
                (shots_dir / f"screenshot_{i:06d}.png").write_bytes(
                    kwargs["pass_label"].encode())
            (shots_dir / "screenshot_000001_fit_grid__crop_detail.png").write_bytes(b"crop")
            return 0, CLEAN_OUT, False

        args = argparse.Namespace(
            warmup=None, timeout=60, update_references=update_references, force=True,
            no_build=no_build, demo_arg=demo_arg,
            capture_dir=root / archive_name if archive is not None else None)
        with patch.object(_rv, "_run_pass_process", side_effect=fake_run), \
                patch.object(_rv.verify_common, "resolve_fleet_run", return_value="fleet-run"), \
                patch.object(_rv.verify_common, "platform_launch_argv",
                             side_effect=lambda cmd: cmd), \
                patch.object(_rv.verify_common, "run", side_effect=fake_build), \
                patch.object(_rv.verify_common, "display_preflight", return_value=None), \
                patch.object(_rv.verify_common, "require_fresh_builds"), \
                patch.object(_rv, "evaluate_shots", return_value=[]), \
                redirect_stdout(io.StringIO()):
            tally = _rv._verify_one(
                args=args, worktree=root, build_dir=build_dir,
                backend="test-debug", target=TARGET, demo_dir=demo_dir)
        assert tally["rc"] == 0, tally
        if archive is not None:
            archive.update({p.relative_to(args.capture_dir / TARGET).as_posix(): p.read_bytes()
                            for p in (args.capture_dir / TARGET).rglob("*.png")})
    return commands


def _manifest(**extra) -> dict:
    m = {"demo": "perf_grid", "target": TARGET, "shots": SHOTS}
    m.update(extra)
    return m


BARE_DEFAULT = ["fleet-run", "--build-dir", "<build>", "--timeout", "60", TARGET,
                "--auto-screenshot", "10"]


class DefaultPassDemoArgs(unittest.TestCase):
    def test_capture_archive_preserves_each_pass_and_crop(self):
        for update_references in (False, True):
            with self.subTest(update_references=update_references):
                archive = {}
                _drive(_manifest(extra_runs=[{"name": "cull_on",
                       "demo_args": ["--occlusion-cull"], "shots": SHOTS}]),
                       demo_arg=[], update_references=update_references, archive=archive)
                self.assertEqual(archive["default/screenshot_000001.png"], b"default")
                self.assertEqual(archive["cull_on/screenshot_000001.png"], b"cull_on")
                self.assertEqual(len(archive), 6)
                self.assertEqual(archive["default/screenshot_000001_fit_grid__crop_detail.png"],
                                 b"crop")

    def test_capture_archive_cannot_be_cleared_by_next_pass(self):
        with self.assertRaisesRegex(SystemExit, "outside the live screenshot directory"):
            _drive(_manifest(), demo_arg=[], archive={},
                   archive_name="build/creations/demos/perf_grid/save_files/screenshots")

    def test_explicit_build_directory_reaches_build_and_all_extra_passes(self):
        for no_build in (False, True):
            for update_references in (False, True):
                with self.subTest(no_build=no_build, update_references=update_references):
                    cmds = _drive(_manifest(
                        extra_runs=[{"name": "cull_on", "demo_args": ["--occlusion-cull"],
                                     "shots": SHOTS}, CONFLICT_RUN]),
                        demo_arg=[], build_name="release build",
                        no_build=no_build, update_references=update_references)
                    self.assertEqual(cmds, [BARE_DEFAULT, BARE_DEFAULT + ["--occlusion-cull"],
                                            BARE_DEFAULT + CONFLICT_RUN["demo_args"]])

    def test_manifest_key_reaches_default_pass(self):
        cmds = _drive(_manifest(demo_args=FIXTURE), demo_arg=[])
        self.assertEqual(cmds, [BARE_DEFAULT + FIXTURE])

    def test_cli_demo_arg_appends_after_manifest_args(self):
        cmds = _drive(_manifest(demo_args=FIXTURE), demo_arg=["--occlusion-cull"])
        self.assertEqual(cmds, [BARE_DEFAULT + FIXTURE + ["--occlusion-cull"]])

    def test_manifest_without_key_is_unchanged(self):
        cmds = _drive(_manifest(), demo_arg=[])
        self.assertEqual(cmds, [BARE_DEFAULT])

    def test_manifest_without_key_still_takes_cli_demo_arg(self):
        cmds = _drive(_manifest(), demo_arg=["--occlusion-cull"])
        self.assertEqual(cmds, [BARE_DEFAULT + ["--occlusion-cull"]])

    def test_empty_key_equals_absent_key(self):
        cmds = _drive(_manifest(demo_args=[]), demo_arg=[])
        self.assertEqual(cmds, [BARE_DEFAULT])

    def test_extra_runs_do_not_inherit_top_level_args(self):
        cmds = _drive(_manifest(
            demo_args=FIXTURE,
            extra_runs=[{"name": "cull_on",
                         "demo_args": ["--occlusion-cull"],
                         "shots": SHOTS}]), demo_arg=[])
        self.assertEqual(cmds, [BARE_DEFAULT + FIXTURE,
                                BARE_DEFAULT + ["--occlusion-cull"]])


class ParseDemoArgs(unittest.TestCase):
    def test_absent_is_empty(self):
        self.assertEqual(_rv._parse_demo_args({}), [])

    def test_list_of_strings_passes_through(self):
        self.assertEqual(_rv._parse_demo_args({"demo_args": FIXTURE}), FIXTURE)

    def test_rejects_non_list_and_non_string_items(self):
        for bad in ("--mode voxel_set", {"--mode": "voxel_set"}, ["--zoom", 4]):
            with self.subTest(bad=bad), self.assertRaises(SystemExit):
                _rv._parse_demo_args({"demo_args": bad})


if __name__ == "__main__":
    unittest.main()
