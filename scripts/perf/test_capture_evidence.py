"""Capture evidence accepts guarded records and ratchets only new refusals."""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = Path(__file__).with_name("capture_evidence.py")
FIXTURES = Path(__file__).parent / "tests" / "capture_evidence"
REAL_RECORDS = {
    "unknown": ROOT / "docs/perf/metal-frame-overlap/presented-correction/raw/"
    "offscreen-0/r1/million-head-overlap/manifest.json",
    "breach": ROOT / "docs/perf/fog-ceiling-retention/body-exemption-first/"
    "excluded-head-identity-2-quiet-breach/manifest.json",
    "refused": ROOT / "docs/perf/current-master-qualification/"
    "refused-44e89a222/release-profiling-on-yaw0/round-1/manifest.json",
    "guarded": ROOT / "docs/perf/input-latency/baseline/round-1-cpu/manifest.json",
}


class CaptureEvidenceTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.records = self.root / "records"
        shutil.copytree(FIXTURES, self.records)

    def run_tool(self, *args: str, cwd: Path | None = None):
        return subprocess.run(
            [sys.executable, str(TOOL), *args],
            cwd=cwd or self.root,
            capture_output=True,
            text=True,
        )

    def one(self, name: str) -> Path:
        target = self.root / "one"
        shutil.copytree(self.records / name, target)
        return target

    def test_real_records_accept_only_guarded(self):
        expected = {"guarded": 0, "unknown": 1, "breach": 1, "refused": 1}
        for name, code in expected.items():
            with self.subTest(name=name):
                result = self.run_tool(str(self.records / name))
                self.assertEqual(result.returncode, code, result.stdout + result.stderr)
                self.assertIn(name, result.stdout)

    def test_real_fixtures_remain_exact_copies(self):
        for name, source in REAL_RECORDS.items():
            with self.subTest(name=name):
                self.assertEqual(
                    (FIXTURES / name / "manifest.json").read_bytes(), source.read_bytes()
                )

    def test_unknown_is_accepted_only_under_a_guarded_hold(self):
        target = self.one("unknown")
        (target / "quiet.report").write_text("GUARDED\n")
        result = self.run_tool(str(target))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("accepted (unknown)", result.stdout)
        (target / "quiet.report").write_text("BREACH\npane busy\n")
        result = self.run_tool(str(target))
        self.assertEqual(result.returncode, 1)
        self.assertIn("refused (unknown)", result.stdout)

    def test_guarded_mutations_are_refused(self):
        target = self.one("guarded")
        manifest = target / "manifest.json"
        document = json.loads(manifest.read_text())
        document["runs"][0]["quiet"] = "unguarded"
        manifest.write_text(json.dumps(document))
        self.assertEqual(self.run_tool(str(target)).returncode, 1)
        del document["runs"][0]["quiet"]
        manifest.write_text(json.dumps(document))
        result = self.run_tool(str(target))
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing", result.stdout)

    def test_matrix_and_report_take_their_tool_written_hold_verdict(self):
        matrix = self.root / "matrix"
        matrix.mkdir()
        (matrix / "manifest.json").write_text('{"cells": []}')
        (matrix / "quiet.report").write_text("GUARDED\n")
        self.assertEqual(self.run_tool(str(matrix)).returncode, 0)
        report = self.root / "stage"
        report.mkdir()
        (report / "report.json").write_text('{"guard": {"outcome": "BREACH"}}')
        result = self.run_tool(str(report))
        self.assertEqual(result.returncode, 1)
        self.assertIn("guard: refused (breach)", result.stdout)
        (report / "report.json").write_text('{"runs": []}')
        result = self.run_tool(str(report))
        self.assertEqual(result.returncode, 1)
        self.assertIn("guard: refused (missing)", result.stdout)

    def test_diagnostics_and_set_asides_are_listed_but_not_counted(self):
        diagnostic = self.one("breach")
        (diagnostic / "DIAGNOSTIC").write_text("comparison only\n")
        result = self.run_tool(str(diagnostic))
        self.assertEqual(result.returncode, 0)
        self.assertIn("diagnostic: comparison only", result.stdout)
        for name in ("matrix.contaminated", "round.rejected-1"):
            with self.subTest(name=name):
                set_aside = self.root / name
                shutil.copytree(self.records / "breach", set_aside)
                result = self.run_tool(str(set_aside))
                self.assertEqual(result.returncode, 0)
                self.assertIn("set aside", result.stdout)

    def test_a_truncated_manifest_is_refused_unless_it_is_not_counted(self):
        target = self.one("breach")
        manifest = target / "manifest.json"
        manifest.write_text(manifest.read_text()[:200])
        result = self.run_tool(str(target))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("invalid-json", result.stdout)
        set_aside = self.root / "round.contaminated"
        shutil.copytree(target, set_aside)
        (target / "DIAGNOSTIC").write_text("cut short\n")
        for path, reason in ((target, "diagnostic: cut short"), (set_aside, "set aside")):
            with self.subTest(reason=reason):
                result = self.run_tool(str(path))
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn(reason, result.stdout)

    def test_a_path_without_a_record_is_an_error(self):
        empty = self.root / "empty"
        empty.mkdir()
        result = self.run_tool(str(empty))
        self.assertEqual(result.returncode, 2)
        self.assertIn("no capture record", result.stderr)

    def test_each_path_must_contain_a_record(self):
        empty = self.root / "empty"
        empty.mkdir()
        result = self.run_tool(str(self.records / "guarded"), str(empty))
        self.assertEqual(result.returncode, 2)
        self.assertIn(str(empty.relative_to(self.root)), result.stderr)


class RatchetTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.repo = Path(temporary.name)
        self.git("init", "-q")
        self.git("config", "user.name", "fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        self.records = self.repo / "docs" / "perf"
        shutil.copytree(FIXTURES / "unknown", self.records / "unknown")
        self.git("add", "docs/perf")
        self.git("commit", "-qm", "base")
        self.base = self.git("rev-parse", "HEAD")

    def git(self, *args: str) -> str:
        return subprocess.run(
            ["git", *args], cwd=self.repo, check=True, capture_output=True, text=True
        ).stdout.strip()

    def commit(self, message: str = "head") -> None:
        self.git("add", "-A")
        self.git("commit", "-qm", message)

    def run_tool(self):
        return subprocess.run(
            [sys.executable, str(TOOL), "--against", self.base, "docs/perf"],
            cwd=self.repo,
            capture_output=True,
            text=True,
        )

    def test_an_existing_refusal_is_inherited_after_an_unrelated_edit(self):
        manifest = self.records / "unknown" / "manifest.json"
        document = json.loads(manifest.read_text())
        document["note"] = "text only"
        manifest.write_text(json.dumps(document))
        self.commit()
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("INHERITED", result.stdout)

    def test_a_different_refusal_overwriting_a_record_is_new(self):
        manifest = self.records / "unknown" / "manifest.json"
        document = json.loads(manifest.read_text())
        document["runs"][0]["quiet"] = "breach"
        manifest.write_text(json.dumps(document))
        self.commit()
        result = self.run_tool()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("REFUSED", result.stdout)

    def test_a_new_run_with_the_same_refusal_is_new(self):
        manifest = self.records / "unknown" / "manifest.json"
        document = json.loads(manifest.read_text())
        document["runs"][0]["launched_utc"] = "2099-01-01T00:00:00Z"
        document["runs"][0]["finished_utc"] = "2099-01-01T00:01:00Z"
        manifest.write_text(json.dumps(document))
        self.commit()
        result = self.run_tool()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("REFUSED", result.stdout)

    def test_a_new_matrix_or_report_with_the_same_refusal_is_new(self):
        matrix = {
            "started_at": "2026-01-01T00:00:00Z",
            "finished_at": "2026-01-01T00:01:00Z",
            "git_sha": "aaaaaaaaa",
            "cells": [],
        }
        report = {
            "guard": {"outcome": "BREACH"},
            "wall_seconds": 60.5,
            "runs": [{"started": 1.0, "ended": 2.0}],
        }
        cases = [
            ("manifest.json", matrix, "started_at", "2099-01-01T00:00:00Z"),
            ("manifest.json", matrix, "finished_at", "2099-01-01T00:01:00Z"),
            ("manifest.json", matrix, "git_sha", "bbbbbbbbb"),
            ("report.json", report, "wall_seconds", 61.5),
            ("report.json", report, "runs", [{"started": 3.0, "ended": 4.0}]),
        ]
        for name, document, key, value in cases:
            with self.subTest(name=name, key=key):
                record = self.records / "capture" / name
                record.parent.mkdir(exist_ok=True)
                record.write_text(json.dumps(document))
                self.commit("old capture")
                self.base = self.git("rev-parse", "HEAD")

                record.write_text(json.dumps({**document, "note": "text only"}))
                self.commit("text edit")
                result = self.run_tool()
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn("INHERITED", result.stdout)

                record.write_text(json.dumps({**document, key: value}))
                self.commit("new capture")
                result = self.run_tool()
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("REFUSED", result.stdout)

    def test_a_path_git_would_quote_is_graded(self):
        for name in ("café", "two words", 'say "hi"'):
            with self.subTest(name=name):
                self.git("reset", "--hard", self.base)
                target = self.records / name
                try:
                    shutil.copytree(FIXTURES / "breach", target)
                except OSError:
                    self.skipTest(f"this filesystem has no name {name!r}")
                self.commit()
                result = self.run_tool()
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("REFUSED", result.stdout)

    def test_an_identical_move_is_inherited_but_a_copy_is_new(self):
        moved = self.records / "moved"
        (self.records / "unknown").rename(moved)
        self.commit("move")
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("INHERITED", result.stdout)

        self.git("reset", "--hard", self.base)
        shutil.copytree(self.records / "unknown", self.records / "copy")
        self.commit("copy")
        result = self.run_tool()
        self.assertEqual(result.returncode, 1)
        self.assertIn("REFUSED", result.stdout)
        print("EVIDENCE: copied unguarded record\n" + result.stdout.strip())

    def test_a_similar_replacement_at_a_new_path_is_new(self):
        old = self.records / "unknown"
        replacement = self.records / "replacement"
        old.rename(replacement)
        manifest = replacement / "manifest.json"
        document = json.loads(manifest.read_text())
        document["runs"][0]["quiet"] = "unguarded"
        manifest.write_text(json.dumps(document, indent=2))
        self.commit()
        result = self.run_tool()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("REFUSED", result.stdout)

    def test_a_new_diagnostic_record_is_listed_and_green(self):
        target = self.records / "diagnostic-copy"
        shutil.copytree(self.records / "unknown", target)
        (target / "DIAGNOSTIC").write_text("comparison only\n")
        self.commit("diagnostic copy")
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("diagnostic: comparison only", result.stdout)
        print("EVIDENCE: diagnostic copy\n" + result.stdout.strip())

    def test_a_hold_or_diagnostic_change_regrades_covered_records(self):
        (self.records / "quiet.report").write_text("BREACH\n")
        self.commit("hold")
        result = self.run_tool()
        self.assertEqual(result.returncode, 1)
        self.assertIn("REFUSED", result.stdout)

        self.git("reset", "--hard", self.base)
        marker = self.records / "DIAGNOSTIC"
        marker.write_text("not evidence\n")
        self.commit("diagnostic")
        self.base = self.git("rev-parse", "HEAD")
        marker.unlink()
        self.commit("remove diagnostic")
        result = self.run_tool()
        self.assertEqual(result.returncode, 1)
        self.assertIn("REFUSED", result.stdout)

    def test_no_capture_change_is_green(self):
        (self.repo / "README.md").write_text("unrelated\n")
        self.commit()
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("no changed capture records", result.stdout)

    def test_against_works_from_a_subdirectory(self):
        manifest = self.records / "unknown" / "manifest.json"
        document = json.loads(manifest.read_text())
        document["runs"][0]["quiet"] = "breach"
        manifest.write_text(json.dumps(document))
        self.commit()
        result = subprocess.run(
            [
                sys.executable,
                str(TOOL),
                "--against",
                self.base,
                ".",
            ],
            cwd=self.records,
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("REFUSED", result.stdout)


if __name__ == "__main__":
    unittest.main()
