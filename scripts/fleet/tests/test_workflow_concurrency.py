"""Executable concurrency policy for every GitHub Actions workflow."""

from __future__ import annotations

import re
import unittest
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORKFLOW_ROOT = ROOT / ".github" / "workflows"

NO_GROUP = "no-group"
PR_REPLACE = "pr-replace"
BRANCH_REPLACE = "branch-replace"
PUSH_FINISHES = "push-finishes"
ALL_CHECKS = "all-checks"
SERIAL = "serial"
SERIAL_JOB = "serial-job"

POLICY = {
    "all-checks.yml": ALL_CHECKS,
    "auto-rereview.yml": NO_GROUP,
    "baseline-edits.yml": SERIAL,
    "baseline-edits-label.yml": SERIAL_JOB,
    "capture-evidence.yml": PR_REPLACE,
    "comment-refs.yml": PR_REPLACE,
    "creation-pipelines.yml": PR_REPLACE,
    "creation-size.yml": PR_REPLACE,
    "cpp-portability.yml": PR_REPLACE,
    "demo-presentation.yml": PR_REPLACE,
    "dependency-pins.yml": BRANCH_REPLACE,
    "duplicate-functions.yml": PR_REPLACE,
    "engine-tests.yml": PUSH_FINISHES,
    "editor-build.yml": BRANCH_REPLACE,
    "fleet-tests.yml": PUSH_FINISHES,
    "format-check.yml": PR_REPLACE,
    "glsl-front-end.yml": BRANCH_REPLACE,
    "header-checks.yml": PR_REPLACE,
    "home-paths.yml": PR_REPLACE,
    "include-layering.yml": PR_REPLACE,
    "instruction-refs.yml": PR_REPLACE,
    "instruction-size.yml": PR_REPLACE,
    "linux-package.yml": BRANCH_REPLACE,
    "no-plan-files.yml": BRANCH_REPLACE,
    "perf-gate.yml": PR_REPLACE,
    "pr-closes-lint.yml": PR_REPLACE,
    "python-lint.yml": BRANCH_REPLACE,
    "ratchet-tree.yml": NO_GROUP,
    "render-harness-tests.yml": PUSH_FINISHES,
    "restack-carry.yml": NO_GROUP,
    "rules-sweep.yml": BRANCH_REPLACE,
    "shader-parity.yml": PR_REPLACE,
    "whitespace.yml": PR_REPLACE,
}

_TOP_CONCURRENCY_RE = re.compile(
    r"^concurrency:\n"
    r"  group: (?P<group>.+)\n"
    r"  cancel-in-progress: (?P<cancel>.+)$",
    re.MULTILINE,
)
_TOP_COMMENT_RE = re.compile(r"(?P<comment>(?:^#.*\n)+)^concurrency:$", re.MULTILINE)
_ADMITTED_JOB_RE = re.compile(
    r"^  [\w-]+:\n"
    r"    if: (?P<condition>.+(?:\n      .+)*)\n"
    r"    concurrency:\n"
    r"      group: (?P<group>.+)\n"
    r"      cancel-in-progress: (?P<cancel>.+)$",
    re.MULTILINE,
)
_EXPRESSION_RE = re.compile(r"\$\{\{\s*(.*?)\s*}}")


@dataclass(frozen=True)
class Context:
    event_name: str
    run_id: int
    ref: str = "refs/heads/master"
    pull_request_number: int = 0
    workflow_run_sha: str = ""
    input_sha: str = ""
    workflow_run_name: str = ""
    workflow_run_event: str = "pull_request"
    workflow_run_conclusion: str = "success"

    def value(self, token: str) -> object:
        values = {
            "github.event_name": self.event_name,
            "github.run_id": self.run_id,
            "github.ref": self.ref,
            "github.event.pull_request.number": self.pull_request_number,
            "github.event.workflow_run.head_sha": self.workflow_run_sha,
            "github.event.workflow_run.name": self.workflow_run_name,
            "github.event.workflow_run.event": self.workflow_run_event,
            "github.event.workflow_run.conclusion": self.workflow_run_conclusion,
            "inputs.sha": self.input_sha,
        }
        if token not in values:
            raise ValueError(f"unsupported concurrency token: {token}")
        return values[token]


