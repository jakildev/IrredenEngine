"""Tests for fleet_checks_aggregate.py and .github/workflows/all-checks.yml.

  - Verdict: one fixture head per rule — green, a failure named, running, a
    path-filtered workflow that never started, an always-run workflow with no
    run, a superseded failure, a cancelled newest run, skipped and neutral, a
    workflow run with no check runs of its own, this workflow's own runs.
  - Paging: a failure on the second page of the check-run listing is found;
    a listing still full at the page cap is an error, never a verdict.
  - Posting, through a recording stub that fails closed on any request it was
    not given: no write when unchanged, `pending` first when starting from
    `success`, an API failure exits 1 with no verdict written.
  - Owed workflows: a head aimed at master that never ran a workflow it owes
    is pending, a stacked head is not, and an owed set that cannot be computed
    is pending.
  - A cancelled lint run beside a green one: the recorded pair passes, and each
    missing piece of proof keeps the head pending. The lint's inputs are live
    and its import list is whole.
  - Always-run derivation over fixture workflow files and the committed tree.
  - The workflow file, read as text: its trigger list names every other
    workflow (and only those), its permissions, its checkout, its concurrency
    group, and a status context no check already uses.

stdlib-only; no network, no live clone.
"""
import ast
import base64
import copy
import importlib.machinery
import importlib.util
import io
import re
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

SUBJECT = Path(__file__).resolve().parent.parent / "fleet_checks_aggregate.py"
REPO_ROOT = Path(__file__).resolve().parent.parent.parent.parent
WORKFLOW = REPO_ROOT / ".github/workflows/all-checks.yml"

if not SUBJECT.exists():
    print(f"SKIP: {SUBJECT} not found", file=sys.stderr)
    raise SystemExit(3)

sys.path.insert(0, str(SUBJECT.parent))
import fleet_checks_aggregate as agg  # noqa: E402

REPO = "example-owner/example-repo"
SHA = "a" * 40
ALWAYS = {".github/workflows/always.yml": "Always"}
LINT_PATH = ".github/workflows/pr-closes-lint.yml"

ALWAYS_YML = "name: Always\non:\n  pull_request:\n  push:\n    branches: [master]\n"
FILTERED_YML = ("name: Filtered\non:\n  pull_request:\n    paths:\n      - 'engine/**'\n")


def check(id_, name, conclusion="success", status="completed", suite=1):
    return {"id": id_, "name": name, "status": status, "conclusion": conclusion,
            "check_suite": {"id": suite}}


def wrun(id_, name, conclusion="success", status="completed", suite=1, path=None):
    return {"id": id_, "name": name, "status": status, "conclusion": conclusion,
            "check_suite_id": suite,
            "path": path or f".github/workflows/{name.lower()}.yml"}


class Verdict(unittest.TestCase):
    BASELINE_GREEN = [{"context": "baseline-edits", "state": "success"}]

    def test_all_green_is_success(self):
        state, _ = agg.verdict([check(1, "lint"), check(2, "build")],
                               [wrun(10, "Always")], ALWAYS)
        self.assertEqual(state, "success")

    def test_one_failed_is_failure_and_names_it(self):
        state, description = agg.verdict(
            [check(1, "lint"), check(2, "linux-build", conclusion="failure")],
            [wrun(10, "Always", conclusion="failure")], ALWAYS)
        self.assertEqual(state, "failure")
        self.assertIn("linux-build", description)
        self.assertNotIn("lint,", description)

    def test_baseline_status_failure_is_counted(self):
        state, description = agg.verdict(
            [check(1, "lint")],
            [wrun(10, "Always")],
            ALWAYS,
            [{"context": "baseline-edits", "state": "failure"}],
        )
        self.assertEqual(state, "failure")
        self.assertIn("baseline-edits", description)

    def test_missing_or_pending_baseline_status_is_pending(self):
        for statuses in ([], [{"context": "baseline-edits", "state": "pending"}]):
            with self.subTest(statuses=statuses):
                state, description = agg.verdict(
                    [check(1, "lint")], [wrun(10, "Always")], ALWAYS, statuses
                )
                self.assertEqual(state, "pending")
                self.assertIn("baseline-edits", description)

    def test_green_baseline_status_preserves_success(self):
        state, _ = agg.verdict(
            [check(1, "lint")], [wrun(10, "Always")], ALWAYS, self.BASELINE_GREEN
        )
        self.assertEqual(state, "success")

    def test_every_failed_class_is_failure(self):
        for conclusion in ("failure", "timed_out", "startup_failure", "action_required"):
            with self.subTest(conclusion=conclusion):
                state, _ = agg.verdict([check(1, "x", conclusion=conclusion)],
                                       [wrun(10, "Always")], ALWAYS)
                self.assertEqual(state, "failure")

    def test_failure_wins_over_running(self):
        state, _ = agg.verdict(
            [check(1, "a", status="in_progress", conclusion=None),
             check(2, "b", conclusion="failure")],
            [wrun(10, "Always", status="in_progress", conclusion=None)], ALWAYS)
        self.assertEqual(state, "failure")

    def test_one_running_is_pending(self):
        for status in ("queued", "in_progress", "waiting", "requested", "pending"):
            with self.subTest(status=status):
                state, description = agg.verdict(
                    [check(1, "lint"), check(2, "fleet-tests", status=status, conclusion=None)],
                    [wrun(10, "Always", status="in_progress", conclusion=None)], ALWAYS)
                self.assertEqual(state, "pending")
                self.assertIn("fleet-tests", description)

    def test_path_filtered_workflow_that_never_started_is_not_counted(self):
        with tempfile.TemporaryDirectory() as root:
            workflows = Path(root) / ".github/workflows"
            workflows.mkdir(parents=True)
            (workflows / "always.yml").write_text(ALWAYS_YML)
            (workflows / "filtered.yml").write_text(FILTERED_YML)
            always = agg.always_run_workflows(root)
        self.assertEqual(always, ALWAYS)
        state, _ = agg.verdict([check(1, "always-job")], [wrun(10, "Always")], always)
        self.assertEqual(state, "success")

    def test_committed_long_builds_that_never_started_are_not_counted(self):
        """A markdown-only head starts none of them, and `all-checks` still passes."""
        always = agg.always_run_workflows(REPO_ROOT)
        for name in ("editor-build.yml", "engine-tests.yml", "perf-gate.yml"):
            text = (REPO_ROOT / agg.WORKFLOW_DIR / name).read_text(encoding="utf-8")
            self.assertFalse(agg.runs_on_every_pr(text), name)
        runs = [wrun(10 + i, name, suite=i, path=path)
                for i, (path, name) in enumerate(sorted(always.items()))]
        checks = [check(100 + i, name, suite=i) for i, name in enumerate(sorted(always.values()))]
        self.assertEqual(agg.verdict(checks, runs, always)[0], "success")

    def test_always_run_workflow_with_no_run_is_pending(self):
        state, description = agg.verdict(
            [check(1, "filtered-job", suite=2)],
            [wrun(10, "Filtered", suite=2)], ALWAYS)
        self.assertEqual(state, "pending")
        self.assertIn("not reported: Always", description)

    def test_no_runs_at_all_is_pending(self):
        state, _ = agg.verdict([], [], ALWAYS)
        self.assertEqual(state, "pending")

    def test_superseded_failure_is_success(self):
        state, _ = agg.verdict(
            [check(5, "build"), check(3, "build", conclusion="failure")],
            [wrun(10, "Always")], ALWAYS)
        self.assertEqual(state, "success")

    def test_newer_failure_beats_older_success(self):
        state, _ = agg.verdict(
            [check(3, "build"), check(5, "build", conclusion="failure")],
            [wrun(10, "Always")], ALWAYS)
        self.assertEqual(state, "failure")

    def test_cancelled_or_stale_newest_run_is_pending(self):
        for conclusion in ("cancelled", "stale"):
            with self.subTest(conclusion=conclusion):
                state, description = agg.verdict(
                    [check(3, "build"), check(5, "build", conclusion=conclusion)],
                    [wrun(10, "Always")], ALWAYS)
                self.assertEqual(state, "pending")
                self.assertIn("build", description)

    def test_unknown_conclusion_is_pending_not_green(self):
        state, _ = agg.verdict([check(1, "build", conclusion="some_new_value")],
                               [wrun(10, "Always")], ALWAYS)
        self.assertEqual(state, "pending")

    def test_skipped_and_neutral_are_green(self):
        state, _ = agg.verdict(
            [check(1, "fleet-tests", conclusion="skipped"), check(2, "x", conclusion="neutral"),
             check(3, "gate")],
            [wrun(10, "Always")], ALWAYS)
        self.assertEqual(state, "success")

    def test_workflow_run_with_no_check_runs_is_judged_by_its_own_status(self):
        startup = wrun(11, "Broken", conclusion="startup_failure", suite=9)
        state, description = agg.verdict([check(1, "lint")], [wrun(10, "Always"), startup],
                                         ALWAYS)
        self.assertEqual(state, "failure")
        self.assertIn("Broken", description)

        queued = wrun(11, "Slow", status="queued", conclusion=None, suite=9)
        state, description = agg.verdict([check(1, "lint")], [wrun(10, "Always"), queued],
                                         ALWAYS)
        self.assertEqual(state, "pending")
        self.assertIn("Slow", description)

    def test_workflow_run_with_check_runs_is_represented_by_them(self):
        # The workflow run's own conclusion is the rollup of an older attempt;
        # the newest check runs in its suite are the reading.
        state, _ = agg.verdict([check(1, "lint", suite=1)],
                               [wrun(10, "Always", conclusion="failure", suite=1)], ALWAYS)
        self.assertEqual(state, "success")

    def test_own_workflow_runs_are_not_counted(self):
        own = wrun(20, "All Checks", status="in_progress", conclusion=None, suite=7,
                   path=agg.OWN_WORKFLOW)
        own_check = check(21, "aggregate", status="in_progress", conclusion=None, suite=7)
        state, _ = agg.verdict([check(1, "lint"), own_check], [wrun(10, "Always"), own],
                               ALWAYS)
        self.assertEqual(state, "success")

    def test_workflow_path_ref_suffix_is_ignored(self):
        run = wrun(10, "Always", path=".github/workflows/always.yml@refs/pull/1/merge")
        state, _ = agg.verdict([check(1, "lint")], [run], ALWAYS)
        self.assertEqual(state, "success")

    def test_description_fits_the_status_limit(self):
        failed = [check(i, f"a-rather-long-check-name-number-{i:03d}", conclusion="failure")
                  for i in range(1, 40)]
        state, description = agg.verdict(failed, [wrun(100, "Always")], ALWAYS)
        self.assertEqual(state, "failure")
        self.assertLessEqual(len(description), agg.DESCRIPTION_LIMIT)
        self.assertRegex(description, r"\+\d+ more$")


