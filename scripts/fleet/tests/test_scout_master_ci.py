"""Tests for the scout's master-CI watch: one standing alert per red workflow.

`gh run list --limit 20` returns master's newest runs, newest first. The lane
grades the first one that carries a reading: a cancelled run or a `success`
whose path filter skipped a job is stepped over, so a red run it superseded is
still read. Only `failure` raises the alert and a `success` without skipped
jobs clears it; a walk that reaches any other conclusion (the newest run is in
flight for the first minutes after every push) leaves it as it was. A read that
could not decide (non-zero exit, bad JSON, a jobs miss mid-walk, no workflows)
is never a green: it writes nothing, clears nothing, and leaves the deadline
marker unwritten so the next tick retries and `_spawn_failed` escalates a
persistent miss.

The tick harness and the `fleet_github.run` seam are shared with
test_scout_degraded_fetch; every mocked miss raises rather than reaching `gh`.
"""
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from test_scout_degraded_fetch import _mod, _ScoutTickHarness

SHA = "0123456789abcdef0123456789abcdef01234567"
URL = "https://example.invalid/runs/7"
CREATED = "2026-10-15T05:37:00Z"
RUN_ID = 7


def _run(conclusion, run_id=RUN_ID, sha=SHA):
    return {"conclusion": conclusion, "databaseId": run_id, "headSha": sha,
            "createdAt": CREATED, "url": f"https://example.invalid/runs/{run_id}"}


def _run_json(conclusion, sha=SHA):
    return json.dumps([{**_run(conclusion, sha=sha), "url": URL}])


def _done(stdout="[]", returncode=0, stderr=""):
    return subprocess.CompletedProcess([], returncode, stdout=stdout, stderr=stderr)


def _jobs(*conclusions):
    return _done(json.dumps([{"jobs": [{"conclusion": c} for c in conclusions]}]))


SKIPPED = _jobs("success", "skipped")
RAN = _jobs("success", "success")


class _FakeGh:
    """`fleet_github.run` stand-in, a miss raises. A workflow's reply is a
    CompletedProcess, or the whole newest-first run list, served up to the
    argv's `--limit` the way GitHub would. `jobs` is one reply for every run,
    or a reply per run id (an unlisted id has no jobs)."""

    def __init__(self, replies):
        self.replies = replies
        self.calls = []

    def __call__(self, args, **kwargs):
        self.calls.append(list(args))
        if args[0] == "api":
            jobs = self.replies.get("jobs", _done("[{\"jobs\": []}]"))
            if isinstance(jobs, dict):
                run_id = int(args[-1].split("/actions/runs/")[1].split("/")[0])
                return jobs.get(run_id, _done("[{\"jobs\": []}]"))
            return jobs
        workflow = args[args.index("--workflow") + 1]
        reply = self.replies[workflow]
        if isinstance(reply, Exception):
            raise reply
        if isinstance(reply, list):
            return _done(json.dumps(reply[:int(args[args.index("--limit") + 1])]))
        return reply


class _MasterCiCase(_ScoutTickHarness, unittest.TestCase):

    def setUp(self):
        super().setUp()
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.logs = []

    def tick(self, replies, workflows=None, served=False, tracker_result=900):
        gh = _FakeGh(replies)
        patch_args = ({"side_effect": tracker_result}
                      if isinstance(tracker_result, list)
                      else {"return_value": tracker_result})
        with patch.object(_mod.fleet_master_ci, "upsert_tracker", **patch_args) as tracker:
            self.tracker = tracker
            self._tick(self.tmp.name, [], degraded=False, spawns=[], logs=self.logs,
                       served=served, master_ci=(gh, workflows or sorted(
                           workflow for workflow in replies if workflow != "jobs")))
        return gh

    def alert_path(self, workflow):
        return Path(self.tmp.name) / "alerts" / f"scout-master-ci-{workflow}"

    def marker(self):
        return Path(self.tmp.name) / "seen-hashes" / _mod.MASTER_CI_MARKER_NAME

    def age_marker(self):
        self.marker().write_text(f"{int(self.marker().read_text()) - 10_000}\n")

    def spawn_alert(self):
        return self._alert(self.tmp.name, "master-ci")