def _eval_atom(atom: str, context: Context) -> object:
    atom = atom.strip()
    match = re.fullmatch(r"(github\.[A-Za-z0-9_.]+) (==|!=) '([^']+)'", atom)
    if match:
        return (context.value(match.group(1)) == match.group(3)) == (match.group(2) == "==")
    return context.value(atom)


def _eval_expression(expression: str, context: Context) -> object:
    for alternative in expression.split(" || "):
        result: object = True
        for atom in alternative.split(" && "):
            if not result:
                break
            result = _eval_atom(atom, context)
        if result:
            return result
    return ""


def evaluate_group(template: str, context: Context) -> str:
    return _EXPRESSION_RE.sub(
        lambda match: str(_eval_expression(match.group(1), context)), template
    )


def evaluate_flag(template: str, context: Context) -> bool:
    return evaluate_group(template, context).lower() == "true"


def _top_policy(text: str) -> tuple[str, str]:
    matches = list(_TOP_CONCURRENCY_RE.finditer(text))
    if len(matches) != 1:
        raise AssertionError(f"expected one top-level concurrency block, found {len(matches)}")
    return matches[0].group("group"), matches[0].group("cancel")


LABEL_WORKFLOW = "Baseline Edits Label Trigger"


def aggregate_runs(text: str, contexts: list[Context]) -> dict[int, str]:
    """How each aggregate run ends when every one waits for a runner: `skipped`,
    `displaced` by a later member of its group, or `waiting`. A workflow-level
    group is joined by every run, a job-level one only by an admitted job."""
    top = _TOP_CONCURRENCY_RE.search(text)
    job = _ADMITTED_JOB_RE.search(text)
    holder = top or job
    if not holder:
        raise AssertionError("the aggregate has no concurrency group")
    condition = re.search(r"^    if: (.+(?:\n      .+)*)$", text, re.MULTILINE).group(1)
    condition = " ".join(condition.removeprefix(">-").split())
    ends, member = {}, {}
    for context in contexts:
        admitted = _eval_expression(condition, context)
        if admitted or top:
            key = evaluate_group(holder.group("group"), context)
            if key in member and evaluate_flag(holder.group("cancel"), context):
                ends[member[key]] = "displaced"
            member[key] = context.run_id
        ends[context.run_id] = "waiting" if admitted else "skipped"
    return ends


def aggregate_errors(text: str) -> list[str]:
    """How all-checks.yml departs from: one computation per head at a time, the
    newest request winning, and no request from a label event that ran nothing."""
    def completed(run_id: int, name: str, conclusion: str = "success", sha: str = "a",
                  event: str = "pull_request") -> Context:
        return Context("workflow_run", run_id, workflow_run_sha=sha * 40, workflow_run_name=name,
                       workflow_run_event=event, workflow_run_conclusion=conclusion)

    tests = completed(1, "Fleet Tests")
    manual = Context("workflow_dispatch", 2, input_sha="a" * 40)
    try:
        cases = (
            ("all-checks must replace only requests for the same target SHA",
             [tests, completed(3, "Fleet Tests", sha="b"), manual],
             {1: "displaced", 3: "waiting", 2: "waiting"}),
            ("a label event that ran no job disturbs the waiting aggregate",
             [tests, *(completed(run_id, LABEL_WORKFLOW, "skipped") for run_id in (2, 3))],
             {1: "waiting", 2: "skipped", 3: "skipped"}),
            ("a regrade is not followed by a new aggregate",
             [tests, completed(2, LABEL_WORKFLOW), completed(3, LABEL_WORKFLOW, "failure")],
             {1: "displaced", 2: "displaced", 3: "waiting"}),
            ("another workflow's skipped run is not aggregated",
             [tests, completed(2, "Perf Gate", "skipped")], {1: "displaced", 2: "waiting"}),
            ("a run no pull request started is aggregated",
             [tests, completed(2, "Fleet Tests", event="push")], {1: "waiting", 2: "skipped"}),
        )
        return [error for error, contexts, expected in cases
                if aggregate_runs(text, contexts) != expected]
    except AssertionError as exc:
        return [str(exc)]


