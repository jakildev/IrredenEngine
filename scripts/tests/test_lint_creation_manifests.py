#!/usr/bin/env python3
"""Hermetic controls for lint_creation_manifests.py."""

import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "lint_creation_manifests.py"
CORPUS = Path(__file__).resolve().parents[2] / "test/asset/fixtures/creation_manifest"
ROSTER = "scripts/fleet/fleet-run-targets"
TRACKED_DOC = "/".join(("docs", "design", "voxel-and-sdf-rendering.md"))
# Each fixture creation declares its own target: a name declared twice fails.
FIXTURE_TARGETS = {
    "creations/demos/valid": "IRValid",
    "creations/editors/font_maker": "IRFontFixture",
    "creations/editors/voxel_editor": "IRVoxelFixture",
    "creations/launcher": "IRLauncherFixture",
}
FIXTURE_CREATION_DIRS = tuple(FIXTURE_TARGETS)
OTHER_TARGETS = tuple(name for name in FIXTURE_TARGETS.values() if name != "IRValid")
DESCRIPTOR_TARGETS_NAME = "irargs_descriptor_targets.txt"
SHARED_ASSET = "assets/voxel/entities/crate.vxs"


class CreationManifestLintTest(unittest.TestCase):
    def fixture(self, root: Path) -> None:
        for directory in FIXTURE_CREATION_DIRS:
            path = root / directory
            path.mkdir(parents=True)
            (path / "creation.json").write_text(
                json.dumps(
                    {
                        "version": 1,
                        "name": "Valid",
                        "description": "A fixture.",
                        "group": "test",
                        "tags": [],
                        "kind": "demo",
                        "tier": "showcase",
                        "targets": [
                            {
                                "name": FIXTURE_TARGETS[directory],
                                "display": "Valid",
                                "presets": [{"name": "Interactive", "args": []}],
                            }
                        ],
                    }
                )
            )
        (root / TRACKED_DOC).parent.mkdir(parents=True)
        (root / TRACKED_DOC).write_text("tracked\n")
        thumbnail = root / "creations/demos/valid/thumbnail.png"
        thumbnail.write_bytes(b"fixture")
        (root / SHARED_ASSET).parent.mkdir(parents=True)
        (root / SHARED_ASSET).write_bytes(b"voxels")
        (root / "CMakeLists.txt").write_text("add_executable(IRValid main.cpp)\n")
        self.write_roster(root, "IRValid")
        subprocess.run(["git", "init", "--quiet", str(root)], check=True)
        subprocess.run(["git", "-C", str(root), "add", "."], check=True)

    def write_roster(self, root: Path, *names: str) -> None:
        roster = root / ROSTER
        roster.parent.mkdir(parents=True, exist_ok=True)
        roster.write_text(f"echo \"$help_lines\" | grep -E '^({'|'.join(names)})$' || true\n")

    def run_lint(self, root: Path) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["python3", str(SCRIPT), "--root", str(root)],
            text=True,
            capture_output=True,
            check=False,
        )

    def test_valid_missing_and_bad_kind(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.assertEqual(self.run_lint(root).returncode, 0)
            (root / "creations/demos/valid/creation.json").unlink()
            missing = self.run_lint(root)
            self.assertNotEqual(missing.returncode, 0)
            self.assertIn("valid", missing.stderr)
            path = root / "creations/demos/valid/creation.json"
            path.write_text(
                json.dumps(
                    {
                        "version": 1,
                        "name": "Bad",
                        "description": "Bad.",
                        "group": "test",
                        "tags": [],
                        "kind": "bad",
                        "tier": "showcase",
                        "targets": [],
                    }
                )
            )
            bad = self.run_lint(root)
            self.assertNotEqual(bad.returncode, 0)
            self.assertIn("kind", bad.stderr)

    def test_unknown_build_target(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            result = self.run_lint_with_targets(temporary, root, "IROther")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unknown build target: IRValid", result.stderr)

    def test_roster_names_must_be_defined_by_a_cmake_file(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            self.assertEqual(self.run_lint(root).returncode, 0)

            self.write_roster(root, "IRValid", "IRGhostTarget")
            undefined = self.run_lint(root)
            self.assertEqual(undefined.returncode, 1)
            self.assertIn(
                "roster name IRGhostTarget is defined by no CMakeLists.txt", undefined.stderr
            )
            self.assertNotIn("IRValid is", undefined.stderr)

            self.write_roster(root, "IRValid", "IRGame")
            self.assertEqual(self.run_lint(root).returncode, 0)

            self.write_roster(root, "IRValid")
            defined = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertEqual(defined.returncode, 0, defined.stderr)

    def test_roster_name_missing_from_the_configured_build_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            (root / "CMakeLists.txt").write_text(
                "add_executable(IRValid main.cpp)\nadd_executable(IRSkipped x.cpp)\n"
            )
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.write_roster(root, "IRValid", "IRSkipped")
            result = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertEqual(result.returncode, 1)
            self.assertIn(
                "roster name IRSkipped is no target in the configured build", result.stderr
            )

    def test_missing_roster_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            (root / ROSTER).write_text("# no curated roster here\n")
            result = self.run_lint(root)
            self.assertEqual(result.returncode, 1)
            self.assertIn("no curated target roster found", result.stderr)
            (root / ROSTER).unlink()
            self.assertEqual(self.run_lint(root).returncode, 1)

    def test_tracked_editor_without_a_manifest_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            result = self.run_lint(root)
            self.assertEqual(result.returncode, 0)
            self.assertIn("creation manifests: 4/4", result.stdout)
            (root / "creations/editors/font_maker/creation.json").unlink()
            missing = self.run_lint(root)
            self.assertNotEqual(missing.returncode, 0)
            self.assertIn("font_maker: missing creation.json", missing.stderr)

    def test_malformed_launcher_manifest_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/launcher/creation.json"
            data = json.loads(manifest.read_text())
            data.pop("description")
            manifest.write_text(json.dumps(data))
            result = self.run_lint(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(
                "launcher/creation.json: missing required key(s): description", result.stderr
            )

    def test_tracked_manifest_requires_a_known_tier(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/demos/valid/creation.json"
            data = json.loads(manifest.read_text())
            data.pop("tier")
            manifest.write_text(json.dumps(data))
            self.assert_fails(root, "missing required key(s): tier")

            data["tier"] = "gallery"
            manifest.write_text(json.dumps(data))
            self.assert_fails(root, "tier must be one of")

    def test_target_name_and_display_rules(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            manifest = root / "creations/editors/font_maker/creation.json"
            data = json.loads(manifest.read_text())
            data["targets"][0]["name"] = "DemoThing"
            manifest.write_text(json.dumps(data))
            rejected_prefix = self.run_lint(root)
            self.assertNotEqual(rejected_prefix.returncode, 0)
            self.assertIn("DemoThing", rejected_prefix.stderr)

            data["targets"][0]["name"] = "IRUiThing"
            manifest.write_text(json.dumps(data))
            rejected_ui = self.run_lint(root)
            self.assertNotEqual(rejected_ui.returncode, 0)
            self.assertIn("IRUiThing", rejected_ui.stderr)

            data["targets"][0]["name"] = "IRThing"
            data["targets"][0].pop("display")
            manifest.write_text(json.dumps(data))
            missing_display = self.run_lint(root)
            self.assertNotEqual(missing_display.returncode, 0)
            self.assertIn("display", missing_display.stderr)

    def run_lint_with_targets(
        self,
        temporary: str,
        root: Path,
        *targets: str,
        descriptors: tuple[str, ...] | None = ("IRValid", *OTHER_TARGETS),
    ) -> subprocess.CompletedProcess[str]:
        """Lint against a fake configured build; descriptors=None leaves its list unwritten."""
        bin_dir = Path(temporary) / "bin"
        bin_dir.mkdir(exist_ok=True)
        cmake = bin_dir / "cmake"
        lines = " ".join(f"'... {target}'" for target in (*targets, *OTHER_TARGETS))
        cmake.write_text(f"#!/bin/sh\nprintf '%s\\n' {lines}\n")
        cmake.chmod(0o755)
        build_dir = Path(temporary) / "build"
        build_dir.mkdir(exist_ok=True)
        descriptor_list = build_dir / DESCRIPTOR_TARGETS_NAME
        descriptor_list.unlink(missing_ok=True)
        if descriptors is not None:
            descriptor_list.write_text("".join(f"{name}\n" for name in descriptors))
        environment = os.environ | {"PATH": f"{bin_dir}:{os.environ['PATH']}"}
        return subprocess.run(
            ["python3", str(SCRIPT), "--root", str(root), "--build-dir", str(build_dir)],
            text=True,
            capture_output=True,
            check=False,
            env=environment,
        )

    def set_package(self, root: Path, value: object) -> None:
        manifest = root / "creations/demos/valid/creation.json"
        data = json.loads(manifest.read_text())
        data["targets"][0]["package"] = value
        manifest.write_text(json.dumps(data))

    def write_valid_manifest(self, root: Path, **keys: object) -> None:
        manifest = root / "creations/demos/valid/creation.json"
        data = json.loads(manifest.read_text())
        data.update(keys)
        manifest.write_text(json.dumps(data))

    def assert_fails(self, root: Path, *messages: str) -> None:
        result = self.run_lint(root)
        self.assertNotEqual(result.returncode, 0, result.stderr)
        for message in messages:
            self.assertIn(message, result.stderr)

    def test_shared_links_name_tracked_files_outside_the_creation(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.write_valid_manifest(root, docs=[TRACKED_DOC], shared=[SHARED_ASSET])
            accepted = self.run_lint(root)
            self.assertEqual(accepted.returncode, 0, accepted.stderr)

            (root / "assets/untracked.vxs").write_bytes(b"untracked")
            self.write_valid_manifest(root, shared=["assets/untracked.vxs"])
            self.assert_fails(root, "shared[0]", "must name a tracked file")

            self.write_valid_manifest(root, shared=["../outside.vxs"])
            self.assert_fails(root, "shared[0]", "'..' component")

            self.write_valid_manifest(root, shared="assets")
            self.assert_fails(root, "shared must be an array")

            self.write_valid_manifest(root, shared=["creations/demos/valid/thumbnail.png"])
            self.assert_fails(root, "shared[0]", "owned or excluded, never shared")

            self.write_valid_manifest(root, shared=[SHARED_ASSET, SHARED_ASSET])
            self.assert_fails(root, "shared[1]", "already listed")

            self.write_valid_manifest(root, docs=[TRACKED_DOC], shared=[TRACKED_DOC])
            self.assert_fails(root, "shared[0]", "already listed")

    def test_shared_link_into_a_nested_creation_is_not_owned(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            nested = root / "creations/demos/valid/nested"
            nested.mkdir()
            (nested / "creation.json").write_text("{}\n")
            (nested / "notes.md").write_text("nested\n")
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.write_valid_manifest(root, shared=["creations/demos/valid/nested/notes.md"])
            result = self.run_lint(root)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_tracked_legacy_links_file_fails_with_its_shared_array(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            legacy = root / "creations/demos/valid/launcher.assets"
            legacy.write_text(f"# shared voxels\n\n{SHARED_ASSET}\n")
            self.assertEqual(self.run_lint(root).returncode, 0, "an untracked sidecar is ignored")
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            self.assert_fails(
                root, "launcher.assets is deprecated", f'"shared": ["{SHARED_ASSET}"]'
            )

    def test_target_declared_by_two_manifests_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/editors/font_maker/creation.json"
            data = json.loads(manifest.read_text())
            data["targets"][0]["name"] = "IRValid"
            manifest.write_text(json.dumps(data))
            self.assert_fails(root, "target IRValid is also declared by")

    def test_package_flag_matches_the_configured_package_target(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)

            plain = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertEqual(plain.returncode, 0, plain.stderr)

            unflagged = self.run_lint_with_targets(temporary, root, "IRValid", "IRValidPackage")
            self.assertNotEqual(unflagged.returncode, 0)
            self.assertIn("build target IRValidPackage needs package: true", unflagged.stderr)

            self.set_package(root, True)
            flagged = self.run_lint_with_targets(temporary, root, "IRValid", "IRValidPackage")
            self.assertEqual(flagged.returncode, 0, flagged.stderr)

            stale = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertNotEqual(stale.returncode, 0)
            self.assertIn("IRValid sets package; no build target IRValidPackage", stale.stderr)

    def test_manifest_target_needs_a_launch_descriptor(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)

            described = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertEqual(described.returncode, 0, described.stderr)

            undescribed = self.run_lint_with_targets(
                temporary, root, "IRValid", descriptors=OTHER_TARGETS
            )
            self.assertEqual(undescribed.returncode, 1)
            self.assertIn(
                "IRValid writes no launch descriptor; call irreden_args_descriptor(IRValid)",
                undescribed.stderr,
            )
            for other in OTHER_TARGETS:
                self.assertNotIn(f"{other} writes no launch descriptor", undescribed.stderr)

            # A target the build does not define is reported once, as unknown.
            unknown = self.run_lint_with_targets(
                temporary, root, "IROther", descriptors=OTHER_TARGETS
            )
            self.assertIn("unknown build target: IRValid", unknown.stderr)
            self.assertNotIn("launch descriptor", unknown.stderr)

            # A descriptor target with no manifest is not the lint's business.
            extra = self.run_lint_with_targets(
                temporary, root, "IRValid", descriptors=("IRValid", "IRUnlisted", *OTHER_TARGETS)
            )
            self.assertEqual(extra.returncode, 0, extra.stderr)

    def test_build_without_a_descriptor_target_list_fails(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            result = self.run_lint_with_targets(temporary, root, "IRValid", descriptors=None)
            self.assertEqual(result.returncode, 1)
            self.assertIn(f"{DESCRIPTOR_TARGETS_NAME}: missing; configure the build", result.stderr)
            self.assertNotIn("writes no launch descriptor", result.stderr)

    def test_manifests_outside_the_creation_directories_are_not_read(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            root.mkdir()
            self.fixture(root)
            fixture_manifest = root / "creations/launcher/test/fixtures/creation.json"
            fixture_manifest.parent.mkdir(parents=True)
            data = json.loads((root / "creations/demos/valid/creation.json").read_text())
            data["targets"][0]["name"] = "IRFixtureOnly"
            fixture_manifest.write_text(json.dumps(data))
            subprocess.run(["git", "-C", str(root), "add", "."], check=True)
            result = self.run_lint_with_targets(temporary, root, "IRValid")
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_package_flag_must_be_a_boolean(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            self.set_package(root, True)
            self.assertEqual(self.run_lint(root).returncode, 0)
            self.set_package(root, "true")
            result = self.run_lint(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("targets[0].package must be a boolean", result.stderr)

    def test_shared_manifest_corpus(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/demos/valid/creation.json"
            for fixture in sorted((CORPUS / "invalid").glob("*.json")):
                with self.subTest(fixture=fixture.name):
                    data = json.loads(fixture.read_text())
                    data["tier"] = "showcase"
                    manifest.write_text(json.dumps(data))
                    result = self.run_lint(root)
                    self.assertNotEqual(result.returncode, 0)
                    expected_key = fixture.stem.split("__", maxsplit=1)[0]
                    self.assertIn(expected_key, result.stderr)

            data = json.loads((CORPUS / "accepted_target_names.json").read_text())
            data["tier"] = "showcase"
            manifest.write_text(json.dumps(data))
            self.assertEqual(self.run_lint(root).returncode, 0)

    def test_tracked_paths_use_their_own_bases(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/demos/valid/creation.json"
            data = json.loads(manifest.read_text())
            data["thumbnail"] = "thumbnail.png"
            data["docs"] = [TRACKED_DOC]
            manifest.write_text(json.dumps(data))
            self.assertEqual(self.run_lint(root).returncode, 0)

            data["thumbnail"] = TRACKED_DOC
            manifest.write_text(json.dumps(data))
            wrong_base = self.run_lint(root)
            self.assertNotEqual(wrong_base.returncode, 0)
            self.assertIn("thumbnail", wrong_base.stderr)

            data["thumbnail"] = "thumbnail.png"
            data["docs"] = ["docs/untracked.md"]
            (root / "docs/untracked.md").write_text("untracked\n")
            manifest.write_text(json.dumps(data))
            result = self.run_lint(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("docs[0]", result.stderr)
            self.assertIn("tracked file", result.stderr)

    def test_source_entries_name_tracked_repository_files(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.fixture(root)
            manifest = root / "creations/demos/valid/creation.json"
            data = json.loads(manifest.read_text())
            data["source"] = [{"path": "CMakeLists.txt", "note": "Build entry point"}]
            manifest.write_text(json.dumps(data))
            self.assertEqual(self.run_lint(root).returncode, 0)

            data["targets"][0]["source"] = [{"path": TRACKED_DOC, "note": "Target design"}]
            manifest.write_text(json.dumps(data))
            self.assertEqual(self.run_lint(root).returncode, 0)

            data["source"] = []
            manifest.write_text(json.dumps(data))
            self.assert_fails(root, "source must be an array of one to three entries")

            data["source"] = [{"path": "untracked.cpp", "note": "Missing"}]
            manifest.write_text(json.dumps(data))
            self.assert_fails(root, "source[0].path", "tracked file")


if __name__ == "__main__":
    unittest.main()
