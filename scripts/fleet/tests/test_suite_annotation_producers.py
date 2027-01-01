"""Every workflow that runs an aggregate suite runner publishes the names of the
suites that failed.

Reconcile R12 and `fleet-decisions` tell a pull request's own red check from an
inherited one by the failed-suite annotation on the head's run and on master's.
A workflow that runs many suites without it can never be compared. The consumer
list is read from the workflows and each runner is executed on a failing
fixture suite, so a new consumer or a runner that lost its annotation fails
here.
"""

import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts" / "fleet"))

import fleet_gate_reader  # noqa: E402

WORKFLOWS = REPO / ".github" / "workflows"
RUNNER_RE = re.compile(r"[\w./-]*\brun_all\.sh\b")
# A step that discovers suites itself instead of calling a runner.
DISCOVERY_RE = re.compile(
    r"unittest\s+discover|\bpytest\b|\btest_?\*[\w.*]*(?:\.(?:py|sh)\b|(?=[\"'\s]|$))")
ANNOTATION_RE = re.compile(
    r"^::error title=%s::(.*)$" % re.escape(fleet_gate_reader.SUITES_ANNOTATION_TITLE), re.M)
# Files a runner reads from its own directory.
RUNNER_LIBS = tuple(REPO / "scripts/fleet/tests" / name
                    for name in ("lib_scrub_env.sh", "suite_anchor.py"))
FAILING_SUITE = "import sys\nsys.exit('boom')\n"
SKIPPED_SUITE = "import sys\nprint('SKIP: no subject', file=sys.stderr)\nsys.exit(3)\n"


def run_commands(workflow):
    """Each shell command line of a workflow's `run:` steps, continuations
    joined and comments dropped."""
    commands, block = [], None
    for line in re.sub(r"\\\n\s*", " ", workflow).splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        indent = len(line) - len(line.lstrip())
        if block is not None and indent > block:
            commands.append(line.strip())
            continue
        block = None
        match = re.match(r"(\s*(?:- )?)run:\s*(.*)$", line)
        if match and re.fullmatch(r"[|>][+-]?", match.group(2)):
            block = len(match.group(1))
        elif match:
            commands.append(match.group(2))
    return commands


def consumers(workflows):
    """{workflow name: the runners its steps call}."""
    out = {}
    for name, text in workflows.items():
        runners = {runner for command in run_commands(text)
                   for runner in RUNNER_RE.findall(command)}
        if runners:
            out[name] = runners
    return out


def bypasses(workflows):
    """[(workflow, command)] for each step that runs many suites without
    leaving a runner's annotation in the job log."""
    out = []
    for name, text in workflows.items():
        for command in run_commands(text):
            runner = RUNNER_RE.search(command)
            if not runner:
                if DISCOVERY_RE.search(command):
                    out.append((name, command))
                continue
            rest = re.sub(r"\d?>&\d|\|\|.*", "", command[runner.end():])
            if re.search(r">|\|(?!\s*tee\b)", rest):
                out.append((name, command))
    return out


def published_suites(runner_text):
    """The suites fleet_gate_reader reads from the log of a runner whose one
    suite fails, or None when it published no list."""
    with tempfile.TemporaryDirectory() as tmp:
        runner = Path(tmp) / "run_all.sh"
        runner.write_text(runner_text, encoding="utf-8")
        for lib in RUNNER_LIBS:
            shutil.copy(lib, tmp)
        (Path(tmp) / "test_broken.py").write_text(FAILING_SUITE, encoding="utf-8")
        ran = subprocess.run([shutil.which("bash") or "bash", str(runner)],
                             capture_output=True, text=True, encoding="utf-8", timeout=60)
    if ran.returncode != 1:
        raise AssertionError(f"exit {ran.returncode}: {ran.stdout}{ran.stderr}")
    annotations = [{"title": fleet_gate_reader.SUITES_ANNOTATION_TITLE, "message": message}
                   for message in ANNOTATION_RE.findall(ran.stdout)]
    answers = {"jobs": {"jobs": [{"id": 1}]}, "annotations": annotations}
    with mock.patch.object(fleet_gate_reader, "gh_api",
                           lambda path: answers[path.split("?")[0].rsplit("/", 1)[1]]):
        split = fleet_gate_reader.GateReader("o/r").suite_split({"id": 1}, {"id": 2})
    return None if split is None else {token.partition("@")[0] for token in split[0]}


def passed_suites(runner_text, skipping, tallies=1):
    """The suites fleet_gate_reader reads as passed from the job log of a green
    run of a runner with one passing suite and the `skipping` ones."""
    with tempfile.TemporaryDirectory() as tmp:
        runner = Path(tmp) / "run_all.sh"
        runner.write_text(runner_text, encoding="utf-8")
        for lib in RUNNER_LIBS:
            shutil.copy(lib, tmp)
        (Path(tmp) / "test_fine.py").write_text("", encoding="utf-8")
        for name in skipping:
            (Path(tmp) / name).write_text(SKIPPED_SUITE, encoding="utf-8")
        ran = subprocess.run([shutil.which("bash") or "bash", str(runner)],
                             capture_output=True, text=True, encoding="utf-8", timeout=60)
    if ran.returncode != 0:
        raise AssertionError(f"exit {ran.returncode}: {ran.stdout}{ran.stderr}")
    log = "".join(f"2026-12-27T10:27:20.2780668Z {line}\n" for line in ran.stdout.splitlines())
    with mock.patch.object(fleet_gate_reader, "gh_api", lambda _path: {"jobs": [{"id": 1}]}), \
            mock.patch.object(fleet_gate_reader, "gh_api_text", lambda _path: log * tallies):
        return fleet_gate_reader.GateReader("o/r").passed_suites(1)