def _contexts() -> dict[str, Context]:
    return {
        "pr_a1": Context("pull_request", 101, pull_request_number=7),
        "pr_a2": Context("pull_request", 102, pull_request_number=7),
        "pr_b": Context("pull_request", 103, pull_request_number=8),
        "push_a1": Context("push", 201),
        "push_a2": Context("push", 202),
        "push_b": Context("push", 203, ref="refs/heads/release"),
        "manual_1": Context("workflow_dispatch", 301),
        "manual_2": Context("workflow_dispatch", 302),
        "call_1": Context("workflow_call", 401),
        "call_2": Context("workflow_call", 402),
    }


def _suite_cancel_errors(cancel: str, contexts: dict[str, Context]) -> list[str]:
    cancels = {label: evaluate_flag(cancel, context) for label, context in contexts.items()}
    errors = []
    if not all(cancels[label] for label in ("pr_a1", "pr_a2", "pr_b")):
        errors.append("a pull request head does not cancel its running suite")
    if any(cancels[label] for label in ("push_a1", "push_a2", "push_b")):
        errors.append("a push cancels a running suite")
    return errors


def policy_errors(name: str, text: str) -> list[str]:
    errors: list[str] = []
    mode = POLICY[name]
    if mode == NO_GROUP:
        if _TOP_CONCURRENCY_RE.search(text):
            errors.append("retained no-group exception unexpectedly defines concurrency")
        return errors
    if mode == SERIAL_JOB:
        if _TOP_CONCURRENCY_RE.search(text):
            return ["label-only grader must not join concurrency before job admission"]
        match = _ADMITTED_JOB_RE.search(text)
        if not match:
            return ["expected one admitted-job concurrency block"]
        if match.group("group") != "baseline-edits-grader" or match.group("cancel") != "false":
            errors.append("serial grader must share one non-cancelling group")
        return errors
    if mode == ALL_CHECKS:
        return aggregate_errors(text)
    try:
        group, cancel = _top_policy(text)
    except AssertionError as exc:
        return [str(exc)]
    if mode == SERIAL:
        if group != "baseline-edits-grader" or cancel != "false":
            errors.append("serial grader must share one non-cancelling group")
        return errors
    contexts = _contexts()
    if mode == PUSH_FINISHES:
        errors.extend(_suite_cancel_errors(cancel, contexts))
    elif cancel != "true":
        errors.append("top-level replacement is not cancel-in-progress")

    keys = {label: evaluate_group(group, context) for label, context in contexts.items()}
    slug = name.removesuffix(".yml")
    if not group.startswith(f"{slug}-${{{{ github.event_name }}}}-"):
        errors.append("group does not isolate workflow and event identity")

    if mode in (PR_REPLACE, BRANCH_REPLACE, PUSH_FINISHES):
        if keys["pr_a1"] != keys["pr_a2"] or keys["pr_a1"] == keys["pr_b"]:
            errors.append("successive heads of one PR must replace only each other")
    else:
        if keys["pr_a1"] == keys["pr_a2"]:
            errors.append("retained PR events share a group")

    if mode in (BRANCH_REPLACE, PUSH_FINISHES):
        if keys["push_a1"] != keys["push_a2"] or keys["push_a1"] == keys["push_b"]:
            errors.append("successive pushes to one ref must replace only each other")
    elif keys["push_a1"] == keys["push_a2"]:
        errors.append("retained push events share a group")

    for first, second, event in (
        ("manual_1", "manual_2", "manual"),
        ("call_1", "call_2", "callable"),
    ):
        if keys[first] == keys[second]:
            errors.append(f"retained {event} events share a group")

    if len({keys["pr_a1"], keys["push_a1"], keys["manual_1"]}) != 3:
        errors.append("different event classes collide")

    if mode == PUSH_FINISHES:
        comment = _TOP_COMMENT_RE.search(text)
        if not comment:
            errors.append("the cancel rule is not explained in a comment")
        elif re.search(r"#\d+", comment.group("comment")):
            errors.append("the cancel rule's comment names an issue or pull request")
    return errors


