"""stage_capture.py against scratch checkouts, a scripted fleet-run and an ir-acquire stub.

The real perf_grid_matrix.sh drives every run; only the engine run and the
lock holder are stubs.
"""

import json
import os
import shlex
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

import stage_capture
from repeat_profile import RENDER_EXPERIMENT_ENV

TOOL = Path(stage_capture.__file__).resolve()
ZOOMS = ("1", "4")
CELLS = tuple(f"target=IRPerfGrid,zoom={z},sub_mode=full,sub_base=1" for z in ZOOMS)

FLEET_RUN_STUB = textwrap.dedent('''\
    #!/usr/bin/env python3
    import json, os, sys
    from pathlib import Path
    args = sys.argv[1:]
    side = json.loads(os.environ["STUB_SIDES"])[os.getcwd()]
    log = Path(os.environ["STUB_RUN_LOG"])
    prior = [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []
    targeted = "--zoom" not in args
    if targeted:
        target = args[0]
        preset = args.index("--config-preset")
        preset_lines = Path(args[preset + 1]).read_text().splitlines()
        config_args = args[preset + 2:]
        config = " ".join(config_args)
        zoom = target
    else:
        target = "IRPerfGrid"
        preset_lines = None
        zoom = args[args.index("--zoom") + 1]
        config = " ".join(args[args.index("--base-subdivisions") + 2:])
    n = 1 + sum(p["side"] == side and p["config"] == config and p["zoom"] == zoom for p in prior)
    names = json.loads(os.environ["STUB_RENDER_NAMES"])
    with log.open("a") as out:
        render = {k: os.environ[k] for k in names if k in os.environ}
        out.write(json.dumps({"side": side, "config": config, "zoom": zoom, "n": n,
                              "target": target, "argv": args, "render": render,
                              "preset": preset_lines}) + "\\n")
    clock, step = os.environ.get("IR_STAGE_CAPTURE_CLOCK_FILE"), os.environ.get("STUB_CLOCK_STEP")
    if clock and step:
        Path(clock).write_text(repr(float(Path(clock).read_text()) + float(step)))
    script = json.loads(Path(os.environ["STUB_SCRIPT"]).read_text())
    key = f"{side}|{config}|{zoom}"
    build = os.environ["IRREDEN_BUILD_DIR"]
    print("ir-run: running debug tree " + script.get("wrong_build", {}).get(f"{key}|{n}", build))
    if f"{key}|{n}" in script.get("missing", []):
        sys.exit(1)
    stages = {"steadyStage": 0.5}
    for name, rounds in script.get("stages", {}).get(key, {}).items():
        stages[name] = rounds[n - 1]
    rows = "\\n".join(f"{name} {ms:.3f} 0.100 1.000 600 {ms:.3f} 0" for name, ms in stages.items())
    demos = {"IRPerfGrid": "perf_grid", "IRGpuParticles": "gpu_particles",
             "IRShapeDebug": "shape_debug", "IRCanvasStress": "canvas_stress"}
    report = Path(build) / "creations/demos" / demos[target] / "save_files/profile_report.txt"
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(
        "Workload: perf_grid stub\\n"
        "Frame time:   avg=8.40ms   p50=8.33ms   p95=8.62ms   p99=9.04ms"
        "   min=7.63ms   max=17.82ms\\n"
        "Steady frame time (first 150 of 600 frames excluded):   avg=8.33ms   p50=8.32ms"
        "   p95=8.62ms   p99=9.01ms   min=7.63ms   max=9.05ms\\n"
        "--- GPU frame timing ---\\n"
        "Coverage: supported=1 attempted=600 valid=600 invalid=0 commandBuffers=600\\n"
        "Metric Avg(ms) Min(ms) Max(ms) Samples\\n"
        "commandBufferSpans 5.199 2.448 9.512 600\\n"
        "--- GPU stage timing ---\\n"
        "Format: exclusive+window\\n"
        "Stage Avg(ms) Min(ms) Max(ms) Samples Window(ms) WindowOnly\\n" + rows + "\\n")
    if f"{key}|{n}" in script.get("fail_after_report", []):
        sys.exit(1)
''')