class OwedAlwaysRun(unittest.TestCase):
    FIRST = "2026-01-01T00:00:00Z"
    COMMIT = "b" * 40
    COMMITS = (
        f"repos/{REPO}/commits?sha=master&until=2026-01-01T00%3A00%3A00Z&per_page=1"
    )
    LISTING = f"repos/{REPO}/contents/{agg.WORKFLOW_DIR}?ref={COMMIT}"
    BLOB = f"repos/{REPO}/contents/.github/workflows/always.yml?ref={COMMIT}"

    def pull_run(self, created=None):
        return {
            **wrun(10, "Filtered", suite=2),
            "event": "pull_request",
            "created_at": created or self.FIRST,
        }

    def api(self, historical_entries, text=None):
        gets = {
            self.COMMITS: [{"sha": self.COMMIT}],
            self.LISTING: historical_entries,
        }
        if text is not None:
            gets[self.BLOB] = {
                "encoding": "base64",
                "content": base64.b64encode(text.encode()).decode(),
            }
        return StubApi(gets)

    def test_workflow_added_after_the_first_run_is_not_owed(self):
        api = self.api([{
            "type": "file",
            "path": ".github/workflows/filtered.yml",
        }])
        owed = agg.owed_always_run_workflows(api.get, REPO, [self.pull_run()], ALWAYS)
        self.assertEqual(owed, {})
        self.assertEqual(agg.verdict([check(1, "filtered", suite=2)],
                                     [self.pull_run()], owed)[0], "success")

    def test_workflow_already_always_run_at_the_first_run_is_owed(self):
        api = self.api([{"type": "file", "path": next(iter(ALWAYS))}], ALWAYS_YML)
        owed = agg.owed_always_run_workflows(api.get, REPO, [self.pull_run()], ALWAYS)
        self.assertEqual(owed, ALWAYS)
        state, description = agg.verdict([], [self.pull_run()], owed)
        self.assertEqual(state, "pending")
        self.assertIn("not reported: Always", description)

    def test_earliest_pull_request_run_survives_a_reopen(self):
        api = self.api([{
            "type": "file",
            "path": ".github/workflows/filtered.yml",
        }])
        later = self.pull_run("2026-02-01T00:00:00Z")
        owed = agg.owed_always_run_workflows(
            api.get, REPO, [later, self.pull_run()], ALWAYS
        )
        self.assertEqual(owed, {})
        self.assertEqual(api.requested[0], self.COMMITS)

    def test_no_pull_request_run_fails_closed_without_history_reads(self):
        api = StubApi({})
        self.assertEqual(
            agg.owed_always_run_workflows(
                api.get, REPO, [wrun(1, "Filtered")], ALWAYS
            ),
            ALWAYS,
        )
        self.assertEqual(api.requested, [])

    def test_path_filtered_at_first_run_is_not_owed(self):
        api = self.api([{"type": "file", "path": next(iter(ALWAYS))}],
                       "on:\n  pull_request:\n    paths: [docs/**]\n")
        owed = agg.owed_always_run_workflows(api.get, REPO, [self.pull_run()], ALWAYS)
        self.assertEqual(owed, {})

    def test_unreadable_history_never_excuses_a_gate(self):
        for endpoint, bad in [(self.COMMITS, []), (self.LISTING, []), (self.LISTING, [{}]),
                              (self.BLOB, {"encoding": "base64", "content": "!!!!"})]:
            with self.subTest(endpoint=endpoint, bad=bad):
                api = self.api([{"type": "file", "path": next(iter(ALWAYS))}], ALWAYS_YML)
                api.gets[endpoint] = bad
                with self.assertRaises(agg.ApiError):
                    agg.owed_always_run_workflows(api.get, REPO, [self.pull_run()], ALWAYS)


class StubApi:
    """Answers only the requests it was given; anything else raises, so a
    request the test did not model can never pass silently."""

    def __init__(self, gets, fail_get=None, fail_post=False):
        self.gets = dict(gets)
        self.fail_get = fail_get
        self.fail_post = fail_post
        self.requested = []
        self.posts = []

    def get(self, path):
        self.requested.append(path)
        if self.fail_get and path.startswith(self.fail_get):
            raise agg.ApiError(f"{path}: HTTP 502")
        if path not in self.gets:
            raise AssertionError(f"unmodelled GET {path}")
        return self.gets[path]

    get_text = get

    def post(self, path, fields):
        if self.fail_post:
            raise agg.ApiError(f"{path}: HTTP 403")
        self.posts.append((path, dict(fields)))


