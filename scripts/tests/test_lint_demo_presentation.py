#!/usr/bin/env python3
"""Hermetic controls for lint_demo_presentation.py."""

import json
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "lint_demo_presentation.py"


class DemoPresentationLintTest(unittest.TestCase):
    def fixture(self, root: Path, tier: str = "fixture") -> Path:
        creation = root / "creations/demos/probe"
        creation.mkdir(parents=True)
        (creation / "main.cpp").write_text("int main() { return 0; }\n")
        manifest = creation / "creation.json"
        manifest.write_text(
            json.dumps(
                {
                    "version": 1,
                    "name": "Probe",
                    "description": "Probe fixture.",
                    "group": "test",
                    "tags": [],
                    "kind": "demo",
                    "tier": tier,
                    "source": [
                        {
                            "path": "creations/demos/probe/main.cpp",
                            "note": "Start with the probe.",
                        }
                    ],
                    "targets": [
                        {
                            "name": "IRProbe",
                            "display": "Probe",
                            "description": (
                                "Verifies the deterministic presentation fixture and its "
                                "manifest contract; engine-tests runs the probe harness."
                            ),
                        }
                    ],
                },
                indent=2,
            )
            + "\n"
        )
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

    def test_fixture_rules_are_hard_failures(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root)
            self.assertEqual(self.run_lint(root).returncode, 0)

            data = json.loads(manifest.read_text())
            data.pop("tier")
            manifest.write_text(json.dumps(data))
            missing = self.run_lint(root)
            self.assertEqual(missing.returncode, 1)
            self.assertIn("R1 tier", missing.stderr)

            data["tier"] = "fixture"
            data["targets"][0]["description"] = "Too short and no harness."
            manifest.write_text(json.dumps(data))
            r12 = self.run_lint(root)
            self.assertEqual(r12.returncode, 1)
            self.assertIn("R12 description", r12.stderr)

    def test_new_showcase_target_absent_from_baseline_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = self.fixture(root, tier="showcase")
            created = self.run_lint(root, "--update-baseline")
            self.assertEqual(created.returncode, 0, created.stderr)
            self.assertEqual(self.run_lint(root).returncode, 0)

            data = json.loads(manifest.read_text())
            data["targets"].append(
                {
                    "name": "IRNewShowcase",
                    "display": "New showcase",
                    "description": data["targets"][0]["description"],
                }
            )
            manifest.write_text(json.dumps(data))
            planted = self.run_lint(root)
            self.assertEqual(planted.returncode, 1)
            self.assertIn("IRNewShowcase", planted.stderr)

    def test_update_baseline_is_shrink_only(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root, tier="showcase")
            self.assertEqual(self.run_lint(root, "--update-baseline").returncode, 0)
            source = root / "creations/demos/probe/main.cpp"
            source.write_text(
                "void bind() { IRCommand::createCommand(TYPE, PRESSED, KEY, [] {}); }\n"
            )
            raised = self.run_lint(root, "--update-baseline")
            self.assertEqual(raised.returncode, 1)
            self.assertIn("refused to raise", raised.stderr)
            self.assertIn("R4=1", raised.stderr)

    def test_list_reports_counts_and_filters(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root, tier="showcase")
            listed = self.run_lint(root, "--list", "--target", "IRProbe")
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertIn("IRProbe:", listed.stdout)
            self.assertIn("R3=1", listed.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
