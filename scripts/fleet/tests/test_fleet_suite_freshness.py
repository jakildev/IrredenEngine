"""Tests for what master gained since a suite run, and the records of a held head."""

import contextlib
import io
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).parent.parent
sys.path.insert(0, str(ROOT))

import fleet_suite_freshness as subject  # noqa: E402

REPO = "owner/repo"
A, B, C, D = ("a" * 40, "b" * 40, "c" * 40, "d" * 40)


class History(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "repo"
        self.root.mkdir()
        self.env = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1",
                    "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
                    "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"}
        self.git("init", "-q", "-b", "master")
        self.base = self.commit("base", {"one": "1\n", "two": "2\n"})

    def git(self, *args, cwd=None):
        return subprocess.run(["git", *args], cwd=cwd or self.root, env=self.env, check=True,
                              capture_output=True, text=True).stdout.strip()

    def commit(self, message, files):
        for name, text in files.items():
            (self.root / name).write_text(text, encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", message)
        return self.git("rev-parse", "HEAD")

    def changes(self, base, tip, clone=None):
        return subject.master_changes(clone or self.root, base, tip,
                                      time.monotonic() + 60, self.env)

    def test_each_commit_after_the_base_is_listed_with_its_paths(self):
        first = self.commit("edit one (#12)", {"one": "x\n"})
        second = self.commit("undo one", {"one": "1\n"})
        self.git("mv", "two", "three")
        third = self.commit("move two (#13)", {})
        self.assertEqual(self.changes(self.base, third), [
            {"commit": third, "parent": second, "pr": 13, "paths": ["three", "two"]},
            {"commit": second, "parent": first, "pr": None, "paths": ["one"]},
            {"commit": first, "parent": self.base, "pr": 12, "paths": ["one"]}])
        self.assertEqual(self.changes(third, third), [])

    def test_a_base_off_masters_own_line_has_no_answer(self):
        self.git("checkout", "-q", "-b", "side")
        side = self.commit("side", {"side": "s\n"})
        self.git("checkout", "-q", "master")
        self.commit("main", {"one": "x\n"})
        self.git("merge", "-q", "--no-ff", "side", "-m", "Merge pull request #9 from o/side")
        tip = self.git("rev-parse", "HEAD")
        self.assertIsNone(self.changes(side, tip))
        self.assertIsNone(self.changes(D, tip))
        self.assertEqual((self.changes(self.base, tip)[0]["pr"],
                          self.changes(self.base, tip)[0]["paths"]), (9, ["side"]))

    def test_a_shallow_clone_is_an_error(self):
        tip = self.commit("edit", {"one": "x\n"})
        clone = self.root.parent / "shallow"
        self.git("clone", "-q", "--depth", "1", self.root.as_uri(), str(clone))
        with self.assertRaises(subject.FreshnessError):
            self.changes(tip, tip, clone)

    def test_shared_changes_name_their_paths_and_authors(self):
        rows = [{"commit": A, "pr": 7, "paths": ["x", "y"]},
                {"commit": B, "pr": None, "paths": ["x"]}, {"commit": C, "pr": 8, "paths": ["z"]}]
        shared = subject.shared_changes(rows, ["x", "y"])
        self.assertEqual(subject.describe(shared),
                         f"x, y: changed by #7 ({A[:9]}), {B[:9]}")


class RecordCase(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.state = Path(temp.name)
        self.records = subject.Records(self.state, REPO)

    def hold(self, number=5, head=A, **over):
        return self.records.write_hold({"pr": number, "head": head, "refresh": True,
                                        "owner": "", "reason": "r", **over})

    def refresh(self, number, old, new):
        self.records.intend(number, old, new)
        self.records.pushed(number)


class RecordFiles(RecordCase):
    def test_a_hold_keeps_its_first_time_until_the_head_changes(self):
        with mock.patch.object(subject.reading, "_utc_now", side_effect=["t1", "t2", "t3"]):
            self.assertEqual(self.hold()["since"], "t1")
            self.assertEqual(self.hold(reason="other")["since"], "t1")
            self.assertEqual(self.hold(head=B)["since"], "t2")

    def test_an_intended_push_counts_until_the_branch_shows_it_never_landed(self):
        self.records.intend(5, A, B)
        self.assertEqual(self.records.refreshes(5), 1)
        self.records.settle(5, A)
        self.assertEqual(self.records.refreshes(5), 0)
        self.records.intend(5, A, B)
        self.records.settle(5, C)
        self.assertEqual((self.records.refreshes(5), self.records.pushes(5)["pending"]), (1, None))

    def test_failures_are_counted_for_one_head(self):
        for _ in range(2):
            self.records.failed(5, A)
        self.assertEqual((self.records.failures(5, A), self.records.failures(5, B)), (2, 0))
        self.records.failed(5, B)
        self.assertEqual((self.records.failures(5, A), self.records.failures(5, B)), (0, 1))

    def test_a_damaged_file_is_an_error_and_forget_removes_both(self):
        self.hold()
        self.refresh(5, A, B)
        self.records.pushes_path(5).write_text("{", encoding="utf-8")
        with self.assertRaises(subject.FreshnessError):
            self.records.refreshes(5)
        self.records.forget(5)
        self.assertEqual((self.records.holds(), self.records.refreshes(5)), ({}, 0))


class Requests(RecordCase):
    def ask(self, head=A, reason="", state="done", write=True):
        shapes = [{"number": 5, "headRefOid": head, "headRefName": "b", "reason": reason}]
        return subject.tier0_requests(self.records, shapes, lambda _head: state, write=write)

    def test_a_live_hold_is_ready(self):
        self.hold()
        self.hold(number=6)
        self.assertEqual(self.ask(), ([(5, "b", A)], []))

    def test_an_answered_hold_asks_nothing_and_stands_for_its_head_alone(self):
        self.records.answer_hold(5, A)
        self.assertEqual(self.records.holds(), {})
        for held in (A, B):
            with self.subTest(held=held):
                self.hold(head=held, owner="push it", paths=["x"])
                self.assertEqual(self.records.hold_on(5, A)["paths"], ["x"])
                self.records.answer_hold(5, A)
                self.assertEqual(self.ask(), ([], []))
                answered = self.records.hold_on(5, A)
                self.assertEqual((answered["paths"], answered["owner"]), (["x"], ""))
                self.assertIsNone(self.records.hold_on(5, B))
                self.records.answer_hold(5, B)
                self.assertEqual(self.records.hold_on(5, A), answered)
                self.hold()
                self.assertIsNotNone(self.records.hold_on(5, B))

    def test_a_hold_that_asks_nothing_of_this_head_is_silent(self):
        self.hold()
        self.assertEqual(self.ask(head=B), ([], []))
        self.hold(refresh=False)
        self.assertEqual(self.ask(), ([], []))

    def test_each_reason_to_wait_is_named(self):
        self.hold()
        for over, why in (({"reason": "a live claim"}, "a live claim"),
                          ({"state": "unfinished"}, "unfinished run")):
            with self.subTest(why):
                ready, notes = self.ask(**over)
                self.assertEqual(ready, [])
                self.assertIn(why, notes[0])
        for _ in range(subject.MAX_FAILURES):
            self.records.failed(5, A)
        self.assertIn("refreshes of this head failed", self.ask()[1][0])

    def test_two_pushes_are_the_last_whatever_the_head(self):
        self.refresh(5, C, D)
        self.hold()
        self.assertEqual(len(self.ask()[0]), 1)
        self.refresh(5, D, A)
        ready, notes = self.ask()
        self.assertEqual(ready, [])
        self.assertIn("refreshed 2 times already", notes[0])

    def test_a_preview_settles_nothing(self):
        self.hold()
        self.records.intend(5, A, B)
        self.ask(write=False)
        self.assertIsNotNone(self.records.pushes(5)["pending"])
        self.ask()
        self.assertIsNone(self.records.pushes(5)["pending"])

    def test_the_command_line_prints_requests_and_fails_on_an_unread_record(self):
        shape = {"number": 5, "headRefOid": A, "headRefName": "b", "reason": ""}

        def call(*args):
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                code = subject.main([args[0], "--state-dir", str(self.state), "--repo", REPO,
                                     *args[1:]])
            return code, out.getvalue()
        with mock.patch.object(subject.fleet_gate_reader, "shape_repo",
                               return_value=[shape]) as shapes, \
                mock.patch.object(subject.fleet_gate_reader, "run_state", return_value="done"):
            self.assertEqual(call("requests"), (0, ""))
            shapes.assert_not_called()
            self.hold()
            self.assertEqual(call("requests"), (0, f"refresh\t5\tb\t{A}\n"))
            self.assertEqual(call("intend", "--pr", "5", "--from", A, "--to", B)[0], 0)
            self.assertEqual(call("pushed", "--pr", "5")[0], 0)
            self.assertEqual(call("failed", "--pr", "5", "--from", A)[0], 0)
            self.assertEqual((self.records.refreshes(5), self.records.failures(5, A)), (1, 1))
            self.records.hold_path(5).write_text("[]", encoding="utf-8")
            self.assertEqual(call("requests"), (1, ""))


if __name__ == "__main__":
    unittest.main()
