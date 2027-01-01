"""Tests for the shared stale-check classifier."""

import base64
import re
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
    def __init__(self, runs, masters=None, suites=None, gates=None):
        super().__init__("owner/repo")
        self.runs = runs
        self.masters_fixture = masters or {}
        self.suites_fixture = suites or {}
        self.gates_fixture = gates or []

    def all_runs(self, _sha):
        return self.runs

    def load(self):
        self.branch = "master"
        self.gates = self.gates_fixture

    def load_branch(self):
        self.branch = "master"

    def master_run(self, path, skip_cancelled=False):
        return self.masters_fixture.get(path)

    def failed_suites(self, run_id):
        return self.suites_fixture.get(run_id)

    def never_started(self, _run):
        return False


class RunStateCommand(unittest.TestCase):
    def read(self, **listing):
        argv = ["fleet_gate_reader.py", "run-state",
                "--repo", "owner/repo", "--sha", "abc"]
        with mock.patch.object(subject, "gh_api_list", **listing), \
                mock.patch.object(sys, "argv", argv), \
                mock.patch("builtins.print") as printed:
            subject.main()
        printed.assert_called_once()
        return printed.call_args.args[0]

    def test_head_with_an_unfinished_run(self):
        path = ".github/workflows/engine-tests.yml"
        for status in ("queued", "in_progress", "pending"):
            with self.subTest(status=status):
                self.assertEqual(self.read(return_value=[
                    run(1, path, "success", "2026-01-01"),
                    run(2, path, None, "2026-01-02", status),
                ]), "unfinished")

    def test_head_whose_runs_are_all_finished(self):
        path = ".github/workflows/engine-tests.yml"
        self.assertEqual(self.read(return_value=[
            run(1, path, "failure", "2026-01-01"),
        ]), "finished")

    def test_head_with_no_run(self):
        self.assertEqual(self.read(return_value=[]), "none")

    def test_unreadable_run_list_exits_nonzero(self):
        with self.assertRaises(SystemExit) as raised:
            self.read(side_effect=subject.Unreadable("gh api runs: HTTP 502"))
        self.assertEqual(raised.exception.code, "gh api runs: HTTP 502")


class StaleFailures(unittest.TestCase):
    def test_cancelled_newest_master_run_is_skipped(self):
        path = ".github/workflows/engine-tests.yml"
        reader = subject.GateReader("owner/repo")
        reader.branch = "master"
        reader.all_runs = lambda _sha: [run(1, path, "failure", "2026-01-01")]
        reader.never_started = lambda _run: False

        def api(request):
            if "/actions/workflows/engine-tests.yml/runs" in request:
                return {"workflow_runs": [
                    run(3, path, "cancelled", "2026-01-03"),
                    run(2, path, "success", "2026-01-02"),
                ]}
            if "/actions/runs/2/jobs" in request:
                return {"jobs": [{"id": 20, "conclusion": "success"}]}
            raise AssertionError(f"unmodelled read: {request}")

        with mock.patch.object(subject, "gh_api", side_effect=api):
            stale, reason = reader.stale_failures("head")
        self.assertEqual((stale, reason), ([{"path": path, "suites": []}], ""))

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


class PrGate(unittest.TestCase):
    def test_a_path_filtered_workflow_is_not_a_gate(self):
        """So a head it never started on carries no missing-run hold."""
        workflows = ROOT.parent.parent / subject.WORKFLOW_DIR
        for name, expected in (
            ("engine-tests.yml", False),
            ("perf-gate.yml", False),
            ("render-harness-tests.yml", False),
            ("fleet-tests.yml", True),
        ):
            text = (workflows / name).read_text(encoding="utf-8")
            self.assertEqual(subject.pr_gate(text), expected, name)


