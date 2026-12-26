"""Hermetic coverage for the creation source size ratchet."""

import importlib.util
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[1] / "lint_creation_size.py"
sys.path.insert(0, str(SUBJECT.parent))
lint = None
if SUBJECT.is_file():
    SPEC = importlib.util.spec_from_file_location("lint_creation_size", SUBJECT)
    lint = importlib.util.module_from_spec(SPEC)
    SPEC.loader.exec_module(lint)


@unittest.skipIf(lint is None, "lint_creation_size.py subject absent")
class CreationSizeTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.baseline = self.root / "baseline.json"
        self.paths = []
        self.patchers = [
            patch.object(lint, "REPO", self.root),
            patch.object(lint, "BASELINE", self.baseline),
            patch.object(lint, "tracked_files", lambda repo=self.root: list(self.paths)),
        ]
        for patcher in self.patchers:
            patcher.start()

    def tearDown(self):
        for patcher in reversed(self.patchers):
            patcher.stop()
        self.tmp.cleanup()

    def add(self, rel, lines):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("x\n" * lines)
        self.paths.append(rel)

    def add_text(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        if rel not in self.paths:
            self.paths.append(rel)

    def seed(self, files=None, directories=None, flags=None):
        data = {"files": files or {}, "directories": directories or {}}
        if flags is not None:
            data["flags"] = flags
        self.baseline.write_text(json.dumps(data))

    def against(self, base_counts):
        counts = lint.scan_tree()
        baseline = lint.load_baseline()
        current = lint.budgets(counts, baseline)
        base_baseline = {"files": {}, "directories": {}, "flags": base_counts.get("flags", {})}
        output = io.StringIO()
        with patch.object(
            lint, "scan_ref", return_value=(base_counts, current, base_baseline)
        ):
            with redirect_stdout(output):
                result = lint.report_against("base", counts, current, baseline)
        return result, output.getvalue()

    def run_main(self, *args):
        output = io.StringIO()
        errors = io.StringIO()
        with redirect_stdout(output), redirect_stderr(errors):
            result = lint.main(list(args))
        return result, output.getvalue(), errors.getvalue()

    def test_new_1001_line_file_fails(self):
        self.add("creations/demos/new/main.cpp", 1001)
        self.seed()
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("main.cpp: 1001 lines, budget 1000", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {}, "directories": {}},
                {"files": {}, "directories": {}},
                {"files": {}, "directories": {}},
            ),
        ):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )

    def test_baselined_file_growth_and_warning_band(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1210)
        self.seed({rel: 1200}, {root: 1200})
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("::warning", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
            ),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    0,
                )
            self.assertIn("::warning", output.getvalue())

        (self.root / rel).write_text("x\n" * 1211)
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("::error", output)

        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
                {"files": {rel: 1200}, "directories": {root: 1200}},
            ),
        ):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )

    def tight_against(self, base_lines, recorded=None):
        """The one-file tree graded under a tight base that held `base_lines`."""
        rel, root = "creations/demos/tight/main.cpp", "creations/demos/tight"
        files = {} if recorded is None else {rel: recorded}
        directories = {} if recorded is None else {root: recorded}
        self.seed(files, directories)
        counts = lint.scan_tree()
        baseline = lint.load_baseline()
        current = lint.budgets(counts, baseline)
        base = {"files": {rel: base_lines}, "directories": {root: base_lines}}
        output = io.StringIO()
        with patch.object(lint, "scan_ref", return_value=(base, current, baseline)), patch.dict(
            os.environ, {"RATCHET_TIGHT_BASE": "1", "RATCHET_ALLOW_BASELINE_RAISE": "0"}
        ), redirect_stdout(output):
            result = lint.report_against("base", counts, current, baseline)
        return result, output.getvalue()

    def test_tight_base_lets_a_file_grow_up_to_the_cap(self):
        rel = "creations/demos/tight/main.cpp"
        self.add(rel, 1000)
        self.assertEqual(self.tight_against(36)[0], 0)
        (self.root / rel).write_text("x\n" * 1001)
        result, output = self.tight_against(36)
        self.assertEqual(result, 1)
        self.assertIn("main.cpp: 1001 lines, budget 1000 (+1)", output)

    def test_tight_base_refuses_a_climb_back_to_the_recorded_entry(self):
        rel = "creations/demos/tight/main.cpp"
        self.add(rel, 1400)
        result, output = self.tight_against(1100, recorded=1400)
        self.assertEqual(result, 1)
        self.assertIn("::error", output)
        self.assertIn("main.cpp: 1400 lines, budget 1100 (+300)", output)
        (self.root / rel).write_text("x\n" * 1110)
        result, output = self.tight_against(1100, recorded=1400)
        self.assertEqual(result, 0)
        self.assertIn("::warning", output)

    SEAM_ROOT = "creations/demos/seam"
    SEAM_MAIN = f"{SEAM_ROOT}/main.cpp"

    def seam_tree(self, total, main_lines=1100):
        """A guarded creation of `total` lines, recorded at 1200."""
        self.paths.clear()
        self.add(self.SEAM_MAIN, main_lines)
        self.add(f"{self.SEAM_ROOT}/seam.cpp", total - main_lines)
        self.seed({self.SEAM_MAIN: 1100}, {self.SEAM_ROOT: 1200})

    def seam_against(self, base_total, headroom, base_main=1100):
        """Exit code and output under a tight base that held `base_total`."""
        output = io.StringIO()
        with patch.object(lint, "SEAM_HEADROOM", headroom):
            counts = lint.scan_tree()
            baseline = lint.load_baseline()
            current = lint.budgets(counts, baseline)
            base = {
                "files": {self.SEAM_MAIN: base_main},
                "directories": {self.SEAM_ROOT: base_total},
            }
            base_budgets = {
                "files": {self.SEAM_MAIN: 1100},
                "directories": dict(current["directories"]),
            }
            with patch.object(
                lint, "scan_ref", return_value=(base, base_budgets, baseline)
            ), patch.dict(
                os.environ,
                {"RATCHET_TIGHT_BASE": "1", "RATCHET_ALLOW_BASELINE_RAISE": "0"},
            ), redirect_stdout(output):
                result = lint.report_against("base", counts, current, baseline)
        return result, output.getvalue()

    def seam_flat(self, headroom):
        with patch.object(lint, "SEAM_HEADROOM", headroom):
            return self.run_main()

    def test_seam_headroom_admits_recorded_total_plus_one_under_a_tight_base(self):
        self.seam_tree(1201)
        result, output = self.seam_against(1190, {self.SEAM_ROOT: 100})
        self.assertEqual(result, 0, output)
        self.assertNotIn("::", output)
        result, output = self.seam_against(1190, {})
        self.assertEqual(result, 1)
        self.assertIn(f"::error file={self.SEAM_ROOT}", output)
        self.assertIn("1201 lines, budget 1190 (+11)", output)

    def test_seam_headroom_is_spent_across_seams_not_per_seam(self):
        headroom = {self.SEAM_ROOT: 100}
        self.seam_tree(1300)
        for base_total in (1190, 1290):
            result, output = self.seam_against(base_total, headroom)
            self.assertEqual(result, 0, output)
            self.assertNotIn("::", output)
        self.assertEqual(self.seam_flat(headroom)[0], 0)
        self.seam_tree(1311)
        for base_total in (1190, 1290):
            result, output = self.seam_against(base_total, headroom)
            self.assertEqual(result, 1)
            self.assertIn("1311 lines, budget 1300 (+11)", output)
        self.assertEqual(self.seam_flat(headroom)[0], 1)

    def test_seam_headroom_applies_to_the_flat_run(self):
        self.seam_tree(1211)
        self.assertEqual(self.seam_flat({self.SEAM_ROOT: 100})[0], 0)
        result, output, _ = self.seam_flat({})
        self.assertEqual(result, 1)
        self.assertIn("1211 lines, budget 1200 (+11)", output)

    def test_seam_headroom_leaves_file_budgets_alone(self):
        headroom = {self.SEAM_ROOT: 100}
        for main_lines, expected in ((1110, 0), (1111, 1)):
            self.seam_tree(1250, main_lines=main_lines)
            for result, output in (
                self.seam_against(1250, headroom, base_main=1110),
                self.seam_flat(headroom)[:2],
            ):
                self.assertEqual(result, expected, output)
                self.assertIn(f"{main_lines} lines, budget 1100", output)
                self.assertNotIn(f"directory {self.SEAM_ROOT}", output)

    def test_update_keeps_the_recorded_total_of_a_seam_directory(self):
        headroom = {self.SEAM_ROOT: 100}
        for args in (("--update-baseline",), ("--update-baseline", "--at-wall")):
            for total in (1290, 1150):
                self.seam_tree(total, main_lines=1050)
                with patch.object(lint, "SEAM_HEADROOM", headroom):
                    result, _, errors = self.run_main(*args)
                self.assertEqual(result, 0, errors)
                updated = json.loads(self.baseline.read_text())
                self.assertEqual(updated["directories"], {self.SEAM_ROOT: 1200})
                self.assertEqual(updated["files"], {self.SEAM_MAIN: 1050})
        self.seam_tree(1290, main_lines=1050)
        with patch.object(lint, "SEAM_HEADROOM", {}):
            self.assertEqual(self.run_main("--update-baseline")[0], 1)

    def test_directory_total_raise_fails(self):
        root = "creations/demos/large"
        large = f"{root}/main.cpp"
        self.add(large, 1200)
        self.add(f"{root}/helper.hpp", 21)
        self.seed({large: 1200}, {root: 1200})
        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                {"files": {large: 1200}, "directories": {root: 1200}},
                {"files": {large: 1200}, "directories": {root: 1200}},
                {"files": {large: 1200}, "directories": {root: 1200}},
            ),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    1,
                )
            self.assertIn("directory creations/demos/large", output.getvalue())

    def test_update_never_raises_and_drops_files_under_cap(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1101)
        self.seed({rel: 1100}, {root: 1100})
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn("refused to raise", errors)

        (self.root / rel).write_text("x\n" * 999)
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(
            json.loads(self.baseline.read_text()),
            {"files": {}, "directories": {}, "flags": {}},
        )

    def test_update_refuses_new_oversized_file_after_baseline_exists(self):
        self.add("creations/demos/new/main.cpp", 1001)
        self.seed()
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn("1000 -> 1001", errors)

    def test_baselined_file_requires_directory_total(self):
        rel = "creations/demos/large/main.cpp"
        self.add(rel, 1200)
        self.seed({rel: 1200}, {})
        result, _, errors = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("has no directory total", errors)

    def test_against_prints_baseline_raise(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add(rel, 1200)
        self.seed({rel: 1210}, {root: 1210})
        counts = lint.scan_tree()
        current = lint.budgets(counts, lint.load_baseline())
        with patch.object(
            lint,
            "scan_ref",
            return_value=(counts, current, {"files": {rel: 1200}, "directories": {root: 1200}}),
        ):
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(
                    lint.report_against("base", counts, current, lint.load_baseline()),
                    0,
                )
            self.assertIn("baseline raised: file", output.getvalue())
            self.assertIn("baseline raised: directory", output.getvalue())


    ROOT = "creations/demos/args"
    DECLARE = '    args.flag("--{0}", "doc");\n'

    def declare(self, *names):
        return "".join(self.DECLARE.format(name) for name in names)

    def test_new_declaration_in_baselined_creation_fails(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("old", "new"))
        self.seed(flags={self.ROOT: 1})
        result, output, errors = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn(f"creation {self.ROOT}: 2 argument declaration(s), budget 1", output)
        self.assertIn("ratchet failed", errors)

        result, output = self.against(
            {
                "files": {},
                "directories": {},
                "flags": {self.ROOT: 1},
                "flag_names": {self.ROOT: ["--old"]},
            }
        )
        self.assertEqual(result, 1)
        self.assertIn(self.ROOT, output)
        self.assertIn("new: --new", output)
        self.assertNotIn("--old", output)

    def test_unbaselined_creation_has_zero_flag_budget(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("first"))
        self.seed(flags={})
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("budget 0", output)

    def test_multi_line_and_every_declaration_form_count(self):
        text = (
            '    args.string(\n        "--x", "doc");\n'
            '    args.flag("--a", "doc").integer("--b", 1).number("--c", 1.0);\n'
            '    args.optionalInt("--d", "doc").numbers("--e", 2).enumValue("--f", {});\n'
            '    args.string("not-a-flag", "doc");\n'
        )
        self.add_text(f"{self.ROOT}/main.cpp", text)
        self.seed(flags={self.ROOT: 7})
        counts = lint.scan_tree()
        self.assertEqual(counts["flags"], {self.ROOT: 7})
        self.assertEqual(
            counts["flag_names"][self.ROOT],
            ["--a", "--b", "--c", "--d", "--e", "--f", "--x"],
        )
        result, _, _ = self.run_main()
        self.assertEqual(result, 0)

    def test_blob_counting_matches_tree_counting(self):
        rel = f"{self.ROOT}/main.cpp"
        text = self.declare("a", "b")
        counts = lint.counts_from_blobs({rel: "oid"}, {"oid": text.encode()})
        self.assertEqual(counts["flags"], {self.ROOT: 2})
        self.assertEqual(counts["flag_names"], {self.ROOT: ["--a", "--b"]})

    def test_stale_flags_entry_passes_with_notice(self):
        self.add(f"{self.ROOT}/main.cpp", 5)
        self.seed(flags={self.ROOT: 1, "creations/demos/gone": 3})
        result, output, errors = self.run_main()
        self.assertEqual(result, 0, output + errors)
        self.assertIn("notice: baseline flags entry creations/demos/gone is stale", output)

    def test_stale_flags_entry_does_not_hide_a_regression(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("old", "new"))
        self.seed(flags={self.ROOT: 1, "creations/demos/gone": 3})
        result, output, errors = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("notice: baseline flags entry creations/demos/gone is stale", output)
        self.assertIn(f"creation {self.ROOT}: 2 argument declaration(s), budget 1", output)
        self.assertIn("ratchet failed", errors)

    def test_declaration_moved_to_sibling_keeps_count(self):
        main = f"{self.ROOT}/main.cpp"
        self.add_text(main, self.declare("a", "b"))
        self.seed(flags={self.ROOT: 2})
        before = lint.scan_tree()["flags"]
        self.add_text(main, self.declare("a"))
        self.add_text(f"{self.ROOT}/args.hpp", self.declare("b"))
        self.assertEqual(lint.scan_tree()["flags"], before)
        result, _, _ = self.run_main()
        self.assertEqual(result, 0)
        result, output = self.against(
            {
                "files": {},
                "directories": {},
                "flags": before,
                "flag_names": {self.ROOT: ["--a", "--b"]},
            }
        )
        self.assertEqual(result, 0)
        self.assertIn("ok against base", output)

    def test_update_refuses_flag_raise_and_lowers(self):
        main = f"{self.ROOT}/main.cpp"
        self.add_text(main, self.declare("a", "b"))
        self.seed(flags={self.ROOT: 1})
        result, _, errors = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn(f"refused to raise flags baseline: {self.ROOT}: 1 -> 2", errors)
        self.assertEqual(json.loads(self.baseline.read_text())["flags"], {self.ROOT: 1})

        self.seed(flags={self.ROOT: 5})
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(json.loads(self.baseline.read_text())["flags"], {self.ROOT: 2})

        self.add_text(main, "int main() {}\n")
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(json.loads(self.baseline.read_text())["flags"], {})

    def test_update_seeds_a_baseline_without_flags_key(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("a"))
        self.seed()
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(json.loads(self.baseline.read_text())["flags"], {self.ROOT: 1})

    def test_update_carries_flags_when_only_lines_change(self):
        rel = "creations/demos/large/main.cpp"
        root = "creations/demos/large"
        self.add_text(rel, "x\n" * 1100 + self.declare("a"))
        self.seed({rel: 1200}, {root: 1200}, {root: 1})
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        data = json.loads(self.baseline.read_text())
        self.assertEqual(data["flags"], {root: 1})
        self.assertEqual(data["files"], {rel: 1101})

    def test_at_wall_update_keeps_in_band_entries_and_lowers_others(self):
        counts = {
            "files": {
                "creations/demos/held/main.cpp": 1005,
                "creations/demos/lowered/main.cpp": 1050,
            },
            "directories": {
                "creations/demos/held": 1005,
                "creations/demos/lowered": 1050,
            },
            "flags": {},
        }
        prior = {
            "files": {
                "creations/demos/held/main.cpp": 1000,
                "creations/demos/lowered/main.cpp": 1100,
            },
            "directories": {
                "creations/demos/held": 1000,
                "creations/demos/lowered": 1100,
            },
            "flags": {},
        }
        self.baseline.write_text(json.dumps(prior))
        self.assertEqual(lint.write_baseline(counts, prior, at_wall=True), 0)
        updated = json.loads(self.baseline.read_text())
        self.assertEqual(updated["files"]["creations/demos/held/main.cpp"], 1000)
        self.assertEqual(updated["directories"]["creations/demos/held"], 1000)
        self.assertEqual(updated["files"]["creations/demos/lowered/main.cpp"], 1050)

    def test_owner_label_allows_flag_raise_against_base(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("a", "b"))
        self.seed(flags={self.ROOT: 2})
        counts = lint.scan_tree()
        baseline = lint.load_baseline()
        current = lint.budgets(counts, baseline)
        base_counts = {
            "files": counts["files"],
            "directories": counts["directories"],
            "flags": {self.ROOT: 1},
            "flag_names": {self.ROOT: ["--a"]},
        }
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                base_counts,
                current,
                {"files": {}, "directories": {}, "flags": {self.ROOT: 1}},
            ),
        ), patch.dict(os.environ, {"RATCHET_ALLOW_BASELINE_RAISE": "1"}):
            self.assertEqual(lint.report_against("base", counts, current, baseline), 0)

    def test_against_prints_flag_baseline_raise(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("a", "b"))
        self.seed(flags={self.ROOT: 2})
        before = lint.scan_tree()
        result, output = self.against(
            {"files": {}, "directories": {}, "flags": before["flags"],
             "flag_names": before["flag_names"]}
        )
        self.assertEqual(result, 0)
        self.assertNotIn("baseline raised: creation", output)

        counts = lint.scan_tree()
        baseline = lint.load_baseline()
        current = lint.budgets(counts, baseline)
        output = io.StringIO()
        with patch.object(
            lint,
            "scan_ref",
            return_value=(
                counts,
                current,
                {"files": {}, "directories": {}, "flags": {self.ROOT: 1}},
            ),
        ):
            with redirect_stdout(output):
                self.assertEqual(lint.report_against("base", counts, current, baseline), 0)
        self.assertIn(f"baseline raised: creation {self.ROOT}: 1 -> 2", output.getvalue())

    def test_against_ref_without_flags_key_is_not_an_error(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("a"))
        self.seed(flags={self.ROOT: 1})
        counts = lint.scan_tree()
        baseline = lint.load_baseline()
        current = lint.budgets(counts, baseline)
        output = io.StringIO()
        with patch.object(
            lint,
            "scan_ref",
            return_value=(counts, current, {"files": {}, "directories": {}}),
        ):
            with redirect_stdout(output):
                self.assertEqual(lint.report_against("base", counts, current, baseline), 0)

    def test_totals_are_printed(self):
        self.add_text(f"{self.ROOT}/main.cpp", self.declare("a", "b", "c"))
        self.seed(flags={self.ROOT: 3})
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn(f"flags: {self.ROOT}: 3 argument declaration(s)", output)


class ProductionTreeTest(unittest.TestCase):
    """The lint measures the committed tree. Its findings are graded by the
    Creation Size and Ratchet Tree workflows, not here."""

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
        self.assertGreater(len(lint.scan_tree()["files"]), 0)

    def test_lint_measures_the_committed_tree(self):
        self.assertTrue(SUBJECT.is_file(), "lint_creation_size.py subject absent")
        self.assert_measures_the_tree()

    @unittest.skipIf(lint is None, "lint_creation_size.py subject absent")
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
