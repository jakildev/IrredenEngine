"""Exercise the creation argument ratchet against real Git trees."""

import io
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lint_creation_args as lint


class CreationArgsTest(unittest.TestCase):
    ROOT = "creations/demos/args"
    MAIN = f"{ROOT}/main.cpp"
    NEW = 'args.flag("--new", "doc");\n'

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.baseline = self.root / lint.BASELINE.name
        for context in (patch.object(lint, "REPO", self.root),
                        patch.object(lint, "BASELINE", self.baseline),
                        patch.dict(os.environ, {"RATCHET_ALLOW_BASELINE_RAISE": "0"})):
            context.start()
            self.addCleanup(context.stop)
        self.git("init", "-q")

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.root), *args], check=True)

    def add_text(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        self.git("add", rel)

    def commit(self):
        self.git("-c", "user.name=Fixture", "-c", "user.email=test@example.invalid",
                 "commit", "-qm", "base")

    def seed(self, flags):
        self.add_text(self.baseline.name, json.dumps({"flags": flags}))

    def run_main(self, *args):
        output = io.StringIO()
        errors = io.StringIO()
        with redirect_stdout(output), redirect_stderr(errors):
            result = lint.main(list(args))
        return result, output.getvalue(), errors.getvalue()

    def test_entry_growth_is_silent(self):
        self.add_text(self.MAIN, "x\n" * 900)
        self.commit()
        self.add_text(self.MAIN, "x\n" * 1400)
        for mode in ((), ("--against", "HEAD")):
            result, output, errors = self.run_main(*mode)
            self.assertEqual(result, 0, output + errors)
            self.assertNotRegex(output + errors, "warning|lines|budget")

    def test_new_argument_without_parent_baseline(self):
        base = "x\n" * 900
        self.add_text(self.MAIN, base)
        self.commit()
        self.add_text(self.MAIN, base + self.NEW)
        for mode in ((), ("--against", "HEAD")):
            result, output, _ = self.run_main(*mode)
            self.assertEqual(result, 1, output)
            self.assertIn("budget 0", output)
            if mode:
                self.assertIn("new: --new", output)
            with patch.object(lint, "FLAG_DECLARATION", re.compile(r"(?!)")):
                self.assertEqual(self.run_main(*mode)[0], 0)

    def test_stale_high_baseline_cannot_hide_another_occurrence(self):
        self.add_text(self.MAIN, self.NEW)
        self.seed({self.ROOT: 3})
        self.commit()
        self.add_text(self.MAIN, self.NEW * 2)
        result, output, _ = self.run_main("--against", "HEAD")
        self.assertEqual(result, 1)
        self.assertIn("budget 1 at HEAD (+1); new: --new", output)

    def test_owner_raise_and_notice(self):
        self.add_text(self.MAIN, self.NEW)
        self.seed({self.ROOT: 1})
        self.commit()
        self.add_text(self.MAIN, self.NEW * 2)
        self.seed({self.ROOT: 2})
        self.assertEqual(self.run_main("--against", "HEAD")[0], 1)
        with patch.dict(os.environ, {"RATCHET_ALLOW_BASELINE_RAISE": "1"}):
            result, output, _ = self.run_main("--against", "HEAD")
        self.assertEqual(result, 0)
        self.assertIn(f"baseline raised: creation {self.ROOT}: 1 -> 2", output)

    def test_unreadable_ref_fails(self):
        result, output, errors = self.run_main("--against", "missing")
        self.assertEqual(result, 2)
        self.assertIn("cannot measure missing", errors)
        self.assertNotIn("note: ", output)

    def test_launcher_move_and_source_selection(self):
        self.add_text("creations/launcher/main.cpp", self.NEW)
        self.add_text("creations/launcher/ignored.lua", self.NEW)
        self.add_text("elsewhere/main.cpp", self.NEW)
        self.commit()
        self.add_text("creations/launcher/main.cpp", "")
        self.add_text("creations/launcher/src/args.hpp", self.NEW)
        self.assertEqual(lint.scan_tree(), {"creations/launcher": ["--new"]})
        self.assertEqual(self.run_main("--against", "HEAD")[0], 0)

    def test_untracked_source_counts_and_ignored_source_does_not(self):
        self.add_text(self.MAIN, "")
        self.add_text(".gitignore", "creations/private/\n")
        self.commit()
        ignored = self.root / "creations/private/game/main.cpp"
        ignored.parent.mkdir(parents=True)
        ignored.write_text(self.NEW)
        result, output, errors = self.run_main("--against", "HEAD")
        self.assertEqual(result, 0, output + errors)
        self.assertNotIn("private", output)
        (self.root / self.ROOT / "split.cpp").write_text(self.NEW)
        result, output, _ = self.run_main("--against", "HEAD")
        self.assertEqual(result, 1, output)
        self.assertIn("budget 0 at HEAD (+1); new: --new", output)
        self.assertNotIn("private", output)

    def test_only_a_run_unlike_the_hosted_one_says_so(self):
        self.add_text(self.MAIN, "")
        self.commit()
        self.git("switch", "-qc", "ahead")
        self.add_text("unrelated.txt", "x\n")
        self.commit()
        self.git("switch", "-q", "-")
        for mode, reason in (((), "(no --against)"),
                             (("--against", "ahead"), "(HEAD does not contain ahead)")):
            result, output, errors = self.run_main(*mode)
            self.assertEqual(result, 0, output + errors)
            notes = [line for line in output.splitlines() if line.startswith("note: ")]
            self.assertEqual(len(notes), 1, output)
            self.assertIn(reason, notes[0])
            self.assertIn("lint_creation_args.py --against origin/master", notes[0])
        self.assertNotIn("note: ", self.run_main("--against", "HEAD")[1])

    def test_multi_line_and_every_declaration_form_count(self):
        text = (
            '    args.string(\n        "--x", "doc");\n'
            '    args.flag("--a", "doc").integer("--b", 1).number("--c", 1.0);\n'
            '    args.optionalInt("--d", "doc").numbers("--e", 2).enumValue("--f", {});\n'
            '    args.string("not-a-flag", "doc");\n'
        )
        self.add_text(f"{self.ROOT}/main.cpp", text)
        self.seed(flags={self.ROOT: 7})
        self.assertEqual(sorted(lint.scan_tree()[self.ROOT]),
                         ["--a", "--b", "--c", "--d", "--e", "--f", "--x"])
        self.assertEqual(self.run_main()[0], 0)

    def test_stale_notice_distinguishes_empty_from_missing(self):
        self.add_text(self.MAIN, "")
        self.seed({self.ROOT: 1, "creations/demos/gone": 3})
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("notice: baseline flags entry creations/demos/gone is stale", output)
        self.assertNotIn(f"{self.ROOT} is stale", output)

    def test_update_refuses_growth_and_lowers_to_zero(self):
        self.add_text(self.MAIN, self.NEW * 2)
        self.seed({self.ROOT: 1})
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn(f"refused to raise flags baseline: {self.ROOT}: 1 -> 2", errors)
        self.assertEqual(json.loads(self.baseline.read_text()), {"flags": {self.ROOT: 1}})
        self.seed({self.ROOT: 5})
        for source, expected in [(self.NEW * 2, {self.ROOT: 2}), ("", {})]:
            self.add_text(self.MAIN, source)
            self.assertEqual(self.run_main("--update-baseline")[0], 0)
            self.assertEqual(json.loads(self.baseline.read_text()), {"flags": expected})


class ProductionTreeTest(unittest.TestCase):
    """The lint measures the committed tree. Its findings are graded by the
    Creation Args and Ratchet Tree workflows, not here."""

    def assert_measures_the_tree(self):
        self.assertTrue(lint.BASELINE.is_file(), "baseline absent")
        output = io.StringIO()
        # In process, because an uncaught exception in a subprocess also exits 1.
        with redirect_stdout(output), redirect_stderr(output):
            result = lint.main([])
        # Never print the output raw: a finding is an `::error` line, which
        # would annotate a job whose own check does not report it.
        self.assertIn(result, (0, 1), output.getvalue())
        self.assertRegex(output.getvalue(), r"(?m)^flags: creations/")
        self.assertEqual(set(json.loads(lint.BASELINE.read_text())), {"flags"})

    def test_lint_measures_the_committed_tree(self):
        self.assert_measures_the_tree()

    def test_an_empty_or_unreadable_tree_is_caught(self):
        with tempfile.TemporaryDirectory() as tmp:
            with patch.object(lint, "REPO", Path(tmp)):
                with self.assertRaises(subprocess.CalledProcessError):
                    self.assert_measures_the_tree()
                subprocess.run(["git", "init", "-q", tmp], check=True)
                with self.assertRaises(AssertionError):
                    self.assert_measures_the_tree()
            with patch.object(lint, "BASELINE", Path(tmp) / "absent.json"):
                with self.assertRaises(AssertionError):
                    self.assert_measures_the_tree()


if __name__ == "__main__":
    unittest.main(verbosity=2)
