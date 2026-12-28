"""The merge lane and the rebase lane on one workflow-permission refusal, and on
one head whose green suite run predates a master change to a path it changes.

Both real programs run over one temp HOME, one `gh` stub (test_fleet_automerge's)
and a local bare repository. The hold record fleet-rebase reads is always the
one fleet-automerge wrote in the same case, and the outcome fleet-automerge
publishes is always fleet-rebase's own answer.
"""

import json
import os
import shutil
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_fleet_automerge as harness  # noqa: E402

REBASE = harness.ROOT / "fleet-rebase"
if not REBASE.is_file():
    print("SKIP: fleet-rebase subject absent", file=sys.stderr)
    sys.exit(3)

BRANCH = "claude/10-fixture"
CHILD = "claude/11-child"
BASE_LINES = [f"line {n}" for n in range(1, 21)]


class LanePair(harness.WorkflowHoldCase):
    def setUp(self):
        super().setUp()
        self.engine = self.dir / "engine"
        self.remote = self.dir / "remote.git"
        self.author = self.dir / "author"
        self.env.update({
            "FLEET_ENGINE_ROOT": str(self.engine),
            "FLEET_REBASE_SCRATCH": str(self.dir / "scratch"),
            "FLEET_ALERTS_DIR": str(self.home / ".fleet" / "alerts"),
            "FLEET_LIB_DIR": str(harness.ROOT),
            "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_AUTHOR_NAME": "test", "GIT_AUTHOR_EMAIL": "test@test",
            "GIT_COMMITTER_NAME": "test", "GIT_COMMITTER_EMAIL": "test@test"})
        self.git(self.dir, "init", "-q", "--bare", "-b", "master", str(self.remote))
        self.git(self.dir, "clone", "-q", str(self.remote), str(self.author))
        self.write_workflow(BASE_LINES)
        self.commit_and_push("base", "master")
        self.git(self.author, "checkout", "-q", "-b", BRANCH)
        self.write_workflow([*BASE_LINES[:-1], "branch's last line"])
        self.commit_and_push("branch edit", BRANCH)
        self.git(self.author, "checkout", "-q", "master")
        self.git(self.dir, "clone", "-q", str(self.remote), str(self.engine))

    def git(self, cwd, *args):
        done = subprocess.run(["git", "-C", str(cwd), *args], capture_output=True, text=True,
                              timeout=60, env=self.env, check=False)
        self.assertEqual(done.returncode, 0, f"git {' '.join(args)}: {done.stderr}")
        return done.stdout.strip()

    def write_workflow(self, lines):
        path = self.author / harness.WORKFLOW_FILE
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")

    def commit_and_push(self, message, branch):
        self.git(self.author, "add", "-A")
        self.git(self.author, "commit", "-q", "-m", message)
        self.git(self.author, "push", "-q", "origin", f"HEAD:refs/heads/{branch}")

    def advance_master(self, workflow=True):
        if workflow:
            self.write_workflow(["master's first line", *BASE_LINES[1:]])
        else:
            (self.author / "other.txt").write_text("other\n", encoding="utf-8")
        self.commit_and_push("master moves", "master")

    def remote_head(self, branch=BRANCH):
        return self.git(self.remote, "rev-parse", f"refs/heads/{branch}")

    def edit_pr(self, **over):
        state = self.state()
        state["pulls"]["10"].update(over)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def rebase(self, **env):
        done = subprocess.run([shutil.which("bash") or "bash", str(REBASE), "--auto",
                               "--rearm-trigger"], capture_output=True, text=True, timeout=120,
                              env={**self.env, **env}, check=False)
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stderr


