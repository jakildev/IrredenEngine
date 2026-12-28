"""A change of markdown alone does not start Engine Tests or Perf Gate.

Both `paths:` lists admit whole directories, negate every markdown file, then
list again the markdown a build or test step reads. The rows here evaluate the
committed lists the way GitHub documents them: patterns are read in order, the
last one to match a file decides it, and one admitted file starts the workflow.
https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#filter-pattern-cheat-sheet

Editor Build has the same shape, reads no markdown, and starts for editor code
only.

stdlib-only; reads the workflow files and committed creation manifests.
"""

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts" / "fleet"))
sys.path.insert(0, str(ROOT / "scripts"))

from fleet_owed_workflows import admits, pattern_matches, starts  # noqa: E402
from fleet_test_subjects import paths_list  # noqa: E402
from lint_creation_manifests import creation_dirs  # noqa: E402

ENGINE = "engine-tests.yml"
EDITOR = "editor-build.yml"
HEADER = "header-checks.yml"
PERF = "perf-gate.yml"
EVENTS = ("push", "pull_request")
NEGATED = "!**/*.md"
# Joined so that fleet_test_subjects.py does not register the lint: the test
# reads its name but does not execute it.
CREATION_MANIFEST_LINT_COMMAND = "python3 " + "/".join(("scripts", "lint_creation_manifests.py"))
CREATION_MANIFEST_LINT_STEP = (
    "      - name: Creation manifest lint\n"
    f"        run: {CREATION_MANIFEST_LINT_COMMAND}\n"
)

# The tracked markdown a step of each workflow reads, and what reads it.
READ_MARKDOWN = {
    EDITOR: set(),
    ENGINE: {
        # lint_creation_manifests.py: a manifest's `docs` entry must be tracked.
        "creations/editors/font_maker/README.md",
        # The catalog tests resolve this fixture through its manifest.
        "test/catalog/fixtures/root/docs/design/x.md",
    },
    PERF: {
        # test_stage_capture.py parses the documented example command.
        "scripts/perf/README.md",
    },
}


def manifest_docs():
    """The documentation pages the creation manifest lint validates."""
    return {
        path
        for directory in creation_dirs(ROOT)
        for path in json.loads((directory / "creation.json").read_text(encoding="utf-8")).get(
            "docs", []
        )
    }


def claude_md(directory):
    # Joined so that fleet_test_subjects.py does not register the file: only
    # its name is used, and registering it would start the fleet suite on
    # every edit of it.
    return f"{directory}/CLAUDE.md"


EDITORS_GLOB = "creations/editors/**"
# The engine headers only the editors' own build compiles in use. Joined so that
# fleet_test_subjects.py does not register them: only their names are used.
EDITOR_ONLY_HEADERS = ["/".join(("engine", *parts)) for parts in (
    ("prefabs/irreden/render/systems", "system_gizmo_hover.hpp"),
    ("prefabs/irreden/render/systems", "system_widget_render_hints.hpp"),
    ("prefabs/irreden/render", "widget_keycap.hpp"),
    ("render/include/irreden/render", "mask_grid_painter.hpp"),
)]
EDITOR_CODE = [
    "creations/editors/new/main.cpp",
    "creations/editors/new/panels/new_panel.hpp",
    "creations/editors/new/CMakeLists.txt",
]

# (changed files, the workflows they start)
ROWS = [
    ([claude_md("engine/render")], set()),
    ([claude_md("creations/demos")], set()),
    ([claude_md("engine/render"), claude_md("creations/demos"), "docs/design/new.md"], set()),
    (["test/new/fixture.md", "tools/new/README.md", "scripts/perf/new.md"], set()),
    (["engine/render/new.cpp"], {ENGINE, PERF}),
    (["engine/render/new.cpp", claude_md("engine/render")], {ENGINE, PERF}),
    ([claude_md("engine/render"), "engine/render/new.cpp"], {ENGINE, PERF}),
    (["creations/demos/new/main.cpp", claude_md("creations/demos")], {ENGINE}),
    (["scripts/perf/new.py", "scripts/perf/new.md"], {PERF}),
    *(([path], {EDITOR, ENGINE}) for path in EDITOR_CODE),
    *(([path], {EDITOR, ENGINE, PERF}) for path in EDITOR_ONLY_HEADERS),
    (["engine/prefabs/irreden/render/new.hpp"], {ENGINE, PERF}),
    (["creations/editors/new/README.md"], set()),
    ([claude_md("creations/editors/new")], set()),
    (["creations/editors/new/README.md", "creations/editors/new/main.cpp"], {EDITOR, ENGINE}),
    (["docs/design/new.md"], set()),
    (["scripts/fleet/new.py"], set()),
    *(([path], {name}) for name, paths in READ_MARKDOWN.items() for path in sorted(paths)),
]


def workflow_text(name):
    return (ROOT / ".github" / "workflows" / name).read_text(encoding="utf-8")


def event_lists(text):
    return {event: paths_list(text, event) for event in EVENTS}


def wrong_rows(name, text):
    """The rows a workflow file answers wrongly, under either event."""
    return [
        (event, changed)
        for event, patterns in event_lists(text).items()
        for changed, expected in ROWS
        if starts(patterns, changed) != (name in expected)
    ]