class BaseReading(unittest.TestCase):
    def test_successful_skipped_runs_carry_the_nearest_first_parent_reading(self):
        reader = subject.GateReader("owner/repo")
        reader.branch = "master"
        runs = {
            "base": {"id": 3},
            "parent": {"id": 2},
            "graded": {"id": 1, "conclusion": "failure"},
        }
        with mock.patch.object(reader, "master_run_at",
                               side_effect=lambda _path, sha: runs[sha]), \
                mock.patch.object(reader, "run_grade",
                                  side_effect=["skipped", "skipped", "red"]), \
                mock.patch.object(reader, "first_parent",
                                  side_effect=lambda sha: {
                                      "base": "parent", "parent": "graded"}[sha]):
            self.assertEqual(reader.base_reading("workflow.yml", "base"),
                             ("read", runs["graded"]))

    def test_a_path_filtered_commit_with_no_run_carries_its_parent_reading(self):
        reader = subject.GateReader("owner/repo")
        reader.branch = "master"
        green = {"id": 1, "status": "completed", "conclusion": "success"}
        with mock.patch.object(reader, "master_run_at",
                               side_effect=lambda _path, sha: None if sha == "base" else green), \
                mock.patch.object(reader, "run_grade",
                                  side_effect=lambda run: None if run is None else "green"), \
                mock.patch.object(reader, "commit_skips_workflow", return_value=True), \
                mock.patch.object(reader, "first_parent", return_value="parent"):
            self.assertEqual(reader.base_reading("workflow.yml", "base"),
                             ("read", green))

    def test_the_first_graded_run_after_the_base_decides_the_fallback(self):
        base = {"id": 1, "status": "completed", "conclusion": "cancelled"}
        green = {"id": 2, "status": "completed", "conclusion": "success"}
        red = {"id": 3, "status": "completed", "conclusion": "failure"}
        comparison = {
            "status": "ahead", "total_commits": 2,
            "commits": [{"sha": "first"}, {"sha": "second"}],
        }
        for name, first, second, expected in (
            ("green then red", green, red, ("unread", None)),
            ("red then green", red, green, ("read", red)),
        ):
            reader = subject.GateReader("owner/repo")
            reader.branch = "master"
            runs = {"base": base, "first": first, "second": second}
            with self.subTest(name), \
                    mock.patch.object(reader, "master_run_at",
                                      side_effect=lambda _path, sha: runs[sha]), \
                    mock.patch.object(reader, "run_grade",
                                      side_effect=lambda run: {
                                          "cancelled": None,
                                          "success": "green",
                                          "failure": "red",
                                      }[run["conclusion"]]), \
                    mock.patch.object(reader, "completed_master_runs", return_value=[red]), \
                    mock.patch.object(subject, "gh_api", return_value=comparison):
                self.assertEqual(reader.base_reading("workflow.yml", "base"), expected)
                self.assertIsNone(reader.reading_at("workflow.yml", "base"))

    def test_a_failed_run_github_never_started_has_no_grade(self):
        reader = subject.GateReader("owner/repo")
        failed = {"id": 1, "status": "completed", "conclusion": "failure"}
        with mock.patch.object(reader, "never_started", return_value=True):
            self.assertIsNone(reader.run_grade(failed))

    def test_never_started_failures_at_the_base_and_after_it_are_skipped(self):
        reader = subject.GateReader("owner/repo")
        reader.branch = "master"
        runs = {
            "base": {"id": 1, "status": "completed", "conclusion": "failure"},
            "first": {"id": 2, "status": "completed", "conclusion": "failure"},
            "second": {"id": 3, "status": "completed", "conclusion": "failure"},
        }
        comparison = {
            "status": "ahead", "total_commits": 2,
            "commits": [{"sha": "first"}, {"sha": "second"}],
        }
        with mock.patch.object(reader, "master_run_at",
                               side_effect=lambda _path, sha: runs[sha]), \
                mock.patch.object(reader, "never_started",
                                  side_effect=lambda run: run["id"] in {1, 2}), \
                mock.patch.object(reader, "completed_master_runs", return_value=[runs["second"]]), \
                mock.patch.object(subject, "gh_api", return_value=comparison):
            self.assertEqual(reader.base_reading("workflow.yml", "base"),
                             ("read", runs["second"]))

    def test_a_run_on_a_later_commit_is_not_the_bases_reading(self):
        reader = subject.GateReader("owner/repo")
        reader.branch = "master"
        cancelled = {"id": 1, "status": "completed", "conclusion": "cancelled"}
        with mock.patch.object(reader, "master_run_at", return_value=cancelled) as read:
            self.assertIsNone(reader.reading_at("workflow.yml", "base"))
        read.assert_called_once_with("workflow.yml", "base")

    def test_the_nearest_graded_run_passes_over_what_has_no_grade(self):
        reader = subject.GateReader("owner/repo")
        grades = {1: None, 2: "skipped", 3: "red", 4: "green"}
        rows = [{"run": None}, *({"run": {"id": run_id}} for run_id in grades)]
        with mock.patch.object(reader, "run_grade", side_effect=lambda run: grades[run["id"]]):
            self.assertEqual(reader.nearest_graded(rows), (3, "red"))
            self.assertIsNone(reader.nearest_graded(rows[:3]))

    def test_a_listing_is_dated_by_the_commits_it_covers(self):
        def commit(sha, day):
            return {"sha": sha, "commit": {"committer": {"date": f"2026-01-{day:02}T00:00:00Z"}}}

        for total, until in ((1, "*"), (300, "2026-01-05T01:00:00Z")):
            reader = subject.GateReader("owner/repo")
            reader.branch = "master"
            answers = {
                "repos/owner/repo/compare/base...master?per_page=100": {
                    "status": "ahead", "total_commits": total, "commits": [commit("after", 5)]},
                "repos/owner/repo/commits?sha=base&per_page=100": [
                    commit("base", 4), commit("before", 3)],
                "repos/owner/repo/actions/workflows/w.yml/runs?branch=master"
                f"&created=2026-01-03T00:00:00Z..{until}&per_page=100": {"workflow_runs": [
                    {"id": 1, "head_sha": "before", "created_at": "2026-01-03T00:00:01Z"},
                    {"id": 2, "head_sha": "before", "created_at": "2026-01-03T09:00:00Z"}]},
            }
            with self.subTest(total=total), mock.patch.object(subject, "gh_api", answers.get):
                before, after = reader.master_around("w.yml", "base")
                self.assertEqual([row["run"] and row["run"]["id"] for row in before], [2])
                self.assertEqual([(row["sha"], row["run"]) for row in after], [("after", None)])

    def test_a_start_that_could_not_be_read_has_no_answer(self):
        reader = subject.GateReader("owner/repo")
        failed = {"id": 1, "status": "completed", "conclusion": "failure"}
        with mock.patch.object(subject, "gh_api", side_effect=subject.Unreadable("HTTP 502")):
            self.assertFalse(reader.never_started(failed))
            with self.assertRaises(subject.Unreadable):
                reader.run_grade(failed)


class TestedBase(unittest.TestCase):
    def read(self, *logs):
        reader = subject.GateReader("owner/repo")
        jobs = {"jobs": [{"id": index} for index in range(len(logs))]}
        with mock.patch.object(subject, "gh_api", return_value=jobs), \
                mock.patch.object(subject, "gh_api_text", side_effect=logs):
            return reader.run_base({"id": 7})

    def test_a_log_not_served_is_unreadable_only_when_no_other_names_the_base(self):
        named = f"Merge {'a' * 40} into {'b' * 40}\n"
        self.assertEqual(self.read(subject.Unreadable("HTTP 502"), named), "b" * 40)
        self.assertIsNone(self.read(subject.Gone("HTTP 410"), "no checkout\n"))
        with self.assertRaises(subject.Unreadable):
            self.read(subject.Unreadable("HTTP 502"), "no checkout\n")

    def test_only_a_missing_or_expired_log_is_gone(self):
        for error, kind in (("gh: Not Found (HTTP 404)", subject.Gone),
                            ("gh: Gone (HTTP 410)", subject.Gone),
                            ("gh: Bad Gateway (HTTP 502)", subject.Unreadable),
                            ("gh: rate limited (HTTP 403)", subject.Unreadable)):
            answer = mock.Mock(returncode=1, stderr=error, stdout="")
            with self.subTest(error), \
                    mock.patch.object(subject.fleet_github, "run", return_value=answer), \
                    self.assertRaises(subject.Unreadable) as raised:
                subject.gh_api_text("repos/owner/repo/actions/jobs/1/logs")
            self.assertIs(type(raised.exception), kind)


