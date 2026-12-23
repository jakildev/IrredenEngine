"""Every `--against` ratchet has one flat reading of master, in ratchet-tree.yml.

A push measured against the previous tip goes green on the next push while the
finding is still in the tree, and the master-CI lane reads only the newest run.
The first class replays that over a scratch repository: the steps of every
committed workflow that runs the layering lint on a master push are executed
for real, once per push, and one real lane tick grades the runs. The second
derives which ratchets need a row from the workflow files, so a new one cannot
be added to the pull request side alone.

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
from pathlib import Path
from unittest.mock import patch

import test_fleet_master_ci
from test_scout_degraded_fetch import _mod, _ScoutTickHarness

ROOT = Path(__file__).resolve().parents[3]
WORKFLOW_DIR = ROOT / ".github" / "workflows"
TREE = "ratchet-tree.yml"
# Its pairing, twin and stale-entry rules fail every run with or without
# `--against`; the comparison only adds a rule about new twins.
EXEMPT_WORKFLOW = "shader-parity.yml"
EXEMPT_LINT = "scripts/shader_parity_audit.py"
LAYERING = "scripts/lint_include_layering.py"
BASH = shutil.which("bash") or "bash"
ENGINE_SLUG = "jakildev/IrredenEngine"
BEFORE = "1" * 40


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


def event_context(event, before="", repository=ENGINE_SLUG):
    return {"github.event_name": event, "github.event.before": before,
            "github.repository": repository, "github.base_ref": "master"}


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


def run_steps(job, context, cwd, path, only=None, argv_log=""):
    """Run a job's `run:` steps the way a runner does and return whether they
    all passed. `only` selects steps by their substituted script."""
    with tempfile.TemporaryDirectory() as tmp:
        github_env = Path(tmp) / "env"
        github_env.touch()
        env = {"PATH": path, "HOME": tmp, "GIT_CONFIG_GLOBAL": os.devnull,
               "GITHUB_ENV": str(github_env), "GITHUB_SHA": "2" * 40,
               "ARGV_LOG": argv_log}
        for key, value in (job.get("env") or {}).items():
            env[key] = substitute(value, context)
        for step in job["steps"]:
            if "run" not in step:
                continue
            script = substitute(step["run"], context) if "matrix." in step["run"] else step["run"]
            if only is not None and not only(script):
                continue
            if "if" in step and not evaluate(step["if"], context):
                continue
            exported = dict(line.split("=", 1) for line in
                            github_env.read_text().splitlines() if line)
            step_env = {k: substitute(v, context) for k, v in (step.get("env") or {}).items()}
            result = subprocess.run([BASH, "-e", "-c", script], cwd=cwd, text=True,
                                    env={**env, **exported, **step_env}, capture_output=True)
            if result.returncode:
                return False
    return True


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
            if not run_steps(job, scope, tmp, f"{tmp}:/usr/bin:/bin", relevant, str(log)):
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
    lints = set(ratchets(workflows)) - {EXEMPT_LINT}
    errors, flat = [], set()
    for name, text in workflows.items():
        workflow = parse_workflow(text)
        if name == EXEMPT_WORKFLOW or not starts_on_master_push(workflow):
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
    errors += [f"{lint} has no {TREE} job" for lint in sorted(lints - flat)]
    return errors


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
        self.assertIn(EXEMPT_LINT, lints)
        self.assertEqual(population_errors(self.workflows), [])
        print(f"EVIDENCE: ratchet_tree: {len(lints) - 1} ratchet(s) read flat on master, "
              f"1 exempt, across {len(self.workflows)} workflow(s)")

    def test_tree_workflow_reads_every_push_and_never_cancels_a_sibling(self):
        workflow = parse_workflow(self.workflows[TREE])
        self.assertEqual(workflow["on"],
                         {"push": {"branches": ["master"]}, "workflow_dispatch": None})
        self.assertNotIn("concurrency", workflow)
        for job in workflow["jobs"].values():
            self.assertEqual(job["strategy"]["fail-fast"], "false")

    def test_control_a_push_measured_against_the_previous_tip_is_reported(self):
        errors = population_errors(self.mutated(
            TREE, "run: python3 ${{ matrix.lint }}",
            'run: python3 ${{ matrix.lint }} --against "${GITHUB_SHA}"'))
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

    def test_control_a_ratchet_without_a_tree_job_is_reported(self):
        errors = population_errors(self.mutated(
            TREE, "          - ratchet: comment-refs\n"
                  "            lint: scripts/lint_comment_refs.py\n", ""))
        self.assertEqual(errors, [f"scripts/lint_comment_refs.py has no {TREE} job"])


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
        result = super().__call__(args, **kwargs)
        if args[:2] == ["issue", "create"]:
            self.issues.append({"number": 900, "state": "open", "body": self.sent[-1][1],
                                "title": args[args.index("--title") + 1],
                                **test_fleet_master_ci.OPENED_BY_APP})
        return result


class TwoPushesOneIncident(_ScoutTickHarness, unittest.TestCase):
    LAYERS = {"layers": [{"name": "foundation", "ordered": True,
                          "modules": ["engine/low", "engine/high"]}], "overrides": []}
    FINDING = "engine/low/src/low.cpp"

    def setUp(self):
        super().setUp()
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.repo = self.tmp / "repo"
        self.state = self.tmp / "state"
        self.state.mkdir()
        self.github = _GitHub()
        (self.repo / "scripts").mkdir(parents=True)
        for script in (LAYERING, "scripts/ratchet_against.py"):
            shutil.copy(ROOT / script, self.repo / script)
        self.git("init", "-q")
        self.clean = self.commit({
            "engine/layers.json": json.dumps(self.LAYERS),
            "scripts/lint_include_layering_baseline.json": '{"violations": {}, "orphans": []}',
            "engine/low/include/irreden/low.hpp": "#pragma once\n",
            "engine/high/include/irreden/high.hpp": "#pragma once\n",
            "engine/high/src/high.cpp": "#include <irreden/high.hpp>\n#include <irreden/low.hpp>\n",
        })
        self.red = self.commit({self.FINDING: "#include <irreden/high.hpp>\n"})
        # Under engine/ so a path-filtered layering workflow starts on it too.
        self.unrelated = self.commit({"engine/high/src/other.cpp": "int other;\n"})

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
        self.git("commit", "-qm", "fixture")
        return self.git("rev-parse", "HEAD")

    def checkout(self, sha):
        clone = Path(tempfile.mkdtemp(dir=self.tmp))
        self.git("clone", "-q", self.repo.as_uri(), str(clone))
        self.git("checkout", "-q", sha, cwd=clone)
        return clone

    def push(self, before, sha):
        """Run every layering job a push of `sha` starts and record the runs."""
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
                passed = run_steps(job, scope, self.checkout(sha), os.environ["PATH"])
                results.append({"id": len(results) + 1, "name": job_name,
                                "conclusion": "success" if passed else "failure"})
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
        self.assertIn("Failed jobs: `include-layering`", self.github.issues[0]["body"])
        self.assertEqual(len(self.alerts()), 1)

        (self.repo / self.FINDING).unlink()
        self.push(self.unrelated, self.commit({}))
        self.tick()
        self.assertEqual(self.alerts(), [])


if __name__ == "__main__":
    unittest.main()
