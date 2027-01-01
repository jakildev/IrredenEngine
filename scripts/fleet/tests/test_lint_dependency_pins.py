"""lint_dependency_pins.py: the immutable-pin policy over FetchContent
declarations, the user-override default resolution, the dependency pages'
Version lines, the vendored version header, and the README inventory.

Hermetic: every case writes a throwaway git repository holding synthetic CMake
files, dependency pages and a README, swaps the lint's PAGES / USER_OVERRIDES /
VENDORED tables for ones naming those synthetic dependencies, and runs the lint
with `--root`. `WorkflowPaths` alone reads the real repository, to learn which
files the lint opens there.

A missing subject fails every case rather than exiting 3: the subject is a new
lint, and `fleet-positive-control` against the tree before it must read as
failing, not as a suite that ran nothing."""

import importlib.util
import io
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[2] / "lint_dependency_pins.py"
ROOT = SUBJECT.parents[1]
WORKFLOW = ".github/workflows/dependency-pins.yml"
sys.path.insert(0, str(ROOT / "scripts/fleet"))
from fleet_owed_workflows import admits  # noqa: E402
from fleet_test_subjects import paths_list  # noqa: E402

lint = None
if SUBJECT.is_file():
    _spec = importlib.util.spec_from_file_location("lint_dependency_pins", SUBJECT)
    lint = importlib.util.module_from_spec(_spec)
    _spec.loader.exec_module(lint)

PAGES_DIR = "docs/text/dependencies"
MANIFEST = "cmake/ir_dependency_pins.cmake"

TAG_DECL = """\
include(FetchContent)
FetchContent_Declare(
    dep_tag
    GIT_REPOSITORY https://example.invalid/dep_tag.git
    GIT_TAG v2.4.0
    GIT_SHALLOW TRUE
)
"""
HASH_DECL = (
    "FetchContent_Declare(dep_hash GIT_REPOSITORY https://example.invalid/dep_hash.git"
    " GIT_TAG 0123456789abcdef0123456789abcdef01234567)\n"
)
ARCHIVE_DECL = """\
FetchContent_Declare(
    dep_archive
    URL https://example.invalid/dep_archive/archive/89abcdef0123456789abcdef0123456789abcdef.tar.gz
    URL_HASH SHA256=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
"""
JIT_RESOLVE = """\
set(DEP_JIT_REF "" CACHE STRING "commit, branch or tag to build instead of the pin")
set(_dep_jit_tag fedcba9876543210fedcba9876543210fedcba98)
if(NOT DEP_JIT_REF STREQUAL "")
    set(_dep_jit_tag "${DEP_JIT_REF}")
endif()
"""
JIT_DECL = """\
include("${CMAKE_CURRENT_LIST_DIR}/resolve_ref.cmake")
FetchContent_Declare(
    dep_jit_src
    GIT_REPOSITORY https://example.invalid/dep_jit.git
    GIT_TAG        ${_dep_jit_tag}
)
"""
SCHED_DECL = """\
set(DEP_SCHED_REF "" CACHE STRING "branch or tag to clone instead of the pinned archive")
if(DEP_SCHED_REF)
    FetchContent_Declare(
        dep_sched_src
        GIT_REPOSITORY https://example.invalid/dep_sched.git
        GIT_TAG        ${DEP_SCHED_REF}
        GIT_SHALLOW    TRUE
    )
else()
    FetchContent_Declare(
        dep_sched_src
        URL      https://example.invalid/dep_sched/archive/13579bdf13579bdf13579bdf13579bdf13579bdf.tar.gz
        URL_HASH SHA256=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
    )
endif()
"""
VENDORED_HEADER = """\
#define VENDORED_VERSION_MAJOR 3
#define VENDORED_VERSION_MINOR 1
#define VENDORED_VERSION_PATCH 4
"""