class PushPathFilter(unittest.TestCase):
    def test_paths_select_and_exclude_in_declared_order(self):
        text = """on:
  push:
    paths:
      - 'scripts/**'
      - '!scripts/generated/**'
"""
        self.assertEqual(
            subject._event_path_filter(text, "push"),
            ("paths", ["scripts/**", "!scripts/generated/**"]),
        )
        self.assertTrue(subject._selected_by_paths("scripts/tool.py", ["scripts/**"]))
        self.assertFalse(subject._selected_by_paths(
            "scripts/generated/tool.py", ["scripts/**", "!scripts/generated/**"]
        ))

    def test_only_a_commit_outside_push_paths_skips_the_workflow(self):
        workflow = "on:\n  push:\n    paths: ['scripts/**']\n"
        for filename, expected in (("docs/readme.md", True), ("scripts/tool.py", False)):
            reader = subject.GateReader("owner/repo")
            reader.branch = "master"

            def api(path):
                if "/contents/" in path:
                    return {"content": base64.b64encode(workflow.encode()).decode()}
                if "/commits/base?" in path:
                    return {"files": [{"filename": filename}], "parents": []}
                raise AssertionError(f"unmodelled read: {path}")

            with self.subTest(filename), mock.patch.object(
                subject, "gh_api", side_effect=api
            ):
                self.assertEqual(
                    reader.commit_skips_workflow("workflow.yml", "base"), expected
                )

    def test_negated_push_paths_are_applied_in_declared_order(self):
        workflow = """on:
  push:
    paths:
      - 'scripts/**'
      - '!**/*.md'
"""
        for filename, expected in (("scripts/readme.md", True),
                                   ("scripts/tool.py", False)):
            reader = subject.GateReader("owner/repo")
            reader.branch = "master"

            def api(path):
                if "/contents/" in path:
                    return {"content": base64.b64encode(workflow.encode()).decode()}
                if "/commits/base?" in path:
                    return {"files": [{"filename": filename}], "parents": []}
                raise AssertionError(f"unmodelled read: {path}")

            with self.subTest(filename), mock.patch.object(
                subject, "gh_api", side_effect=api
            ):
                self.assertEqual(
                    reader.commit_skips_workflow("workflow.yml", "base"), expected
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


class UnreadGate(unittest.TestCase):
    path = ".github/workflows/a.yml"
    sha = "c" * 40
    no_run = (
        ".github/workflows/a.yml has no completed run on head ccccccccc"
        " — Update branch to trigger it"
    )

    def awaiting(self, *runs):
        reader = FakeReader(list(runs), gates=[self.path])
        with mock.patch.object(reader, "carry_source", return_value=None):
            return reader.holds(self.sha)[2]

    def assert_waiting(self, lines, state, created):
        self.assertEqual(lines, [
            f"{self.path} is {state} on head ccccccccc (run created {created})"
            " — nothing to trigger"
        ])

    def test_queued_gate_is_waiting(self):
        lines = self.awaiting(
            run(1, self.path, None, "2026-01-01T05:33:00Z", "queued")
        )
        self.assert_waiting(lines, "queued", "2026-01-01T05:33:00Z")

    def test_in_progress_gate_is_waiting(self):
        lines = self.awaiting(
            run(1, self.path, None, "2026-01-01T05:33:00Z", "in_progress")
        )
        self.assert_waiting(lines, "running", "2026-01-01T05:33:00Z")

    def test_other_unfinished_status_reads_as_queued(self):
        lines = self.awaiting(
            run(1, self.path, None, "2026-01-01T05:33:00Z", "pending")
        )
        self.assert_waiting(lines, "queued", "2026-01-01T05:33:00Z")

    def test_cancelled_run_with_queued_replacement_names_the_replacement(self):
        lines = self.awaiting(
            run(1, self.path, "cancelled", "2026-01-01T05:00:00Z"),
            run(2, self.path, None, "2026-01-01T05:33:00Z", "queued"),
        )
        self.assert_waiting(lines, "queued", "2026-01-01T05:33:00Z")

    def test_newest_unfinished_run_is_named(self):
        lines = self.awaiting(
            run(2, self.path, None, "2026-01-01T05:33:00Z", "queued"),
            run(1, self.path, None, "2026-01-01T05:00:00Z", "in_progress"),
        )
        self.assert_waiting(lines, "queued", "2026-01-01T05:33:00Z")

    def test_gate_with_no_run_keeps_the_remedy(self):
        self.assertEqual(self.awaiting(), [self.no_run])

    def test_cancelled_run_without_replacement_keeps_the_remedy(self):
        lines = self.awaiting(
            run(1, self.path, "cancelled", "2026-01-01T05:00:00Z")
        )
        self.assertEqual(lines, [self.no_run])

    def test_another_workflows_queued_run_does_not_cover_the_gate(self):
        lines = self.awaiting(
            run(1, ".github/workflows/b.yml", None, "2026-01-01T05:33:00Z", "queued")
        )
        self.assertEqual(lines, [self.no_run])


class CancelledRuns(unittest.TestCase):
    """What a cancelled check asks for on a head, as the merge lane and the
    digest both read it."""

    lint, other = ".github/workflows/lint.yml", ".github/workflows/other.yml"
    sha = "c" * 40

    def lint_run(self, run_id=2, conclusion="cancelled", status="completed", **over):
        return {**run(run_id, self.lint, conclusion, f"2026-01-01T00:00:0{run_id}Z", status),
                "event": "pull_request", "run_attempt": 1, "head_branch": "claude/topic",
                "head_repository": {"full_name": "owner/repo"}, "pull_requests": [], **over}

    def check(self, run_id=2, name="lint", status="COMPLETED", conclusion="CANCELLED"):
        return {"__typename": "CheckRun", "name": name, "workflowName": "Lint",
                "status": status, "conclusion": conclusion,
                "startedAt": f"2026-01-01T00:00:0{run_id}Z",
                "detailsUrl": f"https://github.com/owner/repo/actions/runs/{run_id}/job/1"}

    def read(self, runs, rollup, pulls=(7,), required=("lint",)):
        reader = FakeReader(runs)
        rows = [{"number": n, "created_at": "2025-12-31T00:00:00Z", "closed_at": None,
                 "head": {"ref": "claude/topic", "repo": {"full_name": "owner/repo"}}}
                for n in pulls]

        def api(path):
            self.assertEqual(path, "repos/owner/repo/branches/master")
            return {"protection": {"required_status_checks": {"contexts": list(required)}}}
        with mock.patch.object(subject, "gh_api", side_effect=api), \
                mock.patch.object(subject, "gh_api_list", return_value=rows) as listed:
            seen = reader.cancelled_runs(7, self.sha, rollup)
        for call in listed.call_args_list:
            self.assertEqual(call.args, (
                "repos/owner/repo/pulls?state=all&head=owner%3Aclaude%2Ftopic",))
        return seen

    def assert_state(self, seen, state, run_id=2):
        self.assertEqual([(row.path, row.state, row.run["id"]) for row in seen.rows],
                         [(self.lint, state, run_id)])

    def test_the_newest_cancelled_run_of_a_required_check_is_re_run(self):
        seen = self.read([self.lint_run(1), self.lint_run(2)], [self.check(1), self.check(2)])
        self.assert_state(seen, subject.RERUN)
        self.assertEqual((seen.blocked, seen.waiting), ("", ""))

    def test_an_older_green_run_does_not_answer_for_it(self):
        seen = self.read([self.lint_run(1, "success"), self.lint_run(2)],
                         [self.check(1, conclusion="SUCCESS"), self.check(2)])
        self.assert_state(seen, subject.RERUN)

    def test_one_a_later_green_run_replaced_is_no_row(self):
        seen = self.read([self.lint_run(1), self.lint_run(2, "success")],
                         [self.check(1), self.check(2, conclusion="SUCCESS")])
        self.assertEqual(seen, ((), "", ""))

    def test_a_run_of_the_workflow_still_going_is_waited_for(self):
        for status in ("queued", "in_progress"):
            seen = self.read([self.lint_run(2), self.lint_run(3, None, status)], [self.check(2)])
            self.assert_state(seen, subject.UNFINISHED, 3)
            self.assertEqual((seen.blocked, seen.waiting),
                             ("", f"{self.lint} has an unfinished run"))

    def test_a_run_of_another_workflow_still_going_is_waited_for(self):
        """Though no check of the head is unfinished."""
        for event in ("pull_request", "workflow_dispatch"):
            for status in ("queued", "in_progress", "waiting", "pending", "requested"):
                with self.subTest(event=event, status=status):
                    going = self.lint_run(3, None, status, path=self.other, event=event)
                    seen = self.read([self.lint_run(), going], [self.check()])
                    self.assert_state(seen, subject.RERUN)
                    self.assertEqual((seen.blocked, seen.waiting),
                                     ("", f"{self.other} has an unfinished run"))

    def test_the_rows_that_a_person_must_act_on(self):
        for case, runs, over, state in (
                ("a later attempt", [self.lint_run(run_attempt=2)], {}, subject.AGAIN),
                ("another pull's", [self.lint_run()], {"pulls": (8,)}, subject.FOREIGN),
                ("several pulls'", [self.lint_run()], {"pulls": (7, 8)}, subject.FOREIGN),
                ("another pull's, not the newest", [self.lint_run(), self.lint_run(3, "failure")],
                 {"pulls": (8,)}, subject.FOREIGN),
                ("not required", [self.lint_run()], {"required": ()}, subject.BY_HAND),
                ("dispatched", [self.lint_run(event="workflow_dispatch")], {}, subject.BY_HAND),
                ("not the newest", [self.lint_run(), self.lint_run(3, "success")], {},
                 subject.BY_HAND)):
            with self.subTest(case=case):
                seen = self.read(runs, [self.check()], **over)
                self.assert_state(seen, state)
                self.assertEqual(seen.blocked, f"{self.lint} needs a re-run by hand")

    def test_a_job_that_is_not_required_beside_one_that_is(self):
        seen = self.read([self.lint_run()], [self.check(), self.check(name="extra")])
        self.assert_state(seen, subject.BY_HAND)

    def test_what_else_is_short_of_green(self):
        pending = {"__typename": "StatusContext", "context": "all-checks", "state": "PENDING"}
        for case, item, blocked, waiting in (
                ("failed", self.check(5, "build", conclusion="FAILURE"),
                 "check build is COMPLETED/FAILURE", ""),
                ("running", self.check(5, "build", "IN_PROGRESS", None), "",
                 "check build is IN_PROGRESS/?"),
                ("perf-gate", {**pending, "context": "perf-gate"}, "",
                 "status perf-gate is PENDING"),
                ("all-checks", pending, "", ""),
                ("a red status", {**pending, "state": "FAILURE"},
                 "status all-checks is FAILURE", "")):
            with self.subTest(case=case):
                seen = self.read([self.lint_run()], [self.check(), item])
                self.assert_state(seen, subject.RERUN)
                self.assertEqual((seen.blocked, seen.waiting), (blocked, waiting))

    def test_a_check_whose_run_is_not_listed_is_unreadable(self):
        for url in ("https://github.com/owner/repo/actions/runs/9/job/1", "https://x/1", None):
            with self.subTest(url=url), self.assertRaises(subject.Unreadable):
                self.read([self.lint_run()], [{**self.check(), "detailsUrl": url}])

    def read_one(self, runs, rollup, pulls=(7,)):
        """The lint's own row, which no other workflow's reading may change."""
        reader = FakeReader(runs)
        reader.required = frozenset({"lint"})
        with mock.patch.object(reader, "is_run_of", side_effect=lambda found, number: (
                number in pulls if subject._workflow_path(found) == self.lint
                else self.fail("another workflow's pull request was read"))):
            return reader.cancelled_run(7, self.sha, rollup, self.lint)

    def test_one_workflow_is_read_by_itself(self):
        other = self.lint_run(3, path=self.other)
        for case, runs, beside in (
                ("alone", [], []),
                ("one cancelled", [other], [self.check(3, "other")]),
                ("one running", [{**other, "status": "in_progress"}],
                 [self.check(3, "other", "IN_PROGRESS", None)]),
                ("one failed", [], [self.check(3, "other", conclusion="FAILURE")]),
                ("one of no listed run", [], [self.check(9, "other")]),
                ("a status", [], [{"__typename": "StatusContext", "context": "all-checks",
                                   "state": "FAILURE"}])):
            with self.subTest(beside=case):
                row = self.read_one([self.lint_run(), *runs], [self.check(), *beside])
                self.assertEqual(row, (self.lint, subject.RERUN, self.lint_run()))

    def test_one_workflow_read_by_itself_after_it_changed(self):
        queued = self.lint_run(3, None, "queued")
        self.assertEqual(self.read_one([self.lint_run(), queued], [self.check()]).state,
                         subject.UNFINISHED)
        self.assertEqual(self.read_one([self.lint_run()], [self.check()], pulls=(8,)).state,
                         subject.FOREIGN)
        self.assertIsNone(self.read_one([self.lint_run()], []))
        self.assertIsNone(self.read_one(
            [self.lint_run(), self.lint_run(3, "success")],
            [self.check(), self.check(3, conclusion="SUCCESS")]))
        with self.assertRaisesRegex(subject.Unreadable, "names no listed run"):
            self.read_one([self.lint_run()],
                          [self.check(), self.check(3, status="QUEUED", conclusion=None)])

    def test_the_required_set_is_asked_for_once_even_when_it_fails(self):
        for answer in ({"return_value": {"protection": {}}},
                       {"side_effect": subject.Unreadable("HTTP 502")}):
            reader = subject.GateReader("owner/repo")
            with mock.patch.object(subject, "gh_api", **answer) as api:
                for _ in range(2):
                    try:
                        self.assertEqual(reader.required_checks(), frozenset())
                    except subject.Unreadable:
                        self.assertIn("side_effect", answer)
            self.assertEqual(api.call_count, 1)


class StrandedHead(unittest.TestCase):
    def setUp(self):
        self.sha = "a" * 40
        self.gates = [".github/workflows/a.yml", ".github/workflows/b.yml"]
        self.pr = {
            "number": 7,
            "headRefName": "feature",
            "headRefOid": self.sha,
            "baseRefName": "master",
            "mergeable": "MERGEABLE",
            "labels": [],
            "statusCheckRollup": [{
                "__typename": "StatusContext", "state": "PENDING",
            }],
        }
        self.events = [
            {"event": "head_ref_force_pushed", "commit_id": self.sha,
             "created_at": "2026-01-01T00:00:00Z"},
            {"event": "base_ref_changed", "created_at": "2026-01-01T00:01:00Z"},
        ]

    @mock.patch.object(subject, "gh_api_list")
    def test_pending_status_context_does_not_hide_stranded_head(self, api_list):
        api_list.return_value = self.events
        reader = FakeReader(
            [run(1, self.gates[0], "success", "2026-01-01")], gates=self.gates
        )
        result = subject.stranded_state(reader, self.pr)
        self.assertEqual(result["state"], "repairable")
        self.assertEqual(result["missing"], [self.gates[1]])

    def history_api(self, include_new):
        commit = "b" * 40

        def api(path):
            if "/commits?sha=master&until=" in path:
                return [{"sha": commit}]
            if "check-runs?check_name=restack-carry" in path:
                return {"check_runs": []}
            if path.endswith(f"contents/.github/workflows?ref={commit}"):
                paths = [self.gates[0]] + ([self.gates[1]] if include_new else [])
                return [{"type": "file", "path": item} for item in paths]
            if path.endswith(f"contents/{self.gates[1]}?ref={commit}"):
                content = base64.b64encode(b"name: B\non: pull_request\n").decode()
                return {"encoding": "base64", "content": content}
            raise AssertionError(f"unmodelled read: {path}")

        return api

    @mock.patch.object(subject, "gh_api_list")
    def test_workflow_added_after_first_run_is_neither_held_nor_repaired(self, api_list):
        api_list.return_value = self.events
        first = {**run(1, self.gates[0], "success", "2026-01-01T00:00:00Z"),
                 "event": "pull_request"}
        reader = FakeReader([first], gates=self.gates)
        with mock.patch.object(subject, "gh_api", side_effect=self.history_api(False)):
            holds = reader.holds(self.sha)
            result = subject.stranded_state(reader, self.pr)
        self.assertEqual(holds[2], [])
        self.assertEqual(result["state"], "no")
        self.assertEqual(result["reason"], "every gate has a run")

    @mock.patch.object(subject, "gh_api_list")
    def test_workflow_present_at_first_run_remains_held_and_repairable(self, api_list):
        api_list.return_value = self.events
        first = {**run(1, self.gates[0], "success", "2026-01-01T00:00:00Z"),
                 "event": "pull_request"}
        reader = FakeReader([first], gates=self.gates)
        with mock.patch.object(subject, "gh_api", side_effect=self.history_api(True)):
            holds = reader.holds(self.sha)
            result = subject.stranded_state(reader, self.pr)
        self.assertIn(self.gates[1], holds[2][0])
        self.assertEqual(result["state"], "repairable")
        self.assertEqual(result["missing"], [self.gates[1]])

    @mock.patch.object(subject, "gh_api_list")
    def test_reopen_is_completion_memory(self, api_list):
        api_list.return_value = self.events + [
            {"event": "reopened", "created_at": "2026-01-01T00:02:00Z"},
        ]
        result = subject.stranded_state(FakeReader([], gates=self.gates), self.pr)
        self.assertEqual(result["state"], "reopened")

    @mock.patch.object(subject, "gh_api_list")
    def test_failed_and_unfinished_runs_are_excluded(self, api_list):
        api_list.return_value = self.events
        failed = FakeReader(
            [run(1, self.gates[0], "failure", "2026-01-01")], gates=self.gates
        )
        self.assertEqual(subject.stranded_state(failed, self.pr)["reason"],
                         "head has a failed run")
        running = FakeReader(
            [run(1, self.gates[0], None, "2026-01-01", "in_progress")],
            gates=self.gates,
        )
        self.assertEqual(subject.stranded_state(running, self.pr)["reason"],
                         "head has an in-flight run")

    @mock.patch.object(subject, "gh_api_list")
    def test_event_order_and_unfinished_check_run_are_excluded(self, api_list):
        api_list.return_value = list(reversed(self.events))
        newer_push = {**self.events[0], "created_at": "2026-01-01T00:02:00Z"}
        api_list.return_value.append(newer_push)
        reader = FakeReader([], gates=self.gates)
        self.assertEqual(subject.stranded_state(reader, self.pr)["reason"],
                         "head push is newer than base change")
        pr = {**self.pr, "statusCheckRollup": [{
            "__typename": "CheckRun", "status": "IN_PROGRESS",
        }]}
        self.assertEqual(subject.stranded_state(reader, pr)["reason"],
                         "head has an in-flight check run")
        pr = {**self.pr, "statusCheckRollup": [{
            "__typename": "StatusContext", "state": "FAILURE",
        }]}
        self.assertEqual(subject.stranded_state(reader, pr)["reason"],
                         "head has a failed check")

    def test_shape_does_not_require_approval_but_excludes_branch_owners(self):
        self.assertEqual(subject.stranded_eligible_shape(self.pr, [self.pr]), "")
        claimed = {**self.pr, "labels": [{"name": "fleet:claim-host"}]}
        self.assertEqual(subject.stranded_eligible_shape(claimed, [claimed]),
                         "claim label")
        child = {**self.pr, "number": 8, "headRefName": "child",
                 "baseRefName": "feature"}
        self.assertEqual(subject.stranded_eligible_shape(self.pr, [self.pr, child]),
                         "open child")


class UnbuiltHead(unittest.TestCase):
    """A head whose every gate ran while the PR was stacked, now on master."""

    LINT = ".github/workflows/lint.yml"
    CLOSES = ".github/workflows/closes.yml"
    LONG = ".github/workflows/long.yml"
    LONG_TRIGGER = ("name: Long\non:\n  pull_request:\n    branches: [master]\n"
                    "    paths:\n      - 'engine/**'\n")
    LONG_JOBS = ("jobs:\n  build:\n    if: github.event_name != 'pull_request' || "
                 "github.event.pull_request.base.ref == 'master'\n")
    TEXTS = {
        LINT: "on:\n  pull_request:\n",
        CLOSES: "on:\n  pull_request:\n    types: [opened, synchronize, reopened, edited]\n",
        LONG: LONG_TRIGGER + LONG_JOBS,
    }
    RETARGETED = "2026-01-01T01:00:00Z"

    def setUp(self):
        self.pr = {"number": 7, "headRefName": "feature", "headRefOid": "a" * 40,
                   "baseRefName": "master", "mergeable": "MERGEABLE", "labels": [],
                   "statusCheckRollup": []}
        self.runs = [self.pr_run(1, self.LINT, "2026-01-01T00:00:00Z"),
                     self.pr_run(2, self.CLOSES, "2026-01-01T01:00:05Z")]
        self.events = [{"event": "base_ref_changed", "created_at": self.RETARGETED}]
        self.files = ["engine/a.cpp"]
        self.count = None
        self.texts = dict(self.TEXTS)
        self.reads = []

    @staticmethod
    def pr_run(id_, path, created, conclusion="success", status="completed",
               event="pull_request"):
        return {**run(id_, path, conclusion, created, status), "event": event}

    def api(self, path):
        self.reads.append(path)
        if "/issues/7/events" in path:
            return self.events
        if "/pulls/7/files" in path:
            return [{"filename": name} for name in self.files]
        if path.endswith("/pulls/7"):
            return {"changed_files": len(self.files) if self.count is None else self.count}
        raise AssertionError(f"unmodelled read {path}")

    def state(self, **pr):
        reader = FakeReader(self.runs, gates=[self.CLOSES, self.LINT])
        reader.workflow_texts = self.texts
        self.reads.clear()
        with mock.patch.object(subject, "gh_api", self.api):
            return subject.stranded_state(reader, {**self.pr, **pr})

    def assert_no(self, reason, **pr):
        result = self.state(**pr)
        self.assertEqual((result["state"], result["reason"]), ("no", reason))

    def test_either_base_change_event_makes_it_repairable(self):
        for event in ("base_ref_changed", "automatic_base_change_succeeded"):
            with self.subTest(event=event):
                self.events[0]["event"] = event
                result = self.state()
                self.assertEqual((result["state"], result["missing"]),
                                 ("repairable", [self.LONG]))
                self.assertEqual(result["base_changed_at"], self.RETARGETED)

    def test_a_reopen_after_the_base_change_is_not_repaired_again(self):
        self.events.append({"event": "reopened", "created_at": "2026-01-01T02:00:00Z"})
        self.runs.append(self.pr_run(3, self.LINT, "2026-01-01T02:00:05Z", None, "queued"))
        result = self.state()
        self.assertEqual((result["state"], result["reopened_at"]),
                         ("reopened", "2026-01-01T02:00:00Z"))

    def test_a_reopen_before_the_base_change_is_no_memory(self):
        self.events.append({"event": "reopened", "created_at": "2026-01-01T00:30:00Z"})
        self.assertEqual(self.state()["state"], "repairable")

    def test_no_repair_without_evidence_that_the_base_changed_after_the_lints(self):
        stale = "base change is not newer than the head's lints"
        self.runs[0]["created_at"] = "2026-01-01T01:00:05Z"
        self.assert_no(stale)
        self.runs[0]["created_at"] = self.RETARGETED
        self.assert_no(stale)
        self.runs[0].update(created_at="2026-01-01T00:00:00Z", event="workflow_dispatch")
        self.assert_no(stale)
        self.events.clear()
        self.assert_no("no base change on record")
        self.assertEqual([path for path in self.reads if "/pulls/" in path], [])

    def test_a_run_of_any_status_is_not_missing(self):
        self.runs.append(self.pr_run(3, self.LONG, "2026-01-01T00:00:00Z", "cancelled"))
        self.assert_no("every gate has a run")
        self.runs[-1]["event"] = "workflow_dispatch"
        self.assertEqual(self.state()["state"], "repairable")

    def test_a_skipped_newest_run_is_no_build(self):
        """A native stack member's run: started, and every job skipped."""
        self.runs.append(self.pr_run(3, self.LONG, "2026-01-01T00:00:00Z", "skipped"))
        for event in ("base_ref_changed", "automatic_base_change_succeeded"):
            with self.subTest(event=event):
                self.events[0]["event"] = event
                result = self.state()
                self.assertEqual((result["state"], result["missing"]),
                                 ("repairable", [self.LONG]))
        self.runs.insert(0, self.pr_run(0, self.LONG, "2025-12-31T00:00:00Z"))
        self.assertEqual(self.state()["state"], "repairable")
        self.events.append({"event": "reopened", "created_at": "2026-01-01T02:00:00Z"})
        self.assertEqual(self.state()["state"], "reopened")
        self.runs.append(self.pr_run(4, self.LONG, "2026-01-01T02:00:05Z", None, "queued"))
        self.assert_no("every gate has a run")

    def test_failed_and_unfinished_work_is_excluded(self):
        other = ".github/workflows/other.yml"
        for conclusion, status, reason in (("failure", "completed", "head has a failed run"),
                                           (None, "queued", "head has an in-flight run")):
            with self.subTest(reason=reason):
                extra = self.pr_run(3, other, "2026-01-01T00:00:00Z", conclusion, status)
                self.runs.append(extra)
                self.assert_no(reason)
                self.runs.remove(extra)
        self.assert_no("head has a failed check", statusCheckRollup=[
            {"__typename": "CheckRun", "status": "COMPLETED", "conclusion": "FAILURE"}])
        self.assert_no("head has an in-flight check run", statusCheckRollup=[
            {"__typename": "CheckRun", "status": "IN_PROGRESS"}])

    def test_a_stacked_head_and_a_change_not_admitted_owe_nothing(self):
        self.assert_no("every gate has a run", baseRefName="claude/1-parent")
        self.assertEqual(self.reads, [])
        self.files = ["docs/a.md"]
        self.assert_no("every owed workflow has a run")

    def test_a_repository_that_defers_nothing_reads_nothing_more(self):
        del self.texts[self.LONG]
        self.assert_no("every gate has a run")
        self.assertEqual(self.reads, [])

    def test_an_owed_set_that_cannot_be_computed_never_authorizes_a_close(self):
        self.count = 2
        result = self.state()
        self.assertEqual(result["state"], "no")
        self.assertIn("owed workflows not computed: changed-file count 2", result["reason"])
        self.texts[self.LONG] = self.LONG_TRIGGER + "    types: [opened]\n" + self.LONG_JOBS
        self.assertIn("is not modelled", self.state()["reason"])
        self.texts[self.LONG] = self.LONG_TRIGGER + "jobs:\n  build:\n    runs-on: x\n"
        self.assertIn("job 'build' lacks", self.state()["reason"])
        self.texts = dict(self.TEXTS)
        self.count = None
        with mock.patch.object(FakeReader, "changed_files",
                               side_effect=subject.Unreadable("HTTP 502")), \
                self.assertRaises(subject.Unreadable):
            self.state()


class TouchedPaths(unittest.TestCase):
    ROWS = [{"filename": "docs/b.md", "previous_filename": "docs/a.md"},
            {"filename": "engine/c.cpp"}]

    def read(self, rows, count, reader=None):
        def api(path):
            self.reads.append(path)
            answer = rows if "/pulls/7/files?" in path else {"changed_files": count}
            if isinstance(answer, Exception):
                raise answer
            return answer

        with mock.patch.object(subject, "gh_api", api):
            return (reader or subject.GateReader("owner/repo")).touched_paths(7)

    def setUp(self):
        self.reads = []

    def test_a_rename_gives_both_paths_and_counts_once(self):
        self.assertEqual(self.read(self.ROWS, 2), ["docs/b.md", "docs/a.md", "engine/c.cpp"])

    def test_a_list_that_is_not_the_whole_change_is_unreadable(self):
        for rows, count, text in ((self.ROWS, 3, "2 of 3"), (self.ROWS, None, "2 of ?"),
                                  ([], 0, "0 of 0"), (None, 2, "0 of 2")):
            with self.subTest(text=text), self.assertRaisesRegex(
                    subject.Unreadable, re.escape(f"listed {text} changed files")):
                self.read(rows, count)

    def test_the_longest_list_github_serves_is_whole_only_at_its_own_count(self):
        def read(count):
            def api(path):
                if "/pulls/7/files?" not in path:
                    return {"changed_files": count}
                page = int((re.search(r"[?&]page=(\d+)", path) or [0, 1])[1])
                self.assertLessEqual(page, 30)
                return [{"filename": f"engine/{page}_{row}.cpp"} for row in range(100)]

            with mock.patch.object(subject, "gh_api", api):
                return subject.GateReader("owner/repo").touched_paths(7)

        self.assertEqual(len(set(read(3000))), 3000)
        for count in (3001, None):
            with self.subTest(count=count), self.assertRaisesRegex(
                    subject.Unreadable, "more than 3000 items"):
                read(count)

    def test_one_reader_asks_once_whatever_the_answer(self):
        reader = subject.GateReader("owner/repo")
        self.read(self.ROWS, 2, reader)
        self.read(self.ROWS, 2, reader)
        self.assertEqual(reader.changed_files(7), (["docs/b.md", "engine/c.cpp"], 2))
        self.assertEqual(len(self.reads), 2)
        reader = subject.GateReader("owner/repo")
        for rows in (subject.Unreadable("HTTP 502"), self.ROWS):
            with self.assertRaisesRegex(subject.Unreadable, "HTTP 502"):
                self.read(rows, 2, reader)
        self.assertEqual(len(self.reads), 4)


class DeferredReadings(unittest.TestCase):
    """What the hold reading and a restack carry take from a deferred workflow."""

    LINT = UnbuiltHead.LINT
    LONG = UnbuiltHead.LONG
    OTHER = ".github/workflows/other.yml"
    HEAD, REPLACED = "a" * 40, "b" * 40

    class Reader(FakeReader):
        def __init__(self, by_sha, carry):
            super().__init__([], gates=[DeferredReadings.LINT])
            self.workflow_texts = dict(UnbuiltHead.TEXTS)
            self.by_sha = by_sha
            self.carry = carry

        def all_runs(self, sha):
            return self.by_sha.get(sha, [])

        def carry_source(self, sha):
            return self.carry.get(sha)

    def long(self, id_, conclusion="success", status="completed", event="pull_request"):
        return UnbuiltHead.pr_run(id_, self.LONG, f"2026-01-01T00:00:{id_:02d}Z",
                                  conclusion, status, event)

    def reading(self, *runs):
        return self.Reader({self.HEAD: list(runs)}, {}).readings(self.HEAD).get(self.LONG)

    def test_a_skipped_run_is_never_a_reading(self):
        for runs, expected in (
                ([self.long(1, "skipped")], None),
                ([self.long(1), self.long(2, "skipped")], None),
                ([self.long(1, "failure"), self.long(2, "skipped")], None),
                ([self.long(1, "skipped"), self.long(2, None, "in_progress")], None),
                ([self.long(1, "skipped"), self.long(2, "cancelled")], None),
                ([self.long(1, "skipped"), self.long(2)], 2),
                ([self.long(1, "failure")], 1)):
            with self.subTest(runs=runs):
                reading = self.reading(*runs)
                self.assertEqual(reading and reading["id"], expected)

    def test_only_the_newest_pull_request_run_is_a_reading(self):
        dispatched = self.long(2, event="workflow_dispatch")
        for runs, expected in (
                ([self.long(1, "failure"), dispatched], 1),
                ([dispatched], None),
                ([self.long(1), self.long(2, "cancelled")], None),
                ([self.long(1), self.long(2, None, "in_progress")], None)):
            with self.subTest(runs=runs):
                reading = self.reading(*runs)
                self.assertEqual(reading and reading["id"], expected)

    def test_another_workflow_keeps_its_newest_completed_run_of_any_event(self):
        failed = UnbuiltHead.pr_run(1, self.OTHER, "2026-01-01T00:00:01Z", "failure")
        dispatched = UnbuiltHead.pr_run(2, self.OTHER, "2026-01-01T00:00:02Z",
                                        event="workflow_dispatch")
        reader = self.Reader({self.HEAD: [failed, dispatched]}, {})
        self.assertEqual(reader.readings(self.HEAD), {self.OTHER: dispatched})

    def test_a_skipped_run_of_another_workflow_is_a_reading(self):
        skipped = UnbuiltHead.pr_run(1, self.OTHER, "2026-01-01T00:00:00Z", "skipped")
        reader = self.Reader({self.HEAD: [skipped]}, {})
        self.assertEqual(reader.readings(self.HEAD), {self.OTHER: skipped})

    def carried(self, *replaced):
        """The carry onto a restacked head whose long workflow is running."""
        lint = UnbuiltHead.pr_run(9, self.LINT, "2026-01-01T00:00:00Z")
        other = UnbuiltHead.pr_run(8, self.OTHER, "2026-01-01T00:00:00Z")
        reader = self.Reader(
            {self.HEAD: [lint, self.long(7, None, "in_progress")],
             self.REPLACED: [other, *replaced]}, {self.HEAD: self.REPLACED})
        *lines, carried = reader.holds(self.HEAD)
        return lines, carried

    def test_a_replaced_head_with_only_skipped_runs_carries_as_one_with_none(self):
        no_run = self.carried()
        self.assertEqual(no_run[1], {self.OTHER: self.REPLACED})
        self.assertEqual(self.carried(self.long(1, "skipped")), no_run)
        self.assertEqual(self.carried(self.long(1), self.long(2, "skipped")), no_run)
        self.assertEqual(self.carried(self.long(1))[1],
                         {self.OTHER: self.REPLACED, self.LONG: self.REPLACED})

    def test_a_dispatched_pass_on_the_replaced_head_does_not_hide_its_failed_run(self):
        lines, carried = self.carried(
            self.long(1, "failure"), self.long(2, event="workflow_dispatch"))
        self.assertEqual(carried[self.LONG], self.REPLACED)
        self.assertEqual(
            [line for line in lines[0] if self.LONG in line],
            [f"{self.LONG} failed on head aaaaaaaaa (carried from bbbbbbbbb) "
             "(master: none)"])


if __name__ == "__main__":
    unittest.main()
