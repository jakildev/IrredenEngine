"""Drive scripts/perf/instruction_count.py with a stub `/usr/bin/time -l`.

The stub prints a canned macOS report after the output a subject would print,
so the parsed counts are numbers this suite planted.
"""
import contextlib
import io
import json
import re
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "scripts/perf"))
import instruction_count  # noqa: E402

COUNTER_LINES = """           775624165  instructions retired
           251234567  cycles elapsed
"""
TIME_REPORT = """        0.05 real         0.05 user         0.00 sys
             1048576  maximum resident set size
                  10  involuntary context switches
""" + COUNTER_LINES + """             1147096  peak memory footprint
"""
PROOF_OUTPUT = """{"ms": 49.780, "iters": 100000, "ops": 96000000}
{"ms": 50.280, "iters": 101000, "ops": 96960000}
[  PASSED  ] 12 tests.
trixel origin offsets
"""

STUB_TIME = """import sys
from pathlib import Path
here = Path(__file__).parent
sys.stdout.write((here / "stdout").read_text())
sys.stderr.write((here / "stderr").read_text())
sys.exit(int((here / "status").read_text()))
"""


class MeasureTest(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name).resolve()
        self.build = self.root / "build"
        self.build.mkdir()
        for subject in instruction_count.SUBJECTS:
            (self.build / subject.binary).write_text("executable")
        self.output = self.root / "records/arm"
        stub = self.root / "time.py"
        stub.write_text(STUB_TIME)
        patcher = mock.patch.object(
            instruction_count, "TIME_COMMAND", [sys.executable, str(stub)])
        patcher.start()
        self.addCleanup(patcher.stop)
        self.canned()

    def canned(self, stderr=TIME_REPORT, stdout=PROOF_OUTPUT, status=0):
        (self.root / "stderr").write_text(stderr)
        (self.root / "stdout").write_text(stdout)
        (self.root / "status").write_text(str(status))

    def measure(self, *extra):
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors), contextlib.redirect_stdout(io.StringIO()):
            status = instruction_count.main(
                ["--build-dir", str(self.build), "--output", str(self.output),
                 "--runs", "2", *extra])
        return status, errors.getvalue()

    def assert_nothing_written(self):
        self.assertFalse(self.output.exists())

    def test_records_the_planted_counts(self):
        self.assertEqual(self.measure(), (0, ""))
        document = json.loads((self.output / "manifest.json").read_text())
        self.assertEqual(document["arm"], "quiet")
        self.assertFalse((self.output / "DIAGNOSTIC").exists())
        self.assertEqual([(run["subject"], run["index"]) for run in document["runs"]],
                         [(subject.name, index) for index in (1, 2)
                          for subject in instruction_count.SUBJECTS])
        for run in document["runs"]:
            self.assertEqual(run["instructions"], 775624165)
            self.assertEqual(run["cycles"], 251234567)
            self.assertGreater(run["wall_seconds"], 0)
            self.assertEqual((run["exit_code"], run["quiet"]), (0, "unknown"))

    def test_a_missing_count_is_an_error_and_writes_nothing(self):
        self.canned(stderr=TIME_REPORT.replace(COUNTER_LINES, ""))
        status, errors = self.measure()
        self.assertEqual(status, 2)
        self.assertIn("instructions retired", errors)
        self.assert_nothing_written()

    def test_a_count_printed_by_the_subject_is_not_the_count(self):
        self.canned(stderr=COUNTER_LINES + TIME_REPORT.replace(COUNTER_LINES, ""))
        self.assertEqual(self.measure()[0], 2)
        self.assert_nothing_written()
        decoy = TIME_REPORT.replace("775624165", "1")
        self.canned(stderr=decoy + TIME_REPORT)
        self.assertEqual(self.measure()[0], 0)
        document = json.loads((self.output / "manifest.json").read_text())
        self.assertEqual({run["instructions"] for run in document["runs"]}, {775624165})

    def test_a_failing_subject_writes_nothing(self):
        self.canned(status=3)
        status, errors = self.measure()
        self.assertEqual(status, 1)
        self.assertIn("exited 3", errors)
        self.assert_nothing_written()

    def test_a_filter_that_matched_no_test_is_refused(self):
        self.canned(stdout=PROOF_OUTPUT.replace("12 tests", "0 tests"))
        self.assertEqual(self.measure()[0], 1)
        self.assert_nothing_written()

    def test_a_missing_executable_is_refused(self):
        (self.build / "ir_ref_bench").unlink()
        self.assertEqual(self.measure()[0], 2)
        self.assert_nothing_written()

    def test_an_earlier_record_is_never_replaced(self):
        self.assertEqual(self.measure()[0], 0)
        before = (self.output / "manifest.json").read_bytes()
        self.assertEqual(self.measure()[0], 2)
        self.assertEqual((self.output / "manifest.json").read_bytes(), before)

    def test_load_runs_beside_busy_processes_and_stops_them(self):
        real_popen = instruction_count.subprocess.Popen
        busy = []

        def watched(argv, *args, **kwargs):
            process = real_popen(argv, *args, **kwargs)
            if instruction_count.BUSY_LOOP in argv:
                busy.append(process)
            return process

        with mock.patch.object(instruction_count.os, "cpu_count", return_value=2), \
                mock.patch.object(instruction_count.subprocess, "Popen", watched):
            self.assertEqual(self.measure("--load")[0], 0)
        self.assertEqual(len(busy), 2)
        self.assertTrue(all(process.returncode is not None for process in busy))
        document = json.loads((self.output / "manifest.json").read_text())
        self.assertEqual((document["arm"], document["busy_processes"]), ("loaded", 2))
        self.assertTrue((self.output / "DIAGNOSTIC").read_text().strip())

    def test_busy_processes_stop_when_a_run_fails(self):
        with self.assertRaises(KeyboardInterrupt):
            with instruction_count.busy_processes(1) as processes:
                self.assertIsNone(processes[0].poll())
                raise KeyboardInterrupt
        self.assertIsNotNone(processes[0].returncode)

    def test_a_busy_process_that_died_early_voids_the_arm(self):
        with self.assertRaises(instruction_count.Failure):
            with mock.patch.object(instruction_count, "BUSY_LOOP", "pass"), \
                    instruction_count.busy_processes(1) as processes:
                deadline = time.monotonic() + 30
                while processes[0].poll() is None and time.monotonic() < deadline:
                    time.sleep(0.01)


