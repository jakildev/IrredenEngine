#!/usr/bin/env python3
"""Census rule, series parsing and history reading on synthetic reports."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import slow_block_census as census

CELL = "target=IRLuaPerfGrid,zoom=1,sub_mode=full,sub_base=1"
FLAT = [900.0] + [300.0] * 59
BLOCK = [900.0] + [300.0] * 9 + [400.0] * 18 + [300.0] * 32


def report(series):
    return ("=== PROFILE REPORT ===\nFrame time: avg=1ms\n\n"
            "--- Frame times (ms, in order) ---\n"
            + "".join(" ".join(f"{ms:.3f}" for ms in series[start:start + 10]) + "\n"
                      for start in range(0, len(series), 10))
            + "\n--- Update ticks (per frame, in order) ---\n1 1 1\n=== END REPORT ===\n")


class RuleTest(unittest.TestCase):
    def test_a_run_of_slow_frames_is_a_block(self):
        launch = census.measure("run", CELL, BLOCK)
        self.assertTrue(launch.has_block)
        self.assertEqual(launch.slow_frames, 18)
        self.assertEqual(launch.slow_ms, 7200.0)
        self.assertEqual(launch.last_slow_end_ms, sum(BLOCK[:28]))
        self.assertAlmostEqual(launch.slow_ratio, 4 / 3)
        self.assertAlmostEqual(launch.excess_share, 1800.0 / sum(BLOCK))

    def test_a_slow_first_frame_alone_is_not_a_block(self):
        launch = census.measure("run", CELL, FLAT)
        self.assertFalse(launch.has_block)
        self.assertEqual((launch.slow_frames, launch.slow_ms, launch.excess_share), (0, 0.0, 0.0))

    def test_the_rule_turns_at_five_frames_and_at_the_ratio(self):
        def slow(count, ms):
            return census.measure("run", CELL, FLAT[:-count] + [ms] * count)
        self.assertFalse(slow(4, 400.0).has_block)
        self.assertTrue(slow(5, 400.0).has_block)
        self.assertEqual(slow(5, 344.0).slow_frames, 0)
        self.assertEqual(slow(5, 346.0).slow_frames, 5)


class ReadingTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def tool(self, *args):
        return subprocess.run([sys.executable, census.__file__, *map(str, args)],
                              cwd=self.root, capture_output=True, text=True)

    def test_series_stops_at_the_next_section(self):
        self.assertEqual(census.frame_series(report(BLOCK)), BLOCK)
        self.assertEqual(census.frame_series("=== PROFILE REPORT ===\n"), [])

    def test_counts_reports_under_a_directory(self):
        for name, series in (("one", BLOCK), ("two", FLAT)):
            (self.root / name).mkdir()
            (self.root / name / f"{CELL}.txt").write_text(report(series))
        result = self.tool(self.root)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"| `{CELL}` | 2 | 1 | 18 | 7.2 | 1.33 |", result.stdout)
        rows = self.tool("--launches", self.root).stdout.splitlines()[2:]
        self.assertEqual([row.split("|")[-2].strip() for row in rows], ["yes", "no"])

    def test_nothing_read_is_not_a_clean_count(self):
        (self.root / "host.txt").write_text("no series\n")
        self.assertEqual(self.tool(self.root).returncode, 2)
        self.assertEqual(self.tool(self.root / "absent").returncode, 2)

    def test_history_reads_every_capture_not_only_the_tip(self):
        def git(*args):
            subprocess.run(["git", "-c", "user.name=fixture",
                            "-c", "user.email=fixture@example.invalid", *args],
                           cwd=self.root, check=True, capture_output=True)
        git("init", "-q")
        directory = self.root / "docs/perf/baseline_latest/slug"
        directory.mkdir(parents=True)
        for index, series in enumerate((BLOCK, BLOCK, FLAT)):
            distinct = [ms + 0.001 * index for ms in series]
            (directory / f"{CELL}.txt").write_text(report(distinct))
            git("add", "docs")
            git("commit", "-qm", "capture")
        result = self.tool("--history", "HEAD")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"| `{CELL}` | 3 | 2 |", result.stdout)


if __name__ == "__main__":
    unittest.main()
