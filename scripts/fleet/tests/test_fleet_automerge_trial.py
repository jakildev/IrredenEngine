"""fleet-automerge's trial merge: what the trial of a pull request on master's
tip must show before its merge request.

Runs on test_fleet_automerge's fixture.
"""

import contextlib
import io
import itertools
import json
import os
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path
from shutil import rmtree, which
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_fleet_automerge import (  # noqa: E402
    ASYNC_PUT,
    FRESHNESS_ALERT,
    GREEN,
    HEAD_A,
    HEAD_B,
    KEY,
    MASTER_TIP,
    REAL_TRIAL_RUNNER,
    SLUG,
    SUITE_YML,
    WRAP,
    AutomergeCase,
    eligible_pr,
    fleet_github,
    lane,
    run_stub,
    workflow_file,
)


class TrialMergeGate(AutomergeCase):
    TIP_PASSES = {"test_probe.py": "pass"}

    def trial(self, verdict, **fields):
        self.trial_fixture.write_text(
            json.dumps({"default": {"verdict": verdict, "tree": "7" * 40, **fields},
                        "suites": {MASTER_TIP: self.TIP_PASSES}}),
            encoding="utf-8",
        )

    def assert_change_during_trial_refuses(self, change, message):
        original = lane.trial_gate
        changed = False

        def trial_then_change(*args, **kwargs):
            nonlocal changed
            result = original(*args, **kwargs)
            if not changed and kwargs.get("take"):
                change()
                changed = True
            return result

        with mock.patch.object(lane, "trial_gate", trial_then_change):
            result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(message, result.stderr)
        self.assertEqual(self.state().get("merges", 0), 0)

    def test_hold_added_during_trial_refuses_merge(self):
        def add_hold():
            state = self.state()
            state["pulls"]["10"]["labels"].append("human:hold")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(add_hold, "blocked by label human:hold")

    def test_needs_fix_replacing_approval_during_trial_refuses_merge(self):
        def request_fix():
            state = self.state()
            labels = state["pulls"]["10"]["labels"]
            labels.remove("fleet:approved")
            labels.append("fleet:needs-fix")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(request_fix, "missing fleet:approved")

    def test_kill_switch_set_during_trial_refuses_merge(self):
        def set_kill_switch():
            (self.home / ".fleet" / "automerge.off").touch()

        self.assert_change_during_trial_refuses(
            set_kill_switch, "kill switch set"
        )

    def test_master_red_opened_during_trial_refuses_merge(self):
        def open_tracker():
            state = self.state()
            state["master_red"] = [900]
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(open_tracker, "master is red (#900)")

    def test_a_head_that_moves_during_the_trial_is_the_logged_reason(self):
        reviewed = eligible_pr(10, HEAD_B)["reviews"]
        for name, reviews in (("reviewed", reviewed), ("not reviewed", [])):
            def move_head(reviews=reviews):
                state = self.state()
                state["pulls"]["10"].update(head=HEAD_B, reviews=reviews)
                self.state_file.write_text(json.dumps(state), encoding="utf-8")

            with self.subTest(name):
                self.set_state({"10": eligible_pr(10, HEAD_A)})
                self.assert_change_during_trial_refuses(
                    move_head,
                    "PR #10: refused at the merge request: the head moved from "
                    f"{HEAD_A[:9]} to {HEAD_B[:9]}")

    STATUS_REFUSAL = "Resource not accessible by integration (HTTP 403)"

    def refuse_status(self, text):
        state = self.state()
        state["status_fail"] = text
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def test_a_refused_status_write_alerts_once_and_merges_nothing(self):
        alerts = self.home / ".fleet" / "alerts"
        alert = alerts / "trial-merge-status-unread-jakildev_IrredenEngine"
        red = {"suites": ["test_probe.py"], "failed_suites": ["test_probe.py"],
               "collision_commit": "6" * 40}
        for verdict, fields in (("green", {"suites": ["test_probe.py"]}), ("red", red)):
            with self.subTest(verdict):
                self.set_state({"10": eligible_pr(10, HEAD_A)})
                self.trial(verdict, **fields)
                self.refuse_status(self.STATUS_REFUSAL)
                self.gh_log.write_text("")
                logs = []
                for run in range(1, 6):
                    logs.append(self.run_in_process("--auto", "--repo", SLUG).stderr)
                    self.assertEqual(alert.exists(), run >= 3, logs[-1])
                self.assertEqual([p.name for p in alerts.iterdir()], [alert.name])
                self.assertIn(
                    f"error=trial-merge status write refused: POST repos/{SLUG}/statuses/"
                    f"{HEAD_A}: stub gh: {self.STATUS_REFUSAL}\n",
                    alert.read_text(encoding="utf-8"))
                self.assertEqual([str(alert) in text for text in logs],
                                 [False, False, True, False, False])
                self.assertEqual(self.state().get("merges", 0), 0)
                self.assertEqual(self.gh_calls("pr merge"), [])

                self.refuse_status("")
                self.run_in_process("--auto", "--repo", SLUG)
                self.assertFalse(alert.exists())
                self.assertEqual(len(self.state()["statuses"]), 1)
                self.assertEqual(self.state().get("merges", 0), int(verdict == "green"))

    def test_a_status_write_between_two_refusals_restarts_the_count(self):
        alert = (self.home / ".fleet" / "alerts"
                 / "trial-merge-status-unread-jakildev_IrredenEngine")
        refusals = (self.STATUS_REFUSAL, self.STATUS_REFUSAL, "", self.STATUS_REFUSAL)
        for run, refusal in enumerate(refusals):
            self.set_state({"10": eligible_pr(10, HEAD_A)})
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            self.refuse_status(refusal)
            self.run_in_process("--auto", "--repo", SLUG)
            self.assertFalse(alert.exists())

    def real_lane(self, kind="head-alone"):
        """One candidate, tried for real: the head of a `kind` of pair, by
        default one that is red on its own merge base. Returns a function that
        runs the lane and gives its log and the number of suite runs it made."""
        repo, head, tip, _collision = self.real_trial_pair(kind)
        self.set_state({"10": eligible_pr(10, head)}, master_tip=tip)
        runs = self.dir / "suite-runs"
        self.env.update(FLEET_ENGINE_ROOT=str(repo), REAL_TRIAL_RUNS=str(runs))
        del self.env["FLEET_TRIAL_MERGE_FIXTURE"]

        def auto():
            runs.write_text("", encoding="utf-8")
            result = self.run_in_process("--auto", "--repo", SLUG)
            self.assertEqual(result.returncode, 0, result.stderr)
            return result.stderr, len(runs.read_text(encoding="utf-8").splitlines())
        return auto

    ALONE = ("trial red: test_probe.sh; collision unavailable: "
             "the head fails on its merge base")

    def test_a_head_that_fails_on_its_merge_base_is_searched_once(self):
        auto = self.real_lane()
        first, suite_runs = auto()
        self.assertIn(self.ALONE, first)
        self.assertGreater(suite_runs, 0)
        for _ in range(2):
            again, suite_runs = auto()
            self.assertIn(self.ALONE, again)
            self.assertEqual(suite_runs, 0)
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["failure"])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)

    def test_a_refused_status_is_posted_later_without_a_second_search(self):
        auto = self.real_lane()
        self.refuse_status(self.STATUS_REFUSAL)
        auto()
        self.assertNotIn("statuses", self.state())
        self.refuse_status("")
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertEqual(suite_runs, 0)
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["failure"])

    def test_a_search_that_ended_in_an_error_is_tried_again(self):
        auto = self.real_lane()
        with mock.patch.object(lane.fleet_trial_merge, "find_collision",
                               side_effect=lane.fleet_trial_merge.TrialMergeError("no answer")):
            self.assertIn("collision unavailable: TrialMergeError: no answer", auto()[0])
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertGreater(suite_runs, 0)
        self.assertEqual(auto()[1], 0)

    def test_heads_that_share_a_merged_tree_are_each_searched_once(self):
        # Head 10 breaks only with master's commit; 11 and 12 carry that commit's
        # file themselves, so they fail alone and merge to the same tree.
        auto = self.real_lane("pair-one")
        repo = Path(self.env["FLEET_ENGINE_ROOT"])

        def git(*args):
            return subprocess.run(["git", *args], cwd=repo, text=True, capture_output=True,
                                  check=True).stdout.strip()

        def add_candidate(number):
            state = self.state()
            state["pulls"][str(number)] = eligible_pr(number, git("rev-parse", "HEAD"))
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        git("checkout", "master-side", "--", "subject")
        git("commit", "-m", "the same file as master")
        add_candidate(11)
        git("commit", "--allow-empty", "-m", "same tree")
        add_candidate(12)

        for run in range(3):
            log, suite_runs = auto()
            self.assertEqual(log.count("trial red: test_probe.sh; collision PR #77"), 1, log)
            self.assertEqual(log.count(self.ALONE), 2, log)
            self.assertEqual(suite_runs > 0, run == 0, suite_runs)
        self.assertEqual(len(self.state()["statuses"]), 3)
        records = (self.home / ".fleet" / "master-reading").glob("*/records/*.json")
        red = [path for path in records
               if "collision_searches" in path.read_text(encoding="utf-8")]
        self.assertEqual(len(red), 1, red)

    def test_a_new_tip_is_a_new_search(self):
        auto = self.real_lane()
        auto()
        repo = Path(self.env["FLEET_ENGINE_ROOT"])
        state = self.state()
        # The same files under another commit, so the merged tree stays the same.
        state["master_tip"] = subprocess.run(
            ["git", "commit-tree", f"{state['master_tip']}^{{tree}}", "-p", state["master_tip"],
             "-m", "same tree"],
            cwd=repo, text=True, capture_output=True, check=True).stdout.strip()
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertGreater(suite_runs, 0)
        self.assertEqual(auto()[1], 0)

    def test_a_held_head_takes_no_trial_and_a_new_head_gets_one(self):
        def tick(tip, head=HEAD_A, **over):
            """The lane at `tip`: the trials it took and the statuses it posted."""
            self.gh_log.write_text("")
            self.set_state({"10": eligible_pr(10, head, **over)}, master_tip=tip)
            with mock.patch.object(lane.fleet_trial_merge, "take_trial",
                                   side_effect=lane.fleet_trial_merge.take_trial) as taken:
                result = self.run_in_process("--auto", "--repo", SLUG)
            self.assertEqual(result.returncode, 0, result.stderr)
            return taken.call_count, len(self.state().get("statuses", [])), result.stderr

        refused = {"merge_fail": "GraphQL: Pull request is not mergeable (mergePullRequest)"}
        for run in range(3):
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            self.assertEqual(tick(f"{run}" * 40, **refused)[:2], (1, 1))
            self.assertEqual(len(self.gh_calls("pr merge")), 1)
        for run in range(3, 5):
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            taken, posted, log = tick(f"{run}" * 40, **refused)
            self.assertEqual((taken, posted), (0, 0))
            self.assertEqual(self.gh_calls("pr merge"), [])
            self.assertNotIn("PR #10", log)

        self.assertEqual(tick("5" * 40, head=HEAD_B)[:2], (1, 1))
        self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED")

    def real_trial_pair(self, kind):
        repo = self.dir / f"trial-{kind}"
        repo.mkdir()

        def git(*args):
            return subprocess.run(
                ["git", *args], cwd=repo, text=True, capture_output=True, check=True
            ).stdout.strip()

        def commit(message):
            git("add", "-A")
            git("commit", "-m", message)
            return git("rev-parse", "HEAD")

        git("init", "-b", "master")
        git("config", "user.name", "fleet test")
        git("config", "user.email", "fleet-test@invalid")
        tests = repo / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True)
        (tests / "run_all.sh").write_text(REAL_TRIAL_RUNNER, encoding="utf-8")
        (tests / "run_all.sh").chmod(0o755)
        (tests / "tier_fast.txt").write_text("test_probe.sh\n", encoding="utf-8")
        (tests / "test_probe.sh").write_text("", encoding="utf-8")
        (repo / "registry").write_text("", encoding="utf-8")
        base = commit("base")

        if kind == "pair-one":
            git("checkout", "-B", "master-side", base)
            (repo / "subject").write_text("present\n", encoding="utf-8")
            collision = commit("add subject")
            tip = collision
            git("checkout", "-B", "head-side", base)
            (repo / "checker").write_text("enabled\n", encoding="utf-8")
            head = commit("add checker")
        elif kind == "head-alone":
            collision = None
            git("checkout", "-B", "master-side", base)
            (repo / "unrelated").write_text("master\n", encoding="utf-8")
            tip = commit("unrelated")
            git("checkout", "-B", "head-side", base)
            (repo / "subject").write_text("present\n", encoding="utf-8")
            (repo / "checker").write_text("enabled\n", encoding="utf-8")
            head = commit("head fails alone")
        else:
            git("checkout", "-B", "cap-base", base)
            (repo / (".git" + "attributes")).write_text(
                "cap.txt merge=union\n", encoding="utf-8"
            )
            (repo / "mode-cap").write_text("enabled\n", encoding="utf-8")
            (repo / "cap.txt").write_text("x" * 11966 + "\n", encoding="utf-8")
            cap_base = commit("cap base")
            git("checkout", "-B", "master-side", cap_base)
            collision = None
            for index in range(12):
                (repo / f"step-{index}").write_text(f"{index}\n", encoding="utf-8")
                if index == 6:
                    with (repo / "cap.txt").open("a", encoding="utf-8") as handle:
                        handle.write("m" * 14 + "\n")
                current = commit(f"master step {index}")
                if index == 6:
                    collision = current
            tip = git("rev-parse", "HEAD")
            git("checkout", "-B", "head-side", cap_base)
            with (repo / "cap.txt").open("a", encoding="utf-8") as handle:
                handle.write("h" * 23 + "\n")
            head = commit("head adds 24 bytes")
        git("remote", "add", "origin", str(repo))
        return repo, head, tip, collision

    def test_green_trial_merges_and_records_tree_and_duration(self):
        self.trial("green", suites=["test_probe.py"], elapsed_seconds=2.5)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("merged=1", result.stderr)
        event = self.events("merge")[0]
        self.assertEqual(event["trial_tree"], "7" * 40)
        self.assertEqual(event["trial_duration"], 2.5)
        self.assertEqual(self.state()["statuses"][-1]["state"], "success")

    def test_red_trial_refuses_names_collision_and_comments_once(self):
        self.trial(
            "red",
            suites=["test_probe.py"],
            failed_suites=["test_probe.py"],
            collision_commit="6" * 40,
        )
        first = self.run_in_process("--auto", "--repo", SLUG)
        marker, = (self.state_dir / "trial-merge-comments").glob("*/*")
        marker.unlink()
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertTrue(marker.exists())
        self.assertIn("trial red: test_probe.py; collision PR #77", first.stderr)
        self.assertIn("trial red: test_probe.py; collision PR #77", second.stderr)
        state = self.state()
        self.assertEqual(state.get("merges", 0), 0)
        self.assertEqual(len(state["pulls"]["10"]["comments"]), 1)
        self.assertIn("First colliding pull request: #77", state["pulls"]["10"]["comments"][0])
        self.assertTrue(all(row["state"] == "failure" for row in state["statuses"]))

    def test_unread_trial_refuses_and_uses_its_own_alert(self):
        self.trial("unread", error="trial checkout failed")
        outputs = [self.run_in_process("--auto", "--repo", SLUG).stderr for _ in range(3)]
        self.assertTrue(all("trial unread: trial checkout failed" in out for out in outputs))
        alert = self.home / ".fleet" / "alerts" / "trial-merge-unread-jakildev_IrredenEngine"
        self.assertTrue(alert.is_file())
        self.assertIn("trial-merge unread", alert.read_text(encoding="utf-8"))
        master_alert = (
            self.home / ".fleet" / "alerts" / "fleet-automerge-unread-jakildev_IrredenEngine"
        )
        self.assertFalse(master_alert.exists())
        self.assertNotIn("statuses", self.state())
        self.trial("green", suites=["test_probe.py"])
        recovered = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", recovered.stderr)
        self.assertFalse(alert.exists())

    def test_unread_streak_accumulates_across_candidates(self):
        self.trial("unread", error="deadline")
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub), \
                contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            paths = lane.Paths()
            for index in range(3):
                head = ("a" if index % 2 == 0 else "b") * 40
                result, _, passed = lane.trial_gate(
                    paths, SLUG, 10, head, MASTER_TIP, take=True,
                    deadline=lane.time.monotonic() + 300,
                )
                self.assertFalse(passed)
                self.assertEqual(result["unread_count"], index + 1)
        alert = self.home / ".fleet" / "alerts" / "trial-merge-unread-jakildev_IrredenEngine"
        self.assertIn("count=3", alert.read_text(encoding="utf-8"))

    def test_dry_run_takes_no_trial_and_reports_not_taken(self):
        self.trial("red", failed_suites=["test_probe.py"], collision_commit="6" * 40)
        before = self.state_file.read_bytes()
        result = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("trial: not taken", result.stdout)
        self.assertIn("0 writes", result.stdout)
        self.assertEqual(self.state_file.read_bytes(), before)
        self.assertFalse((self.home / ".fleet" / "trial-merge").exists())

    def test_trial_status_is_not_a_rollup_gate(self):
        rollup = [
            *GREEN,
            {"__typename": "StatusContext", "context": "trial-merge", "state": "FAILURE"},
        ]
        self.assertIsNone(lane.check_block_reason(rollup))

    def test_switch_off_merges_without_a_trial(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL=off\n")
        self.trial("red", failed_suites=["test_probe.py"], collision_commit="6" * 40)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        self.assertNotIn("statuses", self.state())

    def test_master_moving_during_the_trial_refuses_the_stale_tree(self):
        state = self.state()
        state["master_tips"] = [MASTER_TIP, "8" * 40]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("trial stale: master moved", result.stderr)
        self.assertEqual(self.state().get("merges", 0), 0)
        self.assertNotIn("statuses", self.state())

    def test_collision_search_failure_still_posts_red_refusal(self):
        self.trial("red", suites=["test_probe.py"], failed_suites=["test_probe.py"])
        with mock.patch.object(
            lane.fleet_master_reading, "origin_url", return_value="fixture-origin"
        ), mock.patch.object(
            lane.fleet_master_reading, "reference_repository", return_value=None
        ), mock.patch.object(
            lane.fleet_trial_merge,
            "find_collision",
            side_effect=lane.fleet_trial_merge.TrialMergeError("flaky suite"),
        ):
            result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("collision unavailable: TrialMergeError: flaky suite", result.stderr)
        state = self.state()
        self.assertEqual(state["statuses"][-1]["state"], "failure")
        self.assertIn(
            "No colliding pull request was identified",
            state["pulls"]["10"]["comments"][0],
        )

    def test_collision_pr_lookup_failure_still_posts_red_refusal(self):
        self.trial(
            "red",
            suites=["test_probe.py"],
            failed_suites=["test_probe.py"],
            collision_commit="6" * 40,
        )
        state = self.state()
        state["collision_pr"] = None
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("collision unavailable", result.stderr)
        state = self.state()
        self.assertEqual(state["statuses"][-1]["state"], "failure")
        self.assertIn(
            "No colliding pull request was identified",
            state["pulls"]["10"]["comments"][0],
        )

    def test_each_candidate_reads_the_current_master_tip(self):
        first_tip = "e" * 40
        second_tip = "f" * 40
        self.trial_fixture.write_text(
            json.dumps(
                {
                    f"{HEAD_A}:{first_tip}": {
                        "verdict": "red",
                        "tree": "6" * 40,
                        "failed_suites": ["test_probe.py"],
                        "collision_commit": "5" * 40,
                    },
                    f"{HEAD_B}:{second_tip}": {
                        "verdict": "green",
                        "tree": "7" * 40,
                        "suites": ["test_probe.py"],
                    },
                    "suites": {first_tip: self.TIP_PASSES},
                }
            ),
            encoding="utf-8",
        )
        self.set_state(
            {"10": eligible_pr(10, HEAD_A), "11": eligible_pr(11, HEAD_B)},
            master_tips=[first_tip, first_tip, second_tip, second_tip],
        )

        result = self.run_in_process("--auto", "--repo", SLUG)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PR #10: refused: trial red", result.stderr)
        self.assertIn("merged=1", result.stderr)
        self.assertEqual(self.events("merge")[0]["pr"], 11)

    def test_real_collision_search_names_each_master_side_pull_request(self):
        for index, kind in enumerate(("pair-one", "pair-two"), start=77):
            with self.subTest(kind=kind):
                repo, head, tip, collision = self.real_trial_pair(kind)
                self.set_state(
                    {"10": eligible_pr(10, head)},
                    master_tip=tip,
                    collision_prs={collision: index},
                )
                env = dict(self.env, FLEET_ENGINE_ROOT=str(repo))
                env.pop("FLEET_TRIAL_MERGE_FIXTURE")
                out, err = io.StringIO(), io.StringIO()
                with mock.patch.dict(os.environ, env, clear=True), \
                        mock.patch.object(fleet_github, "run", run_stub), \
                        contextlib.redirect_stdout(out), \
                        contextlib.redirect_stderr(err):
                    rc = lane.main(["--auto", "--repo", SLUG])
                self.assertEqual(rc, 0, err.getvalue())
                self.assertIn(f"collision PR #{index}", err.getvalue())
                state = self.state()
                self.assertIn(
                    f"First colliding pull request: #{index}",
                    state["pulls"]["10"]["comments"][0],
                )

    # --- a green suite run from before master moved a shared path -------------

    SESSION = "scripts/fleet/tests/test_dispatch_wrap_session.sh"

    def lease_pair(self, head_files=None):
        """The lease-id change on master, and a head from before it whose new
        case stands in a lock tool that takes only the older form. Each side
        passes alone; the fast tier does not run the session suite."""
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")
        repo = self.lease_repo = self.dir / f"lease-{len(list(self.dir.glob('lease-*')))}"
        (repo / "scripts" / "fleet" / "tests").mkdir(parents=True)

        def lease_git(*args):
            return subprocess.run(["git", *args], cwd=repo, text=True, capture_output=True,
                                  check=True).stdout.strip()

        def commit(message, files):
            for name, text in files.items():
                (repo / name).parent.mkdir(parents=True, exist_ok=True)
                (repo / name).write_text(text, encoding="utf-8")
            lease_git("add", "-A")
            lease_git("commit", "--allow-empty", "-m", message)
            return lease_git("rev-parse", "HEAD")

        self.lease_git, self.lease_commit = lease_git, commit
        wrap = "#!/usr/bin/env bash\n\n\n\n\n\"$LOCK\" create{}\n\n\n\n\nexit 0{}\n"
        suite = ("stand_in={}\n\n\n\n\nset -e\nLOCK=$(mktemp)\n"
                 "printf '%s\\n' \"$stand_in\" > \"$LOCK\"\nchmod +x \"$LOCK\"\n\n\n\n\n"
                 "LOCK=$LOCK bash -e scripts/fleet/fleet-dispatch-wrap{}\n")
        lease_git("init", "-b", "master")
        lease_git("config", "user.name", "fleet test")
        lease_git("config", "user.email", "fleet-test@invalid")
        lease_git("config", "commit.gpgsign", "false")
        self.lease_base = commit("base", {
            "scripts/fleet/tests/run_all.sh": REAL_TRIAL_RUNNER,
            "scripts/fleet/tests/tier_fast.txt": "test_probe.sh\n",
            "scripts/fleet/tests/test_probe.sh": "",
            WRAP: wrap.format("", ""), self.SESSION: suite.format("'exit 0'", "")})
        self.lease_id = commit("fleet: create leases with --print-id (#6793)", {
            WRAP: wrap.format(" --print-id", ""),
            self.SESSION: suite.format("'exit 0'", " # lease ids")})
        self.lease_tip = commit("docs: elsewhere (#6794)", {"docs/agents/other.md": "x\n"})
        lease_git("checkout", "-b", "head-side", self.lease_base)
        self.lease_head = commit("the head's change", head_files or {
            WRAP: wrap.format("", " # the head's"),
            self.SESSION: suite.format("'[ $# = 1 ]'", "")})
        lease_git("remote", "add", "origin", str(repo))
        lease_git("checkout", "master")
        self.env["FLEET_ENGINE_ROOT"] = str(repo)
        self.env.pop("FLEET_TRIAL_MERGE_FIXTURE", None)
        return head_files or {WRAP: "", self.SESSION: ""}

    def lease_run(self, base=None, id_=800, sha=None, **over):
        return {"id": id_, "sha": sha or self.lease_head, "base": base or self.lease_base,
                "conclusion": "success", **over}

    def lease_state(self, *runs, files=(WRAP, SESSION), head=None, tip=None, extra=None, **over):
        self.gh_log.write_text("")
        self.set_state(
            {"10": eligible_pr(10, head or self.lease_head, files=list(files), **over)},
            **{"master_tip": tip or self.lease_tip, "suite_runs": list(runs),
               "workflow_files": [workflow_file("fleet-tests.yml", SUITE_YML)],
               **(extra or {})})

    def lease_auto(self, merged=0):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.state().get("merges", 0), merged, result.stderr)
        if not merged:
            self.assertEqual(self.gh_calls("pr merge"), [])
            self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        return result.stderr

    def lease_holds(self):
        root = self.state_dir / "suite-freshness"
        return [json.loads(path.read_text(encoding="utf-8"))
                for path in sorted(root.glob("*.hold.json"))]

    def freshness_alert(self):
        path = self.home / ".fleet" / "alerts" / FRESHNESS_ALERT
        return path.read_text(encoding="utf-8") if path.exists() else ""

    def session_suite_passes(self, *commits):
        """The session suite on the last commit, merged onto the first."""
        tree = self.lease_git("merge-tree", "--write-tree", *commits).splitlines()[0]
        with tempfile.TemporaryDirectory(dir=self.dir) as out:
            archive = subprocess.run(["git", "archive", tree], cwd=self.lease_repo,
                                     capture_output=True, check=True).stdout
            subprocess.run(["tar", "-xf", "-", "-C", out], input=archive, check=True)
            return subprocess.run([which("bash") or "bash", self.SESSION], cwd=out,
                                  capture_output=True, check=False).returncode == 0

    def test_the_lease_id_pair_waits_for_a_run_on_the_combination(self):
        self.lease_pair()
        self.assertTrue(self.session_suite_passes(self.lease_base, self.lease_head))
        self.assertFalse(self.session_suite_passes(self.lease_tip, self.lease_head))
        passed = {"verdict": "green", "suites": ["test_probe.sh"], "failed_suites": [],
                  "passed_suites": ["test_probe.sh"], "elapsed_seconds": 1.0}
        fleet = self.home / ".fleet"
        tree = self.lease_git("merge-tree", "--write-tree", self.lease_tip, self.lease_head)
        lane.fleet_master_reading.write_tree_record(fleet, SLUG, {**passed, "tree": tree})
        lane.fleet_trial_merge._write_trial_index(
            fleet, SLUG, self.lease_head, self.lease_tip, tree)
        self.lease_state(self.lease_run())
        for _ in range(2):
            err = self.lease_auto()
            self.assertIn(f"{WRAP}, {self.SESSION}: changed by #6793 "
                          f"({self.lease_id[:9]}); waiting for a refresh by fleet-rebase", err)
            self.assertNotIn("6794", err)
        (hold,) = self.lease_holds()
        self.assertEqual((hold["pr"], hold["head"], hold["refresh"], hold["owner"]),
                         (10, self.lease_head, True, ""))
        self.assertEqual(self.freshness_alert(), "")
        self.assertNotIn("statuses", self.state())

        # The refreshed head: its run on the combination is pending, then red.
        self.lease_git("checkout", "head-side")
        self.lease_git("rebase", "-X", "theirs", self.lease_tip)
        refreshed = self.lease_git("rev-parse", "HEAD")
        check = {**GREEN[0], "name": "fleet-tests"}
        for conclusion, status in ((None, "IN_PROGRESS"), ("FAILURE", "COMPLETED")):
            run = self.lease_run(self.lease_tip, 801, refreshed,
                                 conclusion=conclusion and conclusion.lower(), failed=None)
            self.lease_state(run, head=refreshed, rollup=[
                *GREEN, {**check, "status": status, "conclusion": conclusion}])
            self.assertIn("PR #10: refused: check fleet-tests is " + status, self.lease_auto())
            self.assertEqual(len(self.lease_holds()), 1)

        # The author's fix, green on a base that holds the lease change.
        fixed = self.lease_commit("take the new form", {
            self.SESSION: (self.lease_repo / self.SESSION).read_text().replace(
                "[ $# = 1 ]", "true")})
        self.assertTrue(self.session_suite_passes(self.lease_tip, fixed))
        self.lease_state(self.lease_run(self.lease_tip, 802, fixed), head=fixed)
        self.lease_auto(merged=1)
        self.assertEqual(self.lease_holds(), [])

    def test_an_unshared_or_already_tested_change_merges_as_before(self):
        cases = (("nothing shared", {"docs/agents/mine.md": "y\n"}, None),
                 ("already in the tested base", None, "lease_id"),
                 ("no covered path", {"engine/fixture.txt": "y\n"}, None))
        for name, head_files, base in cases:
            with self.subTest(name):
                files = self.lease_pair(head_files)
                run = self.lease_run(getattr(self, base) if base else None)
                self.lease_state(run, files=files)
                runs = self.dir / "suite-runs"
                runs.write_text("")
                self.env["REAL_TRIAL_RUNS"] = str(runs)
                self.lease_auto(merged=1)
                self.assertEqual(len(runs.read_text().splitlines()), 1)
                self.assertEqual(self.lease_holds(), [])

    def test_the_detector_is_the_pinned_tips_own(self):
        """Master starts to cover a file and edits it, after the lane first
        read the workflow files: in this run, or for an earlier candidate."""
        note = "notes/shared.txt"
        self.lease_pair()
        body = "one\n\n\n\n\n\ntwo{}\n"
        base = self.lease_commit("add the notes", {note: body.format("")})
        self.lease_git("checkout", "-b", "notes-side")
        self.lease_head = self.lease_commit("the head's", {note: "head " + body.format("")})
        self.lease_git("checkout", "master")
        covering = self.lease_commit("cover the notes (#6795)", {note: body.format(" more")})
        old = [workflow_file("fleet-tests.yml", SUITE_YML)]
        new = [workflow_file("fleet-tests.yml", SUITE_YML + "              - 'notes/**'\n")]

        def state(tips, stack, **extra):
            self.lease_state(self.lease_run(base), files=[note], stack=stack, extra={
                "workflow_files": old, "workflow_files_at": {covering: new},
                "master_tips": tips, **extra})

        held = f"{note}: changed by #6795 ({covering[:9]});"
        for stack in (False, True):
            with self.subTest("the first candidate", stack=stack):
                state([covering], stack)
                self.assertIn(held, self.lease_auto())
            with self.subTest("a later candidate", stack=stack):
                state([base, covering], stack)
                pulls = self.state()
                pulls["pulls"]["9"] = eligible_pr(9, HEAD_B, files=["scripts/fleet/fleet-mine"])
                pulls["suite_runs"].append(
                    self.lease_run(base, 801, HEAD_B, conclusion="failure"))
                self.state_file.write_text(json.dumps(pulls), encoding="utf-8")
                err = self.lease_auto()
                self.assertIn("PR #9: refused: head bbbbbbbbb: the newest suite run 801", err)
                self.assertIn(held, err)
            with self.subTest("a tip that does not cover it, and no hold", stack=stack):
                lane.freshness.Records(self.state_dir, SLUG).forget(10)
                state([covering], stack, workflow_files_at={})
                self.lease_auto(merged=1)

    def test_a_change_of_coverage_does_not_end_a_hold(self):
        """The suite workflow drops the shared path after the hold: only a run
        that tested the change ends it, and the lane merges in that same run."""
        dropped = SUITE_YML.replace("              - 'scripts/**'\n", "")
        shared = "scripts/mine.sh"
        for name, files in (("no covered path is left", [shared]),
                            ("another covered path is left", ["docs/agents/mine.md", shared])):
            with self.subTest(name):
                self.lease_pair({path: "y\n" for path in files})
                moved = self.lease_commit("move it (#6796)", {shared: "\n"})
                tip = self.lease_commit("cover less (#6797)", {"docs/agents/less.md": "x\n"})
                self.lease_state(self.lease_run(), files=files, tip=moved)
                self.assertIn(f"{shared}: changed by #6796", self.lease_auto())
                less = {"workflow_files": [workflow_file("fleet-tests.yml", dropped)]}
                for _ in range(2):
                    self.lease_state(self.lease_run(), files=files, tip=tip, extra=less)
                    self.assertIn(f"{shared}: changed by #6796", self.lease_auto())
                    (hold,) = self.lease_holds()
                    self.assertEqual((hold["refresh"], hold["tip"]), (True, tip))
                self.lease_git("checkout", "head-side")
                self.lease_git("rebase", "-X", "theirs", tip)
                refreshed = self.lease_git("rev-parse", "HEAD")
                self.lease_state(self.lease_run(tip, 801, refreshed), head=refreshed,
                                 files=files, tip=tip, extra=less)
                self.lease_auto(merged=1)
                self.assertEqual(self.lease_holds(), [])

    def test_a_hold_answered_by_one_run_is_not_answered_by_another(self):
        """The workflow drops the held path, a run on the refreshed head answers
        the hold, and a newer green run from before the held change shows up at
        the last look. It stops that request and is compared in the next run."""
        dropped = SUITE_YML.replace("              - 'scripts/**'\n", "")
        shared = "scripts/mine.sh"
        self.lease_pair({shared: "y\n"})
        moved = self.lease_commit("move it (#6796)", {shared: "\n"})
        tip = self.lease_commit("cover less (#6797)", {"docs/agents/less.md": "x\n"})
        less = {"workflow_files": [workflow_file("fleet-tests.yml", dropped)]}
        records = lane.freshness.Records(self.state_dir, SLUG)
        old_head = self.lease_head
        self.lease_git("checkout", "head-side")
        self.lease_git("rebase", "-X", "theirs", tip)
        refreshed = self.lease_git("rev-parse", "HEAD")
        later = {"id_": 805, "sha": refreshed, "created_at": "2026-10-20T10:00:00Z"}
        answering = self.lease_run(tip, 801, refreshed)
        held = f"{shared}: changed by #6796 ({moved[:9]})"
        cases = (("no other run", [answering], True, True),
                 ("one from before the change", [answering, self.lease_run(**later)],
                  False, False),
                 ("one that tested the change", [answering, self.lease_run(tip, **later)],
                  False, True),
                 ("a rerun", [{**answering, "attempt": 2}], False, True))
        for stack, (name, runs, merges, next_merges) in itertools.product((False, True), cases):
            with self.subTest(name, stack=stack):
                records.forget(10)
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                rmtree(self.state_dir / "trial-merge-status", ignore_errors=True)
                self.lease_state(self.lease_run(sha=old_head), head=old_head, files=[shared],
                                 tip=moved)
                self.assertIn(held, self.lease_auto())

                def show(shown, stack=stack):
                    self.lease_state(*shown, head=refreshed, files=[shared], tip=tip,
                                     extra=less, stack=stack)
                show([answering])
                # Right before the last look: after the trial, or for a stack
                # member after GitHub refused the synchronous merge.
                seam = "gh" if stack else "_post_trial_status"
                real = getattr(lane, seam)

                def then_shown(*args, runs=runs, stack=stack, real=real, **kwargs):
                    answer = real(*args, **kwargs)
                    if not stack or args[0][:2] == ["pr", "merge"]:
                        show(runs)
                    return answer
                with mock.patch.object(lane, seam, then_shown):
                    err = self.lease_auto(merged=int(merges))
                if not merges:
                    self.assertIn("refused at the merge request: the green suite run changed", err)
                    err = self.lease_auto(merged=int(next_merges))
                if not next_merges:
                    self.assertIn(held, err)
                self.assertEqual([hold["refresh"] for hold in self.lease_holds()],
                                 [] if next_merges else [True])

    def test_a_rename_a_reverted_edit_and_a_direct_push_each_count(self):
        self.lease_pair()
        moved = "scripts/fleet/fleet-old-name"
        base = self.lease_commit("add (#1)", {moved: "one\ntwo\nthree\n"})
        self.lease_git("mv", moved, "scripts/fleet/fleet-new-name")
        renamed = self.lease_commit("rename (#2)", {})
        edited = self.lease_commit("edit it by hand", {"scripts/fleet/fleet-probe": "a\n"})
        self.lease_git("revert", "--no-edit", "HEAD")
        tip = self.lease_git("rev-parse", "HEAD")
        run = self.lease_run(base)
        for path, mover in ((moved, f"#2 ({renamed[:9]})"),
                            ("scripts/fleet/fleet-new-name", f"#2 ({renamed[:9]})"),
                            ("scripts/fleet/fleet-probe", f"{tip[:9]}, {edited[:9]}")):
            with self.subTest(path):
                self.lease_state(run, files=[path], tip=tip)
                self.assertIn(f"{path}: changed by {mover};", self.lease_auto())
        self.lease_state(run, files=["scripts/fleet/fleet-mine"], tip=tip,
                         renamed={"scripts/fleet/fleet-mine": moved})
        self.assertIn(f"{moved}: changed by", self.lease_auto())

        self.lease_git("checkout", "-b", "side", tip)
        side = self.lease_commit("side one", {"scripts/fleet/fleet-side": "s\n"})
        self.lease_git("checkout", "master")
        self.lease_git("merge", "--no-ff", "side", "-m", "Merge pull request #9 from x/side")
        merge = self.lease_git("rev-parse", "HEAD")
        self.lease_state(self.lease_run(tip), files=["scripts/fleet/fleet-side"], tip=merge)
        self.assertIn(f"scripts/fleet/fleet-side: changed by #9 ({merge[:9]});",
                      self.lease_auto())
        self.lease_state(self.lease_run(side, id_=801), files=["scripts/fleet/fleet-side"],
                         tip=merge)
        self.assertIn("which is not a commit of master", self.lease_auto())

    def test_evidence_that_does_not_answer_for_the_head_merges_nothing(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        merge = "HEAD is now at 1234567 Merge {} into {}\n"
        pull = "Note: switching to 'refs/remotes/pull/{}/merge'.\n"
        other = pull.format(10) + merge.format("9" * 40, self.lease_base)
        own = merge.format(self.lease_head, self.lease_base)
        cases = (("another head", {"log": other}, "tested 999999999 of #10, not this head", False),
                 ("another pull request", {"log": pull.format(11) + own},
                  "of #11, not this head", False),
                 ("no pull request", {"log": own}, "names no pull request it tested", False),
                 ("no merge line", {"log": "nothing\n"}, "names no commit it tested", False),
                 ("no log", {"log": None}, "names no commit it tested", False),
                 ("a base off master", {"base": self.lease_head},
                  "which is not a commit of master", True),
                 ("a base nobody has", {"base": "9" * 40}, "which is not a commit of master", True))
        for name, over, why, refresh in cases:
            with self.subTest(name):
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                self.lease_state(self.lease_run(**over), files=files)
                self.assertIn(why, self.lease_auto())
                (hold,) = self.lease_holds()
                self.assertEqual(hold["refresh"], refresh)
                self.assertEqual("push the branch" in self.freshness_alert(), not refresh)
        rmtree(self.home / ".fleet" / "trial-merge")
        self.lease_state(self.lease_run(event="workflow_dispatch"), files=files)
        self.assertIn("waits for a green suite run of its own", self.lease_auto())
        self.lease_state(self.lease_run(log=pull.format(10) + own), files=files)
        self.lease_auto(merged=1)
        self.assertEqual((self.lease_holds(), self.freshness_alert()), ([], ""))

    def test_a_run_answers_only_for_the_pull_request_it_tested(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        run = self.lease_run(pull=10)

        def both(*runs, **first):
            self.lease_state(*runs, files=files, extra={}, **first)
            state = self.state()
            state["pulls"]["11"] = eligible_pr(
                11, self.lease_head, files=list(files), branch="feat/second")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        # #10 is stopped at the merge request, so its comparison is on record.
        both(run)
        with mock.patch.object(lane, "merge_one", return_value="stale") as asked:
            err = self.lease_auto()
        self.assertEqual([call.args[2].number for call in asked.call_args_list], [10])
        self.assertIn(f"PR #11: refused: suite run 800 tested {self.lease_head[:9]} of #10", err)
        both(run, labels=["fleet:needs-fix"])
        self.assertIn("PR #11: refused: suite run 800 tested", self.lease_auto())

        # A run that says its branch is not #11's at all, then #11's own.
        run["branch"] = "feat/pr-10"
        both(run, labels=["fleet:needs-fix"])
        self.assertIn("PR #11: refused: ", self.lease_auto())
        own = self.lease_run(id_=799, pull=11, branch="feat/second",
                             created_at="2026-10-20T08:00:00Z")
        both(run, own, labels=["fleet:needs-fix"])
        self.lease_auto(merged=1)
        (merge,) = self.events("merge")
        self.assertEqual(merge["pr"], 11)

    def test_answers_on_record_do_not_outlive_the_deadline(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        clock, real = [0.0], lane.time.monotonic
        runs, stale_trial = lane.suite_runs, lane.stale_trial_reason

        def lookup(*args):
            clock[0] += late["comparison"]
            return runs(*args)

        def tip_read(*args):
            clock[0] += late["trial"]
            return stale_trial(*args)

        late = {"comparison": 0, "trial": 0}
        with mock.patch.object(lane, "suite_runs", lookup), \
                mock.patch.object(lane, "stale_trial_reason", tip_read), \
                mock.patch.object(lane, "time", mock.Mock(
                    monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
            self.lease_state(self.lease_run(), files=files)
            with mock.patch.object(lane, "merge_one", return_value="stale") as asked:
                self.lease_auto()
            asked.assert_called_once()
            for slow, why in (("comparison", "refused: unreadable: suite run not compared with "
                                             "master: TimeoutError: no answer within 300s"),
                              ("trial", "refused at the merge request: unreadable: suite run not "
                                        "compared with master: TimeoutError")):
                with self.subTest(slow):
                    late.update(comparison=0, trial=0)
                    late[slow] = 301
                    self.lease_state(self.lease_run(), files=files)
                    self.assertIn(why, self.lease_auto())
            late.update(comparison=0, trial=0)
            self.lease_state(self.lease_run(), files=files)
            self.lease_auto(merged=1)

    def test_the_last_read_before_a_merge_request_can_spend_the_deadline(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        clock, reads, real = [0.0], [0], lane.time.monotonic
        stale_trial = lane.stale_trial_reason

        def tip_read(*args):
            answer = stale_trial(*args)
            reads[0] += 1
            if reads[0] == slow_read:
                clock[0] += spent
            return answer

        # The trial reads the tip once, and each merge request once before it.
        for name, stack, slow_read, requests in (
                ("synchronous", False, 2, (0, 0)), ("asynchronous", True, 3, (1, 0))):
            for spent in (301, 0):
                with self.subTest(name, spent=spent):
                    clock[0], reads[0] = 0.0, 0
                    self.lease_state(self.lease_run(), files=files, stack=stack)
                    with mock.patch.object(lane, "stale_trial_reason", tip_read), \
                            mock.patch.object(lane, "time", mock.Mock(
                                monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
                        err = self.run_in_process("--auto", "--repo", SLUG).stderr
                    self.assertEqual(reads[0], slow_read, err)
                    self.assertEqual(self.state().get("merges", 0), int(not spent), err)
                    made = (len(self.gh_calls("pr merge")), len(self.gh_calls(ASYNC_PUT)))
                    self.assertEqual(made, requests if spent else (1, int(stack)), err)
                    self.assertEqual("refused at the merge request: no answer within 300s" in err,
                                     bool(spent), err)
                    self.assertEqual(self.events("merge-failed"), [])

    def test_no_step_of_a_merge_can_carry_a_request_past_the_deadline(self):
        """Each call `merge_one` makes up to a process launch, in turn, takes
        the clock past the deadline. The run is direct, with the launch and the
        lane's records stubbed and the GitHub CLI calls counted, as in the
        fleet."""
        def merge(stack, slow_call):
            clock, calls, sent = [0.0], [0], []

            def launch(command, **_kwargs):
                verb = command[command.index(real) + 1]
                sent.append((verb, clock[0]))
                err = "" if not stack else lane.STACK_REFUSAL if verb == "pr" else "HTTP 500"
                return subprocess.CompletedProcess(command, int(stack), "", err)

            def on_call(frame, event, _arg):
                if event not in ("call", "c_call") or frame.f_code is launch.__code__:
                    return
                calls[0] += 1
                if calls[0] == slow_call:
                    clock[0] = 301.0

            assessment = lane.Assessment(10, "t", "k", "", True, head=HEAD_A, body="b",
                                         computed="computed", deadline=300.0)
            with mock.patch.object(fleet_github.subprocess, "run", launch), \
                    mock.patch.object(fleet_github.random, "randrange", lambda _n: 0), \
                    mock.patch.object(lane, "record_merge", lambda *_a: None), \
                    mock.patch.object(lane, "record_refusal", lambda *_a: None), \
                    mock.patch.object(lane, "log", lambda _message: None), \
                    mock.patch.object(lane, "time", types.SimpleNamespace(
                        monotonic=lambda: clock[0])):
                sys.setprofile(on_call)
                try:
                    outcome = lane.merge_one(paths, SLUG, assessment, 0, lambda: None)
                finally:
                    sys.setprofile(None)
            return outcome, sent, calls[0]

        with tempfile.TemporaryDirectory() as root, \
                tempfile.TemporaryDirectory() as fleet, \
                mock.patch.object(tempfile, "tempdir", root):
            events = Path(fleet) / "events"
            real = str(Path(fleet) / ("gh.exe" if os.name == "nt" else "gh"))
            Path(real).touch(mode=0o755)
            counted = mock.patch.dict(os.environ, {
                "PATH": fleet, "FLEET_GH_ACCOUNTING": "1", "FLEET_GH_REAL": real,
                "FLEET_GH_LAUNCHER": str(Path(fleet) / "launcher"),
                "FLEET_GH_EVENT_ROOT": str(events)})
            counted.start()
            self.addCleanup(counted.stop)
            paths = types.SimpleNamespace(kill_switch=Path(root) / "absent")
            for stack, requests, end in ((False, ["pr"], "merged"),
                                         (True, ["pr", "api"], "failed")):
                # The first run also imports and compiles what later ones reuse.
                merge(stack, None)
                rmtree(events)
                outcome, sent, total = merge(stack, None)
                self.assertEqual((outcome, [verb for verb, _ in sent]), (end, requests))
                self.assertEqual(len(list(events.rglob("*.json"))), len(requests))
                stale = 0
                for slow_call in range(1, total + 1):
                    outcome, sent, _ = merge(stack, slow_call)
                    self.assertEqual([at for _, at in sent if at > 300], [],
                                     f"stack={stack}: call {slow_call} of {total}")
                    self.assertEqual(outcome, end if len(sent) == len(requests) else "stale")
                    stale += outcome == "stale"
                self.assertGreater(stale, 10 * len(requests))
            self.assertEqual(os.listdir(root), [])

    def test_a_trial_past_the_deadline_is_unread(self):
        self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(self.lease_run())
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub), \
                contextlib.redirect_stderr(io.StringIO()):
            paths = lane.Paths()
            for left, passes in ((300, True), (-1, False)):
                result, reason, passed = lane.trial_gate(
                    paths, SLUG, 10, self.lease_head, self.lease_tip, take=True,
                    deadline=lane.time.monotonic() + left)
                self.assertEqual(passed, passes, reason)
            self.assertIn("no answer within 300s", reason)
            _, reason, passed = lane.trial_gate(
                paths, SLUG, 10, self.lease_head, self.lease_tip, take=False,
                deadline=lane.time.monotonic() - 1)
        self.assertFalse(passed)
        self.assertIn("trial unread: no answer within 300s", reason)
        self.assertEqual(result["verdict"], "unread")

    def test_an_unread_comparison_refuses_and_alerts_on_the_third(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        alert = self.home / ".fleet" / "alerts" / f"suite-freshness-unread-{KEY}"
        for run in range(1, 4):
            self.lease_state(self.lease_run(), files=files, extra={"fail_read": "logs"})
            self.assertIn("suite run not compared with master: Unreadable", self.lease_auto())
            self.assertEqual(alert.exists(), run == 3)
        self.assertIn("HTTP 502", alert.read_text(encoding="utf-8"))
        self.lease_state(self.lease_run(), files=files)
        with mock.patch.object(lane.fleet_trial_merge, "DEFAULT_DEADLINE_SECONDS", 0):
            self.assertIn("TimeoutError", self.lease_auto())
        self.lease_state(self.lease_run(), files=files,
                         extra={"workflow_files": [workflow_file(
                             "fleet-tests.yml", "name: x\non:\n  pull_request:\n")]})
        self.assertIn("declares no covered paths", self.lease_auto())
        self.lease_state(self.lease_run(), files=files)
        self.lease_auto(merged=1)
        self.assertFalse(alert.exists())

    def test_a_missing_run_refuses_only_where_one_is_owed(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(files=files)
        self.assertIn("has no green suite run", self.lease_auto())
        other = {"id": 900, "sha": self.lease_head, "base": self.lease_base,
                 "conclusion": "success", "path": ".github/workflows/fixture-lint.yml"}
        for history, merged in (([workflow_file("fleet-tests.yml", SUITE_YML)], 0),
                                ([workflow_file("fixture-lint.yml", "x")], 1)):
            with self.subTest(merged=merged):
                self.lease_state(other, files=files, extra={"history_workflow_files": history})
                self.lease_auto(merged=merged)

    def test_the_trial_gets_what_the_comparison_left_of_the_budget(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(self.lease_run(), files=files)
        take, compare, budgets = (lane.fleet_trial_merge.take_trial,
                                  lane.compare_suite_run, [])

        def slow(*args):
            clock[0] += 100
            budgets.append(args[-1])
            return compare(*args)

        def taken(*args, **kwargs):
            budgets.append(kwargs["deadline_seconds"])
            return take(*args, **kwargs)

        clock, real = [0.0], lane.time.monotonic
        with mock.patch.object(lane.fleet_trial_merge, "take_trial", taken), \
                mock.patch.object(lane, "compare_suite_run", slow), \
                mock.patch.object(lane, "time", mock.Mock(
                    monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
            self.lease_auto(merged=1)
        self.assertGreater(budgets[0], 295)
        self.assertLessEqual(budgets[1], 200)
        self.assertGreater(budgets[1], 150)

    def test_a_change_before_the_merge_request_merges_nothing(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        post = lane._post_trial_status

        def newer_run():
            self.lease_state(self.lease_run(), self.lease_run(
                id_=805, created_at="2026-10-20T10:00:00Z"), files=files)

        def rerun():
            self.lease_state(self.lease_run(attempt=2), files=files)

        def new_tip():
            self.lease_state(self.lease_run(), files=files, tip=self.lease_id)

        for change, why in ((newer_run, "the green suite run changed"),
                            (rerun, "the green suite run changed"),
                            (new_tip, "trial stale: master moved")):
            with self.subTest(change.__name__):
                def posted(*args, change=change):
                    post(*args)
                    change()
                self.lease_state(self.lease_run(), files=files)
                with mock.patch.object(lane, "_post_trial_status", posted):
                    self.assertIn(f"refused at the merge request: {why}", self.lease_auto())
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                rmtree(self.state_dir / "trial-merge-status", ignore_errors=True)

        # A stack member's asynchronous request is made after a second look.
        gh = lane.gh

        def refused_then_rerun(args, **kwargs):
            answer = gh(args, **kwargs)
            if args[:2] == ["pr", "merge"]:
                self.assertIn(lane.STACK_REFUSAL, answer[2])
                self.lease_state(self.lease_run(attempt=2), files=files, stack=True)
            return answer
        self.lease_state(self.lease_run(), files=files, stack=True)
        with mock.patch.object(lane, "gh", refused_then_rerun):
            self.assertIn("refused at the merge request: the green suite run changed",
                          self.lease_auto())

    def test_a_dry_run_compares_nothing_and_reports_a_comparison_on_record(self):
        self.lease_pair()
        self.lease_state(self.lease_run())
        before = sorted(self.home.rglob("*")), sorted(self.state_dir.rglob("*"))
        dry = self.run_in_process("--dry-run", "--repo", SLUG).stdout
        self.assertIn("suite run not compared with master, trial: not taken", dry)
        self.assertEqual((sorted(self.home.rglob("*")), sorted(self.state_dir.rglob("*"))), before)
        self.lease_auto()
        dry = self.run_in_process("--dry-run", "--repo", SLUG).stdout
        self.assertIn("changed by #6793", dry)
        self.assertIn("0 would merge", dry)

    def test_a_hold_the_owner_has_to_end_is_alerted_until_it_ends(self):
        self.lease_pair()
        records = lane.freshness.Records(self.state_dir, SLUG)
        child = {"11": eligible_pr(11, HEAD_B, labels=["fleet:wip"], base="feat/pr-10")}

        def two_refreshes():
            for old, new in (("1", "2"), ("2", "3")):
                records.intend(10, old, new)
                records.pushed(10)

        def failures():
            for _ in range(3):
                records.failed(10, self.lease_head)

        for name, prepare, pulls, why in (
                ("an open child", lambda: None, child,
                 "refresh the stack together: open child pull request(s) #11"),
                ("a third overlap", two_refreshes, {}, "refreshed 2 times already"),
                ("failed refreshes", failures, {}, "3 refreshes failed")):
            with self.subTest(name):
                prepare()
                self.lease_state(self.lease_run())
                state = self.state()
                state["pulls"].update(pulls)
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.assertIn(f"owner: {why}", self.lease_auto())
                alert = self.freshness_alert()
                self.assertIn(f"PR #10 head={self.lease_head} ", alert)
                self.assertIn(why, alert)
                records.pushes_path(10).unlink(missing_ok=True)
                self.lease_state(self.lease_run())
                self.assertIn("waiting for a refresh by fleet-rebase", self.lease_auto())
                self.assertEqual(self.freshness_alert(), "")
        two_refreshes()
        self.lease_state(self.lease_run(self.lease_tip, 801))
        self.lease_auto(merged=1)
        self.assertFalse(records.pushes_path(10).exists())


if __name__ == "__main__":
    unittest.main()
