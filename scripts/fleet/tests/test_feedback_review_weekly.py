#!/usr/bin/env python3
"""Hermetic coverage for weekly feedback identity, cadence, and filing gates."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUBJECT_EXISTS = (ROOT / "fleet_feedback_review.py").exists()
if SUBJECT_EXISTS:
    sys.path.insert(0, str(ROOT))
    import fleet_feedback_review as MODULE  # noqa: E402
else:
    MODULE = None


class MissingSubjectTest(unittest.TestCase):
    @unittest.skipIf(SUBJECT_EXISTS, "subject is present")
    def test_subject_exists(self):
        self.fail("fleet_feedback_review.py is not present")


@unittest.skipIf(MODULE is None, "subject is absent")
class WeeklyFeedbackTest(unittest.TestCase):
    def setUp(self):
        self.now = datetime(2026, 12, 20, 12, tzinfo=timezone.utc)

    def test_every_entry_appears_once_and_oversized_stands_alone(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "pool.md").write_text(
                "## 2026-12-10 — old\nold body\n"
                "## 2026-12-19 — local date\nnew body\n"
                "## 2026-12-20 10:00 UTC — huge\n" + "x" * 120 + "\n"
            )
            entries = MODULE.read_entries(root)
            self.assertEqual(3, len(entries))
            self.assertEqual(3, len({entry.identity for entry in entries}))
            slices, remaining = MODULE.slice_entries(entries, max_bytes=80, max_slices=6)
            flattened = [entry.identity for group in slices for entry in group]
            self.assertEqual([entry.identity for entry in entries], flattened)
            self.assertEqual([], remaining)
            self.assertEqual(1, len([group for group in slices if group[0].body.startswith("x")]))

    def test_first_review_seeds_old_history_and_second_sees_only_new(self):
        old = MODULE.FeedbackEntry("pool", "## 2026-11-01 — old", "2026-11-01", "old")
        current = MODULE.FeedbackEntry("pool", "## 2026-12-19 — current", "2026-12-19", "now")
        marker = self.now - timedelta(days=7)
        unread, seed = MODULE.unread_entries([old, current], set(), marker, self.now)
        self.assertEqual([current.identity], [entry.identity for entry in unread])
        reviewed = seed | {current.identity}
        later = MODULE.FeedbackEntry("pool", "## 2026-12-21 — later", "2026-12-21", "new")
        unread2, seed2 = MODULE.unread_entries([old, current, later], reviewed, self.now,
                                               self.now + timedelta(days=7))
        self.assertEqual([later.identity], [entry.identity for entry in unread2])
        self.assertEqual(set(), seed2)

    def test_due_not_due_and_minimum(self):
        self.assertTrue(MODULE.due(self.now - timedelta(days=7), 20, self.now))
        self.assertFalse(MODULE.due(self.now - timedelta(days=6), 20, self.now))
        self.assertFalse(MODULE.due(self.now - timedelta(days=7), 19, self.now))
        self.assertTrue(MODULE.due(None, 20, self.now))

    def test_filing_gate_rejects_non_defects_and_capability(self):
        complete = {
            "outcome": "file", "kind": "defect", "incident_entries": ["abc"],
            "master_commit": "deadbeef", "master_check": "reproduced",
            "issue_search": "none", "target_repo": "engine", "model": "opus",
            "title": "broken thing", "body": "reproduction", "paths": ["scripts/fleet/x"],
        }
        self.assertIsNone(MODULE.validate_decision(complete))
        self.assertIn("only defect", MODULE.validate_decision({**complete, "kind": "tool"}))
        capability_error = MODULE.validate_decision({**complete, "new_capability": True})
        self.assertIn("proposal-only", capability_error)
        self.assertIn("gated", MODULE.validate_decision(
            {**complete, "paths": [".claude/commands/role-worker.md"]}
        ))
        self.assertIn("incident_entries", MODULE.validate_decision(
            {key: value for key, value in complete.items() if key != "incident_entries"}
        ))

    def test_slice_cap_leaves_newest_entries_unread(self):
        entries = [
            MODULE.FeedbackEntry(
                "p", f"## 2026-12-{day:02d} — e", f"2026-12-{day:02d}", "x" * 50
            )
            for day in range(1, 5)
        ]
        slices, remaining = MODULE.slice_entries(entries, max_bytes=70, max_slices=2)
        self.assertEqual(2, sum(map(len, slices)))
        self.assertEqual(entries[2:], remaining)

    def _cli_fixture(self, root: Path):
        feedback = root / ".fleet" / "feedback"
        feedback.mkdir(parents=True)
        (feedback / ".last-reviewed").write_text("2026-12-13T12:00:00\n")
        (feedback / "pool.md").write_text("".join(
            f"## 2026-12-19 — snag {index}\nfix {index}\n" for index in range(20)
        ))
        env = dict(os.environ, HOME=str(root),
                   FLEET_FEEDBACK_REVIEW_NOW="2026-12-20T12:00:00")
        output = root / "snapshot"
        result = subprocess.run(
            [sys.executable, str(ROOT / "review-fleet-feedback"),
             "weekly-snapshot", "--output-dir", str(output)],
            env=env, capture_output=True, text=True, check=True,
        )
        self.assertTrue(json.loads(result.stdout)["due"])
        return feedback, output / "manifest.json", env

    def test_interruption_after_fix_log_repeats_without_duplicate_row(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback, manifest, env = self._cli_fixture(root)
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [{
                "outcome": "propose", "name": "proposal", "proposal": "owner choice"
            }]}))
            stopped = subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env={**env, "FLEET_FEEDBACK_REVIEW_STOP_AFTER": "fix-log"},
            )
            self.assertEqual(91, stopped.returncode)
            self.assertEqual("2026-12-13T12:00:00",
                             (feedback / ".last-reviewed").read_text().strip())
            subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env=env, capture_output=True, text=True, check=True,
            )
            self.assertEqual(1, len((feedback / ".fix-log.jsonl").read_text().splitlines()))
            self.assertEqual("2026-12-20T12:00:00",
                             (feedback / ".last-reviewed").read_text().strip())

    def test_issue_create_interruption_searches_row_before_retry(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback, manifest, env = self._cli_fixture(root)
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [{
                "outcome": "file", "kind": "defect", "name": "broken-lane",
                "incident_entries": ["incident"], "master_commit": "deadbeef",
                "master_check": "reproduced", "issue_search": "none",
                "target_repo": "engine", "model": "opus", "title": "broken lane",
                "body": "Observed failure on master.", "paths": ["scripts/fleet/tool"],
            }]}))
            bin_dir = root / "bin"
            bin_dir.mkdir()
            state = root / "gh-state"
            gh = bin_dir / "gh"
            gh.write_text(
                "#!/usr/bin/env bash\n"
                "if [[ \" $* \" == *\" issue list \"* ]]; then\n"
                "  [[ -f \"$GH_STATE\" ]] && printf 'https://example.test/issues/1\\n'\n"
                "  exit 0\n"
                "fi\n"
                "if [[ \" $* \" == *\" issue create \"* ]]; then\n"
                "  printf 'created\\n' >> \"$GH_STATE\"\n"
                "  printf 'https://example.test/issues/1\\n'\n"
                "  exit 0\n"
                "fi\n"
                "exit 2\n"
            )
            gh.chmod(0o755)
            run_env = {**env, "PATH": str(bin_dir) + os.pathsep + env["PATH"],
                       "GH_STATE": str(state)}
            stopped = subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env={**run_env, "FLEET_FEEDBACK_REVIEW_STOP_AFTER": "issue-create"},
            )
            self.assertEqual(92, stopped.returncode)
            subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env=run_env, capture_output=True, text=True, check=True,
            )
            self.assertEqual(["created"], state.read_text().splitlines())
            self.assertEqual(1, len((feedback / ".fix-log.jsonl").read_text().splitlines()))

    def test_cluster_assignments_recur_and_close_only_on_complete_read(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback = root / ".fleet" / "feedback"
            feedback.mkdir(parents=True)
            base = {
                "id": "fix-001", "signature": "outside-regex", "status": "applied",
                "applied_at": "2026-12-01T00:00:00", "last_recurrence_at": None,
                "recurrence_count": 0,
            }
            (feedback / ".fix-log.jsonl").write_text(json.dumps(base) + "\n")
            decisions = root / "decisions.json"
            env = dict(os.environ, HOME=str(root))

            decisions.write_text(json.dumps({
                "now": "2026-12-10T00:00:00", "complete_read": False,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": []}],
            }))
            subprocess.run([sys.executable, str(ROOT / "review-fleet-feedback"),
                            "apply", "--decisions", str(decisions)], env=env, check=True,
                           capture_output=True)
            row = json.loads((feedback / ".fix-log.jsonl").read_text())
            self.assertEqual("applied", row["status"])

            decisions.write_text(json.dumps({
                "now": "2026-12-11T00:00:00", "complete_read": True,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": ["entry"],
                                         "last_seen": "2026-12-11T00:00:00"}],
            }))
            subprocess.run([sys.executable, str(ROOT / "review-fleet-feedback"),
                            "apply", "--decisions", str(decisions)], env=env, check=True,
                           capture_output=True)
            row = json.loads((feedback / ".fix-log.jsonl").read_text())
            self.assertEqual("recurring", row["status"])

            decisions.write_text(json.dumps({
                "now": "2026-12-18T00:00:00", "complete_read": True,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": []}],
            }))
            subprocess.run([sys.executable, str(ROOT / "review-fleet-feedback"),
                            "apply", "--decisions", str(decisions)], env=env, check=True,
                           capture_output=True)
            row = json.loads((feedback / ".fix-log.jsonl").read_text())
            self.assertEqual("closed", row["status"])

    def test_cross_repo_feedback_quote_is_proposal_in_both_directions(self):
        for target, other in (("engine", "jakildev/irreden"),
                              ("game", "jakildev/IrredenEngine")):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                manifest = root / "manifest.json"
                manifest.write_text(json.dumps({
                    "pass_id": "pass", "snapshot_at": "2026-12-20T00:00:00",
                    "marker": None, "entries": [{
                        "id": "incident", "role": "pool", "timestamp": "2026-12-19",
                        "text": f"## 2026-12-19 — snag\nFailure in {other} must not cross.\n",
                    }], "seed_reviewed": [], "remaining": 0,
                }))
                decisions = root / "decisions.json"
                decisions.write_text(json.dumps({"clusters": [{
                    "outcome": "file", "kind": "defect", "incident_entries": ["incident"],
                    "master_commit": "deadbeef", "master_check": "failed",
                    "issue_search": "none", "target_repo": target, "model": "opus",
                    "title": "failure", "body": f"Failure in {other} must not cross.",
                }]}))
                result = subprocess.run(
                    [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                     "--manifest", str(manifest), "--decisions", str(decisions), "--dry-run"],
                    env={**os.environ, "HOME": str(root)}, capture_output=True, text=True,
                    check=True,
                )
                verdict = json.loads(result.stdout)["decisions"][0]
                self.assertEqual("propose", verdict["effective"])
                self.assertIn("cross-repository", verdict["reason"])

    def test_issue_cap_carries_excess_cluster(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            manifest = root / "manifest.json"
            manifest.write_text(json.dumps({
                "pass_id": "pass", "snapshot_at": "2026-12-20T00:00:00",
                "marker": None, "entries": [], "seed_reviewed": [], "remaining": 0,
            }))
            row = {
                "outcome": "file", "kind": "defect", "incident_entries": ["incident"],
                "master_commit": "deadbeef", "master_check": "failed",
                "issue_search": "none", "target_repo": "game", "model": "opus",
                "title": "failure", "body": "Observed failure on master.",
            }
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [
                {**row, "name": "first"}, {**row, "name": "second"},
            ]}))
            result = subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions), "--dry-run"],
                env={**os.environ, "HOME": str(root),
                     "FLEET_FEEDBACK_REVIEW_MAX_ISSUES": "1"},
                capture_output=True, text=True, check=True,
            )
            verdicts = json.loads(result.stdout)["decisions"]
            self.assertEqual("file", verdicts[0]["effective"])
            self.assertEqual("carried", verdicts[1]["effective"])

    def test_cue_only_file_tasks_refuses_dispatch(self):
        with tempfile.TemporaryDirectory() as temp:
            result = subprocess.run(
                [sys.executable, str(ROOT / "review-fleet-feedback"),
                 "file-tasks", "--dry-run"],
                env={**os.environ, "HOME": temp, "FLEET_DISPATCH_ID": "dispatch"},
                capture_output=True, text=True,
            )
            self.assertEqual(2, result.returncode)
            self.assertIn("cue-only", result.stderr)


if __name__ == "__main__":
    unittest.main()
