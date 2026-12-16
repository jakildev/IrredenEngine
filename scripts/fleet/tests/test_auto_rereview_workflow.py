#!/usr/bin/env python3
"""Exercise auto-rereview's classify step as GitHub Actions runs it."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORKFLOW = ROOT / ".github/workflows/auto-rereview.yml"
SCRIPTS = ROOT / "scripts"
SIBLING_WORKFLOWS = (
    ROOT / ".github/workflows/comment-refs.yml",
    ROOT / ".github/workflows/instruction-size.yml",
    ROOT / ".github/workflows/pr-closes-lint.yml",
)
BASH = shutil.which("bash") or "bash"


def run(
    *args: str,
    cwd: Path,
    check: bool = True,
    env: dict[str, str] | None = None,
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        args,
        cwd=cwd,
        check=check,
        env=env,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )


def extract_classify_run(text: str) -> str:
    lines = text.splitlines()
    classify = next(
        (index for index, line in enumerate(lines) if line.strip() == "id: classify"),
        None,
    )
    if classify is None:
        raise ValueError("classify step id is missing")

    run_line = next(
        (index for index in range(classify + 1, len(lines)) if lines[index].strip() == "run: |"),
        None,
    )
    if run_line is None:
        raise ValueError("classify step run block is missing")

    body: list[str] = []
    for line in lines[run_line + 1 :]:
        if line and len(line) - len(line.lstrip()) <= 8:
            break
        body.append(line)
    if not body:
        raise ValueError("classify step run block is empty")

    indentation = min(
        len(line) - len(line.lstrip()) for line in body if line.strip()
    )
    return "\n".join(line[indentation:] if line.strip() else "" for line in body)


def extract_job_if(text: str) -> str:
    match = re.search(
        r"^  swap-approval-label:\n(?:.*\n)*?^    if: (.+)$",
        text,
        re.MULTILINE,
    )
    if match is None:
        raise ValueError("swap-approval-label job if is missing")
    return match.group(1)


def extract_scripts_expression(text: str) -> str:
    match = re.search(r"^      SCRIPTS: (.+)$", text, re.MULTILINE)
    if match is None:
        raise ValueError("job SCRIPTS line is missing")
    return match.group(1)


def extract_scripts_layouts(expression: str) -> tuple[str, str]:
    match = re.fullmatch(
        r"\${{\s*github\.repository\s*==\s*'[^']+'\s*"
        r"&&\s*'([^']+)'\s*\|\|\s*'([^']+)'\s*}}",
        expression,
    )
    if match is None:
        raise ValueError("job SCRIPTS expression has an unsupported shape")
    return match.group(1), match.group(2)


def validate_workflow(path: Path) -> str:
    text = path.read_text()
    if "fleet:approved" not in extract_job_if(text):
        raise ValueError("job if must require fleet:approved")

    expressions = [extract_scripts_expression(text)]
    expressions.extend(
        extract_scripts_expression(sibling.read_text())
        for sibling in SIBLING_WORKFLOWS
    )
    if len(set(expressions)) != 1:
        raise ValueError("SCRIPTS expression differs from sibling workflows")

    run_block = extract_classify_run(text)
    script = re.search(r'\$SCRIPTS(/[^"\s]+)', run_block)
    if script is None:
        raise ValueError("classify run block does not invoke a SCRIPTS path")
    if not (SCRIPTS / script.group(1).lstrip("/")).is_file():
        raise ValueError("classify run block names a missing script")
    return run_block


class AutoRereviewWorkflowTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tempdir = tempfile.TemporaryDirectory()
        self.root = Path(self.tempdir.name)
        self.run_block = validate_workflow(WORKFLOW)
        scripts_expression = extract_scripts_expression(WORKFLOW.read_text())
        self.engine_scripts, self.caller_scripts = extract_scripts_layouts(
            scripts_expression
        )

    def tearDown(self) -> None:
        self.tempdir.cleanup()

    def make_repo(self, name: str) -> Path:
        repo = self.root / name
        run("git", "init", "-q", "--initial-branch=master", str(repo), cwd=self.root)
        run("git", "config", "user.name", "test", cwd=repo)
        run("git", "config", "user.email", "test@example.invalid", cwd=repo)
        (repo / "base.txt").write_text("base\n")
        run("git", "add", "base.txt", cwd=repo)
        run("git", "commit", "-qm", "base", cwd=repo)
        return repo

    def classify(
        self,
        repo: Path,
        scripts_path: str,
        before: str,
        after: str,
        base: str,
    ) -> subprocess.CompletedProcess[str]:
        output = repo / "github-output"
        env = os.environ | {
            "BEFORE": before,
            "AFTER": after,
            "BASE_SHA": base,
            "SCRIPTS": scripts_path,
            "GITHUB_OUTPUT": str(output),
        }
        result = run(BASH, "-e", "-c", self.run_block, cwd=repo, check=False, env=env)
        result.output = output.read_text() if output.exists() else ""
        return result

    def fixture_pair(self, name: str, content_change: bool) -> tuple[Path, str, str, str]:
        repo = self.make_repo(name)
        run("git", "checkout", "-qb", "feature", cwd=repo)
        (repo / "feature.txt").write_text("first\n")
        run("git", "add", "feature.txt", cwd=repo)
        run("git", "commit", "-qm", "feature", cwd=repo)
        before = run("git", "rev-parse", "HEAD", cwd=repo).stdout.strip()
        if content_change:
            (repo / "feature.txt").write_text("changed\n")
            run("git", "add", "feature.txt", cwd=repo)
            run("git", "commit", "-qm", "content change", cwd=repo)
            after = run("git", "rev-parse", "HEAD", cwd=repo).stdout.strip()
            base = run("git", "rev-parse", "master", cwd=repo).stdout.strip()
        else:
            run("git", "checkout", "-q", "master", cwd=repo)
            (repo / "upstream.txt").write_text("upstream\n")
            run("git", "add", "upstream.txt", cwd=repo)
            run("git", "commit", "-qm", "upstream", cwd=repo)
            base = run("git", "rev-parse", "HEAD", cwd=repo).stdout.strip()
            run("git", "checkout", "-q", "feature", cwd=repo)
            run("git", "rebase", "-q", "master", cwd=repo)
            after = run("git", "rev-parse", "HEAD", cwd=repo).stdout.strip()
        return repo, before, after, base

    def populate_scripts(self, repo: Path, scripts_path: str) -> None:
        destination = repo / scripts_path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(SCRIPTS, destination)

    def assert_layout_reads(self, scripts_path: str) -> None:
        for suffix, content_change, expected in (
            ("rebase", False, "rebase_only=true"),
            ("content", True, "rebase_only=false"),
        ):
            repo, before, after, base = self.fixture_pair(
                f"{scripts_path.replace('/', '_')}-{suffix}",
                content_change,
            )
            self.populate_scripts(repo, scripts_path)
            result = self.classify(repo, scripts_path, before, after, base)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(expected, result.output)

    def test_checked_in_workflow_runs_under_both_script_layouts(self) -> None:
        self.assert_layout_reads(self.engine_scripts)
        self.assert_layout_reads(self.caller_scripts)

    def test_workflow_header_names_this_suite(self) -> None:
        self.assertIn(
            "scripts/fleet/tests/test_auto_rereview_workflow.py",
            WORKFLOW.read_text(),
        )

    def test_caller_layout_without_checked_out_scripts_fails(self) -> None:
        repo, before, after, base = self.fixture_pair("caller-missing", False)
        result = self.classify(repo, self.caller_scripts, before, after, base)
        self.assertNotEqual(result.returncode, 0)

    def test_mutated_workflow_contracts_are_rejected(self) -> None:
        original = WORKFLOW.read_text()
        mutations = {
            "job-if": original.replace(
                "if: contains(github.event.pull_request.labels.*.name, 'fleet:approved')",
                "if: true",
                1,
            ),
            "script-path": original.replace(
                'bash "$SCRIPTS/fleet/classify-auto-rereview.sh"',
                'bash "$SCRIPTS/fleet/missing-classifier.sh"',
                1,
            ),
            "scripts-expression": original.replace(
                "SCRIPTS: ${{ github.repository == 'jakildev/IrredenEngine' && "
                "'scripts' || '.irreden-engine-ci/scripts' }}",
                "SCRIPTS: scripts",
                1,
            ),
        }
        for name, text in mutations.items():
            mutated = self.root / f"{name}.yml"
            mutated.write_text(text)
            self.assertNotEqual(text, original)
            with self.assertRaises(ValueError, msg=name):
                validate_workflow(mutated)


if __name__ == "__main__":
    unittest.main()