def page(path, n):
    sep = "&" if "?" in path else "?"
    return f"{path}{sep}per_page={agg.PER_PAGE}&page={n}"


STATUS_PATH = f"repos/{REPO}/commits/{SHA}/status"
CHECKS_PATH = f"repos/{REPO}/commits/{SHA}/check-runs?filter=latest"
RUNS_PATH = f"repos/{REPO}/actions/runs?head_sha={SHA}"
POST_PATH = f"repos/{REPO}/statuses/{SHA}"


def head(current=None, checks=None, runs=None, baseline="success"):
    statuses = [{"context": "baseline-edits", "state": baseline}]
    if current is not None:
        statuses.extend([
            {"context": "lint", "state": "success", "description": "other context"},
            {"context": agg.CONTEXT, "state": current[0], "description": current[1]},
        ])
    return {
        page(STATUS_PATH, 1): {"state": "pending", "statuses": statuses},
        page(CHECKS_PATH, 1): {"total_count": 0,
                               "check_runs": checks if checks is not None else [check(1, "lint")]},
        page(RUNS_PATH, 1): {"workflow_runs": runs if runs is not None else [wrun(10, "Always")]},
    }


class MainCase(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = self._tmp.name
        workflows = Path(self.root) / ".github/workflows"
        workflows.mkdir(parents=True)
        (workflows / "always.yml").write_text(ALWAYS_YML)
        (workflows / "filtered.yml").write_text(FILTERED_YML)

    def tearDown(self):
        self._tmp.cleanup()

    def run_main(self, api, *extra):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = agg.main(["--repo", REPO, "--sha", SHA, "--root", self.root, *extra],
                            api=api)
        return code, out.getvalue(), err.getvalue()

    def states(self, api):
        return [fields["state"] for _, fields in api.posts]


class Posting(MainCase):
    def test_no_status_yet_writes_the_verdict_once(self):
        api = StubApi(head(current=None))
        code, out, _ = self.run_main(api, "--target-url", "https://example.invalid/run/1")
        self.assertEqual(code, 0)
        self.assertEqual(self.states(api), ["success"])
        path, fields = api.posts[0]
        self.assertEqual(path, POST_PATH)
        self.assertEqual(fields["context"], "all-checks")
        self.assertEqual(fields["target_url"], "https://example.invalid/run/1")
        self.assertIn("success", out)

    def test_workflow_added_after_the_head_posts_success(self):
        workflows = Path(self.root) / agg.WORKFLOW_DIR
        (workflows / "new.yml").write_text("name: New\non: pull_request\n")
        first = OwedAlwaysRun.FIRST
        runs = [{**wrun(10, "Always"), "event": "pull_request", "created_at": first}]
        gets = head(current=None, runs=runs)
        gets[OwedAlwaysRun.COMMITS] = [{"sha": OwedAlwaysRun.COMMIT}]
        gets[OwedAlwaysRun.LISTING] = [{
            "type": "file",
            "path": ".github/workflows/always.yml",
        }]
        api = StubApi(gets)
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 0)
        self.assertEqual(self.states(api), ["success"])

    def test_history_read_failure_posts_no_verdict(self):
        runs = [{**wrun(10, "Filtered"), "event": "pull_request",
                 "created_at": OwedAlwaysRun.FIRST}]
        gets = head(runs=runs)
        gets[OwedAlwaysRun.COMMITS] = [{"sha": OwedAlwaysRun.COMMIT}]
        gets[OwedAlwaysRun.LISTING] = [{"type": "file", "path": next(iter(ALWAYS))}]
        for endpoint in (OwedAlwaysRun.COMMITS, OwedAlwaysRun.BLOB):
            with self.subTest(endpoint=endpoint):
                api = StubApi(gets, fail_get=endpoint)
                code, _, err = self.run_main(api)
                self.assertEqual(code, 1)
                self.assertIn("no verdict written", err)
                self.assertEqual(api.posts, [])

    def test_no_write_when_unchanged(self):
        api = StubApi(head(current=("failure", "failed: linux-build"),
                           checks=[check(1, "linux-build", conclusion="failure")]))
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 0)
        self.assertEqual(api.posts, [])

    def test_same_state_new_description_is_written(self):
        api = StubApi(head(current=("failure", "failed: lint"),
                           checks=[check(1, "linux-build", conclusion="failure")]))
        self.run_main(api)
        self.assertEqual([f["description"] for _, f in api.posts], ["failed: linux-build"])

    def test_pending_is_written_first_when_starting_from_success(self):
        api = StubApi(head(current=("success", "2 checks passed"),
                           checks=[check(1, "lint"), check(2, "build")]))
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 0)
        self.assertEqual(self.states(api), ["pending", "success"])
        # The pending write precedes every check read.
        self.assertEqual(api.requested[0], page(STATUS_PATH, 1))

    def test_pending_first_then_failure(self):
        api = StubApi(head(current=("success", "1 check passed"),
                           checks=[check(1, "lint", conclusion="failure")]))
        self.run_main(api)
        self.assertEqual(self.states(api), ["pending", "failure"])

    def test_api_failure_exits_nonzero_and_writes_no_verdict(self):
        for fail in (CHECKS_PATH, RUNS_PATH, STATUS_PATH):
            with self.subTest(fail=fail):
                api = StubApi(head(current=None), fail_get=fail)
                code, _, err = self.run_main(api)
                self.assertEqual(code, 1)
                self.assertEqual(api.posts, [])
                self.assertIn("no verdict written", err)

    def test_api_failure_after_the_pending_write_leaves_only_pending(self):
        api = StubApi(head(current=("success", "1 check passed")), fail_get=CHECKS_PATH)
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 1)
        self.assertEqual(self.states(api), ["pending"])

    def test_write_failure_exits_nonzero(self):
        api = StubApi(head(current=None), fail_post=True)
        code, _, err = self.run_main(api)
        self.assertEqual(code, 1)
        self.assertIn("HTTP 403", err)

    def test_failure_on_second_page_is_found(self):
        gets = head(current=None)
        first = [check(i, f"check-{i:03d}") for i in range(1, agg.PER_PAGE + 1)]
        gets[page(CHECKS_PATH, 1)] = {"check_runs": first}
        gets[page(CHECKS_PATH, 2)] = {"check_runs": [check(500, "late-check",
                                                            conclusion="failure")]}
        api = StubApi(gets)
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 0)
        self.assertEqual(self.states(api), ["failure"])
        self.assertIn("late-check", api.posts[0][1]["description"])
        self.assertIn(page(CHECKS_PATH, 2), api.requested)

    def test_listing_full_at_the_page_cap_is_an_error(self):
        gets = head(current=None)
        full = [check(i, f"check-{i}") for i in range(agg.PER_PAGE)]
        for n in range(1, agg.MAX_PAGES + 1):
            gets[page(CHECKS_PATH, n)] = {"check_runs": full}
        api = StubApi(gets)
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 1)
        self.assertEqual(api.posts, [])

    def test_malformed_listing_is_an_error(self):
        gets = head(current=None)
        gets[page(CHECKS_PATH, 1)] = {"message": "Not Found"}
        api = StubApi(gets)
        code, _, _ = self.run_main(api)
        self.assertEqual(code, 1)
        self.assertEqual(api.posts, [])

    def test_bad_arguments_are_refused_before_any_request(self):
        api = StubApi({})
        for argv in (["--repo", REPO, "--sha", "HEAD", "--root", self.root],
                     ["--repo", "not a repo", "--sha", SHA, "--root", self.root],
                     ["--repo", REPO, "--sha", SHA, "--root", str(Path(self.root) / "nope")]):
            with self.subTest(argv=argv), redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as raised:
                    agg.main(argv, api=api)
                self.assertEqual(raised.exception.code, 2)
        self.assertEqual(api.requested, [])


