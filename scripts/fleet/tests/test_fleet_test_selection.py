"""Tests for fleet_test_selection.py and for `run_all.sh --check-reads`.

  CommittedTree   the real mapping: the answers a change to a real file gets,
                  and every row of suite_reads.txt still names a covered file.
  Rules           each reason for ALL, and each source of a named suite, on a
                  fixture repository. Every rule is paired with the edit that
                  turns it off.
  MergeDiff       the changed files read from a real merge commit.
  ReadCheck       the runner fails a suite that opens an undeclared file, on a
                  full and on a narrowed run.
  AccessTimes     the check refuses a filesystem that does not record reads.
"""
import contextlib
import io
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

FLEET = Path(__file__).resolve().parent.parent
ROOT = FLEET.parent.parent
sys.path.insert(0, str(FLEET))

import fleet_gate_reader  # noqa: E402
import fleet_test_selection as fts  # noqa: E402

BASH = shutil.which("bash") or "bash"

SHELL = "#!/usr/bin/env bash\n"
WORKFLOW = """\
jobs:
  fleet-tests:
    steps:
      - uses: dorny/paths-filter@v4
        with:
          filters: |
            covered:
              - 'scripts/**'
              - 'docs/agents/**'
              - '.claude/rules/**'
              - 'conf/named.txt'
              - 'conf/opened.txt'
              - 'conf/unread.txt'
              - 'conf/helper.txt'
"""
REGISTRY_SUITE = """\
#!/usr/bin/env bash
OUT_OF_TREE_SUBJECTS=(
    'conf/unread.txt'
)
"""
OPENER = """\
#!/usr/bin/env bash
bash "$(dirname "$0")/../../tool.sh"
"""
TOOL = 'cat "$(dirname "$0")/../{}" >/dev/null\n'
READS = """\
# comment
conf/opened.txt     test_opener.sh
docs/agents/**      test_scanner.sh
"""
FILES = {
    ".github/workflows/fleet-tests.yml": WORKFLOW,
    "scripts/fleet/tests/test_fleet_tests_workflow_paths.sh": REGISTRY_SUITE,
    "scripts/fleet/tests/test_fleet_test_subjects.py": "",
    "scripts/fleet/tests/test_named.sh": SHELL + "cat \"$ROOT/conf/named.txt\" 2>&1\nexit 0\n",
    "scripts/fleet/tests/test_opener.sh": OPENER,
    "scripts/fleet/tests/test_scanner.sh": SHELL + "cat ../../../docs/agents/*.md\n",
    "scripts/fleet/tests/test_user.sh": SHELL + "source ./lib_outer.sh\n",
    "scripts/fleet/tests/lib_outer.sh": "source ./lib_inner.sh\n",
    "scripts/fleet/tests/lib_inner.sh": ": conf/helper.txt\n",
    "scripts/fleet/tests/suite_reads.txt": READS,
    "scripts/tool.sh": TOOL.format("conf/opened.txt"),
    "docs/agents/A.md": "a\n",
    "conf/named.txt": "n\n",
    "conf/opened.txt": "o\n",
    "conf/unread.txt": "u\n",
    "conf/helper.txt": "h\n",
    "elsewhere.txt": "e\n",
}


def git(root, *args):
    return subprocess.run(
        ["git", "-C", str(root), "-c", "user.name=T", "-c", "user.email=t@example.invalid", *args],
        check=True, capture_output=True, text=True,
    ).stdout


def commit(root, files=None, message="fixture"):
    for path, text in (files or {}).items():
        target = Path(root) / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text)
    git(root, "add", "-A")
    git(root, "commit", "-q", "--allow-empty", "-m", message)


def picked(*suites):
    return sorted([*suites, *fts.REGISTRY_SUITES])


def changed(*paths, status="M"):
    return [(status, path) for path in paths]


