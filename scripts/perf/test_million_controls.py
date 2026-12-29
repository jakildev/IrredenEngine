"""The million matrix must interleave honestly and refuse a moved fingerprint."""

import contextlib
import hashlib
import io
import json
import os
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from million_controls import (
    BLOCKING_PRESET,
    PRESETS,
    cases,
    common_for,
    main,
    parse_args,
    summarize,
    verify_artifacts,
)
from repeat_profile import runtime_identity

REPORT = (
    "Frame time:   avg={mean:.2f}ms   p50=1.00ms   p95=2.00ms   p99={p99:.2f}ms   "
    "min=0.50ms   max=9.00ms\n"
    "{steady}"
    "Update ticks: avg=3.0/frame  max=5\n"
    "Entity count: {entities} (42 archetypes)\n"
    "--- GPU frame timing ---\n"
    "Coverage: supported=1 attempted=10 valid=10 invalid=0 commandBuffers=10\n"
    "envelope {envelope:.3f} 1.000 9.000 10\n"
    "{stages}"
    "--- Voxel cull stats ---\n"
    "Visible {visible:.1f} {visible_peak} {samples}\nTotal 1000000.0 1000000 {samples}\n"
    "AxisEntries {axis:.1f} {axis_peak} {samples}\n"
    "--- Static residents ---\n"
    "Population: static={static} settling=0 settled={static}\n"
    "Position upload: bytes=1280000 max_frame_bytes=160000 "
    "frames={position_frames} of {pool_frames}\n"
    "{latency}"
    "{witness}"
)
# The section up to the row under test; None writes no section at all.
LATENCY = (
    "--- Input latency ---\n"
    "End event: gpu-complete\n"
    "Frames in flight at frame start: {in_flight}\n"
)
STEADY = (
    "Steady frame time (first 1 of 4 frames excluded):   avg=1.00ms   p50=1.00ms   "
    "p95=2.00ms   p99=2.00ms   min=0.50ms   max=2.00ms\n"
)
WITNESS = (
    "--- Run witness ---\n"
    "Camera yaw: first={yaw:.3f}deg last={last:.3f}deg travel={travel:.3f}deg samples=4\n"
    "Camera zoom: first={zoom:.3f} last={zoom:.3f}\n"
    "Camera pivot: explicit focus on {pinned} of 4 frames\n"
    "Per-axis overflow: maxEntries=500 maxDropped={drops} cap=8388608 samples={lane}\n"
    "--- Frame times (ms, in order) ---\n"
    "{first_frame:.3f} {avg:.3f} {avg:.3f} {tail:.3f}\n"
)
STAGES = "--- GPU stage timing ---\nvoxelStage1 1.000 0.500 2.000 8\n"


def write_round(
    output,
    name,
    index,
    avg,
    drops=0,
    binary="b",
    power="AC Power",
    envelope=5.0,
    visible=7.0,
    visible_peak=9,
    axis=0.0,
    axis_peak=0,
    samples=12,
    entities=1000177,
    stages=None,
    logged=None,
    yaw=None,
    travel=None,
    zoom=4.0,
    pinned=4,
    witnessed=True,
    steady=True,
    static=None,
    position_frames=None,
    pool_frames=4,
    first_frame=90.0,
    mean=None,
    in_flight="max=1",
):
    """One completed round; by default a well-formed run of the case the name says."""
    release = name.startswith("release-")
    moving = name.endswith("-moving")
    # Four frames of the matrix's sweep: 0 degrees, then 1.2 degrees a frame.
    case_name = name.removesuffix("-moving")
    sweeping = case_name.endswith("-yawsweep")
    pose = 0.0 if sweeping else float(case_name.rsplit("-yaw", 1)[1])
    first = pose if yaw is None else yaw
    swept = 3.6 if sweeping else 0.0
    witness = WITNESS.format(
        yaw=first,
        last=first + swept,
        travel=swept if travel is None else travel,
        zoom=zoom,
        pinned=pinned,
        drops=drops,
        lane=3 if pose or sweeping else 0,
        first_frame=first_frame,
        avg=avg,
        tail=avg + 2,
    )
    if stages is None:
        stages = "-profiling-on-" in name
    directory = output / name / f"round-{index}"
    directory.mkdir(parents=True)
    (directory / "run-1.txt").write_text(
        REPORT.format(
            mean=avg if mean is None else mean,
            p99=avg + 4,
            envelope=envelope,
            visible=visible,
            visible_peak=visible_peak,
            axis=axis,
            axis_peak=axis_peak,
            samples=samples,
            entities=entities,
            stages=STAGES if stages else "",
            witness=witness if witnessed else "",
            latency="" if in_flight is None else LATENCY.format(in_flight=in_flight),
            steady=STEADY if steady else "",
            static=0 if moving and static is None else 1_000_177 if static is None else static,
            position_frames=(
                pool_frames
                if moving and position_frames is None
                else 0
                if position_frames is None
                else position_frames
            ),
            pool_frames=pool_frames,
        )
    )
    (directory / "manifest.json").write_text(
        json.dumps(
            {
                "head": "0123456789abcdef",
                "build_type": "Release" if release else "Debug",
                "binary_sha256": binary,
                "shader_sha256": "s",
                "runtime_scripts_sha256": "r",
                "host_power": power,
                "host_cpus": 14,
                "runs": [
                    {
                        "index": 1,
                        "host_battery_percent": 90 - index,
                        "host_load_1m": 1.5 * index,
                        "quiet": "guarded",
                        "engine_logged": (not release) if logged is None else logged,
                    }
                ],
            }
        )
    )