DEFERRED_TRIGGER = ("name: Long Build\non:\n  pull_request:\n    branches: [master]\n"
                    "    paths:\n      - 'engine/**'\n")
DEFERRED_JOBS = ("jobs:\n  build:\n    if: github.event_name != 'pull_request' || "
                 "github.event.pull_request.base.ref == 'master'\n")
DEFERRED_YML = DEFERRED_TRIGGER + DEFERRED_JOBS
PULLS_PATH = f"repos/{REPO}/commits/{SHA}/pulls"


class OwedWorkflows(MainCase):
    """The fixture head's checks all pass and it has no run of Long Build."""

    def setUp(self):
        super().setUp()
        self.workflows = Path(self.root) / ".github/workflows"
        (self.workflows / "long.yml").write_text(DEFERRED_YML)

    def api(self, *pulls, runs=None, files=("engine/a.cpp",), count=None, **over):
        gets = head(current=None, runs=runs, **over)
        gets[page(PULLS_PATH, 1)] = [
            {"number": n, "state": state, "base": {"ref": base}, "head": {"sha": sha}}
            for n, state, base, sha in pulls]
        for n, *_ in pulls:
            path = f"repos/{REPO}/pulls/{n}"
            gets[path] = {"changed_files": len(files) if count is None else count}
            gets[page(f"{path}/files", 1)] = [{"filename": name} for name in files]
        return StubApi(gets)

    def verdict_of(self, api):
        code, _, err = self.run_main(api)
        self.assertEqual(code, 0, err)
        self.assertEqual(len(api.posts), 1)
        return api.posts[0][1]["state"], api.posts[0][1]["description"]

    ON_MASTER = (7, "open", "master", SHA)
    STACKED = (8, "open", "claude/7-parent", SHA)

    def test_a_head_aimed_at_master_with_no_run_is_pending_and_names_it(self):
        self.assertEqual(self.verdict_of(self.api(self.ON_MASTER)),
                         ("pending", "not reported: Long Build"))

    def test_only_a_pull_request_run_reports_it(self):
        run = wrun(11, "Long", path=".github/workflows/long.yml")
        for event, expected in (("pull_request", "success"), ("workflow_dispatch", "pending")):
            with self.subTest(event=event):
                api = self.api(self.ON_MASTER, runs=[wrun(10, "Always"), {**run, "event": event}])
                self.assertEqual(self.verdict_of(api)[0], expected)

    @staticmethod
    def long_runs(*conclusions):
        """Pull request runs of Long Build, oldest first, beside the lint's."""
        return [wrun(10, "Always")] + [
            {**wrun(11 + i, "Long", conclusion, path=".github/workflows/long.yml"),
             "event": "pull_request"} for i, conclusion in enumerate(conclusions)]

    def test_a_skipped_newest_run_is_no_build_of_the_workflow(self):
        for conclusions, expected in ((("skipped",), "pending"),
                                      (("success", "skipped"), "pending"),
                                      (("failure", "skipped"), "pending"),
                                      (("skipped", "success"), "success")):
            with self.subTest(conclusions=conclusions):
                api = self.api(self.ON_MASTER, runs=self.long_runs(*conclusions))
                state, description = self.verdict_of(api)
                self.assertEqual(state, expected)
                if expected == "pending":
                    self.assertEqual(description, "not reported: Long Build")
                    self.assertIn(page(PULLS_PATH, 1), api.requested)

    def test_a_stacked_head_owes_nothing(self):
        self.assertEqual(self.verdict_of(self.api(self.STACKED))[0], "success")
        api = self.api(self.STACKED, runs=self.long_runs("skipped"))
        self.assertEqual(self.verdict_of(api)[0], "success")

    def test_a_shared_head_is_judged_as_the_one_aimed_at_master(self):
        for pulls in ((self.STACKED, self.ON_MASTER), (self.ON_MASTER, self.STACKED)):
            self.assertEqual(self.verdict_of(self.api(*pulls))[0], "pending")

    def test_a_listed_pull_request_with_another_head_or_closed_changes_nothing(self):
        for other in ((9, "open", "master", "b" * 40), (9, "closed", "master", SHA)):
            with self.subTest(other=other):
                self.assertEqual(self.verdict_of(self.api(self.STACKED, other))[0], "success")

    def test_a_change_the_filter_does_not_admit_owes_nothing(self):
        api = self.api(self.ON_MASTER, files=("docs/a.md",))
        self.assertEqual(self.verdict_of(api)[0], "success")

    def test_an_owed_set_that_cannot_be_computed_is_pending(self):
        broken = "owed workflows not computed: "
        state, description = self.verdict_of(self.api(self.ON_MASTER, count=2))
        self.assertEqual((state, description[:len(broken)]), ("pending", broken))
        for path in (PULLS_PATH, f"repos/{REPO}/pulls/7", f"repos/{REPO}/pulls/7/files"):
            with self.subTest(unreadable=path):
                api = self.api(self.ON_MASTER)
                api.fail_get = path
                state, description = self.verdict_of(api)
                self.assertEqual((state, description[:len(broken)]), ("pending", broken))
                self.assertLessEqual(len(description), agg.DESCRIPTION_LIMIT)
        for text in (DEFERRED_TRIGGER + "    types: [opened]\n" + DEFERRED_JOBS,
                     DEFERRED_TRIGGER + "jobs:\n  build:\n    runs-on: ubuntu-latest\n"):
            (self.workflows / "long.yml").write_text(text)
            state, description = self.verdict_of(self.api(self.ON_MASTER))
            self.assertEqual((state, description[:len(broken)]), ("pending", broken))

    def test_a_head_that_would_not_pass_is_not_asked(self):
        """Every completed workflow recomputes the status, and the token's
        request budget is per hour."""
        api = self.api(self.ON_MASTER, checks=[check(1, "lint", conclusion="failure")])
        self.assertEqual(self.verdict_of(api), ("failure", "failed: lint"))
        self.assertNotIn(page(PULLS_PATH, 1), api.requested)

    def test_a_repository_that_defers_nothing_is_not_asked(self):
        (self.workflows / "long.yml").unlink()
        api = self.api(self.ON_MASTER)
        self.assertEqual(self.verdict_of(api)[0], "success")
        self.assertNotIn(page(PULLS_PATH, 1), api.requested)