class FilterSemantics(unittest.TestCase):
    """The reference's own examples, so that the evaluator is not its own proof."""

    PATTERNS = [
        ("*", "server.rb", True),
        ("*", "docs/file.txt", False),
        ("**", "all/the/files.md", True),
        ("*.js", "js/index.js", False),
        ("**.js", "src/js/app.js", True),
        ("docs/*", "docs/README.md", True),
        ("docs/*", "docs/mona/octocat.txt", False),
        ("docs/**", "docs/mona/octocat.txt", True),
        ("docs/**/*.md", "docs/README.md", True),
        ("docs/**/*.md", "docs/a/markdown/file.md", True),
        ("**/README.md", "README.md", True),
        ("**/README.md", "js/README.md", True),
        ("**/*-post.md", "path/their-post.md", True),
    ]

    def test_patterns(self):
        for pattern, path, expected in self.PATTERNS:
            with self.subTest(pattern=pattern, path=path):
                self.assertEqual(pattern_matches(pattern, path), expected)

    def test_order_decides(self):
        self.assertTrue(admits(["*.md", "!README.md"], "hello.md"))
        self.assertFalse(admits(["*.md", "!README.md"], "README.md"))
        self.assertTrue(admits(["*.md", "!README.md", "README*"], "README.md"))

    def test_an_unmodelled_character_is_an_error(self):
        with self.assertRaises(ValueError):
            pattern_matches("*.jsx?", "page.js")


class CommittedFilters(unittest.TestCase):
    def test_rows(self):
        for name in READ_MARKDOWN:
            text = workflow_text(name)
            for event, patterns in event_lists(text).items():
                self.assertTrue(patterns, f"{name}: no {event} paths list")
            self.assertEqual(wrong_rows(name, text), [], name)

    def test_both_events_carry_one_list(self):
        for name in READ_MARKDOWN:
            lists = event_lists(workflow_text(name))
            self.assertEqual(lists["push"], lists["pull_request"], name)


class HeaderCheckManifestDocs(unittest.TestCase):
    def test_manifest_docs_start_header_checks_under_both_events(self):
        docs = manifest_docs()
        self.assertTrue(docs)
        lists = event_lists(workflow_text(HEADER))
        for event, patterns in lists.items():
            for path in docs:
                with self.subTest(event=event, path=path):
                    self.assertTrue(starts(patterns, [path]))

    def test_header_checks_runs_the_creation_manifest_lint(self):
        self.assertIn(CREATION_MANIFEST_LINT_STEP, workflow_text(HEADER))


class Mutations(unittest.TestCase):
    """Each entry the rows depend on, removed or moved in the file's own text."""

    @staticmethod
    def entry(pattern):
        return f"      - '{pattern}'\n"

    def test_without_the_negated_pattern_the_markdown_rows_fail(self):
        for name, directory in ((EDITOR, "creations/editors/new"),
                                (ENGINE, "engine/render"), (ENGINE, "creations/demos"),
                                (PERF, "engine/render")):
            wrong = wrong_rows(name, workflow_text(name).replace(self.entry(NEGATED), ""))
            for event in EVENTS:
                self.assertIn((event, [claude_md(directory)]), wrong, name)

    def test_an_editor_entry_removed_fails_its_rows(self):
        rows_of = {EDITORS_GLOB: [changed for changed, expected in ROWS
                                  if EDITOR in expected and changed[0] not in EDITOR_ONLY_HEADERS],
                   **{path: [[path]] for path in EDITOR_ONLY_HEADERS}}
        for pattern, rows in rows_of.items():
            with self.subTest(pattern=pattern):
                text = workflow_text(EDITOR).replace(self.entry(pattern), "")
                self.assertEqual(wrong_rows(EDITOR, text),
                                 [(event, changed) for event in EVENTS for changed in rows])

    def test_a_read_file_dropped_or_listed_before_the_negation_fails(self):
        for name, paths in READ_MARKDOWN.items():
            for path in paths:
                dropped = workflow_text(name).replace(self.entry(path), "")
                moved = dropped.replace(
                    self.entry(NEGATED), self.entry(path) + self.entry(NEGATED))
                for label, text in (("dropped", dropped), ("moved", moved)):
                    with self.subTest(path=path, mutation=label):
                        self.assertEqual(wrong_rows(name, text),
                                         [(event, [path]) for event in EVENTS])

    def test_one_list_edited_alone_differs(self):
        for name in READ_MARKDOWN:
            lists = event_lists(workflow_text(name).replace(self.entry(NEGATED), "", 1))
            self.assertNotEqual(lists["push"], lists["pull_request"], name)

    def test_header_manifest_doc_admission_removed_fails(self):
        admitted_by = {
            path: path.split("/", 1)[0] + "/**"
            for path in manifest_docs()
        }
        for path, pattern in admitted_by.items():
            text = workflow_text(HEADER).replace(self.entry(pattern), "")
            for event, patterns in event_lists(text).items():
                with self.subTest(event=event, path=path, pattern=pattern):
                    self.assertFalse(starts(patterns, [path]))

    def test_header_lint_step_removed_is_detected(self):
        text = workflow_text(HEADER)
        self.assertIn(CREATION_MANIFEST_LINT_STEP, text)
        text = text.replace(CREATION_MANIFEST_LINT_STEP, "")
        self.assertNotIn(CREATION_MANIFEST_LINT_STEP, text)


if __name__ == "__main__":
    unittest.main()