class TestAlertLifecycle(_MasterCiCase):

    def test_green_run_writes_no_alert(self):
        self.tick({"ci.yml": _done(_run_json("success"))})
        self.assertFalse(self.alert_path("ci.yml").exists())
        self.assertTrue(self.marker().exists())

    def test_red_run_writes_the_exact_alert_with_the_runs_identity(self):
        gh = self.tick({"ci.yml": _done(_run_json("failure"))})
        self.assertEqual(
            self.alert_path("ci.yml").read_text(),
            f"master CI red: ci.yml\nworkflow=ci.yml\nrun={RUN_ID}\nsha={SHA}\n"
            f"created_at={CREATED}\nurl={URL}\nissue=900\n")
        self.assertEqual(gh.calls, [[
            "run", "list", "--repo", "jakildev/IrredenEngine", "--branch", "master",
            "--workflow", "ci.yml", "--limit", "20",
            "--json", "conclusion,databaseId,headSha,createdAt,url"], [
            "api", "--paginate", "--slurp",
            "repos/jakildev/IrredenEngine/actions/runs/7/jobs?per_page=100"]])

    def test_red_then_green_clears_the_alert(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        self.age_marker()
        update = _mod.fleet_master_ci.TrackerUpdate(None, False)
        self.tick({"ci.yml": _done(_run_json("success"))}, tracker_result=update)
        self.assertFalse(self.alert_path("ci.yml").exists())

    def test_a_new_incident_wakes_the_merger_on_an_idle_fleet_and_again_later(self):
        trigger = Path(self.tmp.name) / "triggers" / "merger"
        seen = Path(self.tmp.name) / "seen-hashes" / "merger"

        def tick(conclusion):
            with patch.object(_mod.fleet_master_ci, "upsert_tracker", return_value=900):
                self._tick(self.tmp.name, [], degraded=False, spawns=[], logs=self.logs,
                           master_ci=(_FakeGh({"ci.yml": _done(_run_json(conclusion))}),
                                      ["ci.yml"]),
                           projectors={"merger": _mod.project_merger})

        tick("success")
        self.assertFalse(trigger.exists())
        self.age_marker()
        tick("failure")
        self.assertTrue(trigger.exists())
        trigger.unlink()
        tick("failure")
        self.assertFalse(trigger.exists())
        due = seen.stat().st_mtime - _mod.ROLE_TRIGGER_REARM_SECONDS - 5
        os.utime(seen, (due, due))
        tick("failure")
        self.assertTrue(trigger.exists())

    def test_an_older_green_that_was_not_applied_keeps_the_alert(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        before = self.alert_path("ci.yml").read_text()
        self.age_marker()
        update = _mod.fleet_master_ci.TrackerUpdate(900, False, stale=True)
        self.tick({"ci.yml": _done(_run_json("success"))}, tracker_result=update)
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)

    def test_an_older_red_does_not_restore_a_cleared_alert(self):
        stale = _mod.fleet_master_ci.TrackerUpdate(900, False, stale=True)
        self.tick({"ci.yml": _done(_run_json("failure"))}, tracker_result=stale)
        self.assertFalse(self.alert_path("ci.yml").exists())

    def test_a_still_red_workflow_logs_once_and_a_new_red_sha_logs_again(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        self.age_marker()
        self.tick({"ci.yml": _done(_run_json("failure"))})
        self.assertEqual(sum("is RED" in m for m in self.logs), 1, self.logs)
        self.age_marker()
        self.tick({"ci.yml": _done(_run_json("failure", sha="f" * 40))})
        self.assertEqual(sum("is RED" in m for m in self.logs), 2, self.logs)
        self.assertIn("f" * 40, self.alert_path("ci.yml").read_text())

    def test_in_flight_and_inconclusive_runs_leave_a_red_alert_standing(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        before = self.alert_path("ci.yml").read_text()
        for conclusion in ("", "cancelled", "skipped", "neutral", "action_required"):
            with self.subTest(conclusion=conclusion):
                self.age_marker()
                self.tick({"ci.yml": _done(_run_json(conclusion, sha="e" * 40))})
                self.assertEqual(self.alert_path("ci.yml").read_text(), before)

    def test_only_the_recovered_workflow_is_cleared(self):
        red = {"a.yml": _done(_run_json("failure")), "b.yml": _done(_run_json("failure"))}
        self.tick(red)
        self.age_marker()
        self.tick({"a.yml": _done(_run_json("success")), "b.yml": _done(_run_json("failure"))})
        self.assertFalse(self.alert_path("a.yml").exists())
        self.assertTrue(self.alert_path("b.yml").exists())

    def test_a_successful_run_with_a_skipped_job_leaves_alerts_unchanged(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        before = self.alert_path("ci.yml").read_text()
        self.age_marker()
        self.tick({"ci.yml": _done(_run_json("success")),
                   "jobs": _done('[{"jobs": [{"conclusion": "skipped"}]}]')})
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)

    def test_a_successful_run_with_a_skipped_job_writes_no_alert(self):
        self.tick({"ci.yml": _done(_run_json("success")),
                   "jobs": _done('[{"jobs": [{"conclusion": "skipped"}]}]')})
        self.assertFalse(self.alert_path("ci.yml").exists())


class TestSkippedJobWalk(_MasterCiCase):
    """Transparent runs carry no reading; the lane grades the newest master
    run behind them that does."""

    def tracker_grades(self):
        return [(c.args[3], c.args[1]["databaseId"]) for c in self.tracker.call_args_list]

    def standing_red(self):
        self.tick({"ci.yml": [_run("failure", run_id=5)]})
        before = self.alert_path("ci.yml").read_text()
        self.age_marker()
        return before

    def test_a_red_run_behind_a_skipped_job_green_is_graded_red(self):
        self.tick({"ci.yml": [_run("success", run_id=8), _run("failure", run_id=7)],
                   "jobs": {8: SKIPPED}})
        self.assertEqual(self.tracker_grades(), [("red", 7)])
        alert = self.alert_path("ci.yml").read_text()
        self.assertIn("run=7\n", alert)
        self.assertIn("url=https://example.invalid/runs/7\n", alert)

    def test_cancelled_runs_between_a_skipped_head_and_red_are_transparent(self):
        gh = self.tick({
            "ci.yml": [
                _run("success", run_id=10),
                _run("cancelled", run_id=9),
                _run("cancelled", run_id=8),
                _run("failure", run_id=7),
            ],
            "jobs": {10: SKIPPED},
        })
        self.assertEqual(self.tracker_grades(), [("red", 7)])
        self.assertIn("run=7\n", self.alert_path("ci.yml").read_text())
        api_run_ids = [
            int(args[-1].split("/actions/runs/")[1].split("/")[0])
            for args in gh.calls if args[0] == "api"
        ]
        self.assertEqual(api_run_ids, [10, 7])

    def test_cancelled_runs_never_clear_a_standing_alert(self):
        before = self.standing_red()
        gh = self.tick({"ci.yml": [
            _run("cancelled", run_id=9),
            _run("cancelled", run_id=8),
        ]})
        self.assertEqual(self.tracker_grades(), [])
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)
        self.assertFalse(any(args[0] == "api" for args in gh.calls))

    def test_a_standing_red_alert_behind_a_skipped_job_green_is_kept(self):
        self.standing_red()
        self.tick({"ci.yml": [_run("success", run_id=8), _run("failure", run_id=7)],
                   "jobs": {8: SKIPPED}})
        self.assertEqual(self.tracker_grades(), [("red", 7)])
        self.assertIn("run=7\n", self.alert_path("ci.yml").read_text())

    def test_a_green_run_behind_a_skipped_job_green_clears_the_alert(self):
        self.standing_red()
        self.tick({"ci.yml": [_run("success", run_id=8), _run("success", run_id=7)],
                   "jobs": {8: SKIPPED, 7: RAN}})
        self.assertEqual(self.tracker_grades(), [("green", 7)])
        self.assertFalse(self.alert_path("ci.yml").exists())

    def test_a_lone_skipped_job_green_changes_nothing(self):
        before = self.standing_red()
        self.tick({"ci.yml": [_run("success", run_id=8)], "jobs": {8: SKIPPED}})
        self.assertEqual(self.tracker_grades(), [])
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)
        self.assertTrue(self.marker().exists())

    def test_an_in_flight_run_ends_the_walk_before_an_older_red(self):
        gh = self.tick({"ci.yml": [_run("success", run_id=9), _run("", run_id=8),
                                   _run("failure", run_id=7)],
                        "jobs": {9: SKIPPED}})
        self.assertEqual(self.tracker_grades(), [])
        self.assertFalse(self.alert_path("ci.yml").exists())
        self.assertEqual(sum(args[0] == "api" for args in gh.calls), 1)
        self.assertTrue(self.marker().exists())

    def test_the_walk_stops_at_one_page(self):
        runs = [_run("success", run_id=100 + i) for i in range(_mod.MASTER_CI_WALK_LIMIT)]
        gh = self.tick({"ci.yml": [*runs, _run("failure", run_id=7)], "jobs": SKIPPED})
        self.assertEqual(self.tracker_grades(), [])
        self.assertFalse(self.alert_path("ci.yml").exists())
        self.assertEqual(sum(args[0] == "api" for args in gh.calls),
                         _mod.MASTER_CI_WALK_LIMIT)
        self.assertTrue(self.marker().exists())

    def test_a_jobs_miss_mid_walk_writes_and_clears_nothing(self):
        before = self.standing_red()
        self.marker().unlink()
        self.tick({"ci.yml": [_run("success", run_id=8), _run("success", run_id=7)],
                   "jobs": {8: SKIPPED, 7: _done("", returncode=1, stderr="HTTP 502")}})
        self.assertEqual(self.tracker_grades(), [])
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)
        self.assertFalse(self.marker().exists())


