"""The prefab job skips only when a readable merge diff excludes every job input."""

import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORKFLOW = ROOT / ".github/workflows/engine-tests.yml"
SCRIPT = "scripts/perf/prefab_header_scope.py"
if not WORKFLOW.is_file():
    print("SKIP: missing Engine Tests workflow", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(ROOT / "scripts/perf"))
if (ROOT / SCRIPT).is_file():
    import prefab_header_scope as scope
from test_ci_scope import import_closure  # noqa: E402


class PrefabWorkflow(unittest.TestCase):
    def test_workflow(self):
        job, linux = WORKFLOW.read_text().split("  prefab-header-compile:\n")[1].split(
            "  linux-build:\n")
        checkout, decision, *rest = re.split(r"^      - ", job, flags=re.M)[1:]
        self.assertIn("fetch-depth: 2", checkout)
        self.assertTrue((ROOT / SCRIPT).is_file())
        self.assertIn("id: scope", decision)
        self.assertIn(f"run: python3 {SCRIPT}\n", decision)
        self.assertIn(f"run: python3 {SCRIPT} --census", job)
        self.assertEqual(job.count("always()"), 2)
        for step in rest:
            with self.subTest(step=step.splitlines()[0]):
                self.assertRegex(step, r"\n        if: (?:\$\{\{ always\(\) && )?"
                                       r"steps\.scope\.outputs\.skip != 'true'(?:\n| \}\}| && )")
        configure = next(step for step in rest if "cmake --preset linux-debug" in step)
        for option in ("CREATIONS", "TESTS", "TOOLS"):
            self.assertIn(f"-DIRREDEN_BUILD_{option}=OFF", configure)
        self.assertIn('jobs=$(nproc)', linux)
        self.assertIn('ctest --preset linux-default-tests --parallel "$jobs"', linux)


@unittest.skipUnless((ROOT / SCRIPT).is_file(), "no decision script")
class PrefabHeaderScope(unittest.TestCase):
    def test_paths(self):
        for path in ("creations/demo/main.cpp", "creations/demo/CMakeLists.txt",
                     "test/CMakeLists.txt", "engine/README.md", "cmake/readme.md"):
            with self.subTest(path=path):
                self.assertFalse(scope.decide("pull_request", [path])[0])
        for path in ("engine/a.hpp", "engine/a.cpp", "cmake/prefab_header_compile_baseline.txt",
                     "cmake/prefab_header_expectation.sh", "CMakeLists.txt", "CMakePresets.json",
                     ".github/workflows/engine-tests.yml", "scripts/perf/build_input_census.py"):
            with self.subTest(path=path):
                self.assertTrue(scope.decide("pull_request", [path])[0])

    def test_fail_open(self):
        for event in ("push", "workflow_dispatch"):
            self.assertTrue(scope.decide(event, ["creations/demo/main.cpp"])[0])
        for paths in (None, []):
            self.assertTrue(scope.decide("pull_request", paths)[0])

    def test_job_imports(self):
        for path in import_closure([SCRIPT]):
            self.assertTrue(scope.is_input(path), path)

    def test_shallow_merge(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp).resolve()

            def git(*args):
                subprocess.run(["git", *args], cwd=repo, check=True, capture_output=True)

            def commit(path):
                (repo / path).parent.mkdir(exist_ok=True)
                (repo / path).write_text(path)
                git("add", path)
                git("commit", "-qm", path)

            def check(depth, skip):
                clone = repo / f"clone-{depth}-{skip}"
                git("clone", "--depth", str(depth), repo.as_uri(), str(clone))
                output = clone / "output"
                result = subprocess.run(
                    [sys.executable, str(ROOT / SCRIPT)], cwd=clone, check=True,
                    env={**os.environ, "GITHUB_EVENT_NAME": "pull_request",
                         "GITHUB_OUTPUT": str(output)}, capture_output=True, text=True)
                self.assertEqual(output.read_text().strip(), f"skip={str(skip).lower()}")
                if skip:
                    self.assertIn("skip — no prefab job inputs changed",
                                  result.stdout)

            git("init", "-q", "-b", "master")
            git("config", "user.name", "fixture")
            git("config", "user.email", "fixture@example.invalid")
            commit("start")
            git("checkout", "-qb", "topic")
            commit("creations/main.cpp")
            git("checkout", "-q", "master")
            commit("engine/base.cpp")
            git("merge", "-q", "--no-ff", "-m", "merge", "topic")
            check(2, True)
            check(1, False)
            git("checkout", "-q", "topic")
            commit("engine/head.cpp")
            git("checkout", "-q", "master")
            git("merge", "-q", "--no-ff", "-m", "merge", "topic")
            check(2, False)


if __name__ == "__main__":
    unittest.main()