class SuiteAnnotationProducers(unittest.TestCase):
    def setUp(self):
        self.workflows = {path.name: path.read_text(encoding="utf-8")
                          for path in sorted(WORKFLOWS.glob("*.y*ml"))}

    def test_every_consumer_is_found(self):
        found = consumers(self.workflows)
        self.assertLessEqual(
            {"fleet-tests.yml", "render-harness-tests.yml"}, set(found))
        for name, runners in found.items():
            for runner in runners:
                with self.subTest(workflow=name, runner=runner):
                    self.assertTrue((REPO / runner).is_file())

    def test_perf_gate_runs_neither_controls_nor_suite_runners(self):
        for command in run_commands(self.workflows["perf-gate.yml"]):
            self.assertNotRegex(command, RUNNER_RE)
            self.assertNotRegex(command, r"\b(?:test_\w+\.(?:py|sh)|normalization_test\.sh)\b")

    def test_perf_controls_report_failures_through_the_fleet_runner(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            fleet = root / "scripts/fleet"
            tests = fleet / "tests"
            tests.mkdir(parents=True)
            suite = "test_perf_gate_controls.py"
            for name in ("run_all.sh", suite):
                shutil.copy(REPO / "scripts/fleet/tests" / name, tests)
            for lib in RUNNER_LIBS:
                shutil.copy(lib, tests)
            shutil.copy(REPO / "scripts/fleet/fleet_test_subjects.py", fleet)
            nested = root / "scripts/perf/tests"
            nested.mkdir(parents=True)
            (nested / "test_good.sh").write_text("echo PASS")
            normal = root / "test/tools/normalization_test.sh"
            normal.parent.mkdir(parents=True)
            normal.write_text("echo '1 passed'")
            probe = nested.parent / "test_probe.py"
            for program, reason in ((FAILING_SUITE, "boom"), ("", "no tests ran"),
                                    (None, "no controls matched")):
                with self.subTest(reason=reason):
                    if program is None:
                        probe.unlink()
                    else:
                        probe.write_text(program)
                    runner = [shutil.which("bash") or "bash", str(tests / "run_all.sh")]
                    result = subprocess.run(runner, cwd=root, capture_output=True,
                                            text=True, timeout=30)
                    self.assertEqual(result.returncode, 1, result.stdout)
                    self.assertIn(reason, result.stdout)
                    if program is not None:
                        self.assertIn(probe.name, result.stdout)
                    self.assertRegex(ANNOTATION_RE.findall(result.stdout)[0],
                                     rf"^{re.escape(suite)}@\d+$")

    def test_every_runner_publishes_its_failed_suites(self):
        for runner in sorted(set().union(*consumers(self.workflows).values())):
            text = (REPO / runner).read_text(encoding="utf-8")
            with self.subTest(runner=runner):
                self.assertEqual(published_suites(text), {"test_broken.py"})
                mute = re.sub(r'^\s*echo "::error title=.*\n', "", text, flags=re.M)
                self.assertNotEqual(mute, text)
                self.assertIsNone(published_suites(mute))

    def test_the_fleet_runner_says_which_suites_a_green_run_passed(self):
        text = (REPO / "scripts/fleet/tests/run_all.sh").read_text(encoding="utf-8")
        names = {"test_absent.py", "test_other.py"}
        self.assertEqual(passed_suites(text, names), {"test_fine.py"})
        self.assertEqual(passed_suites(text, ()), {"test_fine.py"})
        self.assertEqual(passed_suites(text, names, tallies=2), set())
        mute = text.replace("printf 'PASS  %s%s\\n'", "printf 'FINE  %s%s\\n'")
        self.assertNotEqual(mute, text)
        self.assertEqual(passed_suites(mute, names), set())

    def test_no_workflow_bypasses_a_runner(self):
        self.assertEqual(bypasses(self.workflows), [])

    def test_a_bypassing_step_is_caught(self):
        for command, caught in (
                ("python3 -m unittest discover -s scripts/tests", True),
                ("python3 -m pytest scripts/tests", True),
                ('for f in scripts/tests/test_*.py; do python3 "$f"; done', True),
                ("bash suites/run_all.sh > run.log", True),
                ("bash suites/run_all.sh | grep FAIL", True),
                ("bash suites/run_all.sh 2>&1 | tee run.log", False),
                ("bash suites/run_all.sh scripts/perf || exit 1", False),
                ("python3 scripts/tests/test_one.py", False)):
            for form in (f"        run: {command}\n", f"      - run: |\n          {command}\n"):
                with self.subTest(form=form):
                    found = bypasses({"new.yml": "    steps:\n" + form})
                    self.assertEqual(bool(found), caught)


if __name__ == "__main__":
    unittest.main()
