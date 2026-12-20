"""Projection coverage for the host-local weekly feedback lane."""

import importlib.machinery
import importlib.util
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
SUBJECT_EXISTS = (SCRIPT.parent / "fleet_feedback_review.py").exists()
if SUBJECT_EXISTS:
    LOADER = importlib.machinery.SourceFileLoader("feedback_review_scout", str(SCRIPT))
    SPEC = importlib.util.spec_from_loader("feedback_review_scout", LOADER)
    MODULE = importlib.util.module_from_spec(SPEC)
    LOADER.exec_module(MODULE)
else:
    MODULE = None


class MissingSubjectTest(unittest.TestCase):
    @unittest.skipIf(SUBJECT_EXISTS, "subject is present")
    def test_subject_exists(self):
        self.fail("fleet_feedback_review.py is not present")


@unittest.skipIf(MODULE is None, "subject is absent")
class FeedbackReviewProjectionTest(unittest.TestCase):
    def _feedback(self, root: Path, count: int = 20):
        text = "".join(f"## 2026-12-19 — snag {index}\nfix {index}\n"
                       for index in range(count))
        (root / "pool-1.md").write_text(text)

    def _project(self, root: Path, **extra):
        env = {
            "FLEET_FEEDBACK_REVIEW": "1",
            "FLEET_FEEDBACK_DIR": str(root),
            "FLEET_FEEDBACK_REVIEW_NOW": "2026-12-20T12:00:00",
            **extra,
        }
        with patch.dict(os.environ, env, clear=False):
            return MODULE.project_feedback_review({"repos": {}})

    def test_due_and_follower_project_same_marker_only(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self._feedback(root)
            (root / ".last-reviewed").write_text("2026-12-13T12:00:00\n")
            expected = [{"kind": "weekly", "marker": "2026-12-13T12:00:00"}]
            self.assertEqual(expected, self._project(root))
            with patch.dict(os.environ, {
                    "FLEET_FEEDBACK_REVIEW": "1", "FLEET_FEEDBACK_DIR": str(root),
                    "FLEET_FEEDBACK_REVIEW_NOW": "2026-12-20T12:00:00"}, clear=False):
                self.assertEqual(expected, MODULE.project_feedback_review(
                    {"repos": {"engine": {"leader": False}}}
                ))

    def test_not_due(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self._feedback(root)
            (root / ".last-reviewed").write_text("2026-12-14T12:00:00\n")
            self.assertEqual([], self._project(root))

    def test_due_but_too_few_entries(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self._feedback(root, 19)
            (root / ".last-reviewed").write_text("2026-12-13T12:00:00\n")
            self.assertEqual([], self._project(root))

    def test_disabled(self):
        with tempfile.TemporaryDirectory() as temp:
            with patch.dict(os.environ, {"FLEET_FEEDBACK_REVIEW": "0",
                                         "FLEET_FEEDBACK_DIR": temp}, clear=False):
                self.assertEqual([], MODULE.project_feedback_review({"repos": {}}))

    def test_attempt_cap_suppresses_marker_and_leaves_alert(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self._feedback(root)
            marker = "2026-12-13T12:00:00"
            (root / ".last-reviewed").write_text(marker + "\n")
            (root / ".weekly-attempts.json").write_text(
                '{"marker":"2026-12-13T12:00:00","count":3}\n'
            )
            alerts = root / "alerts"
            self.assertEqual([], self._project(root, FLEET_ALERTS_DIR=str(alerts)))
            self.assertIn("attempts=3",
                          (alerts / "feedback-review-attempt-cap").read_text())


if __name__ == "__main__":
    unittest.main()
