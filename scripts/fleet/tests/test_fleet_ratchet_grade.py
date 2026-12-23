"""Unit seams for the trusted default-branch ratchet grader."""

import importlib.machinery
import importlib.util
import io
import json
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-ratchet-grade"
LOADER = importlib.machinery.SourceFileLoader("fleet_ratchet_grade", str(SUBJECT))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
MODULE = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(MODULE)


class RatchetGradeTest(unittest.TestCase):
    RULES = ("1" * 40, "2" * 40)

    @staticmethod
    def pr(number=10, **overrides):
        row = {
            "number": number,
            "headRefOid": "a" * 40,
            "baseRefName": "master",
            "labels": [],
        }
        row.update(overrides)
        return row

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

    def test_unchanged_answer_is_not_reposted(self):
        current = {"state": "FAILURE", "description": "base=master label=0 rules=a:b"}
        self.assertTrue(
            MODULE.status_matches(current, "failure", "base=master label=0 rules=a:b")
        )
        self.assertFalse(
            MODULE.status_matches(current, "success", "base=master label=0 rules=a:b")
        )
        self.assertFalse(MODULE.status_matches(None, "failure", "anything"))

    def test_current_green_skips_the_checker(self):
        description = MODULE.status.description("master", False, *self.RULES)
        current = {"state": "SUCCESS", "description": description}
        with mock.patch.object(MODULE, "base_tip", return_value="master"), mock.patch.object(
            MODULE, "current_status", return_value=current
        ), mock.patch.object(MODULE, "git") as git:
            self.assertFalse(MODULE.grade_pr(self.pr(), self.RULES, ""))
        git.assert_not_called()

    def test_unchanged_red_is_checked_but_not_reposted(self):
        description = MODULE.status.description("master", False, *self.RULES)
        current = {"state": "FAILURE", "description": description}
        checked = SimpleNamespace(returncode=1, stdout=json.dumps({"reason": "raised"}), stderr="")
        with mock.patch.object(MODULE, "base_tip", return_value="master"), mock.patch.object(
            MODULE, "current_status", return_value=current
        ), mock.patch.object(MODULE, "git"), mock.patch.object(
            MODULE.subprocess, "run", return_value=checked
        ), mock.patch.object(MODULE, "post") as post:
            self.assertFalse(MODULE.grade_pr(self.pr(), self.RULES, ""))
        post.assert_not_called()

    def test_pending_answer_retries_and_settles_green(self):
        description = MODULE.status.description("master", False, *self.RULES)
        current = {"state": "PENDING", "description": description}
        checker = SimpleNamespace(returncode=0, stdout=json.dumps({"reason": "clean"}), stderr="")
        aggregate = SimpleNamespace(returncode=0)
        with mock.patch.object(MODULE, "base_tip", return_value="master"), mock.patch.object(
            MODULE, "current_status", return_value=current
        ), mock.patch.object(MODULE, "git"), mock.patch.object(
            MODULE.subprocess, "run", side_effect=[checker, aggregate]
        ), mock.patch.object(MODULE, "post") as post:
            self.assertTrue(MODULE.grade_pr(self.pr(), self.RULES, "url"))
        post.assert_called_once_with("a" * 40, "success", description, "url")

    def test_unreadable_checker_posts_pending(self):
        checker = SimpleNamespace(returncode=2, stdout="not json", stderr="broken output")
        aggregate = SimpleNamespace(returncode=0)
        with mock.patch.object(MODULE, "base_tip", return_value="master"), mock.patch.object(
            MODULE, "current_status", return_value=None
        ), mock.patch.object(MODULE, "git"), mock.patch.object(
            MODULE.subprocess, "run", side_effect=[checker, aggregate]
        ), mock.patch.object(MODULE, "post") as post:
            self.assertTrue(MODULE.grade_pr(self.pr(), self.RULES, ""))
        self.assertEqual(post.call_args.args[1], "pending")

    def test_main_uses_head_rules_and_isolates_one_bad_pr(self):
        calls = []

        def rule_oids(_root, ref):
            calls.append(ref)
            return self.RULES

        with mock.patch.object(
            MODULE.status, "rule_oids", side_effect=rule_oids
        ), mock.patch.object(
            MODULE, "gh_json", return_value=[self.pr(10), self.pr(11)]
        ), mock.patch.object(
            MODULE, "grade_pr", side_effect=[RuntimeError("unreadable"), False]
        ) as grade:
            stderr = io.StringIO()
            with redirect_stderr(stderr):
                self.assertEqual(MODULE.main(), 1)
        self.assertEqual(calls, ["HEAD"])
        self.assertEqual(grade.call_count, 2)
        self.assertIn("PR #10: unreadable", stderr.getvalue())

    def test_missing_default_branch_rules_fails_before_listing_prs(self):
        with mock.patch.object(MODULE.status, "rule_oids", return_value=None), mock.patch.object(
            MODULE, "gh_json"
        ) as gh_json:
            self.assertEqual(MODULE.main(), 1)
        gh_json.assert_not_called()


if __name__ == "__main__":
    unittest.main()