# name -> (CMake files, page, Version text, registered override variable)
FIXTURE_DEPS = {
    "dep_tag": ({"lib/tag/CMakeLists.txt": TAG_DECL}, "dep_tag.md", "2.4.0", None),
    "dep_hash": ({"lib/hash/CMakeLists.txt": HASH_DECL}, "dep_hash.md", "commit `0123456`", None),
    "dep_archive": (
        {"cmake/fetch_archive.cmake": ARCHIVE_DECL},
        "dep_archive.md",
        "v1.0 (SHA `89abcdef01`)",
        None,
    ),
    "dep_jit_src": (
        {"lib/jit/CMakeLists.txt": JIT_DECL, "lib/jit/resolve_ref.cmake": JIT_RESOLVE},
        "dep_jit.md",
        "commit `fedcba9` (upstream `v2.1`)",
        "_dep_jit_tag",
    ),
    "dep_sched_src": (
        {"lib/sched/CMakeLists.txt": SCHED_DECL},
        "dep_sched.md",
        "v1.12 (SHA `13579bd`)",
        "DEP_SCHED_REF",
    ),
}
DEP_MANIFEST_ROWS = {
    "dep_tag": {
        "IR_PIN_DEP_TAG_REPOSITORY": "https://example.invalid/dep_tag.git",
        "IR_PIN_DEP_TAG_TAG": "v2.4.0",
    },
    "dep_hash": {
        "IR_PIN_DEP_HASH_REPOSITORY": "https://example.invalid/dep_hash.git",
        "IR_PIN_DEP_HASH_TAG": "0123456789abcdef0123456789abcdef01234567",
    },
    "dep_archive": {
        "IR_PIN_DEP_ARCHIVE_URL": (
            "https://example.invalid/dep_archive/archive/"
            "89abcdef0123456789abcdef0123456789abcdef.tar.gz"
        ),
        "IR_PIN_DEP_ARCHIVE_URL_HASH": (
            "SHA256=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        ),
    },
    "dep_jit_src": {
        "IR_PIN_DEP_JIT_REPOSITORY": "https://example.invalid/dep_jit.git",
        "IR_PIN_DEP_JIT_TAG": "fedcba9876543210fedcba9876543210fedcba98",
    },
    "dep_sched_src": {
        "IR_PIN_DEP_SCHED_REPOSITORY": "https://example.invalid/dep_sched.git",
        "IR_PIN_DEP_SCHED_URL": (
            "https://example.invalid/dep_sched/archive/"
            "13579bdf13579bdf13579bdf13579bdf13579bdf.tar.gz"
        ),
        "IR_PIN_DEP_SCHED_URL_HASH": (
            "SHA256=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
        ),
    },
}
VENDORED_ROWS = {
    "IR_VENDORED_FIXTURE_SOURCE": "https://example.invalid/vendored",
    "IR_VENDORED_FIXTURE_VERSION": "3.1.4",
}
VENDORED_FIXTURE = {
    "FIXTURE": ("vendored.md", "third_party/vendored/version.hpp", "VENDORED_VERSION")
}


def manifestize(text, rows):
    for variable, value in sorted(rows.items(), key=lambda item: len(item[1]), reverse=True):
        text = text.replace(value, "${" + variable + "}")
    return text


def page_text(version):
    return f"## Irreden Engine: fixture\n\n-   **Version:** {version}\n-   **License:** MIT\n"


def readme_text(pages):
    rows = "".join(
        f"| [{p}](https://example.invalid) | IRX | d | [Details](/{PAGES_DIR}/{p}) |\n"
        for p in pages
    )
    return f"# Fixture\n\n| Name | Module | Usage | Details |\n| - | - | - | - |\n{rows}"


class LintCase(unittest.TestCase):
    def setUp(self):
        if lint is None:
            self.fail(f"subject {SUBJECT} is absent")
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def stage(self):
        subprocess.run(["git", "-C", str(self.root), "add", "-A"], check=True)

    def build(
        self, deps, *, cmake=None, versions=None, readme_pages=None, vendored=False, git=True
    ):
        """Write a tree holding `deps`; `cmake` and `versions` replace single files after."""
        pages = {}
        manifest_rows = {}
        for name in deps:
            manifest_rows.update(DEP_MANIFEST_ROWS[name])
            files, page, version, _ = FIXTURE_DEPS[name]
            for rel, text in files.items():
                self.write(rel, manifestize(text, DEP_MANIFEST_ROWS[name]))
            pages[page] = version
        if vendored:
            self.write("third_party/vendored/version.hpp", VENDORED_HEADER)
            pages["vendored.md"] = "3.1.4"
            manifest_rows.update(VENDORED_ROWS)
        self.write(
            MANIFEST,
            "".join(f"set({name} {value})\n" for name, value in sorted(manifest_rows.items())),
        )
        pages.update(versions or {})
        for page, version in pages.items():
            self.write(
                f"{PAGES_DIR}/{page}", version if version.startswith("##") else page_text(version)
            )
        self.write(f"{PAGES_DIR}/template.md", page_text(""))
        self.write(
            "README.md", readme_text(sorted(pages) if readme_pages is None else readme_pages)
        )
        for rel, text in (cmake or {}).items():
            self.write(rel, text)
        if git:
            subprocess.run(["git", "-C", str(self.root), "init", "-q"], check=True)
            self.stage()
        self.page_map = {name: FIXTURE_DEPS[name][1] for name in deps}
        self.overrides = {name: FIXTURE_DEPS[name][3] for name in deps if FIXTURE_DEPS[name][3]}
        self.vendored = dict(VENDORED_FIXTURE) if vendored else {}

    def run_lint(self, *, page_map=None):
        out, err = io.StringIO(), io.StringIO()
        with (
            patch.dict(lint.PAGES, self.page_map if page_map is None else page_map, clear=True),
            patch.dict(lint.USER_OVERRIDES, self.overrides, clear=True),
            patch.dict(lint.VENDORED, self.vendored, clear=True),
            redirect_stdout(out),
            redirect_stderr(err),
        ):
            rc = lint.main(["--root", str(self.root)])
        return rc, out.getvalue(), err.getvalue()

    def assert_clean(self):
        rc, out, err = self.run_lint()
        self.assertEqual(rc, 0, err)
        self.assertEqual(err, "")
        self.assertIn(": OK", out)
        return out

    def assert_finding(self, *needles, page_map=None):
        rc, out, err = self.run_lint(page_map=page_map)
        self.assertEqual(rc, 1, f"expected a finding; stdout={out!r}")
        self.assertIn(": FAIL", out)
        for needle in needles:
            self.assertIn(needle, err)
        return err


class PassingControls(LintCase):
    def test_pass_release_tag(self):
        self.build(["dep_tag"])
        self.assert_clean()

    def test_pass_full_commit_hash_on_a_same_line_declaration(self):
        self.build(["dep_hash"])
        self.assert_clean()

    def test_pass_hash_checked_commit_archive(self):
        self.build(["dep_archive"])
        self.assert_clean()

    def test_pass_luajit_shape_override_with_literal_set_default(self):
        self.build(["dep_jit_src"])
        self.assert_clean()

    def test_pass_enkits_shape_override_with_sibling_archive_default(self):
        self.build(["dep_sched_src"])
        self.assert_clean()

    def test_pass_vendored_header_version(self):
        self.build(["dep_tag"], vendored=True)
        self.assert_clean()

    def test_pass_whole_tree_reports_its_coverage(self):
        self.build(list(FIXTURE_DEPS), vendored=True)
        out = self.assert_clean()
        self.assertIn("6 declaration(s) of 5 pinned dependency(ies) in 5 file(s), 6 page(s)", out)

    def test_pass_commented_out_moving_declaration_is_ignored(self):
        self.build(["dep_tag"])
        path = self.root / "lib/tag/CMakeLists.txt"
        path.write_text(
            path.read_text(encoding="utf-8")
            + "# FetchContent_Declare(dep_tag GIT_REPOSITORY x GIT_TAG master)\n",
            encoding="utf-8",
        )
        self.stage()
        self.assert_clean()

    def test_pass_template_page_needs_no_readme_row(self):
        self.build(["dep_tag"])
        self.assertTrue((self.root / PAGES_DIR / "template.md").is_file())
        self.assert_clean()


class PinPolicy(LintCase):
    def test_manifest_reassignment_scan_ignores_manifest_and_comments(self):
        problems = []
        lint.check_manifest_reassignments(
            {
                MANIFEST: "set(IR_PIN_DEP_TAG_TAG v2.4.0)\n",
                "lib/tag/CMakeLists.txt": (
                    "# unset(IR_PIN_DEP_TAG_TAG)\nset(OTHER_TAG ${IR_PIN_DEP_TAG_TAG})\n"
                ),
            },
            problems,
        )
        self.assertEqual(problems, [])

    def test_fail_moving_git_tag(self):
        for branch in ("master", "main", "HEAD"):
            with self.subTest(branch=branch):
                self.build(
                    ["dep_tag"],
                    cmake={"lib/tag/CMakeLists.txt": TAG_DECL.replace("v2.4.0", branch)},
                )
                err = self.assert_finding(
                    "lib/tag/CMakeLists.txt:2", "dep_tag", f"GIT_TAG '{branch}' is a branch"
                )
                self.assertNotIn("no FetchContent_Declare fetches", err)

    def test_fail_missing_git_tag(self):
        self.build(
            ["dep_tag"],
            cmake={"lib/tag/CMakeLists.txt": TAG_DECL.replace("    GIT_TAG v2.4.0\n", "")},
        )
        self.assert_finding("lib/tag/CMakeLists.txt:2", "dep_tag", "no GIT_TAG")

    def test_fail_update_disconnected(self):
        self.build(
            ["dep_tag"],
            cmake={
                "lib/tag/CMakeLists.txt": TAG_DECL.replace(
                    "GIT_SHALLOW TRUE", "GIT_SHALLOW TRUE\n    UPDATE_DISCONNECTED TRUE"
                ),
            },
        )
        self.assert_finding("lib/tag/CMakeLists.txt:2", "dep_tag", "UPDATE_DISCONNECTED")

    def test_fail_update_disconnected_on_an_override_declaration(self):
        self.build(
            ["dep_sched_src"],
            cmake={
                "lib/sched/CMakeLists.txt": SCHED_DECL.replace(
                    "GIT_SHALLOW    TRUE", "UPDATE_DISCONNECTED TRUE"
                ),
            },
        )
        self.assert_finding("lib/sched/CMakeLists.txt:3", "dep_sched_src", "UPDATE_DISCONNECTED")

    def test_fail_archive_without_url_hash(self):
        self.build(
            ["dep_archive"],
            cmake={
                "cmake/fetch_archive.cmake": "\n".join(
                    line for line in ARCHIVE_DECL.splitlines() if "URL_HASH" not in line
                )
                + "\n",
            },
        )
        self.assert_finding("cmake/fetch_archive.cmake:1", "dep_archive", "no URL_HASH")

    def test_fail_archive_of_a_moving_ref(self):
        self.build(
            ["dep_archive"],
            cmake={
                "cmake/fetch_archive.cmake": ARCHIVE_DECL.replace(
                    "89abcdef0123456789abcdef0123456789abcdef", "master"
                ),
            },
        )
        self.assert_finding("cmake/fetch_archive.cmake:1", "dep_archive", "moving ref 'master'")

    def test_fail_abbreviated_hash(self):
        self.build(
            ["dep_hash"],
            cmake={
                "lib/hash/CMakeLists.txt": HASH_DECL.replace(
                    "0123456789abcdef0123456789abcdef01234567", "0123456789ab"
                )
            },
        )
        self.assert_finding("lib/hash/CMakeLists.txt:1", "dep_hash", "abbreviated hash")

    def test_fail_commit_hash_with_git_shallow(self):
        self.build(
            ["dep_hash"],
            cmake={"lib/hash/CMakeLists.txt": HASH_DECL.replace(")", " GIT_SHALLOW TRUE)")},
        )
        self.assert_finding("lib/hash/CMakeLists.txt:1", "dep_hash", "GIT_SHALLOW")

    def test_fail_unregistered_variable_tag(self):
        self.build(
            ["dep_tag"], cmake={"lib/tag/CMakeLists.txt": TAG_DECL.replace("v2.4.0", "${SOME_REF}")}
        )
        self.assert_finding(
            "lib/tag/CMakeLists.txt:2", "dep_tag", "${SOME_REF}", "not its registered user override"
        )

    def test_fail_variable_missing_from_manifest(self):
        self.build(["dep_tag"])
        path = self.root / "lib/tag/CMakeLists.txt"
        path.write_text(path.read_text().replace("IR_PIN_DEP_TAG_TAG", "IR_PIN_DEP_TAG_TYPO"))
        self.stage()
        self.assert_finding("${IR_PIN_DEP_TAG_TYPO}", "does not set")

    def test_fail_literal_pin_outside_manifest(self):
        self.build(["dep_tag"])
        path = self.root / "lib/tag/CMakeLists.txt"
        path.write_text(
            path.read_text().replace("${IR_PIN_DEP_TAG_TAG}", "v2.4.0"), encoding="utf-8"
        )
        self.stage()
        self.assert_finding("lib/tag/CMakeLists.txt:5", "GIT_TAG must be a whole ${VAR}")

    def test_fail_literal_override_default_outside_manifest(self):
        self.build(["dep_jit_src"])
        path = self.root / "lib/jit/resolve_ref.cmake"
        path.write_text(
            path.read_text().replace(
                "${IR_PIN_DEP_JIT_TAG}", "fedcba9876543210fedcba9876543210fedcba98"
            ),
            encoding="utf-8",
        )
        self.stage()
        self.assert_finding(
            "lib/jit/resolve_ref.cmake (set _dep_jit_tag)",
            "literal override default must live in",
        )

    def test_fail_manifest_variable_reassignment(self):
        cases = {
            "set": "set(IR_PIN_DEP_TAG_TAG master)",
            "cache": 'set(IR_PIN_DEP_TAG_TAG master CACHE STRING "override")',
            "parent_scope": "set(IR_PIN_DEP_TAG_TAG master PARENT_SCOPE)",
            "unset": "unset(IR_PIN_DEP_TAG_TAG)",
            "unset_cache": "unset(IR_PIN_DEP_TAG_TAG CACHE)",
        }
        for name, assignment in cases.items():
            with self.subTest(name=name):
                self.build(["dep_tag"])
                path = self.root / "lib/tag/CMakeLists.txt"
                path.write_text(path.read_text() + assignment + "\n", encoding="utf-8")
                self.stage()
                self.assert_finding(
                    "IR_PIN_DEP_TAG_TAG", "manifest variables cannot be reassigned outside"
                )

    def test_fail_every_pin_field_value_with_its_own_line(self):
        self.build(["dep_archive"])
        path = self.root / "cmake/fetch_archive.cmake"
        path.write_text(
            path.read_text().replace(
                "    URL ${IR_PIN_DEP_ARCHIVE_URL}\n",
                "    URL ${IR_PIN_DEP_ARCHIVE_URL}\n    https://example.invalid/mirror.tar.gz\n",
            ),
            encoding="utf-8",
        )
        self.stage()
        self.assert_finding("cmake/fetch_archive.cmake:4", "URL must be a whole ${VAR}")

    def test_fail_unread_manifest_pin(self):
        self.build(["dep_tag"])
        with (self.root / MANIFEST).open("a", encoding="utf-8") as manifest:
            manifest.write("set(IR_PIN_UNUSED v9.9.9)\n")
        self.stage()
        self.assert_finding("IR_PIN_UNUSED", "not read by a declaration")

    def test_fail_non_data_manifest_line(self):
        self.build(["dep_tag"])
        with (self.root / MANIFEST).open("a", encoding="utf-8") as manifest:
            manifest.write("if(WIN32)\n")
        self.stage()
        self.assert_finding(MANIFEST, "expected one literal set() or a comment")

    def test_fail_override_whose_literal_default_moves(self):
        self.build(
            ["dep_jit_src"],
            cmake={
                "lib/jit/resolve_ref.cmake": JIT_RESOLVE.replace(
                    "fedcba9876543210fedcba9876543210fedcba98", "master"
                ),
            },
        )
        self.assert_finding(
            "lib/jit/resolve_ref.cmake (set _dep_jit_tag)",
            "dep_jit_src",
            "GIT_TAG 'master' is a branch",
        )

    def test_fail_override_with_no_checked_in_default(self):
        self.build(
            ["dep_sched_src"],
            cmake={
                "lib/sched/CMakeLists.txt": SCHED_DECL.split("else()")[0] + "endif()\n",
            },
        )
        self.assert_finding(
            "lib/sched/CMakeLists.txt:3", "dep_sched_src", "no checked-in default pin"
        )

    def test_fail_declarations_disagree_on_the_pin(self):
        self.build(["dep_tag"], cmake={"lib/tag/extra.cmake": TAG_DECL.replace("v2.4.0", "v2.5.0")})
        self.assert_finding("dep_tag", "declarations disagree", "v2.4.0", "v2.5.0")


class Documentation(LintCase):
    def test_fail_unmapped_declaration(self):
        self.build(["dep_tag", "dep_hash"])
        self.assert_finding(
            "lib/hash/CMakeLists.txt:1",
            "dep_hash",
            "no page mapping",
            page_map={"dep_tag": "dep_tag.md"},
        )

    def test_fail_missing_page(self):
        self.build(["dep_tag"])
        (self.root / PAGES_DIR / "dep_tag.md").unlink()
        self.write("README.md", readme_text([]))
        self.assert_finding(f"{PAGES_DIR}/dep_tag.md: page is missing")

    def test_fail_stale_page_mapping(self):
        self.build(["dep_tag"])
        self.assert_finding(
            "'dep_gone'",
            "no FetchContent_Declare",
            page_map={"dep_tag": "dep_tag.md", "dep_gone": "dep_tag.md"},
        )

    def test_fail_version_mismatch_on_a_tag(self):
        self.build(["dep_tag"], versions={"dep_tag.md": "2.3.0"})
        self.assert_finding(
            f"{PAGES_DIR}/dep_tag.md", "Version '2.3.0'", "v2.4.0", "lib/tag/CMakeLists.txt:2"
        )

    def test_fail_moving_branch_named_as_the_version(self):
        self.build(["dep_archive"], versions={"dep_archive.md": "master"})
        self.assert_finding(f"{PAGES_DIR}/dep_archive.md", "Version 'master'", "dep_archive")

    def test_fail_version_names_a_different_commit(self):
        self.build(["dep_hash"], versions={"dep_hash.md": "commit `1234567`"})
        self.assert_finding(f"{PAGES_DIR}/dep_hash.md", "dep_hash")

    def test_fail_commit_prefix_shorter_than_seven(self):
        self.build(["dep_hash"], versions={"dep_hash.md": "commit `012345`"})
        self.assert_finding(f"{PAGES_DIR}/dep_hash.md", "dep_hash")

    def test_fail_override_default_mismatch_names_the_set_site(self):
        self.build(["dep_jit_src"], versions={"dep_jit.md": "commit `fedcba0`"})
        self.assert_finding(
            f"{PAGES_DIR}/dep_jit.md", "lib/jit/resolve_ref.cmake (set _dep_jit_tag)"
        )

    def test_fail_missing_and_duplicate_version_lines(self):
        for body in ("## no version\n", page_text("2.4.0") + "-   **Version:** 2.4.0\n"):
            with self.subTest(body=body):
                self.build(["dep_tag"], versions={"dep_tag.md": body})
                self.assert_finding(f"{PAGES_DIR}/dep_tag.md: expected one **Version:** line")

    def test_fail_vendored_version_mismatch(self):
        self.build(["dep_tag"], vendored=True, versions={"vendored.md": "3.1.3"})
        self.assert_finding(f"{PAGES_DIR}/vendored.md", "3.1.4", "IR_VENDORED_FIXTURE_VERSION")

    def test_fail_missing_readme_link(self):
        self.build(["dep_tag", "dep_hash"], readme_pages=["dep_tag.md"])
        self.assert_finding("README.md: expected one link", f"{PAGES_DIR}/dep_hash.md, found 0")

    def test_fail_duplicate_readme_link(self):
        self.build(["dep_tag"], readme_pages=["dep_tag.md", "dep_tag.md"])
        self.assert_finding(f"{PAGES_DIR}/dep_tag.md, found 2")

    def test_fail_readme_link_to_a_page_that_does_not_exist(self):
        self.build(["dep_tag"], readme_pages=["dep_tag.md", "dep_old.md"])
        self.assert_finding("README.md: links", "dep_old.md")


class Setup(LintCase):
    def test_pass_untracked_cmake_draft_is_not_linted(self):
        self.build(["dep_tag"])
        self.write(
            "drafts/CMakeLists.txt",
            "FetchContent_Declare(\n  draft\n  GIT_REPOSITORY https://example.com/d.git\n"
            "  GIT_TAG master\n)\n",
        )
        self.write("cmake/draft.cmake", "FetchContent_Declare(draft2 GIT_TAG main)\n")
        out = self.assert_clean()
        self.assertIn("1 declaration(s)", out)

    def test_not_a_git_checkout_is_a_setup_error(self):
        self.build(["dep_tag"], git=False)
        rc, _, err = self.run_lint()
        self.assertEqual(rc, 2)
        self.assertIn("no tracked CMake files", err)

    def test_no_declarations_is_a_setup_error(self):
        self.build([])
        self.write("CMakeLists.txt", "project(x)\n")
        self.stage()
        rc, _, err = self.run_lint()
        self.assertEqual(rc, 2)
        self.assertIn("no FetchContent_Declare", err)


class WorkflowPaths(unittest.TestCase):
    """dependency-pins.yml starts on a change to any file the lint reads."""

    # CMake files that do not exist: at the root, nested, and in no known tree.
    NEW_CMAKE = ("CMakeLists.txt", "new.cmake", "new/deep/CMakeLists.txt", "new/deep/new.cmake")

    @staticmethod
    def files_read():
        """The repo-relative path of every file the lint opens in this tree."""
        opened, read_text = set(), Path.read_text

        def recording(path, *args, **kwargs):
            opened.add(path.resolve().relative_to(ROOT).as_posix())
            return read_text(path, *args, **kwargs)

        with patch.object(Path, "read_text", recording), redirect_stdout(io.StringIO()):
            if lint.main(["--root", str(ROOT)]) != 0:
                raise AssertionError("the committed tree does not pass the lint")
        return opened

    def unadmitted(self, text):
        wanted = sorted({*self.files_read(), *self.NEW_CMAKE, WORKFLOW,
                         SUBJECT.relative_to(ROOT).as_posix(),
                         Path(__file__).resolve().relative_to(ROOT).as_posix()})
        return {event: [path for path in wanted if not admits(paths_list(text, event), path)]
                for event in ("push", "pull_request")}

    def test_both_lists_admit_every_file_the_lint_reads(self):
        read = self.files_read()
        for path in ("README.md", MANIFEST, f"{PAGES_DIR}/fmt.md", lint.VENDORED["METAL_CPP"][1]):
            self.assertIn(path, read)
        self.assertEqual(self.unadmitted((ROOT / WORKFLOW).read_text(encoding="utf-8")),
                         {"push": [], "pull_request": []})

    def test_control_a_list_without_the_cmake_pattern_is_reported(self):
        text = (ROOT / WORKFLOW).read_text(encoding="utf-8")
        entry = "      - '**.cmake'\n"
        self.assertEqual(text.count(entry), 2)
        for event, paths in self.unadmitted(text.replace(entry, "")).items():
            with self.subTest(event=event):
                self.assertIn(MANIFEST, paths)
                self.assertIn("new/deep/new.cmake", paths)


if __name__ == "__main__":
    unittest.main(verbosity=2)
