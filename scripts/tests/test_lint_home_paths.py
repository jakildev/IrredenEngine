#!/usr/bin/env python3

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))

from lint_home_paths import scan_text  # noqa: E402
from portable_paths import neutralize_text, neutralize_value  # noqa: E402

LINT = SCRIPTS / "lint_home_paths.py"


class PortablePathsTest(unittest.TestCase):
    def test_neutralizes_checkout_and_other_home_paths(self):
        text = "\n".join((
            "/Users/sampleuser/src/IrredenEngine/.claude/worktrees/pool-x/build/demo",
            "/Users/sampleuser/src/IrredenEngine/.claude/worktrees/pool-x/build/IrredenEngineTest",
            "/Users/sampleuser/build/IrredenEngine.log",
            "/Users/sampleuser/src/IrredenEngine-review/report.txt",
            "/home/sampleuser/cache/data.json",
            r"C:\Users\sampleuser\src\IrredenEngine\build\demo.exe",
            "/c/Users/sampleuser/tmp/report.txt",
            r'-DROOT=\"/Users/sampleuser/src/IrredenEngine/.claude/worktrees/pool-x\"',
        ))
        self.assertEqual(neutralize_text(text), "\n".join((
            "<worktree>/build/demo",
            "<worktree>/build/IrredenEngineTest",
            "<home>/build/IrredenEngine.log",
            "<home>/src/IrredenEngine-review/report.txt",
            "<home>/cache/data.json",
            r"<worktree>/build\demo.exe",
            "<home>/tmp/report.txt",
            r'-DROOT=\"<worktree>\"',
        )))

    def test_keeps_documented_and_hosted_forms(self):
        text = " ".join((
            "/Users/<account>/src/project",
            "/home/runner/work/project",
            r"C:\Users\runneradmin\work\project",
            "<home>/cache",
            "<worktree>/build",
        ))
        self.assertEqual(neutralize_text(text), text)

    def test_ignores_home_named_subdirectories_but_covers_compiler_paths(self):
        text = "$TMPROOT/home/cache/data -I/Users/sampleuser/project/include"
        self.assertEqual(
            neutralize_text(text),
            "$TMPROOT/home/cache/data -I<home>/project/include",
        )

    def test_covers_wrappers_bare_values_and_encoded_accounts(self):
        text = "\n".join((
            "/mnt/c/Users/sample user/src/project",
            "file:///Users/sampleuser/src/project",
            "-L/Users/sampleuser/lib",
            r"\n/Users/sampleuser/cache",
            "HOME=/Users/sampleuser",
            "/private/tmp/job/-Users-sampleuser-src-IrredenEngine-/scratch",
            "/tmp/irreden-sampleuser/locks/cpu",
        ))
        self.assertEqual(neutralize_text(text), "\n".join((
            "<home>/src/project",
            "file://<home>/src/project",
            "-L<home>/lib",
            r"\n<home>/cache",
            "HOME=<home>",
            "/private/tmp/job/-Users-<account>-src-IrredenEngine-/scratch",
            "/tmp/irreden-<account>/locks/cpu",
        )))

    def test_bare_home_does_not_consume_following_text(self):
        text = "\n".join((
            "HOME=/Users/sampleuser PATH=/usr/bin:/bin",
            "cd /home/sampleuser && ./build/demo",
            "root is /home/sampleuser, logs in var/log/x",
            "HOME=/home/runner PATH=/usr/bin",
        ))
        self.assertEqual(neutralize_text(text), "\n".join((
            "HOME=<home> PATH=/usr/bin:/bin",
            "cd <home> && ./build/demo",
            "root is <home>, logs in var/log/x",
            "HOME=/home/runner PATH=/usr/bin",
        )))
        self.assertEqual(scan_text("HOME=/home/runner PATH=/usr/bin"), [])

    def test_nested_values_are_commit_ready_without_mutating_input(self):
        value = {"source": "/home/sampleuser/src/IrredenEngine/build",
                 "argv": ["--out", "/home/sampleuser/output"]}
        portable = neutralize_value(value)
        self.assertEqual(portable["source"], "<worktree>/build")
        self.assertEqual(portable["argv"][1], "<home>/output")
        self.assertTrue(value["source"].startswith("/home/"))

    def test_each_occurrence_counts_even_on_one_line(self):
        hits = scan_text("/home/sampleuser/a /Users/sampleuser/b")
        self.assertEqual([line for line, _ in hits], [1, 1])

    def test_cli_keeps_raw_text_until_commit_normalization(self):
        with tempfile.TemporaryDirectory() as temporary:
            capture = Path(temporary) / "capture"
            capture.mkdir()
            log = capture / "run.log"
            raw = "/home/sampleuser/src/IrredenEngine/build/demo\n"
            log.write_text(raw)
            self.assertEqual(log.read_text(), raw)
            subprocess.run(
                [sys.executable, str(SCRIPTS / "portable_paths.py"),
                 "--in-place", str(capture)],
                check=True,
                capture_output=True,
                text=True,
            )
            self.assertEqual(log.read_text(), "<worktree>/build/demo\n")

    def test_cli_rejects_missing_paths_and_skips_git_metadata(self):
        with tempfile.TemporaryDirectory() as temporary:
            capture = Path(temporary) / "capture"
            capture.mkdir()
            metadata = capture / ".git"
            metadata.write_text("gitdir: /Users/sampleuser/admin\n")
            log = capture / "run.log"
            log.write_text("/Users/sampleuser/output\n")
            command = [sys.executable, str(SCRIPTS / "portable_paths.py"),
                       "--in-place"]
            subprocess.run(command + [str(capture)], check=True,
                           capture_output=True, text=True)
            self.assertEqual(metadata.read_text(),
                             "gitdir: /Users/sampleuser/admin\n")
            self.assertEqual(log.read_text(), "<home>/output\n")
            missing = subprocess.run(command + [str(capture / "missing")],
                                     capture_output=True, text=True)
            self.assertNotEqual(missing.returncode, 0)


class LintIntegrationTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.run_cmd("git", "init", "-q")
        self.run_cmd("git", "config", "user.name", "Test")
        self.run_cmd("git", "config", "user.email", "test@example.invalid")
        fixture = self.root / "fixture.txt"
        fixture.write_text("\n".join((
            "/Users/<account>/documented",
            "/home/runner/work/project",
            r"C:\Users\runneradmin\work\project",
            "<home>/cache",
            "<worktree>/build",
        )) + "\n")
        self.run_cmd("git", "add", "fixture.txt")
        self.run_cmd("git", "commit", "-qm", "base")

    def tearDown(self):
        self.temp.cleanup()

    def run_cmd(self, *args):
        return subprocess.run(args, cwd=self.root, text=True, capture_output=True,
                              check=True)

    def lint(self, *args):
        return subprocess.run(
            [sys.executable, str(LINT), "--root", str(self.root), *args],
            text=True,
            capture_output=True,
        )

    def test_positive_fire_and_against_mode(self):
        fixture = self.root / "fixture.txt"
        with fixture.open("a") as stream:
            stream.write("/Users/sampleuser/project\n")
            stream.write("/home/sampleuser/project\n")
            stream.write("D:/Users/sampleuser/project\n")
            stream.write(r"D:\Users\sampleuser\project" + "\n")
            stream.write("/d/Users/sampleuser/project\n")
            stream.write("/mnt/c/Users/sample user/project\n")
            stream.write("file:///Users/sampleuser/project\n")
            stream.write("-L/Users/sampleuser/project\n")
            stream.write(r"\n/Users/sampleuser/project" + "\n")
            stream.write("HOME=/Users/sampleuser\n")
            stream.write("/tmp/irreden-sampleuser/locks\n")
            stream.write("-Users-sampleuser-src-IrredenEngine-\n")

        result = self.lint("--against", "HEAD")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for line_no in range(6, 18):
            self.assertIn(f"fixture.txt:{line_no}:", result.stdout)
        self.assertNotIn("fixture.txt:1:", result.stdout)

        self.run_cmd("git", "add", "fixture.txt")
        self.run_cmd("git", "commit", "-qm", "paths")
        inherited = self.lint("--against", "HEAD")
        self.assertEqual(inherited.returncode, 0, inherited.stdout + inherited.stderr)
        self.assertIn("inherited:", inherited.stdout)


if __name__ == "__main__":
    unittest.main()
