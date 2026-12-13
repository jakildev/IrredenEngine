"""Tests for the shared stale-check classifier."""

import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).parent.parent
sys.path.insert(0, str(ROOT))

import fleet_gate_reader as subject  # noqa: E402


def run(run_id, path, conclusion, created, status="completed"):
    return {
        "id": run_id,
        "path": path,
        "conclusion": conclusion,
        "created_at": created,
        "status": status,
    }


class FakeReader(subject.GateReader):
    def __init__(self, runs, masters=None, suites=None):
        super().__init__("owner/repo")
        self.runs = runs
        self.masters_fixture = masters or {}
        self.suites_fixture = suites or {}

    def all_runs(self, _sha):
        return self.runs

    def load(self):
        self.branch = "master"
        self.gates = []

    def load_branch(self):
        self.branch = "master"

    def master_run(self, path):
        return self.masters_fixture.get(path)

    def failed_suites(self, run_id):
        return self.suites_fixture.get(run_id)

    def never_started(self, _run):
        return False


class StaleFailures(unittest.TestCase):
    def test_master_green_newer_is_stale(self):
        reader = FakeReader(
            [run(1, ".github/workflows/engine-tests.yml", "failure", "2026-01-01")],
            {".github/workflows/engine-tests.yml": run(
                2, ".github/workflows/engine-tests.yml", "success", "2026-01-02"
            )},
        )
        stale, reason = reader.stale_failures("head")
        self.assertEqual(reason, "")
        self.assertEqual(stale, [{
            "path": ".github/workflows/engine-tests.yml", "suites": [],
        }])

    def test_red_master_with_disjoint_suites_is_stale(self):
        path = ".github/workflows/fleet-tests.yml"
        reader = FakeReader(
            [run(1, path, "failure", "2026-01-01")],
            {path: run(2, path, "failure", "2026-01-02")},
            {1: {("fixed.py", "a")}, 2: {("other.py", "b")}},
        )
        stale, reason = reader.stale_failures("head")
        self.assertEqual(reason, "")
        self.assertEqual(stale[0]["suites"], ["fixed.py"])

    def test_same_suite_with_different_or_unknown_identity_is_own(self):
        path = ".github/workflows/fleet-tests.yml"
        master = {path: run(2, path, "failure", "2026-01-02")}
        for identity in ("head", subject.UNITEMIZED):
            with self.subTest(identity=identity):
                reader = FakeReader(
                    [run(1, path, "failure", "2026-01-01")],
                    master,
                    {1: {("same.py", identity)}, 2: {("same.py", "master")}},
                )
                self.assertEqual(
                    reader.stale_failures("head"),
                    ([], f"{path} still fails a suite that also fails on master"),
                )

    def test_mixed_inherited_and_fixed_suites_is_stale(self):
        path = ".github/workflows/fleet-tests.yml"
        reader = FakeReader(
            [run(1, path, "failure", "2026-01-01")],
            {path: run(2, path, "failure", "2026-01-02")},
            {
                1: {("fixed.py", "old"), ("inherited.py", "same")},
                2: {("inherited.py", "same"), ("other.py", "master")},
            },
        )
        stale, reason = reader.stale_failures("head")
        self.assertEqual(reason, "")
        self.assertEqual(stale[0]["suites"], ["fixed.py"])

    def test_stale_workflow_survives_an_inherited_workflow(self):
        stale_path = ".github/workflows/stale.yml"
        inherited_path = ".github/workflows/inherited.yml"
        reader = FakeReader(
            [
                run(1, stale_path, "failure", "2026-01-01"),
                run(3, inherited_path, "failure", "2026-01-01"),
            ],
            {
                stale_path: run(2, stale_path, "success", "2026-01-02"),
                inherited_path: run(4, inherited_path, "failure", "2026-01-02"),
            },
            {3: {("same.py", "same")}, 4: {("same.py", "same")}},
        )
        stale, reason = reader.stale_failures("head")
        self.assertEqual(reason, "")
        self.assertEqual(stale, [{"path": stale_path, "suites": []}])

    def test_identical_red_is_inherited(self):
        path = ".github/workflows/fleet-tests.yml"
        failures = {("same.py", "a")}
        reader = FakeReader(
            [run(1, path, "failure", "2026-01-01")],
            {path: run(2, path, "failure", "2026-01-02")},
            {1: failures, 2: failures},
        )
        self.assertEqual(
            reader.stale_failures("head"),
            ([], "head has only inherited failures"),
        )

    def test_older_master_and_inflight_head_are_excluded(self):
        path = ".github/workflows/engine-tests.yml"
        reader = FakeReader(
            [run(1, path, "failure", "2026-01-02")],
            {path: run(2, path, "success", "2026-01-01")},
        )
        self.assertEqual(reader.stale_failures("head"), ([], f"{path} is not stale"))
        reader.runs.append(run(3, path, None, "2026-01-03", "queued"))
        self.assertEqual(
            reader.stale_failures("head"), ([], "head has an in-flight run")
        )


