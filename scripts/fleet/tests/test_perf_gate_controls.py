"""Run each perf control in its own interpreter so imports cannot leak between tests."""

import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts/fleet"))
from fleet_test_subjects import PERF_CONTROLS  # noqa: E402


class PerfGateControls(unittest.TestCase):
    def test_controls(self):
        count = 0
        for pattern in PERF_CONTROLS:
            paths = sorted(path for path in ROOT.glob(pattern) if path.is_file())
            with self.subTest(pattern=pattern):
                self.assertTrue(paths, f"no controls matched {pattern}")
            for path in paths:
                with self.subTest(control=path.relative_to(ROOT).as_posix()):
                    python = path.suffix == ".py"
                    interpreter = sys.executable if python else shutil.which("bash") or "bash"
                    result = subprocess.run([interpreter, str(path)], cwd=ROOT,
                                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                            text=True, errors="replace")
                    count += 1
                    if result.returncode:
                        self.fail(f"exit {result.returncode}\n{result.stdout}")
                    if python and path.name != "test_baseline_layouts.py":
                        ran = re.search(r"^Ran [1-9]\d* tests? in ", result.stdout, re.M)
                    else:
                        ran = re.search(r"\bPASS\b|\b[1-9]\d* passed\b", result.stdout)
                    if not ran:
                        self.fail(f"no tests ran\n{result.stdout}")
        print(f"EVIDENCE: {count} perf controls ran")


if __name__ == "__main__":
    unittest.main()