ACQUIRE_STUB = textwrap.dedent('''\
    #!/usr/bin/env python3
    import json, os, subprocess, sys
    args = sys.argv[1:]
    with open(os.environ["STUB_ACQUIRE_LOG"], "a") as log:
        log.write(json.dumps(args) + "\\n")
    if args[:1] == ["--quiet-status"]:
        status = os.environ.get("STUB_QUIET_STATUS", '{"state": "disabled"}')
        print(status.replace("HOLDER_PID", os.environ.get("IR_ACQUIRE_HOLDER_PID", "")))
        sys.exit(0)
    if args[:1] == ["--quiet-guard"]:
        args = args[1:]
    assert args[:2] == ["benchmark", "--"], args
    if os.environ.get("STUB_REFUSAL"):
        sys.stderr.write(os.environ["STUB_REFUSAL"] + "\\n")
        with open(os.environ["IR_QUIET_REPORT_FILE"], "w") as report:
            report.write("REFUSED\\n- budget\\n")
        sys.exit(75)
    env = dict(os.environ, IR_ACQUIRE_HOLDER_PID=str(os.getpid()), IR_ACQUIRE_HELD_VERB="benchmark")
    status = subprocess.run(args[2:], env=env).returncode
    with open(os.environ["IR_QUIET_REPORT_FILE"], "w") as report:
        report.write(os.environ.get("STUB_QUIET_REPORT", "UNGUARDED\\n"))
    sys.exit(status or int(os.environ.get("STUB_QUIET_EXIT", "0")))
''')


def git(cwd, *args):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                   cwd=cwd, check=True, capture_output=True)


class StageCaptureTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name).resolve()
        self.trees = {side: self.make_tree(side) for side in stage_capture.SIDES}
        bin_dir = self.root / "bin"
        bin_dir.mkdir()
        for name, body in (("fleet-run", FLEET_RUN_STUB), ("ir-acquire", ACQUIRE_STUB)):
            (bin_dir / name).write_text(body)
            (bin_dir / name).chmod(0o755)
        self.run_log = self.root / "runs.log"
        self.acquire_log = self.root / "acquire.log"
        self.script = self.root / "script.json"
        self.script.write_text("{}")
        self.out = self.root / "capture"
        self.env = {
            **{k: v for k, v in os.environ.items() if k not in RENDER_EXPERIMENT_ENV},
            "PATH": f"{bin_dir}{os.pathsep}{os.environ['PATH']}",
            "IR_ACQUIRE": str(bin_dir / "ir-acquire"),
            "IR_QUIET_MAX": "1200",
            "STUB_SIDES": json.dumps({str(path): side for side, path in self.trees.items()}),
            "STUB_RUN_LOG": str(self.run_log), "STUB_ACQUIRE_LOG": str(self.acquire_log),
            "STUB_SCRIPT": str(self.script),
            "STUB_RENDER_NAMES": json.dumps(list(RENDER_EXPERIMENT_ENV)),
        }
        self.env.pop("IRREDEN_BUILD_DIR", None)

    def tearDown(self):
        self.tmp.cleanup()

    def make_tree(self, name):
        tree = self.root / name
        (tree / "build").mkdir(parents=True)
        (tree / "CMakePresets.json").write_text("{}\n")
        (tree / "tracked.txt").write_text("one\n")
        (tree / ".gitignore").write_text("build/\nsave_files/\n")
        for target, demo in (("IRPerfGrid", "perf_grid"), ("IRGpuParticles", "gpu_particles"),
                             ("IRShapeDebug", "shape_debug"),
                             ("IRCanvasStress", "canvas_stress")):
            manifest = tree / "creations" / "demos" / demo / "test" / "references" / "manifest.json"
            manifest.parent.mkdir(parents=True, exist_ok=True)
            manifest.write_text(json.dumps({"target": target}) + "\n")
        git(tree, "init", "-q")
        git(tree, "add", ".")
        git(tree, "commit", "-q", "-m", "init")
        return tree

    def capture(self, *config_args, rounds=4, extra=()):
        argv = [sys.executable, str(TOOL), "--base", str(self.trees["base"]),
                "--head", str(self.trees["head"]), *config_args,
                "--rounds", str(rounds), "--frames", "10", "--out", str(self.out), *extra]
        result = subprocess.run(argv, env=self.env, capture_output=True, text=True)
        report = self.out / "report.json"
        data = json.loads(report.read_text()) if report.exists() else None
        return result, data

    def runs(self):
        return [json.loads(line) for line in self.run_log.read_text().splitlines()]

    def write_script(self, **script):
        self.script.write_text(json.dumps(script))

    def separated_script(self):
        base = [1.0, 1.1, 1.0, 1.05]
        head = [1.3, 1.2, 1.25, 1.3]
        overlapping = [1.3, 1.05, 1.25, 1.3]
        stages = {}
        for zoom in ZOOMS:
            stages[f"base|--tag a|{zoom}"] = {"sep": base, "olap": base}
            olap = overlapping if zoom == "4" else head
            stages[f"head|--tag a|{zoom}"] = {"sep": head, "olap": olap}
        self.write_script(stages=stages)

    CONFIG_A = ("--config", "a", "--demo-arg", "--tag", "--demo-arg", "a")
    CONFIG_B = ("--config", "b", "--demo-arg=--tag", "--demo-arg", "b")
    PARTICLES = ("--config", "particles", "--target", "IRGpuParticles",
                 "--stage", "updateGpuParticles", "--demo-arg", "--particles",
                 "--demo-arg", "1048576")

    def test_order_alternates_each_round_and_the_moved_rule_reads_per_stage(self):
        self.separated_script()
        result, data = self.capture(*self.CONFIG_A, *self.CONFIG_B)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        sequence = [(r["config"], r["side"]) for r in self.runs() if r["zoom"] == "1"]
        expected = []
        for round_index in range(1, 5):
            for config in ("--tag a", "--tag b"):
                order = ("base", "head") if round_index % 2 else ("head", "base")
                expected += [(config, side) for side in order]
        self.assertEqual(sequence, expected)
        verdicts = data["reading"]["configs"]["a"]["verdicts"]
        self.assertEqual(verdicts["sep"], {"verdict": "moved slower", "cells": 2})
        self.assertEqual(verdicts["olap"]["verdict"], "not moved")
        self.assertEqual(verdicts["steadyStage"]["verdict"], "not moved")
        cell = data["reading"]["configs"]["a"]["cells"][CELLS[0]]
        row = next(r for r in cell["stages"] if r["stage"] == "sep")
        self.assertEqual(row["base_spread_ms"], [1.0, 1.1])
        self.assertAlmostEqual(row["base_median_ms"], 1.025)
        self.assertAlmostEqual(row["head_median_ms"], 1.275)
        self.assertEqual(cell["steady_frame_ms"], {"base": 8.33, "head": 8.33})
        self.assertEqual(cell["command_buffer_span_ms"], {"base": 5.199, "head": 5.199})
        markdown = (self.out / "report.md").read_text()
        self.assertIn("`a`: `sep` moved slower (2 cells)", markdown)
        self.assertIn("Guard: UNGUARDED", markdown)
        self.assertIn(data["checkouts"]["base"]["commit"], markdown)

    def test_a_rerun_runs_one_configuration_and_three_rounds_read_too_few(self):
        self.separated_script()
        result, data = self.capture(*self.CONFIG_A, *self.CONFIG_B, extra=("--rerun", "a=3"))
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertEqual({r["config"] for r in self.runs()}, {"--tag a"})
        self.assertEqual(data["completed_rounds"], {"a": 3})
        verdicts = data["reading"]["configs"]["a"]["verdicts"]
        self.assertEqual(verdicts["sep"]["verdict"], "too few rounds")
        self.assertIn("rerun of `a` at 3 rounds", (self.out / "report.md").read_text())

    def test_a_missing_cell_report_is_named_and_later_runs_still_execute(self):
        self.write_script(missing=["head|--tag a|4|2"])
        result, data = self.capture(*self.CONFIG_A)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE)
        self.assertEqual(len(self.runs()), 4 * 2 * 2)
        self.assertEqual(data["reading"]["missing_reports"],
                         [f"a round 2 head: `{CELLS[1]}` has no cell report"])
        self.assertIn("has no cell report", (self.out / "report.md").read_text())

    def test_no_pair_starts_past_the_held_records_deadline(self):
        barrier, cap = 1000.0, 1200.0
        deadline = barrier + cap - stage_capture.DEADLINE_MARGIN_SECONDS
        clock = self.root / "clock"
        clock.write_text(repr(deadline - 70.0))
        record = {"pid": "HOLDER_PID", "barrier_at": barrier, "max_seconds": cap, "phase": "held"}
        self.env.update({
            "IR_STAGE_CAPTURE_CLOCK_FILE": str(clock), "STUB_CLOCK_STEP": "7.5",
            "STUB_QUIET_STATUS": json.dumps({"state": "held", "records": [record]}),
            "IR_QUIET_MAX": "1000000",
        })
        result, data = self.capture(*self.CONFIG_A)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE, result.stderr)
        self.assertEqual(len(self.runs()), 2 * 2 * 2)
        self.assertEqual(data["completed_rounds"], {"a": 2})
        self.assertEqual(data["budget_stop"]["round"], 3)
        self.assertIn("budget stop: before round 3 of `a`", (self.out / "report.md").read_text())

    def test_no_pair_starts_past_the_held_records_budget_end(self):
        barrier, cap, budget_end = 1000.0, 1200.0, 1500.0
        clock = self.root / "clock"
        clock.write_text(repr(budget_end - stage_capture.DEADLINE_MARGIN_SECONDS - 70.0))
        record = {"pid": "HOLDER_PID", "barrier_at": barrier, "max_seconds": cap,
                  "budget_ends_at": budget_end, "phase": "held"}
        self.env.update({
            "IR_STAGE_CAPTURE_CLOCK_FILE": str(clock), "STUB_CLOCK_STEP": "7.5",
            "STUB_QUIET_STATUS": json.dumps({"state": "held", "records": [record]}),
        })
        result, data = self.capture(*self.CONFIG_A)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE, result.stderr)
        self.assertEqual(data["completed_rounds"], {"a": 2})
        self.assertIn("budget_ends_at", data["deadline_source"])

    def test_a_budget_end_past_the_cap_leaves_the_cap_as_the_deadline(self):
        record = {"barrier_at": 1000.0, "max_seconds": 1200.0, "budget_ends_at": 2300.0}
        deadline, source = stage_capture.record_deadline(record)
        self.assertEqual(deadline, 2200.0)
        self.assertIn("barrier_at + max_seconds", source)

    def acquisitions(self):
        calls = [json.loads(line) for line in self.acquire_log.read_text().splitlines()]
        return [call for call in calls if "benchmark" in call]

    def test_the_guard_flag_reaches_the_hold_and_only_then(self):
        self.env["STUB_QUIET_REPORT"] = "GUARDED\n"
        result, data = self.capture(*self.CONFIG_A, rounds=1, extra=("--quiet-guard",))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([call[:2] for call in self.acquisitions()],
                         [["--quiet-guard", "benchmark"]])
        self.assertEqual(data["guard"], {"outcome": "GUARDED", "causes": []})
        self.acquire_log.unlink()
        self.out = self.root / "unflagged"
        result, _ = self.capture(*self.CONFIG_A, rounds=1)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([call[0] for call in self.acquisitions()], ["benchmark"])

    def test_a_flagged_hold_that_reads_unguarded_fails_with_its_report_written(self):
        result, data = self.capture(*self.CONFIG_A, rounds=1, extra=("--quiet-guard",))
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE)
        self.assertIn("the hold was unguarded", result.stderr)
        self.assertEqual(data["guard"]["outcome"], "UNGUARDED")

    def test_a_breach_and_its_causes_reach_the_record_unchanged(self):
        self.env.update({"STUB_QUIET_REPORT": "BREACH\npane-1 uncovered\n- budget\n",
                         "STUB_QUIET_EXIT": "76"})
        result, data = self.capture(*self.CONFIG_A, rounds=1, extra=("--quiet-guard",))
        self.assertEqual(result.returncode, stage_capture.EXIT_BREACH, result.stderr)
        self.assertEqual(data["guard"],
                         {"outcome": "BREACH", "causes": ["pane-1 uncovered", "- budget"]})
        self.assertEqual((self.out / "quiet.report").read_text(),
                         self.env["STUB_QUIET_REPORT"])

    def test_a_spent_budget_ends_the_capture_with_no_report(self):
        self.env["STUB_REFUSAL"] = "ir-acquire: QUIET-BUDGET budget frees in 900s"
        result, data = self.capture(*self.CONFIG_A, extra=("--quiet-guard",))
        self.assertEqual(result.returncode, stage_capture.EXIT_REFUSED)
        self.assertIn("budget frees in 900s", result.stderr)
        self.assertIsNone(data)
        self.assertFalse(self.run_log.exists())

    def assert_refused(self, side, flag):
        tree = self.trees[side]
        git(tree, "update-index", flag, "tracked.txt")
        (tree / "tracked.txt").write_text("hidden edit\n")
        result, _ = self.capture(*self.CONFIG_A)
        self.assertEqual(result.returncode, stage_capture.EXIT_HIDDEN_EDIT)
        self.assertIn("tracked.txt", result.stderr)
        self.assertFalse(self.acquire_log.exists())

    def test_an_assume_unchanged_file_in_the_base_refuses_the_capture(self):
        self.assert_refused("base", "--assume-unchanged")

    def test_a_skip_worktree_file_in_the_head_refuses_the_capture(self):
        self.assert_refused("head", "--skip-worktree")

    def test_render_variables_reach_only_their_configuration(self):
        self.env["IR_PERAXIS_OVERFLOW_CENSUS"] = "1"
        self.env["IR_OVERFLOW_FOG_DISABLE"] = "1"
        census = ("--config", "census", "--demo-arg", "--tag", "--demo-arg", "census",
                  "--render-env", "IR_PERAXIS_OVERFLOW_CENSUS=1")
        plain = ("--config", "plain", "--demo-arg", "--tag", "--demo-arg", "plain")
        result, data = self.capture(*census, *plain, rounds=1)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        renders = {(r["config"], json.dumps(r["render"])) for r in self.runs()}
        self.assertEqual(renders, {("--tag census", '{"IR_PERAXIS_OVERFLOW_CENSUS": "1"}'),
                                   ("--tag plain", "{}")})
        self.assertIn("render variables IR_PERAXIS_OVERFLOW_CENSUS=1",
                      (self.out / "report.md").read_text())

    def test_a_run_on_the_other_sides_build_dir_fails(self):
        other = str(self.trees["base"] / "build")
        self.write_script(wrong_build={"head|--tag a|1|1": other})
        result, data = self.capture(*self.CONFIG_A, rounds=1)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE)
        failed = [r for r in data["runs"] if r["failure"]]
        self.assertEqual([(r["side"], r["round"]) for r in failed], [("head", 1)])
        self.assertIn(other, failed[0]["failure"])
        cell = data["reading"]["configs"]["a"]["cells"][CELLS[1]]
        self.assertEqual(cell["rounds"], {"base": 1, "head": 0})

    def test_a_failed_fleet_run_that_wrote_its_report_is_not_read(self):
        self.write_script(fail_after_report=["base|--tag a|4|1"])
        result, data = self.capture(*self.CONFIG_A, rounds=1)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE,
                         result.stderr + result.stdout)
        base_run = next(r for r in data["runs"] if r["side"] == "base")
        self.assertEqual((base_run["driver_exit"], base_run["failure"]), (0, None))
        self.assertTrue((self.out / base_run["run_dir"] / f"{CELLS[1]}.txt").is_file())
        self.assertEqual(data["reading"]["missing_reports"],
                         [f"a round 1 base: `{CELLS[1]}` fleet-run exited 1; "
                          "its report is not read"])
        cells = data["reading"]["configs"]["a"]["cells"]
        self.assertEqual(cells[CELLS[1]]["rounds"], {"base": 0, "head": 1})
        self.assertEqual(cells[CELLS[0]]["rounds"], {"base": 1, "head": 1})

    def test_targeted_demo_is_one_cell_and_reports_its_named_stage(self):
        values = [0.30, 0.31, 0.29, 0.30]
        self.write_script(stages={
            "base|--particles 1048576|IRGpuParticles": {"updateGpuParticles": values},
            "head|--particles 1048576|IRGpuParticles": {"updateGpuParticles": values},
        })
        result, data = self.capture(*self.PARTICLES)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertEqual(len(self.runs()), 8)
        self.assertEqual({run["target"] for run in self.runs()}, {"IRGpuParticles"})
        first = self.runs()[0]
        self.assertEqual(first["argv"][0:3], ["IRGpuParticles", "--auto-profile", "10"])
        self.assertEqual(first["argv"][-2:], ["--particles", "1048576"])
        config = data["reading"]["configs"]["particles"]
        self.assertEqual(config["verdicts"]["updateGpuParticles"]["verdict"], "not moved")
        self.assertEqual(len(config["cells"]), 1)

    def test_targeted_demo_composes_the_callers_relative_preset(self):
        sources = {}
        for side, tree in self.trees.items():
            demo_dir = tree / "build" / "creations" / "demos" / "gpu_particles"
            demo_dir.mkdir(parents=True)
            sources[side] = demo_dir / "caller.lua"
            sources[side].write_text("config = { caller = true }\n")
        config = (
            "--config", "particles", "--target", "IRGpuParticles",
            "--stage", "updateGpuParticles",
            "--demo-arg", "--config-preset", "--demo-arg", "caller.lua",
            "--demo-arg", "--particles", "--demo-arg", "1048576",
        )
        self.write_script(stages={
            "base|--particles 1048576|IRGpuParticles": {"updateGpuParticles": [0.3]},
            "head|--particles 1048576|IRGpuParticles": {"updateGpuParticles": [0.3]},
        })
        result, _ = self.capture(*config, rounds=1)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        for run in self.runs():
            expected_source = sources[run["side"]].resolve()
            self.assertEqual(run["preset"], [
                f"dofile({json.dumps(str(expected_source))})",
                "config = config or {}",
                "config.gpu_stage_timing = true",
                "config.gpu_stage_timing_legacy = false",
            ])
            self.assertEqual(run["argv"].count("--config-preset"), 1)
            self.assertNotIn("caller.lua", run["argv"])
            self.assertEqual(run["argv"][-2:], ["--particles", "1048576"])

    def test_targeted_demo_accepts_the_equals_preset_form(self):
        checkout = self.trees["base"]
        demo_dir = checkout / "build" / "creations" / "demos" / "gpu_particles"
        demo_dir.mkdir(parents=True)
        source = demo_dir / "caller.lua"
        source.write_text("config = { caller = true }\n")
        run_dir = self.root / "preset-run"
        run_dir.mkdir()
        config = stage_capture.Config(
            name="particles", target="IRGpuParticles",
            demo_args=["--config-preset=caller.lua", "--particles", "1048576"],
        )
        argv, _ = stage_capture.targeted_demo_argv(checkout, config, 10, run_dir)
        self.assertEqual(argv[-2:], ["--particles", "1048576"])
        self.assertEqual((run_dir / "gpu-stage-timing.lua").read_text().splitlines()[0],
                         f"dofile({json.dumps(str(source.resolve()))})")

    def test_targeted_demo_rejects_invalid_caller_presets(self):
        checkout = self.trees["base"]
        run_dir = self.root / "invalid-preset-run"
        run_dir.mkdir()
        cases = (
            (["--config-preset"], "needs a value"),
            (["--config-preset", "missing.lua"], "does not exist"),
            (["--config-preset", "one.lua", "--config-preset=two.lua"],
             "more than once"),
        )
        for demo_args, message in cases:
            with self.subTest(demo_args=demo_args):
                config = stage_capture.Config(
                    name="particles", target="IRGpuParticles", demo_args=demo_args,
                )
                with self.assertRaisesRegex(stage_capture.UsageError, message):
                    stage_capture.targeted_demo_argv(checkout, config, 10, run_dir)

    def test_named_stage_missing_on_one_side_is_incomplete(self):
        values = [0.30, 0.31, 0.29, 0.30]
        self.write_script(stages={
            "base|--particles 1048576|IRGpuParticles": {"updateGpuParticles": values},
        })
        result, data = self.capture(*self.PARTICLES)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE)
        self.assertTrue(any(
            "named stage `updateGpuParticles` is missing on the head side" in message
            for message in data["reading"]["missing_reports"]
        ))

    def test_named_stage_missing_on_both_sides_is_incomplete(self):
        result, data = self.capture(*self.PARTICLES)
        self.assertEqual(result.returncode, stage_capture.EXIT_INCOMPLETE)
        self.assertTrue(any(
            "named stage `updateGpuParticles` is missing on both sides" in message
            for message in data["reading"]["missing_reports"]
        ))

    def test_a_nonzero_driver_exit_with_every_cell_ok_reads_no_report_of_the_run(self):
        run_dir = self.root / "runs" / "r1-base"
        run_dir.mkdir(parents=True)
        (run_dir / "manifest.json").write_text(json.dumps(
            {"cells": [{"id": CELLS[0], "exit_status": 0, "status": "ok",
                        "report": f"{CELLS[0]}.txt"}]}))
        (run_dir / f"{CELLS[0]}.txt").write_text("Workload: stub\n")
        run = {"config": "a", "round": 1, "side": "base", "run_dir": "runs/r1-base",
               "driver_exit": 3, "failure": None}
        reports, missing = stage_capture.load_side(self.root, [run])
        self.assertEqual(reports, {})
        self.assertEqual(missing, ["a round 1 base: driver exit 3 with every cell ok; "
                                   "no report of the run is read"])


