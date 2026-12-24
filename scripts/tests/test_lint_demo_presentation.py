#!/usr/bin/env python3
"""Hermetic controls for lint_demo_presentation.py."""

import json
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
        (creation / "main.cpp").write_text(calls + "\n")
        (root / "scripts").mkdir()
        subprocess.run(["git", "init", "--quiet", str(root)], check=True)
        subprocess.run(["git", "-C", str(root), "add", "."], check=True)
        return manifest

    def run_lint(self, root: Path, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["python3", str(SCRIPT), "--root", str(root), *args],
            check=False,
            capture_output=True,
            text=True,
        )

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

    def test_creation_filter_lists_only_its_targets(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            listed = self.run_lint(
                root, "--list", "--creation", "creations/demos/modifier_demo"
            )
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertIn("IRModifierDemo", listed.stdout)


if __name__ == "__main__":
    unittest.main()
