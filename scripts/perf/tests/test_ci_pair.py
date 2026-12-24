#!/usr/bin/env python3
"""Execute paired-ref orchestration against local commits and synthetic matrices."""

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

PERF = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PERF))
import ci_gate  # noqa: E402
import ci_pair  # noqa: E402

WORKFLOW = PERF.parents[1] / ".github/workflows/perf-gate.yml"


class PairTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "repo"
        self.root.mkdir()
        self.git("init", "-q")
        self.git("config", "user.name", "fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        (self.root / ".gitignore").write_text("build/\nsave_files/\n")
        self.base = self.commit("base")
        self.head = self.commit("head")
        self.calls = []
        self.fail_base = False
        self.wrong_ref = False
        self.real_checked = ci_pair.checked
        self.environment = patch.dict(os.environ, {"GITHUB_ACTIONS": "true",
                                                   "RUNNER_ENVIRONMENT": "github-hosted"})
        self.environment.start()
        self.addCleanup(self.environment.stop)
        self.command_patch = patch.object(ci_pair, "checked", self.command)
        self.command_patch.start()
        self.addCleanup(self.command_patch.stop)
        self.build()
        self.first = self.matrix("ci")

    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.root, text=True,
                                       stderr=subprocess.DEVNULL).strip()

    def commit(self, content):
        (self.root / "source").write_text(content)
        self.git("add", ".gitignore", "source")
        self.git("commit", "-qm", content)
        return self.git("rev-parse", "HEAD")

    def build(self):
        source = (self.root / "source").read_text()
        is_head = self.git("rev-parse", "HEAD") == self.head
        for target, relative in ci_pair.TARGET_BINARIES.items():
            binary = self.root / relative
            binary.parent.mkdir(parents=True, exist_ok=True)
            binary.write_text(target + source)
            content = binary.read_text()
            for name in ("shaders", "configs"):
                directory = binary.parent / name
                directory.mkdir(exist_ok=True)
                (directory / "a.glsl").write_text(content)
                if is_head:
                    (directory / "head-only.asset").write_text("head asset")
                else:
                    self.assertFalse((directory / "head-only.asset").exists())

    def matrix(self, label):
        sha = self.head if self.wrong_ref else self.git("rev-parse", "HEAD")
        directory = self.root / "save_files/perf" / (sha[:9] + "-" + label)
        directory.mkdir(parents=True)
        cells = []
        for target in ci_pair.TARGET_BINARIES:
            for zoom in (1, 4):
                cell_id = f"target={target},zoom={zoom},sub_mode=full,sub_base=1"
                report = cell_id + ".txt"
                cells.append({"id": cell_id, "status": "ok", "exit_status": 0,
                              "report": report})
                (directory / report).write_text(
                    "Frame time: avg=10ms p50=10ms p95=10ms p99=10ms min=10ms max=10ms\n"
                    "Steady frame time (first 15 of 60 frames excluded): "
                    "avg=10ms p50=10ms p95=10ms p99=10ms min=10ms max=10ms\n")
        (directory / "manifest.json").write_text(json.dumps({
            "git_sha": sha[:9], "git_dirty": False, "cells": cells,
            "finished_at": "fixture"}))
        return directory

    def command(self, command, root, *, capture=False):
        self.calls.append(command)
        if command[0] == "cmake":
            if self.fail_base and self.git("rev-parse", "HEAD") == self.base:
                raise subprocess.CalledProcessError(1, command)
            if command[1] == "--build":
                self.build()
            return None
        if command[0] == "ir-perf-grid":
            self.matrix(command[-1])
            return None
        return self.real_checked(command, root, capture=capture)

    def test_measures_both_refs_and_returns_to_head(self):
        ci_pair.run_pair(self.root, self.base, self.first)
        output = self.root / "save_files/perf/paired"
        records = json.loads((output / "provenance.json").read_text())
        self.assertEqual([r["sha"] for r in records], [self.head, self.base, self.head])
        self.assertEqual(records[0]["binary_sha256"], records[2]["binary_sha256"])
        self.assertNotEqual(records[0]["shader_sha256"], records[1]["shader_sha256"])
        self.assertEqual(set(records[0]["binary_sha256"]), set(ci_pair.TARGET_BINARIES))
        matrix = next(c for c in self.calls if c[0] == "ir-perf-grid")
        self.assertEqual(matrix[matrix.index("--target") + 1], "both")
        build = next(c for c in self.calls if c[:2] == ["cmake", "--build"])
        self.assertTrue(set(ci_pair.TARGET_BINARIES).issubset(build))
        self.assertEqual(len(list(output.glob("*.md"))), 3)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)
        self.assertEqual(self.git("status", "--porcelain"), "")

    def test_build_failure_restores_head_and_retains_provenance(self):
        self.fail_base = True
        with self.assertRaises(subprocess.CalledProcessError):
            ci_pair.run_pair(self.root, self.base, self.first)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)
        self.assertTrue((self.root / "save_files/perf/paired/provenance.json").exists())

    def test_wrong_measured_ref_is_rejected(self):
        self.wrong_ref = True
        with self.assertRaisesRegex(ValueError, "clean measured commit"):
            ci_pair.run_pair(self.root, self.base, self.first)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)

    def test_missing_report_is_rejected_before_switching(self):
        first = json.loads((self.first / "manifest.json").read_text())["cells"][0]
        (self.first / first["report"]).unlink()
        with self.assertRaisesRegex(ValueError, "missing measurements"):
            ci_pair.run_pair(self.root, self.base, self.first)
        self.assertFalse(any(c[:2] == ["git", "switch"] for c in self.calls))

    def test_local_or_dirty_checkout_is_rejected(self):
        with patch.dict(os.environ, {"RUNNER_ENVIRONMENT": "self-hosted"}):
            with self.assertRaisesRegex(ValueError, "disposable"):
                ci_pair.run_pair(self.root, self.base, self.first)
        (self.root / "source").write_text("uncommitted")
        with self.assertRaisesRegex(ValueError, "clean checkout"):
            ci_pair.run_pair(self.root, self.base, self.first)
        self.assertFalse(any(c[0] == "cmake" for c in self.calls))


