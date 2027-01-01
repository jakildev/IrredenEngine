"""Sampling must never attach to a different fleet run."""

import ast
import importlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from compare_perf_runs import (
    INPUT_LATENCY_NOT_MEASURED,
    CellReport,
    DeviceCounter,
    InputLatency,
    LatencyMetric,
    RunWitness,
)
from repeat_profile import (
    RESIDUAL_YAW_DEADBAND_RAD,
    canvas_profile_frames,
    cmake_build_type,
    cmake_source_dir,
    demo_binary,
    device_counter_lines,
    device_error_failure,
    directory_digest,
    engine_logged,
    find_demo_pid,
    frame_measurement_failure,
    host_battery_percent,
    host_load,
    host_power_source,
    input_latency_lines,
    input_latency_metrics,
    main,
    overflow_failure,
    percentile,
    pivot_mismatch,
    pose_text,
    requested_frames,
    requested_yaw,
    requested_yaw_step,
    run_profile,
    static_canvas_frame_sweep,
    windows_power_status,
    witness_checks,
    yaw_pose_mismatch,
)
from test_profile_parser import FRAME_SPLIT_SECTION, INPUT_LATENCY_SECTION, WITNESSED_REPORT


def witnessed(
    yaw=45.0,
    last=None,
    travel=0.0,
    samples=300,
    dropped=0,
    overflow_samples=299,
    zoom_last=4.0,
    zoom_min=4.0,
    zoom_max=4.0,
    pinned=None,
):
    return RunWitness(
        yaw_first_deg=yaw,
        yaw_last_deg=yaw if last is None else last,
        yaw_travel_deg=travel,
        pose_samples=samples,
        zoom_first=4.0,
        zoom_last=zoom_last,
        zoom_min=zoom_min,
        zoom_max=zoom_max,
        explicit_pivot_samples=pinned,
        overflow_max_entries=630842,
        overflow_max_dropped=dropped,
        overflow_cap=1048576,
        overflow_samples=overflow_samples,
    )


class YawPoseTest(unittest.TestCase):
    def mismatch(self, demo_args, witness, target="IRPerfGrid"):
        return yaw_pose_mismatch(target, demo_args, witness)

    def test_radians_flag_must_match_the_witnessed_degrees(self):
        self.assertIsNone(self.mismatch(["--yaw", "0.785398163"], witnessed(45.0)))
        self.assertIsNone(self.mismatch(["--yaw=90"], witnessed(116.620)))
        self.assertIsNone(self.mismatch(["--yaw", "-0.1"], witnessed(-5.730)))

    def test_a_degrees_reading_of_the_flag_fails(self):
        reason = self.mismatch(["--yaw", "0.785398163"], witnessed(0.785))
        self.assertIn("45.000 deg", reason)
        self.assertIn("first rendered frame should be at 45.000 deg", reason)
        self.assertIn("it was at 0.785 deg", reason)

    def test_the_last_yaw_wins_and_a_trailing_flag_is_ignored(self):
        self.assertEqual(requested_yaw(["--yaw", "1", "--yaw=2"]), 2.0)
        self.assertIsNone(requested_yaw(["--zoom", "4", "--yaw"]))
        self.assertIsNone(requested_yaw(["--yaw-ramp"]))

    def test_a_value_the_check_cannot_compare_is_refused_not_passed(self):
        for value in ("nan", "inf", "45deg", ""):
            with self.subTest(value=value), self.assertRaises(ValueError):
                requested_yaw([f"--yaw={value}"])

    def test_the_pi_wrap_compares_on_the_circle(self):
        for reported in (180.006, -179.994):
            self.assertIsNone(self.mismatch(["--yaw", "-3.14149"], witnessed(reported)))

    def test_a_pose_that_did_not_hold_fails(self):
        for reason, witness in (
            ("last rendered frame", witnessed(0.0, last=3.0)),
            ("yawed 720.000 deg", witnessed(0.0, travel=720.0)),
            ("yawed nan", witnessed(0.0, travel=float("nan"))),
        ):
            self.assertIn(reason, self.mismatch(["--yaw", "0"], witness))

    def test_an_absent_witness_fails_only_when_a_static_pose_was_requested(self):
        for absent in (RunWitness(), witnessed(samples=0)):
            self.assertIn("witnessed no camera yaw", self.mismatch(["--yaw", "1"], absent))
        self.assertIsNone(self.mismatch(["--zoom", "4"], RunWitness()))
        self.assertIsNone(self.mismatch(["--yaw", "1"], RunWitness(), target="IRCanvasStress"))

    def test_any_shot_table_drives_the_camera_and_a_bare_yaw_ramp_does_not(self):
        swept = witnessed(0.0, last=-93.0, travel=267.0, zoom_last=1.0)
        for table in (["--auto-screenshot", "4"], ["--auto-screenshot=4", "--yaw-ramp"]):
            self.assertIsNone(self.mismatch(["--yaw", "0", *table], swept))
        self.assertIn("last rendered frame", self.mismatch(["--yaw", "0", "--yaw-ramp"], swept))

    def test_a_zoom_that_moved_during_a_static_pose_fails(self):
        reason = self.mismatch(["--yaw", "0"], witnessed(0.0, zoom_last=1.0))
        self.assertIn("zoom went from 4.0 to 1.0", reason)