class Eligibility(unittest.TestCase):
    def setUp(self):
        self.pr = {
            "number": 7,
            "headRefName": "feature",
            "headRefOid": "abc",
            "baseRefName": "master",
            "mergeable": "MERGEABLE",
            "labels": [{"name": "fleet:approved"}],
        }
        path = ".github/workflows/engine-tests.yml"
        self.reader = FakeReader(
            [run(1, path, "failure", "2026-01-01")],
            {path: run(2, path, "success", "2026-01-02")},
        )

    @mock.patch.object(subject, "gh_api")
    def test_eligible_and_merge_commit_guard(self, api):
        api.return_value = {"status": "ahead", "commits": [{"parents": [{}]}]}
        self.assertTrue(subject.classify_pr(self.reader, self.pr, [self.pr])["eligible"])
        api.return_value = {"status": "ahead", "commits": [{"parents": [{}, {}]}]}
        verdict = subject.classify_pr(self.reader, self.pr, [self.pr])
        self.assertEqual(verdict["reason"], "merge commit in range")
        api.return_value = {"status": "ahead", "total_commits": 2, "commits": [{}]}
        with self.assertRaisesRegex(subject.Unreadable, "truncated"):
            subject.classify_pr(self.reader, self.pr, [self.pr])

    def test_every_claim_namespace_and_open_child_are_excluded(self):
        for prefix in subject.CLAIM_PREFIXES:
            with self.subTest(prefix=prefix):
                pr = {**self.pr, "labels": [
                    {"name": "fleet:approved"}, {"name": f"{prefix}owner"},
                ]}
                self.assertEqual(subject.eligible_shape(pr, [pr]), "claim label")
        child = {
            **self.pr,
            "number": 8,
            "headRefName": "child",
            "baseRefName": "feature",
        }
        self.assertEqual(subject.eligible_shape(self.pr, [self.pr, child]), "open child")

    @mock.patch.object(subject, "classify_pr")
    @mock.patch.object(subject, "_live_prs")
    def test_repo_classification_skips_heads_without_failed_checks(self, live, classify):
        green = {
            **self.pr,
            "number": 6,
            "createdAt": "2026-01-01",
            "statusCheckRollup": [{"conclusion": "SUCCESS"}],
        }
        red = {
            **self.pr,
            "createdAt": "2026-01-02",
            "statusCheckRollup": [{"conclusion": "FAILURE"}],
        }
        live.return_value = [green, red]
        classify.return_value = {"eligible": True, "reason": "", "stale": []}
        rows = subject.classify_repo("owner/repo")
        self.assertEqual(rows[0]["reason"], "head has no failed check")
        classify.assert_called_once()
        self.assertEqual(classify.call_args.args[1]["number"], 7)


if __name__ == "__main__":
    unittest.main()
