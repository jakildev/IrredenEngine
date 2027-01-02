"""Exercise the workflow contract and the author gate in disposable repositories."""
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import short_check_table as registry  # noqa: E402
from fleet import fleet_owed_workflows as workflows  # noqa: E402
from short_checks import Incomplete, Runner, findings  # noqa: E402

# Independent of the local step reader. Changes to a shell body, action or
# trigger require an explicit review of its local coverage. Long jobs only
# lock their executable steps, so tuning resource settings needs no update.
EXPECTED = {
    "auto-rereview.yml": "e6fd5566591cacbf",
    "base-ratchets.yml": "0f431727039a9440",
    "baseline-edits-label.yml": "2a967eeec02c9cb6",
    "capture-evidence.yml": "9e63f704c29c05db",
    "comment-refs.yml": "3f99c55c7f2735a1",
    "demo-presentation.yml": "2f6fd536ab01ebb9",
    "dependency-pins.yml": "1095b076f36db416",
    "editor-build.yml": "8fc9487eee784092",
    "engine-tests.yml": "e4d491b2a14e675a",
    "fleet-tests.yml": "828ae4844a635984",
    "format-check.yml": "1ff24aa19b8c4914",
    "gcc-16.yml": "cf1c8e2d3c5b5eeb",
    "glsl-front-end.yml": "6fcdbf176c0fa86c",
    "header-checks.yml": "66e53e1fb8e0cfba",
    "home-paths.yml": "c6a0b1a44f0e25a0",
    "instruction-size.yml": "3a84e3cb25d658aa",
    "linux-package.yml": "e061839b4c7c1f6e",
    "lua-api-check.yml": "8f2ae22e872f4264",
    "no-plan-files.yml": "02728b0927b6b7d9",
    "perf-gate.yml": "29e4062b9b0fbac9",
    "pr-closes-lint.yml": "5631523e55fc868b",
    "python-lint.yml": "4dda74bb43a6578f",
    "render-harness-tests.yml": "0065b9d6e7d49ea3",
    "rules-sweep.yml": "dbf6510a22a18bd3",
    "shader-parity.yml": "94589617c54e9744",
    "shader-translation.yml": "ecab47fb65a1a688",
    "whitespace.yml": "087dba7138729820"
}


def signatures(root):
    result = {}
    for path in (root / ".github/workflows").iterdir():
        if path.suffix not in workflows.WORKFLOW_SUFFIXES:
            continue
        text = path.read_text()
        if "pull_request" not in workflows.workflow_triggers(text):
            continue
        lines = [line for line in text.splitlines()
                 if line.strip() and not line.lstrip().startswith("#")]
        if path.stem in registry.HOSTED or path.stem == "fleet-tests":
            lines = re.findall(r"(?m)^ +(?:- )?(?:run|uses): .*(?:\n          .*)*",
                               "\n".join(lines))
        else:
            lines.extend(str(item) for item in registry.STEPS.get(path.stem, ()))
        result[path.name] = hashlib.sha256("\n".join(lines).encode()).hexdigest()[:16]
    return result


def verify(root):
    actual = signatures(root)
    expected = {name + ".yml" for name in registry.STEPS.keys() | registry.HOSTED | {"fleet-tests"}}
    if set(actual) != expected:
        raise ValueError(f"unclassified or missing workflows: {set(actual) ^ expected}")
    for path, digest in actual.items():
        if EXPECTED.get(path) != digest:
            raise ValueError(f"review local coverage of {path} before accepting {digest}")
    checks = list(registry.table(root))
    names = [check.name for check in checks]
    if len(names) != len(set(names)) or any(not check.command for check in checks):
        raise ValueError("duplicate or empty check")