class WorkflowUpdate(LanePair):
    def refuse_branch(self, **over):
        """One lane run in which GitHub refuses the branch's head."""
        head = self.remote_head()
        self.set_state({"10": harness.workflow_pr(
            10, head, branch=BRANCH, refusals=[harness.WORKFLOW_REFUSAL, harness.POLICY_REFUSAL],
            **over)})
        self.auto()
        self.assertTrue(self.record()["workflow_hold"])
        return head

    def assert_owner(self, reason):
        """fleet-rebase answered "owner", and the lane says so once."""
        self.auto()
        self.auto()
        events = self.events("workflow-hold")
        self.assertEqual([e["outcome"] for e in events], ["owner"])
        self.assertIn(reason, events[0]["reason"])
        self.assertEqual(self.alert.read_text().count("PR #10"), 1)
        self.assertIn(harness.HOLD_REASON, self.alert.read_text())
        self.assertNotIn("refusing to allow", self.alert.read_text())

    def test_the_incident_ends_merged_at_the_updated_head(self):
        self.advance_master()
        old = self.refuse_branch()
        out = self.rebase()
        new = self.remote_head()
        self.assertNotEqual(new, old, out)
        self.assertIn("workflow update pushed", out)
        self.assertEqual(self.git(self.remote, "merge-base", "master", new),
                         self.remote_head("master"))
        # GitHub sees the push; the auto re-review run keeps the approval.
        self.edit_pr(head=new, rollup=[*harness.GREEN, harness.REREVIEW_GREEN])
        result = self.auto()
        self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED", result.stderr)
        self.assertEqual(self.events("merge")[0]["head"], new)
        self.assertEqual(len(self.events("merge-failed")), 1)
        self.assertEqual(self.events("workflow-hold"), [])
        self.assertFalse(self.latch.exists())
        self.assertFalse(self.alert.exists())

    def test_an_open_child_goes_to_the_owner_at_once(self):
        self.advance_master()
        head = self.refuse_branch()
        state = self.state()
        state["pulls"]["11"] = harness.eligible_pr(11, harness.HEAD_B, branch=CHILD, base=BRANCH)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.rebase()
        self.assertEqual(self.remote_head(), head)
        self.assert_owner("stacked on its branch")

    def test_a_file_master_did_not_change_goes_to_the_owner_at_once(self):
        self.advance_master(workflow=False)
        head = self.refuse_branch()
        self.rebase()
        self.assertEqual(self.remote_head(), head)
        self.assert_owner("master has not changed its workflow files")

    def test_a_merge_commit_in_the_range_goes_to_the_owner_at_once(self):
        self.advance_master(workflow=False)
        self.git(self.author, "checkout", "-q", BRANCH)
        self.git(self.author, "merge", "-q", "--no-ff", "-m", "merge master", "master")
        self.git(self.author, "push", "-q", "origin", BRANCH)
        self.git(self.author, "checkout", "-q", "master")
        self.advance_master()
        head = self.refuse_branch()
        self.rebase()
        self.assertEqual(self.remote_head(), head)
        self.assert_owner("merge commit")

    def test_three_failed_updates_go_to_the_owner(self):
        self.advance_master()
        head = self.refuse_branch()
        hook = self.remote / "hooks" / "pre-receive"
        hook.parent.mkdir(exist_ok=True)
        hook.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
        hook.chmod(0o755)
        for attempt in (1, 2):
            self.assertIn(f"attempt {attempt} of 3 failed", self.rebase())
            self.auto()
            self.assertEqual(self.events("workflow-hold"), [])
            self.assertFalse(self.alert.exists())
        self.rebase()
        self.assertEqual(self.remote_head(), head)
        self.assert_owner("3 branch updates failed")
        self.assertNotIn("attempt", self.rebase(), "the owner's outcome stands")

    def test_a_passing_exclusion_defers_and_counts_nothing(self):
        self.advance_master()
        head = self.refuse_branch()
        approved = self.state()["pulls"]["10"]["labels"]
        cases = {"not mergeable": {"mergeable": "UNKNOWN"},
                 "claim label": {"labels": [*approved, "fleet:reviewing-fixture"]},
                 "skip label": {"labels": [*approved, "human:needs-fix"]},
                 "not approved": {"labels": []}}
        for reason, change in cases.items():
            with self.subTest(reason):
                self.edit_pr(**change)
                self.assertIn(f"deferred ({reason})", self.rebase())
                self.assertFalse(self.answer.exists())
                self.edit_pr(mergeable="MERGEABLE", labels=approved)
        self.assertEqual(self.remote_head(), head)
        self.rebase()
        self.assertNotEqual(self.remote_head(), head)

    def test_a_dry_run_pushes_and_records_nothing(self):
        self.advance_master()
        head = self.refuse_branch()
        done = subprocess.run([shutil.which("bash") or "bash", str(REBASE), "--auto", "--dry-run"],
                              capture_output=True, text=True, timeout=120, env=self.env,
                              check=False)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("clean rebase onto origin/master (dry-run", done.stderr)
        self.assertEqual(self.remote_head(), head)
        self.assertFalse(self.answer.exists())

    def test_one_update_a_pass(self):
        self.git(self.author, "checkout", "-q", "-b", CHILD, BRANCH)
        self.git(self.author, "commit", "-q", "--amend", "-m", "a second branch")
        self.git(self.author, "push", "-q", "origin", CHILD)
        self.git(self.author, "checkout", "-q", "master")
        self.advance_master()
        heads = {branch: self.remote_head(branch) for branch in (BRANCH, CHILD)}
        self.set_state({number: harness.workflow_pr(
            int(number), heads[branch], branch=branch, refusals=[harness.WORKFLOW_REFUSAL])
            for number, branch in (("10", BRANCH), ("11", CHILD))})
        self.auto()
        out = self.rebase()
        self.assertIn("engine#11: workflow update waits; one a pass", out)
        self.assertNotEqual(self.remote_head(), heads[BRANCH])
        self.assertEqual(self.remote_head(CHILD), heads[CHILD])

    def test_without_the_classification_the_incident_is_held_on_three_refusals(self):
        """Mutation control: the update path hangs on the classifier alone."""
        self.advance_master()
        head = self.remote_head()
        self.set_state({"10": harness.workflow_pr(10, head, branch=BRANCH, refusals=[
            harness.WORKFLOW_REFUSAL, harness.POLICY_REFUSAL])})
        with mock.patch.object(harness.mc, "is_workflow_refusal", lambda *_, **__: False):
            out = "".join(self.auto().stderr for _ in range(3))
        self.assertIn("3 refusals; holding head", out)
        self.rebase()
        self.assertEqual(self.remote_head(), head)