class TestFetchMiss(_MasterCiCase):

    MISSES = {
        "non-zero exit": _done("", returncode=1, stderr="HTTP 403"),
        "bad json": _done("not json"),
        "wrong shape": _done('{"conclusion": "failure"}'),
        "transport error": OSError("gh not found"),
        "timeout": subprocess.TimeoutExpired("gh", 30),
    }

    def test_a_miss_writes_no_alert_and_leaves_the_deadline_unwritten(self):
        for label, reply in self.MISSES.items():
            with self.subTest(miss=label):
                self.tick({"ci.yml": reply})
                self.assertFalse(self.alert_path("ci.yml").exists())
                self.assertFalse(self.marker().exists())

    def test_a_miss_never_clears_a_standing_red_alert(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        before = self.alert_path("ci.yml").read_text()
        for label, reply in self.MISSES.items():
            with self.subTest(miss=label):
                self.age_marker()
                self.tick({"ci.yml": reply})
                self.assertEqual(self.alert_path("ci.yml").read_text(), before)

    def test_a_jobs_miss_leaves_alerts_and_the_deadline_marker_unchanged(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        before = self.alert_path("ci.yml").read_text()
        self.age_marker()
        self.marker().unlink()
        self.tick({"ci.yml": _done(_run_json("success")),
                   "jobs": _done("", returncode=1, stderr="HTTP 403")})
        self.assertEqual(self.alert_path("ci.yml").read_text(), before)
        self.assertFalse(self.marker().exists())

    def test_a_persistent_miss_escalates_to_the_spawn_alert_and_a_read_clears_it(self):
        miss = {"ci.yml": _done("", returncode=1, stderr="HTTP 403")}
        for _ in range(_mod.SPAWN_FAIL_ESCALATE_N - 1):
            self.tick(miss)
        self.assertIsNone(self.spawn_alert())
        self.tick(miss)
        self.assertIn("lane=master-ci", self.spawn_alert())
        self.tick({"ci.yml": _done(_run_json("success"))})
        self.assertIsNone(self.spawn_alert())

    def test_an_empty_result_is_a_quiet_skip_not_a_miss(self):
        for _ in range(_mod.SPAWN_FAIL_ESCALATE_N + 1):
            self.tick({"pr-only.yml": _done("[]")})
            self.age_marker()
        self.assertIsNone(self.spawn_alert())
        self.assertFalse(self.alert_path("pr-only.yml").exists())

    def test_no_workflow_files_is_a_miss(self):
        gh = _FakeGh({})
        self._tick(self.tmp.name, [], degraded=False, spawns=[], logs=self.logs,
                   master_ci=(gh, []))
        self.assertEqual(gh.calls, [])
        self.assertFalse(self.marker().exists())
        self.assertTrue(any("no workflow files" in m for m in self.logs), self.logs)

    def test_the_first_miss_breaks_the_pass_after_earlier_workflows_were_read(self):
        gh = self.tick({"a.yml": _done(_run_json("failure")),
                        "b.yml": _done("", returncode=1),
                        "c.yml": _done(_run_json("failure"))})
        self.assertTrue(self.alert_path("a.yml").exists())
        self.assertFalse(self.alert_path("c.yml").exists())
        self.assertEqual(len(gh.calls), 3)
        self.assertFalse(self.marker().exists())


class TestDeadlineMarker(_MasterCiCase):
    """One case per arm that can leave the workflow loop early."""

    def test_marker_written_after_the_success_arm(self):
        self.tick({"ci.yml": _done(_run_json("failure"))})
        self.assertTrue(self.marker().exists())

    def test_marker_written_after_the_empty_result_continue(self):
        self.tick({"pr-only.yml": _done("[]")})
        self.assertTrue(self.marker().exists())

    def test_marker_written_after_the_inconclusive_continue(self):
        self.tick({"ci.yml": _done(_run_json(""))})
        self.assertTrue(self.marker().exists())

    def test_continues_do_not_skip_the_workflows_after_them(self):
        gh = self.tick({"a.yml": _done("[]"), "b.yml": _done(_run_json("")),
                        "c.yml": _done(_run_json("failure"))})
        self.assertEqual(len(gh.calls), 4)
        self.assertTrue(self.alert_path("c.yml").exists())
        self.assertTrue(self.marker().exists())

    def test_closed_tracker_dedup_preserves_alert_and_continues_the_pass(self):
        alert = self.alert_path("a.yml")
        alert.parent.mkdir(exist_ok=True)
        alert.write_text("standing alert\n")
        gh = self.tick({"a.yml": _done(_run_json("failure")),
                        "b.yml": _done(_run_json("failure"))},
                       tracker_result=[None, 900])
        self.assertEqual(len(gh.calls), 4)
        self.assertEqual(alert.read_text(), "standing alert\n")
        self.assertTrue(self.alert_path("b.yml").exists())
        self.assertTrue(self.marker().exists())

    def test_a_tick_inside_the_interval_does_not_call_gh(self):
        self.tick({"ci.yml": _done(_run_json("success"))})
        gh = self.tick({"ci.yml": _done(_run_json("failure"))})
        self.assertEqual(gh.calls, [])
        self.assertFalse(self.alert_path("ci.yml").exists())

    def test_an_aged_marker_makes_the_lane_due_again(self):
        self.tick({"ci.yml": _done(_run_json("success"))})
        self.age_marker()
        gh = self.tick({"ci.yml": _done(_run_json("failure"))})
        self.assertEqual(len(gh.calls), 2)

    def test_the_interval_env_var_overrides_the_default(self):
        self.assertEqual(_mod._master_ci_interval_seconds(), 900)
        for value, expected in (("60", 60), ("0", 0), ("-5", 900), ("soon", 900), ("", 900)):
            with self.subTest(value=value), patch.dict(
                    "os.environ", {"FLEET_MASTER_CI_INTERVAL_SECS": value}):
                self.assertEqual(_mod._master_ci_interval_seconds(), expected)

    def test_a_follower_never_polls(self):
        gh = self.tick({"ci.yml": _done(_run_json("failure"))}, served=True)
        self.assertEqual(gh.calls, [])
        self.assertFalse(self.marker().exists())


class TestOrphanAlerts(_MasterCiCase):

    def _stale(self):
        stale = self.alert_path("gone.yml")
        stale.parent.mkdir(exist_ok=True)
        stale.write_text("master CI red: gone.yml\n")
        return stale

    def test_a_complete_pass_removes_the_alert_of_a_deleted_workflow(self):
        stale = self._stale()
        self.tick({"ci.yml": _done(_run_json("success"))})
        self.assertFalse(stale.exists())

    def test_a_pass_that_missed_keeps_every_alert(self):
        stale = self._stale()
        self.tick({"ci.yml": _done("", returncode=1)})
        self.assertTrue(stale.exists())


class TestGradedPopulation(_MasterCiCase):
    """Only a workflow something on master starts is graded: one that lost its
    push trigger would otherwise hold its last push run, red or green, for good."""

    OFF_MASTER = {
        "pr.yml": "on:\n  pull_request:\n  workflow_call:\n  workflow_dispatch:\n",
        "target.yml": "on: [pull_request_target, workflow_dispatch]\n",
    }
    ON_MASTER = {
        "both.yml": "on:\n  push:\n    branches: [master]\n  pull_request:\n",
        "chained.yml": "on:\n  workflow_run:\n    workflows: [CI]\n",
        "nightly.yml": "on:\n  schedule:\n    - cron: '0 0 * * *'\n",
        "unreadable.yml": "name: no triggers here\n",
    }

    def workflows(self):
        root = Path(self.tmp.name) / "engine"
        directory = root / ".github" / "workflows"
        directory.mkdir(parents=True)
        for name, text in {**self.OFF_MASTER, **self.ON_MASTER}.items():
            (directory / name).write_text(text)
        with patch.object(_mod, "ENGINE", root):
            return _mod._master_ci_workflows()

    def test_only_workflows_master_starts_are_graded_and_the_rest_lose_their_alert(self):
        workflows = self.workflows()
        self.assertEqual(workflows, sorted(self.ON_MASTER))
        standing = self.alert_path("pr.yml")
        standing.parent.mkdir(exist_ok=True)
        standing.write_text("master CI red: pr.yml\n")
        gh = self.tick({name: _done(_run_json("failure"))
                        for name in (*self.ON_MASTER, *self.OFF_MASTER)}, workflows=workflows)
        self.assertFalse(standing.exists())
        self.assertEqual([args[args.index("--workflow") + 1] for args in gh.calls
                          if args[0] == "run"], sorted(self.ON_MASTER))
        for name in self.ON_MASTER:
            self.assertTrue(self.alert_path(name).exists(), name)


class TestAlertTransitionSchedulesReconcile(_MasterCiCase):
    """Reconcile R12 removes `fleet:checks-red` from a PR whose only failure
    goes red on master, and adds it when master goes green again. Neither
    transition touches the PR, so the alert this lane raises or clears has to
    move the real queue-manager hash on the same tick."""

    def tick_with_pr(self, conclusion, labels=("fleet:approved",)):
        pr = {"number": 7, "labels": sorted(labels), "checks": "red",
              "headRefOid": "a" * 40, "baseRefName": "master"}
        spawns = []
        with patch.object(_mod.fleet_master_ci, "upsert_tracker", return_value=900):
            self._tick(self.tmp.name, [], degraded=False, spawns=spawns, logs=self.logs,
                       master_ci=(_FakeGh({"ci.yml": _done(_run_json(conclusion))}), ["ci.yml"]),
                       repos={"engine": {"prs": [pr]}},
                       projectors={"queue-manager": _mod.project_queue_manager})
        return sum(1 for argv in spawns if "reconcile" in argv)

    def test_raising_and_clearing_an_alert_each_spawn_reconcile_once(self):
        self.assertEqual(self.tick_with_pr("success"), 1, "first projection")
        self.age_marker()
        self.assertEqual(self.tick_with_pr("success"), 0, "control: no transition, no spawn")
        self.age_marker()
        self.assertEqual(self.tick_with_pr("failure"), 1, "the alert raised")
        self.assertTrue(self.alert_path("ci.yml").exists())
        self.age_marker()
        self.assertEqual(self.tick_with_pr("failure"), 0, "a standing alert is no edge")
        self.age_marker()
        self.assertEqual(self.tick_with_pr("success"), 1, "the alert cleared")

    def test_no_approved_red_head_makes_an_alert_no_edge(self):
        self.assertEqual(self.tick_with_pr("success", labels=("human:re-review",)), 1)
        self.age_marker()
        self.assertEqual(self.tick_with_pr("failure", labels=("human:re-review",)), 0)


if __name__ == "__main__":
    unittest.main()
