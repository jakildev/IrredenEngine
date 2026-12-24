"""Hermetic integration tests for fleet_fast_tests.py."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

_FLEET_DIR = Path(__file__).resolve().parent.parent
_SUBJECT = _FLEET_DIR / "fleet_fast_tests.py"
_MATCHER = _FLEET_DIR / "fleet_test_subjects.py"


class FastTestsGate(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = Path(self._tmp.name)
        fleet = self.root / "scripts/fleet"
        tests = fleet / "tests"
        workflow = self.root / ".github/workflows"
        tests.mkdir(parents=True)
        workflow.mkdir(parents=True)
        (self.root / ".gitignore").write_text("__pycache__/\n", encoding="utf-8")
        shutil.copy2(_SUBJECT, fleet / _SUBJECT.name)
        shutil.copy2(_MATCHER, fleet / _MATCHER.name)
        (tests / "run_all.sh").write_text(
            "#!/usr/bin/env bash\nprintf 'stub runner: %s\\n' \"$*\"\n"
            "printf '%s\\n' \"${STUB_RUNNER_RC:-0}\" > runner-rc\n"
            "exit \"${STUB_RUNNER_RC:-0}\"\n",
            encoding="utf-8",
        )
        (workflow / "fleet-tests.yml").write_text(
            "jobs:\n  changes:\n    steps:\n      - with:\n          filters: |\n"
            "            covered:\n"
            "              - 'scripts/**'\n"
            "              - 'test/**/*_test.sh'\n"
            "              - '.claude/rules/**'\n",
            encoding="utf-8",
        )
        (self.root / "engine").mkdir()
        (self.root / "engine/main.cpp").write_text("base\n", encoding="utf-8")
        for relpath in (
            "scripts/fleet/committed.py",
            "scripts/fleet/staged.py",
            "scripts/fleet/unstaged.py",
            ".claude/rules/check.md",
            "test/x/y_test.sh",
        ):
            self.write(relpath, "base\n")
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")
        self.git("add", "-A")
        self.git("commit", "-qm", "base")
        self.base = self.git("rev-parse", "HEAD").stdout.strip()

    def git(self, *args):
        return subprocess.run(
            ["git", *args], cwd=self.root, text=True, capture_output=True, check=True,
        )

    def write(self, relpath, body):
        path = self.root / relpath
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(body, encoding="utf-8")

    def run_gate(self, *, env=None):
        run_env = None
        if env:
            import os

            run_env = os.environ.copy()
            run_env.update(env)
        return subprocess.run(
            [sys.executable, "scripts/fleet/fleet_fast_tests.py", "--base", self.base],
            cwd=self.root,
            text=True,
            capture_output=True,
            env=run_env,
            check=False,
        )

    def assert_runs_for(self, path, *, stage=False, commit=False):
        self.write(path, "changed\n")
        if stage or commit:
            self.git("add", path)
        if commit:
            self.git("commit", "-qm", f"change {path}")
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("running fast tier", result.stdout)
        self.assertIn("stub runner: --tier fast", result.stdout)

    def test_covered_committed_change_runs(self):
        self.assert_runs_for("scripts/fleet/committed.py", stage=True, commit=True)

    def test_covered_staged_change_runs(self):
        self.assert_runs_for("scripts/fleet/staged.py", stage=True)

    def test_covered_unstaged_change_runs(self):
        self.assert_runs_for("scripts/fleet/unstaged.py")

    def test_rules_glob_runs(self):
        self.assert_runs_for(".claude/rules/check.md")

    def test_recursive_test_glob_runs(self):
        self.assert_runs_for("test/x/y_test.sh")

    def test_engine_only_change_prints_one_line_and_runs_nothing(self):
        self.write("engine/main.cpp", "changed\n")
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout, "fleet_fast_tests: no CI-covered changes; fast tier not run\n",
        )
        self.assertFalse((self.root / "scripts/fleet/tests/runner-rc").exists())

    def test_filter_is_read_live_from_the_workflow(self):
        workflow = self.root / ".github/workflows/fleet-tests.yml"
        text = workflow.read_text(encoding="utf-8").replace("              - 'scripts/**'\n", "")
        workflow.write_text(text, encoding="utf-8")
        self.git("add", ".github/workflows/fleet-tests.yml")
        self.git("commit", "-qm", "narrow fixture filter")
        self.write("scripts/fleet/new.py", "changed\n")
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout, "fleet_fast_tests: no CI-covered changes; fast tier not run\n",
        )

    def test_missing_filter_and_unresolvable_base_are_no_verdict(self):
        workflow = self.root / ".github/workflows/fleet-tests.yml"
        original = workflow.read_text(encoding="utf-8")
        workflow.write_text("jobs: {}\n", encoding="utf-8")
        result = self.run_gate()
        self.assertEqual(result.returncode, 2)
        self.assertIn("has no covered filter", result.stderr)

        workflow.write_text(original, encoding="utf-8")
        result = subprocess.run(
            [sys.executable, "scripts/fleet/fleet_fast_tests.py", "--base", "missing-ref"],
            cwd=self.root,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 2)
        self.assertIn("missing-ref", result.stderr)

    def test_untracked_covered_path_is_no_verdict(self):
        self.write("scripts/fleet/untracked.py", "changed\n")
        result = self.run_gate()
        self.assertEqual(result.returncode, 2)
        self.assertIn("untracked CI-covered path(s): scripts/fleet/untracked.py", result.stderr)
        self.assertIn("git add them or remove them", result.stderr)

    def test_runner_failure_and_output_are_propagated(self):
        self.write("scripts/fleet/changed.py", "changed\n")
        self.git("add", "scripts/fleet/changed.py")
        result = self.run_gate(env={"STUB_RUNNER_RC": "1"})
        self.assertEqual(result.returncode, 1)
        self.assertIn("stub runner: --tier fast", result.stdout)


if __name__ == "__main__":
    unittest.main()