class SuiteFreshness(LanePair):
    """The hold fleet-rebase answers is the one fleet-automerge wrote."""

    def judge(self, base, run_id):
        """One lane run with the branch's head green on a merge into `base`."""
        head = self.remote_head()
        self.set_state(
            {"10": harness.eligible_pr(10, head, branch=BRANCH, files=[harness.WORKFLOW_FILE])},
            master_tip=self.remote_head("master"),
            suite_runs=[{"id": run_id, "sha": head, "base": base, "conclusion": "success"}],
            workflow_files=[harness.workflow_file(
                "fleet-tests.yml", harness.TrialMergeGate.SUITE_YML)])
        return self.auto().stderr

    def move_master(self, text):
        self.write_workflow([text, *BASE_LINES[1:]])
        self.commit_and_push(f"{text} (#77)", "master")

    def setUp(self):
        super().setUp()
        slice_file = self.state_dir / "projections" / "merger.json"
        slice_file.parent.mkdir(parents=True, exist_ok=True)
        slice_file.write_text('{"prs": []}', encoding="utf-8")

    def test_a_retargeted_head_that_holds_master_gets_a_new_run(self):
        old_parent = self.remote_head()
        self.git(self.author, "checkout", "-q", BRANCH)
        with mock.patch.dict(self.env, {"GIT_COMMITTER_DATE": "2026-01-01T00:00:00Z"}):
            self.write_workflow([*BASE_LINES[:-1], "the child's last line"])
            self.commit_and_push("child edit", BRANCH)
        held = self.remote_head()
        self.assertIn("which is not a commit of master", self.judge(old_parent, 1))
        out = self.rebase()
        new = self.remote_head()
        self.assertNotEqual(new, held, out)
        self.assertIn("suite-freshness refresh admitted", out)
        self.assertEqual(self.git(self.remote, "diff", held, new), "")
        self.assertEqual(self.git(self.remote, "rev-list", "--count", f"master..{new}"), "2")
        pushes = json.loads(next((self.state_dir / "suite-freshness").glob(
            "*.pushes.json")).read_text(encoding="utf-8"))
        self.assertEqual([row["from"] for row in pushes["pushes"]], [held])
        self.judge(self.remote_head("master"), 2)
        self.assertEqual(self.events("merge")[0]["head"], new)

    def test_two_refreshes_then_the_owner(self):
        base = self.remote_head("master")
        for turn in (1, 2):
            self.move_master(f"master {turn}")
            self.assertIn(f"{harness.WORKFLOW_FILE}: changed by #77", self.judge(base, turn))
            old, out = self.remote_head(), self.rebase()
            self.assertNotEqual(self.remote_head(), old, out)
            self.assertIn("suite-freshness refresh admitted", out)
            base = self.remote_head("master")
        self.move_master("master 3")
        self.assertIn("owner: refreshed 2 times already", self.judge(base, 3))
        old = self.remote_head()
        self.rebase()
        self.assertEqual(self.remote_head(), old)
        alert = self.home / ".fleet" / "alerts" / harness.TrialMergeGate.FRESHNESS_ALERT
        self.assertIn(f"PR #10 head={old} ", alert.read_text(encoding="utf-8"))
        self.assertEqual(self.events("merge"), [])
        self.judge(self.remote_head("master"), 4)
        self.assertEqual(self.events("merge")[0]["head"], old)
        self.assertFalse(alert.exists())
        self.assertEqual(list((self.state_dir / "suite-freshness").iterdir()), [])


if __name__ == "__main__":
    unittest.main()
