"""Hermetic exact-tree master-reading cases."""

import importlib.util
import os
import subprocess
import sys
import tempfile
import time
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
if [[ "$name" == "test_fleet_test_subjects.py" && -f subject-under-test \
      && ! -f subject-registered ]]; then
    printf '%s\n' "RUN   $name" "FAIL  $name (exit 1)" \
        "run_all.sh: 1 suite(s) — 0 passed, 1 failed, 0 skipped"
    echo "run_all.sh: failed: $name" >&2
    exit 1
fi
if [[ -f probe-fail ]]; then
    printf '%s\n' "RUN   $name" "FAIL  $name (exit 1)" \
        "run_all.sh: 1 suite(s) — 0 passed, 1 failed, 0 skipped"
    echo "run_all.sh: failed: $name" >&2
    exit 1
fi
printf '%s\n' "RUN   $name" "PASS  $name" \
    "run_all.sh: 1 suite(s) — 1 passed, 0 failed, 0 skipped"
"""


LISTED = "run_all.sh: failed: test_probe.py\n"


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

    def commit(
        self,
        message,
        *,
        failing=False,
        slow=False,
        name="test_probe.py",
        subject=False,
    ):
        tests = self.seed / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True, exist_ok=True)
        (tests / "run_all.sh").write_text(RUNNER, encoding="utf-8")
        (tests / "tier_fast.txt").write_text(f"{name}\n", encoding="utf-8")
        (self.seed / "suite-name").write_text(name, encoding="utf-8")
        if subject:
            (self.seed / "subject-under-test").write_text("tracked\n", encoding="utf-8")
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

    def test_every_phase_receives_one_absolute_deadline(self):
        now = [10.0]
        deadlines = []

        def clock():
            return now[0]

        def runner(args, cwd, deadline, env, _clock):
            if "--tier" in args or "--only" in args:
                self.assertEqual(env["IR_SUITE_SLOTS"], "0")
            else:
                self.assertEqual(env["IR_SUITE_SLOTS"], "1")
            deadlines.append(deadline)
            now[0] += 1
            if args[:2] == ["git", "clone"]:
                clone = Path(args[-1])
                tests = clone / "scripts" / "fleet" / "tests"
                tests.mkdir(parents=True)
                (tests / "tier_fast.txt").write_text("test_probe.py\n")
                return subprocess.CompletedProcess(args, 0, "", "")
            if args[:3] == ["git", "rev-parse", "HEAD^{tree}"]:
                return subprocess.CompletedProcess(args, 0, "tree\n", "")
            if "--tier" in args:
                output = "FAIL  test_probe.py (exit 1)\n"
                return subprocess.CompletedProcess(args, 1, output, LISTED)
            if "--only" in args:
                output = "FAIL  test_probe.py (exit 1)\n"
                return subprocess.CompletedProcess(args, 1, output, "")
            return subprocess.CompletedProcess(args, 0, "", "")

        result = reading.take_reading(
            reading.ENGINE_REPO,
            "a" * 40,
            "fixture.invalid/repo.git",
            self.fleet,
            deadline_seconds=100,
            runner=runner,
            clock=clock,
            env={"IR_SUITE_SLOTS": "1"},
        )
        self.assertEqual(result["verdict"], "red")
        self.assertGreaterEqual(len(deadlines), 7)
        self.assertEqual(set(deadlines), {105.0})

    def test_timeout_kills_descendants_outside_the_parent_process_group(self):
        if os.name == "nt":
            self.skipTest("POSIX process-group regression")
        pid_file = self.root / "child.pid"
        survived = self.root / "child-survived"
        child_script = (
            "import pathlib, time; time.sleep(1.5); "
            f"pathlib.Path({str(survived)!r}).touch()"
        )
        script = (
            "import pathlib, subprocess, sys, time; "
            f"child=subprocess.Popen([sys.executable, '-c', {child_script!r}], "
            "start_new_session=True); "
            f"pathlib.Path({str(pid_file)!r}).write_text(str(child.pid)); "
            "time.sleep(60)"
        )
        started = time.monotonic()
        result = reading._run_process(
            [sys.executable, "-c", script],
            self.root,
            time.monotonic() + 0.5,
            dict(os.environ),
        )
        self.assertEqual(result.returncode, 124)
        self.assertLess(time.monotonic() - started, 6)
        self.assertTrue(pid_file.is_file())
        time.sleep(2)
        self.assertFalse(survived.exists())

    def test_timeout_kills_orphaned_process_group_members(self):
        if os.name == "nt":
            self.skipTest("POSIX process-group regression")
        pid_file = self.root / "orphan.pid"
        survived = self.root / "orphan-survived"
        command = f"(sleep 1.5; touch {survived}) & echo $! > {pid_file}"
        result = reading._run_process(
            ["bash", "-c", command],
            self.root,
            time.monotonic() + 0.5,
            dict(os.environ),
        )
        self.assertEqual(result.returncode, 124)
        self.assertTrue(pid_file.is_file())
        time.sleep(2)
        self.assertFalse(survived.exists())

    def test_non_utf8_process_output_is_replaced(self):
        result = reading._run_process(
            [sys.executable, "-c", "import os; os.write(1, b'bad\\xff\\n')"],
            self.root,
            time.monotonic() + 5,
            dict(os.environ),
        )
        self.assertEqual(result.returncode, 0)
        self.assertIn("\ufffd", result.stdout)

    def test_tree_without_fast_manifest_is_not_applicable(self):
        commit = run("git", "rev-parse", "HEAD", cwd=self.seed)
        result = self.take(commit)
        self.assertEqual(result["verdict"], "not-applicable")

    def test_incident_replay_names_the_suite_that_only_the_combined_tree_breaks(self):
        merge_a = self.commit("merge A", subject=True)
        self.assertEqual(self.take(merge_a)["verdict"], "green")
        merge_b = self.commit(
            "merge B", name="test_fleet_test_subjects.py"
        )
        result = self.take(merge_b)
        self.assertEqual(result["verdict"], "red")
        self.assertEqual(result["failed_suites"], ["test_fleet_test_subjects.py"])

    def test_tree_reuse_does_not_carry_incident_delivery_to_another_commit(self):
        original = self.commit("red", failing=True)
        self.assertEqual(self.take(original)["verdict"], "red")
        reading.mark_delivered(self.fleet, reading.ENGINE_REPO, original, 77)
        run("git", "commit", "--allow-empty", "-m", "same tree", cwd=self.seed)
        reused_commit = run("git", "rev-parse", "HEAD", cwd=self.seed)
        run("git", "push", "origin", "HEAD:master", cwd=self.seed)
        reused = self.take(reused_commit)
        self.assertEqual(reused["verdict"], "red")
        self.assertIsNone(reused["delivered_issue"])

    def test_stale_index_lock_is_removed_before_reset(self):
        first = self.commit("first")
        self.assertEqual(self.take(first)["verdict"], "green")
        clone, _records, _commits = reading.reading_paths(
            self.fleet, reading.ENGINE_REPO
        )
        (clone / ".git" / "index.lock").write_text("stale\n", encoding="utf-8")
        run("git", "commit", "--allow-empty", "-m", "second", cwd=self.seed)
        second = run("git", "rev-parse", "HEAD", cwd=self.seed)
        run("git", "push", "origin", "HEAD:master", cwd=self.seed)
        self.assertEqual(self.take(second)["verdict"], "green")
        self.assertFalse((clone / ".git" / "index.lock").exists())

    def test_fetch_and_reset_failures_are_unread(self):
        for phase in ("fetch", "reset"):
            with self.subTest(phase=phase):
                commit = self.commit(f"{phase} failure", name=f"test_{phase}.py")

                def runner(args, cwd, deadline, env, clock):
                    if args[:2] == ["git", phase]:
                        return subprocess.CompletedProcess(args, 1, "", f"{phase} failed")
                    return reading._run_process(args, cwd, deadline, env, clock)

                result = self.take(commit, runner=runner)
                self.assertEqual(result["verdict"], "unread")
                self.assertIn(phase, result["error"])

    def test_unusable_runner_results_are_unread(self):
        probe = "FAIL  test_probe.py (exit 1)\n"
        cases = {
            "exit-two": (2, "runner error\n", ""),
            "timed-out": (1, "FAIL  test_probe.py (timed out after 30s)\n", LISTED),
            "mutated": (1, "FAIL  test_probe.py (mutated host worktree)\n", LISTED),
            "unknown-kind": (1, probe + "FAIL  test_new.sh (a new kind)\n",
                             "run_all.sh: failed: test_probe.py test_new.sh\n"),
            "listed-only": (1, probe, "run_all.sh: failed: test_probe.py test_new.sh\n"),
            "no-list": (1, probe, ""),
        }
        for name, (returncode, output, errors) in cases.items():
            with self.subTest(name=name):
                commit = self.commit(name, name=f"test_{name}.py")

                def runner(args, cwd, deadline, env, clock):
                    if "--only" in args:
                        confirmation = "FAIL  test_probe.py (exit 1)\n"
                        return subprocess.CompletedProcess(args, 1, confirmation, "")
                    if "--tier" in args:
                        return subprocess.CompletedProcess(args, returncode, output, errors)
                    return reading._run_process(args, cwd, deadline, env, clock)

                self.assertEqual(self.take(commit, runner=runner)["verdict"], "unread")

    def test_a_red_record_with_no_complete_failure_list_is_read_again(self):
        commit = self.commit("red", failing=True)
        record = self.take(commit)
        self.assertTrue(reading.record_covers(record, record["suites"]))
        del record["failures_complete"]
        self.assertFalse(reading.record_covers(record, record["suites"]))
        reading.write_tree_record(self.fleet, reading.ENGINE_REPO, record)
        self.assertTrue(self.take(commit)["failures_complete"])

    def test_failure_that_passes_confirmation_is_unread(self):
        commit = self.commit("transient failure")

        def runner(args, cwd, deadline, env, clock):
            if "--tier" in args:
                output = "FAIL  test_probe.py (exit 1)\n"
                return subprocess.CompletedProcess(args, 1, output, LISTED)
            if "--only" in args:
                return subprocess.CompletedProcess(args, 0, "PASS  test_probe.py\n", "")
            return reading._run_process(args, cwd, deadline, env, clock)

        self.assertEqual(self.take(commit, runner=runner)["verdict"], "unread")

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

    def test_new_commit_restarts_unread_count(self):
        state = self.root / "state"
        alerts = self.root / "alerts"
        for expected in (1, 2):
            self.assertEqual(
                reading.update_unread_streak(
                    state, alerts, reading.ENGINE_REPO, "a" * 40, True
                ),
                expected,
            )
        self.assertEqual(
            reading.update_unread_streak(
                state, alerts, reading.ENGINE_REPO, "b" * 40, True
            ),
            1,
        )


if __name__ == "__main__":
    unittest.main()
