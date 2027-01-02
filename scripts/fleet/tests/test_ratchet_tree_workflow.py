"""Every `--against` ratchet has one flat reading of master, in ratchet-tree.yml,
and the ones with no workflow of their own share one pull-request job.

A push measured against the previous tip goes green on the next push while the
finding is still in the tree, and the master-CI lane reads only the newest run.
The first class replays that over a scratch repository: the steps of every
committed workflow that runs the layering lint on a master push are executed
for real, once per push, and one real lane tick grades the runs. The second
derives which ratchets need a step from the workflow files, so a new one cannot
be added to the pull request side alone. The others run the two shared jobs over
fixture trees: each ratchet reports, and is named, whatever the others found.

Workflow files are parsed and their `run:` steps executed here: the committed
text is the subject, so nothing about a step is restated. The population checks
execute only the steps that choose or carry `--against`, with `git`, `python3`
and `cmake` stubbed to record their arguments.
"""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from dataclasses import dataclass
from pathlib import Path
from unittest.mock import patch

import test_fleet_master_ci
from test_scout_degraded_fetch import _mod, _ScoutTickHarness

fleet_master_ci = _mod.fleet_master_ci
ROOT = Path(__file__).resolve().parents[3]
WORKFLOW_DIR = ROOT / ".github" / "workflows"
TREE = "ratchet-tree.yml"
EXEMPTIONS = {
    # Records already on master are never graded.
    "capture-evidence.yml": "scripts/perf/capture_evidence.py",
    # Its pairing, twin and stale-entry rules fail every run with or without
    # `--against`; the comparison only adds a rule about new twins.
    "shader-parity.yml": "scripts/shader_parity_audit.py",
}
LAYERING = "scripts/lint_include_layering.py"
BASH = shutil.which("bash") or "bash"
ENGINE_SLUG = "jakildev/IrredenEngine"
BEFORE = "1" * 40
BASE = "base-ratchets.yml"
DUPLICATES = "scripts/lint_duplicate_functions.py"
PORTABILITY = "scripts/lint_cpp_portability.py"


# ----------------------------------------------------------------------
# The YAML subset the workflow files use
# ----------------------------------------------------------------------
def _scalar(text):
    text = re.sub(r"\s+#.*$", "", text).strip()
    if text.startswith("[") and text.endswith("]"):
        return [_scalar(item) for item in text[1:-1].split(",") if item.strip()]
    if len(text) > 1 and text[0] == text[-1] and text[0] in "'\"":
        return text[1:-1]
    return text


def _indent(line):
    return len(line) - len(line.lstrip())


def _parse(lines, at):
    """`(value, next index)` for the block starting at the first content line
    at or after `at`."""
    while at < len(lines) and (not lines[at].strip() or lines[at].lstrip().startswith("#")):
        at += 1
    if at == len(lines):
        return None, at
    indent = _indent(lines[at])
    sequence = lines[at].lstrip().startswith("- ")
    value = [] if sequence else {}
    while at < len(lines):
        line = lines[at]
        if not line.strip() or line.lstrip().startswith("#"):
            at += 1
            continue
        if _indent(line) != indent or line.lstrip().startswith("- ") != sequence:
            break
        if sequence:
            item = line.lstrip()[2:]
            if re.match(r"[\w-]+:(\s|$)", item):
                lines[at] = " " * (indent + 2) + item
                child, at = _parse(lines, at)
                value.append(child)
            else:
                value.append(_scalar(item))
                at += 1
            continue
        key, _, rest = line.strip().partition(":")
        key, rest, at = key.strip("'\""), rest.strip(), at + 1
        if rest[:1] in ("|", ">"):
            body = []
            while at < len(lines) and (not lines[at].strip() or _indent(lines[at]) > indent):
                body.append(lines[at])
                at += 1
            margin = min((_indent(b) for b in body if b.strip()), default=0)
            joiner = "\n" if rest[0] == "|" else " "
            value[key] = joiner.join(b[margin:] for b in body).rstrip() + "\n"
        elif rest and not rest.startswith("#"):
            value[key] = _scalar(rest)
        else:
            deeper = next((x for x in lines[at:]
                           if x.strip() and not x.lstrip().startswith("#")), "")
            nested = _indent(deeper) > indent or (
                _indent(deeper) == indent and deeper.lstrip().startswith("- "))
            value[key], at = _parse(lines, at) if deeper and nested else (None, at)
    return value, at


