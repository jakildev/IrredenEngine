"""A change of markdown alone does not start Engine Tests or Perf Gate, and
Header Checks starts under docs/ and assets/ only for a file one of its steps
reads.

The first two admit whole directories, negate every markdown file, then list
again the markdown a build or test step reads. The rows here evaluate the
committed lists the way GitHub documents them: patterns are read in order, the
last one to match a file decides it, and one admitted file starts the workflow.
https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#filter-pattern-cheat-sheet

Editor Build has the same shape, reads no markdown, and starts for editor code
only.

stdlib-only; reads the workflow files and committed creation manifests.
"""

import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts" / "fleet"))
sys.path.insert(0, str(ROOT / "scripts"))

import lint_creation_manifests  # noqa: E402
from fleet_owed_workflows import (  # noqa: E402
    admits,
    pattern_matches,
    starts,
    workflow_triggers,
)
from fleet_test_subjects import paths_list, tracked_paths  # noqa: E402
from lint_creation_manifests import (  # noqa: E402
    CMAKE_FILE_PATTERN,
    LEGACY_LINKS_NAME,
    RUN_TARGETS_SCRIPT,
    creation_dirs,
)

ENGINE = "engine-tests.yml"
EDITOR = "editor-build.yml"
HEADER = "header-checks.yml"
PERF = "perf-gate.yml"
CENSUS = ROOT / "cmake" / "run_save_inventory_population_check.cmake"
# The manifest lint rejects this file wherever it is, and none is tracked.
LEGACY_LINKS = {f"{tree}{LEGACY_LINKS_NAME}" for tree in ("", "docs/probe/", "assets/probe/")}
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
    PERF: set(),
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
    (["scripts/perf/README.md"], set()),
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


def manifest_lint_inputs():
    """What the creation manifest lint reads outside the manifests: the files
    their fields name, and one path per constant it finds files with."""
    named = {
        path.relative_to(ROOT).as_posix()
        for directory in creation_dirs(ROOT)
        for path in manifest_files(directory)
    }
    cmake = {path for path in (*tracked_paths(ROOT), "new/CMakeLists.txt", "new/new.cmake")
             if CMAKE_FILE_PATTERN.search(path)}
    lint = Path(lint_creation_manifests.__file__).resolve().relative_to(ROOT).as_posix()
    return named | LEGACY_LINKS | cmake | {RUN_TARGETS_SCRIPT, lint}


def manifest_files(directory):
    manifest = directory / "creation.json"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    rows = [data, *data["targets"]]
    yield manifest
    yield from (ROOT / path for key in ("docs", "shared") for path in data.get(key, []))
    yield from (ROOT / entry["path"] for row in rows for entry in row.get("source", []))
    if "thumbnail" in data:
        yield directory / data["thumbnail"]


def census_extensions():
    """The extensions the save-inventory consumer census searches the tree for."""
    listed = re.search(r"^set\(consumer_source_globs([^)]*)\)", CENSUS.read_text(encoding="utf-8"),
                       re.M)
    return tuple(re.findall(r'"\*(\.\w+)"', listed.group(1)))


def header_gaps(text):
    """`{event: inputs of the manifest lint the event's list does not admit}`."""
    wanted = sorted(manifest_lint_inputs())
    return {event: [path for path in wanted if not starts(patterns, [path])]
            for event, patterns in event_lists(text).items()}


class HeaderCheckInputs(unittest.TestCase):
    def test_every_input_of_the_manifest_lint_starts_header_checks(self):
        self.assertTrue(manifest_docs())
        self.assertLessEqual(manifest_docs(), manifest_lint_inputs())
        self.assertEqual(header_gaps(workflow_text(HEADER)), {event: [] for event in EVENTS})

    def test_docs_and_assets_start_header_checks_only_for_files_a_step_reads(self):
        suffixes = census_extensions()
        self.assertIn(".lua", suffixes)
        read = manifest_lint_inputs()
        files = [path for path in tracked_paths(ROOT) if path.startswith(("docs/", "assets/"))]
        self.assertGreater(len(files), 100)
        for event, patterns in event_lists(workflow_text(HEADER)).items():
            wrong = [path for path in [*files, "docs/new.md", "docs/design/new.md"]
                     if starts(patterns, [path]) != (path.endswith(suffixes) or path in read)]
            self.assertEqual(wrong, [], event)

    def test_header_checks_runs_the_creation_manifest_lint(self):
        self.assertIn(CREATION_MANIFEST_LINT_STEP, workflow_text(HEADER))


class FormatCheckTriggers(unittest.TestCase):
    """format-check.yml reads a pull request's diff and nothing on master."""

    # What the gate formats, then the files that decide its verdict.
    STARTS = (
        *(f"{root}/new/file.{ext}" for root in ("engine", "creations", "test", "tools")
          for ext in ("h", "hpp", "c", "cc", "cxx", "cpp", "inl")),
        ".clang-format", "requirements-dev.txt", "cmake/ir_quality_tools.cmake",
        "cmake/ir_clang_format_pin.cmake", "cmake/run_clang_format_changed.cmake",
        "cmake/run_clang_format_changed_standalone.cmake",
        "scripts/fleet/tests/lib_clang_format_pin.sh",
        "scripts/fleet/tests/test_format_changed_line_scoping.sh",
        "scripts/fleet/tests/test_format_changed_standalone.sh",
        ".github/workflows/format-check.yml",
    )

    def test_only_a_pull_request_or_a_person_starts_it(self):
        text = workflow_text("format-check.yml")
        self.assertEqual(set(workflow_triggers(text)), {"pull_request", "workflow_dispatch"})
        patterns = paths_list(text, "pull_request")
        self.assertEqual([path for path in self.STARTS if not starts(patterns, [path])], [])
        self.assertFalse(starts(patterns, ["docs/new.md", "scripts/new.py"]))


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

    def test_a_header_checks_input_removed_is_reported(self):
        docs = {path for path in manifest_docs() if path.startswith("docs/")}
        self.assertTrue(docs)
        for pattern, lost in (
            *((path, {path}) for path in sorted(docs)),
            (RUN_TARGETS_SCRIPT, {RUN_TARGETS_SCRIPT}),
            (f"**{LEGACY_LINKS_NAME}", LEGACY_LINKS),
        ):
            text = workflow_text(HEADER)
            self.assertEqual(text.count(self.entry(pattern)), len(EVENTS))
            gaps = header_gaps(text.replace(self.entry(pattern), ""))
            for event in EVENTS:
                with self.subTest(event=event, pattern=pattern):
                    self.assertEqual(set(gaps[event]), lost)

    def test_header_lint_step_removed_is_detected(self):
        text = workflow_text(HEADER)
        self.assertIn(CREATION_MANIFEST_LINT_STEP, text)
        text = text.replace(CREATION_MANIFEST_LINT_STEP, "")
        self.assertNotIn(CREATION_MANIFEST_LINT_STEP, text)


if __name__ == "__main__":
    unittest.main()
