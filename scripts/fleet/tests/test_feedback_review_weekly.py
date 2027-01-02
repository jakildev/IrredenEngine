#!/usr/bin/env python3
"""Hermetic coverage for weekly feedback identity, cadence, and filing gates."""

import importlib.machinery
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import types
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SUBJECT_EXISTS = (ROOT / "fleet_feedback_review.py").exists()
if SUBJECT_EXISTS:
    sys.path.insert(0, str(ROOT))
    import fleet_feedback_review as MODULE  # noqa: E402
else:
    MODULE = None

TOOL = ROOT / "review-fleet-feedback"

GH_STUB = """#!/usr/bin/env python3
import os, sys
argv = sys.argv[1:]
state = os.environ["GH_STATE"]
if argv[:2] == ["issue", "list"]:
    if os.path.isfile(state):
        with open(state, encoding="utf-8") as stream:
            if argv[argv.index("--search") + 1] in stream.read():
                print("https://example.test/issues/1")
    sys.exit(0)
if argv[:2] == ["issue", "create"]:
    with open(state, "w", encoding="utf-8") as stream:
        stream.write(argv[argv.index("--body") + 1] + "\\n")
    print("https://example.test/issues/1")
    sys.exit(0)
sys.exit(2)
"""


def hermetic_env(root, **extra):
    """The environment for every subprocess: the temp root is home on every
    platform, and a call that gets past a `gh` stub cannot authenticate."""
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("FLEET_", "GH_", "GITHUB_"))}
    gh_config = Path(root) / "hermetic-gh-config"
    gh_config.mkdir(exist_ok=True)
    env.update(HOME=str(root), USERPROFILE=str(root), GH_CONFIG_DIR=str(gh_config),
               GH_TOKEN="hermetic-test-invalid", GH_HOST="invalid.invalid")
    env.update(extra)
    return env