def parse_workflow(text):
    return _parse(text.splitlines(), 0)[0]


# ----------------------------------------------------------------------
# GitHub expressions, as far as the ratchet workflows use them
# ----------------------------------------------------------------------
def evaluate(expression, context):
    def atom(text):
        text = text.strip()
        if text.startswith("'"):
            return text[1:-1]
        if text not in context:
            raise ValueError(f"unsupported expression term: {text}")
        return context[text]

    def comparison(text):
        for operator in ("==", "!="):
            left, found, right = text.partition(operator)
            if found:
                return (atom(left) == atom(right)) == (operator == "==")
        return atom(text)

    result = ""
    for alternative in expression.split("||"):
        for term in alternative.split("&&"):
            result = comparison(term)
            if not result:
                break
        if result:
            break
    return result


def substitute(text, context):
    return re.sub(r"\$\{\{(.*?)\}\}", lambda m: str(evaluate(m.group(1), context)), str(text))


LABELLED = "contains(github.event.pull_request.labels.*.name, 'human:baseline-raise')"


def event_context(event, before="", repository=ENGINE_SLUG, raises=False):
    return {"github.event_name": event, "github.event.before": before,
            "github.repository": repository, "github.base_ref": "master", LABELLED: raises}


def starts_on_master_push(workflow):
    events = workflow["on"]
    if not isinstance(events, dict):
        return "push" in events
    if "push" not in events:
        return False
    return "master" in ((events["push"] or {}).get("branches") or ["master"])


def jobs(workflow, context):
    """`(name, job, context)` per job, one per row of a matrix `include`."""
    for key, job in workflow["jobs"].items():
        rows = ((job.get("strategy") or {}).get("matrix") or {}).get("include") or [{}]
        for row in rows:
            scope = {**context, **{f"matrix.{k}": v for k, v in row.items()}}
            name = job.get("name", key)
            yield (substitute(name, scope) if "matrix." in name else name), job, scope


@dataclass
class Step:
    name: str
    conclusion: str
    output: str = ""


STATUS_FUNCTIONS = ("success()", "failure()", "cancelled()", "always()")


def run_steps(job, context, cwd, path, only=None, argv_log=""):
    """Run a job's `run:` steps the way a runner does, and return every step's
    result in order. A step whose condition names no status function runs only
    while none has failed. A step that is no `run:` is taken to pass. `only`
    selects steps by their substituted script and leaves the others out."""
    results, outcomes = [], {}
    with tempfile.TemporaryDirectory() as tmp:
        github_env = Path(tmp) / "env"
        github_env.touch()
        env = {"PATH": path, "HOME": tmp, "GIT_CONFIG_GLOBAL": os.devnull,
               "GITHUB_ENV": str(github_env), "GITHUB_SHA": "2" * 40,
               "ARGV_LOG": argv_log}
        for key, value in (job.get("env") or {}).items():
            env[key] = substitute(value, context)
        for step in job["steps"]:
            result = Step(step.get("name", ""), "success")
            script = step.get("run", "")
            if "matrix." in script:
                script = substitute(script, context)
            outcome = f"steps.{step.get('id')}.outcome"
            outcomes[outcome] = "success"
            if only is not None and not only(script):
                continue
            results.append(result)
            failed = any(done.conclusion == "failure" for done in results)
            scope = {**context, **outcomes, "success()": not failed, "failure()": failed,
                     "always()": True, "!cancelled()": True}
            condition = step.get("if", "success()")
            implied = not any(function in condition for function in STATUS_FUNCTIONS)
            if (implied and failed) or not evaluate(condition, scope):
                result.conclusion = outcomes[outcome] = "skipped"
            elif script:
                exported = dict(line.split("=", 1) for line in
                                github_env.read_text().splitlines() if line)
                step_env = {k: substitute(v, context) for k, v in (step.get("env") or {}).items()}
                done = subprocess.run([BASH, "-e", "-c", script], cwd=cwd, text=True,
                                      env={**env, **exported, **step_env}, capture_output=True)
                result.output = done.stdout + done.stderr
                if done.returncode:
                    result.conclusion = outcomes[outcome] = "failure"
    return results


def red(steps):
    return [step.name for step in steps if step.conclusion == "failure"]


