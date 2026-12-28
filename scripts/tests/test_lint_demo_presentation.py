#!/usr/bin/env python3
"""Hermetic controls for lint_demo_presentation.py."""

import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "lint_demo_presentation.py"


class DemoPresentationLintTest(unittest.TestCase):
    def fixture(self, root: Path) -> Path:
        creation = root / "creations/demos/modifier_demo"
        creation.mkdir(parents=True)
        manifest = creation / "creation.json"
        manifest.write_text(
            json.dumps(
                {
                    "version": 1,
                    "name": "Modifier demo",
                    "description": (
                        "Shows a controllable modifier scene and invites the viewer to change "
                        "each mode while watching the voxel result."
                    ),
                    "group": "examples",
                    "tags": [],
                    "kind": "demo",
                    "tier": "example",
                    "source": [
                        {
                            "path": "creations/demos/modifier_demo/main.cpp",
                            "note": "Playable mechanic entry point",
                        }
                    ],
                    "targets": [{"name": "IRModifierDemo", "display": "Modifier demo"}],
                },
                indent=2,
            )
            + "\n"
        )
        calls = "\n".join(
            f"IRInput::checkKeyMouseButton(IRInput::kKeyButton{number}, IRInput::PRESSED);"
            for number in range(1, 10)
        )
        (creation / "main.cpp").write_text(
            calls + "\nPresentation::renderSystems();\nPresentation::registerCommands();\n"
            "HoverHelp::set();\n"
            'Settings::registerBool(a, b, c, "described, clearly");\n'
            'Settings::registerEnum(a, b, c, d, "described, clearly");\n'
            'Settings::registerFloat(a, b, c, d, e, "described, clearly");\n'
            'IRSettings.registerBool(a, b, c, "described, clearly");\n'
            'IRSettings.registerEnum(a, b, c, d, "described, clearly");\n'
            'IRSettings.registerFloat(a, b, c, d, e, "described, clearly");\n'
            "SCREEN_TEXT;\n"
        )
        (creation / "config.lua").write_text('gui_font = "builtin"\ngui_font_size = 12\n')
        references = creation / "test/references"
        references.mkdir(parents=True)
        (references / "manifest.json").write_text(json.dumps({
            "target": "IRModifierDemo", "shots": ["default_view"],
            "sweep_backends": ["linux-debug"],
            "structural": {"default_view": [{"metric": "fixture"}]},
        }))
        (root / "scripts").mkdir()
        subprocess.run(["git", "init", "--quiet", str(root)], check=True)
        subprocess.run(["git", "-C", str(root), "add", "."], check=True)
        return manifest

    def run_lint(
        self,
        root: Path,
        *args: str,
        tight_base: bool = False,
        allow_raise: bool = False,
        hash_seed: int | None = None,
    ) -> subprocess.CompletedProcess[str]:
        environment = os.environ.copy()
        environment.pop("RATCHET_TIGHT_BASE", None)
        environment.pop("RATCHET_ALLOW_BASELINE_RAISE", None)
        if tight_base:
            environment["RATCHET_TIGHT_BASE"] = "1"
            environment["RATCHET_ALLOW_BASELINE_RAISE"] = "1" if allow_raise else "0"
        if hash_seed is not None:
            environment["PYTHONHASHSEED"] = str(hash_seed)
        return subprocess.run(
            ["python3", str(SCRIPT), "--root", str(root), *args],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

    def commit(self, root: Path, message: str) -> str:
        subprocess.run(["git", "-C", str(root), "add", "."], check=True)
        subprocess.run(
            [
                "git",
                "-C",
                str(root),
                "-c",
                "user.name=Test",
                "-c",
                "user.email=test@example.com",
                "commit",
                "--quiet",
                "-m",
                message,
            ],
            check=True,
        )
        return subprocess.run(
            ["git", "-C", str(root), "rev-parse", "HEAD"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()

    def initialize_baseline(self, root: Path) -> None:
        result = self.run_lint(root, "--update-baseline")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_initial_baseline_and_list_report_exact_r4_count(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.initialize_baseline(root)
            self.assertEqual(self.run_lint(root).returncode, 0)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertIn("R4=9", listed.stdout)

    def test_code_rules_have_met_and_unmet_cases(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            self.initialize_baseline(root)
            creation = manifest.parent
            main = creation / "main.cpp"
            config = creation / "config.lua"
            references = creation / "test/references/manifest.json"
            met = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertEqual(met.returncode, 0, met.stderr)
            for rule in ("R3", "R5", "R6", "R7", "R8", "R10"):
                self.assertNotIn(f"{rule}=", met.stdout)
            cases = {
                "R3": (main, "Presentation::registerCommands();", ""),
                "R5": (main, main.read_text(),
                       self.without_help_or_settings(main.read_text())),
                "R6": (main, 'Settings::registerBool(a, b, c, "described, clearly");',
                       "Settings::registerBool(a, b, c);"),
                "R7": (config, 'gui_font_size = 12',
                       'gui_font_size = 12\nstart_updates_on_first_key_press = true'),
                "R8": (main, "SCREEN_TEXT;", ""),
                "R10": (references, '"default_view"', '"other_view"'),
            }
            for rule, (path, old, new) in cases.items():
                with self.subTest(rule=rule):
                    original = path.read_text()
                    path.write_text(original.replace(old, new, 1))
                    listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
                    self.assertIn(rule, listed.stdout)
                    path.write_text(original)

    def test_r3_and_r5_ignore_commented_calls(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            main = manifest.parent / "main.cpp"
            source = main.read_text()
            source = source.replace("Presentation::registerCommands();",
                                    "// Presentation::registerCommands();")
            source = source.replace("HoverHelp::set();", "// HoverHelp::set();")
            source = source.replace("Settings::register", "0; // Settings::register")
            source = source.replace("IRSettings.register", "0; // IRSettings.register")
            main.write_text(source)
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("R3=", listed.stdout)
            self.assertIn("R5=", listed.stdout)

    def test_r5_is_met_by_a_described_settings_row_alone(self) -> None:
        for name, call in (
            ("main.cpp", 'Settings::registerBool(a, b, c, "described, clearly");'),
            ("helper.lua", 'IRSettings.registerFloat(a, b, c, d, e, "described, clearly")'),
        ):
            with self.subTest(source=name), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                manifest = self.fixture(root)
                main = manifest.parent / "main.cpp"
                main.write_text(self.without_help_or_settings(main.read_text()))
                with (manifest.parent / name).open("a") as source:
                    source.write(call + "\n")
                subprocess.run(["git", "-C", str(root), "add", "."], check=True)
                self.initialize_baseline(root)
                listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
                self.assertEqual(listed.returncode, 0, listed.stderr)
                self.assertNotIn("R5=", listed.stdout)

    def test_r5_is_unmet_without_help_or_a_described_row(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            main = manifest.parent / "main.cpp"
            main.write_text(self.without_help_or_settings(main.read_text())
                            + "Settings::registerBool(a, b, c);\n")
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("R5=1", listed.stdout)

    @staticmethod
    def without_help_or_settings(source: str) -> str:
        return "".join(
            line for line in source.splitlines(keepends=True)
            if "HoverHelp::" not in line and "Settings" not in line
        )

    def test_lua_masking_is_stable_across_source_order(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            main = manifest.parent / "main.cpp"
            main.write_text(self.without_help_or_settings(main.read_text())
                            .replace("Presentation::registerCommands();\n", ""))
            helper = manifest.parent / "helper.lua"
            helper.write_text(
                "-- don't move the camera here\n"
                "IRCommand.registerSuite(IRCommand.Suite.PRESENTATION)\n"
                "IRGui.setHelp(entity, 'help')\n"
            )
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.initialize_baseline(root)
            for seed in range(12):
                listed = self.run_lint(
                    root, "--list", "--target", "IRModifierDemo", hash_seed=seed
                )
                self.assertNotIn("R3=", listed.stdout)
                self.assertNotIn("R5=", listed.stdout)

    def test_lua_comments_and_long_strings_do_not_satisfy_rules(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            main = manifest.parent / "main.cpp"
            main.write_text(self.without_help_or_settings(main.read_text())
                            .replace("SCREEN_TEXT;\n", ""))
            helper = manifest.parent / "helper.lua"
            helper.write_text(
                "-- IRGui.setHelp(entity, 'commented')\n"
                "-- IRSettings.registerBool(a, b, c)\n"
                "-- IRSettings.registerBool(a, b, c, 'commented')\n"
                "-- SCREEN_TEXT\n"
                "--[[ IRGui.setHelp(entity, 'long comment') ]]\n"
                "local text = [=[ IRGui.setHelp(entity, 'long string') SCREEN_TEXT ]=]\n"
            )
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("R5=", listed.stdout)
            self.assertNotIn("R6=", listed.stdout)
            self.assertIn("R8=", listed.stdout)

    def test_r6_requires_descriptions_for_every_settings_signature(self) -> None:
        replacements = (
            ('Settings::registerBool(a, b, c, "described, clearly");',
             "Settings::registerBool(a, b, c);"),
            ('Settings::registerEnum(a, b, c, d, "described, clearly");',
             "Settings::registerEnum(a, b, c, d);"),
            ('Settings::registerFloat(a, b, c, d, e, "described, clearly");',
             "Settings::registerFloat(a, b, c, d, e);"),
            ('IRSettings.registerBool(a, b, c, "described, clearly");',
             "IRSettings.registerBool(a, b, c);"),
            ('IRSettings.registerEnum(a, b, c, d, "described, clearly");',
             "IRSettings.registerEnum(a, b, c, d);"),
            ('IRSettings.registerFloat(a, b, c, d, e, "described, clearly");',
             "IRSettings.registerFloat(a, b, c, d, e);"),
        )
        for described, undescribed in replacements:
            with self.subTest(call=undescribed), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                manifest = self.fixture(root)
                self.initialize_baseline(root)
                main = manifest.parent / "main.cpp"
                main.write_text(main.read_text().replace(described, undescribed, 1))
                listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
                self.assertIn("R6=", listed.stdout)

    def test_r6_does_not_count_commas_inside_lua_function_arguments(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            main = manifest.parent / "main.cpp"
            main.write_text(main.read_text().replace(
                'IRSettings.registerFloat(a, b, c, d, e, "described, clearly");',
                "",
            ))
            (manifest.parent / "helper.lua").write_text(
                "IRSettings.registerFloat(a, b, c, function(value) "
                "local x, y = value, value return x end)\n"
            )
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("R6=", listed.stdout)

    def test_new_showcase_target_must_not_add_a_baseline_row(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            self.initialize_baseline(root)
            data = json.loads(manifest.read_text())
            data["targets"].append(
                {
                    "name": "IRNewShowcase",
                    "display": "New showcase",
                    "description": (
                        "Shows a complete new capability and invites the viewer to manipulate "
                        "the scene while observing its response."
                    ),
                    "tier": "showcase",
                }
            )
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            failed = self.run_lint(root)
            self.assertEqual(failed.returncode, 1)
            self.assertIn("IRNewShowcase", failed.stdout)

            update = self.run_lint(root, "--update-baseline")
            self.assertEqual(update.returncode, 1)
            self.assertIn("refused to raise", update.stderr)

    def test_fixture_description_is_a_hard_failure(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            data = json.loads(manifest.read_text())
            data["tier"] = "fixture"
            data["description"] = "Too short."
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            failed = self.run_lint(root, "--update-baseline")
            self.assertEqual(failed.returncode, 1)
            self.assertIn("R12", failed.stderr)

    def test_fixture_description_names_its_harness(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            data = json.loads(manifest.read_text())
            data["tier"] = "fixture"
            data["description"] = (
                "Verifies the modifier fixture retains its controlled voxel arrangement; "
                "the render-verify harness checks the captured result."
            )
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            updated = self.run_lint(root, "--update-baseline")
            self.assertEqual(updated.returncode, 0, updated.stderr)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("IRModifierDemo: met", listed.stdout)

    def test_fixture_harness_name_requires_a_word_boundary(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            data = json.loads(manifest.read_text())
            data["tier"] = "fixture"
            data["description"] = (
                "Verifies that performance remains stable under a representative workload "
                "without naming the harness responsible for the check."
            )
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            failed = self.run_lint(root, "--update-baseline")
            self.assertEqual(failed.returncode, 1)
            self.assertIn("R12", failed.stderr)

    def test_r4_counts_only_unnamed_commands_and_non_mouse_polls(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            source = root / "creations/demos/modifier_demo/main.cpp"
            source.write_text(
                "IRCommand::createCommand(KM, PRESSED, key, [] {});\n"
                'IRCommand::createCommand(KM, PRESSED, key, [] {}, NONE, NONE, "NAME", "DESC");\n'
                "IRInput::checkKeyMouseButton(key, IRInput::PRESSED);\n"
                "IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);\n"
            )
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertIn("R4=2", listed.stdout)

    def test_r9_and_r11_evaluators(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            data = json.loads(manifest.read_text())
            data["source"] = [{"path": "scripts/helper.py", "note": "Wrong creation directory"}]
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            helper = root / "scripts/helper.py"
            helper.write_text("pass\n")
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.initialize_baseline(root)
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertNotIn("R9=", listed.stdout)
            self.assertIn("R11=1", listed.stdout)

            data["source"] = []
            manifest.write_text(json.dumps(data, indent=2) + "\n")
            listed = self.run_lint(root, "--list", "--target", "IRModifierDemo")
            self.assertIn("R9=1", listed.stdout)
            self.assertIn("R11=1", listed.stdout)

    def test_against_splits_inherited_from_introduced_debt(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.initialize_baseline(root)
            baseline = root / "scripts/lint_demo_presentation_baseline.json"
            data = json.loads(baseline.read_text())
            data["IRModifierDemo"]["R4"] = 8
            baseline.write_text(json.dumps(data, indent=2) + "\n")
            base = self.commit(root, "red base")

            inherited = self.run_lint(root, "--against", base)
            self.assertEqual(inherited.returncode, 0, inherited.stdout + inherited.stderr)
            self.assertIn("inherited:", inherited.stdout)

            source = root / "creations/demos/modifier_demo/main.cpp"
            source.write_text(
                source.read_text()
                + "IRInput::checkKeyMouseButton(IRInput::kKeyButtonX, IRInput::PRESSED);\n"
            )
            introduced = self.run_lint(root, "--against", base)
            self.assertEqual(introduced.returncode, 1)
            self.assertIn("introduced:", introduced.stdout)

    def test_against_rejects_a_raise_only_under_tight_policy(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.initialize_baseline(root)
            base = self.commit(root, "base")
            baseline = root / "scripts/lint_demo_presentation_baseline.json"
            data = json.loads(baseline.read_text())
            data["IRModifierDemo"]["R4"] += 1
            baseline.write_text(json.dumps(data, indent=2) + "\n")

            ordinary = self.run_lint(root, "--against", base)
            self.assertEqual(ordinary.returncode, 0, ordinary.stdout + ordinary.stderr)
            tight = self.run_lint(root, "--against", base, tight_base=True)
            self.assertEqual(tight.returncode, 1, tight.stdout + tight.stderr)
            allowed = self.run_lint(root, "--against", base, tight_base=True, allow_raise=True)
            self.assertEqual(allowed.returncode, 0, allowed.stdout + allowed.stderr)

    def test_creation_filter_lists_only_its_targets(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            listed = self.run_lint(root, "--list", "--creation", "creations/demos/modifier_demo")
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertIn("IRModifierDemo", listed.stdout)


if __name__ == "__main__":
    unittest.main()