class WorkflowTest(unittest.TestCase):
    def test_workflow_uses_shared_gate_definition(self):
        workflow = WORKFLOW.read_text()
        self.assertIn("run: python3 scripts/perf/ci_gate.py build", workflow)
        self.assertIn(
            "run: python3 scripts/perf/ci_gate.py matrix --label ci", workflow
        )
        self.assertEqual(list(ci_pair.TARGET_BINARIES), ["IRPerfGrid", "IRLuaPerfGrid"])
        self.assertEqual(list(ci_gate.GATE_TARGET_BINARIES), [
            "IRPerfGrid", "IRLuaPerfGrid", "IRLuaPerfGridEval"
        ])
        original = ci_gate.matrix_commands("fixture")[0]
        self.assertEqual(original[original.index("--target") + 1], "both")
        supplemental = ci_gate.matrix_commands("fixture")[1]
        self.assertIn("--eval-comparison", supplemental)
        self.assertEqual(supplemental[supplemental.index("--frames") + 1], "60")
        self.assertEqual(
            supplemental[supplemental.index("--eval-grid-64-frames") + 1], "14"
        )
        self.assertEqual(supplemental[-1], "fixture-eval")
        self.assertEqual(len(ci_gate.matrix_commands("fixture", include_eval=False)), 1)
        build_step = workflow.split(
            "      - name: Build C++, CODEGEN and EVAL perf grids + ir_ref_bench\n"
        )[1].split("      - name:", 1)[0]
        self.assertIn("DIAGNOSTIC_BASE: ${{ inputs.diagnostic_base }}", build_step)

    def test_dispatch_cannot_publish_diagnostic_measurements(self):
        workflow = WORKFLOW.read_text()
        marker = "      - name: Update baseline on the perf-baseline branch\n"
        condition = re.search(r"        if: (.+)", workflow.split(marker)[1])[1]
        for event, ref, expected in (("push", "", True), ("pull_request", "", False),
                                     ("workflow_dispatch", "", True),
                                     ("workflow_dispatch", "abc123", False)):
            expression = condition.replace("github.event_name", repr(event)).replace(
                "inputs.diagnostic_base", repr(ref)).replace("||", "or").replace("&&", "and")
            self.assertEqual(eval(expression, {"__builtins__": {}}), expected)
        self.assertIn("PAIR_BASE_REF: ${{ inputs.diagnostic_base }}", workflow)
        self.assertIn("run: python3 scripts/perf/ci_pair.py", workflow)


class EvalMergeTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.perf = self.root / "save_files/perf"
        self.primary = self.write_run("abc-ci", "quick", 60, range(4))
        self.supplemental = self.write_run(
            "abc-ci-eval", "eval_comparison", {"grid_16": 60, "grid_64": 14},
            range(4, 8)
        )

    def write_run(self, name, matrix, frames, ids):
        directory = self.perf / name
        directory.mkdir(parents=True)
        cells = []
        for cell_number in ids:
            cell_id = f"cell-{cell_number}"
            cells.append({"id": cell_id, "report": f"{cell_id}.txt"})
            (directory / f"{cell_id}.txt").write_text(f"report {cell_number}\n")
            (directory / f"{cell_id}.log").write_text(f"log {cell_number}\n")
        (directory / "manifest.json").write_text(json.dumps({
            "matrix": matrix,
            "frames": frames,
            "finished_at": name,
            "cells": cells,
        }))
        return directory

    def test_merges_manifests_and_reports_then_removes_supplemental(self):
        merged = ci_gate.merge_eval_run(self.root, "ci")
        manifest = json.loads((merged / "manifest.json").read_text())

        self.assertEqual(len(manifest["cells"]), 8)
        self.assertEqual(manifest["frames"], 60)
        self.assertEqual(manifest["supplemental_frames"], {
            "grid_16": 60,
            "grid_64": 14,
        })
        self.assertEqual(manifest["finished_at"], "abc-ci-eval")
        self.assertEqual(manifest["supplemental_matrix"], "eval_comparison")
        for cell_number in range(8):
            self.assertTrue((merged / f"cell-{cell_number}.txt").is_file())
            self.assertTrue((merged / f"cell-{cell_number}.log").is_file())
        self.assertFalse(self.supplemental.exists())

    def test_duplicate_id_leaves_both_runs_untouched(self):
        original_manifest = (self.primary / "manifest.json").read_text()
        manifest_path = self.supplemental / "manifest.json"
        manifest = json.loads(manifest_path.read_text())
        manifest["cells"][0]["id"] = "cell-0"
        manifest_path.write_text(json.dumps(manifest))

        with self.assertRaisesRegex(ValueError, "duplicates cells"):
            ci_gate.merge_eval_run(self.root, "ci")

        self.assertEqual((self.primary / "manifest.json").read_text(), original_manifest)
        self.assertTrue(self.supplemental.exists())
        self.assertFalse((self.primary / "cell-4.txt").exists())


if __name__ == "__main__":
    unittest.main()
