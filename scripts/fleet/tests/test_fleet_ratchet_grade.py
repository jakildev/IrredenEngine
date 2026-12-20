"""Unit seams for the trusted default-branch ratchet grader."""

import importlib.machinery
import importlib.util
import unittest
from pathlib import Path

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-ratchet-grade"
LOADER = importlib.machinery.SourceFileLoader("fleet_ratchet_grade", str(SUBJECT))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
MODULE = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(MODULE)


class RatchetGradeTest(unittest.TestCase):
    def test_default_branch_uses_stable_master_token(self):
        self.assertEqual(MODULE.base_tip("master"), "master")

    def test_post_targets_the_named_baseline_context(self):
        calls = []
        original = MODULE.run
        MODULE.run = lambda argv: calls.append(argv) or type("P", (), {"returncode": 0})()
        try:
            MODULE.post("a" * 40, "success", "fresh", "https://example.invalid/run")
        finally:
            MODULE.run = original
        self.assertIn("context=baseline-edits", calls[0])
        self.assertIn("state=success", calls[0])


if __name__ == "__main__":
    unittest.main()