# ----------------------------------------------------------------------
# Population
# ----------------------------------------------------------------------
def lint_calls(workflow, context, lints=()):
    """`[(script, against, job)]`: every ratchet this event's run would execute,
    read by executing the steps that choose or carry `--against`, or that name
    one of `lints`, with every tool stubbed."""
    found = []
    for name, job, scope in jobs(workflow, context):
        scripts = [step["run"] for step in job.get("steps") or [] if "run" in step]
        carriers = set(re.findall(r"(\w+)=--against", "\n".join(scripts)))

        def relevant(script, carriers=carriers):
            return ("--against" in script
                    or any(re.search(rf"\${{?{carrier}\b", script) for carrier in carriers)
                    or any(re.search(rf"(?<![\w.]){re.escape(Path(lint).name)}\b", script)
                           for lint in lints))

        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "argv"
            log.touch()
            for tool in ("python3", "git", "cmake"):
                stub = Path(tmp) / tool
                stub.write_text(f'#!/bin/sh\necho "{tool} $*" >> "$ARGV_LOG"\necho stubbed\n')
                stub.chmod(0o755)
            if red(run_steps(job, scope, tmp, f"{tmp}:/usr/bin:/bin", relevant, str(log))):
                raise AssertionError(f"a stubbed step of {name} failed")
            for line in log.read_text().splitlines():
                call = re.match(r"python3 (\S+\.py)\b(.*)", line)
                if call:
                    against = re.search(r"--against (\S+)", call.group(2))
                    found.append((call.group(1), against and against.group(1), name))
    return found


def read_workflows():
    return {path.name: path.read_text(encoding="utf-8")
            for path in sorted(WORKFLOW_DIR.glob("*.yml"))}


def ratchets(workflows):
    """`{script: workflow}` for every lint a pull request runs `--against`."""
    found = {}
    for name, text in workflows.items():
        workflow = parse_workflow(text)
        if "pull_request" in workflow["on"] and "--against" in text:
            for script, against, _ in lint_calls(workflow, event_context("pull_request")):
                if against:
                    found[script] = name
    return found


def population_errors(workflows):
    lints = set(ratchets(workflows)) - set(EXEMPTIONS.values())
    errors, flat = [], set()
    for name, text in workflows.items():
        workflow = parse_workflow(text)
        if name in EXEMPTIONS or not starts_on_master_push(workflow):
            continue
        if "--against" not in text and not any(Path(lint).name in text for lint in lints):
            continue
        for script, against, _ in lint_calls(workflow, event_context("push", BEFORE), lints):
            if against:
                errors.append(f"{name} measures {script} --against on a master push")
            elif name == TREE:
                flat.add(script)
            elif script in lints:
                errors.append(f"{name} runs {script} on a master push beside {TREE}")
    errors += [f"{lint} has no {TREE} step" for lint in sorted(lints - flat)]
    return errors


def recorded_run(workflow, event, status=0):
    """`(steps, calls)` of a one-job workflow with python3 stubbed to record its
    arguments and exit `status`."""
    context = event_context(event, BEFORE)
    [(_, job, scope)] = jobs(workflow, context)
    with tempfile.TemporaryDirectory() as tmp:
        log = Path(tmp) / "argv"
        log.touch()
        stub = Path(tmp) / "python3"
        stub.write_text(f'#!/bin/sh\necho "python3 $*" >> "$ARGV_LOG"\necho ran\nexit {status}\n')
        stub.chmod(0o755)
        steps = run_steps(job, scope, tmp, f"{tmp}:/usr/bin:/bin", argv_log=str(log))
        return steps, log.read_text().splitlines()