def metal_host(value):
    return patch("million_controls.METAL_HOST", value)


FROZEN = [
    "debug-profiling-on-yaw0",
    "debug-profiling-on-yaw45",
    "debug-profiling-on-yawsweep",
    "debug-profiling-off-yaw0",
    "debug-profiling-off-yaw45",
    "debug-profiling-off-yawsweep",
]
BLOCKING = [
    "debug-profiling-off-blocking-yaw0",
    "debug-profiling-off-blocking-yaw45",
    "debug-profiling-off-blocking-yawsweep",
]


class BlockingArmTest(unittest.TestCase):
    def dry_run(self, *arguments):
        """(case name -> arguments, stderr) of one dry run over a Debug tree."""
        argv = ["controls", "--output", "unused", "--tree", "build", "--dry-run", *arguments]
        with patch("sys.argv", argv), \
                patch("million_controls.cmake_build_type", return_value="Debug"), \
                contextlib.redirect_stdout(io.StringIO()) as stdout, \
                contextlib.redirect_stderr(io.StringIO()) as stderr:
            self.assertEqual(main(), 0)
        return json.loads(stdout.getvalue()), stderr.getvalue()

    def test_metal_adds_the_blocking_present_at_every_pose_beside_the_six(self):
        with metal_host(False):
            six = cases(["debug"])
        with metal_host(True):
            nine = cases(["debug"])
            printed, stderr = self.dry_run()
        self.assertEqual(list(nine), [*FROZEN, *BLOCKING])
        self.assertEqual({name: nine[name] for name in FROZEN}, six)
        for blocking in BLOCKING:
            overlapped = blocking.replace("-blocking", "")
            self.assertEqual(
                nine[blocking], ["--config-preset", BLOCKING_PRESET, *nine[overlapped][2:]]
            )
        self.assertEqual(
            printed, {name: common_for(name, 300) + extra for name, extra in nine.items()}
        )
        self.assertEqual(stderr, "")

    def test_the_blocking_arm_is_the_off_preset_with_the_overlap_key_false(self):
        demo = Path(__file__).resolve().parents[2] / "creations/demos/perf_grid"
        self.assertEqual(
            (demo / BLOCKING_PRESET).read_text().split("\n"),
            [f'dofile("{PRESETS["off"]}")', "config.metal_frame_overlap = false", ""],
        )

    def test_another_backend_leaves_the_arm_out_and_says_why_once(self):
        with metal_host(False):
            printed, stderr = self.dry_run()
            _, moving_stderr = self.dry_run("--motion", "moving")
        self.assertEqual(list(printed), FROZEN)
        self.assertEqual(len(stderr.splitlines()), 1)
        self.assertIn("only the Metal device has a blocking present", stderr)
        self.assertEqual(moving_stderr, "")

    def test_the_blocking_arm_never_moves(self):
        with metal_host(True):
            mixed, moving = cases(["debug"], "all"), cases(["debug"], "moving")
        self.assertEqual(len(mixed), 15)
        self.assertEqual([name for name in mixed if "-blocking-" in name], BLOCKING)
        self.assertEqual(list(moving), [f"{name}-moving" for name in FROZEN])

    def test_a_blocking_run_is_refused_unless_it_measured_zero_in_flight(self):
        for in_flight, reading in (
            ("max=1", "max frames in flight 1,"),
            ("not measured", "max frames in flight not measured,"),
            (None, "max frames in flight not measured,"),
        ):
            for name in BLOCKING:
                with self.subTest(in_flight=in_flight, name=name), \
                        tempfile.TemporaryDirectory() as temporary:
                    write_round(Path(temporary), name, 1, 30.0, in_flight=in_flight)
                    with self.assertRaisesRegex(ValueError, f"{name}: {reading}"):
                        verify_artifacts(Path(temporary), ["debug"])

    def test_zero_in_flight_is_required_of_the_blocking_arm_alone(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            for name in BLOCKING:
                write_round(output, name, 1, 30.0, in_flight="max=0")
            for name in FROZEN:
                write_round(output, name, 1, 30.0, in_flight="max=1")
            verify_artifacts(output, ["debug"])

    def test_the_summary_tells_the_present_modes_apart(self):
        overlapped, blocking = FROZEN[3], BLOCKING[0]
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            for index, in_flight in ((1, "max=0"), (2, "max=1")):
                write_round(output, overlapped, index, 30.0, in_flight=in_flight)
                write_round(output, blocking, index, 30.0, in_flight="max=0")
            summarize(output, {overlapped: [], blocking: []})
            text = (output / "summary.md").read_text().splitlines()
            self.assertTrue(text[2].endswith("| Max frames in flight |"))
            self.assertEqual(text[2].count("|"), text[3].count("|"))
            self.assertTrue(text[4].startswith(f"| {overlapped} |"))
            self.assertTrue(text[4].endswith("| 1 |"))
            self.assertTrue(text[5].startswith(f"| {blocking} |"))
            self.assertTrue(text[5].endswith("| 0 |"))

    def test_an_unmeasured_round_is_never_summarised_as_zero_in_flight(self):
        for in_flight in ("not measured", None):
            with self.subTest(in_flight=in_flight), \
                    tempfile.TemporaryDirectory() as temporary:
                output = Path(temporary)
                write_round(output, BLOCKING[0], 1, 30.0, in_flight="max=0")
                write_round(output, BLOCKING[0], 2, 30.0, in_flight=in_flight)
                summarize(output, {BLOCKING[0]: []})
                self.assertTrue(
                    (output / "summary.md").read_text().endswith("| not measured |\n")
                )


class ParserTest(unittest.TestCase):
    def test_a_tree_must_be_named_and_need_not_exist_yet(self):
        args = parse_args(["--output", "unused", "--tree", "/no/such/tree"])
        self.assertEqual(args.tree, [Path("/no/such/tree")])
        with contextlib.redirect_stderr(io.StringIO()) as stderr, \
                self.assertRaises(SystemExit):
            parse_args(["--output", "unused"])
        self.assertIn("required: --tree", stderr.getvalue())

    def test_an_unconfigured_tree_is_refused_when_the_matrix_starts(self):
        argv = ["controls", "--output", "unused", "--tree", "/no/such/tree"]
        with patch("sys.argv", argv), \
                contextlib.redirect_stderr(io.StringIO()) as stderr, \
                self.assertRaises(SystemExit):
            main()
        self.assertIn("/no/such/tree is not a configured tree", stderr.getvalue())


class CasesTest(unittest.TestCase):
    def setUp(self):
        host = metal_host(False)
        host.start()
        self.addCleanup(host.stop)

    def test_default_cases_keep_the_exact_frozen_names_and_arguments(self):
        selected = cases(["debug"])
        composed = {
            name: common_for(name, 300) + arguments
            for name, arguments in selected.items()
        }
        common = ["--wave-freeze", "--no-overlay", "--pivot-origin", "--auto-profile", "300"]
        self.assertEqual(
            composed,
            {
                "debug-profiling-on-yaw0": [
                    *common,
                    "--config-preset", "configs/perf/million.lua", "--yaw", "0",
                ],
                "debug-profiling-on-yaw45": [
                    *common,
                    "--config-preset", "configs/perf/million.lua", "--yaw", "0.785398163",
                ],
                "debug-profiling-on-yawsweep": [
                    *common,
                    "--config-preset", "configs/perf/million.lua",
                    "--yaw", "0", "--yaw-step", "0.020943951",
                ],
                "debug-profiling-off-yaw0": [
                    *common,
                    "--config-preset", "configs/perf/million-profiling-off.lua", "--yaw", "0",
                ],
                "debug-profiling-off-yaw45": [
                    *common,
                    "--config-preset", "configs/perf/million-profiling-off.lua",
                    "--yaw", "0.785398163",
                ],
                "debug-profiling-off-yawsweep": [
                    *common,
                    "--config-preset", "configs/perf/million-profiling-off.lua",
                    "--yaw", "0", "--yaw-step", "0.020943951",
                ],
            },
        )

    def test_every_build_gets_both_presets_at_every_pose_in_radians(self):
        selected = cases(["debug", "release"])
        self.assertEqual(len(selected), 12)
        self.assertEqual(
            selected["debug-profiling-on-yawsweep"][2:],
            ["--yaw", "0", "--yaw-step", "0.020943951"],
        )
        self.assertEqual(
            selected["release-profiling-off-yaw45"],
            ["--config-preset", PRESETS["off"], "--yaw", "0.785398163"],
        )
        self.assertEqual(selected["debug-profiling-on-yaw0"][-1], "0")

    def test_all_motion_adds_six_live_cases_per_build_without_wave_freeze(self):
        selected = cases(["debug"], "all")
        moving = {
            name: common_for(name, 300) + arguments
            for name, arguments in selected.items()
            if name.endswith("-moving")
        }
        self.assertEqual(
            set(moving),
            {
                "debug-profiling-on-yaw0-moving",
                "debug-profiling-on-yaw45-moving",
                "debug-profiling-on-yawsweep-moving",
                "debug-profiling-off-yaw0-moving",
                "debug-profiling-off-yaw45-moving",
                "debug-profiling-off-yawsweep-moving",
            },
        )
        for arguments in moving.values():
            self.assertNotIn("--wave-freeze", arguments)


class SummaryTest(unittest.TestCase):
    def test_round_means_keep_drift_visible_and_the_worst_drop_is_reported(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "debug-profiling-on-yaw45"
            for index, avg in ((1, 50.0), (2, 56.0), (10, 62.0)):
                write_round(output, name, index, avg, drops=7 * int(index == 2))
            summarize(output, {name: [], "debug-profiling-on-yaw0": []})
            text = (output / "summary.md").read_text()
            self.assertIn(
                "Power source: AC Power (battery 89% to 80%). "
                "Host load as each run ended 1.5 to 15.0 on 14 CPUs. "
                "Quiet: guarded 3/3. Head: 012345678.",
                text.splitlines()[0],
            )
            row = text.splitlines()[4]
            self.assertIn("56.00 (50.00–62.00)", row)
            self.assertIn("50.00 / 56.00 / 62.00", row)
            self.assertIn("| 3.0 (3.0–3.0) | 45.000 | 500 / 7 |", row)
            self.assertEqual(len(text.splitlines()), 5)

    def test_the_tail_is_pooled_over_steady_frames_not_taken_from_startup(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "release-profiling-off-yaw0"
            for index, avg in ((1, 30.0), (2, 40.0)):
                write_round(output, name, index, avg)
            summarize(output, {name: []})
            row = (output / "summary.md").read_text().splitlines()[4]
            # Six steady frames: 30, 30, 32, 40, 40, 42; the 90 ms first frames are excluded.
            self.assertIn("| 35.67 / 42.00 / 42.00 (6) | 34.00–44.00 |", row)

    def test_a_report_that_states_no_warm_up_pools_nothing(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "release-profiling-off-yaw0"
            write_round(output, name, 1, 30.0, steady=False)
            summarize(output, {name: []})
            self.assertIn("| 30.00 | — | 34.00–34.00 |", (output / "summary.md").read_text())

    def test_one_missing_series_does_not_disappear_from_pooled_tail(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "release-profiling-off-yaw0"
            write_round(output, name, 1, 30.0)
            write_round(output, name, 2, 80.0, witnessed=False)
            summarize(output, {name: []})
            row = (output / "summary.md").read_text().splitlines()[4]
            self.assertIn("| 30.00 / 80.00 | — | 34.00–84.00 |", row)
            self.assertNotIn("32.00 (3)", row)

    def test_moving_rows_and_their_paired_delta_have_a_separate_table(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            frozen = "debug-profiling-off-yaw45"
            moving = f"{frozen}-moving"
            write_round(output, frozen, 1, 30.0)
            write_round(output, moving, 1, 42.0)
            summarize(output, {frozen: [], moving: []})
            text = (output / "summary.md").read_text()
            self.assertIn("## Moving population", text)
            self.assertIn(f"| {moving} |", text)
            self.assertIn("### Moving minus frozen", text)
            self.assertIn(f"| {moving} | +12.00 |", text)

    def test_the_moving_delta_leaves_out_the_startup_frame(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            frozen = "debug-profiling-off-yaw0"
            moving = f"{frozen}-moving"
            write_round(output, frozen, 1, 30.0)
            write_round(
                output, moving, 1, 42.0,
                first_frame=2400.0, mean=(2400.0 + 42.0 + 42.0 + 44.0) / 4,
            )
            summarize(output, {frozen: [], moving: []})
            self.assertIn(f"| {moving} | +12.00 |", (output / "summary.md").read_text())

    def test_a_moving_pair_without_a_warm_up_has_no_delta(self):
        for missing in ("", "-moving"):
            with self.subTest(missing=missing), tempfile.TemporaryDirectory() as temporary:
                output = Path(temporary)
                frozen = "debug-profiling-off-yaw0"
                moving = f"{frozen}-moving"
                for name in (frozen, moving):
                    write_round(output, name, 1, 30.0, steady=name != f"{frozen}{missing}")
                summarize(output, {frozen: [], moving: []})
                self.assertIn(f"| {moving} | — |", (output / "summary.md").read_text())


class CasesFileTest(unittest.TestCase):
    def record(self, motion):
        """(cases.json, the arguments the runner got) for one --motion matrix."""
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "matrix"
            argv = [
                "controls", "--output", str(output), "--tree", "build", "--motion", motion,
            ]
            with patch("sys.argv", argv), \
                    patch("million_controls.cmake_build_type", return_value="Debug"), \
                    patch("million_controls.run_rounds") as run, \
                    contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(main(), 0)
            return json.loads((output / "cases.json").read_text()), run.call_args.args[2]

    def test_the_default_matrix_records_one_common_argument_list(self):
        recorded, common = self.record("frozen")
        self.assertEqual(
            recorded["common"],
            ["--wave-freeze", "--no-overlay", "--pivot-origin", "--auto-profile", "300"],
        )
        self.assertNotIn("case_common", recorded)
        self.assertEqual(common, recorded["common"])

    def test_a_mixed_matrix_records_the_common_arguments_per_case(self):
        recorded, common = self.record("all")
        self.assertNotIn("common", recorded)
        self.assertEqual(set(recorded["case_common"]), set(recorded["cases"]))
        self.assertEqual(common, recorded["case_common"])


class ResumeTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.tree = Path(temporary.name).resolve()
        self.output = self.tree / "results"
        demo = self.tree / "creations/demos/perf_grid"
        for name in ("shaders", "scripts"):
            (demo / name).mkdir(parents=True)
        self.binary = demo / "IRPerfGrid"
        self.binary.write_bytes(b"binary")
        self.calls = []
        self.stop_at = None
        self.change_after = None
        self.reports = {}

    def launch(self, command, *, check, env):
        directory = Path(command[command.index("--output") + 1])
        self.calls.append((directory, env.get("IR_QUEUE_TIMEOUT")))
        if len(self.calls) == self.stop_at:
            directory.mkdir(parents=True)
            (directory / "partial.log").touch()
            raise InterruptedError
        write_round(self.output, directory.parent.name, int(directory.name[6:]), 30.0,
                    **self.reports.get(directory, {}))
        path = directory / "manifest.json"
        manifest = json.loads(path.read_text())
        manifest.update(runtime_identity(self.binary))
        manifest["runs"][0].update(
            clean=True, accepted=True,
            report_sha256=hashlib.sha256((directory / "run-1.txt").read_bytes()).hexdigest(),
        )
        path.write_text(json.dumps(manifest))
        if len(self.calls) == self.change_after:
            self.binary.write_bytes(b"changed")

    def matrix(self, *extra, resume=False, environment=None, power="AC"):
        argv = ["controls", "--resume" if resume else "--output", str(self.output),
                "--tree", str(self.tree), "--rounds", "2", *extra]
        with (
            patch("sys.argv", argv),
            patch.dict(os.environ, environment or {}, clear=True),
            patch("million_controls.METAL_HOST", False),
            patch("million_controls.cmake_build_type", return_value="Debug"),
            patch("repeat_profile.host_power_source", return_value=power),
            patch("profile_matrix.subprocess.run", side_effect=self.launch),
            contextlib.redirect_stdout(io.StringIO()),
            contextlib.redirect_stderr(io.StringIO()),
        ):
            self.assertEqual(main(), 0)

    def test_resume_only_missing_in_reverse_round_and_keep_partial(self):
        self.stop_at = 11
        with self.assertRaises(InterruptedError):
            self.matrix()
        self.assertEqual({limit for _, limit in self.calls}, {"3600"})
        self.calls.clear()
        self.matrix(resume=True, environment={"IR_QUEUE_TIMEOUT": "71"})
        self.assertEqual(self.calls, [
            (self.output / f"debug-profiling-on-yaw{pose}/round-2", "71") for pose in ("45", "0")
        ])
        self.assertEqual(len(list(self.output.glob("*/partial-*/partial.log"))), 1)
        self.assertIn("Resumed at ", (self.output / "summary.md").read_text())

    def test_remeasure_missing_dirty_refused_unjudged_truncated_and_edited(self):
        self.matrix("--quiet-guard")
        self.assertEqual({limit for _, limit in self.calls}, {None})
        paths = [path for path, _ in self.calls[:6]]
        (paths[0] / "run-1.txt").unlink()
        for directory, key in zip(paths[1:4], ["clean", "accepted", "accepted"]):
            path = directory / "manifest.json"
            manifest = json.loads(path.read_text())
            if directory == paths[3]:
                del manifest["runs"][0][key]
            else:
                manifest["runs"][0][key] = False
            path.write_text(json.dumps(manifest))
        (paths[4] / "run-1.txt").write_text("truncated")
        with (paths[5] / "run-1.txt").open("a") as report:
            report.write("\n")
        self.calls.clear()
        self.matrix("--quiet-guard", resume=True)
        self.assertEqual([path for path, _ in self.calls], paths)

    def test_remeasure_a_run_the_matrix_refused(self):
        first = [self.output / name / "round-1" for name in cases(["debug"])][0]
        for fault, reason in (
            ({"entities": 262_144}, "preset did not load"),
            ({"stages": False}, "GPU stage rows missing"),
            ({"zoom": 1.0}, "zoom 1.0"),
        ):
            with self.subTest(reason=reason):
                self.reports = {first: fault}
                with self.assertRaisesRegex(ValueError, reason):
                    self.matrix()
                refused = (first / "run-1.txt").read_text()
                kept = {path for path, _ in self.calls} - {first}
                self.reports = {}
                self.calls.clear()
                self.matrix(resume=True)
                launched = [path for path, _ in self.calls]
                self.assertEqual(launched[0], first)
                self.assertEqual({path.name for path in launched[1:]}, {"round-2"})
                self.assertFalse(kept & set(launched))
                moved, = first.parent.glob("partial-round-1-*/run-1.txt")
                self.assertEqual(moved.read_text(), refused)
                self.assertNotIn("ABORTED", (self.output / "summary.md").read_text())
            shutil.rmtree(self.output)
            self.calls.clear()

    def stop_after_first(self, **fault):
        """A matrix with one accepted run, which the matrix refuses when given a fault."""
        first = [self.output / name / "round-1" for name in cases(["debug"])][0]
        self.reports = {first: fault}
        self.stop_at = 2
        with self.assertRaises(InterruptedError):
            self.matrix()
        self.stop_at = None
        return first

    def refuse_changed_artifacts(self, witness, power="AC"):
        """Resume starts nothing, and the run that recorded the change stays in place."""
        recorded = (witness / "manifest.json").read_text()
        directories = set(self.output.glob("*/*"))
        self.calls.clear()
        with self.assertRaisesRegex(ValueError, f"{witness.name}: .* changed before resume"):
            self.matrix(resume=True, power=power)
        self.assertEqual(self.calls, [])
        self.assertEqual(set(self.output.glob("*/*")), directories)
        self.assertEqual((witness / "manifest.json").read_text(), recorded)
        self.assertFalse((self.output / "resumes.txt").exists())

    def test_a_refused_run_alone_witnesses_changed_artifacts(self):
        first = self.stop_after_first(entities=262_144)
        self.refuse_changed_artifacts(first, power="Battery")
        for path in (self.binary, self.binary.parent / "shaders/x",
                     self.binary.parent / "scripts/x"):
            with self.subTest(path=path.name):
                before = path.read_bytes() if path.exists() else None
                path.write_bytes(b"changed")
                self.refuse_changed_artifacts(first)
                if before is None:
                    path.unlink()
                else:
                    path.write_bytes(before)
        self.reports = {}
        self.matrix(resume=True)
        self.assertEqual(self.calls[0][0], first)

    def test_a_binary_changed_after_a_refused_run_is_not_forgotten(self):
        first = [self.output / name / "round-1" for name in cases(["debug"])][0]
        self.reports = {first: {"entities": 262_144}}
        self.change_after = 1
        with self.assertRaisesRegex(ValueError, "binary changed during the matrix"):
            self.matrix()
        self.refuse_changed_artifacts(first)

    def test_a_run_with_a_lost_report_still_witnesses_changed_artifacts(self):
        first = self.stop_after_first()
        (first / "run-1.txt").write_text("truncated")
        self.binary.write_bytes(b"changed")
        self.refuse_changed_artifacts(first)

    def test_a_run_set_aside_earlier_still_witnesses_changed_artifacts(self):
        first = self.stop_after_first(entities=262_144)
        self.calls.clear()
        self.stop_at = 1
        with self.assertRaises(InterruptedError):
            self.matrix(resume=True)
        self.stop_at = None
        (self.output / "resumes.txt").unlink()
        moved = next(first.parent.glob("partial-round-1-*/manifest.json")).parent
        self.binary.write_bytes(b"changed")
        self.refuse_changed_artifacts(moved)

    def test_runs_that_disagree_on_the_scene_are_refused_not_chosen(self):
        self.reports = {self.output / "debug-profiling-on-yaw0/round-2": {"visible": 8.0}}
        with self.assertRaisesRegex(ValueError, "yaw0: builds disagree"):
            self.matrix()
        self.calls.clear()
        with self.assertRaisesRegex(ValueError, "yaw0: builds disagree"):
            self.matrix(resume=True)
        self.assertEqual(self.calls, [])

    def test_preflight_refuses_argument_and_runtime_drift_before_launch(self):
        self.matrix()
        self.calls.clear()
        with self.assertRaisesRegex(ValueError, "arguments"):
            self.matrix("--frames", "400", resume=True)
        with self.assertRaisesRegex(ValueError, "host_power"):
            self.matrix(resume=True, power="Battery")
        for path, key in ((self.binary, "binary"), (self.binary.parent / "shaders/x", "shader"),
                          (self.binary.parent / "scripts/x", "runtime_scripts")):
            with self.subTest(key=key):
                path.write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, key):
                    self.matrix(resume=True)
                if path == self.binary:
                    path.write_bytes(b"binary")
                else:
                    path.unlink()
        self.assertEqual(self.calls, [])


class FingerprintTest(unittest.TestCase):
    def verify(self, **second):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            write_round(output, "debug-profiling-on-yaw0", 1, 30.0)
            write_round(output, "debug-profiling-on-yaw0", 2, 30.0, **second)
            write_round(output, "release-profiling-on-yaw0", 1, 30.0, binary="other tree")
            verify_artifacts(output, ["debug", "release"])

    def test_two_trees_may_differ_but_one_tree_may_not_change(self):
        self.verify()
        with self.assertRaisesRegex(ValueError, "binary changed"):
            self.verify(binary="rebuilt")

    def test_a_power_source_change_mid_matrix_is_refused(self):
        with self.assertRaisesRegex(ValueError, "power source"):
            self.verify(power="Battery Power")

    def test_builds_must_cull_one_pose_to_the_same_counts(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            write_round(output, "debug-profiling-on-yaw45", 1, 30.0)
            write_round(output, "release-profiling-on-yaw45", 1, 30.0, binary="r")
            write_round(output, "release-profiling-on-yaw0", 1, 30.0, binary="r", visible=3.0)
            verify_artifacts(output, ["debug", "release"])
            write_round(output, "release-profiling-on-yaw45", 2, 30.0, binary="r", visible=8.0)
            with self.assertRaisesRegex(ValueError, "yaw45: builds disagree"):
                verify_artifacts(output, ["debug", "release"])

    def verify_rounds(self, pose, first, second):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            for index, counts in ((1, first), (2, second)):
                write_round(output, f"release-profiling-on-yaw{pose}", index, 30.0, **counts)
            verify_artifacts(output, ["release"])

    # Two rounds of one Release sweep, the second short of one cull readback.
    FULL_SWEEP = {
        "visible": 798068.7,
        "visible_peak": 811173,
        "axis": 2390479.4,
        "axis_peak": 2433519,
        "samples": 300,
    }
    SHORT_SWEEP = {**FULL_SWEEP, "visible": 798057.6, "axis": 2390433.5, "samples": 299}

    def test_a_sweep_short_of_one_sample_may_move_its_mean_by_that_sample(self):
        self.verify_rounds("sweep", self.FULL_SWEEP, self.SHORT_SWEEP)
        self.verify_rounds("sweep", self.SHORT_SWEEP, self.FULL_SWEEP)

    def test_a_sweep_mean_that_moved_further_than_its_missing_samples_is_refused(self):
        # One sample of 300 weighs at most 811173 / 300 = 2703.91 visible
        # voxels and 2433519 / 300 = 8111.73 axis entries.
        for count, weight in (("visible", 2703.91), ("axis", 8111.73)):
            full = self.FULL_SWEEP
            inside = {**self.SHORT_SWEEP, count: full[count] - weight + 1}
            outside = {**self.SHORT_SWEEP, count: full[count] - weight - 1}
            with self.subTest(count=count):
                self.verify_rounds("sweep", full, inside)
                with self.assertRaisesRegex(ValueError, "yawsweep: builds disagree"):
                    self.verify_rounds("sweep", full, outside)

    def test_the_shorter_sweeps_higher_peak_does_not_widen_the_bound(self):
        full = self.FULL_SWEEP
        for count in ("visible", "axis"):
            peak = full[f"{count}_peak"]
            # Past the fuller report's weight, inside the shorter report's.
            moved = full[count] - 1.5 * peak / full["samples"]
            short = {**self.SHORT_SWEEP, count: moved, f"{count}_peak": 2 * peak}
            for first, second in ((full, short), (short, full)):
                with self.subTest(count=count, shorter_first=first is short):
                    with self.assertRaisesRegex(ValueError, "yawsweep: builds disagree"):
                        self.verify_rounds("sweep", first, second)

    def test_sweeps_with_equal_sample_counts_must_agree_exactly(self):
        moved = {**self.FULL_SWEEP, "visible": 798068.6}
        with self.assertRaisesRegex(ValueError, "yawsweep: builds disagree"):
            self.verify_rounds("sweep", self.FULL_SWEEP, moved)

    def test_a_fixed_pose_must_agree_exactly_whatever_its_sample_count(self):
        for pose in ("0", "45"):
            with self.subTest(pose=pose):
                self.verify_rounds(pose, self.FULL_SWEEP, {**self.FULL_SWEEP, "samples": 299})
                with self.assertRaisesRegex(ValueError, f"yaw{pose}: builds disagree"):
                    self.verify_rounds(pose, self.FULL_SWEEP, self.SHORT_SWEEP)

    def test_a_case_that_is_not_the_scene_its_name_says_is_refused(self):
        faults = {
            "preset did not load": {"entities": 262321},
            "GPU stage rows present": {"name": "debug-profiling-off-yaw0", "stages": True},
            "GPU stage rows missing": {"stages": False},
            "a Debug build logged=False": {"logged": False},
            "a Release build logged=True": {"name": "release-profiling-on-yaw0", "logged": True},
            "it was at 0.785 deg": {
                "name": "release-profiling-off-yaw45", "yaw": 0.785,
            },
            "dropped up to 3 entries": {"name": "release-profiling-off-yaw45", "drops": 3},
            "witnessed no camera yaw": {"name": "release-profiling-off-yaw45", "witnessed": False},
            "yawed 1.200 deg over 4 frames": {
                "name": "release-profiling-off-yawsweep", "travel": 1.2,
            },
            "zoom 1.0, not 4.0": {"zoom": 1.0},
            "0 of 4 frames had an explicit yaw pivot": {"pinned": 0},
        }
        for message, fault in faults.items():
            with self.subTest(message=message), tempfile.TemporaryDirectory() as temporary:
                output = Path(temporary)
                name = fault.pop("name", "debug-profiling-on-yaw0")
                write_round(output, name, 1, 30.0, **fault)
                with self.assertRaisesRegex(ValueError, message):
                    verify_artifacts(output, ["debug", "release"])

    def test_moving_cases_require_no_static_residents_and_position_uploads(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "debug-profiling-on-yaw0-moving"
            write_round(output, name, 1, 30.0, static=1)
            with self.assertRaisesRegex(ValueError, "static population 1, not 0"):
                verify_artifacts(output, ["debug"])
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            name = "debug-profiling-on-yaw0-moving"
            write_round(output, name, 1, 30.0, position_frames=3)
            with self.assertRaisesRegex(ValueError, "position uploads did not cover"):
                verify_artifacts(output, ["debug"])

    def test_frozen_cases_require_static_residents(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            write_round(output, "debug-profiling-on-yaw0", 1, 30.0, static=0)
            with self.assertRaisesRegex(ValueError, "static population 0, not 1000000"):
                verify_artifacts(output, ["debug"])

    def test_a_sweep_arm_is_verified_from_its_travelled_arc(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            write_round(output, "release-profiling-off-yawsweep", 1, 40.0, binary="r")
            verify_artifacts(output, ["debug", "release"])
            summarize(output, {"release-profiling-off-yawsweep": []})
            self.assertIn("| 0.000 +3.6 | 500 / 0 |", (output / "summary.md").read_text())

    def test_an_unwitnessed_run_is_never_summarised_as_zero_drops(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            write_round(output, "release-profiling-on-yaw0", 1, 30.0, witnessed=False)
            summarize(output, {"release-profiling-on-yaw0": []})
            self.assertIn("| unwitnessed | unwitnessed |", (output / "summary.md").read_text())


if __name__ == "__main__":
    unittest.main()
