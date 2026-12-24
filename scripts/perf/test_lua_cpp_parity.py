#!/usr/bin/env python3
"""Fixture coverage for Lua-to-C++ parity workload compatibility."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("lua_cpp_parity.py")
CELL_ID = "zoom=1,sub_mode=off,target={}"


class LuaCppParityTest(unittest.TestCase):
    def write_run(self, directory, cpp_workload=None, lua_workload=None,
                  include_eval=False):
        run_dir = Path(directory)
        reports = [
            ("cpp.txt", "IRPerfGrid", cpp_workload, "10.000"),
            ("lua.txt", "IRLuaPerfGrid", lua_workload, "15.000"),
        ]
        if include_eval:
            reports.append(("eval.txt", "IRLuaPerfGridEval", lua_workload, "40.000"))
        cells = []
        for report_name, target, workload, average in reports:
            lines = ["=== PROFILE REPORT ==="]
            if workload is not None:
                lines.append(f"Workload: {workload}")
            lines.append(
                "Frame time: "
                f"avg={average}ms p50={average}ms p95={average}ms "
                f"p99={average}ms min={average}ms max={average}ms"
            )
            (run_dir / report_name).write_text("\n".join(lines) + "\n")
            cells.append({"id": CELL_ID.format(target), "report": report_name})
        (run_dir / "manifest.json").write_text(json.dumps({"cells": cells}))
        return run_dir

    def parity_output(self, run_dir):
        result = subprocess.run(
            [sys.executable, str(SCRIPT), str(run_dir)],
            check=True,
            capture_output=True,
            text=True,
        )
        return result.stdout

    def test_conflicting_shared_settings_are_not_compared(self):
        with tempfile.TemporaryDirectory() as directory:
            output = self.parity_output(self.write_run(
                directory,
                "perf_grid spacing=1 density=8",
                "lua_perf_grid spacing=2 density=8",
            ))

        self.assertIn("## not compared", output)
        self.assertIn("conflicting shared settings: spacing: cpp=1, lua=2", output)
        self.assertIn("cpp workload: `perf_grid spacing=1 density=8`", output)
        self.assertIn("lua workload: `lua_perf_grid spacing=2 density=8`", output)
        self.assertIn("No cells compared — no parity verdict.", output)
        self.assertNotIn("All 0 compared cell(s)", output)
        self.assertNotIn("1.500x", output)
        self.assertNotIn("⚠", output)

    def test_equal_shared_settings_keep_the_ratio(self):
        with tempfile.TemporaryDirectory() as directory:
            output = self.parity_output(self.write_run(
                directory,
                "perf_grid spacing=1 density=8 mode=voxel_set",
                "lua_perf_grid spacing=1 density=8",
            ))

        self.assertNotIn("## not compared", output)
        self.assertIn("1.500x ⚠", output)

    def test_reports_without_workloads_keep_legacy_comparison(self):
        with tempfile.TemporaryDirectory() as directory:
            output = self.parity_output(self.write_run(directory))

        self.assertNotIn("## not compared", output)
        self.assertIn("1.500x ⚠", output)

    def test_eval_target_emits_three_way_table(self):
        with tempfile.TemporaryDirectory() as directory:
            run_dir = self.write_run(directory, include_eval=True)
            result = subprocess.run(
                [sys.executable, str(SCRIPT), str(run_dir),
                 "--eval", "IRLuaPerfGridEval"],
                check=True,
                capture_output=True,
                text=True,
            )

        self.assertIn("C++/CODEGEN/EVAL parity", result.stdout)
        self.assertIn("1.500x", result.stdout)
        self.assertIn("4.000x", result.stdout)


if __name__ == "__main__":
    unittest.main()