def load_tool(feedback_dir):
    """Import the tool in this process, pointed at `feedback_dir`."""
    name = "review_fleet_feedback_subject"
    loader = importlib.machinery.SourceFileLoader(name, str(TOOL))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    # Registered before exec so @dataclass can resolve cls.__module__.
    with mock.patch.dict(sys.modules, {name: module}):
        loader.exec_module(module)
    module.FEEDBACK_DIR = feedback_dir
    module.WEEKLY_LOCK = feedback_dir / ".review.lock"
    return module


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
                "## 2026-12-20 10:00 UTC — huge\n" + "x" * 120 + "\n",
                encoding="utf-8",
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
        ), encoding="utf-8")
        env = hermetic_env(root, FLEET_FEEDBACK_REVIEW_NOW="2026-12-20T12:00:00")
        output = root / "snapshot"
        result = subprocess.run(
            [sys.executable, str(TOOL),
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
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env={**env, "FLEET_FEEDBACK_REVIEW_STOP_AFTER": "fix-log"},
            )
            self.assertEqual(91, stopped.returncode)
            self.assertEqual("2026-12-13T12:00:00",
                             (feedback / ".last-reviewed").read_text().strip())
            original_pass = json.loads(manifest.read_text())["pass_id"]
            with (feedback / "pool.md").open("a", encoding="utf-8") as stream:
                stream.write("## 2026-12-20 — arrived during retry\nnew snag\n")
            retry_output = root / "snapshot-retry"
            subprocess.run(
                [sys.executable, str(TOOL),
                 "weekly-snapshot", "--output-dir", str(retry_output)],
                env=env, capture_output=True, text=True, check=True,
            )
            retry_manifest = retry_output / "manifest.json"
            self.assertEqual(original_pass, json.loads(retry_manifest.read_text())["pass_id"])
            subprocess.run(
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(retry_manifest), "--decisions", str(decisions)],
                env=env, capture_output=True, text=True, check=True,
            )
            self.assertEqual(1, len((feedback / ".fix-log.jsonl").read_text().splitlines()))
            self.assertEqual("2026-12-20T12:00:00",
                             (feedback / ".last-reviewed").read_text().strip())

    def test_issue_create_interruption_searches_row_before_retry(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback, manifest, env = self._cli_fixture(root)
            incident = json.loads(manifest.read_text())["entries"][0]["id"]
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [{
                "outcome": "file", "kind": "defect", "name": "broken-lane",
                "incident_entries": [incident], "master_commit": "deadbeef",
                "master_check": "reproduced", "issue_search": "none",
                "target_repo": "engine", "model": "opus", "title": "broken lane",
                "body": "Observed failure on master.", "paths": ["scripts/fleet/tool"],
            }]}))
            bin_dir = root / "bin"
            bin_dir.mkdir()
            state = root / "gh-state"
            gh = bin_dir / "gh"
            gh.write_text(GH_STUB, encoding="utf-8")
            gh.chmod(0o755)
            (bin_dir / "gh.bat").write_text('@echo off\npython3 "%~dp0gh" %*\n',
                                            encoding="utf-8")
            run_env = {**env, "PATH": str(bin_dir) + os.pathsep + env["PATH"],
                       "GH_STATE": str(state)}
            stopped = subprocess.run(
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env={**run_env, "FLEET_FEEDBACK_REVIEW_STOP_AFTER": "issue-create"},
            )
            self.assertEqual(92, stopped.returncode)
            with (feedback / "pool.md").open("a", encoding="utf-8") as stream:
                stream.write("## 2026-12-20 — later entry\nsecond incident\n")
            retry_output = root / "snapshot-retry"
            subprocess.run(
                [sys.executable, str(TOOL),
                 "weekly-snapshot", "--output-dir", str(retry_output)],
                env=run_env, capture_output=True, text=True, check=True,
            )
            subprocess.run(
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(retry_output / "manifest.json"),
                 "--decisions", str(decisions)],
                env=run_env, capture_output=True, text=True, check=True,
            )
            self.assertEqual(1, state.read_text().count("Feedback review row:"))
            self.assertEqual(1, len((feedback / ".fix-log.jsonl").read_text().splitlines()))

    def test_file_incidents_must_belong_to_snapshot(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            manifest = root / "manifest.json"
            manifest.write_text(json.dumps({
                "pass_id": "pass", "snapshot_at": "2026-12-20T00:00:00",
                "marker": None, "entries": [], "carried": [],
            }))
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [{
                "outcome": "file", "kind": "defect", "name": "unbacked",
                "incident_entries": ["missing"], "master_commit": "deadbeef",
                "master_check": "failed", "issue_search": "none",
                "target_repo": "engine", "model": "opus", "title": "failure",
                "body": "Observed failure on master.",
            }]}))
            result = subprocess.run(
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions), "--dry-run"],
                env=hermetic_env(root), capture_output=True, text=True,
                check=True,
            )
            verdict = json.loads(result.stdout)["decisions"][0]
            self.assertEqual("propose", verdict["effective"])
            self.assertIn("this snapshot", verdict["reason"])

    def test_gone_and_closed_covered_rows_record_applied_at(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback = root / ".fleet" / "feedback"
            feedback.mkdir(parents=True)
            manifest = root / "manifest.json"
            snapshot_at = "2026-12-20T00:00:00"
            manifest.write_text(json.dumps({
                "pass_id": "pass", "snapshot_at": snapshot_at, "marker": None,
                "entries": [], "seed_reviewed": [], "remaining": 0,
            }))
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"clusters": [
                {"outcome": "gone", "name": "gone", "master_commit": "deadbeef",
                 "master_check": "does not reproduce"},
                {"outcome": "covered", "name": "covered", "issue": "#1",
                 "issue_state": "closed"},
            ]}))
            subprocess.run(
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions)],
                env=hermetic_env(root), capture_output=True, text=True,
                check=True,
            )
            rows = [json.loads(line) for line in
                    (feedback / ".fix-log.jsonl").read_text().splitlines()]
            self.assertEqual([snapshot_at, snapshot_at], [row["applied_at"] for row in rows])

    def test_bump_records_only_entries_emitted_by_digest(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback = root / ".fleet" / "feedback"
            feedback.mkdir(parents=True)
            today = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M")
            path = feedback / "pool.md"
            path.write_text(f"## {today} — first\nfirst body\n", encoding="utf-8")
            result = subprocess.run(
                [sys.executable, str(TOOL), "digest"],
                env=hermetic_env(root), capture_output=True, text=True,
                check=True,
            )
            digest = root / "digest.json"
            digest.write_text(result.stdout)
            first_id = json.loads(result.stdout)["reviewed_entry_ids"][0]
            with path.open("a", encoding="utf-8") as stream:
                stream.write(f"## {today} — second\nsecond body\n")
            subprocess.run(
                [sys.executable, str(TOOL), "bump",
                 "--digest", str(digest)],
                env=hermetic_env(root), capture_output=True, text=True,
                check=True,
            )
            reviewed = MODULE.load_reviewed(feedback / ".reviewed-entries")
            all_ids = {entry.identity for entry in MODULE.read_entries(feedback)}
            self.assertEqual({first_id}, reviewed)
            self.assertEqual(2, len(all_ids))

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
            env = hermetic_env(root)

            decisions.write_text(json.dumps({
                "now": "2026-12-10T00:00:00", "complete_read": False,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": []}],
            }))
            subprocess.run([sys.executable, str(TOOL),
                            "apply", "--decisions", str(decisions)], env=env, check=True,
                           capture_output=True)
            row = json.loads((feedback / ".fix-log.jsonl").read_text())
            self.assertEqual("applied", row["status"])

            decisions.write_text(json.dumps({
                "now": "2026-12-11T00:00:00", "complete_read": True,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": ["entry"],
                                         "last_seen": "2026-12-11T00:00:00"}],
            }))
            subprocess.run([sys.executable, str(TOOL),
                            "apply", "--decisions", str(decisions)], env=env, check=True,
                           capture_output=True)
            row = json.loads((feedback / ".fix-log.jsonl").read_text())
            self.assertEqual("recurring", row["status"])

            decisions.write_text(json.dumps({
                "now": "2026-12-18T00:00:00", "complete_read": True,
                "cluster_assignments": [{"id": "fix-001", "entry_ids": []}],
            }))
            subprocess.run([sys.executable, str(TOOL),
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
                    [sys.executable, str(TOOL), "weekly-apply",
                     "--manifest", str(manifest), "--decisions", str(decisions), "--dry-run"],
                    env=hermetic_env(root),
                    capture_output=True, text=True, check=True,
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
                "marker": None, "entries": [{"id": "incident", "text": "incident"}],
                "seed_reviewed": [], "remaining": 0,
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
                [sys.executable, str(TOOL), "weekly-apply",
                 "--manifest", str(manifest), "--decisions", str(decisions), "--dry-run"],
                env=hermetic_env(root, FLEET_FEEDBACK_REVIEW_MAX_ISSUES="1"),
                capture_output=True, text=True, check=True,
            )
            verdicts = json.loads(result.stdout)["decisions"]
            self.assertEqual("file", verdicts[0]["effective"])
            self.assertEqual("carried", verdicts[1]["effective"])

    def test_cue_only_file_tasks_refuses_dispatch(self):
        with tempfile.TemporaryDirectory() as temp:
            result = subprocess.run(
                [sys.executable, str(TOOL),
                 "file-tasks", "--dry-run"],
                env=hermetic_env(temp, FLEET_DISPATCH_ID="dispatch"),
                capture_output=True, text=True,
            )
            self.assertEqual(2, result.returncode)
            self.assertIn("cue-only", result.stderr)

    def _write_proposal_log(self, fleet_home, **fields):
        log = fleet_home / "feedback" / ".fix-log.jsonl"
        log.parent.mkdir(parents=True)
        row = {"id": "fix-001", "status": "proposed", **fields}
        log.write_text(json.dumps(row) + "\n")
        return log

    def _drop_proposal(self, root, fleet_home):
        decisions = root / "decisions.json"
        decisions.write_text(json.dumps({"status_transitions": [{
            "id": "fix-001", "to": "dropped", "notes": "Owner declined",
        }]}))
        subprocess.run(
            [sys.executable, str(TOOL),
             "apply", "--decisions", str(decisions)],
            env=hermetic_env(root, FLEET_HOME=fleet_home),
            capture_output=True, text=True, check=True,
        )

    def test_apply_uses_fleet_home_and_leaves_home_log_unchanged(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            home_log = self._write_proposal_log(root / ".fleet")
            fleet_home = root / "separate-fleet-home"
            fleet_log = self._write_proposal_log(fleet_home)
            home_bytes = home_log.read_bytes()
            self._drop_proposal(root, str(fleet_home))
            self.assertEqual("dropped", json.loads(fleet_log.read_text())["status"])
            self.assertEqual(home_bytes, home_log.read_bytes())
            self.assertTrue((fleet_log.parent / ".review.lock").is_file())
            self.assertFalse((home_log.parent / ".review.lock").exists())

    def test_apply_preserves_unknown_fix_log_fields(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            extra = {"history": ["2026-12-01T00:00:00", None]}
            log = self._write_proposal_log(root / ".fleet", future_metadata=extra)
            self._drop_proposal(root, "")
            row = json.loads(log.read_text())
            self.assertEqual("dropped", row["status"])
            self.assertEqual(extra, row.get("future_metadata"))

    def test_digest_runs_without_fcntl(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / ".fleet" / "feedback").mkdir(parents=True)
            program = ("import runpy, sys; sys.modules['fcntl'] = None; "
                       "sys.argv = [sys.argv[1], 'digest']; "
                       "runpy.run_path(sys.argv[0], run_name='__main__')")
            result = subprocess.run(
                [sys.executable, "-c", program, str(TOOL)],
                env=hermetic_env(root), capture_output=True, text=True,
            )
            self.assertEqual(0, result.returncode, result.stderr)
            self.assertEqual(0, json.loads(result.stdout)["total_entries"])

    def test_windows_lock_retries_until_held_and_unlocks_the_same_byte(self):
        calls = []
        refusals = [OSError("held"), OSError("held")]

        def locking(fd, mode, count):
            calls.append((mode, os.lseek(fd, 0, os.SEEK_CUR), count))
            if mode == "lock" and refusals:
                raise refusals.pop()

        fake = types.SimpleNamespace(LK_LOCK="lock", LK_UNLCK="unlock", locking=locking)
        with tempfile.TemporaryDirectory() as temp:
            tool = load_tool(Path(temp))
            # A non-empty file: an append-mode handle starts past byte 0.
            tool.WEEKLY_LOCK.write_bytes(b"not empty")
            tool.IS_WINDOWS = True
            with mock.patch.dict(sys.modules, {"msvcrt": fake}):
                with tool.review_lock():
                    self.assertEqual([("lock", 0, 1)] * 3, calls)
            self.assertEqual([("lock", 0, 1)] * 3 + [("unlock", 0, 1)], calls)

    def test_apply_waits_for_the_review_lock(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback = root / ".fleet" / "feedback"
            feedback.mkdir(parents=True)
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"new_proposals": [
                {"signature": "waited", "proposal": "after the holder"}
            ]}), encoding="utf-8")
            tool = load_tool(feedback)
            with tool.review_lock():
                process = subprocess.Popen(
                    [sys.executable, str(TOOL), "apply", "--decisions", str(decisions)],
                    env=hermetic_env(root), stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE, text=True,
                )
                self.addCleanup(process.kill)
                with self.assertRaises(subprocess.TimeoutExpired):
                    process.wait(timeout=2)
                self.assertFalse((feedback / ".fix-log.jsonl").exists())
            _, stderr = process.communicate(timeout=60)
            self.assertEqual(0, process.returncode, stderr)
            rows = (feedback / ".fix-log.jsonl").read_text(encoding="utf-8").splitlines()
            self.assertEqual(["waited"], [json.loads(row)["signature"] for row in rows])

    def test_apply_keeps_non_ascii_text_outside_a_utf8_locale(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            feedback = root / ".fleet" / "feedback"
            feedback.mkdir(parents=True)
            log = feedback / ".fix-log.jsonl"
            log.write_text(json.dumps(
                {"id": "fix-001", "status": "proposed", "proposal": "old \u2192 row"},
                ensure_ascii=False) + "\n", encoding="utf-8")
            decisions = root / "decisions.json"
            decisions.write_text(json.dumps({"new_proposals": [
                {"signature": "arrow", "proposal": "new \u2192 row"}
            ]}, ensure_ascii=False), encoding="utf-8")
            result = subprocess.run(
                [sys.executable, str(TOOL), "apply", "--decisions", str(decisions)],
                env=hermetic_env(root, LC_ALL="C", PYTHONUTF8="0", PYTHONCOERCECLOCALE="0"),
                capture_output=True, text=True,
            )
            self.assertEqual(0, result.returncode, result.stderr)
            proposals = [json.loads(line)["proposal"]
                         for line in log.read_text(encoding="utf-8").splitlines()]
            self.assertEqual(["old \u2192 row", "new \u2192 row"], proposals)


if __name__ == "__main__":
    unittest.main()