class TwinHead:
    """A head with two lint runs one second apart, as the API recorded them: the
    older passed, the newer was cancelled a second after it was created."""

    MERGE, BASE = "c" * 40, "d" * 40

    def __init__(self, repo=REPO, number=7):
        self.repo, self.number = repo, number
        source = {"head_sha": SHA, "head_branch": "claude/1-topic", "event": "pull_request",
                  "head_repository": {"full_name": repo}, "pull_requests": []}
        self.green = {**wrun(52121599418, "PR Closes Lint", suite=140921395247,
                             path=LINT_PATH),
                      **source, "created_at": "2026-12-27T14:18:16Z"}
        self.cancelled = {**wrun(52121599441, "PR Closes Lint", "cancelled",
                                 suite=140921395324, path=LINT_PATH),
                          **copy.deepcopy(source), "created_at": "2026-12-27T14:18:17Z"}
        self.check = {**check(161167520972, "closes-lint", suite=140921395247),
                      "started_at": "2026-12-27T14:18:27Z",
                      "completed_at": "2026-12-27T14:18:42Z"}
        self.cancelled_check = {**check(161167512305, "closes-lint", "cancelled",
                                        suite=140921395324),
                                "started_at": "2026-12-27T14:18:17Z"}
        self.runs = [wrun(10, "Always"), self.green, self.cancelled]
        self.checks = [check(1, "lint"), self.check, self.cancelled_check]
        self.pull = self.branch_pull(number, repo=repo)
        self.pulls = [self.pull]
        self.open_pulls = [self.pull]
        self.fetched = [(self.MERGE, number)]
        self.parents = [self.BASE, SHA]
        self.onto_master = "ahead"
        self.files = [{"filename": "scripts/fleet/fleet-claim"}]
        self.events = [{"event": "labeled", "created_at": "2026-12-27T14:18:24Z"},
                       {"event": "base_ref_changed", "created_at": "2026-12-27T11:00:00Z"}]
        self.baseline = "success"

    @staticmethod
    def branch_pull(number, created="2026-12-27T10:24:57Z", closed=None, repo=REPO):
        return {"number": number, "created_at": created, "closed_at": closed,
                "base": {"ref": "master"},
                "head": {"sha": SHA, "ref": "claude/1-topic", "repo": {"full_name": repo}}}

    def log(self):
        """The green job's log around its checkout."""
        return "".join(
            f"2026-12-27T14:18:29.2712189Z [command]/usr/bin/git fetch --depth=1 origin "
            f"+{merge}:refs/remotes/pull/{number}/merge\n"
            f"2026-12-27T14:18:36.5796344Z  * [new ref]  {merge} -> pull/{number}/merge\n"
            for merge, number in self.fetched)

    def proof(self):
        """`{request: answer}` for each read of the proof of a posted status."""
        base = f"repos/{self.repo}"
        branch = f"{self.repo.split('/')[0]}%3Aclaude%2F1-topic"
        compare = f"{base}/compare/{self.BASE}..."
        return {
            page(f"{base}/pulls?state=all&head={branch}", 1): self.pulls,
            page(f"{base}/pulls?state=open", 1): self.open_pulls,
            f"{base}/pulls/{self.number}": self.pull,
            page(f"{base}/issues/{self.number}/events", 1): self.events,
            f"{base}/actions/jobs/{self.check['id']}/logs": self.log(),
            f"{base}/git/commits/{self.MERGE}": {
                "parents": [{"sha": parent} for parent in self.parents]},
            f"{compare}master?per_page=1&page=2": {"status": self.onto_master},
            f"{compare}{self.MERGE}": {"files": self.files},
        }

    def paths(self):
        """The requests of the proof, in order."""
        return list(self.proof())

    def lane_paths(self):
        """Those of the merge lane, which judges one pull request."""
        return [path for path in self.paths() if "?state=open" not in path]

    def api(self, **over):
        return StubApi({**head(checks=self.checks, runs=self.runs, baseline=self.baseline),
                        **self.proof()}, **over)