class CheckTest(unittest.TestCase):
    """Each arm: counts vary by about 0.1 %, wall times by about 10 %."""

    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name)
        self.doc = self.root / "trial.md"
        self.arms = {arm: self.document(arm) for arm in ("quiet", "loaded")}

    def document(self, arm):
        runs = []
        for index in range(1, 21):
            for subject in instruction_count.SUBJECTS:
                planted = subject.name == instruction_count.PLANTED_WORK
                base = 1_010_000 if planted else 1_000_000
                runs.append({"subject": subject.name, "index": index,
                             "argv": [subject.binary, *subject.arguments], "exit_code": 0,
                             "instructions": base + 50 * index, "cycles": 1,
                             "wall_seconds": 1 + index / 200})
        return {"arm": arm, "binary_sha256": {"ir_ref_bench": "same"}, "runs": runs}

    def run_of(self, arm, subject, index):
        return next(run for run in self.arms[arm]["runs"]
                    if (run["subject"], run["index"]) == (subject, index))

    def check(self, stated):
        for arm, document in self.arms.items():
            path = self.root / "records" / arm / "manifest.json"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(json.dumps(document))
        self.doc.write_text(stated)
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            status = instruction_count.main(
                ["--check", str(self.root / "records"), str(self.doc)])
        return status, output.getvalue()

    def assert_decision(self, decision):
        other = {"adopt": "reject", "reject": "adopt"}[decision]
        self.assertEqual(self.check(f"text\n\nDecision: {decision}\n")[0], 0)
        self.assertEqual(self.check(f"text\n\nDecision: {other}\n")[0], 1)

    def test_steady_and_sensitive_records_adopt(self):
        self.assert_decision("adopt")

    def test_one_unsteady_fixed_subject_rejects(self):
        self.run_of("loaded", "StaticWorld", 7)["instructions"] = 1_200_000
        self.assert_decision("reject")

    def test_the_bar_is_the_quiet_arms_wall_time(self):
        for index in range(1, 21):
            self.run_of("quiet", "StaticWorld", index)["wall_seconds"] = 1
        self.assert_decision("reject")
        self.arms["quiet"] = self.document("quiet")
        for index in range(1, 21):
            self.run_of("loaded", "StaticWorld", index)["wall_seconds"] = 1
        self.assert_decision("adopt")

    def test_overlapping_planted_work_rejects(self):
        self.run_of("loaded", instruction_count.PLANTED_WORK, 9)["instructions"] = 1_000_500
        self.assert_decision("reject")

    def test_the_control_subject_cannot_reject(self):
        self.run_of("loaded", "IrredenMathBench", 7)["instructions"] = 9_000_000
        self.assert_decision("adopt")

    def test_the_first_run_is_left_out(self):
        self.run_of("loaded", "IREntityTest", 1)["instructions"] = 9_000_000
        self.run_of("loaded", instruction_count.PLANTED_WORK, 1)["instructions"] = 1
        self.assert_decision("adopt")

    def test_the_doc_states_exactly_one_decision(self):
        self.assertEqual(self.check("no decision here\n")[0], 1)
        self.assertEqual(self.check("Decision: adopt\nDecision: reject\n")[0], 1)
        self.assertEqual(self.check("Decision: adopt later\n")[0], 1)

    def test_the_printed_table_carries_the_spreads(self):
        _, output = self.check("Decision: adopt\n")
        row = next(line for line in output.splitlines() if line.startswith("| `StaticWorld`"))
        self.assertEqual(re.findall(r"[\d.]+%", row), ["0.09%", "8.91%", "0.09%", "8.91%"])

    def test_unreadable_records_exit_2(self):
        breaks = {
            "a missing run": lambda arm: arm["runs"].pop(),
            "a repeated run": lambda arm: arm["runs"].append(arm["runs"][0]),
            "a missing key": lambda arm: arm["runs"][5].pop("instructions"),
            "other arguments": lambda arm: arm["runs"][6].update(argv=["ir_ref_bench"]),
            "another program": lambda arm: arm["runs"][6].update(argv=["other", "101000"]),
            "a failed run": lambda arm: arm["runs"][6].update(exit_code=1),
            "an empty count": lambda arm: arm["runs"][5].update(instructions=0),
            "the other arm": lambda arm: arm.update(arm="quiet"),
            "another executable": lambda arm: arm.update(binary_sha256={"ir_ref_bench": "new"}),
        }
        self.assertEqual(self.arms["loaded"]["runs"][6]["subject"],
                         instruction_count.PLANTED_WORK)
        for name, break_record in breaks.items():
            with self.subTest(name):
                self.arms["loaded"] = self.document("loaded")
                break_record(self.arms["loaded"])
                self.assertEqual(self.check("Decision: adopt\n")[0], 2)
        (self.root / "records/loaded/manifest.json").unlink()
        with contextlib.redirect_stderr(io.StringIO()):
            status = instruction_count.main(
                ["--check", str(self.root / "records"), str(self.doc)])
        self.assertEqual(status, 2)


if __name__ == "__main__":
    unittest.main()