class CanvasStaticPoseTest(unittest.TestCase):
    ARGS = ["--yaw", "0", "--zoom", "1.6", "--auto-profile",
            "--auto-screenshot", "6", "--sweep-frames", "2", "480"]

    def mismatch(self, witness, args=None):
        return yaw_pose_mismatch("IRCanvasStress", self.ARGS if args is None else args, witness)

    def test_capture_free_profile_requires_exact_count_and_static_pose(self):
        args = ["--auto-profile", "--profile-frames", "300", "--no-auto-rotate", "--yaw", "0"]
        self.assertEqual(canvas_profile_frames(args), 300)
        self.assertEqual(canvas_profile_frames(["--profile-frames=120"]), 120)
        self.assertIsNone(canvas_profile_frames(self.ARGS))
        self.assertTrue(static_canvas_frame_sweep(args))
        self.assertIsNone(self.mismatch(witnessed(yaw=0), args))
        for witness in (witnessed(yaw=0, samples=299), witnessed(yaw=0, last=1),
                        witnessed(yaw=0, zoom_min=1)):
            self.assertIsNotNone(self.mismatch(witness, args))
        self.assertTrue(static_canvas_frame_sweep([*args, "--auto-rotate"]))
        self.assertFalse(static_canvas_frame_sweep([*args, "--full-rotate"]))
        self.assertFalse(static_canvas_frame_sweep(["--profile-frames", "300"]))

    def test_capture_free_profile_rejects_invalid_or_contaminated_requests(self):
        for value in ("0", "-1", "nan", "1.5", "2147483648", "", "--yaw"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                canvas_profile_frames(["--profile-frames", value])
        with self.assertRaises(ValueError):
            canvas_profile_frames(["--profile-frames"])
        for flag in ("--auto-screenshot", "--auto-record", "--capture-frame",
                     "--sweep-frames", "--sweep-yaw", "--sweep-pan"):
            with self.subTest(flag=flag), self.assertRaisesRegex(ValueError, "combined"):
                canvas_profile_frames(["--profile-frames=300", f"{flag}=1"])

    def test_bounded_measurements_reject_partial_invalid_and_unwarmed_series(self):
        report = MagicMock(recorded_frames=300, frame_times_ms=[10.0] * 300)
        report.steady_frame_times_ms.return_value = [10.0] * 240
        self.assertIsNone(frame_measurement_failure(report, 300))
        self.assertIn("frame count", frame_measurement_failure(report, 301))
        report.frame_times_ms.pop()
        self.assertIn("frame count", frame_measurement_failure(report, 300))
        for value in (0, -1, float("nan"), float("inf")):
            report.frame_times_ms = [10.0] * 299 + [value]
            self.assertIn("nonpositive or nonfinite", frame_measurement_failure(report, 300))
        report.frame_times_ms = [10.0] * 300
        report.steady_frame_times_ms.return_value = []
        self.assertIn("steady-frame", frame_measurement_failure(report, 300))

    def test_frame_sweep_requires_capture_and_a_positive_shot_count(self):
        self.assertTrue(static_canvas_frame_sweep(self.ARGS))
        self.assertTrue(static_canvas_frame_sweep([*self.ARGS, "--auto-rotate"]))
        for args in (["--sweep-frames", "2", "480"],
                     ["--auto-screenshot=0", "--sweep-frames", "2", "480"],
                     [*self.ARGS, "--sweep-frames", "0.9", "480"]):
            self.assertFalse(static_canvas_frame_sweep(args))

    def test_optional_capture_and_inline_sweep_arguments_match_demo_semantics(self):
        for args in (["--auto-screenshot", "--sweep-frames", "2", "480"],
                     ["--sweep-frames=2,480", "--auto-screenshot"],
                     ["--auto-screenshot=6", "--sweep-frames=2,480"],
                     [*self.ARGS, "--sweep-yaw=0,3,0", "--sweep-pan=0,0,1,1,-1"]):
            with self.subTest(args=args):
                self.assertTrue(static_canvas_frame_sweep(args))
                self.assertIsNotNone(self.mismatch(RunWitness(), args))
        self.assertFalse(static_canvas_frame_sweep(
            [*self.ARGS, "--auto-screenshot=0", "--auto-screenshot"]))
        self.assertTrue(static_canvas_frame_sweep(
            [*self.ARGS, "--auto-screenshot=0", "--auto-screenshot", "6"]))
        self.assertFalse(static_canvas_frame_sweep([*self.ARGS, "--sweep-frames=0,480"]))

    def test_invalid_sweep_arguments_are_refused(self):
        for extra in (["--sweep-frames=2"], ["--sweep-frames=nan,480"],
                      ["--sweep-frames", "2"], ["--sweep-pan=0,0,0,0,inf"]):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                static_canvas_frame_sweep([*self.ARGS, *extra])

    def test_realized_zoom_is_checked_without_assuming_requested_fraction(self):
        self.assertIsNone(self.mismatch(witnessed(yaw=0)))
        self.assertIsNone(self.mismatch(witnessed(yaw=30), self.ARGS[2:]))

    def test_moving_capture_modes_are_not_misclassified_as_static(self):
        for extra in (["--sweep-yaw", "0", "3.14", "4"],
                      ["--sweep-pan", "0", "0", "10", "10", "4"],
                      ["--full-rotate"]):
            self.assertIsNone(self.mismatch(RunWitness(), [*self.ARGS, *extra]))
        self.assertIsNone(self.mismatch(RunWitness(), ["--auto-screenshot", "6"]))

    def test_yaw_movement_wrong_pose_and_missing_samples_fail(self):
        for sample in (witnessed(yaw=20), witnessed(yaw=0, last=1),
                       witnessed(yaw=0, travel=360), witnessed(yaw=0, samples=0),
                       witnessed(yaw=0, travel=float("nan")),
                       witnessed(yaw=0, travel=-1), RunWitness()):
            with self.subTest(sample=sample):
                self.assertIsNotNone(self.mismatch(sample))

    def test_zoom_movement_return_excursions_and_missing_ranges_fail(self):
        for sample in (witnessed(yaw=0, zoom_last=1),
                       witnessed(yaw=0, zoom_min=1), witnessed(yaw=0, zoom_max=32),
                       witnessed(yaw=0, zoom_min=None, zoom_max=None),
                       witnessed(yaw=0, zoom_min=5, zoom_max=3),
                       witnessed(yaw=0, zoom_max=float("inf"))):
            with self.subTest(sample=sample):
                self.assertIn("zoom", self.mismatch(sample))

    def test_perf_grid_checks_available_bounds_but_can_read_legacy_endpoints(self):
        self.assertIn("zoom range", yaw_pose_mismatch(
            "IRPerfGrid", ["--yaw", "0"], witnessed(yaw=0, zoom_min=1)))
        self.assertIsNone(yaw_pose_mismatch(
            "IRPerfGrid", ["--yaw", "0"],
            witnessed(yaw=0, zoom_min=None, zoom_max=None)))

    def test_runner_rejects_bad_pose_before_producing_summary(self):
        launched_ns = 1_700_000_000_000_000_000
        cases = (("min=4.000 max=4.000", None, True),
                 ("min=1.000 max=4.000", "zoom range", False),
                 ("min=4.000 max=32.000", "zoom range", False),
                 ("min=nan max=4.000", "all-frame", False),
                 ("min=4..000 max=4.000", "all-frame", False),
                 (None, "all-frame", False))
        cases = [(bounds, reason, accepted, None, False) for bounds, reason, accepted in cases]
        cases += [("min=4.000 max=4.000", None, failure is None, failure, True)
                  for failure in (None, "frame count", "nonpositive or nonfinite")]
        for bounds, reason, accepted, failure, bounded in cases:
            with self.subTest(bounds=bounds, failure=failure), \
                    tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                demo = root / "build/creations/demos/canvas_stress"
                demo.mkdir(parents=True)
                (demo / "IRCanvasStress").write_bytes(b"fixture executable")
                (demo / "shaders").mkdir()
                (demo / "scripts").mkdir()
                (demo / "save_files").mkdir()
                output = root / "results"
                text = WITNESSED_REPORT.replace("-135.000", "0.000")
                range_line = "Camera zoom range: min=4.000 max=4.000\n"
                text = text.replace(range_line, f"Camera zoom range: {bounds}\n" if bounds else "")
                text = text.replace("maxDropped=7", "maxDropped=0")
                if failure == "frame count":
                    text = text.replace("19.000 18.000 18.000\n", "19.000\n")
                elif failure:
                    text = text.replace("19.000 18.000 18.000\n", "19.000 0.000 18.000\n")
                arguments = (["--auto-profile", "--profile-frames", "8", "--no-auto-rotate",
                              "--yaw", "0"] if bounded else self.ARGS)

                def capture(command, repo, log, binary, seconds, delay):
                    log.write_text("ir-run: QUIET=guarded exe=IRCanvasStress\nRESULT=CLEAN\n")
                    report = demo / "save_files/profile_report.txt"
                    report.write_text(text)
                    os.utime(report, ns=(launched_ns, launched_ns + 1_000_000_000))
                    return 0, None

                with (
                    patch("repeat_profile.__file__", str(root / "scripts/perf/repeat_profile.py")),
                    patch.dict("os.environ", {"IRREDEN_BUILD_DIR": str(root / "build")}),
                    patch("sys.argv", ["repeat_profile.py", "--target", "IRCanvasStress",
                                       "--output", str(output), "--repeats", "1", "--",
                                       *arguments]),
                    patch("repeat_profile.subprocess.check_output", return_value="fixture"),
                    patch("repeat_profile.platform.platform", return_value="fixture host"),
                    patch("repeat_profile.host_power_source", return_value=None),
                    patch("repeat_profile.host_battery_percent", return_value=None),
                    patch("repeat_profile.time.time_ns", return_value=launched_ns),
                    patch("repeat_profile.run_profile", side_effect=capture),
                    patch("sys.stdout", new_callable=io.StringIO) as stdout,
                ):
                    self.assertEqual(main(), 0 if accepted else 1, stdout.getvalue())
                self.assertEqual((output / "summary.md").exists(), accepted)
                self.assertTrue((output / "run-1.txt").exists())
                run = json.loads((output / "manifest.json").read_text())["runs"][0]
                self.assertEqual(run["quiet"], "guarded")
                if failure:
                    self.assertIn(failure, run["measurement_failure"])
                elif bounded:
                    self.assertIsNone(run["measurement_failure"])
                if reason:
                    self.assertIn(reason, run["yaw_pose_mismatch"])
                else:
                    self.assertIsNone(run["yaw_pose_mismatch"])
                self.assertEqual(run["zoom_first"], run["zoom_last"])
                self.assertEqual(run["zoom_range_present"], bounds is not None)
                if reason == "all-frame":
                    self.assertIsNone(run["zoom_min"])
                else:
                    self.assertEqual(run["zoom_min"], float(bounds.split()[0][4:]))


class SummaryRun:
    """Runs main() once over a fixture report and returns its summary.md."""

    def summary(self, text):
        launched_ns = 1_700_000_000_000_000_000
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            demo = root / "build/creations/demos/canvas_stress"
            demo.mkdir(parents=True)
            (demo / "IRCanvasStress").write_bytes(b"fixture executable")
            for name in ("shaders", "scripts", "save_files"):
                (demo / name).mkdir()
            output = root / "results"

            def capture(command, repo, log, binary, seconds, delay):
                log.write_text("ir-run: QUIET=guarded exe=IRCanvasStress\nRESULT=CLEAN\n")
                report = demo / "save_files/profile_report.txt"
                report.write_text(text)
                os.utime(report, ns=(launched_ns, launched_ns + 1_000_000_000))
                return 0, None

            with (
                patch("repeat_profile.__file__", str(root / "scripts/perf/repeat_profile.py")),
                patch.dict("os.environ", {"IRREDEN_BUILD_DIR": str(root / "build")}),
                patch("sys.argv", ["repeat_profile.py", "--target", "IRCanvasStress",
                                   "--output", str(output), "--repeats", "1", "--",
                                   "--auto-profile", "--profile-frames", "8",
                                   "--no-auto-rotate", "--yaw", "0"]),
                patch("repeat_profile.subprocess.check_output", return_value="fixture"),
                patch("repeat_profile.platform.platform", return_value="fixture host"),
                patch("repeat_profile.host_power_source", return_value=None),
                patch("repeat_profile.host_battery_percent", return_value=None),
                patch("repeat_profile.time.time_ns", return_value=launched_ns),
                patch("repeat_profile.run_profile", side_effect=capture),
                patch("sys.stdout", new_callable=io.StringIO) as stdout,
            ):
                self.assertEqual(main(), 0, stdout.getvalue())
            return (output / "summary.md").read_text()

    def base_report(self):
        return WITNESSED_REPORT.replace("-135.000", "0.000").replace("maxDropped=7", "maxDropped=0")


class SummaryFrameSplitTest(SummaryRun, unittest.TestCase):
    def test_each_row_of_the_split_is_listed_with_its_mean_and_run_range(self):
        text = self.base_report().replace(
            "--- GPU stage timing ---\n", FRAME_SPLIT_SECTION + "--- GPU stage timing ---\n"
        )
        rows = {line.split("|")[1].strip(): line for line in self.summary(text).splitlines()
                if line.startswith("| frame split")}
        self.assertEqual(
            sorted(rows),
            sorted(f"frame split {term}" for term in
                   ("INPUT", "UPDATE", "RENDER", "GPU", "Pacing", "Remainder")),
        )
        self.assertIn("| 10.300 | 10.300–10.300 |", rows["frame split UPDATE"])
        self.assertIn("| 11.840 |", rows["frame split Remainder"])

    def test_a_report_without_the_split_lists_no_rows(self):
        self.assertNotIn("frame split", self.summary(self.base_report()))

    def test_an_unavailable_gpu_row_is_not_listed_and_the_remainder_says_what_it_holds(self):
        text = self.base_report().replace(
            "--- GPU stage timing ---\n",
            FRAME_SPLIT_SECTION.replace(
                "GPU            18.210     39.07%\n", "GPU         unavailable\n"
            ).replace("25.40%\n", "25.40%  includes GPU time\n")
            + "--- GPU stage timing ---\n",
        )
        summary = self.summary(text)
        self.assertNotIn("frame split GPU", summary)
        self.assertIn("frame split Remainder (includes GPU time)", summary)


class YawSweepTest(unittest.TestCase):
    FULL_TURN = ["--yaw-step", "0.020943951"]

    def mismatch(self, demo_args, **witness):
        return yaw_pose_mismatch("IRPerfGrid", demo_args, witnessed(**witness))

    def test_frame_n_renders_at_yaw_plus_n_minus_one_steps(self):
        self.assertEqual(requested_yaw_step(self.FULL_TURN), 0.020943951)
        self.assertEqual(requested_yaw_step(["--yaw", "1"]), 0.0)
        self.assertIsNone(self.mismatch(self.FULL_TURN, yaw=0.0, last=-1.2, travel=358.8))
        self.assertIsNone(self.mismatch(self.FULL_TURN, yaw=0.0, last=358.8, travel=358.8))
        offset = ["--yaw", "0.010471976", *self.FULL_TURN]
        self.assertIsNone(self.mismatch(offset, yaw=0.6, last=-0.6, travel=358.8))
        backwards = ["--yaw-step=-0.020943951"]
        self.assertIsNone(self.mismatch(backwards, yaw=0.0, last=1.2, travel=358.8))

    def test_a_sweep_that_stalled_or_ran_a_different_window_fails(self):
        stalled = self.mismatch(self.FULL_TURN, yaw=0.0, last=-1.2, travel=100.0)
        self.assertIn("yawed 100.000 deg over 300 frames", stalled)
        self.assertIn("is 358.800 deg", stalled)
        longer = self.mismatch(self.FULL_TURN, yaw=0.0, last=-1.2, travel=358.8, samples=301)
        self.assertIn("last rendered frame should be at", longer)
        self.assertIn("301 frames); it was at -1.200 deg", longer)
        unmoved = self.mismatch(self.FULL_TURN, yaw=0.0, last=0.0, travel=0.0)
        self.assertIn("last rendered frame should be at 358.800 deg", unmoved)

    def test_a_sweep_must_have_sampled_the_overflow_lane(self):
        idle = witnessed(yaw=0.0, last=-1.2, travel=358.8, overflow_samples=0)
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", self.FULL_TURN, idle))

    def test_the_window_is_the_one_auto_profile_asked_for(self):
        args = ["--auto-profile", "300", *self.FULL_TURN]
        short = self.mismatch(args, yaw=0.0, last=142.8, travel=142.8, samples=120)
        self.assertIn("witnessed 120 frames; --auto-profile asked for 300", short)
        self.assertIsNone(self.mismatch(args, yaw=0.0, last=-1.2, travel=358.8))
        self.assertEqual(requested_frames(["--auto-profile", "--yaw", "1"]), 300)
        self.assertEqual(requested_frames(["--auto-profile=75"]), 75)
        self.assertIsNone(requested_frames(["--zoom", "4"]))

    def test_a_fixed_pose_requires_the_exact_profile_window(self):
        args = ["--auto-profile", "301", "--yaw", "0.785398163"]
        self.assertIsNone(self.mismatch(args, yaw=45.0, last=45.0, travel=0.0, samples=301))
        short = self.mismatch(args, yaw=45.0, last=45.0, travel=0.0, samples=300)
        self.assertIn("witnessed 300 frames; --auto-profile asked for 301", short)

    def test_travel_is_modelled_with_the_witnesss_wrap(self):
        # 3.3 rad a frame is a 170.92 degree step the short way round.
        wide = ["--yaw-step", "3.3"]
        self.assertIsNone(self.mismatch(wide, yaw=0.0, last=264.728, travel=8375.275, samples=50))
        unwrapped = self.mismatch(wide, yaw=0.0, last=264.728, travel=9264.7, samples=50)
        self.assertIn("is 8375.27", unwrapped)

    def test_a_sweep_that_only_lands_on_cardinals_need_not_sample_the_lane(self):
        quarter = ["--yaw-step", "1.5707963267948966"]
        idle = witnessed(yaw=0.0, last=90.0, travel=810.0, samples=10, overflow_samples=0)
        self.assertIsNone(overflow_failure("IRPerfGrid", quarter, idle))

    def test_a_first_frame_pose_is_checked_and_its_jump_counts_as_travel(self):
        held = ["--yaw", "0.816814", "--yaw-first-frame=0"]
        self.assertIsNone(self.mismatch(held, yaw=0.0, last=46.8, travel=46.8, samples=75))
        same = ["--yaw", "0.816814", "--yaw-first-frame", "0.816814"]
        self.assertIsNone(self.mismatch(same, yaw=46.8, last=46.8, travel=0.0, samples=75))
        ignored = self.mismatch(held, yaw=46.8, last=46.8, travel=0.0, samples=75)
        self.assertIn("first rendered frame should be at 0.000 deg", ignored)
        self.assertIn("--yaw-first-frame 0.0 rad", ignored)
        # A held pose gets the static tolerance: 0.04 degrees of drift is refused.
        drifted = self.mismatch(held, yaw=0.0, last=46.8, travel=46.84, samples=75)
        self.assertIn("yawed 46.840", drifted)
        swept = ["--yaw", "0", "--yaw-step", "0.020943951", "--yaw-first-frame=1.5707963"]
        # 90 degrees, then 1.2, 2.4, 3.6: 88.8 across the jump and 1.2 twice after it.
        self.assertIsNone(self.mismatch(swept, yaw=90.0, last=3.6, travel=91.2, samples=4))
        short = self.mismatch(swept, yaw=90.0, last=3.6, travel=3.6, samples=4)
        self.assertIn("yawed 3.600 deg", short)

    def test_the_overflow_lane_is_demanded_only_of_a_predictable_rotated_run(self):
        held = ["--yaw", "0.816814", "--yaw-first-frame=0"]
        idle = witnessed(yaw=0.0, last=46.8, travel=46.8, overflow_samples=0)
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", held, idle))
        rotated_first = ["--yaw", "0", "--yaw-first-frame=0.816814"]
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", rotated_first, idle))
        cardinal = ["--yaw", "0", "--yaw-first-frame=0"]
        self.assertIsNone(overflow_failure("IRPerfGrid", cardinal, witnessed(overflow_samples=0)))
        # A run the tool cannot predict is not failed for it.
        self.assertIsNone(overflow_failure("IRCanvasStress", self.FULL_TURN, idle))
        table = ["--yaw-ramp", "--auto-screenshot", "4", *self.FULL_TURN]
        self.assertIsNone(overflow_failure("IRPerfGrid", table, idle))

    def test_the_pivot_the_flags_ask_for_is_the_pivot_that_rendered(self):
        pinned, default = witnessed(pinned=300), witnessed(pinned=0)
        for args in (self.FULL_TURN, ["--yaw", "1", "--pivot-origin"], ["--yaw-first-frame=0"]):
            self.assertIsNone(pivot_mismatch("IRPerfGrid", args, pinned))
            self.assertIn("the flags ask for 300", pivot_mismatch("IRPerfGrid", args, default))
        for args in (["--yaw", "1"], [*self.FULL_TURN, "--default-pivot"]):
            self.assertIsNone(pivot_mismatch("IRPerfGrid", args, default))
            self.assertIn("the flags ask for 0", pivot_mismatch("IRPerfGrid", args, pinned))
        self.assertIsNone(pivot_mismatch("IRPerfGrid", self.FULL_TURN, witnessed()))
        self.assertIsNone(pivot_mismatch("IRCanvasStress", self.FULL_TURN, default))

    def test_a_step_the_check_cannot_compare_is_refused(self):
        with self.assertRaises(ValueError):
            requested_yaw_step(["--yaw-step", "nan"])


class OverflowWitnessTest(unittest.TestCase):
    ROTATED = ["--yaw", "0.785398163"]

    def test_a_dropping_run_is_refused_with_its_count_and_cap(self):
        reason = overflow_failure("IRPerfGrid", self.ROTATED, witnessed(dropped=9))
        self.assertIn("dropped up to 9 entries", reason)
        self.assertIn("cap 1048576", reason)

    def test_an_absent_counter_is_a_failure_never_a_zero(self):
        for target in ("IRPerfGrid", "IRCanvasStress"):
            self.assertIn("witnessed no per-axis", overflow_failure(target, [], RunWitness()))

    def test_a_rotated_pose_must_have_sampled_the_lane_and_a_cardinal_need_not(self):
        idle = witnessed(overflow_samples=0)
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", self.ROTATED, idle))
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", ["--yaw", "-0.5"], idle))
        # 0.785 degrees, the pose a degrees reading of --yaw 0.785398163 renders.
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", ["--yaw", "0.0137"], idle))
        self.assertIn("never sampled", overflow_failure("IRPerfGrid", ["--yaw", "1.5710"], idle))
        self.assertIsNone(overflow_failure("IRPerfGrid", ["--yaw", "0.00005"], idle))

        for cardinal in ("0", "1.5707963", "-1.5707963", "3.14159265"):
            self.assertIsNone(overflow_failure("IRPerfGrid", ["--yaw", cardinal], idle))
        self.assertIsNone(overflow_failure("IRPerfGrid", self.ROTATED, witnessed()))

    def test_the_deadband_is_the_engines(self):
        camera = (
            Path(__file__).resolve().parents[2] / "engine/render/include/irreden/render/camera.hpp"
        ).read_text()
        literal = f"{RESIDUAL_YAW_DEADBAND_RAD:.0e}".replace("e-0", "e-")
        self.assertIn(f"kResidualYawDeadband = {literal}f;", camera)

    def test_the_manifest_records_what_was_witnessed(self):
        checks = witness_checks("IRPerfGrid", self.ROTATED, witnessed(dropped=9))
        self.assertIsNone(checks["yaw_pose_mismatch"])
        self.assertIn("dropped", checks["overflow_failure"])
        self.assertEqual(
            (checks["yaw_first_deg"], checks["overflow_max_dropped"], checks["overflow_samples"]),
            (45.0, 9, 299),
        )
        self.assertEqual((checks["zoom_first"], checks["zoom_last"]), (4.0, 4.0))

    def test_an_unwitnessed_pose_prints_as_unwitnessed_not_as_a_crash(self):
        absent = witness_checks("IRCanvasStress", [], RunWitness())
        self.assertEqual(pose_text(absent), "unwitnessed")
        self.assertEqual(
            pose_text(witness_checks("IRPerfGrid", self.ROTATED, witnessed())), "45.000 (0.000)"
        )


class EngineLoggedTest(unittest.TestCase):
    def test_a_build_with_logging_compiled_out_is_told_apart(self):
        self.assertTrue(engine_logged("[EngineLog] [info] Clean shutdown complete.\n"))
        self.assertTrue(engine_logged("[ClientLog] [info] Auto-profile\n"))
        self.assertFalse(engine_logged("ir-run: RESULT=CLEAN exe=IRPerfGrid exit=0\n"))


class InputLatencySummaryTest(SummaryRun, unittest.TestCase):
    def row(self, name, input_mean, in_flight=0, measured=True):
        row = CellReport(cell_id=name)
        if not measured:
            row.input_latency = InputLatency(end_event=INPUT_LATENCY_NOT_MEASURED)
            return row
        row.input_latency = InputLatency(
            end_event="gpu-complete", steady_frames=90, samples=90,
            metrics={"input_to_present": LatencyMetric(input_mean, input_mean + 5, input_mean + 6),
                     "submit_to_present": LatencyMetric(3.0, 4.0, 5.0)},
            max_frames_in_flight=in_flight, clock_mapping_error_ms=0.0005,
        )
        return row

    def test_each_measured_row_lists_its_mean_and_p99_per_run(self):
        metrics = input_latency_metrics([self.row("run-1", 9.0), self.row("run-2", 11.0)])
        self.assertEqual(metrics["input_to_present mean"], [9.0, 11.0])
        self.assertEqual(metrics["input_to_present p99"], [14.0, 16.0])
        self.assertEqual(metrics["submit_to_present mean"], [3.0, 3.0])
        self.assertNotIn("cursor_to_present mean", metrics)

    def test_an_unmeasured_run_lists_no_latency_as_zero(self):
        rows = [self.row("run-1", 9.0), self.row("run-2", 0.0, measured=False)]
        self.assertEqual(input_latency_metrics(rows), {})
        text = "\n".join(input_latency_lines(rows))
        self.assertIn(
            "| run-1 | gpu-complete | 90 / 90 | 0 | not measured | not measured | 0.0005 |",
            text,
        )
        self.assertIn(
            "| run-2 | not measured | n/a | not measured | n/a | n/a | n/a |",
            text,
        )

    def test_drawable_wait_is_listed_only_when_every_run_measured_it(self):
        presented = [self.row("run-1", 9.0), self.row("run-2", 11.0)]
        for row, wait in zip(presented, (1.0, 2.0)):
            row.input_latency.metrics["presented_drawable_wait"] = LatencyMetric(
                wait, wait + 1, wait + 2)
        metrics = input_latency_metrics(presented)
        self.assertEqual(metrics["presented_drawable_wait mean"], [1.0, 2.0])
        self.assertEqual(metrics["presented_drawable_wait p99"], [2.0, 3.0])
        mixed = [presented[0], self.row("offscreen", 10.0)]
        self.assertNotIn("presented_drawable_wait mean", input_latency_metrics(mixed))

    def test_reports_without_the_section_add_nothing(self):
        self.assertEqual(input_latency_lines([CellReport(cell_id="old")]), [])
        self.assertEqual(input_latency_metrics([CellReport(cell_id="old")]), {})

    def test_the_summary_carries_the_parsed_section(self):
        text = self.base_report().replace(
            "--- GPU stage timing ---\n", INPUT_LATENCY_SECTION + "--- GPU stage timing ---\n"
        )
        summary = self.summary(text)
        self.assertIn("| input_to_present mean | 12.000 | 12.000–12.000 |", summary)
        self.assertIn("| frame_start_to_submit p99 | 4.000 |", summary)
        self.assertIn(
            "| run-1 | gpu-complete | 5 / 6 | 0 | 40.00% (0-3) | 0=2 4=3 | 0.0001 |",
            summary,
        )


class DeviceCounterSummaryTest(unittest.TestCase):
    def report(self, supported, staged, peak):
        row = CellReport(cell_id="run")
        row.device_counters_supported = supported
        if supported:
            row.device_counters = {
                "bufferStagedPatches": DeviceCounter(int(staged * 300), staged, int(staged) + 2),
                "bufferMidFrameWaits": DeviceCounter(0, 0.0, 0),
            }
        row.gpu_process_peak_bytes = peak
        return row

    def test_counters_and_peak_are_summarised_across_runs(self):
        text = "\n".join(device_counter_lines(
            [self.report(True, 6.0, 2**30), self.report(True, 8.0, 3 * 2**30)]))
        self.assertIn("| bufferStagedPatches | 7.000 | 6.000–8.000 | 10 | 2100.0 |", text)
        self.assertIn("| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |", text)
        self.assertIn("| sampled at each frame end | 2048.0 | 1024.0–3072.0 |", text)

    def test_an_unsupported_backend_is_never_a_row_of_zeros(self):
        text = "\n".join(device_counter_lines([self.report(False, 0.0, 0)]))
        self.assertIn("unsupported by this backend", text)
        self.assertNotIn("bufferStagedPatches", text)
        self.assertNotIn("allocation peak", text)

    def test_reports_without_the_section_add_nothing(self):
        self.assertEqual(device_counter_lines([CellReport(cell_id="old")]), [])

    def test_a_command_buffer_error_refuses_the_run(self):
        report = self.report(True, 0.0, 0)
        report.device_counters["commandBufferErrors"] = DeviceCounter(1, 0.0, 1)
        self.assertIn("1 command-buffer error", device_error_failure(report))

    def test_zero_command_buffer_errors_are_healthy(self):
        report = self.report(True, 0.0, 0)
        report.device_counters["commandBufferErrors"] = DeviceCounter(0, 0.0, 0)
        self.assertIsNone(device_error_failure(report))


class PercentileTest(unittest.TestCase):
    def test_matches_the_report_writers_index_rule(self):
        frames = [float(value) for value in range(1, 226)]
        self.assertEqual(percentile(frames, 99), 223.0)
        self.assertEqual(percentile(frames, 95), 214.0)
        self.assertEqual(percentile([7.0], 99), 7.0)
        self.assertEqual(percentile(list(reversed(frames)), 99), 223.0)


class HostPowerTest(unittest.TestCase):
    def read(self, system, output=None, error=None):
        with (
            patch("repeat_profile.platform.system", return_value=system),
            patch("repeat_profile.subprocess.check_output", return_value=output, side_effect=error),
        ):
            return host_power_source()

    def test_reads_the_source_pmset_names(self):
        battery = "Now drawing from 'Battery Power'\n -InternalBattery-0\t91%; discharging\n"
        self.assertEqual(self.read("Darwin", battery), "Battery Power")
        self.assertEqual(self.read("Darwin", "Now drawing from 'AC Power'\n"), "AC Power")

    def test_battery_charge_is_read_beside_the_source(self):
        reports = {
            "Now drawing from 'Battery Power'\n -InternalBattery-0 (id=1)\t91%; discharging\n": 91,
            "Now drawing from 'AC Power'\n": None,
        }
        for report, charge in reports.items():
            with (
                patch("repeat_profile.platform.system", return_value="Darwin"),
                patch("repeat_profile.subprocess.check_output", return_value=report),
            ):
                self.assertEqual(host_battery_percent(), charge)

    def test_load_is_a_number_or_none_where_the_platform_has_none(self):
        # create=True: native-Windows os has no getloadavg to patch.
        with patch("repeat_profile.os.getloadavg", create=True,
                   return_value=(19.414, 13.0, 9.0)):
            self.assertEqual(host_load(), 19.41)
        with patch("repeat_profile.os.getloadavg", create=True,
                   side_effect=OSError("unobtainable")):
            self.assertIsNone(host_load())

    def test_unknown_is_none_never_a_guess(self):
        self.assertIsNone(self.read("Linux", "Now drawing from 'AC Power'\n"))

    def test_windows_reads_the_ac_line_status(self):
        statuses = {
            (1, 128, 255): ("AC Power", None),
            (1, 8, 97): ("AC Power", 97),
            (0, 1, 64): ("Battery Power", 64),
            (255, 128, 255): (None, None),
            (1, 0, 255): ("AC Power", None),
        }
        for status, (source, charge) in statuses.items():
            with patch("repeat_profile.windows_power_status", return_value=status):
                self.assertEqual(host_power_source(), source, status)
                self.assertEqual(host_battery_percent(), charge, status)

    def test_windows_status_is_only_read_on_windows(self):
        with patch("repeat_profile.platform.system", return_value="Linux"):
            self.assertIsNone(windows_power_status())
        self.assertIsNone(self.read("Darwin", "unexpected"))
        self.assertIsNone(self.read("Darwin", error=OSError("no pmset")))


class BuildTreeTest(unittest.TestCase):
    def test_build_type_comes_from_the_cache_and_is_none_when_unknown(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            self.assertIsNone(cmake_build_type(tree))
            cache = tree / "CMakeCache.txt"
            cache.write_text("CMAKE_BUILD_TYPE_INIT:STRING=Debug\nCMAKE_BUILD_TYPE:STRING=Release\n")
            self.assertEqual(cmake_build_type(tree), "Release")
            cache.write_text("CMAKE_BUILD_TYPE:STRING=\n")
            self.assertIsNone(cmake_build_type(tree))

    def test_source_dir_comes_from_the_cache_so_a_foreign_tree_records_its_own_commit(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary) / "build"
            tree.mkdir()
            fallback = Path(temporary) / "caller"
            self.assertEqual(cmake_source_dir(tree, fallback), fallback)
            source = Path(temporary) / "scratch-worktree"
            source.mkdir()
            (tree / "CMakeCache.txt").write_text(
                f"CMAKE_BUILD_TYPE:STRING=Debug\nCMAKE_HOME_DIRECTORY:INTERNAL={source}\n"
            )
            self.assertEqual(cmake_source_dir(tree, fallback), source.resolve())

    def test_demo_binary_falls_back_to_the_windows_exe_suffix(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            demo = tree / "creations/demos/perf_grid"
            demo.mkdir(parents=True)
            self.assertEqual(demo_binary(tree, "IRPerfGrid"), demo / "IRPerfGrid.exe")
            (demo / "IRPerfGrid").write_bytes(b"")
            self.assertEqual(demo_binary(tree, "IRPerfGrid"), demo / "IRPerfGrid")


class ManifestEnvironmentTest(unittest.TestCase):
    def test_records_only_allowlisted_raw_values_inherited_by_the_child(self):
        launched_ns = 1_700_000_000_000_000_000
        names = (
            "IR_PERAXIS_SURFACE_LIGHTING", "IR_PERAXIS_VISIBILITY_PREPASS",
            "IR_PERAXIS_VISIBILITY_STATS", "IR_PERAXIS_OVERFLOW_DISABLE",
            "IR_PERAXIS_OVERFLOW_CENSUS", "IR_PERAXIS_OVERFLOW_REJECT_DISABLE",
            "IR_OVERFLOW_LIGHTING_DISABLE", "IR_OVERFLOW_FOG_DISABLE", "IR_OVERFLOW_COUNT_LOG",
            "IR_GATHER_FILTER_DIAGNOSTIC",
        )
        values = (None, "", "0", "1", " enabled \n")
        cases = [dict.fromkeys(names, None)] + [
            {name: values[(index + offset) % len(values)] for index, name in enumerate(names)}
            for offset in range(len(values))
        ]
        for expected in cases:
            with self.subTest(values=expected), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                demo = root / "build/creations/demos/canvas_stress"
                demo.mkdir(parents=True)
                (demo / "IRCanvasStress").write_bytes(b"fixture executable")
                (demo / "shaders").mkdir()
                (demo / "scripts").mkdir()
                (demo / "save_files").mkdir()
                output = root / "results"
                environment = {
                    "IRREDEN_BUILD_DIR": str(root / "build"),
                    "UNRELATED_SECRET": "private-value-not-for-manifest",
                    "IR_PERAXIS_SECRET": "private-value-not-for-manifest",
                    "IR_PERAXIS_VISIBILITY_PREPASS_TOKEN": "private-value-not-for-manifest",
                }
                environment.update({name: value for name, value in expected.items()
                                    if value is not None})
                inherited = []
                portable_source = (Path("/") / "Users" / "sampleuser" / "src"
                                   / "IrredenEngine" / ".claude" / "worktrees" / "fixture")

                def launch(command, **kwargs):
                    child_env = kwargs.get("env")
                    if child_env is None:
                        child_env = os.environ
                    inherited.append({name: child_env.get(name) for name in names})
                    self.assertEqual(child_env["UNRELATED_SECRET"], environment["UNRELATED_SECRET"])
                    kwargs["stdout"].write("RESULT=CLEAN\n")
                    report = demo / "save_files/profile_report.txt"
                    report.write_text(
                        WITNESSED_REPORT.replace("maxDropped=7", "maxDropped=0"))
                    os.utime(report, ns=(launched_ns, launched_ns + 1_000_000_000))
                    process = MagicMock()
                    process.__enter__.return_value = process
                    process.wait.return_value = 0
                    return process

                with (
                    patch("repeat_profile.__file__", str(root / "scripts/perf/repeat_profile.py")),
                    patch.dict(os.environ, environment, clear=True),
                    patch("sys.argv", ["repeat_profile.py", "--target", "IRCanvasStress",
                                       "--output", str(output), "--repeats", "1", "--",
                                       "--auto-profile"]),
                    patch("repeat_profile.subprocess.check_output", return_value="fixture"),
                    patch("repeat_profile.cmake_source_dir", return_value=portable_source),
                    patch("repeat_profile.platform.platform", return_value="fixture host"),
                    patch("repeat_profile.host_power_source", return_value=None),
                    patch("repeat_profile.host_battery_percent", return_value=None),
                    patch("repeat_profile.time.time_ns", return_value=launched_ns),
                    patch("repeat_profile.subprocess.Popen", side_effect=launch),
                    patch("sys.stdout", new_callable=io.StringIO) as stdout,
                ):
                    self.assertEqual(main(), 0, stdout.getvalue())
                manifest_text = (output / "manifest.json").read_text()
                manifest = json.loads(manifest_text)
                recorded = manifest["render_environment"]
                self.assertEqual(recorded, expected)
                self.assertEqual(manifest["source_dir"], "<worktree>")
                self.assertNotIn(str(portable_source), manifest_text)
                self.assertEqual(inherited, [recorded])
                self.assertNotIn("private-value-not-for-manifest", manifest_text)
                self.assertNotIn("UNRELATED_SECRET", manifest_text)
                self.assertNotIn("IR_PERAXIS_SECRET", manifest_text)
                self.assertNotIn("IR_PERAXIS_VISIBILITY_PREPASS_TOKEN", manifest_text)


class QuietGuardTest(unittest.TestCase):
    """What --quiet-guard gives a run, and what each guard verdict does to it."""

    def profile(self, *flags, quiet="guarded", log="", exit_code=0, fresh=True):
        """main()'s exit, the guard each launch saw, the manifest, stdout and whether a summary."""
        launched_ns = 1_700_000_000_000_000_000
        seen = []
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            demo = root / "build/creations/demos/canvas_stress"
            for name in ("shaders", "scripts", "save_files"):
                (demo / name).mkdir(parents=True)
            (demo / "IRCanvasStress").write_bytes(b"fixture executable")
            report = demo / "save_files/profile_report.txt"
            report.write_text(WITNESSED_REPORT.replace("maxDropped=7", "maxDropped=0"))
            stamp = launched_ns + (1_000_000_000 if fresh else -1_000_000_000)
            os.utime(report, ns=(stamp, stamp))
            output = root / "results/moving/round-3"

            def launch(command, **kwargs):
                seen.append((command, (kwargs.get("env") or os.environ).get("IR_QUIET_GUARD")))
                kwargs["stdout"].write(
                    f"{log}ir-run: QUIET={quiet} exe=x\n"
                    + ("ir-run: RESULT=CLEAN\n" if exit_code == 0
                       else f"ir-run: RESULT=HOST-NOT-QUIET exe=x exit={exit_code}\n"))
                process = MagicMock()
                process.__enter__.return_value = process
                process.wait.return_value = exit_code
                return process

            environment = {name: value for name, value in os.environ.items()
                           if name != "IR_QUIET_GUARD"}
            environment["IRREDEN_BUILD_DIR"] = str(root / "build")
            with (
                patch("repeat_profile.__file__", str(root / "scripts/perf/repeat_profile.py")),
                patch.dict(os.environ, environment, clear=True),
                patch("sys.argv", ["repeat_profile.py", "--target", "IRCanvasStress", *flags,
                                   "--output", str(output), "--repeats", "2", "--",
                                   "--auto-profile"]),
                patch("repeat_profile.subprocess.check_output", return_value="fixture"),
                patch("repeat_profile.platform.platform", return_value="fixture host"),
                patch("repeat_profile.host_power_source", return_value=None),
                patch("repeat_profile.host_battery_percent", return_value=None),
                patch("repeat_profile.time.time_ns", return_value=launched_ns),
                patch("repeat_profile.subprocess.Popen", side_effect=launch),
                patch("sys.stdout", new_callable=io.StringIO) as stdout,
            ):
                code = main()
            manifest = json.loads((output / "manifest.json").read_text())
            return code, seen, manifest, stdout.getvalue(), (output / "summary.md").exists()

    def test_the_flag_turns_the_guard_on_for_every_launch_and_only_then(self):
        code, seen, manifest, stdout, _ = self.profile("--quiet-guard")
        self.assertEqual(code, 0, stdout)
        self.assertEqual([guard for _, guard in seen], ["on", "on"])
        self.assertEqual({command[0] for command, _ in seen}, {"fleet-run"})
        self.assertIs(manifest["quiet_guard"], True)
        self.assertTrue(all(run["accepted"] for run in manifest["runs"]))
        self.assertEqual([run["quiet"] for run in manifest["runs"]], ["guarded"] * 2)
        code, seen, manifest, stdout, _ = self.profile(quiet="unguarded")
        self.assertEqual(code, 0, stdout)
        self.assertEqual([guard for _, guard in seen], [None, None])
        self.assertIs(manifest["quiet_guard"], False)

    def test_a_flagged_run_that_reads_unguarded_fails_and_is_recorded(self):
        code, _, manifest, stdout, summary = self.profile("--quiet-guard", quiet="unguarded")
        self.assertEqual(code, 1)
        self.assertIn("the run was unguarded", stdout)
        self.assertTrue(manifest["runs"][0]["clean"])
        self.assertFalse(manifest["runs"][0]["accepted"])
        self.assertEqual([run["quiet"] for run in manifest["runs"]], ["unguarded"])
        self.assertFalse(summary)

    def test_breach_overrides_a_fresh_report_and_clean_exit(self):
        for status in (76, 0):
            with self.subTest(status=status):
                code, seen, manifest, stdout, summary = self.profile(
                    "--quiet-guard", quiet="breach", exit_code=status,
                    log="ir-acquire: QUIET-BREACH pane busy 0.8\n"
                        "ir-acquire: QUIET-BREACH pane busy 0.9\n"
                        "ir-acquire: QUIET-BREACH pane uncovered\n"
                        "ir-acquire: QUIET-BREACH other runtime-gone\n"
                        "ir-acquire: QUIET-BREACH - cap\n")
                self.assertEqual((code, len(seen), summary), (1, 1, False))
                run, = manifest["runs"]
                self.assertTrue(run["fresh_report"])
                self.assertFalse(run["clean"])
                self.assertEqual(run["quiet"], "breach")
                self.assertIn("moving/round-3 run 1", stdout)
                self.assertEqual(stdout.count("pane"), 1)
                self.assertIn("pane busy, uncovered; other runtime-gone; untagged cap", stdout)
                self.assertNotIn("frame avg", stdout)

    def test_a_spent_budget_reports_no_timing(self):
        code, _, manifest, stdout, summary = self.profile(
            "--quiet-guard", quiet="refused", exit_code=75, fresh=False,
            log="ir-acquire: QUIET-BUDGET budget frees in 900s\n")
        self.assertEqual(code, 1)
        self.assertNotIn("frame avg", stdout)
        self.assertEqual([run["quiet"] for run in manifest["runs"]], ["refused"])
        self.assertFalse(summary)


class LaunchedError(Exception):
    """Stops a driver at its first launch of a capture tool."""


class DriverGuardTest(unittest.TestCase):
    """Every driver that launches repeat_profile.py hands the guard flag on."""

    PERF = Path(__file__).resolve().parent
    TREES = ("--parent-build", "p", "--head-build", "h")
    # What each driver needs to reach its first launch; a driver with two launch
    # paths has a row for each.
    ARGUMENTS = {
        "box_shadow_controls": [()],
        "capacity_envelope": [("--platform", "p", "--backend", "b", "--hardware", "h",
                               "--power-thermal-state", "s")],
        "chunk_gate_controls": [("--tree", "TREE")],
        "collider_controls": [
            ("--release",),
            ("--build-dir", "slice", "--rule4-master-build-dir", "master"),
        ],
        "cross_axis_contact_ao_timing": [
            (*TREES, "--parent-commit", "p", "--head-commit", "h")],
        "grid_capacity_controls": [TREES],
        "million_controls": [("--tree", "TREE", "--motion", "moving")],
        "rotation_controls": [("--suite", "motion")],
        "sdf_controls": [()],
        "sun_depth_slab_timing": [("--baseline", "b", "--head", "h")],
        "surface_lighting_controls": [()],
        "timing_controls": [()],
    }

    def derived_drivers(self):
        """Runnable scripts that call run_rounds or name repeat_profile.py in code."""
        drivers = set()
        for path in self.PERF.glob("*.py"):
            text = path.read_text()
            if path.name.startswith("test_") or '__name__ == "__main__"' not in text:
                continue
            for node in ast.walk(ast.parse(text)):
                called = isinstance(node, ast.Call) and (
                    getattr(node.func, "id", getattr(node.func, "attr", None)) == "run_rounds")
                named = isinstance(node, ast.Constant) and isinstance(node.value, str) and (
                    node.value.split("/")[-1] == "repeat_profile.py")
                if called or named:
                    drivers.add(path.stem)
        return drivers

    def first_launch(self, driver, arguments):
        module = importlib.import_module(driver)

        def run(command, *_args, **_kwargs):
            if any(str(part).endswith(".py") for part in command[:2]):
                raise LaunchedError(command)
            if command == ["ir-host-probe", "--slug"]:
                return subprocess.CompletedProcess(command, 0, "fixture-host\n", "")
            raise AssertionError(f"{driver} ran {command} before its first launch")

        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary) / "tree"
            tree.mkdir()
            (tree / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Release\n")
            argv = [driver, "--output", str(Path(temporary) / "output"),
                    *(str(tree) if argument == "TREE" else argument for argument in arguments)]
            with (
                patch("sys.argv", argv),
                patch("subprocess.run", side_effect=run),
                patch("sys.stdout", new_callable=io.StringIO),
                patch("sys.stderr", new_callable=io.StringIO),
                self.assertRaises(LaunchedError) as launched,
            ):
                module.main()
        return launched.exception.args[0]

    def test_each_driver_in_the_tree_passes_the_flag_to_the_tool_it_launches(self):
        drivers = self.derived_drivers()
        self.assertEqual(drivers, set(self.ARGUMENTS),
                         "a driver that launches repeat_profile.py needs a row here")
        for driver in sorted(drivers):
            for arguments in self.ARGUMENTS[driver]:
                with self.subTest(driver=driver, arguments=arguments):
                    plain = self.first_launch(driver, arguments)
                    self.assertNotIn("--quiet-guard", plain)
                    self.assertEqual(plain[0], sys.executable)
                    flagged = self.first_launch(driver, (*arguments, "--quiet-guard"))
                    own = flagged[:flagged.index("--")] if "--" in flagged else flagged
                    self.assertEqual(own.count("--quiet-guard"), 1)


class RuntimeAssetsTest(unittest.TestCase):
    def test_digest_tracks_content_and_paths_not_creation_order(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            left, right = root / "left", root / "right"
            left.mkdir()
            right.mkdir()
            for directory, names in ((left, ("config.lua", "scene.lua")),
                                     (right, ("scene.lua", "config.lua"))):
                for name in names:
                    (directory / name).write_text(name)
            original = directory_digest(left)
            self.assertEqual(original, directory_digest(right))
            (right / "config.lua").write_text("gpu_stage_timing = false")
            self.assertNotEqual(original, directory_digest(right))
            (right / "config.lua").write_text("config.lua")
            (right / "scene.lua").rename(right / "different.lua")
            self.assertNotEqual(original, directory_digest(right))


class DemoProcessTest(unittest.TestCase):
    def test_selects_only_owned_descendant_with_matching_executable(self):
        table = """10 1 /bin/sh
11 10 /bin/bash
12 11 ./IRPerfGrid
20 1 /bin/sh
21 20 /repo/build/IRPerfGrid
22 10 /repo/build/IRCanvasStress
"""
        self.assertEqual(find_demo_pid(10, Path("/repo/build/IRPerfGrid"), table), 12)
        self.assertEqual(find_demo_pid(20, Path("/repo/build/IRPerfGrid"), table), 21)
        self.assertIsNone(find_demo_pid(30, Path("/repo/build/IRPerfGrid"), table))

    def test_absolute_path_with_spaces(self):
        table = "10 1 /bin/sh\n12 10 /my repo/build/IRPerfGrid\n"
        self.assertEqual(find_demo_pid(10, Path("/my repo/build/IRPerfGrid"), table), 12)

    def test_disappeared_ancestor_or_cycle_is_not_owned(self):
        for table in ("12 11 ./IRPerfGrid", "12 11 ./IRPerfGrid\n11 12 /bin/sh"):
            self.assertIsNone(find_demo_pid(10, Path("/repo/IRPerfGrid"), table))

    def test_wrapper_can_exec_demo_in_place(self):
        self.assertEqual(find_demo_pid(10, Path("/repo/IRPerfGrid"), "10 1 ./IRPerfGrid"), 10)


class SamplingFailureTest(unittest.TestCase):
    def run_sample(self, sample_error=None, process_tables=None):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            demo = MagicMock(pid=10)
            demo.__enter__.return_value = demo
            demo.poll.return_value = None
            demo.wait.return_value = 0
            table = "10 1 /bin/sh\n12 10 ./IRPerfGrid"

            def sample(command, **kwargs):
                if sample_error is not None:
                    raise sample_error
                Path(command[-1]).write_text("Call graph:\n")
                return subprocess.CompletedProcess(
                    command,
                    0,
                    f"Sample analysis written to {command[-1]} from {root / 'build' / 'demo'}",
                    "",
                )

            with (
                patch("repeat_profile.subprocess.Popen", return_value=demo),
                patch(
                    "repeat_profile.subprocess.check_output",
                    side_effect=process_tables or [table, table],
                ),
                patch("repeat_profile.subprocess.run", side_effect=sample),
            ):
                result, sampling = run_profile(
                    ["fleet-run"], root, root / "run-1.log", Path("/repo/IRPerfGrid"), 1, 0
                )
            self.assertEqual(result, 0)
            sample_log = (root / "run-1.sample.log").read_text()
            return sampling, sample_log, root

    def test_target_exit_while_wrapper_alive_rejects_partial_sample(self):
        result, _, _ = self.run_sample(
            process_tables=["10 1 /bin/sh\n12 10 ./IRPerfGrid", "10 1 /bin/sh"]
        )
        self.assertFalse(result["complete"])
        self.assertFalse(result["target_alive_after_sample"])

    def test_timeout_and_launch_failure_are_retained(self):
        for error in (
            subprocess.TimeoutExpired("sample", 31),
            OSError("denied"),
        ):
            with self.subTest(error=error):
                result, _, _ = self.run_sample(sample_error=error)
                self.assertFalse(result["complete"])
                self.assertIn("error", result)

    def test_process_table_failure_is_retained(self):
        result, _, _ = self.run_sample(process_tables=[OSError("ps denied")])
        self.assertFalse(result["complete"])
        self.assertIn("ps denied", result["error"])

    def test_success_requires_trace_and_live_owned_target(self):
        result, sample_log, root = self.run_sample()
        self.assertTrue(result["complete"])
        self.assertEqual(result["command"][-1], "run-1.sample.txt")
        self.assertNotIn(str(root), result["command"])
        self.assertNotIn(str(root), sample_log)
        self.assertIn("run-1.sample.txt", sample_log)
        self.assertIn("<repo>/build/demo", sample_log)


if __name__ == "__main__":
    unittest.main()
