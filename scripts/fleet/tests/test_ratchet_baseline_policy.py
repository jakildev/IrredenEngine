"""Focused tests for the default-branch ratchet policy and freshness proof."""

from __future__ import annotations

import io
import json
import os
import shlex
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "scripts" / "fleet"))

import check_cmake_ratchets_against as cmake_against  # noqa: E402
import check_ratchet_baseline_edits as edits  # noqa: E402
import fleet_baseline_status as status  # noqa: E402
import ratchet_against  # noqa: E402
import ratchet_registry  # noqa: E402


class RegistryPolicy(unittest.TestCase):
    def test_every_discovered_debt_baseline_is_registered_or_left_out(self):
        discovered = ratchet_registry.discover_baselines(ROOT)
        accounted = set(ratchet_registry.registry_paths()) | set(ratchet_registry.LEFT_OUT)
        self.assertEqual(discovered - accounted - set(ratchet_registry.NOT_DEBT), set())

    def test_discovery_finds_a_debt_list_named_allowlist(self):
        self.assertIn(
            "cmake/save_inventory_consumer_allowlist.cmake",
            ratchet_registry.discover_baselines(ROOT),
        )

    def test_a_file_named_as_not_debt_exists_and_is_not_registered(self):
        named = set(ratchet_registry.NOT_DEBT)
        self.assertEqual(named - ratchet_registry.discover_baselines(ROOT), set())
        self.assertEqual(named & set(ratchet_registry.registry_paths()), set())

    def test_every_debt_file_has_an_updater(self):
        without = [
            entry.path
            for entry in ratchet_registry.RATCHETS
            if entry.path in ratchet_registry.DEBT_PATHS and not entry.updater
        ]
        self.assertEqual(without, [])

    def test_consumer_list_is_read_by_component(self):
        path = "cmake/save_inventory_consumer_allowlist.cmake"

        def listed(*rows):
            return "# (note)\nset(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST\n%s)\n" % "".join(
                f"    {row}\n" for row in rows
            )

        a, b = '"C_A|kept (see #owner)"', '"C_B|kept"'
        self.assertEqual(
            ratchet_registry.read_entries(path, listed(a, b)), {"C_A": 1, "C_B": 1}
        )
        self.assertEqual(ratchet_registry.read_entries(path, listed()), {})
        self.assertTrue(ratchet_registry.lowers_only(path, listed(a, b), listed(b))[0])
        reworded = '"C_A|another reason"'
        self.assertTrue(ratchet_registry.lowers_only(path, listed(a), listed(reworded))[0])
        ok, reason = ratchet_registry.lowers_only(path, listed(a), listed(f"{a} {b}"))
        self.assertFalse(ok)
        self.assertIn("adds C_B", reason)
        for unread in ("C_B|kept", '"C_A|kept;C_B|kept"', '"C_B|"'):
            with self.subTest(row=unread), self.assertRaises(ratchet_registry.RegistryError):
                ratchet_registry.read_entries(path, listed(a, unread))

    def test_head_registry_parser_matches_runtime_registry(self):
        self.assertEqual(
            edits.registry_paths_at(ROOT, "HEAD"),
            (set(ratchet_registry.registry_paths()), set(ratchet_registry.LEFT_OUT)),
        )

    def test_integer_map_only_lowers_or_drops(self):
        path = "scripts/lint_instruction_size_baseline.json"
        self.assertTrue(ratchet_registry.lowers_only(path, '{"a": 4, "b": 2}', '{"a": 3}')[0])
        ok, reason = ratchet_registry.lowers_only(path, '{"a": 4}', '{"a": 5}')
        self.assertFalse(ok)
        self.assertIn("raises a", reason)
        ok, reason = ratchet_registry.lowers_only(path, '{"a": 4}', '{"a": 4, "b": 1}')
        self.assertFalse(ok)
        self.assertIn("adds b", reason)

    def test_text_formats_are_normalized(self):
        count_path = "cmake/header_using_directive_baseline.cmake"
        before = 'set(header_using_directive_baseline\n  "a.hpp=2"\n)\n'
        after = 'set(header_using_directive_baseline\n  "a.hpp=1"\n)\n'
        self.assertTrue(ratchet_registry.lowers_only(count_path, before, after)[0])
        set_path = "cmake/include_resolution_baseline.txt"
        self.assertTrue(ratchet_registry.lowers_only(set_path, "a\nb\n", "a\n")[0])
        self.assertFalse(ratchet_registry.lowers_only(set_path, "a\n", "a\nb\n")[0])