class WorkflowConcurrencyPolicy(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.workflows = {path.name: path.read_text() for path in WORKFLOW_ROOT.glob("*.yml")}

    def workflow(self, name: str) -> str:
        if name not in self.workflows:
            self.skipTest("positive-control staging intentionally omits workflow subjects")
        return self.workflows[name]

    def test_every_workflow_is_classified_and_matches_policy(self):
        self.assertEqual(set(self.workflows), set(POLICY))
        failures = {
            name: errors
            for name, text in self.workflows.items()
            if (errors := policy_errors(name, text))
        }
        self.assertEqual(failures, {})
        print(
            "workflow_concurrency: "
            f"classified={len(self.workflows)}; PR replacement isolated; "
            "master replacement scoped; retained events unique"
        )

    def test_missing_policy_mutation_fails(self):
        text = self.workflow("engine-tests.yml")
        mutated = _TOP_CONCURRENCY_RE.sub("", text)
        self.assertIn(
            "expected one top-level concurrency block",
            policy_errors("engine-tests.yml", mutated)[0],
        )

    def test_cross_workflow_collision_mutation_fails(self):
        text = self.workflow("engine-tests.yml").replace("engine-tests-${{", "shared-${{")
        self.assertIn(
            "group does not isolate workflow",
            "\n".join(policy_errors("engine-tests.yml", text)),
        )

    def test_retained_event_collision_mutation_fails(self):
        text = self.workflow("perf-gate.yml").replace(" || github.run_id", " || github.ref")
        errors = "\n".join(policy_errors("perf-gate.yml", text))
        self.assertIn("retained push events share a group", errors)
        self.assertIn("retained manual events share a group", errors)

    def test_non_cancelling_replacement_mutation_fails(self):
        text = self.workflow("dependency-pins.yml").replace(
            "  cancel-in-progress: true", "  cancel-in-progress: false"
        )
        self.assertIn(
            "not cancel-in-progress",
            "\n".join(policy_errors("dependency-pins.yml", text)),
        )

    def test_push_finishes_cancel_arm_mutations_fail(self):
        text = self.workflow("render-harness-tests.yml")
        match = _TOP_CONCURRENCY_RE.search(text)
        self.assertIsNotNone(match)
        start, end = match.span("cancel")
        for literal, finding in (
            ("true", "a push cancels a running suite"),
            ("false", "a pull request head does not cancel its running suite"),
        ):
            with self.subTest(literal=literal):
                mutated = text[:start] + literal + text[end:]
                self.assertEqual(policy_errors("render-harness-tests.yml", mutated), [finding])

    def test_exception_mutations_fail(self):
        all_checks = self.workflow("all-checks.yml").replace(
            "github.event.workflow_run.head_sha || inputs.sha", "github.run_id"
        )
        self.assertIn("same target SHA", "\n".join(policy_errors("all-checks.yml", all_checks)))
        self.assertIn("no concurrency group", "\n".join(policy_errors(
            "all-checks.yml", _ADMITTED_JOB_RE.sub("  aggregate:\n    if: false", all_checks))))

        auto_rereview = self.workflow("auto-rereview.yml").replace(
            "permissions:\n",
            "concurrency:\n  group: auto-rereview-${{ github.run_id }}\n"
            "  cancel-in-progress: true\n\npermissions:\n",
        )
        self.assertIn(
            "no-group exception unexpectedly defines concurrency",
            "\n".join(policy_errors("auto-rereview.yml", auto_rereview)),
        )

        label_grader = self.workflow("baseline-edits-label.yml").replace(
            "    concurrency:\n", "concurrency:\n", 1
        ).replace("      group:", "  group:", 1).replace(
            "      cancel-in-progress:", "  cancel-in-progress:", 1
        )
        self.assertIn(
            "must not join concurrency before job admission",
            "\n".join(policy_errors("baseline-edits-label.yml", label_grader)),
        )

    LABEL_FINDING = "a label event that ran no job disturbs the waiting aggregate"

    def test_an_aggregate_group_joined_before_the_condition_fails(self):
        text = self.workflow("all-checks.yml")
        job = _ADMITTED_JOB_RE.search(text)
        block = text[job.start("group"):job.end("cancel")]
        self.assertEqual(text.count(f"    concurrency:\n      group: {block}\n"), 1)
        hoisted = text.replace(f"    concurrency:\n      group: {block}\n", "").replace(
            "\njobs:\n",
            f"\nconcurrency:\n  group: {job.group('group')}\n"
            f"  cancel-in-progress: {job.group('cancel')}\n\njobs:\n")
        self.assertEqual(policy_errors("all-checks.yml", hoisted), [
            self.LABEL_FINDING, "a run no pull request started is aggregated"])

    def test_an_aggregate_that_admits_every_pull_request_run_fails(self):
        text = self.workflow("all-checks.yml")
        old = text[slice(*_ADMITTED_JOB_RE.search(text).span("condition"))]
        for condition, finding in (
            ("github.event_name == 'workflow_dispatch' || "
             "github.event.workflow_run.event == 'pull_request'", self.LABEL_FINDING),
            ("github.event_name == 'workflow_dispatch' || "
             "github.event.workflow_run.event == 'pull_request' && "
             f"github.event.workflow_run.name != '{LABEL_WORKFLOW}'",
             "a regrade is not followed by a new aggregate"),
        ):
            with self.subTest(condition=condition):
                self.assertEqual(
                    policy_errors("all-checks.yml", text.replace(old, condition)), [finding])

    def test_the_label_workflow_named_by_the_aggregate_is_the_one_that_skips(self):
        self.assertIn(f"name: {LABEL_WORKFLOW}\n", self.workflow("baseline-edits-label.yml"))
        self.assertIn(f"'{LABEL_WORKFLOW}'", self.workflow("all-checks.yml"))

    def test_suite_cancel_arm_mutations_fail(self):
        for name, block in (
            ("engine-tests.yml", _TOP_CONCURRENCY_RE),
            ("fleet-tests.yml", _TOP_CONCURRENCY_RE),
        ):
            text = self.workflow(name)
            match = block.search(text)
            self.assertIsNotNone(match)
            start, end = match.span("cancel")
            for literal, finding in (
                ("true", "a push cancels a running suite"),
                ("false", "a pull request head does not cancel its running suite"),
            ):
                with self.subTest(workflow=name, literal=literal):
                    mutated = text[:start] + literal + text[end:]
                    self.assertEqual(policy_errors(name, mutated), [finding])

    def test_cancel_comment_mutations_fail(self):
        text = self.workflow("fleet-tests.yml")
        comment = _TOP_COMMENT_RE.search(text)
        self.assertIsNotNone(comment)
        start, end = comment.span("comment")
        for replacement, finding in (
            ("", "not explained in a comment"),
            ("# See #1234.\n", "names an issue or pull request"),
        ):
            mutated = text[:start] + replacement + text[end:]
            self.assertIn(finding, "\n".join(policy_errors("fleet-tests.yml", mutated)))

    def test_label_grader_uses_pull_request_events(self):
        text = self.workflow("baseline-edits-label.yml")
        self.assertRegex(text, r"(?m)^  pull_request:\n    types: \[labeled, unlabeled\]$")
        self.assertNotRegex(text, r"(?m)^  issues:")


if __name__ == "__main__":
    unittest.main()