class CancelledLintTwin(MainCase):
    WAITING = "waiting on: PR Closes Lint"

    def setUp(self):
        super().setUp()
        self.twin = TwinHead()

    def posted(self, **over):
        self.api = self.twin.api(**over)
        code, _, err = self.run_main(self.api)
        self.assertEqual(code, 0, err)
        self.assertEqual(len(self.api.posts), 1)
        return self.api.posts[0][1]["state"], self.api.posts[0][1]["description"]

    def proof_reads(self):
        return [path for path in self.api.requested
                if re.search("/(pulls|issues|jobs|git|compare)/|/pulls[?]", path)]

    def test_the_recorded_pair_posts_success(self):
        self.assertEqual(self.posted(), (
            "success", "2 checks passed; PR Closes Lint read one pull request only"))
        self.assertEqual(self.proof_reads(), self.twin.paths())

    def test_only_a_success_without_the_exception_is_every_pull_requests(self):
        """A pull request can open at the head after the status turned green."""
        self.assertFalse(agg.passes_every_pull(self.posted()))
        self.twin.checks.remove(self.twin.cancelled_check)
        self.twin.runs.remove(self.twin.cancelled)
        self.assertTrue(agg.passes_every_pull(self.posted()))
        one = agg.verdict([check(1, "lint")], [wrun(10, "Always")], ALWAYS)
        self.assertEqual(one, ("success", "1 check passed"))
        self.assertTrue(agg.passes_every_pull(one))
        for current in (None, ("pending", "2 checks passed"), ("success", ""),
                        ("success", "set by hand")):
            with self.subTest(current=current):
                self.assertFalse(agg.passes_every_pull(current))

    def test_every_newer_cancelled_run_must_be_answered_for(self):
        second = {**self.twin.cancelled, "id": 52121599450, "check_suite_id": 3}
        self.twin.runs.append(second)
        self.assertEqual(self.posted()[0], "success")
        # The newest is answered for, the one under it is not.
        self.twin.cancelled["created_at"] = "2026-12-27T14:18:50Z"
        self.assertEqual(self.posted(), ("pending", self.WAITING))
        self.twin.cancelled.update(created_at="2026-12-27T14:18:17Z", conclusion="stale")
        self.assertEqual(self.posted(), ("pending", self.WAITING))

    def test_a_run_for_a_later_edit_is_waited_for(self):
        """Created after the green run finished; while its job ran; and in the
        second its job started, when the read may precede the edit."""
        for created in ("2026-12-27T14:20:00Z", "2026-12-27T14:18:30Z", "2026-12-27T14:18:27Z"):
            with self.subTest(created=created):
                self.twin.cancelled["created_at"] = created
                self.assertEqual(self.posted(), ("pending", self.WAITING))
                self.assertEqual(self.proof_reads(), [])

    def test_a_pair_that_is_no_twin_is_waited_for_without_a_read(self):
        def change(row, **fields):
            return lambda twin: getattr(twin, row).update(fields)

        cases = {
            "no job start": change("check", started_at=None),
            "unreadable job start": change("check", started_at="yesterday"),
            "no creation time": change("cancelled", created_at=None),
            "no creation time of the green run": lambda t: t.green.pop("created_at"),
            "green check of another suite": change("check", check_suite={"id": 99}),
            "green check of no suite": change("check", check_suite=None),
            "lint job skipped": change("check", conclusion="skipped"),
            "green run not a success": change("green", conclusion="neutral"),
            "green run of another event": change("green", event="workflow_dispatch"),
            "cancelled run of another event": change("cancelled", event="workflow_dispatch"),
            "green run on another head": change("green", head_sha="b" * 40),
            "cancelled run on another head": change("cancelled", head_sha="b" * 40),
            "newest run stale": change("cancelled", conclusion="stale"),
            "newest run queued": change("cancelled", status="queued", conclusion=None),
            "newest check is the cancelled one": change("cancelled_check", id=161167520999),
        }
        for name, apply in cases.items():
            with self.subTest(case=name):
                self.twin = TwinHead()
                apply(self.twin)
                self.assertEqual(self.posted()[0], "pending")
                self.assertEqual(self.proof_reads(), [])

    def test_another_workflow_is_waited_for(self):
        for run in (self.twin.green, self.twin.cancelled):
            run.update(path=".github/workflows/other.yml", name="Other")
        self.assertEqual(self.posted(), ("pending", "waiting on: Other"))
        self.assertEqual(self.proof_reads(), [])

    def test_the_two_runs_must_be_of_one_pull_request(self):
        pull = TwinHead.branch_pull
        cases = {
            "none listed": [],
            "two cover both": [pull(7), pull(8)],
            "a second opened between the two events": [
                pull(7), pull(8, created="2026-12-27T14:18:17Z")],
            "a second closed between the two events": [
                pull(7), pull(8, closed="2026-12-27T14:18:16Z")],
            "one each": [pull(7, closed="2026-12-27T14:18:16Z"),
                         pull(8, created="2026-12-27T14:18:17Z")],
            "opened after both": [pull(7, created="2026-12-27T14:19:00Z")],
        }
        for name, pulls in cases.items():
            for still_open in ([self.twin.pull], []):
                with self.subTest(case=name, still_open=len(still_open)):
                    self.twin.pulls, self.twin.open_pulls = pulls, still_open
                    self.assertEqual(self.posted(), ("pending", self.WAITING))

    def test_every_open_pull_request_at_the_head_must_be_the_one_linted(self):
        """The status is the commit's: a second pull request there would pass on
        a title and body nobody linted."""
        other = TwinHead.branch_pull(8)
        other["head"]["ref"] = "claude/2-same-commit"
        self.twin.open_pulls.append(other)
        self.assertEqual(self.posted(), ("pending", self.WAITING))
        other["head"]["sha"] = "b" * 40
        self.assertEqual(self.posted()[0], "success")

    def test_a_verdict_for_one_pull_request_takes_its_own_lint_only(self):
        for number, kept in ((7, 2), (8, 3)):
            with self.subTest(number=number):
                api = self.twin.api()
                runs = agg.settled_runs(api, REPO, SHA, self.twin.checks, self.twin.runs, ALWAYS,
                                        [{"context": "baseline-edits", "state": "success"}],
                                        number=number)
                self.assertEqual(len(runs), kept)
        self.assertNotIn(page(f"repos/{REPO}/pulls?state=open", 1), api.requested)

    def test_a_pull_request_that_cannot_have_started_them_changes_nothing(self):
        other = TwinHead.branch_pull(8)
        other["head"]["ref"] = "claude/1-topic-2"
        fork = TwinHead.branch_pull(9)
        fork["head"]["repo"] = {"full_name": "example-owner/fork"}
        self.twin.pulls += [other, fork, TwinHead.branch_pull(
            5, created="2026-12-26T00:00:00Z", closed="2026-12-26T01:00:00Z")]
        self.assertEqual(self.posted()[0], "success")

    def test_a_run_naming_its_pull_request_must_agree(self):
        for named, expected in (([7], "success"), ([8], "pending"), ([7, 8], "pending")):
            for row in ("green", "cancelled"):
                with self.subTest(named=named, row=row):
                    self.twin = TwinHead()
                    getattr(self.twin, row)["pull_requests"] = [{"number": n} for n in named]
                    self.assertEqual(self.posted()[0], expected)

    def test_runs_of_two_branches_are_waited_for(self):
        for fields in ({"head_branch": "claude/2-other"},
                       {"head_repository": {"full_name": "someone/fork"}}):
            with self.subTest(fields=fields):
                self.twin = TwinHead()
                self.twin.cancelled.update(fields)
                self.assertEqual(self.posted(), ("pending", self.WAITING))

    def test_a_lint_that_may_not_be_masters_is_waited_for(self):
        def base(ref):
            return lambda twin: twin.pull.update(base={"ref": ref})

        def files(*rows):
            return lambda twin: twin.files.extend(rows)

        def ran(**fields):
            return lambda twin: twin.__dict__.update(fields)

        def event(name, at):
            return lambda twin: twin.events.append({"event": name, "created_at": at})

        cases = {
            "aimed at a parent branch": base("claude/7-parent"),
            "changes the workflow": files({"filename": LINT_PATH}),
            "changes the tool": files({"filename": "scripts/fleet/fleet-pr-closes-lint"}),
            "changes a module of it": files({"filename": "scripts/fleet/fleet_github.py"}),
            "adds a module that hides one of Python's": files({
                "filename": "scripts/fleet/json.py", "status": "added"}),
            "adds a package that hides one of Python's": files({
                "filename": "scripts/fleet/json/__init__.py", "status": "added"}),
            "renames a file into a module": files({
                "filename": "scripts/fleet/json.py", "status": "renamed",
                "previous_filename": "docs/json.py"}),
            "renames the tool away": files({
                "filename": "docs/lint2",
                "previous_filename": "scripts/fleet/fleet-pr-closes-lint"}),
            "file list at GitHub's limit": files(*({"filename": f"f{n}"} for n in range(299))),
            "log names no checkout": ran(fetched=[]),
            "log names two checkouts": ran(fetched=[(TwinHead.MERGE, 7), ("e" * 40, 7)]),
            "job checked out another pull request": ran(fetched=[(TwinHead.MERGE, 8)]),
            "merge of another head": ran(parents=[TwinHead.BASE, "b" * 40]),
            "checkout is no merge": ran(parents=[SHA]),
            "merged into a parent branch": ran(onto_master="diverged"),
            "merged into a commit ahead of master": ran(onto_master="behind"),
            "head moved": lambda twin: twin.pull["head"].update(sha="b" * 40),
            "retargeted since": event("base_ref_changed", "2026-12-27T14:18:16Z"),
            "retargeted by a merge": event("automatic_base_change_succeeded",
                                           "2026-12-27T14:30:00Z"),
        }
        for name, apply in cases.items():
            with self.subTest(case=name):
                self.twin = TwinHead()
                apply(self.twin)
                self.assertEqual(self.posted(), ("pending", self.WAITING))

    def test_the_tree_the_job_ran_is_judged_not_the_current_file_list(self):
        """Master took in the commit that changed the tool after the run, so the
        pull request no longer lists the file; the run still executed its copy."""
        listing = page(f"repos/{REPO}/pulls/7/files", 1)
        self.twin.files.append({"filename": "scripts/fleet/fleet-pr-closes-lint"})
        proof = {**self.twin.proof(), listing: [{"filename": "scripts/fleet/fleet-claim"}]}
        with mock.patch.object(self.twin, "proof", return_value=proof):
            self.assertEqual(self.posted(), ("pending", self.WAITING))

    def test_an_unreadable_proof_is_pending_and_says_so(self):
        for path in self.twin.paths():
            with self.subTest(path=path):
                state, description = self.posted(fail_get=path)
                self.assertEqual(state, "pending")
                self.assertIn("cancelled lint run not settled: ", description)
        self.twin.pull["head"]["repo"] = None
        state, description = self.posted()
        self.assertEqual(state, "pending")
        self.assertIn("cancelled lint run not settled: ", description)

    def test_nothing_else_is_excused_and_nothing_is_read(self):
        failed = check(5, "linux-build", "failure", suite=5)
        running = check(5, "linux-build", None, "in_progress", suite=5)
        for name, apply, expected in (
                ("a failure", lambda t: t.checks.append(failed), "failure"),
                ("a running check", lambda t: t.checks.append(running), "pending"),
                ("an always-run workflow with no run", lambda t: t.runs.pop(0), "pending"),
                ("a pending baseline", lambda t: setattr(t, "baseline", "pending"), "pending")):
            with self.subTest(case=name):
                self.twin = TwinHead()
                apply(self.twin)
                with mock.patch.object(agg, "owed_always_run_workflows",
                                       return_value=ALWAYS):
                    self.assertEqual(self.posted()[0], expected)
                self.assertEqual(self.proof_reads(), [])


