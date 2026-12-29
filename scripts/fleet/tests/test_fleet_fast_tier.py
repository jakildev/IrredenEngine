"""Hermetic tests for run_all.sh's manifest-backed fast tier."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

_TESTS_DIR = Path(__file__).resolve().parent
_RUNNER = _TESTS_DIR / "run_all.sh"
_MANIFEST = _TESTS_DIR / "tier_fast.txt"
_REQUIRED_RATCHETS = {
    "test_fleet_test_subjects.py",
    "test_validation_index.py",
    "test_hermetic_gh_stub_adoption.py",
    "test_fleet_checks_red.py",
    "test_workflow_paths_sync.sh",
    "test_fleet_tests_workflow_paths.sh",
    "test_workflow_concurrency.py",
    "test_lint_tick_singletons.py",
}


class FastTier(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = Path(self._tmp.name)
        shutil.copy2(_RUNNER, self.root / "run_all.sh")
        shutil.copy2(_TESTS_DIR / "lib_scrub_env.sh", self.root / "lib_scrub_env.sh")

    def write(self, name, body):
        path = self.root / name
        path.write_text(body, encoding="utf-8")
        return path

    def manifest(self, rows):
        self.write("tier_fast.txt", "\n".join(rows) + "\n")

    def run_runner(self, *args, env=None):
        run_env = os.environ.copy()
        if env:
            run_env.update(env)
        return subprocess.run(
            [shutil.which("bash") or "bash", str(self.root / "run_all.sh"), *args],
            cwd=self.root,
            text=True,
            capture_output=True,
            env=run_env,
            check=False,
        )

    def test_list_is_the_manifest_intersected_in_discovery_order(self):
        self.write("test_zeta.sh", "exit 0\n")
        self.write("test_alpha.sh", "exit 0\n")
        self.write("test_beta.py", "raise SystemExit(0)\n")
        self.manifest(["# comment", "test_beta.py", "", "test_zeta.sh"])
        result = self.run_runner("--tier", "fast", "--list")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), ["test_zeta.sh", "test_beta.py"])

    def test_no_tier_never_reads_the_manifest(self):
        self.write("test_alpha.sh", "exit 0\n")
        result = self.run_runner("--list")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), "test_alpha.sh")

    def test_tracked_manifest_lists_the_required_ratchets(self):
        manifest_names = [
            line.strip()
            for line in _MANIFEST.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        ]
        self.assertTrue(_REQUIRED_RATCHETS.issubset(manifest_names))

        result = subprocess.run(
            [shutil.which("bash") or "bash", str(_RUNNER), "--tier", "fast", "--list"],
            cwd=_TESTS_DIR,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), manifest_names)

    def test_bad_manifests_fail_before_a_suite_runs(self):
        marker = self.root / "ran"
        self.write("test_alpha.sh", f"touch {marker}\n")
        cases = [
            (["test_alpha.sh", "test_alpha.sh"], "duplicate suite 'test_alpha.sh'"),
            (["test_missing.sh"], "undiscovered suite 'test_missing.sh'"),
            (["# empty"], "manifest is empty"),
        ]
        for rows, message in cases:
            with self.subTest(message=message):
                self.manifest(rows)
                marker.unlink(missing_ok=True)
                result = self.run_runner("--tier=fast")
                self.assertEqual(result.returncode, 2)
                self.assertIn(message, result.stderr)
                self.assertFalse(marker.exists())

    def test_unknown_tier_fails_before_a_suite_runs(self):
        self.write("test_alpha.sh", "exit 0\n")
        result = self.run_runner("--tier", "other")
        self.assertEqual(result.returncode, 2)
        self.assertIn("unknown tier 'other'", result.stderr)

    def test_fast_defaults_and_explicit_timeout(self):
        self.write("test_alpha.sh", "exit 0\n")
        self.manifest(["test_alpha.sh"])
        result = self.run_runner("--tier", "fast", env={"FLEET_TEST_HOST": "linux"})
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("per-suite timeout 30s (fast tier default)", result.stdout)
        self.assertIn("PASS  test_alpha.sh (wall ", result.stdout)
        self.assertRegex(result.stdout, r"suite\(s\).*wall [0-9]+s")

        result = self.run_runner("--tier", "fast", env={"FLEET_TEST_HOST": "windows"})
        self.assertIn("per-suite timeout 90s (fast tier Windows default)", result.stdout)

        result = self.run_runner("--tier", "fast", "--timeout", "7")
        self.assertIn("per-suite timeout 7s (--timeout)", result.stdout)

    def test_failure_skip_and_timeout_keep_runner_semantics(self):
        self.write("test_fail.sh", "echo member-output\nexit 4\n")
        self.write("test_skip.sh", "echo 'SKIP: absent subject' >&2\nexit 3\n")
        self.write("test_slow.sh", "sleep 5\n")
        self.manifest(["test_fail.sh", "test_skip.sh", "test_slow.sh"])
        result = self.run_runner("--tier", "fast", "--timeout", "1")
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, 1)
        self.assertIn("FAIL  test_fail.sh (exit 4)", output)
        self.assertIn("member-output", output)
        self.assertIn("SKIP  test_skip.sh", output)
        self.assertIn("FAIL  test_slow.sh (timed out after 1s)", output)


if __name__ == "__main__":
    unittest.main()