class WorkflowContract(unittest.TestCase):
    def test_all_pr_steps(self):
        verify(ROOT)

    def test_missing_registration(self):
        with patch.dict(registry.STEPS):
            del registry.STEPS["instruction-size"]
            with self.assertRaises(ValueError):
                verify(ROOT)

    def test_drift(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            directory = root / ".github/workflows"
            shutil.copytree(ROOT / ".github/workflows", directory)
            for name, old, new in (("base-ratchets", "$AGAINST_ARGS", "--flat"),
                                   ("base-ratchets", "'1'", "'0'"),
                                   ("base-ratchets", "pull_request:", "push:"),
                                   ("base-ratchets", "python3", "other"),
                                   ("demo-presentation", "creations/**", "tools/**")):
                path = directory / f"{name}.yml"
                original = path.read_text()
                self.assertIn(old, original)
                with self.subTest(old=old), self.assertRaisesRegex(ValueError, path.name):
                    path.write_text(original.replace(old, new))
                    verify(root)
                path.write_text(original)
            verify(root)
            (directory / "new.yaml").write_text(
                "on: [pull_request]\njobs:\n  job:\n    steps:\n      - run: lint\n")
            with self.assertRaisesRegex(ValueError, "new.yaml"):
                verify(root)

    def test_base_ratchet_steps(self):
        checks = {check.name: check for check in registry.table(ROOT)}
        names = [name for name in registry.STEPS["base-ratchets"] if name]
        for name in names:
            # Without the workflow's annotation, which would hide a lint's exit 2.
            with self.subTest(name=name):
                self.assertRegex(checks[name].command,
                                 r"^python3 scripts/[\w/]+\.py( \$AGAINST_ARGS)?$")
                self.assertFalse(checks[name].paths)
                self.assertEqual(checks[name].relative, not name.endswith("-suite"))
        self.assertEqual({name for name in names if not checks[name].tight},
                         {"cpp-portability", "creation-args-suite", "creation-pipelines-suite"})


SOURCE = "creations/demos/sample/main.cpp"
FUNCTION = "int example() {\n    int x = 1;\n" + "    x += 2;\n" * 8 + "    return x;\n}\n"


def fixture_checks(root):
    # The fixture has no full fleet or engine tree. Select the real steps
    # whose input populations it supplies, never the harness's own suite.
    for check in registry.table(root):
        if check.name in {"instruction-size", "instruction-refs", "creation-args",
                          "duplicate-functions", "format-check", "plan-files", "whitespace"}:
            yield check


@unittest.skipUnless(os.name == "posix", "process groups require POSIX")
class TrialMerge(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.git("init", "-qb", "parent")
        self.git("config", "user.email", "fixture@example.invalid")
        self.git("config", "user.name", "Fixture")
        shutil.copytree(ROOT / ".github/workflows", self.root / ".github/workflows")
        for path in ["requirements-dev.txt", ".clang-format", "cmake/ir_quality_tools.cmake",
                     "cmake/ir_clang_format_pin.cmake", "cmake/run_clang_format_changed.cmake",
                     "cmake/run_clang_format_changed_standalone.cmake",
                     "scripts/ratchet_against.py", "scripts/fleet/lint_rules_commands.py",
                     "scripts/lint_instruction_size.py", "scripts/lint_instruction_refs.py",
                     "scripts/lint_creation_args.py", "scripts/lint_duplicate_functions.py"]:
            self.write(path, (ROOT / path).read_text())
        self.write(SOURCE, FUNCTION)
        self.write("CLAUDE.md", "hello\n")
        self.commit()
        self.git("switch", "-qc", "child")

    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.root)

    def write(self, path, text):
        dest = self.root / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text)

    def commit(self):
        self.git("add", "-f", ".")
        self.git("commit", "-qm", "fixture")

    def grade(self, expected, *messages, checks=fixture_checks):
        index = (self.root / ".git/index").read_bytes()
        output = io.StringIO()
        with redirect_stdout(output), patch.dict(os.environ, RATCHET_TIGHT_BASE="0",
                                                  RATCHET_ALLOW_BASELINE_RAISE="1"):
            code = Runner().grade(self.root, "parent", checks=checks)
        self.assertEqual(code, expected, output.getvalue())
        for message in messages:
            self.assertIn(message, output.getvalue())
        self.assertEqual(index, (self.root / ".git/index").read_bytes())
        self.assertFalse(self.git("status", "--porcelain"))

    def test_clean_diverged_stack(self):
        self.git("switch", "-q", "parent")
        self.write(SOURCE, "int  base_only;\n")
        self.commit()
        self.git("switch", "-q", "child")
        self.write("README.md", "clean\n")
        self.commit()
        self.grade(0, "format-check: not run (paths excluded)", "instruction-size: passed")

    def test_format(self):
        self.write(SOURCE, "int  example( ){return 1;}\n")
        self.commit()
        self.grade(1, "format-check: failed")

    def test_size(self):
        self.write("CLAUDE.md", "line\n" * 230)
        self.commit()
        self.grade(1, "instruction-size: failed")

    def test_creation_line_growth(self):
        self.write(SOURCE, "// text\n" * 1040)
        self.commit()
        self.grade(0, "creation-args: passed")

    def test_creation_argument_growth(self):
        self.write(SOURCE, 'args.flag("--new");\n')
        self.commit()
        self.grade(1, "creation-args: failed")

    def test_ref(self):
        self.write("CLAUDE.md", "[missing](missing.md)\n")
        self.commit()
        self.grade(1, "instruction-refs: failed")

    def test_duplicate(self):
        self.write("tools/second.cpp", FUNCTION.replace("example", "another"))
        self.commit()
        self.grade(1, "duplicate-functions: failed")

    QUIET_TOOL = "engine/tools/bin/sample"
    BASH_HEADER = "#!/usr/bin/env bash\nset -o pipefail\n"

    def add_quiet_grep_lint(self):
        for name in ("lint_quiet_grep_pipes.py", "lint_crlf_producers.py"):
            path = f"scripts/fleet/{name}"
            self.write(path, (ROOT / path).read_text())
        self.write("scripts/sample.sh", self.BASH_HEADER)
        self.write(self.QUIET_TOOL, self.BASH_HEADER)
        self.commit()

    def grade_quiet_tool(self, expected, line, *messages):
        self.write(self.QUIET_TOOL, self.BASH_HEADER + line)
        self.commit()
        self.grade(expected, *messages, checks=lambda root: [
            c for c in registry.table(root) if c.name == "quiet-grep-pipes"])

    def test_quiet_grep_pipe(self):
        self.add_quiet_grep_lint()
        self.git("branch", "-f", "parent")
        self.grade_quiet_tool(0, "grep -q x <<< x\n", "quiet-grep-pipes: passed")
        self.grade_quiet_tool(1, "echo x | grep -q x\n", f"{self.QUIET_TOOL}:3:",
                              "quiet-grep-pipes: failed")
        self.git("branch", "-f", "parent")
        self.grade_quiet_tool(0, "echo x | grep -q x\n# unrelated\n",
                              "quiet-grep-pipes: passed (inherited only)")

    def test_validator_absent_from_base(self):
        self.add_quiet_grep_lint()
        self.grade_quiet_tool(0, "grep -q x <<< x\n", "quiet-grep-pipes: passed")
        self.grade_quiet_tool(1, "echo x | grep -q x\n", f"{self.QUIET_TOOL}:3:",
                              "quiet-grep-pipes: failed")
        self.git("rm", "-q", "scripts/fleet/lint_crlf_producers.py")
        self.grade_quiet_tool(2, "echo x | grep -q x\n# tool error\n",
                              "quiet-grep-pipes: not run")

    def test_inherited_then_worse(self):
        self.write(".fleet/plans/old.md", "old\n")
        self.write("CLAUDE.md", "line\n" * 230)
        self.commit()
        self.git("branch", "-f", "parent")
        self.write("README.md", "clean\n")
        self.commit()
        self.grade(0, "inherited", "plan-files: passed (inherited only)")
        self.write(".fleet/plans/new.md", "new\n")
        self.write("CLAUDE.md", "line\n" * 270)
        self.commit()
        self.grade(1, "plan-files: failed", "instruction-size: failed")

    def test_delete_and_rename(self):
        self.git("mv", SOURCE, "outside")
        self.git("rm", "-q", "CLAUDE.md")
        self.commit()
        with tempfile.TemporaryDirectory() as temp:
            _, _, paths = Runner().prepare(self.root, Path(temp) / "tree", "parent")
            self.assertEqual(paths, {"CLAUDE.md", SOURCE, "outside"})
            self.assertTrue(next(c for c in fixture_checks(self.root)
                                 if c.name == "format-check").selected(paths))

    def test_conflict(self):
        self.git("switch", "-q", "parent")
        self.write(SOURCE, "int parent;\n")
        self.commit()
        self.git("switch", "-q", "child")
        self.write(SOURCE, "int child;\n")
        self.commit()
        with self.assertRaisesRegex(Incomplete, "CONFLICT"):
            Runner().grade(self.root, "parent")

    def test_tight_mode(self):
        self.write("scripts/lint_instruction_size_baseline.json", json.dumps({"CLAUDE.md": 300}))
        self.write("CLAUDE.md", "line\n" * 250)
        self.commit()
        self.git("branch", "-f", "parent")
        self.write("CLAUDE.md", "line\n" * 280)
        self.commit()
        self.grade(1, "instruction-size: failed")

    def creation_budget(self, count, budget):
        self.write(SOURCE, 'args.flag("--sample");\n' * count)
        self.write("scripts/lint_creation_args_baseline.json", json.dumps({
            "flags": {"creations/demos/sample": budget},
        }))
        self.commit()

    def test_raised_baseline_matches_its_ratchet(self):
        paths = {
            "instruction-size": "scripts/lint_instruction_size_bytes_baseline.json",
            "creation-args": "scripts/lint_creation_args_baseline.json",
            "cmake-ratchets": "cmake/include_resolution_baseline.txt",
        }
        for path in paths.values():
            self.write(path, "new row\n" if path.endswith(".txt") else '{"new":1}')
        self.commit()
        runner = Runner()
        for check in registry.table(self.root):
            if check.name in paths:
                path = paths[check.name]
                with self.subTest(check=check.name):
                    self.assertTrue(runner.raised_baseline(self.root, check, {path}))
                    self.assertFalse(runner.raised_baseline(
                        self.root, check, set(paths.values()) - {path}))

    def test_raise_before_opening_pr(self):
        self.creation_budget(1, 1)
        self.git("branch", "-f", "parent")
        self.creation_budget(4, 4)
        self.grade(0, "creation-args: needs human:baseline-raise")

    def test_raise_on_unpushed_amend(self):
        self.creation_budget(1, 1)
        self.git("branch", "-f", "parent")
        self.write("README.md", "published\n")
        self.commit()
        self.git("update-ref", "refs/remotes/origin/child", "HEAD")
        self.git("switch", "-q", "parent")
        self.write("other.md", "new base\n")
        self.commit()
        self.git("switch", "-q", "child")
        self.creation_budget(4, 4)
        self.grade(0, "creation-args: needs human:baseline-raise")
        self.write("CLAUDE.md", "[missing](missing.md)\n")
        self.commit()
        self.grade(1, "creation-args: needs human:baseline-raise", "instruction-refs: failed")

    def test_insufficient_raise(self):
        self.creation_budget(1, 1)
        self.git("branch", "-f", "parent")
        self.creation_budget(4, 2)
        self.grade(1, "creation-args: failed")

    def test_fleet_identity(self):
        annotation = "::error title=fleet-tests failed suites::"
        original = findings("fleet-fast", annotation + "one.sh@123", self.root)
        extra = findings("fleet-fast", annotation + "one.sh@123 two.py@567", self.root)
        self.assertEqual(list(extra - original), ["two.py@567"])
        with self.assertRaises(Incomplete):
            findings("fleet-fast", annotation + "one.sh@?", self.root)

    def test_owner_exception_requires_both_tips(self):
        runner = Runner()
        with patch.object(runner, "run", return_value=(0, (
                '{"state":"OPEN","headRefOid":"head","baseRefOid":"base",'
                '"labels":[{"name":"human:baseline-raise"}]}'))):
            self.assertTrue(runner.allowed(self.root, 1, "head", "base"))
            self.assertFalse(runner.allowed(self.root, 1, "other", "base"))
            self.assertFalse(runner.allowed(self.root, 1, "head", "other"))
            self.assertFalse(runner.allowed(self.root, None, "head", "base"))

    def test_wrong_pin(self):
        self.write("requirements-dev.txt", "clang-format==0.0.0\n")
        self.commit()
        self.grade(2, "format-check: not run (install clang-format==0.0.0")

    def test_unresolved_and_dirty(self):
        with self.assertRaisesRegex(Incomplete, "unknown-base"):
            Runner().grade(self.root, "unknown-base")
        self.write("extra", "pending")
        with self.assertRaisesRegex(Incomplete, "unpublished"):
            Runner().grade(self.root, "parent")

    def test_hanging_child(self):
        with self.assertRaises(TimeoutError):
            Runner(0.15).run(self.root, [shutil.which("bash"), "-c",
                                        "(sleep 0.35; touch leaked) & wait"])
        time.sleep(0.45)
        self.assertFalse((self.root / "leaked").exists())


if __name__ == "__main__":
    unittest.main()