class ParseArgsTest(unittest.TestCase):
    def test_demo_args_that_start_with_dashes_belong_to_their_configuration(self):
        opts = stage_capture.parse_args([
            "--base", "b", "--head", "h", "--config", "x", "--demo-arg", "--yaw",
            "--demo-arg", "0.35", "--config", "y", "--demo-arg=--mode", "--demo-arg", "sdf"])
        self.assertEqual([(c.name, c.demo_args) for c in opts.configs],
                         [("x", ["--yaw", "0.35"]), ("y", ["--mode", "sdf"])])

    def test_the_readme_example_parses_as_written(self):
        readme = (TOOL.parent / "README.md").read_text()
        section = readme[readme.index("## Interleaved stage capture"):]
        block = section[section.index("```\n") + 4:]
        argv = shlex.split(block[:block.index("```")].replace("\\\n", " "))
        self.assertEqual(argv[:2], ["python3", "scripts/perf/stage_capture.py"])
        opts = stage_capture.parse_args(argv[2:])
        self.assertEqual([c.name for c in opts.configs], ["default", "sdf", "sdf-yaw", "census"])
        self.assertEqual(opts.configs[2].demo_args, ["--mode", "sdf", "--yaw", "0.35"])
        self.assertEqual(opts.configs[3].render_env, {"IR_PERAXIS_OVERFLOW_CENSUS": "1"})

    def test_an_unknown_render_variable_is_a_usage_error(self):
        with self.assertRaises(stage_capture.UsageError):
            stage_capture.parse_args(["--base", "b", "--head", "h", "--config", "x",
                                      "--render-env", "IR_NOT_A_RENDER_VAR=1"])

    def test_target_and_named_stages_belong_to_their_configuration(self):
        opts = stage_capture.parse_args([
            "--base", "b", "--head", "h", "--config", "particles",
            "--target", "IRGpuParticles", "--stage", "updateGpuParticles",
            "--demo-arg", "--particles", "--demo-arg", "1048576",
        ])
        self.assertEqual(opts.configs[0].target, "IRGpuParticles")
        self.assertEqual(opts.configs[0].stages, ["updateGpuParticles"])
        self.assertEqual(opts.configs[0].demo_args, ["--particles", "1048576"])


if __name__ == "__main__":
    unittest.main()