class LintReadsLive(unittest.TestCase):
    """What excusing a cancelled lint run rests on: master's lint judges the
    title and body GitHub holds when the job runs, never the event's."""

    TOOL = REPO_ROOT / "scripts/fleet/fleet-pr-closes-lint"

    def test_the_workflow_passes_the_number_and_no_text(self):
        text = (REPO_ROOT / LINT_PATH).read_text(encoding="utf-8")
        calls = [line.strip() for line in text.splitlines()
                 if "fleet-pr-closes-lint" in line and not line.lstrip().startswith("#")]
        self.assertEqual(calls, [
            'run: python3 "$SCRIPTS/fleet/fleet-pr-closes-lint" --pr "$PR_NUMBER" --repo "$REPO"'])
        self.assertIn("PR_NUMBER: ${{ github.event.pull_request.number }}", text)
        self.assertEqual(set(re.findall(r"github\.event\.[\w.]+", text)),
                         {"github.event.pull_request.number"})
        self.assertIn("\n  closes-lint:\n", text)

    def test_the_tool_judges_the_text_it_fetches(self):
        loader = importlib.machinery.SourceFileLoader("closes_lint", str(self.TOOL))
        tool = importlib.util.module_from_spec(importlib.util.spec_from_loader(
            loader.name, loader))
        loader.exec_module(tool)
        live = {"title": "docs: topic", "body": ""}

        def gh_json(args):
            if args[1] == "graphql":
                raise tool.InputError("no oracle")
            if args[-1] == f"repos/{REPO}/pulls/7":
                return dict(live)
            return [[{"sha": SHA, "commit": {"message": "docs: topic"}}]]

        def run():
            with mock.patch.object(tool, "gh_json", gh_json), \
                    redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                return tool.main(["--pr", "7", "--repo", REPO])

        self.assertEqual(run(), 0)
        for field in live:
            with self.subTest(edited=field):
                before = live[field]
                live[field] = "This change fixes #123 for good."
                self.assertEqual(run(), 1)
                live[field] = before

    def test_whatever_the_lint_could_load_is_covered(self):
        for name in ("json.py", "json", "json.cpython-314-x86_64-linux-gnu.so", "json/decoder.py",
                     "fleet_new.py", "__pycache__/json.cpython-314.pyc", "tests",
                     "gh-accounting-bin/gh", "fleet-pr-closes-lint"):
            with self.subTest(name=name):
                self.assertTrue(agg.can_change_lint(f"scripts/fleet/{name}"))
        self.assertTrue(agg.can_change_lint(LINT_PATH))

    def test_what_it_cannot_load_is_not(self):
        for path in ("scripts/fleet/fleet-claim", "scripts/fleet/tests/test_json.py",
                     "scripts/json.py", "scripts/fleet-json/json.py", "docs/json.py",
                     ".github/workflows/other.yml"):
            with self.subTest(path=path):
                self.assertFalse(agg.can_change_lint(path))

    def test_the_tool_imports_only_from_its_folder_and_from_python(self):
        folder, found, queue = self.TOOL.parent, set(), [self.TOOL.name]
        while queue:
            name = queue.pop()
            if name in found:
                continue
            found.add(name)
            text = (folder / name).read_text(encoding="utf-8")
            # The one path it adds is its own folder.
            self.assertEqual(re.findall(r"sys\.path\b.*", text), [] if name != self.TOOL.name else [
                "sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))"])
            for node in ast.walk(ast.parse(text)):
                modules = ([alias.name for alias in node.names] if isinstance(node, ast.Import)
                           else [node.module] if isinstance(node, ast.ImportFrom) else [])
                for module in modules:
                    if (folder / f"{module}.py").is_file():
                        queue.append(f"{module}.py")
                    else:
                        self.assertIn(module.split(".")[0], sys.stdlib_module_names, name)
        self.assertIn("fleet_github.py", found)
        self.assertEqual((agg.LINT_WORKFLOW, agg.LINT_JOB), (LINT_PATH, "closes-lint"))
        for name in found:
            self.assertTrue(agg.can_change_lint(f"scripts/fleet/{name}"), name)


class AlwaysRun(unittest.TestCase):
    CASES = {
        "on: pull_request\n": True,
        "on: [push, pull_request]\n": True,
        "on:\n  - push\n  - pull_request\n": True,
        "on:\n  pull_request:\n": True,
        "on:\n  pull_request: {}\n": True,
        "on:\n  pull_request:\n    types: [opened, reopened, synchronize, edited]\n": True,
        "on:\n  pull_request:\n    types: [synchronize]\n": False,
        "on:\n  pull_request:\n    paths:\n      - 'engine/**'\n": False,
        "on:\n  pull_request:\n    paths-ignore: ['docs/**']\n": False,
        "on:\n  pull_request:\n    branches: [master]\n": False,
        "on:\n  pull_request: {branches: [master]}\n": False,
        "on:\n  push:\n    branches: [master]\n": False,
        "on:\n  workflow_dispatch:\n": False,
        "name: x\n": False,
        "on:\n  # pull_request:\n  push:\n": False,
    }

    def test_fixture_triggers(self):
        for text, expected in self.CASES.items():
            with self.subTest(text=text):
                self.assertEqual(agg.runs_on_every_pr(text), expected)

    def test_trigger_names_in_every_form(self):
        for text, expected in (
                ("on: push\n", {"push"}),
                ("on: [push, pull_request]\n", {"push", "pull_request"}),
                ("on:\n  - push\n  - workflow_dispatch\n", {"push", "workflow_dispatch"}),
                ("on:\n  push:\n    branches: [master]\n  workflow_call:\n",
                 {"push", "workflow_call"}),
                ("name: x\n", set())):
            with self.subTest(text=text):
                self.assertEqual(set(agg.workflow_triggers(text)), expected)

    def test_committed_tree(self):
        always = agg.always_run_workflows(REPO_ROOT)
        for path in ("base-ratchets.yml", "comment-refs.yml", "fleet-tests.yml",
                     "instruction-size.yml", "no-plan-files.yml", "pr-closes-lint.yml",
                     "whitespace.yml"):
            self.assertIn(f".github/workflows/{path}", always)
        for path in ("engine-tests.yml", "perf-gate.yml", "python-lint.yml",
                     "auto-rereview.yml", "all-checks.yml", "dependency-pins.yml"):
            self.assertNotIn(f".github/workflows/{path}", always)
        self.assertEqual(always[".github/workflows/fleet-tests.yml"], "Fleet Tests")


def listed_trigger_workflows(text):
    """The names under `on.workflow_run.workflows` of a workflow file."""
    lines = text.splitlines()
    start = next(i for i, line in enumerate(lines) if re.match(r"^\s+workflows:\s*$", line))
    indent = len(lines[start]) - len(lines[start].lstrip())
    names = []
    for line in lines[start + 1:]:
        if line.strip() and len(line) - len(line.lstrip()) <= indent:
            break
        match = re.match(r"^\s*-\s+(.+?)\s*$", line)
        if match:
            names.append(match.group(1).strip("'\""))
    return names


def other_workflow_names(root):
    names = {}
    for path in agg.workflow_files(root):
        if f"{agg.WORKFLOW_DIR}/{path.name}" != agg.OWN_WORKFLOW:
            names[path.name] = agg.workflow_name(path.read_text(encoding="utf-8"))
    return names


def trigger_gaps(text, names):
    """`(missing, unknown)`: workflow names the trigger list omits, and listed
    names no workflow file declares."""
    listed = set(listed_trigger_workflows(text))
    declared = set(names.values())
    return sorted(declared - listed), sorted(listed - declared)


def pattern_names(names):
    """Workflow names holding a character GitHub's filter patterns give a
    meaning to. `workflows:` entries are patterns, so such a name matches
    something else or does not compile."""
    return sorted(name for name in names.values() if name and re.search(r"[*+?!\[\]\\]", name))