class CMakeOwnerRaise(unittest.TestCase):
    def test_owner_label_grades_against_the_head_baseline(self):
        calls = []

        def run(argv, **_kwargs):
            calls.append(argv)
            return type("Result", (), {"returncode": 0})()

        with (
            mock.patch.object(cmake_against.subprocess, "run", side_effect=run),
            mock.patch.dict(os.environ, {"RATCHET_ALLOW_BASELINE_RAISE": "1"}),
        ):
            self.assertEqual(cmake_against.main(["--against", "origin/master"]), 0)
        self.assertEqual(len(calls), len(cmake_against.CHECKS))
        self.assertTrue(all("RATCHET_BASELINE_ROOT" not in " ".join(call) for call in calls))


class EditRepo(unittest.TestCase):
    BASELINE = "scripts/lint_instruction_size_baseline.json"

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.invalid")
        self.git("config", "user.name", "Ratchet Test")
        self.write(self.BASELINE, '{"docs/a.md": 4}\n')
        self.write(
            "scripts/ratchet_registry.py",
            'RATCHETS = (Ratchet("scripts/lint_instruction_size_baseline.json"), '
            'Ratchet("engine/render/src/shaders/parity_allowlist.json"))\nLEFT_OUT = {}\n',
        )
        self.write("source.txt", "base\n")
        self.commit("base")
        self.git("tag", "base")

    def tearDown(self):
        self.temp.cleanup()

    def git(self, *args):
        return subprocess.run(
            ["git", "-C", str(self.root), *args], check=True, capture_output=True, text=True
        ).stdout.strip()

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def commit(self, message):
        self.git("add", ".")
        self.git("commit", "-qm", message)