class RatchetPopulation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.workflows = read_workflows()

    def mutated(self, name, old, new):
        text = self.workflows[name]
        self.assertIn(old, text)
        return {**self.workflows, name: text.replace(old, new)}

    def test_every_ratchet_has_one_flat_master_reading(self):
        lints = ratchets(self.workflows)
        self.assertIn(LAYERING, lints)
        self.assertIn("scripts/fleet/lint_tick_singletons.py", lints)
        for lint in EXEMPTIONS.values():
            self.assertIn(lint, lints)
        self.assertEqual(population_errors(self.workflows), [])
        print(f"EVIDENCE: ratchet_tree: {len(lints) - len(EXEMPTIONS)} ratchet(s) "
              f"read flat on master, {len(EXEMPTIONS)} exempt, "
              f"across {len(self.workflows)} workflow(s)")

    def test_tree_workflow_reads_every_push_and_never_cancels_a_sibling(self):
        workflow = parse_workflow(self.workflows[TREE])
        self.assertEqual(workflow["on"],
                         {"push": {"branches": ["master"]}, "workflow_dispatch": None})
        self.assertNotIn("concurrency", workflow)
        self.assertEqual(list(workflow["jobs"]), [fleet_master_ci.RATCHET_JOB])
        self.assertNotIn("name", workflow["jobs"][fleet_master_ci.RATCHET_JOB])

    def test_every_tree_step_runs_once_and_past_the_failures_before_it(self):
        workflow = parse_workflow(self.workflows[TREE])
        for event in ("push", "workflow_dispatch"):
            steps, calls = recorded_run(workflow, event, status=1)
            readings = [step for step in steps if step.output]
            with self.subTest(event=event):
                self.assertEqual(red(steps), [step.name for step in readings])
                self.assertEqual(len(calls), len(readings))
                self.assertEqual(len({call.split()[1] for call in calls}), len(calls))
                self.assertIn("python3 scripts/lint_instruction_size.py --at-wall", calls)
                self.assertIn("python3 scripts/check_cmake_ratchets_against.py --flat", calls)
        for step in steps:
            self.assertEqual(bool(fleet_master_ci.RATCHET_STEP_RE.fullmatch(step.name)),
                             step in readings, step.name)

    def test_control_a_push_measured_against_the_previous_tip_is_reported(self):
        errors = population_errors(self.mutated(
            TREE, f"run: python3 {LAYERING}",
            f'run: python3 {LAYERING} --against "${{GITHUB_SHA}}"'))
        self.assertIn(f"{TREE} measures {LAYERING} --against on a master push", errors)

    def test_control_a_ratchet_that_regains_its_push_trigger_is_reported(self):
        errors = population_errors(self.mutated(
            "instruction-size.yml", "on:\n  pull_request:\n",
            "on:\n  push:\n    branches: [master]\n  pull_request:\n"))
        self.assertEqual(errors, ["instruction-size.yml measures "
                                  "scripts/lint_instruction_size.py --against on a master push"])

    def test_control_a_tick_singleton_step_without_its_push_condition_is_reported(self):
        errors = population_errors(self.mutated(
            "header-checks.yml", "        if: github.event_name != 'push'\n", ""))
        self.assertEqual(errors, [
            "header-checks.yml runs scripts/fleet/lint_tick_singletons.py "
            f"on a master push beside {TREE}",
            "header-checks.yml runs scripts/check_cmake_ratchets_against.py "
            f"on a master push beside {TREE}",
        ])

    def test_control_a_ratchet_without_a_tree_step_is_reported(self):
        errors = population_errors(self.mutated(
            TREE, "        run: python3 scripts/lint_comment_refs.py\n", "        run: 'true'\n"))
        self.assertEqual(errors, [f"scripts/lint_comment_refs.py has no {TREE} step"])


class CallerPushes(unittest.TestCase):
    """Another repository's push still runs the push arm of the two callable
    ratchets, measured against its own previous tip."""

    def test_a_calling_repository_s_push_reads_the_previous_tip(self):
        for name, lint in (("comment-refs.yml", "lint_comment_refs.py"),
                           ("instruction-size.yml", "lint_instruction_size.py")):
            with self.subTest(workflow=name):
                workflow = parse_workflow((WORKFLOW_DIR / name).read_text(encoding="utf-8"))
                self.assertIn("workflow_call", workflow["on"])
                calls = lint_calls(workflow, event_context("push", BEFORE, "example/caller"))
                self.assertEqual([(script, against) for script, against, _ in calls],
                                 [(f".irreden-engine-ci/scripts/{lint}", BEFORE)])


