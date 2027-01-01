"""Hermetic merge-tree readings and collision search for fleet_trial_merge."""

import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SUBJECT = ROOT / "fleet_trial_merge.py"
if not SUBJECT.is_file():
    print("SKIP: fleet_trial_merge.py subject absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(ROOT))
import fleet_master_reading as master_reading  # noqa: E402
import fleet_trial_merge as trial  # noqa: E402

RUNNER = """#!/usr/bin/env bash
set -u
name=test_probe.sh
[[ "${1:-}" == --only ]] && name=$2
if [[ -n "${FLEET_TRIAL_COUNT:-}" ]]; then
  printf 'run\\n' >> "$FLEET_TRIAL_COUNT"
fi
if [[ ! -f "$(dirname "$0")/$name" ]]; then
  echo 'run_all.sh: no suites matched' >&2
  exit 1
fi
failed=0
if [[ -f checker && -f subject ]] && ! grep -qx subject registry; then
  failed=1
fi
if [[ -f mode-cap ]] && (( $(wc -c < cap.txt) > 12000 )); then
  failed=1
fi
if (( failed )); then
  printf 'FAIL  %s (exit 1)\\n' "$name"
  printf 'run_all.sh: failed: %s\\n' "$name" >&2
  exit 1
fi
printf 'PASS  %s\\n' "$name"
printf 'run_all.sh: 1 suite(s) — 1 passed, 0 failed, 0 skipped\\n'
"""


class TrialMergeCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.repo = self.root / "repo"
        self.repo.mkdir()
        self.fleet = self.root / "fleet"
        self.count = self.root / "runs"
        self.env = dict(os.environ, FLEET_TRIAL_COUNT=str(self.count))
        self.git("init", "-b", "master")
        self.git("config", "user.name", "fleet test")
        self.git("config", "user.email", "fleet-test@invalid")
        tests = self.repo / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True)
        (tests / "run_all.sh").write_text(RUNNER, encoding="utf-8")
        (tests / "run_all.sh").chmod(0o755)
        (tests / "tier_fast.txt").write_text("test_probe.sh\n", encoding="utf-8")
        (tests / "test_probe.sh").write_text("", encoding="utf-8")
        (self.repo / "registry").write_text("", encoding="utf-8")
        self.commit("base")
        self.base = self.rev("HEAD")

    def tearDown(self):
        self.temp.cleanup()

    def git(self, *args, check=True):
        return subprocess.run(
            ["git", *args], cwd=self.repo, text=True, capture_output=True, check=check
        )

    def commit(self, message):
        self.git("add", "-A")
        self.git("commit", "-m", message)
        return self.rev("HEAD")

    def rev(self, ref):
        return self.git("rev-parse", ref).stdout.strip()

    def checkout(self, branch, start=None):
        args = ["checkout", "-B", branch]
        if start:
            args.append(start)
        self.git(*args)

    def take(self, head, tip):
        return trial.take_trial(
            "example/repo",
            head,
            tip,
            str(self.repo),
            self.fleet,
            env=self.env,
        )

    def test_pair_one_fails_only_on_the_trial_and_reuses_the_tree(self):
        self.checkout("master-side", self.base)
        (self.repo / "subject").write_text("present\n", encoding="utf-8")
        tip = self.commit("add subject")
        self.checkout("head-side", self.base)
        (self.repo / "checker").write_text("enabled\n", encoding="utf-8")
        head = self.commit("add checker")

        self.assertEqual(self.take(self.base, tip)["verdict"], "green")
        self.assertEqual(self.take(head, self.base)["verdict"], "green")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "red")
        self.assertEqual(result["failed_suites"], ["test_probe.sh"])
        found = trial.find_collision(
            "example/repo",
            head,
            tip,
            result["failed_suites"],
            str(self.repo),
            self.fleet,
            env=self.env,
        )
        self.assertEqual(found, tip)
        first_runs = self.count.read_text(encoding="utf-8").count("run\n")
        reused = self.take(head, tip)
        self.assertTrue(reused["reused"])
        self.assertEqual(self.count.read_text(encoding="utf-8").count("run\n"), first_runs)

    def test_pair_two_bisects_twelve_first_parent_commits(self):
        self.checkout("cap-base", self.base)
        (self.repo / (".git" + "attributes")).write_text(
            "cap.txt merge=union\n", encoding="utf-8"
        )
        (self.repo / "mode-cap").write_text("enabled\n", encoding="utf-8")
        (self.repo / "cap.txt").write_text("x" * 11966 + "\n", encoding="utf-8")
        cap_base = self.commit("cap base")

        self.checkout("master-side", cap_base)
        collision = None
        for index in range(12):
            (self.repo / f"step-{index}").write_text(f"{index}\n", encoding="utf-8")
            if index == 6:
                with (self.repo / "cap.txt").open("a", encoding="utf-8") as handle:
                    handle.write("m" * 14 + "\n")
            sha = self.commit(f"master step {index}")
            if index == 6:
                collision = sha
        tip = self.rev("HEAD")
        self.assertEqual((self.repo / "cap.txt").stat().st_size, 11982)

        self.checkout("head-side", cap_base)
        with (self.repo / "cap.txt").open("a", encoding="utf-8") as handle:
            handle.write("h" * 23 + "\n")
        head = self.commit("head adds 24 bytes")
        self.assertEqual((self.repo / "cap.txt").stat().st_size, 11991)

        self.assertEqual(self.take(cap_base, tip)["verdict"], "green")
        self.assertEqual(self.take(head, cap_base)["verdict"], "green")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "red")
        clone, _records, _commits = master_reading.reading_paths(
            self.fleet, "example/repo"
        )
        self.assertEqual((clone / "cap.txt").stat().st_size, 12006)
        found = trial.find_collision(
            "example/repo",
            head,
            tip,
            result["failed_suites"],
            str(self.repo),
            self.fleet,
            env=self.env,
        )
        self.assertEqual(found, collision)

    def test_partial_record_does_not_answer_the_full_tier(self):
        self.checkout("master-side", self.base)
        (self.repo / "tip-file").write_text("tip\n", encoding="utf-8")
        tip = self.commit("unchanged tip")
        self.checkout("head-side", self.base)
        (self.repo / "head-file").write_text("head\n", encoding="utf-8")
        head = self.commit("head")
        first = self.take(head, tip)
        tree = first["tree"]
        partial = dict(first, verdict="green", suites=["only-one-of-three.py"])
        master_reading.write_tree_record(self.fleet, "example/repo", partial)
        before = self.count.read_text(encoding="utf-8").count("run\n")
        result = self.take(head, tip)
        after = self.count.read_text(encoding="utf-8").count("run\n")
        self.assertEqual(result["verdict"], "green")
        self.assertGreater(after, before)
        self.assertIn("test_probe.sh", result["suites"])
        self.assertEqual(result["tree"], tree)

    def suites(self, commit, names, head=None, **over):
        return trial.read_suites("example/repo", commit, names, str(self.repo), self.fleet,
                                 head=head, env=self.env, **over)

    def skewed_pair(self):
        """`(head, tip)` that fail test_probe.sh only when merged, with a suite
        outside the tier that behaves the same way."""
        (self.repo / "scripts/fleet/tests/test_probe.sh").write_text("", encoding="utf-8")
        (self.repo / "scripts/fleet/tests/test_outside.sh").write_text("", encoding="utf-8")
        base = self.commit("suites")
        self.checkout("master-side", base)
        (self.repo / "subject").write_text("present\n", encoding="utf-8")
        tip = self.commit("add subject")
        self.checkout("head-side", base)
        (self.repo / "checker").write_text("enabled\n", encoding="utf-8")
        return self.commit("add checker"), tip

    def runs(self):
        return self.count.read_text(encoding="utf-8").count("run\n") if self.count.exists() else 0

    def test_named_suites_are_read_on_a_commit_and_on_a_merged_tree_once(self):
        head, tip = self.skewed_pair()
        names = ["test_outside.sh", "test_gone.sh"]
        self.assertEqual(self.suites(tip, names),
                         {"test_outside.sh": "pass", "test_gone.sh": "absent"})
        self.assertEqual(self.suites(tip, names, head=head),
                         {"test_outside.sh": "fail", "test_gone.sh": "absent"})
        before = self.runs()
        self.assertEqual(self.suites(tip, names, head=head)["test_outside.sh"], "fail")
        self.assertEqual(self.runs(), before)

    def test_named_suites_are_never_the_trees_full_reading(self):
        head, tip = self.skewed_pair()
        self.suites(tip, ["test_probe.sh"])
        self.assertIsNone(master_reading.read_commit_record(self.fleet, "example/repo", tip))
        self.suites(tip, ["test_outside.sh"], head=head)
        self.assertIsNone(trial.read_trial(self.fleet, "example/repo", head, tip))
        before = self.runs()
        self.assertEqual(self.take(head, tip)["verdict"], "red")
        self.assertGreater(self.runs(), before)

    def test_a_full_reading_answers_for_the_suites_it_names(self):
        head, tip = self.skewed_pair()
        self.take(head, tip)
        before = self.runs()
        self.assertEqual(self.suites(tip, ["test_probe.sh"], head=head), {"test_probe.sh": "fail"})
        self.assertEqual(self.runs(), before)
        self.assertEqual(
            trial.known_suites(self.fleet, "example/repo", tip,
                               ["test_probe.sh", "test_outside.sh"], head=head),
            {"test_probe.sh": "fail"})

    def test_a_skipped_suite_is_no_pass_in_either_reading(self):
        tests = self.repo / "scripts/fleet/tests"
        for name in ("tests/run_all.sh", "tests/lib_scrub_env.sh", "fleet-dispatch-wrap"):
            shutil.copy(ROOT / name, self.repo / "scripts/fleet" / name)
        names = ["test_passes.sh", "test_skips.sh"]
        (tests / names[0]).write_text("exit 0\n", encoding="utf-8")
        (tests / names[1]).write_text("exit 3\n", encoding="utf-8")
        (tests / "tier_fast.txt").write_text("\n".join(names) + "\n", encoding="utf-8")
        tip = self.commit("real runner")
        (self.repo / "head-file").write_text("head\n", encoding="utf-8")
        head = self.commit("head")
        want = {names[0]: "pass", names[1]: "skip"}

        self.assertEqual(self.suites(tip, names), want)

        result = self.take(head, tip)
        self.assertEqual((result["verdict"], result["suites"]), ("green", names))
        self.assertEqual(result["passed_suites"], names[:1])
        self.assertEqual(trial.known_suites(self.fleet, "example/repo", tip, names, head=head),
                         {names[0]: "pass"})
        self.assertEqual(self.suites(tip, names, head=head), want)

    def test_a_red_trial_record_with_no_complete_failure_list_answers_nothing(self):
        head, tip = self.skewed_pair()
        record = self.take(head, tip)
        for name in ("reused", "failures_complete"):
            record.pop(name, None)
        master_reading.write_tree_record(self.fleet, "example/repo", record)
        self.assertIsNone(trial.read_trial(self.fleet, "example/repo", head, tip))
        before = self.runs()
        again = self.take(head, tip)
        self.assertEqual((again["verdict"], again.get("reused")), ("red", None))
        self.assertGreater(self.runs(), before)

    def test_a_tier_record_that_names_no_passes_answers_for_none(self):
        _head, tip = self.skewed_pair()
        result = self.take(self.base, tip)
        self.assertEqual(result["passed_suites"], ["test_probe.sh"])
        del result["passed_suites"]
        master_reading.write_tree_record(self.fleet, "example/repo", result)
        self.assertEqual(trial.known_suites(self.fleet, "example/repo", tip, ["test_probe.sh"],
                                            head=self.base), {})

    def test_a_reading_survives_a_later_one_of_another_suite(self):
        _head, tip = self.skewed_pair()
        self.suites(tip, ["test_outside.sh"])
        self.suites(tip, ["test_gone.sh"])
        self.assertEqual(trial.known_suites(self.fleet, "example/repo", tip,
                                            ["test_outside.sh", "test_gone.sh"]),
                         {"test_outside.sh": "pass", "test_gone.sh": "absent"})

    def test_two_readers_of_one_commit_keep_each_others_readings(self):
        """The merge lane saves its reading just before the search saves its own."""
        _head, tip = self.skewed_pair()
        write = master_reading._write_atomic
        others = [lambda: self.suites(tip, ["test_gone.sh"])]

        def raced(path, payload):
            if others:
                others.pop()()
            write(path, payload)
        with patch.object(master_reading, "_write_atomic", raced):
            self.suites(tip, ["test_outside.sh"])
        self.assertEqual(others, [])
        self.assertEqual(
            trial.known_suites(self.fleet, "example/repo", tip,
                               ["test_outside.sh", "test_gone.sh"]),
            {"test_outside.sh": "pass", "test_gone.sh": "absent"})

    def test_a_suite_name_cannot_leave_the_record_directory(self):
        path = trial._suite_record_path(self.fleet, "example/repo", "a" * 40, None, "../../x.sh")
        self.assertEqual(path.parent.name, "suites")
        self.assertNotIn("..", path.parts)

    def test_a_suite_with_no_usable_reading_raises_and_is_read_again(self):
        head, tip = self.skewed_pair()
        answers = {"a timeout": [(124, "")],
                   "a flaky failure": [(1, "FAIL  test_outside.sh (exit 1)\n"), (0, "")],
                   "a failure, then a skip": [(1, "FAIL  test_outside.sh (exit 1)\n"),
                                              (0, "SKIP  test_outside.sh\n")],
                   "a changed checkout": [
                       (1, "FAIL  test_outside.sh (mutated host worktree)\n")]}
        for name, replies in answers.items():
            replies = list(replies)

            def runner(args, cwd, deadline, env, clock, replies=replies):
                if any(str(arg).endswith("run_all.sh") for arg in args):
                    rc, out = replies.pop(0)
                    return subprocess.CompletedProcess(args, rc, out, "")
                return master_reading._run_process(args, cwd, deadline, env, clock)
            with self.subTest(name), self.assertRaisesRegex(trial.TrialMergeError,
                                                            "no usable reading of test_outside"):
                self.suites(tip, ["test_outside.sh"], head=head, runner=runner)
        self.assertEqual(self.suites(tip, ["test_outside.sh"], head=head),
                         {"test_outside.sh": "fail"})

    HANG = "timed out after {timeout}s"

    def scripted(self, *replies, takes=0):
        """`(runner, clock, limits)`: the suite runner answers each call with the
        next failure kind, `takes` seconds later, and `limits` gets the timeout
        it was given."""
        replies, limits, seconds = list(replies), [], [0.0]

        def runner(args, cwd, deadline, env, clock):
            if not any(str(arg).endswith("run_all.sh") for arg in args):
                return master_reading._run_process(args, cwd, time.monotonic() + 60, env)
            limits.append(int(args[args.index("--timeout") + 1]))
            seconds[0] += takes
            kind = replies.pop(0).format(timeout=limits[-1])
            return subprocess.CompletedProcess(args, 1, f"FAIL  {args[3]} ({kind})\n", "")
        return runner, lambda: seconds[0], limits

    def hang(self, commit, *replies, takes=0, hosted=None, **over):
        """Read test_outside.sh through `scripted`; the limits it was given."""
        runner, clock, limits = self.scripted(*replies, takes=takes)
        with self.assertRaisesRegex(trial.TrialMergeError, "no usable reading of test_outside"):
            self.suites(commit, ["test_outside.sh"], runner=runner, clock=clock, hosted=hosted,
                        **over)
        return limits

    def on_record(self, commit):
        return trial._suite_record(
            self.fleet, "example/repo", commit, None, "test_outside.sh").get("reading")

    @staticmethod
    def hosted(suite):
        return {"test_outside.sh": "hosted run 5"}.get(suite)

    def test_a_hang_is_a_failure_while_the_hosted_run_fails_the_suite(self):
        _head, tip = self.skewed_pair()
        self.assertEqual(self.hang(tip, self.HANG), [180])
        self.assertEqual(self.on_record(tip), "timeout")

        def known(hosted):
            return trial.known_suites(self.fleet, "example/repo", tip, ["test_outside.sh"],
                                      hosted=hosted)

        def agreed(hosted):
            return trial.known_failures(self.fleet, "example/repo", tip, ["test_outside.sh"],
                                        hosted)

        self.assertEqual(known(self.hosted), {"test_outside.sh": "fail"})
        self.assertEqual(agreed(self.hosted), {"test_outside.sh": "hosted run 5"})
        self.assertEqual(self.suites(tip, ["test_outside.sh"], hosted=self.hosted),
                         {"test_outside.sh": "fail"})
        for read in (known, agreed):
            for hosted in (None, lambda _suite: None):
                with self.assertRaisesRegex(trial.TrialMergeError, "it timed out on this host"):
                    read(hosted)
        self.assertEqual((self.on_record(tip), self.runs()), ("timeout", 0))

    def test_a_record_replaced_while_the_hosted_run_is_asked_is_the_one_that_counts(self):
        """GitHub's answer takes time, and the retry of a hang can end in it."""
        _head, tip = self.skewed_pair()
        store, other, slow = (self.fleet, "example/repo", tip), "test_other.sh", "test_outside.sh"
        hung, unread = "it timed out on this host", "no reading on record answers"

        def record(*values):
            for name, value in zip((other, slow), values):
                trial._suite_record_path(*store, None, name).unlink(missing_ok=True)
                if value:
                    trial._record_suite(*store, None, name, value)

        for before, after, known, failures in (
                (("pass", "timeout"), ("pass", "pass"), {other: "pass", slow: "pass"}, {}),
                (("pass", "timeout"), ("pass", "fail"), {other: "pass", slow: "fail"},
                 {slow: None}),
                (("pass", "timeout"), ("pass", None), {other: "pass"}, unread),
                (("fail", "timeout"), ("pass", "timeout"), {other: "pass", slow: "fail"},
                 {slow: "hosted run 5"}),
                (("timeout", "pass"), ("pass", "timeout"), {other: "pass", slow: "fail"},
                 {slow: "hosted run 5"}),
                (("pass", "timeout"), ("timeout", "pass"), hung, hung)):
            def hosted(suite, after=after):
                record(*after)
                return self.hosted(suite)

            for read, expected in ((trial.known_suites, known), (trial.known_failures, failures)):
                with self.subTest(read.__name__, before=before, after=after):
                    record(*before)
                    if isinstance(expected, str):
                        with self.assertRaisesRegex(trial.TrialMergeError, expected):
                            read(*store, [other, slow], hosted=hosted)
                    else:
                        self.assertEqual(read(*store, [other, slow], hosted=hosted), expected)
        record("pass", "timeout")
        self.assertEqual(self.suites(tip, [slow], hosted=lambda _suite: record("pass", "pass")),
                         {slow: "pass"})
        self.assertEqual(self.runs(), 0)

    def test_a_suite_no_record_answers_for_has_not_passed(self):
        """A write that rests on the records asks for each suite's reading. A text that
        cites one may outlive its record, but not a record that gives no reading."""
        _head, tip = self.skewed_pair()
        path = trial._suite_record_path(self.fleet, "example/repo", tip, None, "test_outside.sh")
        path.parent.mkdir(parents=True, exist_ok=True)
        for name, text, replaced in (("no record", None, []),
                                     ("damaged", "{", ["test_outside.sh"]),
                                     ("no reading", "{}", ["test_outside.sh"])):
            with self.subTest(name):
                if text is not None:
                    path.write_text(text, encoding="utf-8")
                with self.assertRaisesRegex(trial.TrialMergeError, "no reading on record answers"):
                    trial.known_failures(self.fleet, "example/repo", tip, ["test_outside.sh"],
                                         self.hosted)
                self.assertEqual(
                    trial.replaced_failures(self.fleet, "example/repo", tip,
                                            {"test_outside.sh": "timeout"}), replaced)
                self.assertEqual(
                    trial.replaced_failures(self.fleet, "example/repo", tip,
                                            {"test_outside.sh": "timeout"}, kept=True),
                    ["test_outside.sh"])

    def test_a_new_hang_is_settled_at_once(self):
        _head, tip = self.skewed_pair()
        runner, clock, limits = self.scripted(self.HANG)
        self.assertEqual(self.suites(tip, ["test_outside.sh"], runner=runner, clock=clock,
                                     hosted=self.hosted), {"test_outside.sh": "fail"})
        self.assertEqual((self.on_record(tip), limits), ("timeout", [180]))

    def test_a_hang_is_run_again_after_an_hour(self):
        _head, tip = self.skewed_pair()
        for stamp, limits in (("12:00:00", [180]), ("12:59:59", []), ("13:00:00", [180]),
                              ("13:00:01", []), ("12:59:59", [180])):
            with self.subTest(stamp), patch.object(
                    master_reading, "_utc_now", lambda stamp=stamp: f"2026-12-27T{stamp}Z"):
                self.assertEqual(self.hang(tip, self.HANG), limits)
        with patch.object(master_reading, "_utc_now", lambda: "2026-12-27T14:00:00Z"):
            self.assertEqual(self.suites(tip, ["test_outside.sh"]), {"test_outside.sh": "pass"})
        self.assertEqual(self.on_record(tip), "pass")

    def test_a_suite_another_reader_runs_is_not_started(self):
        """A second reader takes the record of the first, and gives up when its
        own deadline comes first."""
        _head, tip = self.skewed_pair()

        def held():
            return trial._reading_lock(self.fleet, "example/repo", tip, None, "test_outside.sh", 0)

        with held(), self.assertRaisesRegex(trial.TrialMergeError, "another run on this host"):
            self.suites(tip, ["test_outside.sh"], deadline_seconds=3, clock=lambda: 0.0)
        for value, answer in (("pass", "pass"), ("timeout", None)):
            with self.subTest(value):
                trial._suite_record_path(self.fleet, "example/repo", tip, None,
                                         "test_outside.sh").unlink(missing_ok=True)
                lock = held()
                lock.__enter__()

                def recorded(*args, value=value, lock=lock, prepare=trial._prepare):
                    clone = prepare(*args)
                    trial._record_suite(
                        self.fleet, "example/repo", tip, None, "test_outside.sh", value)
                    lock.__exit__()
                    return clone

                with patch.object(trial, "_prepare", recorded):
                    if answer:
                        self.assertEqual(self.suites(tip, ["test_outside.sh"]),
                                         {"test_outside.sh": answer})
                    else:
                        with self.assertRaisesRegex(trial.TrialMergeError, "it timed out"):
                            self.suites(tip, ["test_outside.sh"])
        self.assertEqual(self.runs(), 0)

    def test_a_hang_that_had_less_than_the_limit_says_nothing(self):
        _head, tip = self.skewed_pair()
        for _attempt in range(2):
            self.assertEqual(self.hang(tip, self.HANG, deadline_seconds=100, hosted=self.hosted),
                             [90])
            self.assertIsNone(self.on_record(tip))

    def test_the_repeat_of_a_failure_that_hangs_is_a_hang_whatever_it_had(self):
        _head, tip = self.skewed_pair()
        self.assertEqual(self.hang(tip, "exit 1", self.HANG, takes=150), [180, 140])
        self.assertEqual(self.on_record(tip), "timeout")

    def test_the_runner_reports_a_hang_before_the_budget_stops_it(self):
        """The real runner over a suite that fails, then never ends."""
        for name in ("tests/run_all.sh", "tests/lib_scrub_env.sh", "fleet-dispatch-wrap"):
            shutil.copy(ROOT / name, self.repo / "scripts/fleet" / name)
        suite = self.repo / "scripts/fleet/tests/test_outside.sh"
        suite.write_text(f"[[ -e {self.count} ]] && exec sleep 60\ntouch {self.count}\nexit 1\n",
                         encoding="utf-8")
        tip = self.commit("a suite that hangs")
        with patch.object(trial, "REPORT_SECONDS", 14), \
                self.assertRaisesRegex(trial.TrialMergeError, "it timed out on this host"):
            self.suites(tip, ["test_outside.sh"], deadline_seconds=16)
        self.assertEqual(self.on_record(tip), "timeout")

    def test_only_the_runners_own_report_is_a_hang(self):
        _head, tip = self.skewed_pair()
        for kind in ("timed out after 179s", "wrote into the profile directory"):
            with self.subTest(kind):
                self.hang(tip, kind, hosted=self.hosted)
                self.assertIsNone(self.on_record(tip))

    def test_merge_commit_reuses_the_tried_tree_without_running_a_suite(self):
        self.checkout("master-side", self.base)
        (self.repo / "tip-file").write_text("tip\n", encoding="utf-8")
        tip = self.commit("tip")
        self.checkout("head-side", self.base)
        (self.repo / "head-file").write_text("head\n", encoding="utf-8")
        head = self.commit("head")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "green")
        self.git("checkout", "master-side")
        self.git("merge", "--no-ff", "head-side", "-m", "merge")
        merge = self.rev("HEAD")
        self.assertEqual(self.rev("HEAD^{tree}"), result["tree"])
        before = self.count.read_text(encoding="utf-8").count("run\n")

        reused = master_reading.take_reading(
            "example/repo", merge, str(self.repo), self.fleet, env=self.env
        )

        self.assertEqual(reused["verdict"], "green")
        self.assertEqual(reused["tree"], result["tree"])
        self.assertEqual(self.count.read_text(encoding="utf-8").count("run\n"), before)

    def test_head_failure_is_not_attributed_to_an_unrelated_master_commit(self):
        self.checkout("master-side", self.base)
        (self.repo / "unrelated").write_text("master\n", encoding="utf-8")
        tip = self.commit("unrelated master change")
        self.checkout("head-side", self.base)
        (self.repo / "checker").write_text("enabled\n", encoding="utf-8")
        (self.repo / "subject").write_text("present\n", encoding="utf-8")
        head = self.commit("head fails alone")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "red")

        found = trial.find_collision(
            "example/repo",
            head,
            tip,
            result["failed_suites"],
            str(self.repo),
            self.fleet,
            env=self.env,
        )

        self.assertIsNone(found)

    def test_master_side_suite_addition_is_attributed_to_its_commit(self):
        suite = self.repo / "scripts" / "fleet" / "tests" / "test_probe.sh"
        suite.unlink()
        base = self.commit("base without probe suite")
        self.checkout("master-side", base)
        suite.write_text("", encoding="utf-8")
        (self.repo / "subject").write_text("present\n", encoding="utf-8")
        tip = self.commit("add probe suite and subject")
        self.checkout("head-side", base)
        (self.repo / "checker").write_text("enabled\n", encoding="utf-8")
        head = self.commit("add checker")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "red")

        found = trial.find_collision(
            "example/repo",
            head,
            tip,
            result["failed_suites"],
            str(self.repo),
            self.fleet,
            env=self.env,
        )

        self.assertEqual(found, tip)

    def test_unread_bisection_step_stops_the_collision_search(self):
        self.checkout("master-side", self.base)
        (self.repo / "unread-marker").write_text("unread\n", encoding="utf-8")
        self.commit("unreadable step")
        (self.repo / "subject").write_text("present\n", encoding="utf-8")
        tip = self.commit("failing step")
        self.checkout("head-side", self.base)
        (self.repo / "checker").write_text("enabled\n", encoding="utf-8")
        head = self.commit("checker")
        result = self.take(head, tip)
        self.assertEqual(result["verdict"], "red")

        def runner(args, cwd, deadline, env, clock):
            runs_suite = any(str(arg).endswith("run_all.sh") for arg in args)
            if runs_suite and (cwd / "unread-marker").exists():
                return subprocess.CompletedProcess(args, 124, "", "deadline")
            return master_reading._run_process(args, cwd, deadline, env, clock)

        with self.assertRaisesRegex(trial.TrialMergeError, "could not read"):
            trial.find_collision(
                "example/repo",
                head,
                tip,
                result["failed_suites"],
                str(self.repo),
                self.fleet,
                env=self.env,
                runner=runner,
            )

    def test_trial_suite_does_not_inherit_github_tokens(self):
        self.checkout("master-side", self.base)
        (self.repo / "tip-file").write_text("tip\n", encoding="utf-8")
        tip = self.commit("tip")
        self.checkout("head-side", self.base)
        (self.repo / "head-file").write_text("head\n", encoding="utf-8")
        head = self.commit("head")
        suite_environments = []

        def runner(args, cwd, deadline, env, clock):
            if any(str(arg).endswith("run_all.sh") for arg in args):
                suite_environments.append(dict(env))
            return master_reading._run_process(args, cwd, deadline, env, clock)

        env = dict(self.env, GH_TOKEN="secret", GITHUB_TOKEN="also-secret")
        result = trial.take_trial(
            "example/repo",
            head,
            tip,
            str(self.repo),
            self.fleet,
            env=env,
            runner=runner,
        )

        self.assertEqual(result["verdict"], "green")
        self.assertTrue(suite_environments)
        self.assertTrue(
            all("GH_TOKEN" not in row and "GITHUB_TOKEN" not in row
                for row in suite_environments)
        )

    def test_no_suite_sees_the_trials_git_identity(self):
        head, tip = self.skewed_pair()
        identity = {f"GIT_{who}_{what}" for who in ("AUTHOR", "COMMITTER")
                    for what in ("NAME", "EMAIL")}
        env = {name: value for name, value in self.env.items() if name not in identity}
        # A host with no Git identity, where Git may not guess one either.
        env.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_COUNT="1",
                   GIT_CONFIG_KEY_0="user.useConfigOnly", GIT_CONFIG_VALUE_0="true")
        suite_environments = []

        def runner(args, cwd, deadline, env, clock):
            if any(str(arg).endswith("run_all.sh") for arg in args):
                suite_environments.append(dict(env))
            return master_reading._run_process(args, cwd, deadline, env, clock)

        def identity_seen():
            seen = [sorted(identity & row.keys()) for row in suite_environments]
            suite_environments.clear()
            return seen

        where = (str(self.repo), self.fleet)
        over = {"env": env, "runner": runner}
        result = trial.take_trial("example/repo", head, tip, *where, **over)
        self.assertEqual(result["verdict"], "red", result.get("error"))
        self.assertEqual(identity_seen(), [[], []])
        self.assertEqual(trial.find_collision("example/repo", head, tip, ["test_probe.sh"],
                                              *where, **over), tip)
        self.assertEqual(set(map(tuple, identity_seen())), {()})
        self.assertEqual(trial.read_suites("example/repo", tip, ["test_outside.sh"], *where,
                                           head=head, **over), {"test_outside.sh": "fail"})
        self.assertEqual(identity_seen(), [[], []])
        clone, _records, _commits = master_reading.reading_paths(self.fleet, "example/repo")
        author = subprocess.run(["git", "log", "-1", "--format=%an <%ae>|%cn <%ce>"], cwd=clone,
                                text=True, capture_output=True, check=True).stdout.strip()
        self.assertEqual(author, "|".join(["fleet trial merge <fleet-trial@invalid>"] * 2))


if __name__ == "__main__":
    unittest.main()