class EditFixture(EditRepo):
    def grade(self, allow=False):
        return edits.grade(self.root, "HEAD", "base", "base", allow)

    def test_baseline_only_lowering_passes(self):
        self.write(self.BASELINE, '{"docs/a.md": 3}\n')
        self.commit("lower")
        self.assertTrue(self.grade().ok)

    def test_baseline_raise_fails_but_owner_override_passes(self):
        self.write(self.BASELINE, '{"docs/a.md": 5}\n')
        self.commit("raise")
        verdict = self.grade()
        self.assertFalse(verdict.ok)
        self.assertIn("tightening PRs only lower", verdict.reason)
        self.assertIn("git restore --source", verdict.restore)
        self.assertTrue(self.grade(allow=True).ok)

    def test_baseline_only_added_entry_fails(self):
        self.write(self.BASELINE, '{"docs/a.md": 4, "docs/new.md": 1}\n')
        self.commit("add entry")
        verdict = self.grade()
        self.assertFalse(verdict.ok)
        self.assertIn("adds docs/new.md", verdict.reason)

    def test_added_row_in_either_cmake_list_needs_the_owner_label(self):
        header = "engine/prefabs/irreden/%s.hpp\n"
        consumers = 'set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST\n    "C_A|kept"\n%s)\n'
        for path, before, after, added in (
            (
                "cmake/prefab_header_compile_baseline.txt",
                header % "a",
                header % "a" + header % "b",
                "adds engine/prefabs/irreden/b.hpp",
            ),
            (
                "cmake/save_inventory_consumer_allowlist.cmake",
                consumers % "",
                consumers % '    "C_B|kept"\n',
                "adds C_B",
            ),
        ):
            with self.subTest(path=path):
                self.write("scripts/ratchet_registry.py", f'Ratchet("{path}")\n')
                self.write(path, before)
                self.commit("register")
                self.git("tag", "-f", "base")
                self.write(path, after)
                self.commit("add a row")
                verdict = self.grade()
                self.assertFalse(verdict.ok)
                self.assertIn(added, verdict.reason)
                self.assertTrue(self.grade(allow=True).ok)
                self.write("source.txt", path)
                self.commit("with a source change")
                self.assertFalse(self.grade().ok)

    def test_left_out_list_only_loses_rows_without_the_owner_label(self):
        path = "cmake/sanitizer_test_baseline.txt"
        self.assertIn(path, ratchet_registry.LEFT_OUT)
        self.write(
            "scripts/ratchet_registry.py",
            f'RATCHETS = (Ratchet("{self.BASELINE}"),)\nLEFT_OUT = {{"{path}": "reason"}}\n',
        )
        self.write(path, "A.One\nA.Two\n")
        self.commit("register")
        self.git("tag", "-f", "base")
        self.write(path, "A.One\n")
        self.write("source.txt", "fix\n")
        self.commit("drop a row with its fix")
        self.assertTrue(self.grade().ok)
        self.write(path, "A.One\nA.Two\nA.Three\n")
        self.commit("add a row")
        verdict = self.grade()
        self.assertFalse(verdict.ok)
        self.assertEqual(verdict.reason, f"{path} adds a left-out baseline row")
        self.assertTrue(self.grade(allow=True).ok)

    def test_added_declaration_row_is_reviewed_as_a_declaration(self):
        declaration = "engine/render/src/shaders/parity_allowlist.json"
        self.write(
            declaration,
            '{"entries": [{"path": "fixture", "reason": "test"}], "twins": []}\n',
        )
        self.commit("add declaration")
        verdict = self.grade()
        self.assertTrue(verdict.ok)
        self.assertIn("reviewed as declarations", verdict.reason)

    def test_mixed_source_and_baseline_edit_fails(self):
        self.write(self.BASELINE, '{"docs/a.md": 3}\n')
        self.write("source.txt", "changed\n")
        self.commit("mixed")
        verdict = self.grade()
        self.assertFalse(verdict.ok)
        self.assertIn("ordinary PR", verdict.reason)

    def test_newly_registered_baseline_is_not_an_edit_to_master_policy(self):
        new_baseline = "scripts/lint_new_rule_baseline.json"
        self.write(new_baseline, '{"source.txt": 1}\n')
        registry = self.root / "scripts/ratchet_registry.py"
        registry.write_text(
            registry.read_text().replace(
                ")\nLEFT_OUT",
                ', Ratchet("scripts/lint_new_rule_baseline.json"))\nLEFT_OUT',
            )
        )
        self.write("source.txt", "changed\n")
        self.commit("register new ratchet")
        verdict = self.grade()
        self.assertTrue(verdict.ok)
        self.assertEqual(verdict.reason, "no registered ratchet baseline edited")

    def test_head_that_merged_a_tightened_master_is_clean(self):
        self.git("branch", "-M", "master")
        self.git("checkout", "-qb", "feature")
        self.write("source.txt", "feature\n")
        self.commit("feature")
        self.git("checkout", "-q", "master")
        self.write(self.BASELINE, '{"docs/a.md": 3}\n')
        self.commit("tighten master")
        self.git("checkout", "-q", "feature")
        self.git("merge", "-qm", "merge tightened master", "master")
        verdict = edits.grade(self.root, "HEAD", "master", "master")
        self.assertTrue(verdict.ok)
        self.assertEqual(verdict.reason, "no registered ratchet baseline edited")

    def test_printed_restore_command_makes_the_next_commit_green(self):
        self.write(self.BASELINE, '{"docs/a.md": 5}\n')
        self.commit("raise")
        verdict = self.grade()
        self.assertFalse(verdict.ok)
        command = shlex.split(verdict.restore)
        subprocess.run(command, cwd=self.root, check=True, capture_output=True, text=True)
        self.commit("restore baseline")
        self.assertTrue(self.grade().ok)


