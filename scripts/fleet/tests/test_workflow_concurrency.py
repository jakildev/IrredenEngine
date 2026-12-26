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
FLEET_TESTS = "fleet-tests"
SERIAL = "serial"
SERIAL_JOB = "serial-job"

POLICY = {
    "all-checks.yml": ALL_CHECKS,
    "auto-rereview.yml": NO_GROUP,
    "baseline-edits.yml": SERIAL,
    "baseline-edits-label.yml": SERIAL_JOB,
    "comment-refs.yml": PR_REPLACE,
    "creation-pipelines.yml": PR_REPLACE,
    "creation-size.yml": PR_REPLACE,
    "cpp-portability.yml": PR_REPLACE,
    "demo-presentation.yml": PR_REPLACE,
    "dependency-pins.yml": BRANCH_REPLACE,
    "duplicate-functions.yml": PR_REPLACE,
    "engine-tests.yml": BRANCH_REPLACE,
    "fleet-tests.yml": FLEET_TESTS,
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
_FLEET_JOB_RE = re.compile(
    r"^  fleet-tests:\n"
    r"    needs: changes\n"
    r"    if: needs\.changes\.outputs\.covered == 'true'\n"
    r"    concurrency:\n"
    r"      group: (?P<group>.+)\n"
    r"      cancel-in-progress: (?P<cancel>.+)$",
    re.MULTILINE,
)
_FLEET_JOB_COMMENT_RE = re.compile(r"(?P<comment>(?:^  #.*\n)+)^  fleet-tests:$", re.MULTILINE)
_SERIAL_JOB_RE = re.compile(
    r"^  grade:\n"
    r"    if: .+\n"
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

    def value(self, token: str) -> object:
        values = {
            "github.event_name": self.event_name,
            "github.run_id": self.run_id,
            "github.ref": self.ref,
            "github.event.pull_request.number": self.pull_request_number,
            "github.event.workflow_run.head_sha": self.workflow_run_sha,
            "inputs.sha": self.input_sha,
        }
        if token not in values:
            raise ValueError(f"unsupported concurrency token: {token}")
        return values[token]


def _eval_atom(atom: str, context: Context) -> object:
    atom = atom.strip()
    match = re.fullmatch(r"(github\.[A-Za-z0-9_.]+) == '([^']+)'", atom)
    if match:
        return context.value(match.group(1)) == match.group(2)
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
        match = _SERIAL_JOB_RE.search(text)
        if not match:
            return ["expected one admitted-job concurrency block"]
        if match.group("group") != "baseline-edits-grader" or match.group("cancel") != "false":
            errors.append("serial grader must share one non-cancelling group")
        return errors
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
    if mode == ALL_CHECKS:
        same_a = evaluate_group(group, Context("workflow_run", 1, workflow_run_sha="a" * 40))
        same_b = evaluate_group(group, Context("workflow_dispatch", 2, input_sha="a" * 40))
        different = evaluate_group(group, Context("workflow_run", 3, workflow_run_sha="b" * 40))
        if same_a != same_b or same_a == different:
            errors.append("all-checks must replace only requests for the same target SHA")
        return errors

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

    if mode == FLEET_TESTS:
        match = _FLEET_JOB_RE.search(text)
        if not match:
            errors.append("Fleet Tests suite replacement bypasses detector admission")
        else:
            suite_group = match.group("group")
            cancels = {
                label: evaluate_flag(match.group("cancel"), context)
                for label, context in contexts.items()
            }
            if not all(cancels[label] for label in ("pr_a1", "pr_a2", "pr_b")):
                errors.append("a pull request head does not cancel its running suite")
            if any(cancels[label] for label in ("push_a1", "push_a2", "push_b")):
                errors.append("a push cancels a running suite")
            suite_keys = {
                label: evaluate_group(suite_group, context)
                for label, context in contexts.items()
            }
            if suite_keys["pr_a1"] != suite_keys["pr_a2"]:
                errors.append("covered heads of one PR do not share a suite group")
            if suite_keys["push_a1"] != suite_keys["push_a2"]:
                errors.append("covered pushes to master do not share a suite group")
            if suite_keys["manual_1"] == suite_keys["manual_2"]:
                errors.append("manual Fleet Tests suite jobs share a group")
        comment = _FLEET_JOB_COMMENT_RE.search(text)
        if not comment:
            errors.append("Fleet Tests suite cancel rule is not explained in a comment")
        elif re.search(r"#\d+", comment.group("comment")):
            errors.append("Fleet Tests suite comment names an issue or pull request")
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

        fleet_tests = self.workflow("fleet-tests.yml").replace("    concurrency:\n", "", 1)
        self.assertIn(
            "bypasses detector admission",
            "\n".join(policy_errors("fleet-tests.yml", fleet_tests)),
        )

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

    def test_fleet_suite_cancel_arm_mutations_fail(self):
        text = self.workflow("fleet-tests.yml")
        match = _FLEET_JOB_RE.search(text)
        self.assertIsNotNone(match)
        start, end = match.span("cancel")
        for literal, finding in (
            ("true", "a push cancels a running suite"),
            ("false", "a pull request head does not cancel its running suite"),
        ):
            mutated = text[:start] + literal + text[end:]
            self.assertEqual(policy_errors("fleet-tests.yml", mutated), [finding])

    def test_fleet_suite_comment_mutations_fail(self):
        text = self.workflow("fleet-tests.yml")
        comment = _FLEET_JOB_COMMENT_RE.search(text)
        self.assertIsNotNone(comment)
        start, end = comment.span("comment")
        for replacement, finding in (
            ("", "not explained in a comment"),
            ("  # See #1234.\n", "names an issue or pull request"),
        ):
            mutated = text[:start] + replacement + text[end:]
            self.assertIn(finding, "\n".join(policy_errors("fleet-tests.yml", mutated)))

    def test_label_grader_uses_pull_request_events(self):
        text = self.workflow("baseline-edits-label.yml")
        self.assertRegex(text, r"(?m)^  pull_request:\n    types: \[labeled, unlabeled\]$")
        self.assertNotRegex(text, r"(?m)^  issues:")


if __name__ == "__main__":
    unittest.main()
