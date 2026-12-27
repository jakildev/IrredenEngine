"""Exercise lighting capture verdicts and domain evidence without launching a demo."""

import importlib.util
import io
import itertools
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(SCRIPTS), str(SCRIPTS / "tests")]

from build_tree_fixture import NEWER_NS, OLDER_NS, BuildTree  # noqa: E402

SPEC = importlib.util.spec_from_file_location("light_verify", SCRIPTS / "light-verify.py")
lv = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(lv)

TARGET = "IRLightingEmissive"
CLEAN = "ir-run: RESULT=CLEAN exe=IRLightingEmissive exit=0\n"
TIMEOUT = "ir-run: RESULT=ALIVE-TIMEOUT exe=IRLightingEmissive exit=0\n"
PROGRESS_RE = re.compile(r"^\[light-verify\] --(\S+): (\d+)/(\d+) (\S+) (PASS|FAIL|no reference)$",
                         re.MULTILINE)


def domain_line(label, state="SEEDED_FULL", residual=1.0):
    return (f"DOMAIN-STATE shot={label} anchor=0,0,0 window=-64,-64,-64..64,64,64 "
            f"lights=[1:{state}:{residual}] feeder=0,0..1,1 casters=1\n")


class LightVerifyCompletionTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.tree = self.build_tree()
        self.exe = self.tree.exe(TARGET)
        self.baselines = self.root / "creations/demos/lighting/test/references/test/light-verify"
        self.logs = {
            "light-domain-matrix": domain_line("domain_z1_yaw0_inwin")
            + domain_line("domain_z1_yaw0_band", "BOUNDARY_DISCOUNTED", 0.5)
            + domain_line("domain_z1_yaw0_beyond", "SKIPPED", 0.0),
            "light-boundary-sweep": domain_line("light_boundary_d000")
            + domain_line("light_boundary_d070", "BOUNDARY_DISCOUNTED", 0.5),
            "hover-sweep": "",
        }
        self.capture_ids = itertools.count()
        self.on_launch = lambda index: None

    def build_tree(self, build=None):
        return BuildTree(self.root, {TARGET: "creations/demos/lighting"}, build)

    def drive(self, *, token=CLEAN, rc=0, empty=False, omit_domains=False,
              baselines=False, update=False, compare_results=None,
              lose_first_frame=False, build_dir=None, flags=("--no-build",),
              env=None):
        def run_pass(command, worktree, shots_dir, timeout):
            flag = next(flag for flag in lv.PASSES if f"--{flag}" in command)
            log = self.logs[flag]
            states = lv._parse_domain_state(log)
            labels = [state["shot"] for state in states] or ["shot_000"]
            images = []
            shots_dir.mkdir(parents=True, exist_ok=True)
            for index, label in enumerate(labels):
                if not empty:
                    image = shots_dir / f"screenshot_{index:06d}.png"
                    image.write_bytes(f"capture {next(self.capture_ids)}".encode())
                    images.append(image)
                if baselines:
                    reference = self.baselines / flag / f"{label}.png"
                    reference.parent.mkdir(parents=True, exist_ok=True)
                    reference.write_bytes(b"reference")
            if lose_first_frame and images:
                images[0].unlink()
            self.on_launch(self.runner.call_count - 1)
            return rc, ("" if omit_domains else log) + token, images

        argv = [*flags] + (["--build-dir", str(build_dir)] if build_dir else []) + (
            ["--update-baselines", "--force"] if update else []
        )
        out, err = io.StringIO(), io.StringIO()
        compare_kwargs = (
            {"return_value": {"pass": True}}
            if compare_results is None
            else {"side_effect": compare_results}
        )
        environ = {k: v for k, v in os.environ.items() if k != "IRREDEN_BUILD_DIR"}
        with patch.dict(os.environ, environ | (env or {}), clear=True), \
                patch.object(lv.verify_common, "detect_worktree_root", return_value=self.root), \
                patch.object(lv.verify_common, "detect_backend", return_value="test"), \
                patch.object(lv.verify_common, "display_preflight", return_value=None), \
                patch.object(lv.verify_common, "run") as self.builder, \
                patch.object(lv.verify_common, "run_pass", side_effect=run_pass) as runner, \
                patch.object(lv.verify_common, "compare", **compare_kwargs) as compare, \
                redirect_stdout(out), redirect_stderr(err):
            self.runner = runner
            result = lv.main(argv)
        self.compare_calls = compare.call_args_list
        # call_count's `+= 1` is not atomic across the comparison worker
        # threads; call_args_list.append is.
        return result, out.getvalue(), err.getvalue(), len(compare.call_args_list)

    def test_clean_complete_passes_still_compare_every_image(self):
        result, out, _, compared = self.drive(baselines=True)
        self.assertEqual((result, compared), (0, 6))
        self.assertIn("all checks PASS", out)

    def test_build_dir_is_forwarded_to_every_capture_pass(self):
        build_dir = self.root / "second-build"
        self.build_tree(build_dir)
        for name, options in (("option", {"build_dir": build_dir}),
                              ("environment", {"env": {"IRREDEN_BUILD_DIR": str(build_dir)}})):
            with self.subTest(source=name):
                self.assertEqual(self.drive(**options)[0], 0)
                self.assert_launched_from(build_dir)

    def test_build_dir_option_wins_over_the_environment(self):
        build_dir = self.root / "second-build"
        self.build_tree(build_dir)
        self.drive(build_dir=build_dir, env={"IRREDEN_BUILD_DIR": str(self.root / "other")})
        self.assert_launched_from(build_dir)

    def test_default_build_directory_is_pinned_too(self):
        self.assertEqual(self.drive()[0], 0)
        self.assert_launched_from(self.tree.build)

    def test_build_and_launch_use_one_directory_and_this_checkouts_wrappers(self):
        build_dir = self.root / "second-build"
        self.build_tree(build_dir)
        self.assertEqual(self.drive(flags=(), build_dir=build_dir)[0], 0)
        argv, options = self.builder.call_args.args[0], self.builder.call_args.kwargs
        self.assertEqual(argv, [(SCRIPTS / "fleet/fleet-build").as_posix(), "--target", TARGET])
        self.assertEqual(options["env"]["IRREDEN_BUILD_DIR"], str(build_dir.resolve()))
        self.assert_launched_from(build_dir)

    def assert_launched_from(self, build_dir):
        calls = [call.args[0] for call in self.runner.call_args_list]
        self.assertEqual(len(calls), len(lv.PASSES))
        expected = [(SCRIPTS / "fleet/fleet-run").as_posix(),
                    "--build-dir", str(build_dir.resolve())]
        self.assertTrue(all(call[:3] == expected for call in calls), calls)

    def assert_refused(self, *mentions, **options):
        """The run stops with a diagnostic, launching nothing and writing nothing."""
        before = {p: p.read_bytes() for p in self.baselines.rglob("*.png")}
        with self.assertRaises(SystemExit) as raised:
            self.drive(**options)
        message = str(raised.exception.code)
        for text in ("STALE-BUILD", TARGET, f"fleet-build --target {TARGET}", *mentions):
            self.assertIn(text, message)
        self.assertEqual(self.runner.call_count, 0)
        self.assertEqual({p: p.read_bytes() for p in self.baselines.rglob("*.png")}, before)

    def test_newer_input_blocks_compare_triggered_run_and_baseline_update(self):
        self.drive(baselines=True)
        for path in ("engine/render/fixture.cpp", "engine/render/src/shaders/fixture.glsl",
                     "creations/demos/lighting/untracked.hpp", "cmake/fixture.cmake",
                     "CMakeLists.txt", "engine/data/fixture.bin"):
            edited = self.tree.write(path, NEWER_NS)
            with self.subTest(path=path, mode="compare"):
                self.assert_refused(path)
            with self.subTest(path=path, mode="update"):
                self.assert_refused(path, update=True)
            with self.subTest(path=path, mode="if-changed"), \
                    patch.object(lv, "_if_changed_requires_run", return_value=True):
                self.assert_refused(path, flags=("--no-build", "--if-changed"))
            os.utime(edited, ns=(OLDER_NS, OLDER_NS))
        self.assertEqual(self.drive()[0], 0)

    def test_a_build_during_the_run_stops_it_before_the_pass_is_used(self):
        self.drive(baselines=True)
        builds = {"failed": self.tree.start_build,
                  "succeeded": lambda: self.tree.complete_build(TARGET)}
        for update, outcome, during in itertools.product(
                (False, True), builds, range(len(lv.PASSES))):
            with self.subTest(update=update, build=outcome, during=during):
                for path in self.baselines.rglob("*.png"):
                    path.write_bytes(b"reference")
                self.tree.complete_build(TARGET)
                self.on_launch = lambda index, during=during, outcome=outcome: (
                    builds[outcome]() if index == during else None)
                with self.assertRaises(SystemExit) as raised:
                    self.drive(update=update)
                self.assertIn("another build of the directory started", str(raised.exception))
                self.assertEqual(self.runner.call_count, during + 1)
                written = {path.relative_to(self.baselines).parts[0]
                           for path in self.baselines.rglob("*.png")
                           if path.read_bytes() != b"reference"}
                self.assertEqual(written, set(lv.PASSES[:during]) if update else set())

    def test_unrelated_and_generated_files_do_not_make_a_build_stale(self):
        for path in ("docs/fixture.cpp", "engine/render/CLAUDE.md",
                     "creations/demos/other/main.cpp", "scripts/fixture.py",
                     "creations/demos/lighting/test/references/test/shot.png",
                     "creations/demos/lighting/save_files/config.lua",
                     "engine/.cache/fixture.cpp"):
            self.tree.write(path, NEWER_NS)
        self.tree.write("engine/out/CMakeCache.txt", NEWER_NS)
        self.tree.write("engine/out/generated.cpp", NEWER_NS)
        self.assertEqual(self.drive()[0], 0)

    def test_a_completed_build_clears_edits_that_do_not_relink(self):
        before = self.exe.stat().st_mtime_ns
        for path in ("engine/render/src/shaders/fixture.glsl", "engine/unused.hpp"):
            with self.subTest(path=path):
                self.tree.complete_build(TARGET)
                self.tree.write(path, NEWER_NS)
                self.assert_refused(path)
                self.tree.complete_build(TARGET, start_ns=NEWER_NS)
                self.assertEqual(self.drive()[0], 0)
        self.assertEqual(self.exe.stat().st_mtime_ns, before)

    def test_directory_staged_from_outside_the_creation_is_an_input(self):
        staged = self.tree.write("creations/demos/other/configs/scene.txt", NEWER_NS)
        self.assertEqual(self.drive()[0], 0)
        self.tree.stage(TARGET, staged.parent)
        self.assert_refused("configs/scene.txt")
        self.tree.complete_build(TARGET, start_ns=NEWER_NS)
        self.assertEqual(self.drive()[0], 0)

    def test_missing_or_foreign_proof_is_refused(self):
        record = self.tree.record(TARGET)
        valid = record.read_text()
        for name, text in (("unreadable", "{"),
                           ("source", valid.replace(str(self.root), "/elsewhere")),
                           ("type", valid.replace("Debug", "Release")),
                           ("target", valid.replace(TARGET, "IRLightingAO"))):
            with self.subTest(record=name):
                record.write_text(text)
                self.assert_refused("build record")
        record.unlink()
        self.assert_refused("no completed build")

    def test_replaced_executable_is_refused(self):
        self.tree.relink(TARGET, NEWER_NS)
        self.assert_refused("replaced")

    def test_executable_replaced_during_the_check_is_refused(self):
        self.drive(baselines=True)
        record_module = lv.verify_common.ir_build_record
        newest = record_module._newest

        def scan_then_relink(paths):
            result = newest(paths)
            self.tree.relink(TARGET, NEWER_NS)
            return result

        for update in (False, True):
            with self.subTest(update=update), \
                    patch.object(record_module, "_newest", side_effect=scan_then_relink):
                self.tree.relink(TARGET)
                self.assert_refused("replaced", update=update)

    def test_packaged_copy_is_neither_launched_nor_ambiguous(self):
        packaged = self.tree.build / "package" / TARGET / TARGET
        packaged.parent.mkdir(parents=True)
        shutil.copy2(self.exe, packaged)
        self.assertEqual(self.drive()[0], 0)
        self.assertEqual({call.args[2] for call in self.runner.call_args_list},
                         {self.exe.resolve().parent / lv.SCREENSHOT_SUBDIR})

    def test_any_other_second_copy_is_refused(self):
        copy = self.tree.build / "bin" / TARGET
        copy.parent.mkdir()
        shutil.copy2(self.exe, copy)
        self.assert_refused("more than one executable")

    def test_untriggered_run_never_reads_the_build(self):
        self.tree.record(TARGET).unlink()
        with patch.object(lv, "_if_changed_requires_run", return_value=False):
            result, _, _, _ = self.drive(flags=("--no-build", "--if-changed"))
        self.assertEqual((result, self.runner.call_count), (0, 0))

    def test_summary_counts_passes_that_are_not_identical(self):
        within = {"pass": True, "match_pct": 100.0, "max_delta": 1, "psnr_db": 90.0}
        failed = {"pass": False, "match_pct": 90.0, "max_delta": 9, "psnr_db": 20.0}
        same = {"pass": True, "match_pct": 100.0, "max_delta": 0, "psnr_db": "inf"}
        name = f"{TARGET} light-domain-matrix/domain_z1_yaw0_inwin"
        self.drive(baselines=True)
        (self.baselines / "hover-sweep" / "shot_000.png").unlink()
        shutil.rmtree(self.baselines / "light-boundary-sweep")

        def compare(image, reference, diff_out, thresholds, classify=False):
            return {"domain_z1_yaw0_inwin": within,
                    "domain_z1_yaw0_band": failed}.get(reference.stem, same)

        for flags in (("--no-build",), ("--no-build", "--list-differences")):
            with self.subTest(flags=flags):
                result, out, _, _ = self.drive(compare_results=compare, flags=flags)
                self.assertEqual(result, 1)
                self.assertIn("1 passing image comparison(s) differ", out)
                listed = [line for line in out.splitlines() if line.startswith("  ~ ")]
                self.assertEqual(len(listed), "--list-differences" in flags)
                self.assertTrue(all(name in line for line in listed))

    def test_a_difference_inside_the_thresholds_still_passes(self):
        within = {"pass": True, "match_pct": 100.0, "max_delta": 1, "psnr_db": 90.0}
        result, out, _, _ = self.drive(baselines=True, compare_results=[within] * 6)
        self.assertEqual(result, 0)
        self.assertIn("6 passing image comparison(s) differ", out)

    def test_per_light_pair_forwards_build_dir(self):
        build_dir = self.root.resolve() / "second-build"
        shots_dir = self.root / "shots"
        shots_dir.mkdir()
        with patch.object(lv.verify_common, "run_pass", return_value=(1, "", [])) as runner, \
                redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            result = lv._verify_per_light_falloff_pair(
                lv.PER_LIGHT_FALLOFF_TARGET,
                self.root,
                build_dir,
                lambda: None,
                shots_dir,
                1,
                1,
            )

        self.assertEqual(result, 1)
        self.assertEqual(
            runner.call_args.args[0][1:3],
            ["--build-dir", str(build_dir)],
        )

    def test_a_build_during_the_per_light_pair_stops_it_before_the_verdict(self):
        shots_dir = self.root / "shots"
        for during in range(3):
            with self.subTest(during=during):
                self.tree.complete_build(TARGET)
                confirm = lv.verify_common.require_fresh_builds(self.tree.build, [TARGET])
                launches = itertools.count()

                def run_pass(*_args, during=during, launches=launches, **_kwargs):
                    if next(launches) == during:
                        self.tree.start_build()
                    shots_dir.mkdir(exist_ok=True)
                    image = shots_dir / "screenshot_000000.png"
                    image.write_bytes(b"capture")
                    return 0, CLEAN, [image]

                with patch.object(lv.verify_common, "run_pass", side_effect=run_pass), \
                        redirect_stdout(io.StringIO()), \
                        self.assertRaises(lv.verify_common.StaleBuildExit):
                    lv._verify_per_light_falloff_pair(
                        lv.PER_LIGHT_FALLOFF_TARGET, self.root, self.tree.build,
                        confirm, shots_dir, 1, 1)
                self.assertEqual(next(launches), during + 1)

    def test_difference_classes_are_requested_and_printed_for_failures(self):
        failures = [
            {"pass": False, "match_pct": 90.0, "max_delta": 20, "psnr_db": 20.0,
             "difference_class": "shift", "shift": [-1, -1]},
            {"pass": False, "match_pct": 90.0, "max_delta": 20, "psnr_db": 20.0,
             "difference_class": "local"},
            {"pass": False, "match_pct": 90.0, "max_delta": 20, "psnr_db": 20.0,
             "difference_class": "global"},
        ]
        passing = [
            {"pass": True, "match_pct": 100.0, "max_delta": 0, "psnr_db": "inf",
             "difference_class": "identical"}
            for _ in range(3)
        ]
        result, out, _, compared = self.drive(
            baselines=True, compare_results=failures + passing
        )

        self.assertEqual((result, compared), (1, 6))
        self.assertIn("shift(-1,-1)", out)
        self.assertIn("class=shift(-1,-1)", out)
        self.assertIn("class=local", out)
        self.assertIn("class=global", out)
        self.assertTrue(all(call.kwargs.get("classify") is True
                            for call in self.compare_calls))

    def test_clean_evidence_preserves_missing_backend_baseline_skip(self):
        result, out, _, compared = self.drive()
        self.assertEqual((result, compared), (0, 0))
        self.assertIn("some backends skipped", out)

    def test_zero_exit_watchdog_with_matching_images_fails(self):
        result, out, err, compared = self.drive(token=TIMEOUT, baselines=True)
        self.assertEqual((result, compared), (1, 6))
        self.assertNotIn("all checks PASS", out)
        self.assertIn("RESULT=ALIVE-TIMEOUT", err)

    def test_empty_clean_and_watchdog_passes_both_fail(self):
        for token in (CLEAN, TIMEOUT):
            with self.subTest(token=token):
                result, out, _, _ = self.drive(token=token, empty=True, omit_domains=True)
                self.assertEqual(result, 1)
                self.assertIn("captured no screenshots", out)
                self.assertNotIn("all checks PASS", out)

    def test_missing_completion_marker_fails(self):
        result, _, err, _ = self.drive(token="demo logs only\n")
        self.assertEqual(result, 1)
        self.assertIn("RESULT=MISSING", err)

    def test_clean_marker_does_not_override_nonzero_exit(self):
        self.assertEqual(self.drive(rc=1)[0], 1)

    def test_images_without_domain_evidence_fail(self):
        result, out, _, _ = self.drive(omit_domains=True)
        self.assertEqual(result, 1)
        self.assertIn("DOMAIN-STATE", out)

    def test_unrecognized_light_states_cannot_pass_vacuously(self):
        self.logs["light-domain-matrix"] = self.logs["light-domain-matrix"].replace(
            "SEEDED_FULL", "UNKNOWN_STATE")
        result, out, _, _ = self.drive()
        self.assertEqual(result, 1)
        self.assertIn("parsed no light entries", out)

    def test_boundary_sweep_requires_multiple_measurements(self):
        self.logs["light-boundary-sweep"] = domain_line("light_boundary_d000")
        result, out, _, _ = self.drive()
        self.assertEqual(result, 1)
        self.assertIn("at least two DOMAIN-STATE shots", out)

    def test_failed_passes_cannot_update_baselines(self):
        result, _, err, _ = self.drive(token=TIMEOUT, update=True)
        self.assertEqual(result, 1)
        self.assertFalse(self.baselines.exists())
        self.assertIn("baselines not updated", err)

    def test_empty_clean_passes_cannot_update_baselines(self):
        result, _, err, _ = self.drive(empty=True, omit_domains=True, update=True)
        self.assertEqual(result, 1)
        self.assertFalse(self.baselines.exists())
        self.assertIn("baselines not updated", err)


    def labels_by_pass(self):
        return {flag: [state["shot"] for state in lv._parse_domain_state(log)] or ["shot_000"]
                for flag, log in self.logs.items()}

    def test_each_pass_prints_one_progress_line_per_row(self):
        result, out, _, _ = self.drive(baselines=True)
        self.assertEqual(result, 0)
        progress = PROGRESS_RE.findall(out)
        for flag, labels in self.labels_by_pass().items():
            with self.subTest(flag=flag):
                rows = [row for row in progress if row[0] == flag]
                self.assertEqual(len(rows), len(labels))
                self.assertEqual([int(row[1]) for row in rows], list(range(1, len(labels) + 1)))
                self.assertTrue(all(int(row[2]) == len(labels) for row in rows))
                self.assertEqual(sorted(row[3] for row in rows), sorted(labels))
                self.assertIn(f"--{flag}: comparing {len(labels)} shot(s)", out)

    def test_missing_reference_rows_report_without_a_comparison(self):
        self.drive(baselines=True)
        (self.baselines / "hover-sweep" / "shot_000.png").unlink()
        result, out, _, compared = self.drive()
        self.assertEqual(compared, 5)
        self.assertIn("--hover-sweep: 1/1 shot_000 no reference", out)
        self.assertEqual(result, 1)

    def test_comparisons_run_concurrently(self):
        first_label = self.labels_by_pass()["light-domain-matrix"][0]
        later_ran = threading.Event()
        released = []

        def compare(image, reference, diff_out, thresholds, classify=False):
            if reference.stem == first_label:
                # Bounded: a serial loop runs this call alone and must fail
                # the case rather than hang the suite.
                released.append(later_ran.wait(timeout=5))
            else:
                later_ran.set()
            return {"pass": True}

        with patch("os.cpu_count", return_value=4):
            result, _, _, compared = self.drive(baselines=True, compare_results=compare)
        self.assertEqual((result, compared), (0, 6))
        self.assertEqual(released, [True])

    def test_summary_rows_keep_shot_order_when_results_arrive_reversed(self):
        def reversed_completion(futures):
            pending = list(futures)
            for future in pending:
                future.exception()
            return reversed(pending)

        def compare(image, reference, diff_out, thresholds, classify=False):
            return {"pass": True, "match_pct": 100.0, "max_delta": 0, "psnr_db": "inf"}

        with patch.object(lv, "as_completed", side_effect=reversed_completion):
            result, out, _, _ = self.drive(baselines=True, compare_results=compare)
        self.assertEqual(result, 0)
        labels = self.labels_by_pass()["light-domain-matrix"]
        progress = [row[3] for row in PROGRESS_RE.findall(out) if row[0] == "light-domain-matrix"]
        self.assertEqual(progress, list(reversed(labels)))
        summary = [line.split()[1] for line in out.splitlines()
                   if line.startswith("light-domain-matrix ")]
        self.assertEqual(summary, labels)

    def test_compared_frames_survive_the_shared_directory_being_wiped(self):
        shots_dir = self.exe.parent / lv.SCREENSHOT_SUBDIR
        seen = []

        def compare(image, reference, diff_out, thresholds, classify=False):
            shutil.rmtree(shots_dir, ignore_errors=True)
            seen.append(image.exists())
            return {"pass": True}

        result, _, _, compared = self.drive(baselines=True, compare_results=compare)
        self.assertEqual((result, compared), (0, 6))
        self.assertTrue(all(seen))

    def test_a_concurrent_run_cannot_replace_this_runs_staged_frames(self):
        lock = threading.Lock()
        observed = {}

        def compare(image, reference, diff_out, thresholds, classify=False):
            with lock:
                first = not observed
                observed["claimed"] = True
            if first:
                observed["before"] = image.read_bytes()
                observed["nested"] = lv.main(["--no-build"])
                observed["after"] = image.read_bytes() if image.exists() else None
            return {"pass": True}

        result, _, _, compared = self.drive(baselines=True, compare_results=compare)
        self.assertEqual((result, compared, observed["nested"]), (0, 12, 0))
        self.assertEqual(observed["after"], observed["before"])
        save_files = (self.exe.parent / lv.SCREENSHOT_SUBDIR).parent
        self.assertEqual(list(save_files.glob("light_verify_frames-*")), [])

    def test_a_frame_lost_before_staging_is_a_deterministic_failure(self):
        result, out, err, compared = self.drive(baselines=True, lose_first_frame=True)
        self.assertEqual(result, 1)
        self.assertEqual(compared, 0)
        self.assertNotIn("all checks PASS", out)
        self.assertIn("captured frame(s) lost: screenshot_000000.png", out)
        self.assertIn("vanished", err)

    def test_compare_error_stops_main(self):
        error_label = self.labels_by_pass()["light-domain-matrix"][1]

        def compare(image, reference, diff_out, thresholds, classify=False):
            if reference.stem == error_label:
                raise SystemExit("render-compare errored: synthetic")
            return {"pass": True}

        with self.assertRaises(SystemExit) as raised:
            self.drive(baselines=True, compare_results=compare)
        self.assertEqual(str(raised.exception.code), "render-compare errored: synthetic")
        self.assertEqual(self.runner.call_count, 1)

    def test_compare_error_cancels_queued_comparisons(self):
        release = threading.Event()
        both_active = threading.Event()
        started = []

        def compare(image, reference, diff_out, thresholds, classify=False):
            started.append(reference.stem)
            if len(started) >= 2:
                both_active.set()
            release.wait(timeout=5)
            return {"pass": True}

        def comparator_error(futures):
            both_active.wait(timeout=5)
            raise SystemExit("render-compare errored: synthetic")

        class ReleasingPool(lv.ThreadPoolExecutor):
            # Holds both workers until shutdown, so the third row stays queued
            # and only an explicit cancel can keep it from running.
            def shutdown(self, wait=True, *, cancel_futures=False):
                if cancel_futures:
                    super().shutdown(wait=False, cancel_futures=True)
                release.set()
                super().shutdown(wait=wait, cancel_futures=cancel_futures)

        with patch("os.cpu_count", return_value=2), \
                patch.object(lv, "ThreadPoolExecutor", ReleasingPool), \
                patch.object(lv, "as_completed", side_effect=comparator_error):
            with self.assertRaises(SystemExit):
                self.drive(baselines=True, compare_results=compare)
        self.assertEqual(len(started), 2)
        self.assertEqual(self.runner.call_count, 1)


class LightVerifyChangedGateTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        subprocess.run(
            ["git", "-C", str(self.root), "config", "user.email", "test@example.com"],
            check=True,
        )
        subprocess.run(
            ["git", "-C", str(self.root), "config", "user.name", "Test"], check=True
        )
        seed = self.root / "README"
        seed.write_text("seed\n")
        subprocess.run(["git", "-C", str(self.root), "add", "README"], check=True)
        subprocess.run(
            ["git", "-C", str(self.root), "commit", "-q", "-m", "seed"], check=True
        )

    def write(self, relative: str, contents: str = "changed\n") -> Path:
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
        return path

    def drive(self, against: str = "HEAD") -> tuple[int, str, int]:
        out = io.StringIO()
        with patch.object(lv.verify_common, "detect_worktree_root", return_value=self.root), \
                patch.object(lv.verify_common, "detect_backend", return_value="test"), \
                patch.object(lv.verify_common, "display_preflight", return_value=None), \
                patch.object(lv.verify_common, "find_exe", return_value=self.root / "fake"), \
                patch.object(lv.verify_common, "require_fresh_builds"), \
                patch.object(lv.verify_common, "run_pass", return_value=(1, "", [])) as run_pass, \
                redirect_stdout(out):
            result = lv.main(["--no-build", "--if-changed", "--against", against])
        return result, out.getvalue(), run_pass.call_count

    def test_unstaged_engine_edit_runs_all_passes(self):
        path = self.write("engine/example.cpp", "base\n")
        subprocess.run(["git", "-C", str(self.root), "add", str(path)], check=True)
        subprocess.run(
            ["git", "-C", str(self.root), "commit", "-q", "-m", "engine file"], check=True
        )
        path.write_text("unstaged\n")
        _, out, calls = self.drive()
        self.assertEqual(calls, 3)
        self.assertIn("1 of 1 changed path(s)", out)

    def test_staged_engine_edit_runs_all_passes(self):
        self.write("engine/staged.cpp")
        subprocess.run(["git", "-C", str(self.root), "add", "engine/staged.cpp"], check=True)
        _, out, calls = self.drive()
        self.assertEqual(calls, 3)
        self.assertIn("first: engine/staged.cpp", out)

    def test_untracked_lighting_demo_file_runs_all_passes(self):
        self.write("creations/demos/lighting/probe.txt")
        _, out, calls = self.drive()
        self.assertEqual(calls, 3)
        self.assertIn("first: creations/demos/lighting/probe.txt", out)

    def test_markdown_only_changes_do_not_run(self):
        self.write("docs/x.md")
        self.write("engine/render/CLAUDE.md")
        result, out, calls = self.drive()
        self.assertEqual((result, calls), (0, 0))
        self.assertIn("0 of 2 changed path(s)", out)
        self.assertIn("not required", out)

    def test_unresolvable_against_runs_all_passes(self):
        _, out, calls = self.drive("missing-ref")
        self.assertEqual(calls, 3)
        self.assertIn("cannot resolve --against 'missing-ref'", out)
        self.assertIn("running", out)

    def test_changed_path_helpers_cover_git_and_trigger_contract(self):
        self.assertEqual(lv._changed_paths(self.root, "HEAD"), ([], ""))
        self.assertTrue(lv._is_trigger_path("engine/example.cpp"))
        self.assertFalse(lv._is_trigger_path("engine/render/CLAUDE.md"))
        self.write("engine/example.cpp")
        self.assertTrue(lv._if_changed_requires_run(self.root, "HEAD"))


if __name__ == "__main__":
    unittest.main()