class DirtyTreeWarning(EditRepo):
    WARNING = "uncommitted changes to tracked files are not graded"

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        argv = ["--root", str(self.root), "--base", "base", "--master", "base", *args]
        with redirect_stdout(out), redirect_stderr(err):
            result = edits.main(argv)
        return result, out.getvalue(), err.getvalue()

    def test_unstaged_and_staged_edits_warn_and_keep_the_verdict(self):
        self.write(self.BASELINE, '{"docs/a.md": 5}\n')
        for staged in (False, True):
            with self.subTest(staged=staged):
                if staged:
                    self.git("add", ".")
                result, out, err = self.run_main()
                self.assertEqual(result, 0)
                self.assertIn("baseline-edits: ok", out)
                self.assertIn(self.WARNING, err)

    def test_json_stdout_still_parses_on_a_dirty_tree(self):
        self.write("source.txt", "dirty\n")
        result, out, err = self.run_main("--json")
        self.assertEqual(result, 0)
        self.assertTrue(json.loads(out)["ok"])
        self.assertIn(self.WARNING, err)

    def test_a_clean_tree_with_an_untracked_file_does_not_warn(self):
        self.write("new.txt", "untracked\n")
        self.assertEqual(self.run_main()[2], "")

    def test_a_head_that_is_not_the_checkout_does_not_warn(self):
        self.write("source.txt", "second\n")
        self.commit("second")
        self.write("source.txt", "dirty\n")
        self.assertEqual(self.run_main("--head", "base")[2], "")


class FreshnessPolicy(unittest.TestCase):
    REGISTRY = "1" * 40
    CHECK = "2" * 40

    def reading(self, state_name="SUCCESS", description=None, **inputs):
        expected = {
            "base": "3" * 40,
            "labelled": False,
            "registry_oid": self.REGISTRY,
            "check_oid": self.CHECK,
        }
        expected.update(inputs)
        payload = {
            "context": status.CONTEXT,
            "state": state_name,
            "description": description
            or status.description(
                expected["base"], expected["labelled"], self.REGISTRY, self.CHECK
            ),
        }
        return status.read(payload, **expected)

    def test_current_success_and_failure_are_green_and_red(self):
        self.assertEqual(self.reading().state, "green")
        self.assertEqual(self.reading("FAILURE").state, "red")

    def test_changed_base_label_or_rules_holds(self):
        current = status.description("3" * 40, False, self.REGISTRY, self.CHECK)
        for key, value in (
            ("base", "4" * 40),
            ("labelled", True),
            ("registry_oid", "5" * 40),
            ("check_oid", "6" * 40),
        ):
            with self.subTest(key=key):
                self.assertEqual(self.reading(description=current, **{key: value}).state, "held")

    def test_unreadable_or_pending_holds(self):
        self.assertEqual(
            status.read(
                None,
                base="master",
                labelled=False,
                registry_oid=self.REGISTRY,
                check_oid=self.CHECK,
            ).state,
            "held",
        )
        self.assertEqual(self.reading("PENDING").state, "held")


class TightBasePolicy(unittest.TestCase):
    def test_base_actual_caps_recorded_budget(self):
        head = {"a": (4, 10)}
        base = {"a": (3, 10)}
        with mock.patch.dict(os.environ, {"RATCHET_TIGHT_BASE": "1"}, clear=False):
            self.assertEqual(ratchet_against.split(head, base), (["a"], []))

    def test_floor_bounds_the_tightened_budget(self):
        head = {"a": (9, 10), "b": (11, 10)}
        base = {"a": (3, 10), "b": (3, 10)}
        with mock.patch.dict(os.environ, {"RATCHET_TIGHT_BASE": "1"}, clear=False):
            self.assertEqual(ratchet_against.split(head, base, {"a": 10, "b": 10}), (["b"], []))

    def test_owner_override_keeps_recorded_budget(self):
        head = {"a": (4, 10)}
        base = {"a": (3, 10)}
        with mock.patch.dict(
            os.environ,
            {"RATCHET_TIGHT_BASE": "1", "RATCHET_ALLOW_BASELINE_RAISE": "1"},
            clear=False,
        ):
            self.assertEqual(ratchet_against.split(head, base), ([], []))


if __name__ == "__main__":
    unittest.main()
