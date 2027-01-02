"""Exercise the GCC warning gate and CI log reader without a build or network."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[2]
CHECK = SCRIPTS / "check_compiler_warnings.py"
sys.path.insert(0, str(SCRIPTS))

LINE = "src/a.hpp:8:3: warning: unused argument [-Wunused-parameter]\n"
COUNTS = {"src/a.hpp": {"-Wunused-parameter": 1}}


class Warnings(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.baseline = self.root / "scripts/compiler_warnings_baseline.json"
        self.baseline.parent.mkdir()
        (self.root / "src").mkdir()
        (self.root / "src/a.hpp").touch()
        for args in (["init", "-q"], ["add", "src"]):
            subprocess.run(["git", *args], cwd=self.root, check=True)

    def check(self, log, expected=0, baseline=COUNTS):
        (self.root / "log").write_text(log)
        self.baseline.write_text(json.dumps(baseline))
        result = subprocess.run(
            [sys.executable, str(CHECK), "--log", "log", "--baseline", str(self.baseline)],
            cwd=self.root, text=True, capture_output=True,
        )
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result.stdout

    def test_position_added_then_removed(self):
        planted = LINE.replace(":8:3:", ":8:7:")
        output = self.check(LINE + planted, 1)
        self.assertIn("src/a.hpp:8:7 [-Wunused-parameter]", output)
        self.assertIn("1 raised counts", output)
        self.assertIn("0 raised counts", self.check(LINE))

    def test_new_flag_even_when_another_disappears(self):
        output = self.check(LINE.replace("-Wunused-parameter", "-Wswitch"), 1)
        self.assertIn("src/a.hpp:8:3 [-Wswitch]", output)
        self.assertIn("1 new file/flag pairs", output)
        self.assertIn("stale src/a.hpp -Wunused-parameter: 1 -> 0", output)

    def test_absolute_duplicate_and_untracked_dependency(self):
        output = self.check(LINE + f"{self.root}/" + LINE + "build/_deps/" + LINE)
        self.assertIn("1 graded, 0 ungraded", output)

    def test_optimizer_warning_is_visible(self):
        output = self.check(LINE.replace("-Wunused-parameter", "-Warray-bounds="), baseline={})
        self.assertIn("ungraded src/a.hpp -Warray-bounds=", output)
        self.assertIn("0 graded, 1 ungraded", output)

    def test_seed_then_shrink_only(self):
        import tighten_compiler_warnings_baseline as updater

        report = self.check(LINE, 1, {})
        log = "".join("2026-01-01T00:00:00Z " + s for s in report.splitlines(True))
        args = ["--root", str(self.root)]
        with patch.object(updater, "gh_rows", return_value=[{"name": "linux-build", "id": 4}]), \
                patch.object(updater, "gh_api", return_value=log) as api:
            self.assertEqual(updater.main([*args, "--seed-run", "3"]), 0)
            api.assert_called_once_with("actions/jobs/4/logs")
        self.assertEqual(json.loads(self.baseline.read_text()), COUNTS)

        self.baseline.write_text(json.dumps({"src/a.hpp": {"-Wunused-parameter": 2, "-Wall": 1}}))
        with patch.object(updater, "newest_green_job", return_value=7) as newest, \
                patch.object(updater, "gh_api", return_value=log):
            self.assertEqual(updater.main(args), 0)
            newest.assert_called_once_with("linux-build")
            self.assertEqual(json.loads(self.baseline.read_text()), COUNTS)
            self.baseline.write_text("{}")
            self.assertEqual(updater.main(args), 0)
            self.assertEqual(self.baseline.read_text(), "{}")

    def test_incomplete_ambiguous_or_invalid_reports_do_not_tighten(self):
        import tighten_compiler_warnings_baseline as updater

        report = self.check(LINE)
        original = self.baseline.read_bytes()
        for log in ("", report * 2, report.replace("1 graded", "0 graded"),
                    report.replace("counts: {", "counts: !")):
            with patch.object(updater, "newest_green_job", return_value=7), \
                    patch.object(updater, "gh_api", return_value=log):
                self.assertEqual(updater.main(["--root", str(self.root)]), 0)
                self.assertEqual(self.baseline.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
