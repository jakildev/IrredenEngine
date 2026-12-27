"""Clock-controlled session samples, from a live parker row through the final report."""

import contextlib
import importlib.util
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

HELPER = Path(__file__).resolve().parents[3] / "engine/tools/lib/quiet_window.py"
if not HELPER.exists():
    print(f"SKIP: missing {HELPER}", file=sys.stderr)
    sys.exit(3)


class LaunchTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.enterContext(patch.dict(os.environ, IR_LOCK_ROOT=temp.name))
        os.environ.pop("IR_QUIET_NOW", None)
        spec = importlib.util.spec_from_file_location("quiet_window", HELPER)
        self.q = q = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(q)
        self.clock = 900.0
        self.enterContext(patch.object(q.time, "time", self.tick))
        self.enterContext(patch.object(q.time, "sleep", self.advance))
        self.enterContext(patch.object(q, "pid_alive", return_value=True))
        self.enterContext(patch.object(q, "process_start", return_value=1))
        self.enterContext(patch.object(q, "windows_native_pid", return_value=42))
        self.lease = q.lease_path("young")
        self.run_cmd("lease-create", "young", "--pid", "42")
        self.meta = q.read_json(self.lease / "lease.json")
        self.stamp = self.lease / ("launch-" + self.meta["id"])
        self.record = q.RECORDS / "hold" / "record.json"

    def tick(self):
        self.clock += .00001
        return self.clock

    def advance(self, seconds):
        self.clock += seconds

    def run_cmd(self, *words):
        args = self.q.parser().parse_args(words)
        return args.func(args)

    def hold(self, *samples, launch=1000., spanning=False, gap=False, cause=None, command=0):
        q = self.q
        barrier = 1597.
        record = dict(pid=42, phase="held", requested_at=1590., barrier_at=barrier,
                      snapshot=["young"], linger_seconds=0, max_seconds=2000,
                      settle_cpu=.25, settle_sample_seconds=2)
        q.atomic_json(self.record, record)
        readings = iter([(.01, 1595., 1598.), *samples])
        self.clock = 1595.
        report = self.root / "report"
        stderr = io.StringIO()
        result = []
        write = q.write_parker

        def sample(*args, **kwargs):
            reading = next(readings)
            if reading is None:
                self.clock = 1605.
                raise OSError("sample unavailable")
            self.clock = reading[2]
            return reading

        def publish(path, row):
            write(path, row)
            if row["covered_through"] < 1598.:
                # The sampler was already bound before the runtime launched.
                if launch is not None:
                    q.atomic_json(self.stamp, {"at": launch})
                return
            if result or row["covered_through"] < release:
                return
            if spanning:
                q.atomic_json(path.with_name("other.json"), dict(
                    pid=41, state="parked", quiet_since=1590., covered_through=3000.))
            if gap:
                path.unlink()
            if cause:
                q.event(cause, "other")
            self.clock = release - .00001
            with contextlib.redirect_stderr(stderr):
                result.append(self.run_cmd("finish", "hold", str(command), "--report", str(report)))

        release = samples[-1][2] if samples[-1] else 1605.00001
        with patch.object(q, "sample_cores", sample), patch.object(q, "write_parker", publish):
            self.run_cmd("park", "young")
        self.assertEqual(len(result), 1)
        return result[0], report.read_text().splitlines(), stderr.getvalue()

    def test_one_cpu_second(self):
        self.assertEqual(self.hold((.5, 1605., 1607.)),
                         (0, ["GUARDED", "young exempt 0.500 1605.000000-1607.000000"], ""))

    def test_split_and_duplicate_observations(self):
        code, lines, _ = self.hold((.27, 1603., 1605.), (.27, 1603., 1605.),
                                   (.27, 1605., 1607.), (.01, 1607., 1609.))
        self.assertEqual(code, 0)
        self.assertEqual(sum("exempt" in line for line in lines), 3)

    def test_positive_overlap(self):
        code, lines, _ = self.hold((.5, 1599., 1601.), (.5, 1611., 1613.))
        self.assertEqual((code, len(lines)), (0, 3))

    def test_endpoints_and_later_work(self):
        code, lines, _ = self.hold((.5, 1598., 1600.), (.5, 1605., 1607.),
                                   (.5, 1612., 1614.), (.5, 1665., 1667.), (.5, 2205., 2207.))
        self.assertEqual((code, lines[0]), (76, "BREACH"))
        self.assertIn("young uncovered", lines)
        self.assertEqual(sum("busy" in line for line in lines), 4)
        self.assertIn("young exempt 0.500 1605.000000-1607.000000", lines)

    def test_real_threshold(self):
        self.assertEqual(self.hold((.25, 1605., 1607.)),
                         (0, ["GUARDED", "young exempt 0.250 1605.000000-1607.000000"], ""))

    def test_error_at_threshold_with_another_spanning_row(self):
        code, lines, _ = self.hold(None, spanning=True)
        self.assertEqual((code, lines[0]), (76, "BREACH"))
        self.assertEqual(lines[1], "young busy 0.250 1605.000010-1605.000020")

    def test_invalid_or_missing_stamp(self):
        for launch in (None, "bad", 899., 1100., float("nan")):
            with self.subTest(launch=launch):
                self.assertEqual(self.hold((.5, 1605., 1607.), launch=launch)[0], 76)

    def test_sixty_seconds_later(self):
        code, lines, _ = self.hold((.5, 1665., 1667.))
        self.assertEqual((code, lines[0]), (76, "BREACH"))
        self.assertIn("young busy 0.500 1665.000000-1667.000000", lines)

    def test_independent_launch_times(self):
        self.run_cmd("lease-create", "other", "--pid", "43")
        other = self.q.lease_path("other")
        meta = self.q.read_json(other / "lease.json")
        self.q.atomic_json(other / ("launch-" + meta["id"]), {"at": 1000.})
        code, lines, _ = self.hold((.5, 1605., 1607.), launch=940.)
        self.assertEqual(code, 76)
        self.assertIn("young busy 0.500 1605.000000-1607.000000", lines)

    def test_tag_reuse(self):
        self.q.atomic_json(self.stamp.with_name("launch-old"), {"at": 1000.})
        self.assertEqual(self.hold((.5, 1605., 1607.), launch=None)[0], 76)

    def test_gap(self):
        code, lines, _ = self.hold((.5, 1605., 1607.), gap=True)
        self.assertEqual(code, 76)
        self.assertIn("young uncovered", lines)

    def test_independent_breach(self):
        code, lines, errors = self.hold((.5, 1605., 1607.), cause="lease-created", command=9)
        self.assertEqual((code, lines[0]), (9, "BREACH"))
        self.assertIn("other lease-created", lines)
        self.assertNotIn("exempt", errors)
        self.assertIn("young exempt 0.500 1605.000000-1607.000000", lines)


if __name__ == "__main__":
    unittest.main()
