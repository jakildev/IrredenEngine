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
SETTLE_FRAME_MS = {"IRPerfGrid": 400.0, "IRLuaPerfGrid": 400.0, "IRLuaPerfGridEval": 6400.0}
FRAME_SERIES = "--- Frame times (ms) ---\n" + "400.0 " * 60 + "\n"

# Stands in for fleet-run and ir-perf-grid: logs the launch with its shader cache,
# then writes the report or run directory the caller reads.
FAKE_TOOL = """#!{python}
import json, os, sys
from pathlib import Path
name, args = Path(sys.argv[0]).name, sys.argv[1:]
if args == ["ref"]:
    print(json.dumps({{"ms": 90.0}}))
    sys.exit()
root = Path({root!r})
with open(root / "log", "a") as log:
    log.write(json.dumps([name, args, os.environ.get("MESA_SHADER_CACHE_DIR")]) + "\\n")
if name == "fleet-run":
    report = root / json.loads({binaries!r})[args[2]] / "save_files/profile_report.txt"
    report.parent.mkdir(parents=True, exist_ok=True)
    frames = int(args[args.index("--auto-profile") + 1])
    frame_ms = json.loads({frame_ms!r})[args[2]]
    report.write_text("--- Frame times (ms) ---\\n" + f"{{frame_ms}} " * frames)
else:
    run = root / "save_files/perf" / ("abc-" + args[-1])
    run.mkdir(parents=True)
    (run / "manifest.json").write_text(json.dumps(
        {{"cells": [{{"id": args[-1]}}], "frames": 60, "finished_at": "fixture"}}))
"""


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
        self.drop_base_cell = False
        self.unstable_build = False
        self.build_nonce = ""
        self.builds = 0
        self.real_checked = ci_pair.checked
        self.environment = patch.dict(os.environ, {"GITHUB_ACTIONS": "true",
                                                   "RUNNER_ENVIRONMENT": "github-hosted",
                                                   "CCACHE_DIR": ""})
        self.environment.start()
        self.addCleanup(self.environment.stop)
        self.command_patch = patch.object(ci_pair, "checked", self.command)
        self.command_patch.start()
        self.addCleanup(self.command_patch.stop)
        settle_patch = patch.object(ci_gate, "launch_frames", self.settle)
        settle_patch.start()
        self.addCleanup(settle_patch.stop)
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
        self.builds += 1
        nonce = str(self.builds) if self.unstable_build else self.build_nonce
        for target, relative in ci_gate.GATE_TARGET_BINARIES.items():
            binary = self.root / relative
            binary.parent.mkdir(parents=True, exist_ok=True)
            binary.write_text(target + source + nonce)
            content = Path(relative).parent.name + source
            for name in ("shaders", "configs"):
                directory = binary.parent / name
                directory.mkdir(exist_ok=True)
                (directory / "a.glsl").write_text(content)
                if is_head:
                    (directory / "head-only.asset").write_text("head asset")
                else:
                    self.assertFalse((directory / "head-only.asset").exists())

    def matrix(self, label, eval_comparison=False):
        sha = self.head if self.wrong_ref else self.git("rev-parse", "HEAD")
        directory = self.root / "save_files/perf" / (sha[:9] + "-" + label)
        directory.mkdir(parents=True)
        if eval_comparison:
            cell_ids = [f"target={target},zoom=1,sub_mode=full,sub_base=1,grid=16"
                        for target in ci_gate.GATE_TARGET_BINARIES]
            cell_ids.append("target=IRLuaPerfGridEval,zoom=1,sub_mode=full,sub_base=1")
            if self.drop_base_cell and sha == self.base:
                cell_ids.pop()
        else:
            cell_ids = [f"target={target},zoom={zoom},sub_mode=full,sub_base=1"
                        for target in ci_pair.TARGET_BINARIES for zoom in (1, 4)]
        for cell_id in cell_ids:
            (directory / f"{cell_id}.txt").write_text(
                "Frame time: avg=10ms p50=10ms p95=10ms p99=10ms min=10ms max=10ms\n"
                "Steady frame time (first 15 of 60 frames excluded): "
                "avg=10ms p50=10ms p95=10ms p99=10ms min=10ms max=10ms\n" + FRAME_SERIES)
        (directory / "manifest.json").write_text(json.dumps({
            "git_sha": sha[:9], "git_dirty": False, "frames": 60, "finished_at": "fixture",
            "cells": [{"id": cell_id, "status": "ok", "exit_status": 0,
                       "report": f"{cell_id}.txt"} for cell_id in cell_ids]}))
        return directory

    def settle(self, root, target, frames, environment):
        self.calls.append(["settle", target, frames, environment])
        return [SETTLE_FRAME_MS[target]] * frames

    def command(self, command, root, *, capture=False):
        self.calls.append(command)
        if command[0] == "cmake":
            if self.fail_base and self.git("rev-parse", "HEAD") == self.base:
                raise subprocess.CalledProcessError(1, command)
            if command[1] == "--build":
                self.build()
            return None
        if command[0] == "ir-perf-grid":
            self.matrix(command[-1], "--eval-comparison" in command)
            return None
        if command[0] == "ccache":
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

    def steps(self):
        return ["build" if c[:2] == ["cmake", "--build"] else
                f"settle {c[1]}" if c[0] == "settle" else c[-1] for c in self.calls
                if c[0] in ("settle", "ir-perf-grid") or c[:2] == ["cmake", "--build"]]

    def assert_settles_last_long_enough_on_the_normal_cache(self):
        for _, target, frames, environment in (c for c in self.calls if c[0] == "settle"):
            self.assertGreaterEqual(frames * SETTLE_FRAME_MS[target] / 1000,
                                    ci_gate.SETTLE_SECONDS)
            self.assertEqual(environment, {})

    def test_every_binary_settles_between_its_build_and_the_first_timed_cell(self):
        ci_pair.run_pair(self.root, self.base, self.first)
        settled = [f"settle {target}" for target in ci_pair.TARGET_BINARIES]
        self.assertEqual(self.steps(), ["build", *settled, "pair-base",
                                        "build", *settled, "pair-head-return"])
        self.assert_settles_last_long_enough_on_the_normal_cache()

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

    def confirm(self):
        self.matrix("ci-eval", eval_comparison=True)
        ci_gate.merge_eval_run(self.root, "ci")
        ci_pair.run_pair(self.root, self.base, self.first, ci_pair.CONFIRMATION)

    def test_confirmation_measures_the_gates_eight_cells_on_both_refs(self):
        self.confirm()
        output = self.root / "save_files/perf/paired"
        records = json.loads((output / "provenance.json").read_text())
        self.assertEqual([r["sha"] for r in records], [self.head, self.base, self.head])
        for record in records:
            manifest = json.loads(
                (self.root / record["directory"] / "manifest.json").read_text())
            self.assertEqual(len({cell["id"] for cell in manifest["cells"]}), 8)
            self.assertEqual(set(record["binary_sha256"]), set(ci_gate.GATE_TARGET_BINARIES))
        self.assertIn(ci_gate.GATE_BUILD_COMMAND, self.calls)
        spread = (output / "head-repeat-spread.md").read_text()
        self.assertEqual(spread.count("| +0.0% |"), 8)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)

    def test_both_confirming_pairs_settle_every_gate_binary_before_each_matrix(self):
        settled = [f"settle {target}" for target in ci_gate.GATE_TARGET_BINARIES]
        for measure, prefix in ((self.confirm, "pair"), (self.reproduce, "pair-again")):
            self.calls.clear()
            measure()
            self.assertEqual(self.steps(), [
                "build", *settled, f"{prefix}-base", f"{prefix}-base-eval",
                "build", *settled, f"{prefix}-head-return", f"{prefix}-head-return-eval"])
            self.assert_settles_last_long_enough_on_the_normal_cache()

    def reproduce(self):
        first_pair = json.loads(
            (self.root / "save_files/perf/paired/provenance.json").read_text())
        ci_pair.run_pair(self.root, self.base, self.root / first_pair[2]["directory"],
                         ci_pair.REPRODUCTION)

    def test_a_second_pair_measures_the_same_cells_and_leaves_the_first_alone(self):
        self.confirm()
        output = self.root / "save_files/perf/paired"
        first_pair = (output / "provenance.json").read_text()
        self.calls.clear()
        self.reproduce()
        self.assertEqual((output / "provenance.json").read_text(), first_pair)
        records = json.loads(
            (self.root / "save_files/perf/paired-again/provenance.json").read_text())
        self.assertEqual(records[0], json.loads(first_pair)[2])
        self.assertEqual([r["sha"] for r in records], [self.head, self.base, self.head])
        self.assertEqual(len({r["directory"] for r in records + json.loads(first_pair)}), 5)
        for record in records:
            manifest = json.loads(
                (self.root / record["directory"] / "manifest.json").read_text())
            self.assertEqual(len({cell["id"] for cell in manifest["cells"]}), 8)
        self.assertEqual(sum(c == ci_gate.GATE_BUILD_COMMAND for c in self.calls), 2)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)

    def test_a_second_pair_whose_base_build_fails_is_an_error(self):
        self.confirm()
        self.fail_base = True
        with self.assertRaises(subprocess.CalledProcessError):
            self.reproduce()
        self.assertEqual(self.git("rev-parse", "HEAD"), self.head)

    def test_a_second_pair_missing_a_cell_is_an_error(self):
        self.confirm()
        self.drop_base_cell = True
        with self.assertRaisesRegex(ValueError, "identical cells"):
            self.reproduce()

    def test_a_second_head_build_that_differs_is_an_error(self):
        self.confirm()
        self.build_nonce = "other"
        with self.assertRaisesRegex(ValueError, "head builds differ in binary_sha256"):
            self.reproduce()

    def test_a_second_base_build_that_differs_is_an_error(self):
        self.confirm()
        provenance = self.root / "save_files/perf/paired/provenance.json"
        records = json.loads(provenance.read_text())
        records[1]["binary_sha256"]["IRPerfGrid"] = "another build"
        provenance.write_text(json.dumps(records))
        with self.assertRaisesRegex(ValueError, "base builds differ in binary_sha256"):
            self.reproduce()

    def test_a_base_matrix_missing_a_cell_is_an_error(self):
        self.drop_base_cell = True
        with self.assertRaisesRegex(ValueError, "identical cells"):
            self.confirm()

    def test_head_builds_that_differ_are_an_error(self):
        self.unstable_build = True
        with self.assertRaisesRegex(ValueError, "differ in binary_sha256"):
            self.confirm()

    def test_the_compiler_cache_directory_is_not_dirt(self):
        (self.root / ".ccache").mkdir()
        (self.root / ".ccache/entry").write_text("object")
        self.confirm()
        (self.root / "stray").write_text("untracked")
        with self.assertRaisesRegex(ValueError, "clean checkout"):
            ci_pair.run_pair(self.root, self.base, self.first)

    def test_cache_statistics_cover_one_build_and_survive_its_failure(self):
        self.fail_base = True
        self.git("switch", "--detach", self.base)
        with patch.dict(os.environ, {"CCACHE_DIR": "/cache"}):
            with self.assertRaises(subprocess.CalledProcessError):
                ci_pair.build(self.root, ["cmake", "--build", "build"])
        self.assertEqual([c for c in self.calls if c[0] == "ccache"],
                         [["ccache", "--zero-stats"], ["ccache", "--show-stats"]])


class SettleTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def run_matrix(self, diagnostic_base=""):
        tools = self.root / "bin"
        tools.mkdir()
        binaries = json.dumps({target: path.parent.as_posix()
                               for target, path in ci_gate.GATE_TARGET_BINARIES.items()})
        for name in ("fleet-run", "ir-perf-grid"):
            (tools / name).write_text(FAKE_TOOL.format(
                python=sys.executable, root=str(self.root), binaries=binaries,
                frame_ms=json.dumps(SETTLE_FRAME_MS)))
            (tools / name).chmod(0o755)
        environment = {**os.environ, "DIAGNOSTIC_BASE": diagnostic_base,
                       "PATH": f"{tools}{os.pathsep}{os.environ['PATH']}"}
        environment.pop("MESA_SHADER_CACHE_DIR", None)
        subprocess.run([sys.executable, str(PERF / "ci_gate.py"), "matrix", "--label", "ci"],
                       cwd=self.root, env=environment, check=True, stdout=subprocess.DEVNULL)
        return [json.loads(line) for line in (self.root / "log").read_text().splitlines()]

    def assert_settled_first(self, log, targets, matrices):
        self.assertEqual([name for name, _, _ in log],
                         ["fleet-run"] * len(targets) + ["ir-perf-grid"] * matrices)
        settles, timed = log[:len(targets)], log[len(targets):]
        self.assertEqual([args[2] for _, args, _ in settles], list(targets))
        caches = {cache for _, _, cache in settles}
        self.assertEqual(len(caches), 1)
        self.assertFalse(Path(caches.pop()).exists())
        self.assertEqual({cache for _, _, cache in timed}, {None})

    def test_the_first_head_settles_every_gate_binary_on_a_throwaway_cache(self):
        self.assert_settled_first(self.run_matrix(), ci_gate.GATE_TARGET_BINARIES, 2)

    def test_a_diagnostic_head_settles_only_the_binaries_it_built(self):
        self.assert_settled_first(self.run_matrix("abc123"), ci_gate.TARGET_BINARIES, 1)

    def settle(self, frame_ms, estimate_ms, targets):
        launches = []

        def launch(root, target, frames, environment):
            launches.append((target, frames))
            return [frame_ms[target]] * frames

        with patch.object(ci_gate, "launch_frames", launch):
            ci_gate.settle_binaries(self.root, targets, estimate_ms)
        return launches

    def test_a_short_launch_is_repeated_at_the_measured_frame_time(self):
        launches = self.settle({"IRPerfGrid": 200.0}, 400.0, ["IRPerfGrid"])
        self.assertEqual(launches, [("IRPerfGrid", 91), ("IRPerfGrid", 181)])

    def test_later_binaries_are_sized_from_the_measured_one(self):
        frame_ms = {"IRPerfGrid": 500.0, "IRLuaPerfGrid": 500.0, "IRLuaPerfGridEval": 8000.0}
        launches = self.settle(frame_ms, 400.0, frame_ms)
        self.assertEqual(launches, [("IRPerfGrid", 91), ("IRLuaPerfGrid", 81),
                                    ("IRLuaPerfGridEval", 7)])

    def test_a_binary_that_never_reaches_the_floor_is_an_error(self):
        with patch.object(ci_gate, "launch_frames", lambda *_: [100.0]):
            with self.assertRaisesRegex(ValueError, "did not reach"):
                ci_gate.settle_binaries(self.root, ["IRPerfGrid"], 400.0)

    def test_a_failed_settle_launch_is_an_error(self):
        failed = subprocess.CompletedProcess(["fleet-run"], 124, stdout="killed")
        with patch.object(ci_gate.subprocess, "run", return_value=failed):
            with self.assertRaises(subprocess.CalledProcessError):
                ci_gate.launch_frames(self.root, "IRPerfGrid", 5, {})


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
    unittest.main(buffer=True)
