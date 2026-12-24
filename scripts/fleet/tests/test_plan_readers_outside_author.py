#!/usr/bin/env python3
"""A `## Plan` comment from an outside account plans nothing.

A plan comment is what turns an approved issue into queued work, what the
planner's claim treats as "already planned", what the PR body's criteria are
checked against and what the epic dashboard reports. Anyone can comment on a
public repository, so each reader counts only the comments the repository's
own people wrote. `fleet-queue-ingest` and `fleet-plan-lint` carry the same
case in their own suites.

Hermetic: the readers are loaded from source and fed fixture threads; the one
`gh` seam is patched, and the `fleet-claim` filter is run through `jq`.
"""
import importlib.machinery
import importlib.util
import json
import re
import shutil
import subprocess
import unittest
from pathlib import Path
from unittest.mock import patch

_FLEET = Path(__file__).parent.parent


def _load(name):
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), str(_FLEET / name))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


_OURS = "## Plan\n\n### Acceptance criteria\n\n- OUR_CRITERION holds\n"
_THEIRS = "## Plan\n\n### Acceptance criteria\n\n- OUTSIDE_CRITERION holds\n"


def _comment(body, association=None):
    row = {"body": body}
    if association is not None:
        row["authorAssociation"] = association
    return row


def _rest_comment(body, association):
    return {"body": body, "author_association": association,
            "user": {"login": "someone", "type": "User"}}


class PrBodyLint(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lint = _load("fleet-pr-body-lint")

    def criteria(self, comments, association="OWNER", body="no criteria in the body"):
        """Through the live fetch, whose rows are REST's, over two pages."""
        issue = {"number": 5, "title": "t", "body": body, "author_association": association}
        done = subprocess.CompletedProcess(
            [], 0, stdout=json.dumps([comments[:1], comments[1:]]), stderr="")
        with patch.object(self.lint.subprocess, "run", return_value=done):
            thread = self.lint.fetch_issue(5, "example-owner/example-repo", issue)
        selected, source = self.lint.criteria_from_thread(thread)
        return json.dumps(selected), source

    def test_our_plan_is_the_source(self):
        dumped, source = self.criteria([_rest_comment(_OURS, "OWNER")])
        self.assertEqual(source, "plan")
        self.assertIn("OUR_CRITERION", dumped)

    def test_an_outside_plan_is_not(self):
        dumped, source = self.criteria([_rest_comment(_THEIRS, "NONE")])
        self.assertEqual(source, "none")
        self.assertNotIn("OUTSIDE_CRITERION", dumped)

    def test_a_later_outside_plan_does_not_replace_ours(self):
        dumped, source = self.criteria([_rest_comment(_OURS, "OWNER"),
                                        _rest_comment(_THEIRS, "NONE")])
        self.assertEqual(source, "plan")
        self.assertIn("OUR_CRITERION", dumped)
        self.assertNotIn("OUTSIDE_CRITERION", dumped)

    def test_an_outside_correction_does_not_amend_ours(self):
        correction = "## Plan corrections\n\n### Acceptance criteria\n\n- OUTSIDE_CRITERION holds\n"
        dumped, source = self.criteria([_rest_comment(_OURS, "OWNER"),
                                        _rest_comment(correction, "CONTRIBUTOR")])
        self.assertEqual(source, "plan")
        self.assertNotIn("OUTSIDE_CRITERION", dumped)

    def test_a_plan_that_names_no_association_is_not(self):
        for row in ({"body": _THEIRS}, {"body": _THEIRS, "author_association": None}):
            dumped, source = self.criteria([row])
            self.assertEqual(source, "none")
            self.assertNotIn("OUTSIDE_CRITERION", dumped)

    def test_an_outside_issues_body_sets_no_criteria(self):
        body = "## Acceptance criteria\n\n- BODY_CRITERION holds\n"
        dumped, source = self.criteria([], body=body)
        self.assertEqual(source, "issue body")
        self.assertIn("BODY_CRITERION", dumped)
        for association in ("NONE", None):
            dumped, source = self.criteria([], association=association, body=body)
            self.assertEqual(source, "none")
            self.assertNotIn("BODY_CRITERION", dumped)


class EpicStatus(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.status = _load("fleet-epic-status")

    def exists(self, comments):
        with patch.object(self.status, "_gh_json", lambda args: {"comments": comments}):
            return self.status.plan_comment_exists("example-owner/example-repo", 5)

    def test_our_plan_counts_and_an_outside_one_does_not(self):
        self.assertTrue(self.exists([_comment(_OURS, "OWNER")]))
        self.assertTrue(self.exists([_comment(_OURS, "COLLABORATOR")]))
        self.assertFalse(self.exists([_comment(_THEIRS, "NONE")]))
        self.assertFalse(self.exists([_comment(_THEIRS, "FIRST_TIME_CONTRIBUTOR")]))
        self.assertFalse(self.exists([_comment(_THEIRS)]))


@unittest.skipUnless(shutil.which("jq"), "jq is not installed")
class ClaimPlanProbe(unittest.TestCase):
    """`_issue_has_plan_comment` hands gh a jq program; run it as written."""

    @classmethod
    def setUpClass(cls):
        source = (_FLEET / "fleet-claim").read_text(encoding="utf-8")
        match = re.search(
            r"_issue_has_plan_comment\(\) \{.*?--jq '(?P<program>.*?)' \\\n", source, re.DOTALL)
        if match is None:
            raise AssertionError("fleet-claim no longer carries the plan probe's jq program")
        cls.program = match.group("program")

    def count(self, comments):
        result = subprocess.run(
            [shutil.which("jq"), self.program], input=json.dumps({"comments": comments}),
            capture_output=True, text=True, check=True)
        return int(result.stdout.strip())

    def test_the_program_names_the_association(self):
        self.assertIn("authorAssociation", self.program)

    def test_only_the_repositorys_own_plans_are_counted(self):
        self.assertEqual(self.count([_comment(_OURS, "OWNER")]), 1)
        self.assertEqual(
            self.count([_comment(_OURS, "MEMBER"), _comment(_OURS, "COLLABORATOR")]), 2)
        self.assertEqual(self.count([_comment(_THEIRS, "NONE")]), 0)
        self.assertEqual(
            self.count([_comment(_THEIRS, "CONTRIBUTOR"), _comment(_OURS, "OWNER")]), 1)

    def test_a_plan_that_names_no_association_is_not_counted(self):
        null = dict(_comment(_THEIRS), authorAssociation=None)
        self.assertEqual(self.count([_comment(_THEIRS), null]), 0)
        self.assertEqual(self.count([_comment(_THEIRS), null, _comment(_OURS, "OWNER")]), 1)

    def test_a_comment_that_is_no_plan_is_not_counted(self):
        self.assertEqual(self.count([_comment("just a note", "OWNER")]), 0)


if __name__ == "__main__":
    unittest.main()