# ----------------------------------------------------------------------
# Two pushes, one open incident
# ----------------------------------------------------------------------
class _GitHub(test_fleet_master_ci.FakeGitHub):
    """The tracker stub plus master's run history and the jobs of each run."""

    def __init__(self):
        super().__init__()
        self.runs = {}
        self.jobs = {}

    def __call__(self, args, **kwargs):
        if args[:2] == ["run", "list"]:
            runs = self.runs.get(args[args.index("--workflow") + 1], [])
            return test_fleet_master_ci._done(json.dumps(runs))
        if args[0] == "api" and "/actions/runs/" in args[-1]:
            run_id = int(args[-1].split("/actions/runs/")[1].split("/")[0])
            return test_fleet_master_ci._done(json.dumps([{"jobs": self.jobs[run_id]}]))
        if args[0] == "api" and "/check-runs/" in args[-1]:
            return test_fleet_master_ci._done("[[]]")
        return super().__call__(args, **kwargs)


class _FixtureTree:
    """A scratch repository whose tree every ratchet of the two shared jobs
    passes. The lints of the pull-request job are the real ones."""

    LAYERS = {"layers": [{"name": "foundation", "ordered": True,
                          "modules": ["engine/low", "engine/high",
                                      "engine/prefabs/irreden/*"]}], "overrides": []}
    REAL = ("scripts/ratchet_against.py", "scripts/lint_comment_refs.py",
            "scripts/lint_instruction_size.py", "scripts/fleet/lint_rules_commands.py",
            "scripts/cpp_portability_traps.json")
    # Two findings that no ratchet but its own reports.
    COPIED = dict.fromkeys(("test/audio/one_test.cpp", "test/audio/two_test.cpp"), """\
struct Fixture {
    int outputCount() const {
        int count = 0;
        IRSystem::executeQuery<IRComponents::C_MidiOut, IRComponents::C_MidiMessage>(
            [&count](const IRComponents::C_MidiOut &, const IRComponents::C_MidiMessage &) {
                ++count;
            }
        );
        return count;
    }
};
""")
    ORPHAN = {"engine/low/include/irreden/orphan.hpp": "#pragma once\n"}

    def make_repo(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.repo = self.tmp / "repo"
        folded = parse_workflow(read_workflows()[BASE])
        lints = [script for script, *_ in lint_calls(folded, event_context("pull_request"))]
        for script in (*self.REAL, *lints):
            (self.repo / script).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / script, self.repo / script)
        stand_ins = {
            script: "print('ok')\n"
            for name in (BASE, TREE)
            for script in re.findall(r"python3 (\S+\.py)", read_workflows()[name])
            if not (self.repo / script).exists()
        }
        self.git("init", "-q")
        return self.commit({
            **stand_ins,
            "CLAUDE.md": "# Fixture\n",
            "engine/layers.json": json.dumps(self.LAYERS),
            "scripts/lint_include_layering_baseline.json": '{"violations": {}, "orphans": []}',
            "scripts/lint_include_weight_baseline.json": '{}',
            "scripts/lint_include_weight_table.json": '{}',
            "engine/low/include/irreden/low.hpp": "#pragma once\n",
            "engine/high/include/irreden/high.hpp": "#pragma once\n",
            "engine/high/src/high.cpp": "#include <irreden/high.hpp>\n#include <irreden/low.hpp>\n",
            # The creation pipeline lint reads its stage names from this file.
            "engine/prefabs/irreden/render/pipeline_suite_registry.hpp":
                "inline constexpr StageRow kSuite[] = {{IRSystem::TRIXEL_TO_FRAMEBUFFER, true}};\n",
            "creations/demos/one/main.cpp":
                "#include <irreden/render/pipeline_suite_registry.hpp>\nint main() { return 0; }\n",
        })

    def git(self, *args, cwd=None):
        return subprocess.run(
            ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args],
            cwd=cwd or self.repo, check=True, capture_output=True, text=True).stdout.strip()

    def commit(self, files):
        for rel, text in files.items():
            path = self.repo / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        self.git("add", "-A")
        self.git("commit", "-qm", "fixture", "--allow-empty")
        return self.git("rev-parse", "HEAD")

    def checkout(self, sha):
        clone = Path(tempfile.mkdtemp(dir=self.tmp))
        self.git("clone", "-q", self.repo.as_uri(), str(clone))
        self.git("checkout", "-q", sha, cwd=clone)
        return clone


