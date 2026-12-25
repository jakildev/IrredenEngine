"""Validate the collider scaling controls' grid, line parser and cell verdicts."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from collider_controls import (
    MIN_CALLS,
    RETRIES,
    RULE4_CELLS,
    SUBSETS,
    baseline_verdicts,
    build_rule1_verdict,
    build_rule3_verdicts,
    cadence_verdicts,
    classify_run,
    derived_readings,
    detection_rule3_verdicts,
    grid,
    kept_run,
    parse_cell,
    parse_maintenance,
    read_baseline,
    record_build,
    response_rule3_verdicts,
    resummarize,
    rule1_verdict,
    rule4_reading,
    rule4_verdict,
    run_cell,
    run_rule4,
    run_rule4_arm,
    scale_line,
    summarize_cell,
    without_system,
)
from repeat_profile import TARGETS, demo_binary

CONTROL_LINE = (
    "SCALE_STRESS colliders=10000 movers=1000 touching=0 resting=0 hash=29c8aae86bd8b028 "
    "CollisionResponse.rows=10000 CollisionResponse.pairs=9000000"
)
OVER_CAP_LINE = (
    "SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=4febd4b00142a880 "
    "CollisionNotePlatform.rows=202000 CollisionNotePlatform.pairs=9999900000 "
    "over_cap ms=17416.7"
)
CLEAN = "\nir-run: QUIET=guarded\nir-run: RESULT=CLEAN exe=IRCollisionOverlapDemo exit=0\n"
CRASH = "\nir-run: RESULT=CRASH exe=IRCollisionOverlapDemo exit=134 signal=SIGABRT\n"
CONTROL_LOG = CONTROL_LINE + CLEAN
OVER_CAP_LOG = OVER_CAP_LINE + CLEAN
SLEEP_LINE = (
    "SCALE_STRESS colliders=10000 movers=10000 touching=0 resting=10000 "
    "hash=0123456789abcdef CollisionResponse.rows=0 CollisionResponse.pairs=0 "
    "BuildColliderIndex.rows=0 BuildColliderIndex.pairs=0"
)
SLEEP_LOG = (
    "SCALE_STRESS_SLEEP_BEFORE CollisionResponse.rows=10000 BuildColliderIndex.rows=10000\n"
    + SLEEP_LINE + CLEAN
)


class ResponseRule4Test(unittest.TestCase):
    def test_reading_keeps_every_run_with_no_spread_check(self):
        reading = rule4_reading([0.12, 0.10, 0.11, 0.09, 0.095, 0.50])
        self.assertEqual(reading["runs"], 6)
        self.assertAlmostEqual(reading["mean_ms"], 1.015 / 6)

    def test_slice_mean_at_the_ratio_limit_passes(self):
        verdict = rule4_verdict([1.0] * 40, [1.10] * 40)
        self.assertEqual(verdict["ratio"], 1.10)
        self.assertTrue(verdict["passed"])

    def test_slice_mean_over_the_ratio_limit_fails(self):
        master = [0.040, 0.041, 0.039, 0.040] * 10
        verdict = rule4_verdict(master, [value * 1.11 for value in master])
        self.assertAlmostEqual(verdict["ratio"], 1.11)
        self.assertFalse(verdict["passed"])

    def run_session(self, cell_name, readings):
        def arm(cell, name, build_dir, directory, timeout, quiet_guard):
            return {"min_ms": readings[name], "total_per_call_ms": 0.05,
                    "build_ms": 0.02 if name == "slice" else None,
                    "binary_sha256": str(build_dir), "commit": f"{name}-commit"}

        with tempfile.TemporaryDirectory() as temporary_directory:
            output = Path(temporary_directory) / "rule4"
            with mock.patch("collider_controls.run_rule4_arm", side_effect=arm) as run, \
                    mock.patch("collider_controls.host_slug", return_value="host"):
                code = run_rule4(RULE4_CELLS[cell_name], output, Path("m"), Path("s"), 30)
            table = (output / "rule4.md").read_text()
        return code, [(call.args[1], str(call.args[2])) for call in run.call_args_list], table

    def test_session_runs_forty_rounds_and_tables_min_beside_total(self):
        code, calls, table = self.run_session("response", {"master": 0.04, "slice": 0.04})
        self.assertEqual(code, 0)
        self.assertEqual(len(calls), 2 * 40)
        self.assertEqual([name for name, _ in calls[:4]], ["master", "slice", "slice", "master"])
        self.assertIn("| 40 | slice | 0.040000 | 0.050000 | — | 0.040000 | 0.050000 "
                      "| 0.020000 |", table)
        self.assertIn("slice mean / master mean: `1.000` (limit 1.10)", table)
        self.assertNotIn("master-2", table)
        self.assertIn("Verdict: `PASS`", table)

    def test_the_detection_session_reads_master_twice_and_gates_on_the_slice(self):
        code, calls, table = self.run_session(
            "detection", {"master": 0.04, "slice": 0.05, "master-2": 0.041})
        self.assertEqual(code, 2)
        self.assertEqual(len(calls), 3 * 40)
        self.assertEqual(calls[:6], [("master", "m"), ("slice", "s"), ("master-2", "m"),
                                     ("master-2", "m"), ("slice", "s"), ("master", "m")])
        self.assertIn("slice mean / master mean: `1.250` (limit 1.10)", table)
        self.assertIn("master-2 mean / master mean: `1.025` (recorded)", table)
        self.assertIn("Verdict: `FAIL`", table)

    def run_arm(self, cell_name, rows):
        with tempfile.TemporaryDirectory() as temporary_directory:
            directory = Path(temporary_directory)
            (directory / "run-1.log").write_text(CLEAN)
            (directory / "run-1.txt").write_text(report_text(rows))
            (directory / "manifest.json").write_text(json.dumps({
                "build_type": "Release",
                "binary_sha256": "abc123",
                "head": "master-head",
            }))
            with mock.patch("collider_controls.subprocess.run") as run:
                run.return_value = subprocess.CompletedProcess([], 0)
                result = run_rule4_arm(RULE4_CELLS[cell_name], "master", Path("master-build"),
                                       directory, 30)
        return result, run.call_args.args[0]

    def test_master_arm_accepts_a_profile_without_a_build_row(self):
        result, command = self.run_arm("response", {"CollisionResponse": (0.1, 0.2, 600, 1200000)})
        self.assertEqual(result["total_per_call_ms"], 0.1)
        self.assertEqual(result["min_ms"], 0.1)
        self.assertIsNone(result["build_ms"])
        self.assertIn("--response-stress", command)

    def test_the_detection_arm_reads_the_detection_row_of_the_all_listening_cell(self):
        result, command = self.run_arm("detection", {
            "CollisionNotePlatform": (2.0, 2.5, 600, 600000),
            "CollisionResponse": (9.0, 9.0, 600, 600000)})
        self.assertEqual(result["min_ms"], 2.0)
        self.assertEqual(command[command.index("--scale-mode") + 1], "events-all")
        self.assertEqual(command[command.index("--scale-colliders") + 1], "1000")
        self.assertEqual(command[command.index("--scale-movers") + 1], "1000")
        self.assertNotIn("--scale-static", command)


BUILD_LINE = (
    "SCALE_STRESS colliders=100000 movers=10000 touching=1000 resting=0 hash=0123456789abcdef "
    "CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=99990000 "
    "BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0"
)
BUILD_LOG = "SCALE_STRESS_SETTLED updates=12\n" + BUILD_LINE + CLEAN


def report_text(rows: dict[str, tuple[float, float, int, int]]) -> str:
    """A profile report holding only per-system rows: name -> (avg, max, calls, entities)."""
    lines = ["--- Per-system timing (by pipeline, then total descending) ---",
             "Pipeline System Total(ms) Avg(ms) Min(ms) Max(ms) Calls Entities Walked"]
    for name, (avg, worst, calls, entities) in rows.items():
        lines.append(
            f"UPDATE   {name:<36} {avg * calls:10.2f} {avg:9.3f} {avg:9.3f} {worst:9.3f} "
            f"{calls:7d} {entities:10d} {entities:10d}")
    return "\n".join(lines) + "\n\n"


class GridTest(unittest.TestCase):
    def test_grid_covers_every_axis_of_the_design(self):
        cells = grid()
        # 4 collider counts x 4 shares, plus 10,000 movers at 300,000; x static
        # x mode x workers; plus the packed, the sleeping, the bodies, the
        # chunk-change and the three cadence-4 cells, each at both worker settings.
        self.assertEqual(len(cells), (4 * 4 + 1) * 2 * 3 * 2 + 2 * 7)
        self.assertIn("response-n300000-m10000-static-s10-wauto", {cell.name for cell in cells})
        self.assertEqual(len({cell.name for cell in cells}), len(cells))
        self.assertIn("response-n300000-m10000-static-wauto", {cell.name for cell in cells})
        self.assertIn("events-movers-n1000-m0-dynamic-w0", {cell.name for cell in cells})
        self.assertIn("response-sleep-n10000-m10000-dynamic-w0", {cell.name for cell in cells})
        self.assertIn("response-bodies-n10000-m1000-dynamic-w0", {cell.name for cell in cells})

    def test_cell_names_round_trip_to_demo_arguments(self):
        cell = parse_cell("response-n100000-m10000-static-w0")
        self.assertEqual(cell.name, "response-n100000-m10000-static-w0")
        self.assertEqual(cell.base, "response-n100000-m10000-static")
        self.assertEqual(cell.counted_system, "CollisionResponse")
        args = cell.demo_args()

        def value(flag):
            return args[args.index(flag) + 1]
        self.assertIn("--scale-stress", args)
        self.assertIn("--scale-static", args)
        self.assertEqual(value("--scale-mode"), "response")
        self.assertEqual(value("--scale-colliders"), "100000")
        self.assertEqual(value("--scale-movers"), "10000")
        self.assertEqual(value("--worker-threads"), "0")
        self.assertEqual(value("--auto-profile"), "600")
        self.assertNotIn("--scale-static", parse_cell("events-all-n1000-m10-dynamic-wauto")
                         .demo_args())
        self.assertEqual(parse_cell("events-all-n1000-m10-dynamic-wauto").demo_args()[
            parse_cell("events-all-n1000-m10-dynamic-wauto").demo_args().index(
                "--worker-threads") + 1], "-1")

    def test_packed_cell_selects_the_packed_response_mode(self):
        cell = parse_cell("response-n300000-m10000-static-s10-wauto")
        self.assertEqual(cell.stride, 10)
        self.assertEqual(cell.base, "response-n300000-m10000-static-s10")
        args = cell.demo_args()
        self.assertEqual(args[args.index("--scale-mode") + 1], "response-packed")
        self.assertEqual(cell.counted_system, "CollisionResponse")

    def test_a_cadence_cell_names_its_twin_and_reads_its_system(self):
        cell = parse_cell("events-movers-cadence4-n100000-m10000-static-w0")
        args = cell.demo_args()
        self.assertEqual(args[args.index("--scale-mode") + 1], "events-movers-cadence4")
        self.assertEqual(cell.twin.name, "events-movers-n100000-m10000-static-w0")
        self.assertEqual(cell.counted_system, "CollisionNotePlatform")
        response = parse_cell("response-cadence4-n100000-m10000-static-w0")
        self.assertEqual(response.counted_system, "CollisionResponse")
        self.assertIsNone(cell.twin.twin)
        self.assertIsNone(parse_cell("events-movers-chunk-change-n1000-m100-static-w0").twin)

    def test_malformed_cells_are_rejected(self):
        for name in ("response-bodies-n10-m1-static-w0",
                     "response-n10-m20-static-w0", "orbit-n10-m1-static-w0",
                     "response-n10-m1-static-w2", "response-n100-m20-static-s10-w0",
                     "response-n100-m2-static-s0-w0", "response-n100-m2-static-s5-w0",
                     "events-all-n100-m2-static-s10-w0"):
            with self.assertRaises(ValueError):
                parse_cell(name)

    def test_every_subset_cell_is_on_the_grid_at_both_worker_settings(self):
        names = {cell.name for cell in grid()}
        for cells in SUBSETS.values():
            for cell in cells:
                self.assertIn(cell.name, names)
                self.assertIn(f"{cell.base}-w0", {other.name for other in cells})
                self.assertIn(f"{cell.base}-wauto", {other.name for other in cells})
        self.assertIn("response-n10000-m1000-dynamic-w0", {c.name for c in SUBSETS["table"]})
        self.assertIn("maintenance", SUBSETS)

    def test_the_target_row_finds_the_demo_build(self):
        self.assertEqual(TARGETS["IRCollisionOverlapDemo"], "collision_overlap_demo")
        binary = demo_binary(Path("/tree"), "IRCollisionOverlapDemo")
        self.assertEqual(binary.parent.name, "collision_overlap_demo")

    def test_list_prints_the_grid_without_running(self):
        command = [sys.executable, str(Path(__file__).with_name("collider_controls.py")),
                   "--list", "--output", "unused", "--release"]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(len(result.stdout.split()), len(grid()))


class LineTest(unittest.TestCase):
    def test_summary_line_parses_counters(self):
        line = scale_line("noise\n" + CONTROL_LINE + "\nmore\n")
        self.assertEqual(line["colliders"], 10000)
        self.assertEqual(line["movers"], 1000)
        self.assertEqual(line["hash"], "29c8aae86bd8b028")
        self.assertEqual(line["counters"], {"CollisionResponse.rows": 10000,
                                            "CollisionResponse.pairs": 9000000})
        self.assertIsNone(line["over_cap_ms"])

    def test_over_cap_marker_parses(self):
        line = scale_line(OVER_CAP_LINE)
        self.assertEqual(line["over_cap_ms"], 17416.7)
        self.assertEqual(line["counters"]["CollisionNotePlatform.pairs"], 9999900000)

    def test_a_log_without_the_line_reads_none(self):
        self.assertIsNone(scale_line("ir-run: RESULT=CLEAN exe=IRCollisionOverlapDemo\n"))

    def test_maintenance_lines_require_all_sizes_and_match_slot_capacities(self):
        log = "\n".join(
            [
                "COLLIDER_MAINTENANCE_DESTROY count=400 ms=0.0100 "
                "compactions=1 records=400 remaining=0",
                "COLLIDER_MAINTENANCE_DESTROY count=4000 ms=0.1000 "
                "compactions=1 records=4000 remaining=0",
                "COLLIDER_MAINTENANCE_DESTROY count=32000 ms=0.7000 "
                "compactions=1 records=32000 remaining=0",
                "COLLIDER_MAINTENANCE_CANDIDATES solids=100000 workers=2 slots=3 "
                "candidate_size=40 aggregate_bytes=7680 capacities=64,64,64",
            ]
        )
        reading = parse_maintenance(log)
        self.assertEqual(reading["destroy"][32000]["records"], 32000)
        self.assertEqual(reading["candidates"]["capacities"], [64, 64, 64])
        with self.assertRaisesRegex(ValueError, "missing"):
            parse_maintenance(log.replace("count=4000", "count=400"))
        with self.assertRaisesRegex(ValueError, "differs"):
            parse_maintenance(log.replace("capacities=64,64,64", "capacities=64,64"))


class BuildLineTest(unittest.TestCase):
    def test_the_build_counters_and_the_settled_update_parse(self):
        line = scale_line(BUILD_LOG)
        self.assertEqual(line["counters"]["BuildColliderIndex.rows"], 10000)
        self.assertEqual(line["counters"]["BuildColliderIndex.pairs"], 0)
        self.assertEqual(line["counters"]["CollisionNotePlatform.pairs"], 99990000)
        self.assertEqual(line["settled_updates"], 12)

    def test_a_line_without_the_settled_marker_reads_none(self):
        self.assertIsNone(scale_line(CONTROL_LINE)["settled_updates"])

    def test_taking_out_one_system_leaves_the_rest_of_the_line(self):
        self.assertEqual(
            without_system(BUILD_LINE, "BuildColliderIndex"),
            BUILD_LINE.split(" BuildColliderIndex")[0])

    def test_the_baseline_table_reads_its_lines_by_cell(self):
        with tempfile.TemporaryDirectory() as directory:
            table = Path(directory) / "table.md"
            table.write_text(
                "| Cell | SCALE_STRESS line |\n|---|---|\n"
                f"| response-n10000-m1000-dynamic-w0 | `{CONTROL_LINE}` |\n"
                "| other | text |\n")
            self.assertEqual(read_baseline([table]),
                             {"response-n10000-m1000-dynamic-w0": [CONTROL_LINE]})

    def test_baseline_tables_merge_their_cells(self):
        with tempfile.TemporaryDirectory() as directory:
            table = Path(directory) / "table.md"
            table.write_text(f"| response-n10000-m1000-dynamic-w0 | `{CONTROL_LINE}` |\n")
            events = Path(directory) / "events.md"
            events.write_text(f"| events-movers-n100000-m10000-static-w0 | `{BUILD_LINE}` |\n")
            self.assertEqual(read_baseline([table, events]), {
                "response-n10000-m1000-dynamic-w0": [CONTROL_LINE],
                "events-movers-n100000-m10000-static-w0": [BUILD_LINE],
            })


class BuildVerdictTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.report = Path(self.directory.name) / "run-1.txt"

    def tearDown(self):
        self.directory.cleanup()

    def summary(self, cell, log, avgs=(0.5, 0.51)):
        runs = []
        for avg in avgs:
            self.report.write_text(report_text({
                "CollisionNotePlatform": (100.0, 100.0, 600, 600 * cell.movers),
                "BuildColliderIndex": (avg, 2.0, 600, 600 * cell.movers)}))
            runs.append(classify_run(cell, log, self.report))
        return summarize_cell(cell, runs)

    def test_the_build_passes_keep_rule_1_with_rows_equal_to_the_movers(self):
        cell = parse_cell("events-movers-n100000-m10000-static-wauto")
        summary = self.summary(cell, BUILD_LOG)
        self.assertEqual(summary["settled_updates"], 12)
        self.assertEqual(build_rule1_verdict(cell, summary), "passes (rows=10000, pairs=0)")

    def test_a_build_that_walks_static_rows_fails_keep_rule_1(self):
        cell = parse_cell("events-movers-n100000-m10000-static-wauto")
        log = BUILD_LOG.replace("BuildColliderIndex.rows=10000", "BuildColliderIndex.rows=100000")
        self.assertEqual(build_rule1_verdict(cell, self.summary(cell, log)),
                         "fails: rows=100000 > 10000")

    def test_a_declared_cell_without_the_settled_line_is_not_judged(self):
        cell = parse_cell("events-movers-n100000-m10000-static-wauto")
        summary = self.summary(cell, BUILD_LINE + CLEAN)
        self.assertIn("no settled line", build_rule1_verdict(cell, summary))

    def test_keep_rule_3_compares_the_two_static_counts(self):
        small = parse_cell("events-movers-n100000-m10000-static-wauto")
        big = parse_cell("events-movers-n300000-m10000-static-wauto")
        big_log = BUILD_LOG.replace("colliders=100000", "colliders=300000")
        summaries = {small.name: self.summary(small, BUILD_LOG, (0.50, 0.50)),
                     big.name: self.summary(big, big_log, (0.55, 0.55))}
        self.assertIn("1.10, passes", build_rule3_verdicts([small, big], summaries)[0])
        summaries[big.name] = self.summary(big, big_log, (1.5, 1.5))
        self.assertIn("3.00, fails", build_rule3_verdicts([small, big], summaries)[0])

    def test_keep_rule_3_does_not_judge_the_burst_cells(self):
        small = parse_cell("events-movers-n100000-m0-static-wauto")
        big = parse_cell("events-movers-n300000-m0-static-wauto")
        small_log = BUILD_LOG.replace("movers=10000", "movers=0")
        big_log = small_log.replace("colliders=100000", "colliders=300000")
        summaries = {small.name: self.summary(small, small_log, (0.05, 0.05)),
                     big.name: self.summary(big, big_log, (0.15, 0.15))}
        self.assertEqual(build_rule3_verdicts([small, big], summaries), [])

    def test_keep_rule_5_ignores_only_the_build_counters(self):
        cell = parse_cell("events-movers-n100000-m10000-static-wauto")
        summaries = {cell.name: self.summary(cell, BUILD_LOG)}
        recorded = {cell.name: [without_system(BUILD_LINE, "BuildColliderIndex")]}
        self.assertIn("identical apart from converted counters",
                      baseline_verdicts([cell], summaries, recorded)[0])
        recorded = {cell.name: [recorded[cell.name][0].replace("resting=0", "resting=1")]}
        self.assertIn("DIFFERS", baseline_verdicts([cell], summaries, recorded)[0])

    def test_keep_rule_5_lets_contacts_move_only_where_only_movers_listen(self):
        moved = BUILD_LINE.replace("touching=1000", "touching=999").replace(
            "CollisionNotePlatform.rows=10000", "CollisionNotePlatform.rows=22000")
        for mode, expected in (("events-movers", "only touching= and hash= moved"),
                               ("events-all", "DIFFERS")):
            cell = parse_cell(f"{mode}-n100000-m10000-static-wauto")
            summaries = {cell.name: self.summary(cell, BUILD_LOG)}
            self.assertIn(expected, baseline_verdicts([cell], summaries, {cell.name: [moved]})[0])

    def test_keep_rule_3_judges_the_detection_and_dispatch_rows(self):
        small = parse_cell("events-movers-n100000-m10000-static-wauto")
        big = parse_cell("events-movers-n300000-m10000-static-wauto")

        def summary(cell, detection, dispatch):
            log = BUILD_LOG.replace("colliders=100000", f"colliders={cell.colliders}")
            self.report.write_text(report_text({
                "CollisionNotePlatform": (detection, detection, 600, 6000000),
                "DispatchLuaOverlap": (dispatch, dispatch, 600, 600)}))
            return summarize_cell(cell, [classify_run(cell, log, self.report)] * 2)

        verdicts = detection_rule3_verdicts(
            [small, big], {small.name: summary(small, 1.0, 0.1), big.name: summary(big, 1.2, 0.2)})
        self.assertEqual(len(verdicts), 2)
        self.assertIn("CollisionNotePlatform", verdicts[0])
        self.assertIn("1.20, passes", verdicts[0])
        self.assertIn("DispatchLuaOverlap", verdicts[1])
        self.assertIn("2.00, fails", verdicts[1])

    def test_the_burst_reading_names_the_worst_dispatch_and_the_drain(self):
        cell = parse_cell("events-movers-n100000-m10000-static-wauto")
        lines = "\n".join(derived_readings([cell], {cell.name: self.summary(cell, BUILD_LOG)}))
        self.assertIn("| Burst: BuildColliderIndex worst dispatch, updates until no row settles "
                      "| events-movers-n100000-m10000-static-wauto | 2.000 ms, 12 |", lines)


class VerdictTest(unittest.TestCase):
    def setUp(self):
        self.cell = parse_cell("response-n10000-m1000-dynamic-w0")
        self.directory = tempfile.TemporaryDirectory()
        self.report = Path(self.directory.name) / "run-1.txt"

    def tearDown(self):
        self.directory.cleanup()

    def write_report(self, calls: int) -> None:
        self.report.write_text(report_text({
            "CollisionResponse": (5.0, 6.0, calls, 1000 * calls),
            "Velocity3D": (0.01, 0.02, calls, 1000 * calls),
        }))

    def test_a_cell_with_enough_calls_is_measured(self):
        self.write_report(600)
        run = classify_run(self.cell, CONTROL_LOG, self.report)
        self.assertEqual(run["kind"], "measured")
        self.assertEqual(run["systems"]["CollisionResponse"]["calls"], 600)

    def test_too_few_calls_without_a_marker_is_an_error(self):
        self.write_report(MIN_CALLS - 1)
        with self.assertRaisesRegex(ValueError, "calls"):
            classify_run(self.cell, CONTROL_LOG, self.report)

    def test_no_report_and_no_marker_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no profile report"):
            classify_run(self.cell, CONTROL_LOG, None)

    def test_the_over_cap_marker_records_the_cell_with_too_few_calls(self):
        self.write_report(1)
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        run = classify_run(cell, OVER_CAP_LOG, self.report)
        self.assertEqual(run["kind"], "over-cap")
        summary = summarize_cell(cell, [run])
        self.assertEqual(summary["counters"]["CollisionNotePlatform.pairs"], 9999900000)

    def test_an_over_cap_line_from_a_contaminated_run_is_an_error(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        with self.assertRaisesRegex(ValueError, "RESULT=CONTAMINATED"):
            classify_run(cell, OVER_CAP_LINE + "\nir-run: RESULT=CONTAMINATED\n", None)

    def test_an_over_cap_line_from_a_crashed_run_is_an_error(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        with self.assertRaisesRegex(ValueError, "RESULT=CRASH"):
            classify_run(cell, OVER_CAP_LINE + CRASH, None)

    def test_a_measured_run_from_a_crashed_run_is_an_error(self):
        self.write_report(600)
        with self.assertRaisesRegex(ValueError, "RESULT=CRASH"):
            classify_run(self.cell, CONTROL_LINE + CRASH, self.report)

    def test_a_run_without_an_ir_run_result_is_an_error(self):
        self.write_report(600)
        with self.assertRaisesRegex(ValueError, "RESULT=\\(none\\)"):
            classify_run(self.cell, CONTROL_LINE + "\n", self.report)
        with self.assertRaisesRegex(ValueError, "RESULT=\\(none\\)"):
            classify_run(parse_cell("events-all-n100000-m10000-static-wauto"),
                         OVER_CAP_LINE + "\n", None)

    def test_a_scene_that_built_another_cell_is_an_error(self):
        self.write_report(600)
        with self.assertRaisesRegex(ValueError, "built"):
            classify_run(parse_cell("response-n10000-m100-dynamic-w0"), CONTROL_LOG,
                         self.report)

    def test_sleep_cell_requires_nonzero_before_and_zero_idle_rows(self):
        self.write_report(600)
        cell = parse_cell("response-sleep-n10000-m10000-dynamic-w0")
        self.assertEqual(classify_run(cell, SLEEP_LOG, self.report)["kind"], "measured")
        with self.assertRaisesRegex(ValueError, "sleepers stayed"):
            classify_run(
                cell,
                SLEEP_LOG.replace("CollisionResponse.rows=0", "CollisionResponse.rows=1", 1),
                self.report,
            )
        with self.assertRaisesRegex(ValueError, "no nonzero before"):
            classify_run(cell, SLEEP_LINE + CLEAN, self.report)

    def test_bodies_cell_requires_bodies_that_met(self):
        self.write_report(600)
        cell = parse_cell("response-bodies-n10000-m1000-dynamic-w0")
        self.assertEqual(cell.counted_system, "CollisionResponse")
        met = "\nSCALE_STRESS_BODIES rows=10000 pairs=1100 hits=1000 repairs=0\n"
        run = classify_run(cell, CONTROL_LINE + met + CLEAN, self.report)
        self.assertEqual(run["line"]["bodies"],
                         {"rows": 10000, "pairs": 1100, "hits": 1000, "repairs": 0})
        for log in (CONTROL_LOG, CONTROL_LINE + met.replace("hits=1000", "hits=0") + CLEAN,
                    CONTROL_LINE + met.replace("rows=10000", "rows=9999") + CLEAN):
            with self.assertRaisesRegex(ValueError, "did not meet"):
                classify_run(cell, log, self.report)

    def test_a_cell_without_opted_in_bodies_must_do_no_body_work(self):
        self.write_report(600)
        none = "\nSCALE_STRESS_BODIES rows=0 pairs=0 hits=0 repairs=0\n"
        self.assertEqual(
            classify_run(self.cell, CONTROL_LINE + none + CLEAN, self.report)["kind"], "measured")
        with self.assertRaisesRegex(ValueError, "no body opted in"):
            classify_run(self.cell, CONTROL_LINE + none.replace("rows=0", "rows=1") + CLEAN,
                         self.report)

    def test_summary_bounds_the_mean_of_the_runs(self):
        runs = []
        for avg in (4.0, 5.0, 6.0):
            self.report.write_text(report_text({"CollisionResponse": (avg, avg + 1, 600, 600000)}))
            runs.append(classify_run(self.cell, CONTROL_LOG, self.report))
        row = summarize_cell(self.cell, runs)["systems"]["CollisionResponse"]
        self.assertAlmostEqual(row["mean_ms"], 5.0)
        self.assertEqual((row["min_ms"], row["max_ms"]), (4.0, 6.0))
        self.assertAlmostEqual(row["upper_bound_95_ms"], 5.0 + 2.920 / 3 ** 0.5)
        self.assertEqual(row["entities_per_call"], 1000)

    def test_master_fails_keep_rule_1_at_the_positive_control(self):
        self.write_report(600)
        summary = summarize_cell(self.cell, [classify_run(self.cell, CONTROL_LOG, self.report)])
        verdict = rule1_verdict(self.cell, summary)
        self.assertTrue(verdict.startswith("fails"))
        self.assertIn("rows=10000 > 1000", verdict)
        self.assertIn("pairs=9000000 > 64000", verdict)

    def test_derived_readings_compare_the_two_worker_settings(self):
        cells = [parse_cell("response-n10000-m1000-dynamic-w0"),
                 parse_cell("response-n10000-m1000-dynamic-wauto")]
        summaries = {}
        for cell, avg in zip(cells, (10.0, 2.0)):
            self.report.write_text(report_text({
                "CollisionResponse": (avg, avg, 600, 600000),
                "Velocity3D": (0.01, 0.01, 600, 600000)}))
            summaries[cell.name] = summarize_cell(
                cell, [classify_run(cell, CONTROL_LOG, self.report)])
        lines = "\n".join(derived_readings(cells, summaries))
        self.assertIn("| Speedup S, CollisionResponse Avg(ms) w0 / wauto "
                      "| response-n10000-m1000-dynamic | 5.00 |", lines)
        self.assertIn("identical", lines)
        self.assertIn("10.00 ns a row", lines)

    def test_response_keep_rule_3_compares_the_two_static_counts(self):
        small = parse_cell("response-n100000-m10000-static-wauto")
        big = parse_cell("response-n300000-m10000-static-wauto")
        summaries = {}
        for cell, avg in ((small, 0.50), (big, 0.60)):
            line = CONTROL_LINE.replace(
                "colliders=10000 movers=1000",
                f"colliders={cell.colliders} movers={cell.movers}")
            self.report.write_text(report_text({
                "CollisionResponse": (avg, avg, 600, 600 * cell.movers)}))
            runs = [classify_run(cell, line + CLEAN, self.report) for _ in range(2)]
            summaries[cell.name] = summarize_cell(cell, runs)
        verdict = response_rule3_verdicts([small, big], summaries)
        self.assertEqual(len(verdict), 1)
        self.assertIn("1.20, passes", verdict[0])

    def test_packed_cell_is_recorded_beside_rule_3_and_never_gates(self):
        small = parse_cell("response-n100000-m10000-static-wauto")
        packed = parse_cell("response-n300000-m10000-static-s10-wauto")
        summaries = {}
        for cell, avg in ((small, 0.50), (packed, 0.90)):
            line = CONTROL_LINE.replace(
                "colliders=10000 movers=1000",
                f"colliders={cell.colliders} movers={cell.movers}")
            self.report.write_text(report_text({
                "CollisionResponse": (avg, avg, 600, 600 * cell.movers)}))
            runs = [classify_run(cell, line + CLEAN, self.report) for _ in range(2)]
            summaries[cell.name] = summarize_cell(cell, runs)
        verdict = response_rule3_verdicts([small, packed], summaries)
        self.assertEqual(len(verdict), 1)
        self.assertIn("Packed cell (recorded, not a gate)", verdict[0])
        self.assertIn("1.80, recorded", verdict[0])

    def test_response_baseline_ignores_only_converted_counters(self):
        cell = parse_cell("response-n10000-m1000-dynamic-w0")
        self.write_report(600)
        summary = summarize_cell(cell, [classify_run(cell, CONTROL_LOG, self.report)])
        previous = CONTROL_LINE.replace(
            "CollisionResponse.rows=10000", "CollisionResponse.rows=1"
        ).replace("CollisionResponse.pairs=9000000", "CollisionResponse.pairs=2")
        verdict = baseline_verdicts([cell], {cell.name: summary}, {cell.name: [previous]})
        self.assertIn("identical apart from converted counters", verdict[0])

    def test_an_over_cap_setting_is_not_compared_with_a_measured_one(self):
        serial = parse_cell("response-n100000-m10000-static-w0")
        parallel = parse_cell("response-n100000-m10000-static-wauto")
        self.write_report(600)
        over = summarize_cell(serial, [classify_run(serial, OVER_CAP_LOG, self.report)])
        line = CONTROL_LINE.replace("colliders=10000 movers=1000",
                                    "colliders=100000 movers=10000")
        measured = summarize_cell(parallel, [classify_run(parallel, line + CLEAN, self.report)])
        lines = "\n".join(derived_readings([serial, parallel],
                                           {serial.name: over, parallel.name: measured}))
        self.assertIn("not comparable", lines)
        self.assertNotIn("Speedup", lines)

    def test_the_soft_target_names_the_largest_cell_under_it(self):
        cells = [parse_cell("response-n10000-m100-static-wauto"),
                 parse_cell("response-n10000-m1000-static-wauto")]
        summaries = {}
        for cell, avg in zip(cells, (0.5, 4.0)):
            line = CONTROL_LINE.replace("movers=1000", f"movers={cell.movers}")
            runs = []
            for jitter in (0.0, 0.01):
                self.report.write_text(report_text({
                    "CollisionResponse": (avg + jitter, avg, 600, 600 * cell.movers)}))
                runs.append(classify_run(cell, line + CLEAN, self.report))
            summaries[cell.name] = summarize_cell(cell, runs)
        lines = "\n".join(derived_readings(cells, summaries))
        self.assertIn("| response-n10000-m1000-static | 4.0", lines)
        self.assertIn("ms, over |", lines)
        self.assertIn("| Largest response cell under 1.0 ms | response-n10000-m100-static "
                      "| 100 awake movers |", lines)


class CadenceTest(unittest.TestCase):
    """A system split into class rows, read beside its unclassed twin."""

    SLOW = parse_cell("events-movers-cadence4-n10000-m1000-static-w0")
    TOTALS = ("SCALE_STRESS_TOTALS updates=100 CollisionNotePlatform.rows={0} "
              "CollisionNotePlatform.pairs={0} BuildColliderIndex.rows={0}\n")
    CHANGE = "SCALE_STRESS_CHUNK_CHANGE update=52 rows=40 ms=0.1250 quiet_ms=0.0100\n"

    def classify(self, cell, rows, log):
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "run-1.txt"
            report.write_text(report_text(rows))
            return classify_run(cell, log + CONTROL_LOG, report)

    def slow_run(self):
        return self.classify(self.SLOW, {
            "CollisionNotePlatform": (0.10, 0.9, 600, 0),
            "CollisionNotePlatform[1]": (0.60, 0.7, 150, 150000),
            "BuildColliderIndex": (0.25, 2.0, 600, 0),
        }, self.TOTALS.format(25000))

    def test_a_systems_class_rows_sum_into_its_reading(self):
        row = self.slow_run()["systems"]["CollisionNotePlatform"]
        self.assertAlmostEqual(row["avg_ms"], (0.10 * 600 + 0.60 * 150) / 600)
        self.assertEqual((row["calls"], row["entities"]), (600, 150000))
        self.assertEqual(row["max_ms"], 0.9)
        self.assertEqual(row["class_calls"], {"1": 150})

    def test_the_verdict_sets_the_cell_beside_its_twin(self):
        twin_run = self.classify(self.SLOW.twin, {
            "CollisionNotePlatform": (1.00, 1.1, 600, 600000),
            "BuildColliderIndex": (1.00, 2.0, 600, 0),
        }, self.TOTALS.format(100000))
        cells = [self.SLOW.twin, self.SLOW]
        summaries = {self.SLOW.twin.name: summarize_cell(self.SLOW.twin, [twin_run]),
                     self.SLOW.name: summarize_cell(self.SLOW, [self.slow_run()])}
        text = "\n".join(cadence_verdicts(cells, summaries))
        self.assertIn("| CollisionNotePlatform[1] calls against 4 updates a call "
                      f"| {self.SLOW.name} | 150 of 600 |", text)
        self.assertIn("| 25000 / 100000 |", text)
        self.assertIn("0.2500 / 1.0000 ms = 0.250 |", text)

    def test_a_cadence_cell_with_no_class_row_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no class row"):
            self.classify(self.SLOW, {"CollisionNotePlatform": (1.0, 1.1, 600, 0)}, "")

    def test_the_chunk_change_cell_needs_and_records_its_line(self):
        cell = parse_cell("events-movers-chunk-change-n10000-m1000-static-w0")
        rows = {"CollisionNotePlatform": (1.0, 1.1, 600, 0)}
        with self.assertRaisesRegex(ValueError, "CHUNK_CHANGE"):
            self.classify(cell, rows, "")
        run = self.classify(cell, rows, self.CHANGE)
        verdicts = cadence_verdicts([cell], {cell.name: summarize_cell(cell, [run])})
        self.assertEqual(len(verdicts), 1)
        self.assertIn("40 rows in update 52: 0.1250 ms, 0.0100 ms with no change", verdicts[0])


class ResummarizeTest(unittest.TestCase):
    def test_rebuilds_the_summary_from_kept_rounds_and_skips_rejected_ones(self):
        cell = parse_cell("response-n10000-m1000-dynamic-w0")
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            (output / "cells.json").write_text(json.dumps({"cells": [cell.name]}))
            (output / "summary.json").write_text(json.dumps({"header": {
                "host": "test-host", "build_type": "Release", "commit": "abc"}}))
            for name, avg in (("round-1", 4.0), ("round-2", 6.0), ("round-2.rejected-1", 99.0)):
                directory = output / cell.name / name
                directory.mkdir(parents=True)
                (directory / "run-1.log").write_text(CONTROL_LOG)
                (directory / "run-1.txt").write_text(report_text({
                    "CollisionResponse": (avg, avg, 600, 600000)}))
            resummarize(output)
            summary = json.loads((output / "summary.json").read_text())
            row = summary["cells"][cell.name]["systems"]["CollisionResponse"]
            self.assertEqual(summary["cells"][cell.name]["runs"], 2)
            self.assertAlmostEqual(row["mean_ms"], 5.0)
            self.assertIn("`test-host`", (output / "summary.md").read_text())


class ResumeTest(unittest.TestCase):
    def test_a_finished_round_is_kept_and_an_unfinished_one_set_aside(self):
        cell = parse_cell("response-n10000-m1000-dynamic-w0")
        with tempfile.TemporaryDirectory() as temporary:
            finished = Path(temporary) / "round-1"
            finished.mkdir()
            (finished / "run-1.log").write_text(CONTROL_LOG)
            (finished / "run-1.txt").write_text(report_text({
                "CollisionResponse": (5.0, 5.0, 600, 600000)}))
            self.assertEqual(kept_run(cell, finished)["kind"], "measured")

            unfinished = Path(temporary) / "round-2"
            unfinished.mkdir()
            (unfinished / "run-1.log").write_text("ir-run: RESULT=CONTAMINATED\n")
            self.assertIsNone(kept_run(cell, unfinished))
            self.assertFalse(unfinished.exists())
            self.assertTrue((Path(temporary) / "round-2.rejected-1").is_dir())
            self.assertIsNone(kept_run(cell, Path(temporary) / "round-3"))

    def test_a_contaminated_round_with_a_full_report_is_set_aside(self):
        cell = parse_cell("response-n10000-m1000-dynamic-w0")
        with tempfile.TemporaryDirectory() as temporary:
            contaminated = Path(temporary) / "round-1"
            contaminated.mkdir()
            (contaminated / "run-1.log").write_text(
                CONTROL_LINE + "\nir-run: QUIET=breach\nir-run: RESULT=CONTAMINATED\n")
            (contaminated / "run-1.txt").write_text(report_text({
                "CollisionResponse": (5.0, 5.0, 600, 600000)}))
            self.assertIsNone(kept_run(cell, contaminated))
            self.assertTrue((Path(temporary) / "round-1.rejected-1").is_dir())

    def test_a_contaminated_over_cap_round_is_set_aside(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        with tempfile.TemporaryDirectory() as temporary:
            contaminated = Path(temporary) / "round-1"
            contaminated.mkdir()
            (contaminated / "run-1.log").write_text(
                OVER_CAP_LINE + "\nir-run: QUIET=breach\nir-run: RESULT=CONTAMINATED\n")
            self.assertIsNone(kept_run(cell, contaminated))
            self.assertTrue((Path(temporary) / "round-1.rejected-1").is_dir())

    def test_a_crashed_over_cap_round_is_set_aside(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        with tempfile.TemporaryDirectory() as temporary:
            crashed = Path(temporary) / "round-1"
            crashed.mkdir()
            (crashed / "run-1.log").write_text(OVER_CAP_LINE + CRASH)
            self.assertIsNone(kept_run(cell, crashed))
            self.assertTrue((Path(temporary) / "round-1.rejected-1").is_dir())

    def test_every_run_must_measure_one_release_binary(self):
        header = {"build_type": None, "commit": None, "binary_sha256": None}
        manifest = {"build_type": "Release", "binary_sha256": "a", "head": "0123456789abc",
                    "changes": ""}
        record_build(header, manifest, "cell")
        self.assertEqual(header["commit"], "012345678")
        with self.assertRaisesRegex(ValueError, "different binary"):
            record_build(header, {**manifest, "binary_sha256": "b"}, "cell")
        with self.assertRaisesRegex(ValueError, "Release"):
            record_build(header, {**manifest, "build_type": "Debug"}, "cell")


class RunCellTest(unittest.TestCase):
    REFUSED = "ir-run: QUIET=refused exe=x\nir-run: RESULT=HOST-NOT-QUIET exe=x exit=75\n"
    BUDGET = "ir-acquire: QUIET-BUDGET budget frees in 900s\n"

    def attempts(self, launch, log):
        """How many times a loop launches a run whose log is always `log`, and its error."""
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary) / "round-1"
            calls = []

            def fake_run(command):
                calls.append(command)
                directory.mkdir()
                (directory / "run-1.log").write_text(log)
                return subprocess.CompletedProcess(command, 1)

            with mock.patch("collider_controls.subprocess.run", side_effect=fake_run), \
                    mock.patch("collider_controls.time.sleep"), \
                    self.assertRaises(ValueError) as raised:
                launch(directory)
        return len(calls), str(raised.exception)

    def test_a_spent_budget_is_not_retried_and_a_busy_host_is(self):
        cell = parse_cell("events-all-n1000-m1000-dynamic-wauto")
        loops = {
            "cell": lambda directory: run_cell(cell, directory, []),
            "rule4": lambda directory: run_rule4_arm(
                RULE4_CELLS["response"], "master", Path("m"), directory, 30),
        }
        for name, launch in loops.items():
            with self.subTest(loop=name):
                count, error = self.attempts(launch, self.BUDGET + self.REFUSED)
                self.assertEqual(count, 1)
                self.assertIn("quiet budget is spent", error)
                count, error = self.attempts(launch, self.REFUSED)
                self.assertEqual(count, RETRIES + 1)
                self.assertNotIn("budget", error)

    def test_a_contaminated_over_cap_run_is_retried_and_set_aside(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        logs = [OVER_CAP_LINE + "\nir-run: QUIET=breach\nir-run: RESULT=CONTAMINATED\n",
                OVER_CAP_LOG]
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary) / "round-1"

            def fake_run(command):
                directory.mkdir()
                (directory / "run-1.log").write_text(logs.pop(0))
                return subprocess.CompletedProcess(command, 76 if logs else 1)

            with mock.patch("collider_controls.subprocess.run", side_effect=fake_run), \
                    mock.patch("collider_controls.time.sleep"):
                run = run_cell(cell, directory, [])
            self.assertEqual(run["kind"], "over-cap")
            self.assertEqual(logs, [])
            self.assertIn("RESULT=CONTAMINATED",
                          (Path(temporary) / "round-1.rejected-1" / "run-1.log").read_text())
            self.assertIn("RESULT=CLEAN", (directory / "run-1.log").read_text())

    def test_a_crashed_over_cap_run_is_rejected_without_a_retry(self):
        cell = parse_cell("events-all-n100000-m10000-static-wauto")
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary) / "round-1"
            calls = []

            def fake_run(command):
                calls.append(command)
                directory.mkdir()
                (directory / "run-1.log").write_text(OVER_CAP_LINE + CRASH)
                return subprocess.CompletedProcess(command, 134)

            with mock.patch("collider_controls.subprocess.run", side_effect=fake_run), \
                    mock.patch("collider_controls.time.sleep"):
                with self.assertRaisesRegex(ValueError, "RESULT=CRASH"):
                    run_cell(cell, directory, [])
            self.assertEqual(len(calls), 1)


if __name__ == "__main__":
    unittest.main()
