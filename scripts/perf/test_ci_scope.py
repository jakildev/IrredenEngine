#!/usr/bin/env python3
"""Which pull requests the perf gate grades, and that its input lists are whole."""

import ast
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

PERF = Path(__file__).resolve().parent
ROOT = PERF.parents[1]
sys.path.insert(0, str(PERF))
import build_input_census  # noqa: E402
import ci_scope  # noqa: E402

WORKFLOW = ROOT / ".github/workflows/perf-gate.yml"
CONTROLS_STEP = "Gate controls (baseline layout, exit mapping, writer, normalization)"
CONTROLS_ONLY = ("scripts/perf/collider_controls.py", "scripts/perf/repeat_profile.py",
                 "scripts/perf/test_ci_scope.py", "scripts/perf/tests/test_ci_pair.py",
                 "scripts/tests/run_all.sh", "scripts/verify_common.py")


def workflow_steps():
    """(name, step text) in order."""
    parts = re.split(r"^      - name: (.+)\n", WORKFLOW.read_text(), flags=re.MULTILINE)[1:]
    return list(zip(parts[::2], parts[1::2]))


def step_runs(text, *, event, graded, cache_dir="", diagnostic_base="", status=""):
    """Whether the step's `if:` holds when no earlier step failed."""
    match = re.search(r"^        if: (.+)$", text, flags=re.MULTILINE)
    if match is None:
        return True
    expression = match[1]
    for name, value in (("github.event_name", event), ("env.CCACHE_DIR", cache_dir),
                        ("steps.scope.outputs.graded", graded),
                        ("steps.gate.outputs.status", status),
                        ("inputs.diagnostic_base", diagnostic_base), ("always()", True)):
        expression = expression.replace(name, repr(value))
    return eval(expression.replace("||", "or").replace("&&", "and"), {"__builtins__": {}})


def local_imports(path, root):
    """Repo-relative files `path` imports from scripts/ or scripts/perf/."""
    found = set()
    for node in ast.walk(ast.parse((root / path).read_text())):
        if isinstance(node, ast.Import):
            names = [alias.name for alias in node.names]
        elif isinstance(node, ast.ImportFrom) and node.module:
            names = [node.module]
        else:
            continue
        for name in names:
            for directory in ("scripts/perf", "scripts"):
                candidate = f"{directory}/{name.split('.')[0]}.py"
                if (root / candidate).is_file():
                    found.add(candidate)
    return found


def import_closure(entrypoints, root=ROOT):
    closure, pending = set(), list(entrypoints)
    while pending:
        path = pending.pop()
        if path not in closure:
            closure.add(path)
            pending += local_imports(path, root)
    return closure


class DecisionTest(unittest.TestCase):
    def graded(self, *changed, event="pull_request"):
        return ci_scope.decide(event, list(changed))[0]

    def test_controls_only_changes_are_not_graded(self):
        for path in CONTROLS_ONLY:
            self.assertFalse(self.graded(path), path)
        self.assertFalse(self.graded(*CONTROLS_ONLY))
        self.assertFalse(self.graded("scripts/perf/collider_controls.py",
                                     "engine/render/CLAUDE.md"))
        self.assertFalse(self.graded("scripts/perf/README.md"))

    def test_build_inputs_are_graded(self):
        for path in ("engine/math/include/irreden/ir_math.hpp",
                     "creations/demos/perf_grid/configs/dense.lua", "cmake/ir_functions.cmake",
                     "CMakeLists.txt", "CMakePresets.json", "test/CMakeLists.txt",
                     "tools/img_diff/CMakeLists.txt"):
            self.assertTrue(self.graded(path), path)
        self.assertTrue(self.graded("scripts/perf/collider_controls.py",
                                    "engine/math/include/irreden/ir_math.hpp"))

    def test_a_prefix_that_is_not_a_root_is_not_a_build_input(self):
        self.assertFalse(self.graded("engineering-notes.txt", "docs/CMakePresets.json",
                                     "test/math/ir_math_test.cpp"))

    def test_every_capture_input_is_graded(self):
        for path in (".github/workflows/perf-gate.yml", "scripts/perf/perf_grid_matrix.sh",
                     "scripts/perf/ci_gate.py", "scripts/perf/ci_pair.py",
                     "engine/tools/bin/ir-perf-grid", *ci_scope.CAPTURE_INPUTS):
            self.assertTrue(self.graded(path), path)

    def test_an_unreadable_diff_is_graded(self):
        self.assertTrue(ci_scope.decide("pull_request", None)[0])

    def test_a_push_or_dispatch_is_graded_whatever_changed(self):
        for event in ("push", "workflow_dispatch", ""):
            self.assertTrue(self.graded("scripts/perf/collider_controls.py", event=event))

    def test_the_command_reads_the_merge_commits_diff(self):
        with tempfile.TemporaryDirectory() as temp:
            repo = Path(temp)

            def git(*args):
                return subprocess.check_output(["git", *args], cwd=repo, text=True,
                                               stderr=subprocess.DEVNULL).strip()

            def commit(path):
                (repo / path).parent.mkdir(parents=True, exist_ok=True)
                (repo / path).write_text(path)
                git("add", "-A")
                git("commit", "-qm", path)

            def outcome():
                output = repo / "output"
                output.unlink(missing_ok=True)
                env = {**os.environ, "GITHUB_EVENT_NAME": "pull_request",
                       "GITHUB_OUTPUT": str(output)}
                subprocess.run([sys.executable, str(PERF / "ci_scope.py")], cwd=repo, env=env,
                               check=True, capture_output=True)
                return output.read_text()

            git("init", "-q", "-b", "master")
            git("config", "user.name", "fixture")
            git("config", "user.email", "fixture@example.invalid")
            (repo / ".gitignore").write_text("output\n")
            commit("start")
            git("checkout", "-qb", "topic")
            commit("scripts/perf/collider_controls.py")
            self.assertEqual(outcome(), "graded=true\n")  # one parent: no readable diff
            git("checkout", "-q", "master")
            # The base's own engine commits are not the pull request's.
            commit("engine/base.cpp")
            git("merge", "-q", "--no-ff", "-m", "merge", "topic")
            self.assertEqual(outcome(), "graded=false\n")
            git("checkout", "-q", "topic")
            commit("engine/head.cpp")
            git("checkout", "-q", "--detach", "master^")
            git("merge", "-q", "--no-ff", "-m", "merge", "topic")
            self.assertEqual(outcome(), "graded=true\n")