class TriggerList(unittest.TestCase):
    def setUp(self):
        self.text = WORKFLOW.read_text(encoding="utf-8")
        self.names = other_workflow_names(REPO_ROOT)

    def test_every_other_workflow_has_a_name(self):
        unnamed = [file for file, name in self.names.items() if not name]
        self.assertEqual(unnamed, [], "workflow_run matches by name; these have none")
        self.assertGreater(len(self.names), 1)

    def test_trigger_list_names_every_other_workflow(self):
        self.assertEqual(trigger_gaps(self.text, self.names), ([], []))

    def test_removing_a_name_is_reported(self):
        victim = self.names["fleet-tests.yml"]
        mutated = re.sub(rf"^\s+- {re.escape(victim)}\n", "", self.text, flags=re.M)
        self.assertNotEqual(mutated, self.text)
        self.assertEqual(trigger_gaps(mutated, self.names), ([victim], []))

    def test_a_ghost_name_is_reported(self):
        mutated = self.text.replace("      - Whitespace\n",
                                    "      - Whitespace\n      - Retired Workflow\n")
        self.assertEqual(trigger_gaps(mutated, self.names), ([], ["Retired Workflow"]))

    def test_trigger_is_completion_only(self):
        self.assertRegex(self.text, r"(?m)^    types: \[completed\]$")

    def test_no_workflow_name_is_a_filter_pattern(self):
        self.assertEqual(pattern_names(self.names), [])

    def test_a_pattern_name_is_reported(self):
        names = dict(self.names, **{"a.yml": "C++ Portability", "b.yml": "Build [nightly]"})
        self.assertEqual(pattern_names(names), ["Build [nightly]", "C++ Portability"])


def top_level_block(text, key):
    lines = text.splitlines()
    start = lines.index(f"{key}:")
    block = []
    for line in lines[start + 1:]:
        if line and not line.startswith((" ", "#")):
            break
        if line.strip() and not line.lstrip().startswith("#"):
            block.append(line.strip())
    return block


def step_blocks(text):
    """Each `- name:` / `- uses:` step of the file, as its lines."""
    steps, current = [], None
    for line in text.splitlines():
        if re.match(r"^      - ", line):
            current = [line]
            steps.append(current)
        elif current is not None and (line.startswith("        ") or not line.strip()):
            current.append(line)
        else:
            current = None
    return steps


class WorkflowShape(unittest.TestCase):
    def setUp(self):
        self.text = WORKFLOW.read_text(encoding="utf-8")

    def test_permissions_are_exactly_the_needed_ones(self):
        self.assertEqual(sorted(top_level_block(self.text, "permissions")),
                         ["actions: read", "checks: read", "contents: read",
                          "pull-requests: read", "statuses: write"])
        self.assertEqual(len(re.findall(r"(?m)^\s*permissions:", self.text)), 1,
                         "a job-level permissions block would widen or replace these")

    def test_checkout_names_no_pull_request_ref(self):
        checkouts = [s for s in step_blocks(self.text)
                     if any("uses: actions/checkout" in line for line in s)]
        self.assertEqual(len(checkouts), 1)
        body = "\n".join(checkouts[0])
        refs = re.findall(r"(?m)^\s+ref:\s*(.+)$", body)
        self.assertEqual(refs, ["${{ github.event.repository.default_branch }}"])
        for forbidden in ("head_sha", "head_branch", "head_ref", "pull_request", "refs/pull",
                          "inputs.sha", "HEAD_SHA"):
            self.assertNotIn(forbidden, body)
        self.assertIn("persist-credentials: false", body)

    def test_no_step_fetches_or_checks_out_other_code(self):
        for forbidden in ("git fetch", "git checkout", "gh pr checkout", "git switch"):
            self.assertNotIn(forbidden, self.text)

    def test_concurrency_is_keyed_by_the_head_commit(self):
        self.assertNotRegex(self.text, r"(?m)^concurrency:")
        block = [line.strip() for line in re.search(
            r"(?m)^    concurrency:\n((?:      .+\n)+)", self.text).group(1).splitlines()]
        group = next(line for line in block if line.startswith("group:"))
        self.assertIn("github.event.workflow_run.head_sha", group)
        self.assertIn("inputs.sha", group)
        self.assertIn("cancel-in-progress: true", block)

    def test_runs_the_helper_on_pull_request_heads(self):
        self.assertIn("python3 scripts/fleet/fleet_checks_aggregate.py", self.text)
        self.assertIn("github.event.workflow_run.event == 'pull_request'", self.text)

    def test_context_name_is_not_an_existing_check_name(self):
        taken = set()
        for path in agg.workflow_files(REPO_ROOT):
            text = path.read_text(encoding="utf-8")
            jobs = text.split("\njobs:\n", 1)[-1]
            taken.update(re.findall(r"(?m)^  ([A-Za-z0-9_-]+):\s*$", jobs))
            taken.update(m.strip("'\"") for m in re.findall(r"(?m)^    name:\s*(.+)$", jobs))
        self.assertIn("fleet-tests", taken)
        self.assertIn("closes-lint", taken)
        self.assertNotIn(agg.CONTEXT, taken)


# The five contexts branch protection requires, each by its job's name, and the
# files another repository's workflow calls by path.
REQUIRED_JOBS = {
    "comment-refs.yml": "comment-refs",
    "instruction-size.yml": "instruction-size",
    "no-plan-files.yml": "no-plan-files",
    "pr-closes-lint.yml": "closes-lint",
    "whitespace.yml": "whitespace",
}
CALLABLE = ("auto-rereview.yml", "comment-refs.yml", "instruction-size.yml", "pr-closes-lint.yml")


def fixed_name_errors(texts):
    """What `{file name: text}` lost of the names outside readers depend on."""
    errors = []
    for file, job in REQUIRED_JOBS.items():
        jobs = texts.get(file, "").split("\njobs:\n", 1)[-1]
        block = re.search(rf"(?m)^  {re.escape(job)}:\n((?:    .*\n|\n)*)", jobs)
        if not block or re.search(r"(?m)^    name:", block.group(1)):
            errors.append(f"{file} has no job reported as {job}")
    errors += [f"{file} cannot be called" for file in CALLABLE
               if "workflow_call" not in agg.workflow_triggers(texts.get(file, ""))]
    return errors


class FixedNames(unittest.TestCase):
    def setUp(self):
        self.texts = {path.name: path.read_text(encoding="utf-8")
                      for path in agg.workflow_files(REPO_ROOT)}

    def test_required_jobs_and_callable_files_keep_their_names(self):
        self.assertEqual(fixed_name_errors(self.texts), [])

    def test_a_renamed_or_relabelled_job_is_reported(self):
        for file, job in REQUIRED_JOBS.items():
            for new in (f"  {job}-check:\n", f"  {job}:\n    name: Check\n"):
                with self.subTest(file=file, new=new):
                    text = self.texts[file].replace(f"\n  {job}:\n", f"\n{new}")
                    self.assertNotEqual(text, self.texts[file])
                    self.assertEqual(fixed_name_errors({**self.texts, file: text}),
                                     [f"{file} has no job reported as {job}"])

    def test_a_file_that_cannot_be_called_is_reported(self):
        for file in CALLABLE:
            with self.subTest(file=file):
                text = self.texts[file].replace("workflow_call:", "workflow_dispatch:")
                self.assertEqual(fixed_name_errors({**self.texts, file: text}),
                                 [f"{file} cannot be called"])


if __name__ == "__main__":
    unittest.main()