class SharedPullRequestJob(_FixtureTree, unittest.TestCase):
    """base-ratchets.yml: shared ratchets, one job, no red hidden by another."""

    LINTS = (LAYERING, "scripts/lint_include_weight.py", DUPLICATES,
             "scripts/lint_instruction_refs.py", PORTABILITY,
             "scripts/lint_creation_args.py", "scripts/lint_creation_pipelines.py")
    SUITES = ("scripts/tests/test_lint_creation_args.py",
              "scripts/tests/test_lint_creation_pipelines.py")
    ENVIRONMENT = {"RATCHET_TIGHT_BASE", "RATCHET_ALLOW_BASELINE_RAISE"}

    def setUp(self):
        self.text = read_workflows()[BASE]

    def run_job(self, text, sha):
        [(_, job, scope)] = jobs(parse_workflow(text), event_context("pull_request"))
        return run_steps(job, scope, self.checkout(sha), os.environ["PATH"])

    @staticmethod
    def named(steps):
        """The ratchets the job's error annotations name."""
        return re.findall(r"(?m)^::error title=([\w-]+)::\1 ", "".join(s.output for s in steps))

    def test_one_read_only_job_no_push_starts(self):
        workflow = parse_workflow(self.text)
        self.assertEqual(workflow["on"], {"pull_request": None, "workflow_dispatch": None})
        self.assertEqual(list(workflow["jobs"]), ["base-ratchets"])
        self.assertEqual(workflow["permissions"], {"contents": "read"})
        self.assertNotIn("permissions", workflow["jobs"]["base-ratchets"])

    def test_it_alone_measures_all_lints_and_runs_both_suites(self):
        measured = ratchets(read_workflows())
        self.assertEqual({lint for lint, name in measured.items() if name == BASE},
                         set(self.LINTS))
        workflow = parse_workflow(self.text)
        for event, against in (("pull_request", " --against HEAD^1"), ("workflow_dispatch", "")):
            steps, calls = recorded_run(workflow, event)
            with self.subTest(event=event):
                self.assertEqual(red(steps), [])
                self.assertEqual(sorted(call.rstrip() for call in calls), sorted(
                    [f"python3 {lint}{against}" for lint in self.LINTS]
                    + [f"python3 {suite}" for suite in self.SUITES]))

    def test_each_lint_has_the_environment_it_is_graded_with(self):
        [(_, job, _)] = jobs(parse_workflow(self.text), {})
        self.assertNotIn("env", job)
        steps = {lint: step for step in job["steps"] for lint in self.LINTS
                 if lint in step.get("run", "")}
        self.assertEqual(set(steps), set(self.LINTS))
        for lint, step in steps.items():
            expected = set() if lint == PORTABILITY else self.ENVIRONMENT
            self.assertEqual(set(step.get("env") or {}), expected, lint)
            for repository, raises, tight, allow in ((ENGINE_SLUG, False, "1", "0"),
                                                     (ENGINE_SLUG, True, "1", "1"),
                                                     ("example/fork", False, "0", "0")):
                context = event_context("pull_request", repository=repository, raises=raises)
                if expected:
                    self.assertEqual(
                        [substitute(step["env"][key], context) for key in
                         ("RATCHET_TIGHT_BASE", "RATCHET_ALLOW_BASELINE_RAISE")],
                        [tight, allow], (lint, repository, raises))

    def test_two_findings_are_both_reported_and_a_clean_tree_passes(self):
        self.make_repo()
        steps = self.run_job(self.text, self.commit({}))
        self.assertEqual((red(steps), self.named(steps)), ([], []),
                         "".join(step.output for step in steps))

        steps = self.run_job(self.text, self.commit({**self.COPIED, **self.ORPHAN}))
        self.assertEqual(red(steps), ["include-layering", "duplicate-functions"])
        self.assertEqual(self.named(steps), red(steps))
        output = {step.name: step.output for step in steps}
        self.assertIn("engine/low/include/irreden/orphan.hpp", output["include-layering"])
        self.assertIn("test/audio/one_test.cpp:outputCount", output["duplicate-functions"])
        self.assertNotIn("skipped", {step.conclusion for step in steps})

        for old, new, expected in (
            (" && !cancelled()", "", ["include-layering"]),
            ("exit 1; }", "}", []),
        ):
            with self.subTest(control=old):
                self.assertIn(old, self.text)
                steps = self.run_job(self.text.replace(old, new), "HEAD")
                self.assertEqual(red(steps), expected)

    def test_a_failed_setup_names_no_ratchet(self):
        [(_, job, scope)] = jobs(parse_workflow(self.text), event_context("pull_request"))
        for step in job["steps"]:
            if step.get("id") == "base":
                step["run"] = "exit 1"
        steps = run_steps(job, scope, ROOT, os.environ["PATH"])
        self.assertEqual(red(steps), ["Resolve the tree to measure against"])
        self.assertEqual(self.named(steps), [])


