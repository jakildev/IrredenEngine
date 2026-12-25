"""Hermetic exact-tree master-reading cases."""

import importlib.util
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SUBJECT = ROOT / "fleet" / "fleet_master_reading.py"
SPEC = importlib.util.spec_from_file_location("fleet_master_reading_subject", SUBJECT)
reading = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(reading)

RUNNER = """#!/usr/bin/env bash
set -u
name="test_probe.py"
if [[ -f suite-name ]]; then name=$(cat suite-name); fi
if [[ -f slow ]]; then sleep 5; fi
if [[ -f probe-fail ]]; then
    printf '%s\n' "RUN   $name" "FAIL  $name (exit 1)" \
        "run_all.sh: 1 suite(s) — 0 passed, 1 failed, 0 skipped"
    exit 1
fi
printf '%s\n' "RUN   $name" "PASS  $name" \
    "run_all.sh: 1 suite(s) — 1 passed, 0 failed, 0 skipped"
"""


def run(*args, cwd=None):
    return subprocess.run(
        list(args), cwd=cwd, check=True, capture_output=True, text=True
    ).stdout.strip()


class MasterReadingCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.remote = self.root / "remote.git"
        self.seed = self.root / "seed"
        self.pane = self.root / "pane"
        self.fleet = self.root / "fleet"
        run("git", "init", "--bare", str(self.remote), cwd=self.root)
        run("git", "clone", str(self.remote), str(self.seed), cwd=self.root)
        run("git", "config", "user.name", "Fixture", cwd=self.seed)
        run("git", "config", "user.email", "fixture@example.invalid", cwd=self.seed)
        (self.seed / "README.md").write_text("fixture\n", encoding="utf-8")
        run("git", "add", ".", cwd=self.seed)
        run("git", "commit", "-m", "initial", cwd=self.seed)
        run("git", "push", "origin", "HEAD:master", cwd=self.seed)
        run("git", "worktree", "add", str(self.pane), "HEAD", cwd=self.seed)

    def commit(self, message, *, failing=False, slow=False, name="test_probe.py"):
        tests = self.seed / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True, exist_ok=True)
        (tests / "run_all.sh").write_text(RUNNER, encoding="utf-8")
        (tests / "tier_fast.txt").write_text(f"{name}\n", encoding="utf-8")
        (self.seed / "suite-name").write_text(name, encoding="utf-8")
        for marker, active in (("probe-fail", failing), ("slow", slow)):
            path = self.seed / marker
            if active:
                path.write_text("1\n", encoding="utf-8")
            elif path.exists():
                path.unlink()
        run("git", "add", "-A", cwd=self.seed)
        run("git", "commit", "-m", message, cwd=self.seed)
        run("git", "push", "origin", "HEAD:master", cwd=self.seed)
        return run("git", "rev-parse", "HEAD", cwd=self.seed)

    def snapshot(self, checkout):
        return (
            run("git", "rev-parse", "HEAD", cwd=checkout),
            run("git", "status", "--porcelain", cwd=checkout),
        )

    def take(self, commit, **kwargs):
        return reading.take_reading(
            reading.ENGINE_REPO,
            commit,
            str(self.remote),
            self.fleet,
            env={"PATH": os.environ.get("PATH", "")},
            **kwargs,
        )

    def test_owned_clone_reads_exact_tree_without_touching_shared_checkouts(self):
        commit = self.commit("green")
        before = (self.snapshot(self.seed), self.snapshot(self.pane))
        result = self.take(
            commit, reference_repo=reading.reference_repository(self.seed)
        )
        self.assertEqual(result["verdict"], "green")
        self.assertEqual((self.snapshot(self.seed), self.snapshot(self.pane)), before)
        clone, _records, _commits = reading.reading_paths(
            self.fleet, reading.ENGINE_REPO
        )
        self.assertEqual(run("git", "rev-parse", "HEAD", cwd=clone), commit)
        self.assertNotEqual(
            run(
                "git", "rev-parse", "--path-format=absolute", "--git-common-dir", cwd=clone
            ),
            run(
                "git", "rev-parse", "--path-format=absolute", "--git-common-dir", cwd=self.seed
            ),
        )
        self.assertFalse((clone / ".git" / "objects" / "info" / "alternates").exists())

    def test_ordinary_failure_must_repeat_and_is_recorded_by_suite_name(self):
        commit = self.commit("red", failing=True)
        result = self.take(commit)
        self.assertEqual(result["verdict"], "red")
        self.assertEqual(result["failed_suites"], ["test_probe.py"])
        self.assertIsNone(result["delivered_issue"])
        delivered = reading.mark_delivered(
            self.fleet, reading.ENGINE_REPO, commit, 77
        )
        self.assertEqual(delivered["delivered_issue"], 77)

    def test_deadline_is_end_to_end_and_an_unread_clone_can_retry(self):
        slow = self.commit("slow", slow=True)
        result = self.take(slow, deadline_seconds=0.2)
        self.assertEqual(result["verdict"], "unread")
        self.assertLess(result["elapsed_seconds"], 2)
        healthy = self.commit("healthy")
        self.assertEqual(self.take(healthy)["verdict"], "green")

    def test_tree_without_fast_manifest_is_not_applicable(self):
        commit = run("git", "rev-parse", "HEAD", cwd=self.seed)
        result = self.take(commit)
        self.assertEqual(result["verdict"], "not-applicable")

    def test_incident_replay_names_the_suite_that_only_the_combined_tree_breaks(self):
        merge_a = self.commit("merge A")
        self.assertEqual(self.take(merge_a)["verdict"], "green")
        merge_b = self.commit(
            "merge B", failing=True, name="test_fleet_test_subjects.py"
        )
        result = self.take(merge_b)
        self.assertEqual(result["verdict"], "red")
        self.assertEqual(result["failed_suites"], ["test_fleet_test_subjects.py"])

    def test_unread_escalates_on_three_and_a_reading_clears_state(self):
        state = self.root / "state"
        alerts = self.root / "alerts"
        logs = []
        for expected in (1, 2, 3, 4):
            self.assertEqual(
                reading.update_unread_streak(
                    state,
                    alerts,
                    reading.ENGINE_REPO,
                    "a" * 40,
                    True,
                    logger=logs.append,
                ),
                expected,
            )
        alert = alerts / "fleet-automerge-unread-jakildev_IrredenEngine"
        self.assertTrue(alert.exists())
        self.assertEqual(len(logs), 1)
        self.assertEqual(
            reading.update_unread_streak(
                state, alerts, reading.ENGINE_REPO, "a" * 40, False
            ),
            0,
        )
        self.assertFalse(alert.exists())


if __name__ == "__main__":
    unittest.main()
