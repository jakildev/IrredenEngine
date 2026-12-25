"""Hermetic merge-tree readings and collision search for fleet_trial_merge."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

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
  exit 1
fi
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


if __name__ == "__main__":
    unittest.main()
