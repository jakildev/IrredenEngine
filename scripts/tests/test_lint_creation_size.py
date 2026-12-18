"""Hermetic coverage for the creation source size ratchet."""

import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[1] / "lint_creation_size.py"
sys.path.insert(0, str(SUBJECT.parent))
lint = None
if SUBJECT.is_file():
    SPEC = importlib.util.spec_from_file_location("lint_creation_size", SUBJECT)
    lint = importlib.util.module_from_spec(SPEC)
    SPEC.loader.exec_module(lint)


@unittest.skipIf(lint is None, "lint_creation_size.py subject absent")
class CreationSizeTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.baseline = self.root / "baseline.json"
        self.paths = []
        self.patchers = [
            patch.object(lint, "REPO", self.root),
            patch.object(lint, "BASELINE", self.baseline),
            patch.object(lint, "tracked_files", lambda repo=self.root: list(self.paths)),
        ]
        for patcher in self.patchers:
            patcher.start()

    def tearDown(self):
        for patcher in reversed(self.patchers):
            patcher.stop()
        self.tmp.cleanup()

    def add(self, rel, lines):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("x\n" * lines)
        self.paths.append(rel)

    def seed(self, files=None, directories=None):
        self.baseline.write_text(
            json.dumps({"files": files or {}, "directories": directories or {}})
        )

    def run_main(self, *args):
        output = io.StringIO()
        errors = io.StringIO()
        with redirect_stdout(output), redirect_stderr(errors):
            result = lint.main(list(args))
        return result, output.getvalue(), errors.getvalue()

    def test_new_1001_line_file_fails(self):
        self.add("creations/demos/new/main.cpp", 1001)
        self.seed()
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("main.cpp: 1001 lines, budget 1000", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {}, "directories": {}},
                {"files": {}, "directories": {}},
                {"files": {}, "directories": {}},
            ),
        ):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )

    def test_baselined_file_growth_and_warning_band(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1210)
        self.seed({rel: 1200}, {root: 1200})
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("::warning", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
            ),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    0,
                )
            self.assertIn("::warning", output.getvalue())

        (self.root / rel).write_text("x\n" * 1211)
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("::error", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
            ),
        ):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )

    def test_directory_total_raise_fails(self):
        root = "creations/demos/large"
        large = f"{root}/main.cpp"
        self.add(large, 1200)
        self.add(f"{root}/helper.hpp", 21)
        self.seed({large: 1200}, {root: 1200})
        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {large: 1200}, "directories": {root: 1200}},
                {"files": {large: 1200}, "directories": {root: 1200}},
                {"files": {large: 1200}, "directories": {root: 1200}},
            ),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )
            self.assertIn("directory creations/demos/large", output.getvalue())

    def test_update_never_raises_and_drops_files_under_cap(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1101)
        self.seed({rel: 1100}, {root: 1100})
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn("refused to raise", errors)

        (self.root / rel).write_text("x\n" * 999)
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(json.loads(self.baseline.read_text()), {"files": {}, "directories": {}})

    def test_update_refuses_new_oversized_file_after_baseline_exists(self):
        self.add("creations/demos/new/main.cpp", 1001)
        self.seed()
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn("1000 -> 1001", errors)

    def test_baselined_file_requires_directory_total(self):
        rel = "creations/demos/large/main.cpp"
        self.add(rel, 1200)
        self.seed({rel: 1200}, {})
        result, _, errors = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("has no directory total", errors)

    def test_against_prints_baseline_raise(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1200)
        self.seed({rel: 1210}, {root: 1210})
        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(counts, current, {"files": {rel: 1200}, "directories": {root: 1200}}),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    0,
                )
            self.assertIn("baseline raised: file", output.getvalue())
            self.assertIn("baseline raised: directory", output.getvalue())


class ProductionTreeTest(unittest.TestCase):
    def test_committed_tree_fits_its_baseline(self):
        self.assertTrue(SUBJECT.is_file(), "lint_creation_size.py subject absent")
        result = subprocess.run(
            [sys.executable, str(SUBJECT)], capture_output=True, text=True
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("ok:", result.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