class TwoPushesOneIncident(_FixtureTree, _ScoutTickHarness, unittest.TestCase):
    FINDING = "engine/low/src/low.cpp"

    def setUp(self):
        super().setUp()
        self.clean = self.make_repo()
        self.state = self.tmp / "state"
        self.state.mkdir()
        self.github = _GitHub()
        self.red = self.commit({self.FINDING: "#include <irreden/high.hpp>\n"})
        self.unrelated = self.commit({"engine/high/src/other.cpp": "int other;\n"})

    def push(self, before, sha):
        """Run every job with a layering reading that a push of `sha` starts, and
        record the runs with each step's conclusion."""
        started = 0
        for name, text in read_workflows().items():
            workflow = parse_workflow(text)
            if not starts_on_master_push(workflow) or Path(LAYERING).name not in text:
                continue
            results = []
            for job_name, job, scope in jobs(workflow, event_context("push", before)):
                if not any(LAYERING in substitute(step.get("run", ""), scope)
                           for step in job["steps"]):
                    continue
                steps = run_steps(job, scope, self.checkout(sha), os.environ["PATH"])
                results.append({"id": len(results) + 1, "name": job_name,
                                "conclusion": "failure" if red(steps) else "success",
                                "steps": [{"name": step.name, "conclusion": step.conclusion}
                                          for step in steps]})
            runs = self.github.runs.setdefault(name, [])
            run_id = 100 + len(self.github.jobs)
            self.github.jobs[run_id] = results
            failed = any(job["conclusion"] == "failure" for job in results)
            runs.insert(0, {"databaseId": run_id, "headSha": sha,
                            "conclusion": "failure" if failed else "success",
                            "createdAt": f"2026-12-18T05:{len(runs):02}:00Z",
                            "url": f"https://example.invalid/runs/{run_id}"})
            started += 1
        self.assertGreater(started, 0, "no workflow measures the layering lint on a master push")

    def tick(self):
        (self.state / "seen-hashes" / _mod.MASTER_CI_MARKER_NAME).unlink(missing_ok=True)
        with patch.object(_mod, "ENGINE", ROOT):
            self._tick(self.state, [], degraded=False, spawns=[],
                       master_ci=(self.github, _mod._master_ci_workflows()))

    def alerts(self):
        return sorted((self.state / "alerts").glob(f"{_mod.MASTER_CI_ALERT_PREFIX}*"))

    def lint(self, sha, *args):
        return subprocess.run([sys.executable, LAYERING, *args], cwd=self.checkout(sha),
                              capture_output=True, text=True).returncode

    def test_precondition_the_comparison_forgets_what_the_tree_still_holds(self):
        self.assertEqual(self.lint(self.red, "--against", self.clean), 1)
        self.assertEqual(self.lint(self.unrelated, "--against", self.red), 0)
        self.assertEqual([self.lint(sha) for sha in (self.clean, self.red, self.unrelated)],
                         [0, 1, 1])

    def test_the_incident_outlives_the_next_push_and_clears_with_the_finding(self):
        self.push(self.clean, self.red)
        self.push(self.red, self.unrelated)
        self.tick()
        self.assertEqual([(issue["state"], issue["title"].split(":")[0])
                          for issue in self.github.issues], [("open", "master red")],
                         "the tree still holds the finding and no incident owns it")
        self.assertIn("Failed jobs: `include-layering`\n", self.github.issues[0]["body"])
        self.assertEqual(len(self.alerts()), 1)

        (self.repo / self.FINDING).unlink()
        self.push(self.unrelated, self.commit({}))
        self.tick()
        self.assertEqual(self.alerts(), [])

    def test_the_incident_names_both_of_two_red_ratchets(self):
        self.push(self.unrelated, self.commit(self.COPIED))
        self.tick()
        self.assertIn("Failed jobs: `include-layering`, `duplicate-functions`\n",
                      self.github.issues[0]["body"])


if __name__ == "__main__":
    unittest.main()