class CaptureInputsTest(unittest.TestCase):
    def missing(self, inputs):
        return import_closure(ci_scope.PYTHON_ENTRYPOINTS) - set(inputs)

    def test_the_import_closure_is_listed(self):
        self.assertEqual(self.missing(ci_scope.CAPTURE_INPUTS), set())

    def test_dropping_any_derived_import_is_detected(self):
        derived = import_closure(ci_scope.PYTHON_ENTRYPOINTS) - set(ci_scope.PYTHON_ENTRYPOINTS)
        self.assertIn("scripts/perf/compare_perf_runs.py", derived)
        for path in derived:
            self.assertEqual(self.missing(ci_scope.CAPTURE_INPUTS - {path}), {path})

    def test_the_closure_follows_an_import_that_leaves_the_directory(self):
        self.assertIn("scripts/verify_common.py",
                      import_closure(["scripts/perf/repeat_profile.py"]))

    def test_every_listed_file_exists(self):
        for path in ci_scope.CAPTURE_INPUTS:
            self.assertTrue((ROOT / path).is_file(), path)

    def test_python_inputs_stay_where_the_path_filter_admits_them(self):
        outside = {path for path in ci_scope.CAPTURE_INPUTS
                   if not path.startswith("scripts/perf/")}
        self.assertEqual(outside, set(ci_scope.SHELL_INPUTS) - {
            path for path in ci_scope.SHELL_INPUTS if path.startswith("scripts/perf/")})

    def test_controls_only_files_are_not_listed(self):
        self.assertEqual(ci_scope.CAPTURE_INPUTS & set(CONTROLS_ONLY), set())

    def test_every_script_a_measuring_step_names_is_listed(self):
        named = {path for name, text in workflow_steps() if name != CONTROLS_STEP
                 for line in text.splitlines() if not line.lstrip().startswith("#")
                 for path in re.findall(r"(?:scripts|engine/tools)/[\w./-]+\.(?:py|sh)", line)}
        self.assertIn("scripts/perf/ci_compare_step.sh", named)
        self.assertEqual(named - ci_scope.CAPTURE_INPUTS, set())


class WorkflowConditionTest(unittest.TestCase):
    ALWAYS = ["Checkout", "Decide whether this head is graded", CONTROLS_STEP]

    def running(self, **context):
        return [name for name, text in workflow_steps() if step_runs(text, **context)]

    def test_an_ungraded_head_runs_the_controls_and_nothing_else(self):
        self.assertEqual(self.running(event="pull_request", graded="false", cache_dir="/c"),
                         self.ALWAYS)

    def test_a_graded_head_builds_measures_and_compares(self):
        for graded in ("true", ""):
            names = self.running(event="pull_request", graded=graded, cache_dir="/c")
            for name in ("Restore compiler cache", "Configure", "Run quick perf matrix (head)",
                         "Compare head against baseline (PR)",
                         "Sync perf:improved to this head's verdict (PR)"):
                self.assertIn(name, names)
            self.assertNotIn("Update baseline on the perf-baseline branch", names)

    def test_a_push_measures_without_the_cache_or_the_comparison(self):
        names = self.running(event="push", graded="true")
        self.assertIn("Update baseline on the perf-baseline branch", names)
        self.assertIn("Run quick perf matrix (head)", names)
        self.assertEqual([n for n in names if "cache" in n or "compiler" in n or "(PR)" in n], [])

    def test_the_cache_is_read_and_never_saved(self):
        workflow = WORKFLOW.read_text()
        self.assertIn("actions/cache/restore@", workflow)
        self.assertNotIn("actions/cache/save@", workflow)
        self.assertNotIn("actions/cache@", workflow)
        restore = dict(workflow_steps())["Restore compiler cache"]
        keys = re.findall(r"(ccache-\S+-\$\{\{ steps\.compiler\.outputs\.version \}\}-)", restore)
        self.assertEqual(len(keys), 2)
        self.assertEqual(len(set(keys)), 1)
        self.assertEqual(restore.count("ccache-"), 2)
        self.assertIn(keys[0], (ROOT / ".github/workflows/engine-tests.yml").read_text())


class CensusTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.build = self.root / "build"
        self.write("build/CMakeFiles/Makefile.cmake", (
            'set(CMAKE_MAKEFILE_DEPENDS\n  "CMakeCache.txt"\n'
            f'  "{self.root}/CMakeLists.txt"\n  "/usr/share/cmake/Modules/CMake.cmake"\n  )\n'
            'set(CMAKE_MAKEFILE_PRODUCTS\n  "Makefile"\n  )\n'))
        targets = [f"out/{name}.dir" for name in build_input_census.GATE_TARGETS]
        self.write("build/CMakeFiles/Makefile2", "".join(
            f"{target}/all: lib/Engine.dir/all\n" for target in targets)
            + "test/Test.dir/all: lib/Engine.dir/all\nlib/Engine.dir/all: lib/Assets.dir/all\n")
        self.write("engine/a.cpp")
        self.write("engine/a.hpp")
        self.write("engine/data/file.bin")
        self.write("test/t.cpp")
        self.write("build/compile_commands.json", json.dumps([
            {"directory": str(self.build), "file": str(self.root / source), "output": output}
            for source, output in (("engine/a.cpp", "lib/Engine.dir/a.cpp.o"),
                                   ("test/t.cpp", "test/Test.dir/t.cpp.o"))]))
        self.write("build/lib/Engine.dir/a.cpp.o")
        self.write("build/test/Test.dir/t.cpp.o")
        self.depfile("engine/a.cpp", "engine/a.hpp")
        self.recipe("engine/data")

    def write(self, path, text=""):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text)

    def depfile(self, *paths):
        listed = " \\\n ".join(str(self.root / path) for path in paths)
        self.write("build/lib/Engine.dir/a.cpp.o.d",
                   f"lib/Engine.dir/a.cpp.o: /usr/include/stdio.h {listed}\n")

    def recipe(self, source):
        self.write("build/lib/Assets.dir/build.make",
                   f"\tcd {self.build} && cmake -E copy_directory {self.root / source} "
                   f"{self.build}/data\n")

    def census(self):
        return build_input_census.take_census(self.root, self.build)

    def test_lists_what_the_gate_targets_read(self):
        census = self.census()
        self.assertEqual(census, {
            "cmake": ["CMakeLists.txt"], "source": ["engine/a.cpp"],
            "include": ["engine/a.cpp", "engine/a.hpp"], "recipe": ["engine/data/"]})
        self.assertEqual(build_input_census.uncovered_paths(census), [])

    def test_selected_target_and_rule(self):
        self.write("build/test/Test.dir/t.cpp.o.d", f"t.cpp.o: {self.root}/test/t.cpp\n")
        output = self.root / "inputs.json"
        with patch.object(Path, "cwd", return_value=self.root), patch("builtins.print"):
            result = build_input_census.check_inputs(
                ("Test",), lambda path: not path.startswith("test/"), "job", "rule", output)
        self.assertEqual(result, 1)
        self.assertEqual(json.loads(output.read_text())["uncovered"], ["test/t.cpp"])

    def test_a_read_outside_the_build_roots_is_uncovered(self):
        self.write("shared/table.inc")
        self.depfile("engine/a.cpp", "shared/table.inc")
        self.assertEqual(build_input_census.uncovered_paths(self.census()), ["shared/table.inc"])
        self.depfile("engine/a.cpp")
        self.recipe("shared")
        self.assertEqual(build_input_census.uncovered_paths(self.census()), ["shared/"])

    def test_dropping_a_build_root_is_detected(self):
        roots = tuple(root for root in ci_scope.BUILD_ROOTS if root != "engine/")
        with patch.object(ci_scope, "BUILD_ROOTS", roots):
            self.assertIn("engine/a.hpp", build_input_census.uncovered_paths(self.census()))

    def test_an_object_without_dependency_output_is_an_error(self):
        (self.build / "lib/Engine.dir/a.cpp.o.d").unlink()
        with self.assertRaises(FileNotFoundError):
            self.census()

    def test_an_empty_reading_fails_the_command(self):
        (self.build / "lib/Assets.dir/build.make").unlink()
        with patch.object(Path, "cwd", return_value=self.root), \
                patch.object(sys, "argv", ["census"]), patch("builtins.print"):
            self.assertEqual(build_input_census.main(), 1)


if __name__ == "__main__":
    unittest.main()
