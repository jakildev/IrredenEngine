"""Tests for fleet_owed_workflows: which long workflows a head owes, and which it paid.

  - The committed workflow files: each long workflow's `pull_request` trigger
    starts for a pull request aimed at master and no other, the deferred set is
    exactly those three, and a fixture fourth workflow joins it by its trigger
    alone. Mutation control: the filter deleted from one file names that file.
  - Owed rows over the committed `paths:` lists, by base and changed files.
  - Every input the module cannot answer from is an OwedError.
  - What pays: the newest `pull_request` run on the head, and only a success.

The path matcher's own table is test_workflow_markdown_paths.py's.

stdlib-only; reads the committed workflow files and nothing else.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts" / "fleet"))

import fleet_checks_aggregate as agg  # noqa: E402
import fleet_gate_reader  # noqa: E402
import fleet_owed_workflows as subject  # noqa: E402

ENGINE = ".github/workflows/engine-tests.yml"
PERF = ".github/workflows/perf-gate.yml"
RENDER = ".github/workflows/render-harness-tests.yml"
LONG = {ENGINE: "Engine Tests", PERF: "Perf Gate", RENDER: "Render Harness Tests"}
FILTER = "  pull_request:\n    branches: [master]\n"
FOURTH = ("name: Fourth\non:\n  push:\n    branches: [master]\n  pull_request:\n"
          "    branches: [master]\n    paths:\n      - 'fixture/**'\n      - '!**/*.md'\n")
OLD, NEW = 10, 20


def committed():
    return agg.workflow_texts(ROOT)


def wrong_triggers(texts):
    """The long workflows whose triggers are not: `pull_request` for master and
    no other base, plus `push` and `workflow_dispatch`."""
    wrong = []
    for path in LONG:
        filters = subject.pull_request_filters(texts[path]) or {}
        branches = subject._entries(*filters["branches"]) if "branches" in filters else ()
        if branches != ("master",) or not (
                {"push", "workflow_dispatch"} <= set(subject.workflow_triggers(texts[path]))):
            wrong.append(path)
    return wrong


def deferred_with(filters):
    text = f"name: Fixture\non:\n  pull_request:\n{filters}"
    return subject.deferred_workflows({"fixture.yml": text})


def run(id_, conclusion="success", status="completed", event="pull_request", path=ENGINE):
    return {"id": id_, "path": f"{path}@refs/pull/1/merge", "event": event,
            "status": status, "conclusion": conclusion}


class CommittedTriggers(unittest.TestCase):
    def test_each_long_workflow_starts_only_for_a_pull_request_aimed_at_master(self):
        self.assertEqual(wrong_triggers(committed()), [])

    def test_a_deleted_filter_names_its_file(self):
        for path in LONG:
            texts = committed()
            mutated = texts[path].replace(FILTER, "  pull_request:\n")
            self.assertNotEqual(mutated, texts[path], path)
            self.assertEqual(wrong_triggers({**texts, path: mutated}), [path])

    def test_none_is_an_always_run_gate(self):
        for path in LONG:
            text = committed()[path]
            self.assertFalse(agg.runs_on_every_pr(text), path)
            self.assertFalse(fleet_gate_reader.pr_gate(text), path)


class DeferredSet(unittest.TestCase):
    def test_the_committed_set_is_the_three(self):
        found = subject.deferred_workflows(committed())
        self.assertEqual({path: row.name for path, row in found.items()}, LONG)

    def test_a_fourth_workflow_joins_by_its_trigger(self):
        found = subject.deferred_workflows({**committed(), "fourth.yml": FOURTH})
        self.assertEqual(set(found), {*LONG, "fourth.yml"})
        self.assertEqual(subject.owed(found, "master", ["fixture/a.cpp"], 1),
                         {"fourth.yml": "Fourth"})

    def test_trigger_forms(self):
        for filters, expected in (
                ("    branches: [master]\n", True),
                ("    branches: ['master']\n", True),
                ("    branches: master\n", True),
                ("    branches:\n      - \"master\"\n", True),
                ("    branches: [master, release]\n", False),
                ("    branches: ['master*']\n", False),
                ("    branches: [main]\n", False),
                ("    branches-ignore: [master]\n", False),
                ("    paths: ['a/**']\n", False),
                ("", False)):
            with self.subTest(filters=filters):
                self.assertEqual(bool(deferred_with(filters)), expected)
        flow = "on:\n  pull_request: {branches: [master], paths: ['a/**', b]}\n"
        self.assertEqual(subject.deferred_workflows({"f.yml": flow}),
                         {"f.yml": subject.Deferred("f.yml", ("a/**", "b"))})
        self.assertEqual(subject.deferred_workflows({"f.yml": "on:\n  push:\n"}), {})


class Owed(unittest.TestCase):
    SHADER = "engine/render/src/shaders/fixture.glsl"

    def owed(self, base, *changed):
        return set(subject.owed(subject.deferred_workflows(committed()), base, changed,
                                len(changed)))

    def test_rows(self):
        for base, changed, expected in (
                ("master", ["test/fixture/new.cpp"], {ENGINE}),
                ("master", [self.SHADER], set(LONG)),
                ("master", ["docs/design/a.md", "docs/design/b.md"], set()),
                # Joined so that no tracked file outside the suite is named.
                ("master", ["/".join(("engine/render", "CLAUDE.md"))], set()),
                ("claude/1-parent", [self.SHADER, "test/fixture/new.cpp"], set()),
                ("", [self.SHADER], set())):
            with self.subTest(base=base, changed=changed):
                self.assertEqual(self.owed(base, *changed), expected)

    def test_a_deferred_workflow_with_no_paths_list_is_owed_by_any_change(self):
        found = deferred_with("    branches: [master]\n")
        self.assertEqual(subject.owed(found, "master", ["docs/a.md"], 1),
                         {"fixture.yml": "Fixture"})

    def test_a_repository_that_defers_nothing_owes_nothing(self):
        self.assertEqual(subject.owed({}, "master", [], None), {})


class Errors(unittest.TestCase):
    def test_an_unmodelled_trigger(self):
        master = "    branches: [master]\n"
        for filters in (master + "    paths-ignore: ['docs/**']\n",
                        master + "    types: [opened]\n",
                        master + "    paths:\n",
                        master + "    paths:\n    - 'zero-indent/**'\n",
                        master + "    paths: *shared\n",
                        master + "    paths: [a,\n      b]\n",
                        master + "    paths:\n      - &anchor 'a/**'\n",
                        "    branches: *shared\n",
                        "    branches:\n    - master\n"):
            with self.subTest(filters=filters), self.assertRaisesRegex(
                    subject.OwedError, "fixture.yml"):
                deferred_with(filters)
        with self.assertRaises(subject.OwedError):
            subject.deferred_workflows({"f.yml": "on:\n  pull_request: *shared\n"})

    def test_an_unmodelled_pattern(self):
        for pattern in ("*.jsx?", "a/[bc].cpp", "a+"):
            found = deferred_with(f"    branches: [master]\n    paths:\n      - '{pattern}'\n")
            with self.subTest(pattern=pattern), self.assertRaises(subject.OwedError):
                subject.owed(found, "master", ["a"], 1)

    def test_a_truncated_or_uncounted_file_list(self):
        found = subject.deferred_workflows(committed())
        for count in (2, 0, None):
            with self.subTest(count=count), self.assertRaisesRegex(
                    subject.OwedError, "changed-file count"):
                subject.owed(found, "master", ["docs/a.md"], count)


class Unpaid(unittest.TestCase):
    OWED = {ENGINE: "Engine Tests"}

    def test_readings(self):
        for runs, expected in (
                ([], "no pull_request run"),
                ([run(NEW, path=PERF)], "no pull_request run"),
                ([run(NEW, event="workflow_dispatch")], "no pull_request run"),
                ([run(NEW, event="push")], "no pull_request run"),
                ([run(NEW, None, "queued")], "queued/?"),
                ([run(NEW, None, "in_progress")], "in_progress/?"),
                ([run(NEW, "failure")], "completed/failure"),
                ([run(NEW, "skipped")], "completed/skipped"),
                ([run(NEW, "neutral")], "completed/neutral"),
                ([run(NEW, "cancelled"), run(OLD)], "completed/cancelled"),
                ([run(OLD, "cancelled"), run(NEW)], None),
                ([run(NEW), run(OLD, "failure")], None),
                ([run(NEW, "failure", event="workflow_dispatch"), run(OLD)], None)):
            with self.subTest(runs=runs):
                self.assertEqual(subject.unpaid(self.OWED, runs),
                                 {ENGINE: expected} if expected else {})


if __name__ == "__main__":
    unittest.main()