class Fixture(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve() / "repo"
        self.root.mkdir()
        git(self.root, "init", "-q", "-b", "master")
        commit(self.root, FILES)

    def rewrite(self, path, old, new):
        text = (self.root / path).read_text()
        self.assertIn(old, text)
        commit(self.root, {path: text.replace(old, new)})

    def select(self, *changes):
        suites, reason = fts.Selection(self.root).select(list(changes))
        return reason if suites is None else suites

    def pick(self, *paths, status="M"):
        return self.select(*changed(*paths, status=status))


class CommittedTree(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.selection = fts.Selection(ROOT)

    def test_a_fleet_script_reaches_everything(self):
        suites, reason = self.selection.select(changed("scripts/fleet/fleet-claim"))
        self.assertIsNone(suites)
        self.assertIn("scripts/fleet/fleet-claim", reason)

    def test_one_ratchet_file_reaches_the_suites_that_name_it(self):
        suites, reason = self.selection.select(
            changed("cmake/header_using_directive_baseline.cmake"))
        self.assertIsNone(reason)
        self.assertLessEqual(
            {"test_header_checks_standalone.sh", "test_ratchet_baseline_policy.py",
             "test_fleet_ratchet_tighten.py", "test_fleet_tests_workflow_paths.sh"},
            set(suites))
        self.assertLess(len(suites), len(self.selection.suites) // 4)

    def test_a_ratchet_file_beside_a_fleet_script_reaches_everything(self):
        suites, _ = self.selection.select(changed(
            "cmake/header_using_directive_baseline.cmake", "scripts/fleet/fleet-claim"))
        self.assertIsNone(suites)

    def test_a_file_only_the_tool_under_test_opens_reaches_its_suite(self):
        path = "engine/tools/concurrency.toml"
        self.assertNotIn("test_ir_acquire_queue.sh", self.selection.named[path])
        suites, _ = self.selection.select(changed(path))
        self.assertIn("test_ir_acquire_queue.sh", suites)

    def test_every_declared_row_names_a_covered_file(self):
        stale = []
        for entry, suite in self.selection.declared:
            matches = [p for p in self.selection.tracked
                       if fts.subjects.filter_entry_matches(entry, p)]
            if not any(self.selection.covering_entries(p) for p in matches):
                stale.append(f"{entry}  {suite}")
        self.assertEqual(stale, [], "rows that name no covered file")

    def test_the_declared_rows_are_unique(self):
        rows = self.selection.declared
        self.assertEqual(sorted({r for r in rows if rows.count(r) > 1}), [])


class Rules(Fixture):
    def test_every_suite_that_names_the_file(self):
        self.assertEqual(self.pick("conf/named.txt"), picked("test_named.sh"))

    def test_a_helper_stands_for_the_suites_that_reach_it(self):
        self.assertEqual(self.pick("conf/helper.txt"), picked("test_user.sh"))

    def test_a_declared_reader(self):
        self.assertEqual(self.pick("conf/opened.txt"), picked("test_opener.sh"))
        self.rewrite(fts.READS_FILE, "conf/opened.txt     test_opener.sh\n", "")
        self.assertIn("conf/opened.txt has no reader on record", self.pick("conf/opened.txt"))

    def test_a_declared_scanner(self):
        self.assertEqual(self.pick("docs/agents/A.md"), picked("test_scanner.sh"))
        self.rewrite(fts.READS_FILE, "docs/agents/**      test_scanner.sh\n", "")
        self.assertIn("docs/agents/A.md is covered only by a tree", self.pick("docs/agents/A.md"))

    def test_a_covered_file_with_no_row(self):
        self.assertIn("conf/unread.txt has no reader", self.pick("conf/unread.txt"))

    def test_the_run_everything_trees(self):
        for path in ("scripts/fleet/x", ".claude/x", ".codex/x", ".github/workflows/x.yml"):
            with self.subTest(path=path):
                self.assertIn(path, self.pick("conf/named.txt", path))

    def test_added_deleted_and_renamed_files(self):
        for status in ("A", "D", "T"):
            with self.subTest(status=status):
                self.assertIn(f"status {status}", self.pick("conf/named.txt", status=status))
        git(self.root, "mv", "conf/named.txt", "conf/moved.txt")
        diff = git(self.root, "diff", "--cached", "--name-status", "--no-renames")
        self.assertIn("conf/named.txt is not a plain modification",
                      self.select(*fts.listed_changes(diff)))

    def test_a_file_git_reads_itself(self):
        self.rewrite(".github/workflows/fleet-tests.yml", "'conf/named.txt'", "'.gitignore'")
        commit(self.root, {".gitignore": "x\n"})
        self.assertIn("read by git itself", self.pick(".gitignore"))

    def test_an_uncovered_file_is_ignored_but_not_alone(self):
        self.assertEqual(self.pick("conf/named.txt", "elsewhere.txt"),
                         self.pick("conf/named.txt"))
        self.assertIn("no changed file is covered", self.pick("elsewhere.txt"))

    def test_a_bad_row_is_an_error(self):
        for row, finding in (
            ("conf/named.txt  test_ghost.sh", "test_ghost.sh is not a fleet suite"),
            ("conf/named.txt", "expected `<path> <suite>`"),
            ("**  test_named.sh", "would vouch for every file"),
        ):
            with self.subTest(row=row):
                commit(self.root, {fts.READS_FILE: row + "\n"})
                with self.assertRaisesRegex(fts.SetupError, re.escape(finding)):
                    fts.Selection(self.root)

    def test_a_listed_rename_row_is_refused(self):
        with self.assertRaises(fts.SetupError):
            fts.listed_changes("R100\ta\tb\n")


class MergeDiff(Fixture):
    def run_tool(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = fts.main(["select", "--root", str(self.root), *args])
        return status, out.getvalue(), err.getvalue()

    def test_a_merge_commit_gives_its_first_parent_diff(self):
        git(self.root, "checkout", "-q", "-b", "topic")
        commit(self.root, {"conf/named.txt": "changed\n"})
        git(self.root, "checkout", "-q", "master")
        commit(self.root, {"conf/opened.txt": "base moved\n"})
        git(self.root, "merge", "-q", "--no-ff", "-m", "merge", "topic")
        status, out, _ = self.run_tool("--merge", "HEAD")
        self.assertEqual((status, out.split()), (0, picked("test_named.sh")))

    def test_a_rename_in_a_merge_is_a_delete_and_an_add(self):
        git(self.root, "checkout", "-q", "-b", "topic")
        (self.root / "elsewhere").mkdir()
        git(self.root, "mv", "conf/named.txt", "elsewhere/named.txt")
        commit(self.root)
        git(self.root, "checkout", "-q", "master")
        git(self.root, "merge", "-q", "--no-ff", "-m", "merge", "topic")
        self.assertEqual(fts.merge_changes(self.root, "HEAD"),
                         [("D", "conf/named.txt"), ("A", "elsewhere/named.txt")])
        status, out, _ = self.run_tool("--merge", "HEAD")
        self.assertEqual(status, 0)
        self.assertIn("conf/named.txt is not a plain modification", out)

    def test_a_commit_that_is_no_merge_is_an_error(self):
        status, out, err = self.run_tool("--merge", "HEAD")
        self.assertEqual((status, out), (2, ""))
        self.assertIn("a merge commit has two", err)

    def test_a_path_cannot_start_a_line_of_its_own(self):
        listed = self.root.parent / "changes"
        listed.write_text("M\tscripts/fleet/a\rb\n", newline="")
        forged = [("M", "scripts/fleet/a\n::error::b")]
        with mock.patch.object(fts, "listed_changes", return_value=forged):
            status, out, _ = self.run_tool("--changes", str(listed))
        self.assertEqual(status, 0)
        self.assertEqual(out.count("\n"), 1)
        self.assertTrue(out.startswith("ALL: scripts/fleet/a?::error::b"))


class ReadCheck(Fixture):
    def setUp(self):
        super().setUp()
        for name in ("fleet_test_selection.py", "fleet_test_subjects.py", "tests/run_all.sh",
                     "tests/lib_scrub_env.sh"):
            shutil.copy(FLEET / name, self.root / "scripts/fleet" / name)
        commit(self.root)

    def run_suites(self, *args):
        runner = str(self.root / "scripts/fleet/tests/run_all.sh")
        proc = subprocess.run(
            [BASH, runner, "--jobs", "2", "--check-reads", *args],
            capture_output=True, text=True, stdin=subprocess.DEVNULL)
        return proc.returncode, proc.stdout + proc.stderr

    @staticmethod
    def tokens(output):
        title = re.escape(fleet_gate_reader.SUITES_ANNOTATION_TITLE)
        return re.search(rf"^::error title={title}::(.*)$", output, re.M).group(1).split()

    def test_the_declared_tree_passes(self):
        status, out = self.run_suites()
        self.assertEqual(status, 0, out)

    def test_an_undeclared_read_fails_by_name(self):
        self.rewrite(fts.READS_FILE, "conf/opened.txt     test_opener.sh",
                     "conf/opened.txt     test_named.sh")
        status, out = self.run_suites()
        self.assertEqual(status, 1, out)
        self.assertRegex(out, r"(?m)^FAIL  test_opener\.sh \(undeclared read\)")
        self.assertRegex(out, r"(?m)^      \|   conf/opened\.txt  test_opener\.sh$")
        (token,) = self.tokens(out)
        self.assertRegex(token, r"^test_opener\.sh@undeclared-read-\d+$")
        self.assertTrue(fleet_gate_reader.SUITE_TOKEN_RE.fullmatch(token))

    def test_a_narrowed_run_checks_the_suites_it_runs(self):
        # The changed tool gains a read; only its own suite is selected.
        commit(self.root, {
            fts.READS_FILE: READS + "scripts/**  test_opener.sh\n",
            "scripts/tool.sh": TOOL.format("conf/opened.txt") + TOOL.format("conf/named.txt"),
        })
        chosen = self.pick("scripts/tool.sh")
        self.assertIn("test_opener.sh", chosen)
        listed = self.root.parent / "chosen.txt"
        listed.write_text("\n".join(chosen) + "\n")
        status, out = self.run_suites("--suites", str(listed))
        self.assertEqual(status, 1, out)
        self.assertRegex(out, r"(?m)^      \|   conf/named\.txt  test_opener\.sh$")
        self.assertNotIn("test_scanner.sh", out)

    def test_two_different_undeclared_reads_do_not_read_alike(self):
        tokens = []
        for path in ("conf/named.txt", "conf/helper.txt"):
            commit(self.root, {"scripts/tool.sh": TOOL.format(path)})
            tokens += self.tokens(self.run_suites("--only", "opener")[1])
        self.assertEqual(len(set(tokens)), 2, tokens)

    def test_a_suites_own_failure_keeps_its_identity(self):
        failing = OPENER + "cat ../../../conf/nam*.txt >/dev/null\necho '  FAIL: own'\nexit 1\n"
        commit(self.root, {"scripts/fleet/tests/test_opener.sh": failing})
        _, out = self.run_suites("--only", "opener")
        self.assertRegex(out, r"(?m)^FAIL  test_opener\.sh \(exit 1\)")
        self.assertRegex(self.tokens(out)[0], r"^test_opener\.sh@\d+$")
        self.assertRegex(out, r"(?m)^      \|   conf/named\.txt  test_opener\.sh$")

    def test_a_cached_module_does_not_hide_the_second_reader(self):
        importer = ("import sys\nfrom pathlib import Path\n"
                    "sys.path.insert(0, str(Path(__file__).resolve().parents[2]))\n"
                    "from shared import VALUE\nassert VALUE == 42\n")
        # Not empty: NTFS leaves the access time alone when a read returns no bytes.
        commit(self.root, {"scripts/shared.py": "VALUE = 42\n",
                           fts.READS_FILE: READS + "scripts/**  test_opener.sh\n",
                           "scripts/fleet/tests/test_imports_a.py": importer,
                           "scripts/fleet/tests/test_imports_b.py": importer})
        listed = self.root.parent / "serial.txt"
        listed.write_text("test_imports_a.py\ntest_imports_b.py\n")
        commit(self.root, {"scripts/fleet/tests/serial_suites.txt":
                           "test_imports_a.py  same clone\ntest_imports_b.py  same clone\n"})
        status, out = self.run_suites("--suites", str(listed))
        self.assertEqual(status, 1, out)
        for suite in ("test_imports_a.py", "test_imports_b.py"):
            self.assertRegex(out, rf"(?m)^FAIL  {re.escape(suite)} \(undeclared read\)")
            self.assertRegex(out, rf"(?m)^      \|   scripts/shared\.py  {re.escape(suite)}$")


class AccessTimes(Fixture):
    def test_a_filesystem_that_records_no_reads_is_refused(self):
        with mock.patch.object(fts, "moved", return_value=[]):
            with self.assertRaisesRegex(fts.SetupError, "does not record reads"):
                fts.arm(self.root, self.root.parent / "state.json")
        self.assertFalse((self.root.parent / "state.json").exists())

    def test_reads_are_named_once_and_set_back(self):
        state = self.root.parent / "state.json"
        fts.arm(self.root, state)
        self.assertEqual(fts.undeclared_reads(self.root, state, "test_named.sh"), [])
        (self.root / "conf/opened.txt").read_bytes()
        self.assertEqual(fts.undeclared_reads(self.root, state, "test_named.sh"),
                         ["conf/opened.txt"])
        self.assertEqual(fts.undeclared_reads(self.root, state, "test_named.sh"), [])
        (self.root / "conf/opened.txt").read_bytes()
        self.assertEqual(fts.undeclared_reads(self.root, state, "test_opener.sh"), [])


if __name__ == "__main__":
    unittest.main()
